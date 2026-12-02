#include "kbve/DeEsser.h"

#include <algorithm>
#include <cmath>

namespace kbve {

namespace {
constexpr double kQ = DeEsser::kDetectorQ;
constexpr double kRedesignDb = 0.01;  // écart de réduction au-delà duquel les étagères sont recalculées
constexpr double kFrequencySmoothingSeconds = 0.02;  // la fréquence glisse vers sa nouvelle valeur : pas de clic

double smoothingCoefficient(double ms, double rate) {
    return std::exp(-1.0 / (std::max(ms, 1e-3) * 1e-3 * rate));
}
}  // namespace

void DeEsser::setParams(const DeEsserParams& params) noexcept {
    params_.frequencyHz = std::clamp(params.frequencyHz, 2000.0, 12000.0);
    params_.thresholdDb = std::clamp(params.thresholdDb, -60.0, 0.0);
    params_.rangeDb = std::clamp(params.rangeDb, 0.0, 24.0);
    frequency_.setTarget(params_.frequencyHz);  // rejointe tranche par tranche (controlStep)
}

void DeEsser::prepare(const ProcessSpec& spec) {
    sampleRate_ = spec.sampleRate;
    channels_ = std::max(1, spec.numChannels);
    shelves_.assign(static_cast<std::size_t>(channels_), Biquad());
    const double rate = sampleRate_ / kBlock;  // cadence de la détection et du lissage
    attack_ = smoothingCoefficient(kAttackMs, rate);
    release_ = smoothingCoefficient(kReleaseMs, rate);
    frequency_.prepare(rate, kFrequencySmoothingSeconds);
    reset();
}

void DeEsser::reset() noexcept {
    frequency_.snap(params_.frequencyHz);
    detector_.design(Biquad::Type::HighPass, sampleRate_, frequency_.current(), kQ);
    detector_.reset();
    for (Biquad& b : shelves_) b.reset();
    blockPeak_ = 0.0;
    reduction_ = 0.0;
    designed_ = 0.0;
    designShelves();
    position_ = 0;
}

double DeEsser::reductionFor(double bandPeakDb, const DeEsserParams& params) noexcept {
    if (params.rangeDb <= 0.0) return 0.0;
    const double slope = 1.0 - 1.0 / kRatio;
    const double over = bandPeakDb - params.thresholdDb;
    double r = 0.0;
    if (over >= 0.5 * kKneeDb) {
        r = slope * over;
    } else if (over > -0.5 * kKneeDb) {
        const double x = over + 0.5 * kKneeDb;
        r = slope * x * x / (2.0 * kKneeDb);
    }
    return std::min(r, params.rangeDb);
}

void DeEsser::designShelves() noexcept {
    for (Biquad& b : shelves_) b.design(Biquad::Type::HighShelf, sampleRate_, frequency_.current(), kQ, -designed_);
}

void DeEsser::controlStep() noexcept {
    bool redesign = false;
    if (frequency_.current() != frequency_.target()) {
        // Fréquence qui glisse : détection et étagères suivent, tranche par tranche ; arrivée exacte sur la cible.
        frequency_.nextSettled();
        detector_.design(Biquad::Type::HighPass, sampleRate_, frequency_.current(), kQ);
        redesign = true;
    }
    const double target = reductionFor(20.0 * std::log10(blockPeak_ + 1e-12), params_);
    blockPeak_ = 0.0;
    reduction_ = target + (reduction_ - target) * (target > reduction_ ? attack_ : release_);
    if (target == 0.0 && reduction_ < 1e-4) reduction_ = 0.0;  // retour fini : sortie de nouveau identique à l'entrée
    if (std::fabs(reduction_ - designed_) > kRedesignDb || (reduction_ == 0.0 && designed_ != 0.0)) {
        designed_ = reduction_;
        redesign = true;
    }
    if (redesign) designShelves();
}

void DeEsser::process(float* const* channels, int numChannels, int numFrames) noexcept {
    const int nch = std::min(numChannels, channels_);
    if (nch <= 0) return;
    const int front = std::min(nch, 2);  // détection sur la paire avant (voir DeEsser.h)
    const float share = 1.0f / static_cast<float>(front);
    for (int i = 0; i < numFrames; ++i) {
        float mono = 0.0f;
        for (int c = 0; c < front; ++c) mono += channels[c][i];
        blockPeak_ = std::max(blockPeak_, static_cast<double>(std::fabs(detector_.process(mono * share))));
        const bool reducing = designed_ != 0.0;
        for (int c = 0; c < nch; ++c) {
            const float y = shelves_[static_cast<std::size_t>(c)].process(channels[c][i]);
            if (reducing) channels[c][i] = y;
        }
        if (++position_ == kBlock) {
            position_ = 0;
            controlStep();
        }
    }
}

}  // namespace kbve
