#include "kbve/viz/ShadowChain.h"

#include <algorithm>
#include <cmath>
#include <string_view>

#include "kbve/Parameters.h"

namespace kbve::viz {

namespace {
constexpr double kPauseSeconds = 1.0;    // voix absente depuis 1 s : la dernière phrase reste
constexpr double kRebuildSeconds = 0.25; // recalcul au plus quatre fois par seconde (curseur qu'on tire)
constexpr std::size_t kBlock = 512;      // paquet traité par les copies du moteur
constexpr std::size_t kVoiceBlock = 1024; // tranche jugée voix ou silence

double rmsDb(const float* x, std::size_t n) {
    double sum = 0.0;
    for (std::size_t i = 0; i < n; ++i) sum += static_cast<double>(x[i]) * x[i];
    return 10.0 * std::log10(sum / static_cast<double>(std::max<std::size_t>(1, n)) + 1e-20);
}

/// Passe `n` échantillons (n <= kBlock) dans le moteur et rend le signal après chaque module, et la phase de la
/// porteuse du modulateur en anneau.
void processBlock(Engine& engine, float* block, std::size_t n, float (&stage)[Engine::kStages][kBlock], float (&phase)[kBlock]) {
    float* stagePointers[Engine::kStages];
    for (int s = 0; s < Engine::kStages; ++s) stagePointers[s] = stage[s];
    float* channels[1] = {block};
    engine.processStages(channels, 1, static_cast<int>(n), stagePointers, phase);
}
}  // namespace

ShadowChain::~ShadowChain() {
    stopWorker();
}

void ShadowChain::prepare(double sampleRate, double historySeconds) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    capacity_ = static_cast<std::size_t>(std::ceil(historySeconds * sampleRate_)) + 4096;
    input_.assign(capacity_, 0.0f);
    allocate();
    pitchCapacity_ = capacity_ / static_cast<std::size_t>(Pitch::kHop) + 16;
    // Retard de chaque étage : il ne dépend que de la fréquence d'échantillonnage.
    Engine engine;
    engine.prepare({sampleRate_, static_cast<int>(kBlock), 1});
    for (int s = 1; s <= kStages; ++s) latency_[s] = engine.latencyThrough(s - 1);
    clear();
}

bool ShadowChain::keepsPhase(unsigned mask) noexcept {
    for (int s = 0; s < kStages; ++s)
        if (std::string_view(Engine::stageModule(s)) == "ringmod") return keeps(mask, s);
    return false;
}

void ShadowChain::allocate() {
    filled_[0] = filled_[1] = false;  // anneaux remis à zéro : à remplir par un recalcul
    for (auto& which : stages_)
        for (int s = 0; s < kStages; ++s) {
            if (keeps(mask_, s)) which[s].assign(capacity_, 0.0f);
            else std::vector<float>().swap(which[s]);
        }
    for (auto& phase : phase_) {
        if (keepsPhase(mask_)) phase.assign(capacity_, -1.0f);
        else std::vector<float>().swap(phase);
    }
}

void ShadowChain::setStages(unsigned mask) {
    mask &= kAllStages;
    if (mask == mask_) return;
    mask_ = mask;
    if (capacity_ > 0) allocate();
    // Les étages qui apparaissent n'ont rien : tout refaire (comme une réactivation).
    dirty_[0] = dirty_[1] = true;
    copies_[0].engine.reset();
    copies_[1].engine.reset();
}

void ShadowChain::clear() {
    received_ = 0;
    lastVoiced_ = -1;
    pushed_ = 0;
    offsets_.clear();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        ++epoch_;  // recalculs lancés avant : ignorés à leur reprise
        for (Job& job : jobs_)
            if (job.state == Job::State::Queued) job.state = Job::State::Idle;
    }
    for (int w = 0; w < 2; ++w) {
        processed_[w] = 0;
        dirty_[w] = true;
        copies_[w].engine.reset();
        copies_[w].pitchCount = 0;
    }
}

