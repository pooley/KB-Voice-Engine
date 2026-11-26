#include "klubbot/PitchCorrector.h"

#include <algorithm>
#include <cmath>

namespace klubbot {

namespace {
constexpr double kForgetSeconds = 0.3;  // silence au-delà duquel la note en cours est oubliée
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
    updateCoefficient();
}

void PitchCorrector::updateCoefficient() noexcept {
    coefficient_ = params_.smoothingMs > 0.0 ? std::exp(-1.0 / (params_.smoothingMs * 1e-3 * rate_)) : 0.0;
}

void PitchCorrector::reset() noexcept {
    offset_ = target_ = 0.0;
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
        if (++unvoicedRun_ > static_cast<int>(kForgetSeconds * rate_)) {
            hasNote_ = false;
            target_ = 0.0;
        }
    } else {
        unvoicedRun_ = 0;
        double deviation;
        if (params_.monotoneMidi >= 0) {
            deviation = midi - params_.monotoneMidi;
        } else {
            if (!hasNote_ || std::fabs(midi - note_) > params_.snapMaxSemitones) {
                note_ = nearestAllowed(midi);
                hasNote_ = true;
            }
            deviation = midi - note_;
            if (std::fabs(deviation) <= params_.snapMinSemitones) deviation = 0.0;  // zone libre
        }
        target_ = -params_.amount * deviation;
    }
    offset_ = target_ + (offset_ - target_) * coefficient_;
    return offset_;
}

}  // namespace klubbot
