#pragma once
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "kbve/EngineParams.h"
#include "kbve/viz/Canvas.h"
#include "kbve/viz/Gesture.h"
#include "kbve/viz/LiveBand.h"
#include "kbve/viz/ShadowChain.h"
#include "kbve/viz/Spectrum.h"

namespace kbve {
class Engine;
}

namespace kbve::viz {

/// L'écran du coupe-bas et celui du filtre de bande dans la fenêtre du plugin, sous la bande en direct (LiveBand) : ce
/// que le filtre fait à chaque fréquence, posé sur la voix qui passe.
///
/// - La courbe du module (ambre) : son gain à chaque fréquence, mesuré par le code même du moteur (une impulsion passée
///   dans le moteur, le module seul allumé), sur une échelle en dB graduée toutes les 12 dB ; 0 dB : la voix passe
///   telle quelle. Celle du preset, s'il diffère, en pointillés.
/// - Les réglages (vert) : la fréquence de coupure, ou les deux bords de la bande, en traits verticaux ; la résonance et
///   la brillance du filtre de bande en points sur la courbe, quand elles agissent.
/// - La voix (silhouettes) : le spectre moyen de ce qui entre dans le module (gris), pendant le passage que montre la
///   bande, lu sur la chaîne d'ombre ; et ce qui en sort (ambre), la même voix passée dans la courbe. Les deux sont sur
///   la même pente que l'échelle : l'écart entre elles est celui de la courbe à 0 dB.
/// - Zones du spectre nommées (graves, médiums, présence, aigus) ; fréquences repères dessous.
/// - Un réglage retouché : la courbe glisse vers sa nouvelle forme ; le réglage qui vient de bouger est expliqué
///   (focus(), emphasis() ; la phrase est écrite par l'hôte) : ce qu'il touche ressort.
/// - Figé (moins d'animations demandé par le système) : rien ne glisse ; la voix est celle de la dernière traversée
///   complète de la bande.
///
/// Fil d'affichage uniquement.
class ResponseScreen {
public:
    enum class Kind { LowCut, Band };

    /// Noms écrits sur l'écran (traduits par l'hôte).
    struct Labels {
        std::string input = "INPUT", current = "CURRENT SETTINGS", preset = "PRESET", db = "dB";
        std::string regions[4] = {"LOWS", "MIDS", "PRESENCE", "HIGHS"};
        char decimal = '.';
    };

    static constexpr double kGlideSeconds = 0.2;             ///< la courbe glisse vers sa nouvelle forme
    static constexpr double kResponseEverySeconds = 1.0 / 15.0;  ///< courbe remesurée au plus quinze fois par seconde
    static constexpr double kInputEverySeconds = 0.25;       ///< voix remesurée au plus quatre fois par seconde
    static constexpr double kLowHz = 50.0;                   ///< bas de l'axe des fréquences
    static constexpr double kSpanDb = 48.0;                  ///< hauteur de l'échelle
    static constexpr double kNoticeableDb = 1.0;             ///< changement d'une zone qui compte

    ResponseScreen();
    ~ResponseScreen();
    ResponseScreen(const ResponseScreen&) = delete;
    ResponseScreen& operator=(const ResponseScreen&) = delete;

    void prepare(double sampleRate);
    /// Le module montré ; en changer efface ce qui était mesuré.
    void setKind(Kind kind);
    Kind kind() const noexcept { return kind_; }
    /// Étages de la chaîne d'ombre que l'écran lit (pour ShadowChain::setStages) : l'entrée du module.
    unsigned stages() const noexcept;
    /// Réglage en cours et valeurs du preset. Un seul réglage du module qui change est un geste, expliqué.
    void setSettings(const EngineParams& current, const EngineParams& initial);
    /// Une image : courbes remesurées si un réglage a changé, voix remesurée sur le passage que montre la bande.
    /// `seconds` : temps écoulé depuis la précédente. Vrai s'il faut redessiner.
    bool update(const ShadowChain& chain, const LiveBand& band, double seconds, bool frozen);

