#include "kbve/RingModulator.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace kbve {

namespace {
constexpr double kTwoPi = 6.283185307179586476925286766559;
constexpr double kSmoothingSeconds = 0.02;  // transition des réglages : 20 ms, sans clic
constexpr double kHighPassHz = 15.0;        // passe-haut de sortie (Butterworth, ordre 2)
constexpr double kButterworthQ = 0.70710678118654752440;
}  // namespace

void RingModulator::setParams(const RingModulatorParams& params) noexcept {
    params_ = params;
    frequency_.setTarget(std::max(0.0, params.frequencyHz));
    bias_.setTarget(params.bias);
    rectify_.setTarget(std::clamp(params.rectify, -1.0, 1.0));
    spread_.setTarget(std::clamp(params.spread, 0.0, 1.0));
    mix_.setTarget(std::clamp(params.mix, 0.0, 1.0));
}

void RingModulator::setStartPhase(double cycles) noexcept {
    startPhase_ = cycles - std::floor(cycles);
}

void RingModulator::prepare(const ProcessSpec& spec) {
    sampleRate_ = spec.sampleRate;
    for (SmoothedValue* s : {&frequency_, &bias_, &rectify_, &spread_, &mix_}) s->prepare(sampleRate_, kSmoothingSeconds);
    highPasses_.assign(static_cast<std::size_t>(std::max(1, spec.numChannels)), Biquad{});
    for (Biquad& hp : highPasses_) hp.design(Biquad::Type::HighPass, sampleRate_, kHighPassHz, kButterworthQ);
    setParams(params_);
    reset();
}

void RingModulator::reset() noexcept {
    mix_.snap(mix_.target());
    restart();
}

void RingModulator::restart() noexcept {
    phase_ = startPhase_;
    frequency_.snap(frequency_.target());
    bias_.snap(bias_.target());
    rectify_.snap(rectify_.target());
    spread_.snap(spread_.target());
    for (Biquad& hp : highPasses_) hp.reset();
}

void RingModulator::process(float* const* channels, int numChannels, int numFrames) noexcept {
    const int nch = std::min(numChannels, static_cast<int>(highPasses_.size()));
    const bool tracking = params_.trackRatio > 0.0 && pitchBus_ != nullptr;
    for (int i = 0; i < numFrames; ++i) {
        if (tracking && pitchBus_[i] > 0.0f) frequency_.setTarget(params_.trackRatio * pitchBus_[i]);
        if (mix_.current() == 0.0) {
            if (mix_.target() == 0.0) continue;  // coupé : la voix telle quelle
            restart();                           // la porteuse repart de la dernière hauteur suivie
        }
        const double increment = frequency_.next() / sampleRate_;
        const double bias = bias_.next();
        const double rectify = rectify_.next();
        const double quarterSpread = 0.25 * spread_.next();  // en cycles : spread × 90°
        const auto mix = static_cast<float>(mix_.nextSettled());
        const double sineGain = 1.0 - std::abs(rectify);
        for (int c = 0; c < nch; ++c) {
            // Mono : pas de déphasage. Sinon canaux pairs (L) en avance, impairs (R) en retard.
            const double offset = nch == 1 ? 0.0 : (c % 2 == 0 ? quarterSpread : -quarterSpread);
            const double s = std::sin(kTwoPi * (phase_ + offset));
            const double carrier = bias + sineGain * s + rectify * std::abs(s);
            const float x = channels[c][i];
            const float wet = highPasses_[static_cast<std::size_t>(c)].process(static_cast<float>(x * carrier));
            channels[c][i] = x + mix * (wet - x);
        }
        phase_ += increment;
        phase_ -= std::floor(phase_);
    }
}

}  // namespace kbve