void ShadowChain::setActive(bool active) {
    if (active && !active_) {
        // Voix gardée sans traitement : tout refaire. Les anciennes copies ne reprennent pas (leur retard dépasserait
        // peut-être la voix gardée) ; ce qu'elles ont produit reste affiché jusqu'au recalcul.
        dirty_[0] = dirty_[1] = true;
        copies_[0].engine.reset();
        copies_[1].engine.reset();
    }
    active_ = active;
}

void ShadowChain::setBackground(bool background) {
    if (background == background_) return;
    if (!background) {
        finishPending();
        stopWorker();
    } else {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = false;
        worker_ = std::thread([this] { workerLoop(); });
    }
    background_ = background;
}

void ShadowChain::stopWorker() {
    if (!worker_.joinable()) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    worker_.join();
    std::lock_guard<std::mutex> lock(mutex_);
    for (Job& job : jobs_)
        if (job.state == Job::State::Queued) job.state = Job::State::Idle;  // jamais commencé : abandonné
}

void ShadowChain::workerLoop() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        Job* next = nullptr;
        wake_.wait(lock, [&] {
            if (stopping_) return true;
            for (Job& job : jobs_)
                if (job.state == Job::State::Queued) next = &job;
            return next != nullptr;
        });
        if (stopping_) return;
        next->state = Job::State::Running;
        lock.unlock();
        compute(*next);  // le Job n'appartient qu'à ce fil tant qu'il est Running
        lock.lock();
        next->state = Job::State::Done;
        finished_.notify_all();
    }
}

void ShadowChain::finishPending() {
    if (!background_) return;
    {
        std::unique_lock<std::mutex> lock(mutex_);
        finished_.wait(lock, [&] {
            for (const Job& job : jobs_)
                if (job.state == Job::State::Queued || job.state == Job::State::Running) return false;
            return true;
        });
    }
    collectFinished();
}

long long ShadowChain::oldest() const noexcept {
    return std::max(0LL, received_ - static_cast<long long>(input_.size()));
}

long long ShadowChain::streamIndex(long long index) const noexcept {
    for (auto it = offsets_.rbegin(); it != offsets_.rend(); ++it)
        if (it->first <= index) return index + it->second;
    return offsets_.empty() ? index : index + offsets_.front().second;
}

bool ShadowChain::paused() const noexcept {
    return lastVoiced_ >= 0 && static_cast<double>(received_ - lastVoiced_) > kPauseSeconds * sampleRate_;
}

void ShadowChain::push(const float* samples, std::size_t count) {
    if (input_.empty()) return;
    for (std::size_t start = 0; start < count; start += kVoiceBlock) {
        const std::size_t n = std::min(kVoiceBlock, count - start);
        const bool voiced = rmsDb(samples + start, n) > kVoiceDb;
        if (paused() && !voiced) {  // le silence effacerait la dernière phrase
            pushed_ += static_cast<long long>(n);
            continue;
        }
        if (offsets_.empty() || offsets_.back().second != pushed_ - received_) offsets_.emplace_back(received_, pushed_ - received_);
        for (std::size_t i = 0; i < n; ++i) input_[ring(received_ + static_cast<long long>(i))] = samples[start + i];
        received_ += static_cast<long long>(n);
        pushed_ += static_cast<long long>(n);
        if (voiced) lastVoiced_ = received_;
    }
    while (offsets_.size() > 1 && offsets_[1].first <= oldest()) offsets_.erase(offsets_.begin());
    if (!active_) return;
    for (int w = 0; w < 2; ++w)
        if (copies_[w].engine) processUpTo(w, received_);
}

void ShadowChain::setSettings(const EngineParams& current, const EngineParams& initial) {
    if (!sameParameters(initial, params_[Initial])) {
        params_[Initial] = initial;
        dirty_[Initial] = true;
    }
    if (!sameParameters(current, params_[Current])) {
        params_[Current] = current;
        dirty_[Current] = true;
    }
}

void ShadowChain::update(double seconds) {
    collectFinished();
    if (seconds > 0.0) sinceRebuild_ += seconds;
    if (!active_ || !(dirty_[0] || dirty_[1]) || sinceRebuild_ < kRebuildSeconds || input_.empty()) return;
    bool launched = false;
    for (int w = 0; w < 2; ++w) {
        if (!dirty_[w]) continue;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (jobs_[w].state != Job::State::Idle) continue;  // recalcul de cette voix en cours : il sera relancé
        }
        launch(w);
        launched = true;
    }
    if (launched) sinceRebuild_ = 0.0;
}

