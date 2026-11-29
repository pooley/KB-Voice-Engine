#pragma once
#include <array>
#include <vector>

#include "kbve/Module.h"
#include "kbve/util/SmoothedValue.h"

namespace kbve {

/// Réglages du compresseur.
struct CompressorParams {
    static constexpr int kMaxPoints = 32;

    double amount = 1.0;  ///< 0..1 : part de la courbe appliquée (0 = aucun effet)

    /// Courbe de gain : gain appliqué (dB) en fonction du niveau de crête détecté (dB), points rangés
    /// par niveau croissant, interpolés linéairement et prolongés à plat aux deux bouts. Une courbe peut
    /// remonter les passages faibles (gain positif) autant qu'atténuer les forts.
    int points = 0;
    std::array<double, kMaxPoints> levelDb{};
    std::array<double, kMaxPoints> gainDb{};

    double detectorReleaseMs = 0.738;  ///< retour du détecteur de crête
    double attackMs = 0.759;           ///< attaque du gain (plus de réduction)
    double fastReleaseMs = 4.63;       ///< retour rapide du gain
    double slowReleaseMs = 508.0;      ///< retour lent du gain
    double fastShare = 0.6275;         ///< 0..1 : part du retour rapide

    // Compression classique, en plus de la courbe (et indépendante d'elle) : au-dessus du seuil, le niveau ne
    // monte plus que d'1 dB pour `ratio` dB (coude doux de 6 dB). Elle ne remonte jamais les passages faibles.
    // Taux de 1 : aucune compression classique (valeur par défaut : les presets à courbe sonnent à l'identique).
    double thresholdDb = 0.0;       ///< seuil, en dB crête (-60..0)
    double ratio = 1.0;             ///< taux (1..20)
    double classicAttackMs = 10.0;  ///< attaque de la compression classique
    double classicReleaseMs = 150.0;///< retour de la compression classique
    double makeupDb = 0.0;          ///< gain de compensation, en dB (0..24), rejoint en douceur
};

/// Compresseur : une courbe libre (le nivellement de KlubBot) et une compression classique (seuil, taux), qui
/// s'additionnent en dB, plus un gain de compensation.
///
/// Le niveau de crête (tous canaux confondus) est détecté par tranches de 8 échantillons, sur une
/// horloge interne indépendante du découpage de l'hôte. Le gain de la courbe est ensuite lissé en dB :
/// attaque rapide, puis retour en deux temps (une part rapide, une part lente). La compression classique a son
/// propre lissage (attaque, retour). Le gain d'une tranche s'applique à cette même tranche, d'où une latence de
/// 8 échantillons, et il est interpolé échantillon par échantillon : pas de marches. Même gain sur tous les
/// canaux : l'image stéréo reste intacte.
class Compressor final : public Module {
public:
    static constexpr int kBlock = 8;

    /// Nouveaux réglages (fil audio, entre deux process()). « amount » est rejoint en douceur.
    void setParams(const CompressorParams& params) noexcept;
    const CompressorParams& params() const noexcept { return params_; }

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(float* const* channels, int numChannels, int numFrames) noexcept override;
    int latencySamples() const noexcept override { return kBlock; }

    /// Gain statique de la compression classique (dB, ≤ 0) pour un niveau de crête donné (dB).
    static double classicGain(double levelDb, double thresholdDb, double ratio) noexcept;

private:
    double curveGain(double levelDb) const noexcept;
    void updateCoefficients() noexcept;
    void controlStep() noexcept;  // fin d'une tranche de 8 échantillons

    CompressorParams params_;
    double sampleRate_ = 44100.0;
    int channels_ = 1;
    std::vector<float> delay_;  ///< 8 échantillons par canal
    SmoothedValue amount_, makeup_;
    double detectorRelease_ = 0.0, attack_ = 0.0, fastRelease_ = 0.0, slowRelease_ = 0.0;
    double classicAttack_ = 0.0, classicRelease_ = 0.0;
    double detector_ = 0.0, fast_ = 0.0, slow_ = 0.0;
    double classic_ = 0.0;  ///< gain lissé de la compression classique, en dB
    double blockPeak_ = 0.0;
    float gainPrevious_ = 1.0f, gainCurrent_ = 1.0f;
    int position_ = 0;
};

}  // namespace kbve
