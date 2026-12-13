#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "kbve/viz/ChainView.h"
#include "kbve/viz/Spectrum.h"

namespace kbve::viz {

// Vues des modules : chacune montre ce qui entre dans son module et ce qui en sort, lu sur la chaîne d'ombre, avec
// la trace du preset enregistré sous le trait du réglage en cours, des mesures et une description en mots.

/// Compresseur : l'enveloppe de la voix (niveau toutes les 10 ms) avant le module et après, et en dessous, si la
/// place le permet, la voie du gain appliqué (sortie − entrée). Mesures : l'écart entre passages forts et faibles,
/// avant → après ; la plus forte réduction ; le gain moyen appliqué ; le dosage.
class EnvelopeView final : public ChainView {
public:
    std::vector<Metric> metrics(const ViewLabels& labels) const override;
    std::string description(const ViewLabels& labels) const override;
    /// Écart entre passages forts et faibles (dB) : 0 entrée, 1 preset, 2 réglage en cours.
    double gap(int curve) const noexcept { return gap_[curve]; }
    /// Gain moyen appliqué par le réglage en cours sur les passages où la voix parle (dB).
    double meanGain() const noexcept { return meanGain_; }
    /// Plus forte baisse appliquée par le réglage en cours sur ces passages (dB, négatif ; 0 s'il ne baisse jamais).
    double maxReduction() const noexcept { return maxReduction_; }

private:
    const char* module() const noexcept override { return "compressor"; }
    std::string effect(const ViewLabels& labels) const override;
    void gestureStarted() override { gapBefore_ = gap_[2]; }
    void refresh(const ShadowChain& chain) override;
    void drawPlot(Canvas& c, float left, float top, float right, float bottom, const Theme& theme,
                  const ViewLabels& labels) override;

    std::vector<double> target_[3], from_[3];
    long long first_ = -1, processed_ = -1;
    std::uint64_t generation_[2] = {~std::uint64_t{0}, ~std::uint64_t{0}};
    double sampleRate_ = 48000.0;
    long long step_ = 480;
    double gap_[3] = {0.0, 0.0, 0.0};
    double gapBefore_ = 0.0;
    double meanGain_ = 0.0;
    double maxReduction_ = 0.0;
};

/// Filtres et résonateur : la courbe du module (sa réponse, calculée par le moteur sur une impulsion), posée sur
/// l'allure de la voix qui y entre (silhouette grise).
/// - Coupe-bas et filtre de bande : échelle logarithmique, zones nommées, fréquences de coupure repérées sur
///   l'axe ; mesures : coupure(s), puis l'effet par zone.
/// - Résonateur : échelle linéaire, pour voir les pics de résonance et les harmoniques de la voix qui tombent
///   dessus ; mesures : fréquence, harmoniques, durée pendant laquelle les résonances sonnent.
class ResponseView final : public ChainView {
public:
    enum class Kind { LowCut, Band, Resonator };
    explicit ResponseView(Kind kind) : kind_(kind) {}

    void prepare(double sampleRate) override;
    std::vector<Metric> metrics(const ViewLabels& labels) const override;
    std::string description(const ViewLabels& labels) const override;
    /// Gain du module (dB) à `hz` : 0 preset, 1 réglage en cours.
    double responseDb(int which, double hz) const noexcept;
    /// Durée pendant laquelle les résonances sonnent (ms, jusqu'à -60 dB), réglage en cours.
    double ringMs() const noexcept;
    /// Gain de zone (dB) du réglage en cours sur la voix entrante : 0 graves… 3 aigus.
    double regionGainDb(std::size_t region) const noexcept;

private:
    const char* module() const noexcept override;
    /// Filtres : l'effet par zone (« graves −14 dB, médiums −1 dB ») ; résonateur : la durée des résonances.
    std::string effect(const ViewLabels& labels) const override;
    void refresh(const ShadowChain& chain) override;
    bool inputAsSilhouette() const noexcept override { return true; }
    /// Une ligne au-dessus du tracé : noms des zones (filtres) ou fréquences des résonances (résonateur).
    float topExtra(Canvas& canvas) const override { return canvas.lineHeight(TextStyle::Label); }
    void drawPlot(Canvas& c, float left, float top, float right, float bottom, const Theme& theme,
                  const ViewLabels& labels) override;

