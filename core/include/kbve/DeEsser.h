#pragma once
#include <vector>

#include "kbve/Module.h"
#include "kbve/util/Biquad.h"
#include "kbve/util/SmoothedValue.h"

namespace kbve {

/// Réglages du de-esser.
struct DeEsserParams {
    double frequencyHz = 6000.0;  ///< début de la bande des sifflantes, en Hz (2000..12000)
    double thresholdDb = -30.0;   ///< seuil de la bande des sifflantes, en dB crête (-60..0)
    double rangeDb = 6.0;         ///< réduction la plus forte des sifflantes, en dB (0..24) ; 0 = sans effet
};

/// De-esser : atténue les sifflantes (« s », « ch »), et seulement quand elles dépassent le seuil.
///
/// - Détection : la paire avant mélangée (tous les canaux en mono et en stéréo ; au-delà, en 5.1 ou 7.1, une source
///   stéréo n'occupe qu'elle) passe dans un passe-haut d'ordre 2 à la fréquence réglée ; la crête de
///   cette bande est mesurée par tranches de 8 échantillons, sur une horloge interne indépendante du découpage
///   de l'hôte.
/// - Réduction : au-dessus du seuil, la bande ne monte plus que d'1 dB pour 4 dB (coude doux de 6 dB), sans
///   dépasser la réduction maximale ; attaque de 1 ms, retour de 60 ms, en dB.
/// - Traitement : une étagère d'aigus à la même fréquence, dont le gain suit la réduction (recalculée à chaque
///   tranche) ; même gain sur tous les canaux. Le grave et le médium ne bougent pas.
/// - Changer la fréquence la fait glisser (20 ms) : détection et étagères sont recalculées à chaque tranche le
///   temps du trajet, sans clic.
/// - Sans latence. Tant que rien n'est réduit, la sortie est exactement l'entrée (au bit près) ; les filtres
///   tournent quand même, pour reprendre sans clic.
class DeEsser final : public Module {
public:
    const char* id() const noexcept override { return "deesser"; }
    static constexpr int kBlock = 8;
    static constexpr double kRatio = 4.0;
    static constexpr double kKneeDb = 6.0;
    static constexpr double kAttackMs = 1.0;
    static constexpr double kReleaseMs = 60.0;
    static constexpr double kDetectorQ = 0.7071;  ///< passe-haut de détection et étagère (Butterworth)

    void setParams(const DeEsserParams& params) noexcept;

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(float* const* channels, int numChannels, int numFrames) noexcept override;

    /// Passe-haut de détection de la bande des sifflantes, à la fréquence donnée (les vues mesurent la même bande).
    static void designDetector(Biquad& filter, double sampleRate, double frequencyHz) noexcept {
        filter.design(Biquad::Type::HighPass, sampleRate, frequencyHz, kDetectorQ);
    }
    /// Réduction statique (dB, ≥ 0) pour une crête de la bande des sifflantes (dB).
    static double reductionFor(double bandPeakDb, const DeEsserParams& params) noexcept;
    /// Réduction appliquée en ce moment (dB, ≥ 0).
    double reductionDb() const noexcept { return reduction_; }

private:
    void controlStep() noexcept;
    void designShelves() noexcept;

    DeEsserParams params_;
    double sampleRate_ = 44100.0;
    int channels_ = 1;
    SmoothedValue frequency_;      ///< fréquence en place (Hz), lissée à la cadence des tranches
    Biquad detector_;
    std::vector<Biquad> shelves_;  ///< un par canal
    double attack_ = 0.0, release_ = 0.0;
    double blockPeak_ = 0.0;
    double reduction_ = 0.0;   ///< réduction lissée, en dB
    double designed_ = 0.0;    ///< réduction des étagères en place
    int position_ = 0;
};

}  // namespace kbve
