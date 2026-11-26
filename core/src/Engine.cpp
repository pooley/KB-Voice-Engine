#include "klubbot/Engine.h"

namespace klubbot {

Engine::Engine() {
    chain_.add(pitch_);
    chain_.add(compressor_);
    chain_.add(filter_);
    chain_.add(ringModulator_);
    chain_.add(resonator_);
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
}

}  // namespace klubbot
