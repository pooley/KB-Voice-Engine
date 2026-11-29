#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "kbve/Engine.h"
#include "kbve/Telemetry.h"
#include "kbve/viz/Canvas.h"
#include "kbve/viz/Frame.h"
#include "kbve/viz/Theme.h"

namespace kbve::viz {

/// Textes de la vue Preset, traduits par l'hôte. Pointeurs vers des chaînes qui vivent aussi longtemps que la vue.
struct PresetLabels {
    FrameLabels frame;  ///< états, phrase d'absence de signal
    const char* chain = "Chain";
    const char* levels = "Levels (average / peak)";
    const char* input = "Input";
    const char* output = "Output";
    const char* modified = "modified";
    const char* revert = "Restore";
    const char* retouched = "changed from the preset";
    const char* noModule = "No module on: the voice passes unchanged.";
    const char* filterOff = "Filter off in OBS: the voice passes unchanged.";
    const char* nearClip = "near 0 dB";
    const char* quick = "Quick settings";
    const char* intensity = "Intensity";
    const char* pitchOffset = "Pitch";
    const char* volume = "Volume";
    const char* semitones = "st";  ///< demi-tons, abrégé
    const char* allNotes = "all notes";
    const char* intonation = "intonation";
    const char* formants = "formants";
    const char* follows = "follows the voice";
    const char* percent = "%s%";
    const char* colon = ": ";
    char decimal = '.';
    /// Nom affiché d'un module (« pitch.enabled »…) ; absent : l'identifiant.
    const char* (*parameterName)(const char* id) = nullptr;
    const char* noteNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
};

/// Le preset choisi, tel que l'hôte le connaît.
struct PresetInfo {
    std::string name;
    std::string family;       ///< famille, traduite
    std::string description;  ///< ce qu'on entend, en une phrase ; vide pour un preset personnel
    bool modified = false;    ///< un réglage diffère des valeurs enregistrées du preset
};

/// Réglages rapides (par-dessus le preset) : montrés seulement s'ils ne sont pas neutres.
struct QuickInfo {
    double intensity = 100.0;  ///< %
    double pitch = 0.0;        ///< demi-tons
    double volume = 0.0;       ///< dB
};

/// Vue Preset : le poste de pilotage du mode simple. Elle explique le preset, sans détail de traitement :
/// 1. identité : nom, famille, « modifié » et « Rétablir » ;
/// 2. ce qu'on entend, en une phrase ;
/// 3. la chaîne : une pastille par module actif, dans l'ordre du traitement, avec sa valeur la plus parlante ; un point
///    marque un module retouché ; un geste souligne la pastille de son module ; un clic (ou Entrée, au clavier) ouvre
///    la vue du module ;
/// 4. les réglages rapides, s'ils ne sont pas neutres ;
/// 5. les niveaux d'entrée et de sortie : moyenne et crête (échantillon) sur une même échelle, alerte écrite
///    près de 0 dB.
/// Fil d'affichage uniquement.
class PresetView {
public:
    struct Chip {
        std::string module;  ///< identifiant (« pitch », « reverb »…)
        std::string name;    ///< nom affiché
        std::string value;   ///< valeur la plus parlante
        bool retouched = false;
    };

    /// Fréquence d'échantillonnage et canaux de la source : durée des blocs de niveaux.
    void prepare(double sampleRate, int channels);
    void setTitle(std::string title, bool selectable) {
        title_ = std::move(title);
        selectable_ = selectable;
    }
    void setPreset(const PresetInfo& preset);
    void setQuick(const QuickInfo& quick);
    /// Réglages en cours et valeurs du preset, réglages rapides appliqués aux deux.
    void setSettings(const EngineParams& current, const EngineParams& reference);
    /// Filtre activé dans OBS (sinon : état « Inactif »).
    void setFilterEnabled(bool enabled);
    void pushLevels(const LevelFrame& level) noexcept;
    /// Temps écoulé depuis l'image précédente : maintien des crêtes, fin du soulignement d'un geste.
    void animate(double seconds) noexcept;
    void setPointer(bool inside, float x, float y) noexcept;
    void draw(Canvas& canvas, float width, float height, const Theme& theme, const PresetLabels& labels);

    bool titleHit(float x, float y) const noexcept { return x >= 0.0f && x <= titleRight_ && y >= 0.0f && y <= headerBottom_; }
    /// Module de la pastille sous le point (dernier dessin) ; vide si aucune.
    std::string moduleAt(float x, float y) const;
    /// Le point est sur « Rétablir ».
    bool revertHit(float x, float y) const noexcept;
    /// Clavier : pastille suivante (+1) ou précédente (-1) ; le focus visible n'est dessiné que si `focused`.
    void moveFocus(int step) noexcept;
    void setFocused(bool focused) noexcept { focused_ = focused; ++revision_; }
    /// Module de la pastille qui a le focus clavier ; vide si aucune.
    std::string focusedModule() const;

    std::uint64_t revision() const noexcept { return revision_; }
    bool animating() const noexcept;
    ViewState state() const noexcept;
    /// Pastilles de la chaîne (modules actifs, dans l'ordre du traitement).
    std::vector<Chip> chips(const PresetLabels& labels) const;
    /// Toute la vue en mots (lecteurs d'écran, bulle d'aide) : preset, chaîne et retouches, niveaux.
    std::string summary(const PresetLabels& labels) const;
    /// Niveaux montrés (dBFS) : moyenne lissée (300 ms) et crête maintenue (1,5 s) ; -inf sans signal.
    double inputAverageDb() const noexcept;
    double inputPeakDb() const noexcept { return inputPeakDb_; }
    double outputAverageDb() const noexcept;
    double outputPeakDb() const noexcept { return outputPeakDb_; }

    static constexpr double kFloorDb = -60.0;      ///< bas de l'échelle des niveaux
    static constexpr double kNearClipDb = -1.0;    ///< au-dessus : alerte « proche de 0 dB »
    static constexpr double kHoldSeconds = 1.5;    ///< maintien des crêtes
    static constexpr double kExplainSeconds = 3.0; ///< soulignement de la pastille d'un geste

private:
    struct Box {
        std::string module;
        float x = 0, y = 0, w = 0, h = 0;
    };

    std::string title_;
    bool selectable_ = false;
    float titleRight_ = 0.0f, headerBottom_ = 0.0f;
    std::uint64_t revision_ = 0;

    PresetInfo preset_;
    QuickInfo quick_;
    EngineParams current_, reference_;
    bool filterEnabled_ = true;
    std::string gestureModule_;
    double gestureAge_ = kExplainSeconds;

    double sampleRate_ = 48000.0;
    int channels_ = 2;
    bool hadSignal_ = false;
    double inputSquare_ = 0.0, outputSquare_ = 0.0;  ///< moyennes lissées des carrés
    double inputPeakDb_ = -1e9, outputPeakDb_ = -1e9;
    double inputHold_ = kHoldSeconds, outputHold_ = kHoldSeconds;
    double silentFor_ = 0.0;  ///< secondes depuis la dernière voix à l'entrée

    std::vector<Box> boxes_;
    Box revertBox_;
    int focus_ = -1;
    bool focused_ = false;
    bool pointerInside_ = false;
    float pointerX_ = 0.0f, pointerY_ = 0.0f;
};

}  // namespace kbve::viz
