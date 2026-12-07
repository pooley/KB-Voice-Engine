#pragma once
#include <cmath>
#include <vector>

#include "kbve/Module.h"
#include "kbve/util/Biquad.h"
#include "kbve/util/SmoothedValue.h"

namespace kbve {

/// Réglages du modulateur en anneau.
struct RingModulatorParams {
    double frequencyHz = 70.0;  ///< fréquence de la porteuse, en Hz
    double bias = 0.1;          ///< part constante de la porteuse : laisse passer une part du signal d'origine
    double rectify = -0.02;     ///< -1..1 : part de sinus redressé |sin| dans la porteuse (0 = sinus pur)
    double spread = 0.3;        ///< 0..1 : déphasage de la porteuse, ±spread × 90° entre canaux pairs et impairs
    double mix = 1.0;           ///< 0..1 : dosage entre le signal d'origine (0) et le signal modulé (1)
    double trackRatio = 0.0;    ///< 0 : porteuse fixe ; > 0 : porteuse = trackRatio × fondamentale de la voix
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
/// Porteuse suiveuse (trackRatio > 0) : sa fréquence suit la fondamentale de la voix lue sur le bus de
/// hauteur (rempli par le module de hauteur placé avant), avec un glissement de 20 ms. Les raies créées
/// tombent alors sur des harmoniques ou sous-harmoniques de la voix : son synthétique, sans le grésillement
/// d'une porteuse fixe vers 30–150 Hz. Pendant les sons non voisés, la dernière fréquence est gardée ; sans
/// bus de hauteur, la porteuse reste fixe (frequencyHz).
///
/// Latence nulle. L'oscillateur tourne librement, silence compris : même entrée et même phase de départ
/// donnent toujours la même sortie.
class RingModulator final : public Module {
public:
    const char* id() const noexcept override { return "ringmod"; }
    /// Nouveaux réglages, rejoints en douceur (fil audio, entre deux process()).
    void setParams(const RingModulatorParams& params) noexcept;

    /// Porteuse à la phase `phaseCycles` (en cycles) : un sinus, plus le biais, redressé selon `rectify` (-1..1 ;
    /// 1 : redressé, sinus toujours positif ; -1 : toujours négatif). C'est ce que le module multiplie avec la voix.
    static double carrier(double phaseCycles, double bias, double rectify) noexcept {
        const double s = std::sin(6.28318530717958647692 * phaseCycles);
        return bias + (1.0 - std::abs(rectify)) * s + rectify * std::abs(s);
    }

    /// Bus de hauteur : fondamentale de la voix (Hz, 0 = non voisée) pour chaque échantillon du bloc
    /// traité. Fourni par le moteur ; nullptr = porteuse fixe.
    void setPitchBus(const float* bus) noexcept { pitchBus_ = bus; }

    /// Phase de la porteuse au premier échantillon après reset(), en cycles (pour les comparaisons).
    void setStartPhase(double cycles) noexcept;

    /// Pour les vues : la phase de la porteuse (cycles, 0..1, sans le déphasage stéréo) de chaque échantillon du bloc
    /// traité est écrite dans `tap` ; -1 quand le module est coupé (il ne calcule pas). nullptr : rien n'est écrit.
    /// Sans effet sur le son.
    void setPhaseTap(float* tap) noexcept { phaseTap_ = tap; }

    /// Le passe-haut appliqué au signal modulé (Butterworth d'ordre 2 à 15 Hz), à cette fréquence d'échantillonnage.
    static void designHighPass(Biquad& highPass, double sampleRate) noexcept;

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(float* const* channels, int numChannels, int numFrames) noexcept override;

private:
    /// Coupé (dosage à zéro, lissage terminé), le module laisse passer la voix sans calculer. Il repart de
    /// son état de départ quand on le rallume, sous la montée du dosage (restart : tout sauf le dosage).
    void restart() noexcept;
    RingModulatorParams params_;
    double sampleRate_ = 44100.0;
    double phase_ = 0.0;       ///< phase de la porteuse, en cycles (0..1)
    double startPhase_ = 0.0;
    SmoothedValue frequency_, bias_, rectify_, spread_, mix_;
    std::vector<Biquad> highPasses_;  ///< un par canal
    const float* pitchBus_ = nullptr;
    float* phaseTap_ = nullptr;
};

}  // namespace kbve
