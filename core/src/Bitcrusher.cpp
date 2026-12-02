#include "kbve/Bitcrusher.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace kbve {

namespace {
constexpr double kSmoothingSeconds = 0.02;
}

void Bitcrusher::setParams(const BitcrusherParams& params) noexcept {
    params_ = params;
    rate_.setTarget(std::max(50.0, params.rateHz));
    bits_.setTarget(std::clamp(params.bits, 1.0, 24.0));
    mix_.setTarget(std::clamp(params.mix, 0.0, 1.0));
}

void Bitcrusher::prepare(const ProcessSpec& spec) {
    sampleRate_ = spec.sampleRate;
    for (SmoothedValue* s : {&rate_, &bits_, &mix_}) s->prepare(sampleRate_, kSmoothingSeconds);
    held_.assign(static_cast<std::size_t>(std::max(1, spec.numChannels)), 0.0f);
    setParams(params_);
    reset();
}

void Bitcrusher::reset() noexcept {
    mix_.snap(mix_.target());
    restart();
}

void Bitcrusher::restart() noexcept {
    for (SmoothedValue* s : {&rate_, &bits_}) s->snap(s->target());
    std::fill(held_.begin(), held_.end(), 0.0f);
    phase_ = 1.0;  // premier échantillon pris tout de suite
}

void Bitcrusher::process(float* const* channels, int numChannels, int numFrames) noexcept {
    const int nch = std::min(numChannels, static_cast<int>(held_.size()));
    for (int i = 0; i < numFrames; ++i) {
        if (mix_.current() == 0.0) {
            if (mix_.target() == 0.0) continue;  // coupé : la voix telle quelle
            restart();
        }
        const double increment = std::min(1.0, rate_.next() / sampleRate_);
        const double bits = bits_.next();
        if (bits != stepBits_) {  // pas de quantification sur [-1, 1], recalculé quand la résolution bouge
            stepBits_ = bits;
            step_ = quantizationStep(bits);
        }
        const double step = step_;
        const auto mix = static_cast<float>(mix_.nextSettled());
        const bool take = phase_ >= 1.0;
        if (take) phase_ -= std::floor(phase_);
        for (int c = 0; c < nch; ++c) {
            const float x = channels[c][i];
            float& held = held_[static_cast<std::size_t>(c)];
            if (take) held = static_cast<float>(std::round(x / step) * step);
            channels[c][i] = (1.0f - mix) * x + mix * held;  // exact aux deux extrêmes du dosage
        }
        phase_ += increment;
    }
}

}  // namespace kbve
