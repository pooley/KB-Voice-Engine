#include "klubbot/Filter.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace klubbot {

namespace {
constexpr double kSmoothingSeconds = 0.02;  // transition des réglages : 20 ms, sans clic
constexpr unsigned kDesignEvery = 32;       // recalcul des coefficients pendant une transition
}  // namespace

void Filter::setParams(const FilterParams& params) noexcept {
    params_ = params;
    frequency_.setTarget(std::max(1.0, params.frequencyHz));
    q_.setTarget(std::max(0.01, params.q));
    gainDb_.setTarget(params.gainDb);
    output_.setTarget(std::pow(10.0, params.outputDb / 20.0));
}

void Filter::prepare(const ProcessSpec& spec) {
    sampleRate_ = spec.sampleRate;
    for (SmoothedValue* s : {&frequency_, &q_, &gainDb_, &output_}) s->prepare(sampleRate_, kSmoothingSeconds);
    filters_.assign(static_cast<std::size_t>(std::max(1, spec.numChannels)), Biquad{});
    setParams(params_);
    reset();
}

void Filter::reset() noexcept {
    frequency_.snap(frequency_.target());
    q_.snap(q_.target());
    gainDb_.snap(gainDb_.target());
    output_.snap(output_.target());
    design(frequency_.current(), q_.current(), gainDb_.current());
    for (Biquad& f : filters_) f.reset();
    counter_ = 0;
}

void Filter::design(double frequencyHz, double q, double gainDb) noexcept {
    for (Biquad& f : filters_) f.design(params_.type, sampleRate_, frequencyHz, q, gainDb);
    designedFrequency_ = frequencyHz;
    designedQ_ = q;
    designedGain_ = gainDb;
}

void Filter::process(float* const* channels, int numChannels, int numFrames) noexcept {
    const int nch = std::min(numChannels, static_cast<int>(filters_.size()));
    for (int i = 0; i < numFrames; ++i) {
        const double frequency = frequency_.next();
        const double q = q_.next();
        const double gainDb = gainDb_.next();
        const auto output = static_cast<float>(output_.next());
        if (counter_++ % kDesignEvery == 0 &&
            (frequency != designedFrequency_ || q != designedQ_ || gainDb != designedGain_))
            design(frequency, q, gainDb);
        for (int c = 0; c < nch; ++c)
            channels[c][i] = output * filters_[static_cast<std::size_t>(c)].process(channels[c][i]);
    }
}

}  // namespace klubbot