void ShadowChain::newEngine(Copy& copy, double sampleRate) {
    copy.engine = std::make_unique<Engine>();
    copy.engine->setParams(copy.params);
    copy.engine->prepare({sampleRate, static_cast<int>(kBlock), 1});
    if (!copy.queue) copy.queue = std::make_unique<PitchTelemetry>();
    PitchFrame stale;
    while (copy.queue->pop(stale)) {
    }
    copy.engine->setPitchTelemetry(copy.queue.get());
    copy.pitchCount = 0;
}

void ShadowChain::drainPitch(Copy& copy) {
    // Fondamentale de la voix produite, comme le module de hauteur la publie pour le modulateur en anneau :
    // transposition et correction, seulement si la voix traitée domine le dosage.
    const EngineParams& e = copy.params;
    PitchFrame f;
    while (copy.queue->pop(f)) {
        double hz = 0.0;
        if (f.voiced) {
            hz = e.pitch.correction.referenceHz * std::exp2((f.midi - 69.0) / 12.0);
            if (e.pitchEnabled && e.pitch.mix > 0.5)
                hz *= std::exp2((e.pitch.shiftSemitones + (e.pitch.correctionEnabled ? f.offset : 0.0)) / 12.0);
        }
        copy.pitch[copy.pitchCount % copy.pitch.size()] = {f.time, static_cast<float>(hz)};
        ++copy.pitchCount;
    }
}

void ShadowChain::compute(Job& job) {
    newEngine(job.copy, job.sampleRate);
    const auto length = static_cast<std::size_t>(job.end - job.begin);
    for (int s = 0; s < kStages; ++s) {
        if (keeps(job.mask, s)) job.stages[s].resize(length);
        else std::vector<float>().swap(job.stages[s]);
    }
    const bool keepPhase = keepsPhase(job.mask);
    if (keepPhase) job.phase.resize(length);
    else std::vector<float>().swap(job.phase);
    float block[kBlock];
    float stage[kStages][kBlock];
    float phase[kBlock];
    for (std::size_t at = 0; at < length; at += kBlock) {
        const std::size_t n = std::min(kBlock, length - at);
        std::copy(job.input.begin() + static_cast<std::ptrdiff_t>(at), job.input.begin() + static_cast<std::ptrdiff_t>(at + n), block);
        processBlock(*job.copy.engine, block, n, stage, phase);
        for (int s = 0; s < kStages; ++s)
            if (keeps(job.mask, s)) std::copy(stage[s], stage[s] + n, job.stages[s].begin() + static_cast<std::ptrdiff_t>(at));
        if (keepPhase) std::copy(phase, phase + n, job.phase.begin() + static_cast<std::ptrdiff_t>(at));
        drainPitch(job.copy);
    }
}

void ShadowChain::launch(int which) {
    Job& job = jobs_[which];  // Idle : à ce fil seul
    job.epoch = epoch_;
    job.sampleRate = sampleRate_;
    job.begin = oldest();
    job.end = received_;
    job.input.resize(static_cast<std::size_t>(job.end - job.begin));
    for (long long i = job.begin; i < job.end; ++i) job.input[static_cast<std::size_t>(i - job.begin)] = input_[ring(i)];
    job.copy.params = params_[which];
    job.copy.pitch.resize(pitchCapacity_);
    job.mask = mask_;
    dirty_[which] = false;  // un réglage changé pendant le recalcul le relancera
    if (!background_) {
        compute(job);
        job.state = Job::State::Done;
        adopt(which);
        return;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        job.state = Job::State::Queued;
    }
    wake_.notify_one();
}

void ShadowChain::collectFinished() {
    for (int w = 0; w < 2; ++w) {
        bool done;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            done = jobs_[w].state == Job::State::Done;
        }
        if (done) adopt(w);
    }
}