    int stage() const noexcept { return outputStage(); }  ///< sortie du module dans la chaîne ; son entrée : stage() - 1
    void computeResponse(int which, const EngineParams& params);
    void computeInput(const ShadowChain& chain);
    /// Les deux zones qui changent le plus (au moins 1 dB) : (zone, gain en dB).
    std::vector<std::pair<std::size_t, double>> strongestRegions() const;

    Kind kind_;
    double sampleRate_ = 48000.0;
    Spectrum impulse_, voice_;
    std::vector<double> response_[2], from_[2];  ///< puissance par raie (transformée de l'impulsion)
    std::vector<double> input_;                  ///< puissance moyenne de la voix entrante, par raie
    bool hasInput_ = false;
    std::uint64_t generation_[2] = {~std::uint64_t{0}, ~std::uint64_t{0}};
    long long inputAt_ = -1;
    std::uint64_t inputGeneration_ = ~std::uint64_t{0};
};

/// Oscilloscopes au ralenti, sur la dernière phrase gardée (la fenêtre avance lentement, en boucle) :
/// - modulateur en anneau : la voix, la porteuse et leur produit, en trois voies ;
/// - bitcrusher : la voix et ses marches (paliers de maintien, niveaux de quantification).
class ScopeView final : public ChainView {
public:
    enum class Kind { RingModulator, Bitcrusher };
    explicit ScopeView(Kind kind) : kind_(kind) {}

    void prepare(double sampleRate) override;
    std::vector<Metric> metrics(const ViewLabels& labels) const override;
    std::string description(const ViewLabels& labels) const override;
    /// Fréquence de la porteuse (Hz) au centre de la fenêtre : 0 preset, 1 réglage en cours.
    double carrierHz(int which) const noexcept { return carrierHz_[which]; }

private:
    const char* module() const noexcept override { return kind_ == Kind::RingModulator ? "ringmod" : "bitcrusher"; }
    void refresh(const ShadowChain& chain) override;
    /// La fenêtre défile tant que la voix est là ; en pause, elle s'arrête sur image (un réglage la redessine).
    bool moving() const noexcept override { return !paused_; }
    float leftMargin(Canvas& canvas, const ViewLabels& labels) const override;
    void drawPlot(Canvas& c, float left, float top, float right, float bottom, const Theme& theme,
                  const ViewLabels& labels) override;

    int stage() const noexcept { return outputStage(); }
    double carrier(int which, double phaseCycles) const noexcept;

    Kind kind_;
    double sampleRate_ = 48000.0;
    std::size_t window_ = 1024;  ///< échantillons montrés
    double speed_ = 1.0 / 30.0;  ///< avance de la fenêtre, en fraction du temps réel
    double cursor_ = -1.0;       ///< début de la fenêtre (indice de la chaîne)
    long long shown_ = -1;       ///< début de la fenêtre copiée
    std::uint64_t generation_[2] = {~std::uint64_t{0}, ~std::uint64_t{0}};
    std::vector<float> input_, output_[2];
    std::vector<double> carrierPhase_;  ///< phase de la porteuse (cycles) pour chaque échantillon montré, par voix
    std::vector<double> carrierPhaseInitial_;
    double carrierHz_[2] = {0.0, 0.0};
};

/// Saturation : la courbe qui arrondit les crêtes (entrée → sortie), la diagonale « sans effet », le seuil d'arrondi,
/// et où la voix se place (répartition de ses niveaux). Mesures : intensité, seuil, part de la voix dans la courbe.
class CurveView final : public ChainView {
public:
    std::vector<Metric> metrics(const ViewLabels& labels) const override;
    std::string description(const ViewLabels& labels) const override;
    /// Part de la voix (0..1) au-delà du seuil d'arrondi, réglage en cours.
    double share() const noexcept { return share_; }
    /// Seuil d'arrondi (amplitude d'entrée, positive) du côté `side` (+1 crêtes positives, -1 crêtes négatives),
    /// réglage en cours : là où la courbe s'écarte de 10 % de sa pente au repos. Avec de l'asymétrie, les deux
    /// côtés diffèrent. Infini si la courbe ne s'arrondit pas (module coupé, dosage faible).
    double knee(int side = 1) const noexcept;

private:
    const char* module() const noexcept override { return "saturator"; }
    std::string effect(const ViewLabels& labels) const override;
    void refresh(const ShadowChain& chain) override;
    bool inputAsSilhouette() const noexcept override { return true; }
    std::string threshold(const ViewLabels& labels) const;  ///< seuil(s) d'arrondi, pour la mesure
    float leftMargin(Canvas& canvas, const ViewLabels& labels) const override;
    void drawPlot(Canvas& c, float left, float top, float right, float bottom, const Theme& theme,
                  const ViewLabels& labels) override;

