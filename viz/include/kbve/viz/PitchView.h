#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "kbve/Pitch.h"
#include "kbve/PitchCorrector.h"
#include "kbve/Telemetry.h"
#include "kbve/viz/Canvas.h"
#include "kbve/viz/Frame.h"
#include "kbve/viz/Theme.h"

namespace kbve::viz {

/// Un jeu de réglages du module de hauteur, tel que la vue le montre.
struct PitchSettings {
    bool enabled = true;  ///< module de hauteur actif
    PitchParams params;
};

/// Textes de la vue, traduits par l'hôte. Pointeurs vers des chaînes qui vivent aussi longtemps que la vue.
struct PitchLabels {
    FrameLabels frame;  ///< légende, états
    const char* allowed = "Allowed notes";
    const char* freeZone = "Free zone";
    const char* mean = "Average pitch";
    const char* colon = ": ";
    const char* unvoiced = "no pitch";
    const char* cents = "cents";
    const char* semitones = "semitones";
    const char* seconds = "s";
    const char* off = "off";
    const char* percent = "%s%";
    char decimal = '.';
    // Libellés des mesures.
    const char* shift = "Shift";
    const char* notes = "Notes";
    const char* allNotes = "all";
    const char* monotone = "Monotone";
    const char* correction = "Correction";
    const char* intonation = "Intonation";
    const char* amount = "Amount";
    // Description (une phrase en mots, sans les valeurs : elles sont dans les mesures).
    const char* notesText = "The voice is pulled onto the allowed notes (thin lines).";
    const char* monotoneText = "The whole voice is held on a single note.";
    const char* keepText = "The voice keeps its own melody; only the shift applies.";
    const char* moduleOff = "Pitch off: the voice passes unchanged.";
    // Explication du réglage qui vient de bouger (« %s » : sa valeur).
    const char* explainShift = "Shift %s semitones: the whole voice moves by that much.";
    const char* explainNotes = "Allowed notes (%s): the voice is pulled onto these notes.";
    const char* explainAllNotes = "All notes allowed: the voice is pulled onto the nearest note.";
    const char* explainZone = "Free zone %s semitone: closer to a note, the voice keeps its natural inflections.";
    const char* explainSnap = "Stickiness %s semitones: the held note stays as long as the voice does not drift further.";
    const char* explainSmoothing = "Smoothing %s ms: time to glide from one note to the next.";
    const char* explainMonotone = "Monotone on %s: the whole voice on a single note.";
    const char* explainMonotoneOff = "Monotone off: the voice follows the allowed notes again.";
    const char* explainIntonation = "Intonation ×%s: departures from the average pitch are multiplied (1 = natural).";
    const char* explainSyllable = "New note after a gap of %s ms: each syllable picks its own note.";
    const char* explainSyllableOff = "New note after a gap: off, a note is held across short breaks.";
    const char* explainAmount = "Amount %s%: share of the correction applied.";
    const char* explainModuleOn = "Pitch module on.";
    const char* explainModuleOff = "Pitch module off: the voice passes unchanged.";
    const char* explainCorrectionOn = "Correction on: the voice is pulled onto notes.";
    const char* explainCorrectionOff = "Correction off: the voice keeps its melody, only transposed.";
    const char* noteNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
};

/// Vue du module de hauteur : la hauteur de la voix au fil du temps, avant et après le module.
///
/// - La voix d'origine (gris), telle que le module la détecte.
/// - La voix produite avec les réglages en cours, et avec les valeurs enregistrées du preset : toutes deux
///   recalculées sur les dernières secondes de voix à chaque changement de réglage. On voit donc tout de
///   suite ce qu'un réglage change, même sur une phrase déjà passée.
/// - Ce qui règle la correction : notes permises (là où la voix transposée tombe), zone libre autour
///   d'elles, note du mode monocorde, hauteur moyenne autour de laquelle l'intonation est amplifiée.
/// - Quand la voix se tait, la vue s'arrête sur la dernière phrase : on peut régler sur elle.
/// - Un réglage qui change ne fait pas sauter les courbes : elles glissent vers leur nouvelle forme en un
///   cinquième de seconde (transposition et zone libre aussi). L'œil voit d'où elles partent et où elles vont.
/// - Le réglage qui vient de bouger est expliqué : ce qu'il touche ressort, le reste s'estompe (sauf la trace du
///   preset, la référence), sa mesure est soulignée et une phrase dit ce qu'il fait, avec sa valeur. Le tout
///   s'efface quelques secondes après le dernier geste.
/// - Cadre commun des vues (Frame.h) : nom, état, légende, mesures (transposition, notes ou monocorde,
///   intonation), description.
///
/// Fil d'affichage uniquement (alloue dans prepare()). Les courbes sont calculées par le code même du
/// moteur (PitchCorrector), à partir des mesures qu'il publie : la vue montre ce que le moteur fait.
class PitchView {
public:
    struct Sample {
        long long time = 0;
        bool voiced = false;
        double input = 0.0;    ///< voix d'origine (MIDI fractionnaire)
        double current = 0.0;  ///< voix produite, réglages en cours
        double initial = 0.0;  ///< voix produite, preset enregistré
        double mean = 0.0;     ///< hauteur moyenne (réglages en cours), transposée comme la voix produite
        bool hasMean = false;
        bool gap = false;      ///< silence regroupé pendant l'arrêt sur la dernière phrase
        int repeat = 1;        ///< mesures représentées (silence regroupé : toutes celles reçues)
        // Courbes montrées au moment du dernier changement de réglage : point de départ de la glissade.
        double fromCurrent = 0.0, fromInitial = 0.0, fromMean = 0.0;
    };

