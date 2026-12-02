#include "kbve/Resonator.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace kbve {

namespace {
constexpr double kSmoothingSeconds = 0.02;  // transition des réglages : 20 ms, sans clic
constexpr double kMinDelay = 2.0;           // l'interpolation lit jusqu'à 1 pas en avant du retard entier
}  // namespace

double Resonator::ringSeconds(const ResonatorParams& params) noexcept {
    if (params.feedback <= 0.001 || params.frequencyHz <= 0.0) return 0.0;
    // Chaque tour de boucle multiplie les résonances par le renvoi : -60 dB après ln(1000) / -ln(renvoi) tours.
    const double loop = loopSamples(params.frequencyHz, params.oddHarmonics, 1.0);
    return loop * std::log(1000.0) / -std::log(std::min(params.feedback, 0.999));
}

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
    dry_.snap(dry_.target());
    wet_.snap(wet_.target());
    restart();
}

void Resonator::restart() noexcept {
    frequency_.snap(frequency_.target());
    feedback_.snap(feedback_.target());
    for (FractionalDelay& d : delays_) d.reset();
}

void Resonator::process(float* const* channels, int numChannels, int numFrames) noexcept {
    const int nch = std::min(numChannels, static_cast<int>(delays_.size()));
    const bool odd = params_.oddHarmonics;
    for (int i = 0; i < numFrames; ++i) {
        if (dry_.current() == 1.0 && wet_.current() == 0.0) {
            if (dry_.target() == 1.0 && wet_.target() == 0.0) continue;  // coupé : la voix telle quelle
            restart();
        }
        const double delay = std::clamp(loopSamples(frequency_.next(), odd, sampleRate_), kMinDelay, maxDelay_);
        const auto feedback = static_cast<float>(odd ? -feedback_.next() : feedback_.next());
        const auto dry = static_cast<float>(dry_.nextSettled());
        const auto wet = static_cast<float>(wet_.nextSettled());
        for (int c = 0; c < nch; ++c) {
            FractionalDelay& line = delays_[static_cast<std::size_t>(c)];
            const float x = channels[c][i];
            const float e = line.read(delay);
            line.write(x + feedback * e);
            channels[c][i] = dry * x + wet * e;
        }
    }
}

}  // namespace kbve
