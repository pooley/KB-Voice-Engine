#include "klubbot/Compressor.h"

#include <algorithm>
#include <cmath>

namespace klubbot {

namespace {
constexpr double kAmountSmoothingSeconds = 0.02;

/// Coefficient d'un lissage exponentiel de constante de temps `ms`, à la cadence `rate` (Hz).
double smoothingCoefficient(double ms, double rate) {
    return std::exp(-1.0 / (std::max(ms, 1e-3) * 1e-3 * rate));
}
}  // namespace

void Compressor::setParams(const CompressorParams& params) noexcept {
    params_ = params;
    params_.points = std::clamp(params.points, 0, CompressorParams::kMaxPoints);
    params_.fastShare = std::clamp(params.fastShare, 0.0, 1.0);
    amount_.setTarget(std::clamp(params.amount, 0.0, 1.0));
    updateCoefficients();
}

void Compressor::updateCoefficients() noexcept {
    const double rate = sampleRate_ / kBlock;  // cadence de la détection et du lissage
    detectorRelease_ = smoothingCoefficient(params_.detectorReleaseMs, rate);
    attack_ = smoothingCoefficient(params_.attackMs, rate);
    fastRelease_ = smoothingCoefficient(params_.fastReleaseMs, rate);
    slowRelease_ = smoothingCoefficient(params_.slowReleaseMs, rate);
}

void Compressor::prepare(const ProcessSpec& spec) {
    sampleRate_ = spec.sampleRate;
    channels_ = std::max(1, spec.numChannels);
    delay_.assign(static_cast<std::size_t>(channels_ * kBlock), 0.0f);
    amount_.prepare(sampleRate_ / kBlock, kAmountSmoothingSeconds);
    setParams(params_);
    reset();
}

void Compressor::reset() noexcept {
    std::fill(delay_.begin(), delay_.end(), 0.0f);
    amount_.snap(amount_.target());
    detector_ = 0.0;
    fast_ = slow_ = curveGain(-1000.0);  // départ au repos : gain du silence
    gainPrevious_ = gainCurrent_ = static_cast<float>(std::pow(10.0, amount_.current() * fast_ / 20.0));
    blockPeak_ = 0.0;
    position_ = 0;
}

double Compressor::curveGain(double levelDb) const noexcept {
    const int n = params_.points;
    if (n == 0) return 0.0;
    const auto& lv = params_.levelDb;
    const auto& g = params_.gainDb;
    if (levelDb <= lv[0]) return g[0];
    for (int k = 1; k < n; ++k) {
        const auto ku = static_cast<std::size_t>(k);
        if (levelDb <= lv[ku]) {
            const double t = (levelDb - lv[ku - 1]) / (lv[ku] - lv[ku - 1]);
            return g[ku - 1] + t * (g[ku] - g[ku - 1]);
        }
    }
    return g[static_cast<std::size_t>(n - 1)];
}

void Compressor::controlStep() noexcept {
    detector_ = blockPeak_ > detector_ ? blockPeak_ : detector_ * detectorRelease_;
    blockPeak_ = 0.0;
    const double target = curveGain(20.0 * std::log10(detector_ + 1e-12));
    const double w = params_.fastShare;
    if (target < w * fast_ + (1.0 - w) * slow_) {  // plus de réduction : attaque sur les deux parts
        fast_ = target + (fast_ - target) * attack_;
        slow_ = target + (slow_ - target) * attack_;
    } else {
        fast_ = target + (fast_ - target) * fastRelease_;
        slow_ = target + (slow_ - target) * slowRelease_;
    }
    const double gainDb = amount_.next() * (w * fast_ + (1.0 - w) * slow_);
    gainPrevious_ = gainCurrent_;
    gainCurrent_ = static_cast<float>(std::pow(10.0, gainDb / 20.0));
}

void Compressor::process(float* const* channels, int numChannels, int numFrames) noexcept {
    const int nch = std::min(numChannels, channels_);
    constexpr float kStep = 1.0f / static_cast<float>(kBlock);
    for (int i = 0; i < numFrames; ++i) {
        // Sortie : l'échantillon d'il y a 8 pas, au gain calculé pour sa tranche (interpolé depuis la précédente).
        const float gain = gainPrevious_ + (gainCurrent_ - gainPrevious_) * kStep * static_cast<float>(position_ + 1);
        for (int c = 0; c < nch; ++c) {
            float& slot = delay_[static_cast<std::size_t>(c * kBlock + position_)];
            const float x = channels[c][i];
            channels[c][i] = slot * gain;
            slot = x;
            blockPeak_ = std::max(blockPeak_, static_cast<double>(std::fabs(x)));
        }
        if (++position_ == kBlock) {
            position_ = 0;
            controlStep();
        }
    }
}

}  // namespace klubbot
