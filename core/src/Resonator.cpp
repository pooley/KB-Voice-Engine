#include "klubbot/Resonator.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace klubbot {

namespace {
constexpr double kSmoothingSeconds = 0.02;  // transition des réglages : 20 ms, sans clic
constexpr double kMinDelay = 2.0;           // l'interpolation lit jusqu'à 1 pas en avant du retard entier
}  // namespace

void Resonator::setParams(const ResonatorParams& params) noexcept {
    params_ = params;
    frequency_.setTarget(std::max(kMinFrequencyHz, params.frequencyHz));
    feedback_.setTarget(std::clamp(params.feedback, 0.0, 0.999));
    dry_.setTarget(params.dry);
    wet_.setTarget(params.wet);
}

void Resonator::prepare(const ProcessSpec& spec) {
    sampleRate_ = spec.sampleRate;
    maxDelay_ = sampleRate_ / kMinFrequencyHz;  // mode « toutes les harmoniques » à la fréquence minimale
    for (SmoothedValue* s : {&frequency_, &feedback_, &dry_, &wet_}) s->prepare(sampleRate_, kSmoothingSeconds);
    delays_.assign(static_cast<std::size_t>(std::max(1, spec.numChannels)), FractionalDelay{});
    for (FractionalDelay& d : delays_) d.prepare(static_cast<int>(std::ceil(maxDelay_)) + 2);
    setParams(params_);
    reset();
}

void Resonator::reset() noexcept {
    frequency_.snap(frequency_.target());
    feedback_.snap(feedback_.target());
    dry_.snap(dry_.target());
    wet_.snap(wet_.target());
    for (FractionalDelay& d : delays_) d.reset();
}

void Resonator::process(float* const* channels, int numChannels, int numFrames) noexcept {
    const int nch = std::min(numChannels, static_cast<int>(delays_.size()));
    const bool odd = params_.oddHarmonics;
    for (int i = 0; i < numFrames; ++i) {
        const double period = sampleRate_ / frequency_.next();
        const double delay = std::clamp(odd ? 0.5 * period : period, kMinDelay, maxDelay_);
        const auto feedback = static_cast<float>(odd ? -feedback_.next() : feedback_.next());
        const auto dry = static_cast<float>(dry_.next());
        const auto wet = static_cast<float>(wet_.next());
        for (int c = 0; c < nch; ++c) {
            FractionalDelay& line = delays_[static_cast<std::size_t>(c)];
            const float x = channels[c][i];
            const float e = line.read(delay);
            line.write(x + feedback * e);
            channels[c][i] = dry * x + wet * e;
        }
    }
}

}  // namespace klubbot
