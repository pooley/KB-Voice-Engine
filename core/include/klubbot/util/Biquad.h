#pragma once
#include <algorithm>
#include <cmath>

namespace klubbot {

/// Filtre biquadratique : formules classiques des égaliseurs (transformation bilinéaire avec
/// précompensation de la fréquence), calcul en double précision, forme directe transposée II.
/// La double précision garde une réponse exacte même pour une coupure très basse (pôles proches de 1).
/// Sans état initial, un silence en entrée reste un silence.
class Biquad {
public:
    enum class Type { HighPass, LowPass, BandPass, Peak, HighShelf };

    /// Calcule les coefficients. q : facteur de qualité (0,7071 = Butterworth) ; gainDb : cloche et étagère
    /// seulement (étagère d'aigus : gain au-dessus de la fréquence, moitié du gain à la fréquence).
    void design(Type type, double sampleRate, double frequencyHz, double q, double gainDb = 0.0) noexcept {
        constexpr double kPi = 3.14159265358979323846;
        const double f = std::clamp(frequencyHz, 1.0, 0.49 * sampleRate);
        const double w0 = 2.0 * kPi * f / sampleRate;
        const double cw = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * std::max(q, 0.01));
        double b0, b1, b2, a0, a1, a2;
        switch (type) {
            case Type::HighPass:
                b0 = (1.0 + cw) / 2.0; b1 = -(1.0 + cw); b2 = b0;
                a0 = 1.0 + alpha; a1 = -2.0 * cw; a2 = 1.0 - alpha;
                break;
            case Type::LowPass:
                b0 = (1.0 - cw) / 2.0; b1 = 1.0 - cw; b2 = b0;
                a0 = 1.0 + alpha; a1 = -2.0 * cw; a2 = 1.0 - alpha;
                break;
            case Type::BandPass:  // gain de 0 dB au centre
                b0 = alpha; b1 = 0.0; b2 = -alpha;
                a0 = 1.0 + alpha; a1 = -2.0 * cw; a2 = 1.0 - alpha;
                break;
            case Type::HighShelf: {
                const double a = std::pow(10.0, gainDb / 40.0);
                const double k = 2.0 * std::sqrt(a) * alpha;
                b0 = a * ((a + 1.0) + (a - 1.0) * cw + k);
                b1 = -2.0 * a * ((a - 1.0) + (a + 1.0) * cw);
                b2 = a * ((a + 1.0) + (a - 1.0) * cw - k);
                a0 = (a + 1.0) - (a - 1.0) * cw + k;
                a1 = 2.0 * ((a - 1.0) - (a + 1.0) * cw);
                a2 = (a + 1.0) - (a - 1.0) * cw - k;
                break;
            }
            case Type::Peak:
            default: {
                const double a = std::pow(10.0, gainDb / 40.0);
                b0 = 1.0 + alpha * a; b1 = -2.0 * cw; b2 = 1.0 - alpha * a;
                a0 = 1.0 + alpha / a; a1 = -2.0 * cw; a2 = 1.0 - alpha / a;
                break;
            }
        }
        b0_ = b0 / a0; b1_ = b1 / a0; b2_ = b2 / a0; a1_ = a1 / a0; a2_ = a2 / a0;
    }

    void reset() noexcept { s1_ = s2_ = 0.0; }

    float process(float x) noexcept {
        const double in = x;
        const double y = b0_ * in + s1_;
        s1_ = b1_ * in - a1_ * y + s2_;
        s2_ = b2_ * in - a2_ * y;
        return static_cast<float>(y);
    }

private:
    double b0_ = 1.0, b1_ = 0.0, b2_ = 0.0, a1_ = 0.0, a2_ = 0.0;
    double s1_ = 0.0, s2_ = 0.0;
};

}  // namespace klubbot
