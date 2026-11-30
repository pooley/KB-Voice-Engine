#include "kbve/util/PitchDetector.h"

#include <algorithm>
#include <cmath>

namespace kbve {

namespace {
constexpr double kAnalysisRateHz = 11025.0;  // cadence visée après décimation
constexpr double kWindowSeconds = 0.012;     // fenêtre d'analyse : 12 ms
constexpr double kLowPassHz = 2500.0;        // au-delà, les harmoniques n'aident plus à trouver la fondamentale
constexpr double kThreshold = 0.15;          // seuil absolu de la fonction YIN normalisée
constexpr double kSilenceRms = 0.001;        // -60 dBFS : en dessous, rien n'est voisé
}  // namespace

void PitchDetector::prepare(double sampleRate, double minHz, double maxHz, int hopSamples) {
    decimation_ = std::max(1, static_cast<int>(std::lround(sampleRate / kAnalysisRateHz)));
    const double rate = sampleRate / decimation_;
    hop_ = std::max(1, hopSamples);
    window_ = std::max(16, static_cast<int>(std::lround(kWindowSeconds * rate)));
    tauMin_ = std::max(2, static_cast<int>(std::floor(rate / maxHz)));
    tauMax_ = static_cast<int>(std::ceil(rate / minHz)) + 1;
    const double cutoff = std::min(kLowPassHz, 0.4 * rate);
    lowPass1_.design(Biquad::Type::LowPass, sampleRate, cutoff, 0.70710678118654752440);
    lowPass2_.design(Biquad::Type::LowPass, sampleRate, cutoff, 0.70710678118654752440);
    std::size_t size = 1;
    while (size < static_cast<std::size_t>(window_ + tauMax_ + 8)) size <<= 1;
    ring_.assign(size, 0.0f);
    mask_ = size - 1;
    yin_.assign(static_cast<std::size_t>(tauMax_ + 2), 0.0);
    span_.assign(static_cast<std::size_t>(window_ + tauMax_ + 1), 0.0);
    reset();
}

void PitchDetector::reset() noexcept {
    lowPass1_.reset();
    lowPass2_.reset();
    std::fill(ring_.begin(), ring_.end(), 0.0f);
    written_ = 0;
    phase_ = 0;
    received_ = 0;
}

bool PitchDetector::push(float x, long long time, Estimate& out) noexcept {
    const float y = lowPass2_.process(lowPass1_.process(x));
    if (++phase_ == decimation_) {
        phase_ = 0;
        ring_[written_ & mask_] = y;
        ++written_;
    }
    if (++received_ % hop_ != 0) return false;
    if (written_ < static_cast<std::size_t>(window_ + tauMax_ + 1)) return false;
    analyze(time, out);
    return true;
}

void PitchDetector::analyze(long long time, Estimate& out) noexcept {
    const std::size_t span = static_cast<std::size_t>(window_ + tauMax_ + 1);
    const std::size_t start = written_ - span;
    for (std::size_t k = 0; k < span; ++k) span_[k] = static_cast<double>(ring_[(start + k) & mask_]);
    const double* x = span_.data();

    // Sans période trouvée, l'estimation est datée au milieu de la plage ; sinon au milieu de la zone
    // réellement comparée (fenêtre + une période), qui commence au début de la plage.
    const long long startTime = time - static_cast<long long>(span) * decimation_;
    out.centerTime = startTime + static_cast<long long>(span) * decimation_ / 2;
    out.voiced = false;
    out.periodSamples = 0.0;

    double energy = 0.0;
    for (int j = 0; j < window_; ++j) energy += x[j] * x[j];
    if (std::sqrt(energy / window_) < kSilenceRms) return;

    // Fonction de différence d(τ), puis normalisation cumulée : d'(τ) = d(τ)·τ / Σ_{k≤τ} d(k).
    double cumulative = 0.0;
    yin_[0] = 1.0;
    for (int tau = 1; tau <= tauMax_; ++tau) {
        double d = 0.0;
        const double* y = x + tau;
        for (int j = 0; j < window_; ++j) {
            const double e = x[j] - y[j];
            d += e * e;
        }
        cumulative += d;
        yin_[static_cast<std::size_t>(tau)] = cumulative > 0.0 ? d * tau / cumulative : 1.0;
    }

    // Première période sous le seuil, puis jusqu'au fond de ce creux.
    int best = -1;
    for (int tau = tauMin_; tau < tauMax_; ++tau) {
        if (yin_[static_cast<std::size_t>(tau)] < kThreshold) {
            while (tau + 1 < tauMax_ && yin_[static_cast<std::size_t>(tau + 1)] < yin_[static_cast<std::size_t>(tau)]) ++tau;
            best = tau;
            break;
        }
    }
    if (best < 0) return;

    // Interpolation parabolique autour du minimum : précision bien meilleure qu'un échantillon décimé.
    const double a = yin_[static_cast<std::size_t>(best - 1)];
    const double b = yin_[static_cast<std::size_t>(best)];
    const double c = yin_[static_cast<std::size_t>(best + 1)];
    const double den = a - 2.0 * b + c;
    const double shift = den > 0.0 ? std::clamp(0.5 * (a - c) / den, -0.5, 0.5) : 0.0;
    out.voiced = true;
    out.periodSamples = (best + shift) * decimation_;
    out.centerTime = startTime + static_cast<long long>((window_ + best + shift) * decimation_ / 2.0);
}

}  // namespace kbve
