#include "kbve/viz/ShadowChain.h"

#include <algorithm>
#include <cmath>

#include "kbve/Parameters.h"

namespace kbve::viz {

namespace {
constexpr double kPauseSeconds = 1.0;    // voix absente depuis 1 s : la dernière phrase reste
constexpr double kRebuildSeconds = 0.25; // recalcul au plus quatre fois par seconde (curseur qu'on tire)
constexpr std::size_t kBlock = 512;      // paquet traité par les copies du moteur
constexpr std::size_t kVoiceBlock = 1024; // tranche jugée voix ou silence

bool sameParams(const EngineParams& a, const EngineParams& b) {
    for (const Parameter& p : parameters())
        if (p.get(a) != p.get(b)) return false;
    return true;
}

double rmsDb(const float* x, std::size_t n) {
    double sum = 0.0;
    for (std::size_t i = 0; i < n; ++i) sum += static_cast<double>(x[i]) * x[i];
    return 10.0 * std::log10(sum / static_cast<double>(std::max<std::size_t>(1, n)) + 1e-20);
}
}  // namespace

void ShadowChain::prepare(double sampleRate, double historySeconds) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    const auto capacity = static_cast<std::size_t>(std::ceil(historySeconds * sampleRate_)) + 4096;
    input_.assign(capacity, 0.0f);
    for (auto& which : stages_)
        for (auto& stage : which) stage.assign(capacity, 0.0f);
    for (int w = 0; w < 2; ++w) {
        pitchQueues_[w] = std::make_unique<PitchTelemetry>();
        pitch_[w].assign(capacity / static_cast<std::size_t>(Pitch::kHop) + 16, PitchPoint{});
    }
    clear();
}

void ShadowChain::clear() {
    received_ = processed_ = 0;
    lastVoiced_ = -1;
    for (int w = 0; w < 2; ++w) {
        dirty_[w] = true;
        engines_[w].reset();
        pitchCount_[w] = 0;
    }
}

void ShadowChain::setActive(bool active) {
    if (active && !active_) dirty_[0] = dirty_[1] = true;  // voix gardée sans traitement : tout refaire
    active_ = active;
}

long long ShadowChain::oldest() const noexcept {
    return std::max(0LL, received_ - static_cast<long long>(input_.size()));
}

bool ShadowChain::paused() const noexcept {
    return lastVoiced_ >= 0 && static_cast<double>(received_ - lastVoiced_) > kPauseSeconds * sampleRate_;
}

void ShadowChain::push(const float* samples, std::size_t count) {
    if (input_.empty()) return;
    for (std::size_t start = 0; start < count; start += kVoiceBlock) {
        const std::size_t n = std::min(kVoiceBlock, count - start);
        const bool voiced = rmsDb(samples + start, n) > kVoiceDb;
        if (paused() && !voiced) continue;  // le silence effacerait la dernière phrase
        for (std::size_t i = 0; i < n; ++i) input_[ring(received_ + static_cast<long long>(i))] = samples[start + i];
        received_ += static_cast<long long>(n);
        if (voiced) lastVoiced_ = received_;
    }
    if (active_ && !dirty_[0] && !dirty_[1] && engines_[0] && engines_[1]) processUpTo(received_);
}

void ShadowChain::setSettings(const EngineParams& current, const EngineParams& initial) {
    differ_ = !sameParams(current, initial);
    if (!sameParams(initial, params_[Initial])) {
        params_[Initial] = initial;
        dirty_[Initial] = true;
    }
    if (!sameParams(current, params_[Current])) {
        params_[Current] = current;
        dirty_[Current] = true;
    }
}

void ShadowChain::update(double seconds) {
    if (seconds > 0.0) sinceRebuild_ += seconds;
    if (!active_ || !(dirty_[0] || dirty_[1]) || sinceRebuild_ < kRebuildSeconds || input_.empty()) return;
    rebuild();
    sinceRebuild_ = 0.0;
}

void ShadowChain::newEngine(int which) {
    engines_[which] = std::make_unique<Engine>();
    engines_[which]->setParams(params_[which]);
    engines_[which]->prepare({sampleRate_, static_cast<int>(kBlock), 1});
    engines_[which]->setPitchTelemetry(pitchQueues_[which].get());
    PitchFrame stale;
    while (pitchQueues_[which]->pop(stale)) {
    }
    pitchCount_[which] = 0;
    dirty_[which] = false;
    ++generation_[which];
}

