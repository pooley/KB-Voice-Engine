#pragma once
#include <vector>

#include "klubbot/Module.h"
#include "klubbot/util/FractionalDelay.h"
#include "klubbot/util/SmoothedValue.h"

namespace klubbot {

/// Réglages du résonateur.
struct ResonatorParams {
    double frequencyHz = 119.587;  ///< fondamentale de la résonance, en Hz
    bool oddHarmonics = true;      ///< true : harmoniques impaires seulement ; false : toutes les harmoniques
    double feedback = 0.76839;     ///< 0..0,999 : gain de la boucle ; plus il est haut, plus la résonance dure
    double dry = 0.30735;          ///< gain du signal d'origine
    double wet = 0.76383;          ///< gain de la partie résonante
};

/// Résonateur en peigne : le signal repasse dans une boucle retardée qui fait sonner une fondamentale
/// et ses harmoniques (timbre métallique, « boîte de conserve »).
///
///   e = boucle retardée de D échantillons (interpolation d'Hermite)
///   s = x - feedback·e  (harmoniques impaires, D = fs / (2·f))   ou   x + feedback·e  (toutes, D = fs / f)
///   y = dry·x + wet·e
///
/// Linéaire, sans latence ; le retard suit la fréquence d'échantillonnage, donc le timbre est le même à
/// 44,1, 48 ou 96 kHz. Changer oddHarmonics pendant le traitement peut produire un clic : c'est un choix
/// de preset, pas un réglage à automatiser.
class Resonator final : public Module {
public:
    static constexpr double kMinFrequencyHz = 20.0;

    /// Nouveaux réglages, rejoints en douceur (fil audio, entre deux process()).
    void setParams(const ResonatorParams& params) noexcept;
    const ResonatorParams& params() const noexcept { return params_; }

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(float* const* channels, int numChannels, int numFrames) noexcept override;

private:
    ResonatorParams params_;
    double sampleRate_ = 44100.0;
    double maxDelay_ = 2.0;
    SmoothedValue frequency_, feedback_, dry_, wet_;
    std::vector<FractionalDelay> delays_;  ///< une boucle par canal
};

}  // namespace klubbot
