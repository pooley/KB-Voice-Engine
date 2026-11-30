#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "kbve/Engine.h"
#include "kbve/viz/Canvas.h"
#include "kbve/viz/Frame.h"
#include "kbve/viz/ShadowChain.h"
#include "kbve/viz/Theme.h"

namespace kbve::viz {

/// Textes des vues qui lisent la chaîne d'ombre (modules et timbre), traduits par l'hôte. Pointeurs vers des
/// chaînes qui vivent aussi longtemps que les vues. « %s » : valeurs insérées dans l'ordre.
struct ViewLabels {
    FrameLabels frame;  ///< légende, états
    const char* colon = ": ";
    const char* on = "on";
    const char* off = "off";
    const char* semitones = "semitones";
    const char* hz = "Hz";
    const char* db = "dB";
    const char* ms = "ms";
    const char* percent = "%s%";  ///< « 50 % » en français
    char decimal = '.';
    /// Description d'un module coupé (« %s », s'il y est : son nom).
    const char* moduleOff = "Module off: the voice passes unchanged.";
    /// Nom affiché d'un réglage (identifiant de la table du cœur, ou « module.enabled » pour un module) ;
    /// absent : l'identifiant lui-même.
    const char* (*parameterName)(const char* id) = nullptr;
    /// Zones du spectre : graves, médiums, présence, aigus.
    const char* regionNames[4] = {"Lows", "Mids", "Presence", "Highs"};
    /// Les mêmes, dans une phrase (« graves −14 dB »).
    const char* regionWords[4] = {"lows", "mids", "presence", "highs"};

    // Libellés des mesures.
    const char* gap = "Gap";
    const char* maxReduction = "Max reduction";
    const char* gain = "Mean gain";
    const char* amount = "Mix";
    const char* leveling = "Leveling";  ///< part de la courbe de KlubBot dans le compresseur
    const char* cutoff = "Cutoff";
    const char* band = "Band";
    const char* frequency = "Frequency";
    const char* harmonics = "Harmonics";
    const char* odd = "odd";
    const char* all = "all";
    const char* ringing = "Ringing";
    const char* carrier = "Carrier";
    const char* follows = "Follows voice";
    const char* drive = "Drive";
    const char* threshold = "Threshold";
    const char* inCurve = "In the curve";
    const char* rate = "Rate";
    const char* resolution = "Resolution";
    const char* bits = "bits";
    const char* time = "Time";
    const char* repeats = "Repeats";
    const char* level = "Level";
    const char* size = "Size";
    const char* decay = "Decay";
    const char* brightness = "Brightness";
    const char* sibilance = "Sibilance reduced";

    // Descriptions (une phrase en mots, sans les valeurs : elles sont dans les mesures).
    const char* compressorText = "Brings loud and soft passages closer: a more even voice.";
    const char* lowCutText = "12 dB per octave: everything lower than the cutoff is attenuated.";
    const char* bandText = "Keeps the band between the two cutoffs, like a speaker or a radio.";
    const char* resonatorText = "Makes the frequency and its harmonics ring: metallic tone.";
    const char* ringTrackText = "The carrier follows the voice: synthetic sound, no buzz.";
    const char* ringFixedText = "The voice is multiplied by the carrier: chopped, metallic sound.";
    const char* saturatorText = "Beyond the threshold, the peaks are rounded.";
    const char* asymmetric = " Asymmetry: even harmonics, a dirtier sound.";
    const char* crushText = "The voice is held in steps and rounded to %s levels: digital grain.";
    const char* timbreVsInput = "Compared with the original voice, levels matched.";
    const char* timbreVsPreset = "Compared with the saved preset, levels matched.";
    const char* echoText = "Each repeat comes back after the same time, a little quieter and darker.";
    const char* pingPongText = " Left, right, in turn.";
    const char* deesserText = "Softens the sibilants (s, sh) when they go over the threshold, without touching the rest of the voice.";
    const char* reverbText = "The voice lingers in the room: its reflections fade little by little, the highs first.";

    // Effet mesuré d'un geste (après « réglage valeur : »).
    const char* brightnessEffect = "brightness %s → %s Hz";
    const char* gapEffect = "gap %s → %s dB";
    const char* ringingEffect = "rings %s ms";
    const char* shareEffect = "%s% of the voice in the curve";
    const char* repeatsEffect = "%s audible repeats";
    const char* decayEffect = "fades in %s s";
    const char* sibilanceEffect = "voice reduced %s → %s %";
    const char* unchanged = "no audible change";

    // Repères et voies.
    const char* equalized = "levels matched";
    const char* noEffect = "no effect";
    const char* inputAxis = "Input";
    const char* outputAxis = "Output";
    const char* gainLane = "Gain";
    const char* laneVoice = "Voice";
    const char* laneCarrier = "Carrier";
    const char* laneProduct = "Product";
};

/// Base des vues qui lisent la chaîne d'ombre. Elle dessine le cadre commun (Frame.h) : nom du module, état,
/// légende Entrée / Preset / Actuel, mesures, description ou explication du geste ; chaque vue fournit ses mesures
/// et son tracé.
///
/// Quand un seul réglage de la vue bouge, sa mesure est soulignée et la description cède la place à son
/// explication (« Fréquence 900 Hz : graves −20 dB ») le temps du geste, puis revient.
class ChainView {
public:
    virtual ~ChainView() = default;