    /// Sortie de la saturation pour une entrée constante `x` (courbe sans le filtre anti-continu).
    static double shape(const EngineParams& params, double x) noexcept;
    void computeCurves();

    static constexpr std::size_t kPoints = 161;
    std::vector<double> histogram_;  ///< répartition des niveaux de la voix entrante sur [-range, range]
    double range_ = 0.5;             ///< amplitude d'entrée montrée (±)
    double share_ = 0.0;
    long long processed_ = -1;
    std::uint64_t generation_[2] = {~std::uint64_t{0}, ~std::uint64_t{0}};
    std::vector<double> curve_[2], from_[2];  ///< courbes (sortie pour kPoints entrées), preset et réglage en cours
    double curveRange_ = 0.0;                 ///< range_ des courbes calculées
};

/// De-esser : le niveau de la bande des sifflantes (crête toutes les 10 ms, au-dessus de la fréquence réglée) avant le
/// module et après, le seuil en tireté, et dessous, si la place le permet, la baisse mesurée de cette bande là où la
/// voix parle. Mesures : la part de la voix réduite (de plus d'1 dB), la plus forte baisse, le seuil, la fréquence.
class DeEsserView final : public ChainView {
public:
    std::vector<Metric> metrics(const ViewLabels& labels) const override;
    std::string description(const ViewLabels& labels) const override;
    /// Part des passages où la voix parle dont la bande des sifflantes baisse de plus d'1 dB : 0 preset, 1 réglage en cours.
    double reducedShare(int which) const noexcept { return share_[which]; }
    /// Plus forte baisse de la bande, réglage en cours (dB, négatif ; 0 si rien n'est réduit).
    double maxReduction() const noexcept { return maxReduction_; }

private:
    const char* module() const noexcept override { return "deesser"; }
    std::string effect(const ViewLabels& labels) const override;
    void gestureStarted() override { shareBefore_ = share_[1]; }
    void refresh(const ShadowChain& chain) override;
    void drawPlot(Canvas& c, float left, float top, float right, float bottom, const Theme& theme,
                  const ViewLabels& labels) override;

    std::vector<double> target_[3], from_[3];  ///< bande des sifflantes (dB) : entrée, preset, réglage en cours
    std::vector<bool> talking_;                 ///< la voix parle à ce point
    long long first_ = -1, processed_ = -1;
    std::uint64_t generation_[2] = {~std::uint64_t{0}, ~std::uint64_t{0}};
    double measuredHz_ = 0.0;
    double sampleRate_ = 48000.0;
    long long step_ = 480;
    double share_[2] = {0.0, 0.0};
    double shareBefore_ = 0.0;
    double maxReduction_ = 0.0;
};

/// Écho : ce que devient un son bref (la voix, en gris, à l'instant zéro) : chaque répétition en barre, à son temps
/// et à son niveau (gain à 1 kHz), mesurés sur le module lui-même ; on voit le rythme des répétitions et leur
/// extinction. La trace du preset est un repère à son niveau.
/// Mesures : temps, répétitions audibles (au-dessus de -40 dB), niveau.
class EchoView final : public ChainView {
public:
    struct Tap {
        double seconds = 0.0;
        double db = 0.0;
    };