    /// Fréquence d'échantillonnage de la source, et durée montrée.
    void prepare(double sampleRate, double visibleSeconds = 6.0);
    /// Oublie tout l'historique (autre source suivie).
    void clear() noexcept;

    /// Nouvelle mesure du moteur.
    void push(const PitchFrame& frame) noexcept;

    /// Réglages à montrer. Un changement recalcule les courbes sur tout l'historique.
    void setSettings(const PitchSettings& current, const PitchSettings& initial) noexcept;
    bool settingsDiffer() const noexcept { return differ_; }

    /// Temps écoulé depuis l'appel précédent, en secondes : fait avancer la glissade et l'explication après un
    /// changement de réglage. L'hôte l'appelle avant chaque dessin.
    void animate(double seconds) noexcept;
    /// Les courbes arrivent tout de suite à leur nouvelle forme (moins d'animations demandé par le système).
    void finishGlide() noexcept { glide_ = kGlideSeconds; }
    /// Une animation est en cours (glissade, fondu de l'explication) : l'hôte redessine à chaque image.
    bool animating() const noexcept;
    /// Change quand ce qui est montré change (mesure reçue, réglage) : l'hôte ne redessine qu'alors.
    std::uint64_t revision() const noexcept { return revision_; }
    ViewState state() const noexcept;

    /// Nom affiché en tête ; `selectable` : il ouvre le choix de la vue (chevron).
    void setTitle(std::string title, bool selectable) {
        title_ = std::move(title);
        selectable_ = selectable;
    }
    /// Le point (x, y) est sur le titre (dernier dessin) : l'hôte y ouvre le choix de la vue.
    bool titleHit(float x, float y) const noexcept { return x >= 0.0f && x <= titleRight_ && y >= 0.0f && y <= headerBottom_; }

    /// Réglage expliqué en ce moment (le seul à avoir bougé au dernier changement).
    enum class Focus { None, Shift, Notes, Zone, Snap, Smoothing, Monotone, Intonation, Syllable, Amount, Module, Correction };
    Focus focus() const noexcept { return emphasis() > 0.0 ? focus_ : Focus::None; }
    /// 1 pendant l'explication, puis décroît jusqu'à 0.
    double emphasis() const noexcept;
    /// Phrase qui explique le réglage en cours d'explication, avec sa valeur ; vide sinon.
    std::string explanation(const PitchLabels& labels) const;
    /// Mesures du cadre : transposition, notes permises (ou monocorde, ou correction coupée), intonation, dosage.
    std::vector<Metric> metrics(const PitchLabels& labels) const;
    /// Ce que fait le module avec les réglages en cours, en une phrase, sans valeurs.
    std::string description(const PitchLabels& labels) const;
    static constexpr double kExplainSeconds = 2.5;  ///< durée de l'explication après le dernier geste
    static constexpr double kFadeSeconds = 0.5;     ///< puis elle s'efface

