#include "kbve/PitchCorrector.h"

#include <algorithm>
#include <cmath>

namespace kbve {

namespace {
constexpr double kForgetSeconds = 0.3;  // silence au-delà duquel la note en cours est oubliée
constexpr double kMeanSeconds = 3.0;    // hauteur moyenne de la voix : moyenne glissante sur quelques secondes
}

void PitchCorrector::prepare(double updateRateHz) noexcept {
    rate_ = std::max(1.0, updateRateHz);
    updateCoefficient();
    reset();
}

void PitchCorrector::setParams(const CorrectionParams& params) noexcept {
    params_ = params;
    params_.amount = std::clamp(params.amount, 0.0, 1.0);
    params_.snapMinSemitones = std::max(0.0, params.snapMinSemitones);
    params_.snapMaxSemitones = std::max(params_.snapMinSemitones, params.snapMaxSemitones);
    params_.intonation = std::clamp(params.intonation, 0.0, 3.0);
    params_.syllableGapMs = std::max(0.0, params.syllableGapMs);
    updateCoefficient();
}

void PitchCorrector::updateCoefficient() noexcept {
    coefficient_ = params_.smoothingMs > 0.0 ? std::exp(-1.0 / (params_.smoothingMs * 1e-3 * rate_)) : 0.0;
    meanCoefficient_ = std::exp(-1.0 / (kMeanSeconds * rate_));
}

void PitchCorrector::reset() noexcept {
    offset_ = target_ = 0.0;
    mean_ = 0.0;
    hasMean_ = false;
    hasNote_ = false;
    unvoicedRun_ = 0;
}

int PitchCorrector::nearestAllowed(double midi) const noexcept {
    const unsigned allowed = params_.allowedNotes & 0xFFFu;
    const int center = static_cast<int>(std::lround(midi));
    if (allowed == 0u) return center;
    int best = center;
    double bestDistance = 1e9;
    for (int candidate = center - 6; candidate <= center + 6; ++candidate) {
        const int pitchClass = ((candidate % 12) + 12) % 12;
        if (!(allowed & (1u << pitchClass))) continue;
        const double distance = std::fabs(midi - candidate);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = candidate;
        }
    }
    return best;
}

double PitchCorrector::update(bool voiced, double midi) noexcept {
    if (!voiced) {
        if (unvoicedRun_ < 0x3FFFFFFF) ++unvoicedRun_;  // borné : un très long silence ne déborde pas
        if (unvoicedRun_ > static_cast<int>(kForgetSeconds * rate_)) {
            hasNote_ = false;
            target_ = 0.0;
        }
    } else {
        if (params_.syllableGapMs > 0.0 && unvoicedRun_ >= params_.syllableGapMs * 1e-3 * rate_) hasNote_ = false;
        unvoicedRun_ = 0;
        double deviation;
        double expressive = midi;  // hauteur visée avant correction : intonation amplifiée autour de la moyenne
        if (params_.monotoneMidi >= 0) {
            deviation = midi - params_.monotoneMidi;
        } else {
            mean_ = hasMean_ ? midi + (mean_ - midi) * meanCoefficient_ : midi;
            hasMean_ = true;
            expressive = mean_ + params_.intonation * (midi - mean_);
            // Nouvelle note : aucune en cours, voix trop éloignée de la note tenue, ou note tenue qui n'est plus
            // permise (réglage changé en cours de syllabe : appliqué tout de suite, pas à la syllabe suivante).
            if (!hasNote_ || std::fabs(expressive - note_) > params_.snapMaxSemitones || nearestAllowed(note_) != note_) {
                note_ = nearestAllowed(expressive);
                hasNote_ = true;
            }
            deviation = expressive - note_;
            if (std::fabs(deviation) <= params_.snapMinSemitones) deviation = 0.0;  // zone libre
        }
        target_ = (expressive - midi) - params_.amount * deviation;
    }
    offset_ = target_ + (offset_ - target_) * coefficient_;
    return offset_;
}

}  // namespace kbve
