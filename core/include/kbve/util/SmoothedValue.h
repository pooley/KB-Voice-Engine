#pragma once
#include <cmath>

namespace kbve {

/// Lissage d'un réglage, échantillon par échantillon (filtre exponentiel du premier ordre).
/// Évite les clics quand un réglage change pendant le traitement. Fil audio uniquement.
class SmoothedValue {
public:
    /// timeSeconds : constante de temps (63 % du chemin parcouru) ; 0 = changement immédiat.
    void prepare(double sampleRate, double timeSeconds) noexcept {
        coeff_ = (timeSeconds > 0.0 && sampleRate > 0.0) ? std::exp(-1.0 / (timeSeconds * sampleRate)) : 0.0;
    }

    /// Nouvelle valeur visée : rejointe progressivement par next().
    void setTarget(double value) noexcept { target_ = value; }

    /// Saute directement à la valeur, sans transition (premier réglage, remise à zéro).
    void snap(double value) noexcept { current_ = target_ = value; }

    /// Valeur de l'échantillon courant.
    double next() noexcept {
        current_ = target_ + (current_ - target_) * coeff_;
        return current_;
    }

    /// Comme next(), puis la cible exacte une fois à moins de kSettledEpsilon d'elle (-100 dB, inaudible) : un
    /// dosage ramené à zéro y arrive vraiment, et le module peut cesser de calculer. Décidé échantillon par
    /// échantillon : ne dépend pas du découpage de l'hôte.
    double nextSettled() noexcept {
        next();
        if (std::fabs(current_ - target_) < kSettledEpsilon) current_ = target_;
        return current_;
    }

    /// La valeur et sa cible sont exactement `value` : le lissage est terminé à cette valeur.
    bool restsAt(double value) const noexcept { return current_ == value && target_ == value; }

    double current() const noexcept { return current_; }
    double target() const noexcept { return target_; }

    static constexpr double kSettledEpsilon = 1e-5;

private:
    double coeff_ = 0.0;
    double current_ = 0.0;
    double target_ = 0.0;
};

}  // namespace kbve
