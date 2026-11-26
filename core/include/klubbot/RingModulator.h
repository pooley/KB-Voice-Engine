#pragma once
#include <vector>

#include "klubbot/Module.h"
#include "klubbot/util/Biquad.h"
#include "klubbot/util/SmoothedValue.h"

namespace klubbot {

/// Réglages du modulateur en anneau.
struct RingModulatorParams {
    double frequencyHz = 70.0;  ///< fréquence de la porteuse, en Hz
    double bias = 0.1;          ///< part constante de la porteuse : laisse passer une part du signal d'origine
    double rectify = -0.02;     ///< -1..1 : part de sinus redressé |sin| dans la porteuse (0 = sinus pur)
    double spread = 0.3;        ///< 0..1 : déphasage de la porteuse, ±spread × 90° entre canaux pairs et impairs
    double mix = 1.0;           ///< 0..1 : dosage entre le signal d'origine (0) et le signal modulé (1)
};

/// Modulateur en anneau : le signal est multiplié par une porteuse sinusoïdale.
///
/// Porteuse : c(θ) = bias + (1 - |rectify|)·sin θ + rectify·|sin θ|. Pour un partiel d'entrée à f, la
/// sortie contient f ± la fréquence de porteuse (amplitude (1 - |rectify|)/2 chacune), une part de f
/// (bias + rectify·2/π) et de petites harmoniques paires de la porteuse, dues au redressement.
/// Le canal L (pair) est en avance de spread × 90°, le canal R (impair) en retard d'autant.
///
/// Le signal modulé passe ensuite dans un passe-haut de Butterworth d'ordre 2 à 15 Hz, qui retire le
/// continu et l'infragrave que la multiplication peut créer.
///
/// Latence nulle. L'oscillateur tourne librement, silence compris : même entrée et même phase de départ
/// donnent toujours la même sortie.
class RingModulator final : public Module {
public:
    /// Nouveaux réglages, rejoints en douceur (fil audio, entre deux process()).
    void setParams(const RingModulatorParams& params) noexcept;
    const RingModulatorParams& params() const noexcept { return params_; }

    /// Phase de la porteuse au premier échantillon après reset(), en cycles (pour les comparaisons).
    void setStartPhase(double cycles) noexcept;

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(float* const* channels, int numChannels, int numFrames) noexcept override;

private:
    RingModulatorParams params_;
    double sampleRate_ = 44100.0;
    double phase_ = 0.0;       ///< phase de la porteuse, en cycles (0..1)
    double startPhase_ = 0.0;
    SmoothedValue frequency_, bias_, rectify_, spread_, mix_;
    std::vector<Biquad> highPasses_;  ///< un par canal
};

}  // namespace klubbot
