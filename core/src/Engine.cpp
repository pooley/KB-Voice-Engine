#include "kbve/Engine.h"

#include <algorithm>

namespace kbve {

Engine::Engine() {
    chain_.add(pitch_);
    chain_.add(compressor_);
    chain_.add(filter_);
    chain_.add(ringModulator_);
    chain_.add(resonator_);
    chain_.add(saturator_);
    chain_.add(bitcrusher_);
    chain_.add(bandFilter_);
}

void Engine::prepare(const ProcessSpec& spec) {
    // Bus de hauteur : une valeur par échantillon du sous-bloc en cours (la chaîne découpe à maxBlockSize).
    pitchBus_.assign(static_cast<std::size_t>(std::max(1, spec.maxBlockSize)), 0.0f);
    pitch_.setPitchBus(pitchBus_.data());
    ringModulator_.setPitchBus(pitchBus_.data());
    chain_.prepare(spec);
}

void Engine::setParams(const EngineParams& params) noexcept {
    params_ = params;

    PitchParams pitch = params.pitch;
    if (!params.pitchEnabled) pitch.mix = 0.0;
    pitch_.setParams(pitch);

    CompressorParams compressor = params.compressor;
    if (!params.compressorEnabled) compressor.amount = 0.0;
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
}

const char* Engine::stageModule(int stage) noexcept {
    static const char* const names[kStages] = {"pitch",     "compressor", "filter",     "ringmod",
                                               "resonator", "saturator",  "bitcrusher", "band"};
    return stage >= 0 && stage < kStages ? names[stage] : "";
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