void ShadowChain::drainPitch(int which) {
    // Fondamentale de la voix produite, comme le module de hauteur la publie pour le modulateur en anneau :
    // transposition et correction, seulement si la voix traitée domine le dosage.
    const EngineParams& e = params_[which];
    PitchFrame f;
    while (pitchQueues_[which]->pop(f)) {
        double hz = 0.0;
        if (f.voiced) {
            hz = 440.0 * std::exp2((f.midi - 69.0) / 12.0);
            if (e.pitchEnabled && e.pitch.mix > 0.5)
                hz *= std::exp2((e.pitch.shiftSemitones + (e.pitch.correctionEnabled ? f.offset : 0.0)) / 12.0);
        }
        pitch_[which][pitchCount_[which] % pitch_[which].size()] = {f.time, static_cast<float>(hz)};
        ++pitchCount_[which];
    }
}

void ShadowChain::run(int which, long long begin, long long end) {
    float block[kBlock];
    float stage[kStages][kBlock];
    float* stagePointers[kStages];
    for (int s = 0; s < kStages; ++s) stagePointers[s] = stage[s];
    for (long long at = begin; at < end; at += static_cast<long long>(kBlock)) {
        const auto n = static_cast<std::size_t>(std::min<long long>(static_cast<long long>(kBlock), end - at));
        for (std::size_t i = 0; i < n; ++i) block[i] = input_[ring(at + static_cast<long long>(i))];
        float* channels[1] = {block};
        engines_[which]->processStages(channels, 1, static_cast<int>(n), stagePointers);
        for (int s = 0; s < kStages; ++s)
            for (std::size_t i = 0; i < n; ++i) stages_[which][s][ring(at + static_cast<long long>(i))] = stage[s][i];
        drainPitch(which);
    }
}

void ShadowChain::processUpTo(long long end) {
    if (end - processed_ > static_cast<long long>(input_.size())) {  // trop de retard : tout est refait
        dirty_[0] = dirty_[1] = true;
        return;
    }
    run(Initial, processed_, end);
    run(Current, processed_, end);
    processed_ = end;
}

void ShadowChain::rebuildOne(int which) {
    newEngine(which);
    run(which, oldest(), processed_);
}

void ShadowChain::rebuild() {
    const long long start = oldest();
    if ((dirty_[0] && dirty_[1]) || !engines_[0] || !engines_[1] || processed_ < start) {
        newEngine(Initial);
        newEngine(Current);
        processed_ = start;
    } else {
        // Une seule voix produite a changé (curseur qu'on tire) : elle seule est retraitée.
        for (int w = 0; w < 2; ++w)
            if (dirty_[w]) rebuildOne(w);
    }
    processUpTo(received_);
}

float ShadowChain::at(Which which, int stage, long long index) const noexcept {
    if (input_.empty() || index < 0) return 0.0f;
    return stage <= 0 ? input_[ring(index)] : stages_[which][std::min(stage, kStages) - 1][ring(index)];
}

void ShadowChain::copy(Which which, int stage, long long begin, std::size_t count, float* out) const noexcept {
    for (std::size_t i = 0; i < count; ++i) out[i] = at(which, stage, begin + static_cast<long long>(i));
}

float ShadowChain::pitchHz(Which which, long long index) const noexcept {
    // La porteuse suit la voix telle qu'elle sort du module de hauteur, une latence plus tard ; pendant les
    // sons non voisés, elle garde la dernière fondamentale (comme le modulateur en anneau).
    const long long target = index - (engines_[which] ? engines_[which]->latencySamples() : 0);
    const std::size_t size = pitch_[which].size();
    const std::size_t count = std::min(pitchCount_[which], size);
    for (std::size_t k = 0; k < count; ++k) {
        const PitchPoint& p = pitch_[which][(pitchCount_[which] - 1 - k) % size];
        if (p.time <= target && p.hz > 0.0f) return p.hz;
    }
    return 0.0f;
}

}  // namespace kbve::viz