void ShadowChain::adopt(int which) {
    Job& job = jobs_[which];  // Done : à ce fil seul
    if (job.epoch == epoch_ && job.sampleRate == sampleRate_ && !input_.empty()) {
        // Le moteur du recalcul devient la copie publiée ; son signal remplace l'ancien sur ce qui est encore gardé,
        // puis il rattrape la voix arrivée pendant le calcul.
        std::swap(copies_[which], job.copy);
        job.copy.engine.reset();  // l'ancienne copie ne sert plus
        // Étages gardés au lancement et encore gardés (setStages entre-temps a demandé un nouveau recalcul).
        const unsigned both = job.mask & mask_;
        const bool phase = keepsPhase(both);
        for (long long i = std::max(job.begin, oldest()); i < job.end; ++i) {
            const auto k = static_cast<std::size_t>(i - job.begin);
            for (int s = 0; s < kStages; ++s)
                if (keeps(both, s)) stages_[which][s][ring(i)] = job.stages[s][k];
            if (phase) phase_[which][ring(i)] = job.phase[k];
        }
        processed_[which] = job.end;
        if (both == mask_) filled_[which] = true;  // tous les étages gardés viennent de ce recalcul
        ++generation_[which];
        if (active_) processUpTo(which, received_);
    }
    std::lock_guard<std::mutex> lock(mutex_);
    job.state = Job::State::Idle;
}

void ShadowChain::processUpTo(int which, long long end) {
    Copy& copy = copies_[which];
    if (!copy.engine || end <= processed_[which]) return;
    if (end - processed_[which] > static_cast<long long>(input_.size())) {  // trop de retard : tout est refait
        dirty_[which] = true;
        copy.engine.reset();
        return;
    }
    float block[kBlock];
    float stage[kStages][kBlock];
    float phase[kBlock];
    const bool keepPhase = keepsPhase(mask_);
    for (long long at = processed_[which]; at < end; at += static_cast<long long>(kBlock)) {
        const auto n = static_cast<std::size_t>(std::min<long long>(static_cast<long long>(kBlock), end - at));
        for (std::size_t i = 0; i < n; ++i) block[i] = input_[ring(at + static_cast<long long>(i))];
        processBlock(*copy.engine, block, n, stage, phase);
        for (int s = 0; s < kStages; ++s)
            if (keeps(mask_, s))
                for (std::size_t i = 0; i < n; ++i) stages_[which][s][ring(at + static_cast<long long>(i))] = stage[s][i];
        if (keepPhase)
            for (std::size_t i = 0; i < n; ++i) phase_[which][ring(at + static_cast<long long>(i))] = phase[i];
        drainPitch(copy);
    }
    processed_[which] = end;
}

float ShadowChain::at(Which which, int stage, long long index) const noexcept {
    if (input_.empty() || index < 0) return 0.0f;
    if (stage <= 0) return input_[ring(index)];
    const std::vector<float>& kept = stages_[which][std::min(stage, kStages) - 1];
    return kept.empty() ? 0.0f : kept[ring(index)];
}

void ShadowChain::copy(Which which, int stage, long long begin, std::size_t count, float* out) const noexcept {
    for (std::size_t i = 0; i < count; ++i) out[i] = at(which, stage, begin + static_cast<long long>(i));
}

float ShadowChain::carrierPhase(Which which, long long index) const noexcept {
    if (phase_[which].empty() || index < oldest() || index >= processed_[which]) return -1.0f;
    return phase_[which][ring(index)];
}

float ShadowChain::pitchHz(Which which, long long index) const noexcept {
    // La porteuse suit la voix telle qu'elle sort du module de hauteur, une latence plus tard ; pendant les
    // sons non voisés, elle garde la dernière fondamentale (comme le modulateur en anneau).
    const Copy& c = copies_[which];
    const long long target = index - (c.engine ? c.engine->latencySamples() : 0);
    const std::size_t size = c.pitch.size();
    const std::size_t count = std::min(c.pitchCount, size);
    for (std::size_t k = 0; k < count; ++k) {
        const PitchPoint& p = c.pitch[(c.pitchCount - 1 - k) % size];
        if (p.time <= target && p.hz > 0.0f) return p.hz;
    }
    return 0.0f;
}

}  // namespace kbve::viz
