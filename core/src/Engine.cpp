#include "kbve/Engine.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "kbve/Parameters.h"

namespace kbve {

namespace {
constexpr int kMaxChannels = 32;                  // pointeurs de sous-bloc sur la pile : aucune allocation
constexpr double kMasterSmoothingSeconds = 0.02;  // dosage et volume rejoints en douceur

bool finite(double v) noexcept {
    return std::isfinite(v);
}

/// Réglages sans valeur non finie : chacune (venue d'un script, d'une autre extension, d'un fichier abîmé) est remplacée
/// par la valeur par défaut. Des réglages finis passent tels quels : même son, au bit près.
EngineParams sanitized(const EngineParams& in) noexcept {
    EngineParams out = in;
    const EngineParams defaults;
    for (const Parameter& p : parameters())
        if (!finite(p.get(out))) p.set(out, p.get(defaults));
    if (!finite(out.master.mix)) out.master.mix = defaults.master.mix;
    if (!finite(out.master.outputDb)) out.master.outputDb = defaults.master.outputDb;
    if (!finite(out.pitch.correction.referenceHz)) out.pitch.correction.referenceHz = defaults.pitch.correction.referenceHz;
    CompressorParams& c = out.compressor;
    bool curve = true;
    for (int k = 0; k < CompressorParams::kMaxPoints; ++k)
        curve = curve && finite(c.levelDb[static_cast<std::size_t>(k)]) && finite(c.gainDb[static_cast<std::size_t>(k)]);
    if (!curve) {
        c.points = defaults.compressor.points;
        c.levelDb = defaults.compressor.levelDb;
        c.gainDb = defaults.compressor.gainDb;
    }
    for (double CompressorParams::*field : {&CompressorParams::detectorReleaseMs, &CompressorParams::attackMs,
                                             &CompressorParams::fastReleaseMs, &CompressorParams::slowReleaseMs,
                                             &CompressorParams::fastShare})
        if (!finite(c.*field)) c.*field = defaults.compressor.*field;
    if (!finite(out.filter.q)) out.filter.q = defaults.filter.q;
    if (!finite(out.filter.gainDb)) out.filter.gainDb = defaults.filter.gainDb;
    if (!finite(out.filter.outputDb)) out.filter.outputDb = defaults.filter.outputDb;
    return out;
}
}  // namespace

Engine::Engine() {
    // Ordre de la chaîne : celui du registre (kModules) ; un test vérifie chaque position par l'identifiant du module.
    Module* const order[] = {&pitch_,     &compressor_, &filter_,  &ringModulator_, &resonator_, &saturator_,
                             &bitcrusher_, &bandFilter_, &deEsser_, &delay_,         &reverb_};
    static_assert(std::size(order) == kModuleCount, "un module par entrée du registre");
    for (Module* m : order) chain_.add(*m);
    mix_.snap(1.0);  // réglages d'ensemble par défaut, avant tout setParams()
    gain_.snap(1.0);
}

void Engine::prepare(const ProcessSpec& spec) {
    // Bus de hauteur : une valeur par échantillon du sous-bloc en cours (la chaîne découpe à maxBlockSize).
    pitchBus_.assign(static_cast<std::size_t>(std::max(1, spec.maxBlockSize)), 0.0f);
    pitch_.setPitchBus(pitchBus_.data());
    ringModulator_.setPitchBus(pitchBus_.data());
    chain_.prepare(spec);
    // Voix d'origine : de quoi la retarder de la latence de la chaîne, sur un sous-bloc entier.
    latency_ = chain_.latencySamples();
    maxBlock_ = std::max(1, spec.maxBlockSize);
    dry_.assign(static_cast<std::size_t>(std::clamp(spec.numChannels, 1, kMaxChannels)),
                std::vector<float>(static_cast<std::size_t>(latency_ + maxBlock_), 0.0f));
    dryWrite_ = 0;
    mix_.prepare(spec.sampleRate, kMasterSmoothingSeconds);
    gain_.prepare(spec.sampleRate, kMasterSmoothingSeconds);
    mix_.snap(mix_.target());
    gain_.snap(gain_.target());
    prepared_ = true;
}

void Engine::reset() noexcept {
    chain_.reset();
    for (auto& d : dry_) std::fill(d.begin(), d.end(), 0.0f);
    dryWrite_ = 0;
    mix_.snap(mix_.target());
    gain_.snap(gain_.target());
}

void Engine::setParams(const EngineParams& requested) noexcept {
    const EngineParams params = sanitized(requested);
    params_ = params;
    mix_.setTarget(std::clamp(params.master.mix, 0.0, 1.0));
    gain_.setTarget(std::pow(10.0, std::clamp(params.master.outputDb, -60.0, 24.0) / 20.0));

    PitchParams pitch = params.pitch;
    if (!params.pitchEnabled) pitch.mix = 0.0;
    pitch_.setParams(pitch);

    CompressorParams compressor = params.compressor;
    if (!params.compressorEnabled) {  // ni courbe, ni compression classique, ni compensation
        compressor.amount = 0.0;
        compressor.ratio = 1.0;
        compressor.makeupDb = 0.0;
    }
    compressor_.setParams(compressor);

    FilterParams filter = params.filter;
    if (!params.filterEnabled) {  // filtre ouvert : passe-haut à 1 Hz, sans gain
        filter.type = Biquad::Type::HighPass;
        filter.frequencyHz = 1.0;
        filter.outputDb = 0.0;
    }
    filter_.setParams(filter);

    RingModulatorParams ringModulator = params.ringModulator;
    if (!params.ringModulatorEnabled) ringModulator.mix = 0.0;
    ringModulator_.setParams(ringModulator);

    ResonatorParams resonator = params.resonator;
    if (!params.resonatorEnabled) {
        resonator.dry = 1.0;
        resonator.wet = 0.0;
    }
    resonator_.setParams(resonator);

    SaturatorParams saturator = params.saturator;
    if (!params.saturatorEnabled) saturator.mix = 0.0;
    saturator_.setParams(saturator);

    BitcrusherParams bitcrusher = params.bitcrusher;
    if (!params.bitcrusherEnabled) bitcrusher.mix = 0.0;
    bitcrusher_.setParams(bitcrusher);

    BandFilterParams bandFilter = params.bandFilter;
    if (!params.bandFilterEnabled) bandFilter.mix = 0.0;
    bandFilter_.setParams(bandFilter);

    DeEsserParams deEsser = params.deEsser;
    if (!params.deEsserEnabled) deEsser.rangeDb = 0.0;  // aucune réduction : la voix passe telle quelle
    deEsser_.setParams(deEsser);

    DelayParams delay = params.delay;
    if (!params.delayEnabled) delay.mix = 0.0;  // répétitions muettes : la voix passe telle quelle
    delay_.setParams(delay);

    ReverbParams reverb = params.reverb;
    if (!params.reverbEnabled) reverb.mix = 0.0;  // réverbération muette : la voix passe telle quelle
    reverb_.setParams(reverb);
}

void Engine::run(float* const* channels, int numChannels, int numFrames, float* const* stages, float* carrierPhase) noexcept {
    const int nch = std::min(numChannels, static_cast<int>(dry_.size()));
    if (nch <= 0 || numFrames <= 0) return;
    const int chainChannels = std::min(numChannels, kMaxChannels);
    const std::size_t size = dry_[0].size();
    float* block[kMaxChannels];
    float* stageBlock[kStages];
    for (int start = 0; start < numFrames; start += maxBlock_) {
        const int n = std::min(maxBlock_, numFrames - start);
        for (int c = 0; c < numChannels && c < kMaxChannels; ++c) block[c] = channels[c] + start;
        if (stages != nullptr)
            for (int k = 0; k < kStages; ++k) stageBlock[k] = stages[k] + start;
        for (int c = 0; c < nch; ++c)
            for (int i = 0; i < n; ++i) dry_[static_cast<std::size_t>(c)][(dryWrite_ + static_cast<std::size_t>(i)) % size] = block[c][i];
        ringModulator_.setPhaseTap(carrierPhase != nullptr ? carrierPhase + start : nullptr);
        chain_.process(block, chainChannels, n, stages != nullptr ? stageBlock : nullptr);
        // Filet de sécurité : une sortie non finie (ce qu'une entrée assainie ne devrait jamais produire) rend le
        // sous-bloc muet et remet le moteur à zéro, au lieu de rester empoisonnée pour toujours.
        float poison = 0.0f;
        for (int c = 0; c < chainChannels; ++c)
            for (int i = 0; i < n; ++i) poison += block[c][i] * 0.0f;  // NaN dès qu'une valeur est non finie
        if (poison != poison) {
            for (int c = 0; c < chainChannels; ++c) std::fill(block[c], block[c] + n, 0.0f);
            reset();
            faults_.fetch_add(1, std::memory_order_relaxed);
            continue;  // reset() a remis l'écriture de la voix d'origine au début
        }
        // Rien à mélanger (dosage complet, volume 0 dB, lissage terminé) : la sortie de la chaîne passe telle quelle.
        if (!(mix_.current() == 1.0 && mix_.target() == 1.0 && gain_.current() == 1.0 && gain_.target() == 1.0)) {
            const std::size_t back = size - static_cast<std::size_t>(latency_);  // lecture latency_ échantillons plus tôt
            for (int i = 0; i < n; ++i) {
                const float m = static_cast<float>(mix_.nextSettled()), g = static_cast<float>(gain_.nextSettled());
                if (m == 1.0f && g == 1.0f) continue;  // la sortie de la chaîne telle quelle
                const std::size_t at = (dryWrite_ + static_cast<std::size_t>(i) + back) % size;
                for (int c = 0; c < nch; ++c) {
                    const float wet = block[c][i], original = dry_[static_cast<std::size_t>(c)][at];
                    block[c][i] = g * (m * wet + (1.0f - m) * original);
                }
            }
        }
        dryWrite_ = (dryWrite_ + static_cast<std::size_t>(n)) % size;
    }
    ringModulator_.setPhaseTap(nullptr);
}

void Engine::sanitize(float* const* channels, int numChannels, int numFrames) noexcept {
    for (int c = 0; c < numChannels; ++c) {
        float* x = channels[c];
        for (int i = 0; i < numFrames; ++i) {
            const float v = x[i];
            if (v != v) x[i] = 0.0f;  // NaN
            else if (v > kMaxSample) x[i] = kMaxSample;
            else if (v < -kMaxSample) x[i] = -kMaxSample;
        }
    }
}

const char* Engine::stageModule(int stage) noexcept {
    return stage >= 0 && stage < kStages ? kModules[stage].id : "";
}

void Engine::measure(const float* const* channels, int numChannels, int numFrames, float& peak, float& squares,
                     std::array<float, 2>& sidePeak, std::array<float, 2>& sideSquares) noexcept {
    float p = 0.0f;
    double sum = 0.0;
    float channelPeak[2] = {0.0f, 0.0f};
    double channelSum[2] = {0.0, 0.0};
    for (int c = 0; c < numChannels; ++c) {
        const bool side = c < 2;  // paire avant : canal 0 à gauche, canal 1 à droite
        for (int i = 0; i < numFrames; ++i) {
            const float v = channels[c][i];
            const double square = static_cast<double>(v) * v;
            p = std::max(p, std::fabs(v));
            sum += square;
            if (side) {
                channelPeak[c] = std::max(channelPeak[c], std::fabs(v));
                channelSum[c] += square;
            }
        }
    }
    peak = p;
    squares = static_cast<float>(sum);
    const int right = numChannels >= 2 ? 1 : 0;  // mono : les deux côtés sont le même canal
    sidePeak = {channelPeak[0], channelPeak[right]};
    sideSquares = {static_cast<float>(channelSum[0]), static_cast<float>(channelSum[right])};
}

void Engine::tapInput(const float* const* channels, int numChannels, int numFrames) noexcept {
    // Canaux mélangés par paquets, dans un tampon sur la pile : ni allocation ni attente.
    float mono[256];
    const int nch = std::max(1, numChannels);
    for (int start = 0; start < numFrames; start += 256) {
        const int n = std::min(256, numFrames - start);
        for (int i = 0; i < n; ++i) {
            float sum = 0.0f;
            for (int c = 0; c < numChannels; ++c) sum += channels[c][start + i];
            mono[i] = sum / static_cast<float>(nch);
        }
        inputTelemetry_->push(mono, static_cast<std::size_t>(n));
    }
}

}  // namespace kbve
