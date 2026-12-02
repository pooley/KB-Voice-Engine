#pragma once
#include <cmath>
#include <limits>
#include <vector>

#include "kbve/Module.h"
#include "kbve/util/SmoothedValue.h"

namespace kbve {

/// Réglages du bitcrusher.
struct BitcrusherParams {
    double rateHz = 8000.0;  ///< fréquence d'échantillonnage simulée (maintien d'échantillon), en Hz
    double bits = 8.0;       ///< résolution simulée, 1..24 bits (valeurs fractionnaires possibles)
    double mix = 1.0;        ///< 0..1 : dosage entre le signal d'origine et le signal dégradé
};

/// Bitcrusher : résolution réduite (quantification) et fréquence d'échantillonnage réduite (chaque valeur
/// est tenue jusqu'au pas suivant), comme les voix de synthèse et les consoles des années 80.
/// Le repliement (aliasing) est voulu : c'est le grain recherché. La cadence de maintien suit une horloge
/// interne, indépendante du découpage de l'hôte ; un silence reste un silence.
class Bitcrusher final : public Module {
public:
    const char* id() const noexcept override { return "bitcrusher"; }
    void setParams(const BitcrusherParams& params) noexcept;

    /// Écart entre deux niveaux de quantification, sur [-1, 1], pour une résolution en bits.
    static double quantizationStep(double bits) noexcept { return std::exp2(1.0 - bits); }
    /// Nombre de niveaux de quantification sur [-1, 1] pour une résolution en bits.
    static double levelCount(double bits) noexcept { return std::exp2(bits); }

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(float* const* channels, int numChannels, int numFrames) noexcept override;

private:
    /// Coupé (dosage à zéro, lissage terminé), le module laisse passer la voix sans calculer. Il repart de
    /// son état de départ quand on le rallume, sous la montée du dosage (restart : tout sauf le dosage).
    void restart() noexcept;
    BitcrusherParams params_;
    double sampleRate_ = 44100.0;
    double phase_ = 1.0;  ///< avance vers le prochain échantillon tenu (prise quand elle atteint 1)
    SmoothedValue rate_, bits_, mix_;
    std::vector<float> held_;  ///< valeur tenue, par canal
    double stepBits_ = std::numeric_limits<double>::quiet_NaN();  ///< résolution du dernier calcul de step_
    double step_ = 1.0;        ///< pas de quantification sur [-1, 1]
};

}  // namespace kbve
