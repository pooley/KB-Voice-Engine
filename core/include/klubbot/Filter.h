#pragma once
#include <vector>

#include "klubbot/Module.h"
#include "klubbot/util/Biquad.h"
#include "klubbot/util/SmoothedValue.h"

namespace klubbot {

/// Réglages du filtre.
struct FilterParams {
    Biquad::Type type = Biquad::Type::HighPass;
    double frequencyHz = 1000.0;  ///< fréquence de coupure ou centrale, en Hz
    double q = 0.7071;            ///< facteur de qualité (0,7071 = Butterworth)
    double gainDb = 0.0;          ///< gain au centre (cloche) ou au-dessus de la fréquence (étagère), en dB
    double outputDb = 0.0;        ///< gain de sortie, en dB
};

/// Filtre : un biquad (passe-haut, passe-bas, passe-bande ou cloche) suivi d'un gain de sortie.
/// Sert de coupe-bas pour une voix, de filtre « radio », de correction de timbre.
///
/// Fréquence, Q et gains changent sans clic : ils sont lissés échantillon par échantillon et les
/// coefficients sont recalculés tous les 32 échantillons, sur une horloge interne indépendante du
/// découpage de l'hôte. Linéaire à réglages fixes, sans latence.
class Filter final : public Module {
public:
    /// Nouveaux réglages, rejoints en douceur (fil audio, entre deux process()).
    /// Changer de type de filtre pendant le traitement peut produire un clic : c'est un choix de preset.
    void setParams(const FilterParams& params) noexcept;
    const FilterParams& params() const noexcept { return params_; }

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(float* const* channels, int numChannels, int numFrames) noexcept override;

private:
    void design(double frequencyHz, double q, double gainDb) noexcept;

    FilterParams params_;
    double sampleRate_ = 44100.0;
    SmoothedValue frequency_, q_, gainDb_, output_;
    double designedFrequency_ = 0.0, designedQ_ = 0.0, designedGain_ = 0.0;
    std::vector<Biquad> filters_;  ///< un par canal
    unsigned counter_ = 0;
};

}  // namespace klubbot