    /// De la voix est montrée.
    bool hasVoice() const noexcept { return hasInput_; }
    /// Le réglage qui vient de bouger, pendant son explication (« band.low », « filter.enabled »…) ; vide sinon.
    const std::string& focus() const noexcept { return gesture_.focus(); }
    /// Force de l'explication : 1 pendant Gesture::kExplainSeconds, puis s'efface.
    double emphasis() const noexcept { return gesture_.emphasis(); }
    /// Les valeurs du preset diffèrent du réglage en cours (pour ce module).
    bool settingsDiffer() const noexcept { return differ_; }

    /// Gain du module à `hz` (dB) : 0 avec le preset, 1 avec le réglage en cours (la courbe mesurée, sans glissade).
    double responseDb(int which, double hz) const noexcept;
    /// Ce que le module change à la voix montrée dans une zone du spectre (0 graves .. 3 aigus), en dB ; 0 sans voix.
    double regionGainDb(std::size_t region) const noexcept;
    /// Les zones qui changent d'au moins kNoticeableDb, les deux qui changent le plus d'abord : (zone, dB).
    std::vector<std::pair<std::size_t, double>> strongestRegions() const;

    void draw(Canvas& c, Rect area, const Labels& labels) const;

private:
    /// Une fenêtre de la voix gardée, analysée une fois : voisée ou non, et sa puissance par raie.
    struct Window {
        bool voiced = false;
        std::vector<float> power;
    };

    const char* module() const noexcept { return kind_ == Kind::LowCut ? "filter" : "band"; }
    int inputStage() const noexcept { return stage_; }
    bool enabled(const EngineParams& p) const noexcept { return kind_ == Kind::LowCut ? p.filterEnabled : p.bandFilterEnabled; }
    void computeResponse(int which);
    /// Spectre moyen de la voix qui entre, sur le passage [begin, end) du flux ; vrai s'il a changé.
    bool computeInput(const ShadowChain& chain, long long begin, long long end, bool frozen);
    /// Valeurs montrées (glissade comprise).
    double shownResponseDb(int which, double hz) const noexcept;
    float shownInputDb(std::size_t bin) const noexcept;
    double shownTopDb() const noexcept;
    double topFor() const noexcept;  ///< haut de l'échelle pour les courbes mesurées

    Kind kind_ = Kind::LowCut;
    int stage_ = 2;  ///< étage de l'entrée du module dans la chaîne d'ombre
    double sampleRate_ = 48000.0;

    // La courbe : réponse impulsionnelle du moteur, module seul.
    std::unique_ptr<Engine> engine_;
    Spectrum impulse_;
    std::vector<float> scratch_;
    std::vector<float> response_[2], responseFrom_[2];  ///< dB par raie : mesurée, montrée au dernier changement
    bool dirty_[2] = {true, true};
    bool hasResponse_ = false;
    double sinceResponse_ = 1e9;
    double glide_ = kGlideSeconds;
    double topFrom_ = 12.0, topTo_ = 12.0;

    // La voix : fenêtres de la chaîne d'ombre (indices gardés / taille), analysées une fois.
    Spectrum voice_;
    std::map<long long, Window> windows_;
    EngineParams windowsParams_;  ///< réglages de la voix analysée (ceux des modules d'avant comptent)
    std::uint64_t windowsGeneration_ = ~std::uint64_t{0};
    long long lastProcessed_ = -1;
    long long shownBegin_ = -1, shownEnd_ = -1;  ///< passage de la dernière mesure
    long long inputAt_ = -1;                     ///< voix traitée par la chaîne à la dernière mesure
    bool inputDirty_ = true;
    std::vector<float> input_, inputFrom_;  ///< dB par raie : mesuré, montré au dernier changement
    std::vector<double> inputPower_;        ///< puissance moyenne par raie
    bool hasInput_ = false;
    double sinceInput_ = 1e9;
    double inputGlide_ = kInputEverySeconds;

    EngineParams current_, initial_;
    bool differ_ = false;
    Gesture gesture_;
};

}  // namespace kbve::viz