    /// Pointeur au-dessus de la vue (bulle d'information), ou absent.
    void setPointer(bool inside, float x, float y) noexcept;

    void draw(Canvas& canvas, float width, float height, const Theme& theme, const PitchLabels& labels);

    std::size_t size() const noexcept { return count_; }
    /// i-ième mesure gardée, de la plus ancienne (0) à la plus récente : courbes calculées (valeurs d'arrivée).
    const Sample& sample(std::size_t i) const noexcept { return history_[(start_ + i) % history_.size()]; }
    /// Courbes telles qu'elles sont dessinées en ce moment (en cours de glissade, entre départ et arrivée).
    double shownCurrent(const Sample& s) const noexcept { return glided(s.fromCurrent, s.current); }
    double shownInitial(const Sample& s) const noexcept { return glided(s.fromInitial, s.initial); }
    double shownMean(const Sample& s) const noexcept { return glided(s.fromMean, s.mean); }

    static constexpr double kGlideSeconds = 0.2;

private:
    /// Valeur montrée entre `from` et `to`, selon l'avancée de la glissade (départ vif, arrivée douce).
    double glided(double from, double to) const noexcept {
        if (glide_ >= kGlideSeconds) return to;
        const double rest = 1.0 - glide_ / kGlideSeconds;
        return to + (from - to) * rest * rest * rest;
    }
    /// Fige les courbes montrées comme point de départ d'une nouvelle glissade.
    void startGlide() noexcept;
    double targetShift() const noexcept;     ///< transposition des réglages en cours (0 module coupé)
    double targetMonotone() const noexcept;  ///< note du monocorde en cours ; -1 sans monocorde
    double shownShift() const noexcept;
    double shownZone() const noexcept;
    double shownMonotone() const noexcept;
    /// Fait passer `times` fois la mesure `s` dans les deux corrections, et en déduit ses courbes.
    void step(Sample& s, int times) noexcept;
    void replay() noexcept;
    Sample& at(std::size_t i) noexcept { return history_[(start_ + i) % history_.size()]; }
    void append(const Sample& s) noexcept;
    /// Fin de la fenêtre montrée : la mesure la plus récente, ou l'arrêt sur la dernière phrase.
    long long viewEnd() const noexcept;
    bool paused() const noexcept;
    void updateRange(long long from, long long to) noexcept;

    double sampleRate_ = 44100.0;
    double visibleSeconds_ = 6.0;
    std::vector<Sample> history_;
    std::size_t start_ = 0;
    std::size_t count_ = 0;
    long long latest_ = -1;      ///< instant de la dernière mesure reçue
    long long lastVoiced_ = -1;  ///< instant de la dernière mesure voisée

    PitchSettings current_, initial_;
    bool differ_ = false;
    PitchCorrector currentCorrector_, initialCorrector_;

    double glide_ = kGlideSeconds;  ///< temps écoulé depuis le dernier changement de réglage (plafonné)
    Focus focus_ = Focus::None;
    double focusAge_ = kExplainSeconds + kFadeSeconds;  ///< temps écoulé depuis le dernier geste expliqué
    // Repères de la correction au départ de la glissade : transposition, zone libre, note du monocorde.
    double fromShift_ = 0.0, fromZone_ = 0.0, fromMonotone_ = -1.0;

    std::string title_;
    bool selectable_ = false;
    float titleRight_ = 0.0f, headerBottom_ = 0.0f;
    std::uint64_t revision_ = 0;

    float rangeLow_ = 48.0f, rangeHigh_ = 72.0f;  ///< notes montrées (MIDI)
    bool pointerInside_ = false;
    float pointerX_ = 0.0f, pointerY_ = 0.0f;
};

}  // namespace kbve::viz