    virtual void prepare(double sampleRate) { (void)sampleRate; }
    /// Nom affiché en tête ; `selectable` : il ouvre le choix de la vue (chevron).
    void setTitle(std::string title, bool selectable) {
        title_ = std::move(title);
        selectable_ = selectable;
    }
    /// Réglages en cours et valeurs enregistrées du preset : sert à expliquer un geste.
    void setSettings(const EngineParams& current, const EngineParams& initial);
    /// Une image : mesures sur la chaîne d'ombre, glissade, explication. `seconds` : temps écoulé.
    void update(const ShadowChain& chain, double seconds);
    void setPointer(bool inside, float x, float y) noexcept;
    void draw(Canvas& canvas, float width, float height, const Theme& theme, const ViewLabels& labels);

    /// Le point (x, y) est sur le titre (dernier dessin) : l'hôte y ouvre le choix de la vue.
    bool titleHit(float x, float y) const noexcept { return x >= 0.0f && x <= titleRight_ && y >= 0.0f && y <= headerBottom_; }
    /// Change quand ce qui est montré change : l'hôte ne redessine qu'alors (ou pendant une animation).
    std::uint64_t revision() const noexcept { return revision_; }
    /// Une animation est en cours (glissade, fondu de l'explication, défilement au ralenti).
    bool animating() const noexcept;

    ViewState state() const noexcept;
    virtual std::vector<Metric> metrics(const ViewLabels& labels) const = 0;
    virtual std::string description(const ViewLabels& labels) const = 0;
    /// Réglage expliqué (seul à avoir bougé au dernier changement) : identifiant, ou vide.
    const std::string& explained() const noexcept { return emphasis() > 0.0 ? changed_ : empty_; }
    double emphasis() const noexcept;
    std::string explanation(const ViewLabels& labels) const;
    bool hasData() const noexcept { return hasData_; }

    static constexpr double kGlideSeconds = 0.2;
    static constexpr double kExplainSeconds = 2.5;
    static constexpr double kFadeSeconds = 0.5;

protected:
    /// Module montré (préfixe de ses réglages : « filter »…) ; nullptr : toute la chaîne (timbre).
    virtual const char* module() const noexcept = 0;
    /// Le réglage `id` concerne-t-il cette vue (et mérite une explication) ? Par défaut : ceux de son module.
    bool explains(const char* id) const;
    /// Effet mesuré du geste, après « réglage valeur : » ; vide : la valeur seule.
    virtual std::string effect(const ViewLabels& labels) const { (void)labels; return std::string(); }
    /// Début d'un geste sur un réglage : la vue mémorise son état « avant ».
    virtual void gestureStarted() {}
    /// Mesures sur la chaîne. Appeler touch() si ce qui est montré change ; startGlide() avant de changer des
    /// valeurs qui doivent glisser.
    virtual void refresh(const ShadowChain& chain) = 0;
    /// Animation continue propre à la vue (défilement au ralenti).
    virtual bool moving() const noexcept { return false; }
    /// L'entrée est montrée en silhouette (allure de la voix) plutôt qu'en trait : la légende le reprend.
    virtual bool inputAsSilhouette() const noexcept { return false; }
    virtual float leftMargin(Canvas& canvas, const ViewLabels& labels) const;
    float rightMargin(Canvas& canvas, const ViewLabels& labels) const { (void)canvas; (void)labels; return 0.0f; }
    /// Ligne réservée au-dessus du tracé (noms de zones, repères).
    virtual float topExtra(Canvas& canvas) const { (void)canvas; return 0.0f; }
    virtual void drawPlot(Canvas& c, float left, float top, float right, float bottom, const Theme& theme,
                          const ViewLabels& labels) = 0;

    double glided(double from, double to) const noexcept;
    void startGlide() noexcept { glide_ = 0.0; }
    void touch() noexcept { ++revision_; }
    const EngineParams& current() const noexcept { return current_; }
    const EngineParams& initial() const noexcept { return initial_; }
    bool differ() const noexcept { return differ_; }
    /// Nom affiché d'un réglage ou d'un module.
    static std::string name(const ViewLabels& labels, const std::string& id);
    /// Étages de la chaîne d'ombre où lire l'entrée et la sortie du module de la vue (registre des modules, Modules.h).
    int inputStage() const noexcept { return stageOf(module()) - 1; }
    int outputStage() const noexcept { return stageOf(module()); }
    /// Le module `module` (préfixe) est-il actif dans les réglages en cours ?
    bool moduleOn(const char* module) const noexcept;
    /// Valeur d'un réglage dans le preset quand elle diffère du réglage en cours (« avant → après »), sinon vide.
    std::string previousOf(const char* id, const std::string& formatted) const;

    bool hasData_ = false;  ///< il y a quelque chose à tracer
    bool voiced_ = false;   ///< une voix a déjà été reçue
    bool paused_ = false;
    bool pointerInside_ = false;
    float pointerX_ = 0.0f, pointerY_ = 0.0f;
    double frameSeconds_ = 0.0;  ///< temps écoulé depuis l'image précédente (animations au ralenti)

private:
    std::string title_;
    bool selectable_ = false;
    float titleRight_ = 0.0f, headerBottom_ = 0.0f;
    std::uint64_t revision_ = 0;
    EngineParams current_, initial_;
    bool differ_ = false;
    std::string changed_, empty_;
    double changedValue_ = 0.0;
    double focusAge_ = kExplainSeconds + kFadeSeconds;
    double glide_ = kGlideSeconds;
};

}  // namespace kbve::viz
