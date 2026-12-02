#include "kbve/Saturator.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace kbve {

namespace {
constexpr double kSmoothingSeconds = 0.02;
constexpr double kHighPassHz = 15.0;
constexpr double kButterworthQ = 0.70710678118654752440;
constexpr double kLn2 = 0.69314718055994530942;

/// ln cosh(x), sans débordement pour les grandes valeurs.
double logCosh(double x) {
    const double a = std::fabs(x);
    return a + std::log1p(std::exp(-2.0 * a)) - kLn2;
}

/// Pente moyenne de tanh entre u0 et u1 (ADAA d'ordre 1) ; tanh du milieu quand les deux sont proches.
double antialiasedTanh(double u1, double u0) {
    const double d = u1 - u0;
    if (std::fabs(d) < 1e-6) return std::tanh(0.5 * (u1 + u0));
    return (logCosh(u1) - logCosh(u0)) / d;
}
}  // namespace

double Saturator::driveGain(double driveDb) noexcept {
    return std::pow(10.0, std::clamp(driveDb, 0.0, 36.0) / 20.0);
}

double Saturator::biasFor(double asymmetry) noexcept {
    return 0.5 * std::clamp(asymmetry, 0.0, 1.0);
}

double Saturator::transfer(const SaturatorParams& params, double x) noexcept {
    const double drive = driveGain(params.driveDb);
    const double bias = biasFor(params.asymmetry);
    const double mix = std::clamp(params.mix, 0.0, 1.0);
    const double wet = std::pow(10.0, params.outputDb / 20.0) * (std::tanh(drive * x + bias) - std::tanh(bias));
    return (1.0 - mix) * x + mix * wet;
}

void Saturator::setParams(const SaturatorParams& params) noexcept {
    params_ = params;
    drive_.setTarget(driveGain(params.driveDb));
    bias_.setTarget(biasFor(params.asymmetry));
    mix_.setTarget(std::clamp(params.mix, 0.0, 1.0));
    output_.setTarget(std::pow(10.0, params.outputDb / 20.0));
}

void Saturator::prepare(const ProcessSpec& spec) {
    sampleRate_ = spec.sampleRate;
    for (SmoothedValue* s : {&drive_, &bias_, &mix_, &output_}) s->prepare(sampleRate_, kSmoothingSeconds);
    const auto n = static_cast<std::size_t>(std::max(1, spec.numChannels));
    previous_.assign(n, 0.0);
    highPasses_.assign(n, Biquad{});
    for (Biquad& hp : highPasses_) hp.design(Biquad::Type::HighPass, sampleRate_, kHighPassHz, kButterworthQ);
    setParams(params_);
    reset();
}

void Saturator::reset() noexcept {
    mix_.snap(mix_.target());
    restart();
}

void Saturator::restart() noexcept {
    for (SmoothedValue* s : {&drive_, &bias_, &output_}) s->snap(s->target());
    std::fill(previous_.begin(), previous_.end(), bias_.current());
    for (Biquad& hp : highPasses_) hp.reset();
}

void Saturator::process(float* const* channels, int numChannels, int numFrames) noexcept {
    const int nch = std::min(numChannels, static_cast<int>(previous_.size()));
    for (int i = 0; i < numFrames; ++i) {
        if (mix_.current() == 0.0) {
            if (mix_.target() == 0.0) continue;  // coupé : la voix telle quelle
            restart();
        }
        const double drive = drive_.next();
        const double bias = bias_.next();
        const auto mix = static_cast<float>(mix_.nextSettled());
        const double output = output_.next();
        if (bias != centerBias_) {  // sortie de la courbe pour une entrée nulle, recalculée quand la pente bouge
            centerBias_ = bias;
            center_ = std::tanh(bias);
        }
        const double center = center_;
        for (int c = 0; c < nch; ++c) {
            const auto cu = static_cast<std::size_t>(c);
            const float x = channels[c][i];
            const double u = drive * x + bias;
            const double shaped = antialiasedTanh(u, previous_[cu]) - center;
            previous_[cu] = u;
            const float wet = static_cast<float>(output) * highPasses_[cu].process(static_cast<float>(shaped));
            channels[c][i] = (1.0f - mix) * x + mix * wet;  // exact aux deux extrêmes du dosage
        }
    }
}

}  // namespace kbve