    void prepare(double sampleRate) override;
    std::vector<Metric> metrics(const ViewLabels& labels) const override;
    std::string description(const ViewLabels& labels) const override;
    /// Répétitions audibles (au-dessus de -40 dB) : 0 preset, 1 réglage en cours.
    int repeats(int which) const noexcept;
    const std::vector<Tap>& taps(int which) const noexcept { return taps_[which]; }
    /// Les répétitions d'un son bref passé dans le module seul, réglé sur `params` : temps et niveau (gain à 1 kHz) de
    /// chacune, jusqu'à 60 dB sous la voix ; aucune si l'écho est coupé ou sans niveau. Partagé avec l'écran du plugin.
    static std::vector<Tap> measureTaps(const EngineParams& params, double sampleRate);

    static constexpr double kAudibleDb = -40.0;

private:
    const char* module() const noexcept override { return "delay"; }
    std::string effect(const ViewLabels& labels) const override;
    void refresh(const ShadowChain& chain) override;
    void drawPlot(Canvas& c, float left, float top, float right, float bottom, const Theme& theme,
                  const ViewLabels& labels) override;

    void compute(int which, const EngineParams& params);

    double sampleRate_ = 48000.0;
    std::vector<Tap> taps_[2], from_[2];
    std::uint64_t generation_[2] = {~std::uint64_t{0}, ~std::uint64_t{0}};
};

/// Réverbération : ce que devient un son bref (la voix, en gris, à l'instant zéro) : la courbe d'extinction de la
/// réverbération à 1 kHz (énergie par tranches de 10 ms), mesurée sur le module lui-même ; on voit le pré-délai, la
/// montée des réflexions et leur extinction. Mesures : durée (extinction de 60 dB, mesurée), taille, niveau.
class ReverbView final : public ChainView {
public:
    void prepare(double sampleRate) override;
    std::vector<Metric> metrics(const ViewLabels& labels) const override;
    std::string description(const ViewLabels& labels) const override;
    /// Durée mesurée (extinction de 60 dB à 1 kHz, en s) : 0 preset, 1 réglage en cours ; 0 sans réverbération.
    double decaySeconds(int which) const noexcept { return decay_[which]; }
    /// Niveau (dB, voix = 0 dB) de la tranche de 10 ms commençant à `seconds`.
    double levelDb(int which, double seconds) const noexcept;

    static constexpr double kSlice = 0.01;    ///< tranches de 10 ms
    static constexpr double kSeconds = 10.0;  ///< durée calculée
    static constexpr double kMissingDb = -200.0;  ///< tranche sans réverbération

    /// Extinction d'un son bref passé dans le module seul, réglé sur `params`.
    struct Decay {
        std::vector<double> curve;  ///< niveau par tranche de kSlice sur kSeconds (dB, voix = 0 dB), kMissingDb sans
        double seconds = 0.0;       ///< durée mesurée (extinction de 60 dB à 1 kHz) ; 0 sans réverbération
        double end = 0.0;           ///< fin utile de la courbe (s) : sous -60 dB ensuite
    };
    /// Mesure de l'extinction (énergie autour de 1 kHz par tranche, rapportée à celle de la voix). Partagé avec l'écran
    /// du plugin.
    static Decay measureDecay(const EngineParams& params, double sampleRate);

private:
    const char* module() const noexcept override { return "reverb"; }
    std::string effect(const ViewLabels& labels) const override;
    void refresh(const ShadowChain& chain) override;
    void drawPlot(Canvas& c, float left, float top, float right, float bottom, const Theme& theme,
                  const ViewLabels& labels) override;

    void compute(int which, const EngineParams& params);

    double sampleRate_ = 48000.0;
    std::vector<double> curve_[2], from_[2];  ///< niveau par tranche (dB), preset et réglage en cours
    double decay_[2] = {0.0, 0.0};
    double end_[2] = {0.0, 0.0};              ///< fin utile de la courbe (s) : sous -60 dB ensuite
    std::uint64_t generation_[2] = {~std::uint64_t{0}, ~std::uint64_t{0}};
};

/// Vue du module d'identifiant `id` (registre des modules, Modules.h) ; nullptr pour la hauteur (PitchView, à part) et
/// pour un module qui n'a pas (encore) de vue. Les hôtes construisent leur liste de vues à partir du registre.
std::unique_ptr<ChainView> makeModuleView(const char* id);

}  // namespace kbve::viz
