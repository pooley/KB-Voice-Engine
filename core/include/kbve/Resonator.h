#pragma once
#include <vector>

#include "kbve/Module.h"
#include "kbve/util/FractionalDelay.h"
#include "kbve/util/SmoothedValue.h"

namespace kbve {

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
    const char* id() const noexcept override { return "resonator"; }
    static constexpr double kMinFrequencyHz = 20.0;

    /// Nouveaux réglages, rejoints en douceur (fil audio, entre deux process()).
    void setParams(const ResonatorParams& params) noexcept;

    /// Durée d'un tour de boucle, en échantillons : une période de `frequencyHz`, une demi-période en harmoniques
    /// impaires (la boucle est alors inversée). Avec sampleRate = 1, en secondes.
    static double loopSamples(double frequencyHz, bool oddHarmonics, double sampleRate) noexcept {
        const double period = sampleRate / frequencyHz;
        return oddHarmonics ? 0.5 * period : period;
    }
    /// Durée pendant laquelle les résonances sonnent, en secondes : jusqu'à ce qu'elles soient descendues de 60 dB.
    /// 0 sans résonance (renvoi ou fréquence nuls).
    static double ringSeconds(const ResonatorParams& params) noexcept;

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(float* const* channels, int numChannels, int numFrames) noexcept override;

private:
    /// Coupé (voix entière, résonance à zéro, lissage terminé), le module laisse passer la voix sans calculer. Il repart de
    /// son état de départ quand on le rallume, sous la montée du dosage (restart : tout sauf le dosage).
    void restart() noexcept;
    ResonatorParams params_;
    double sampleRate_ = 44100.0;
    double maxDelay_ = 2.0;
    SmoothedValue frequency_, feedback_, dry_, wet_;
    std::vector<FractionalDelay> delays_;  ///< une boucle par canal
};

}  // namespace kbve
