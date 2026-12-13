#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "kbve/EngineParams.h"
#include "kbve/viz/Canvas.h"
#include "kbve/viz/ExtractCycle.h"
#include "kbve/viz/Gesture.h"
#include "kbve/viz/LiveBand.h"
#include "kbve/viz/ModuleViews.h"
#include "kbve/viz/ShadowChain.h"

namespace kbve::viz {

/// L'écran de l'écho et celui de la réverbération dans la fenêtre du plugin, sous la bande en direct (LiveBand) : ce
/// qui reste de la voix quand elle se tait.
///
/// - À gauche, un son bref passé dans le module seul (son code même, mesuré comme le font les vues d'OBS, EchoView et
///   ReverbView) : la voix, en gris, à l'instant zéro, puis pour l'écho chaque répétition en barre, à son temps et à son
///   niveau (gain à 1 kHz), le temps entre deux répétitions et leur extinction en vert ; pour la réverbération, la
///   courbe d'extinction (énergie par tranches de 10 ms, à 1 kHz) et, en vert, la pente qui donne sa durée (60 dB).
///   Celles du preset, s'il diffère, en pointillés.
/// - À droite, la fin de la dernière phrase, lue dans la chaîne d'ombre : le niveau de la voix qui entre dans le module
///   (gris) et de ce qui en sort (ambre), par tranches de 10 ms, de 0,3 s avant la fin de la voix à 1 s après (la chaîne
///   garde une seconde de silence), sur l'échelle de la bande. On y voit la queue que le module ajoute à la voix ;
///   écho : là où retombent ses répétitions, repérées en vert. L'extrait est la fin de phrase suivie du plus long
///   silence, parmi les dernières secondes que montre la bande, et il y est repéré ; son cycle : ExtractCycle.
/// - Un réglage retouché : les répétitions ou la courbe glissent vers leur nouvelle forme, l'échelle des temps avec
///   elles ; le réglage est expliqué (focus(), emphasis() ; la phrase est écrite par l'hôte).
/// - Figé (moins d'animations demandé par le système) : rien ne glisse ni ne s'efface.
///
/// Fil d'affichage uniquement.
class TailScreen {
public:
    enum class Kind { Delay, Reverb };

    /// Noms écrits sur l'écran (traduits par l'hôte).
    struct Labels {
        std::string input = "INPUT", current = "CURRENT SETTINGS", preset = "PRESET", db = "dB";
        std::string impulse = "A SHORT SOUND", phrase = "END OF THE LAST PHRASE", waiting = "Waiting for the voice";
        std::string s = "s", ms = "ms";
        char decimal = '.';
    };

    static constexpr double kGlideSeconds = 0.2;          ///< les répétitions ou la courbe glissent vers leur nouvelle forme
    static constexpr double kMeasureEverySeconds = 0.125; ///< son bref remesuré au plus huit fois par seconde
    static constexpr double kSliceSeconds = 0.01;         ///< extrait : tranches de 10 ms
    static constexpr double kBeforeSeconds = 0.3;         ///< extrait : avant la fin de la voix
    static constexpr double kAfterSeconds = 1.0;          ///< après (la chaîne d'ombre garde une seconde de silence)
    static constexpr double kQuietSeconds = 0.25;         ///< une fin de phrase est suivie d'au moins autant de silence
    static constexpr double kSearchSeconds = 4.0;         ///< cherchée parmi les dernières secondes de voix
    static constexpr double kFloorDb = -60.0;             ///< bas de l'échelle de l'extrait (celle de la bande)

    void prepare(double sampleRate);
    /// Le module montré ; en changer efface ce qui était montré.
    void setKind(Kind kind);
    Kind kind() const noexcept { return kind_; }
    /// Étages de la chaîne d'ombre que l'écran lit (pour ShadowChain::setStages) : l'entrée et la sortie du module.
    unsigned stages() const noexcept;
    /// Réglage en cours et valeurs du preset. Un seul réglage du module qui change est un geste, expliqué.
    void setSettings(const EngineParams& current, const EngineParams& initial);
    /// Une image : `seconds` écoulées depuis la précédente. Vrai s'il faut redessiner.
    bool update(const ShadowChain& chain, const LiveBand& band, double seconds, bool frozen);

    const std::string& focus() const noexcept { return gesture_.focus(); }
    double emphasis() const noexcept { return gesture_.emphasis(); }
    bool settingsDiffer() const noexcept { return differ_; }

    /// Le son bref : répétitions de l'écho (0 preset, 1 réglage en cours, mesurées sans glissade).
    const std::vector<EchoView::Tap>& taps(int which) const noexcept { return taps_[which]; }
    /// Répétitions audibles (au-dessus de EchoView::kAudibleDb).
    int repeats(int which) const noexcept;
    /// Durée mesurée de la réverbération (extinction de 60 dB, s) ; 0 sans réverbération.
    double decaySeconds(int which) const noexcept { return decay_[which].seconds; }
    /// Niveau de l'extinction (dB, voix = 0 dB) de la tranche qui contient `seconds` ; ReverbView::kMissingDb sans.
    double decayDb(int which, double seconds) const noexcept;
    /// Durée montrée après le son bref (s), pour le réglage en cours et le preset.
    double span() const noexcept { return spanTo_; }

    /// Un extrait est montré.
    bool hasExtract() const noexcept { return cycle_.shown(); }
    /// Début de l'extrait (indice gardé de la chaîne, entrée du module), kBeforeSeconds avant la fin de la voix ; -1 sans.
    long long extractIndex() const noexcept { return cycle_.begin(); }
    /// Échantillons d'une tranche ; tranches de l'extrait ; tranches lues (la voix contiguë et déjà traitée).
    long long sliceSamples() const noexcept { return slice_; }
    std::size_t extractSlices() const noexcept { return slices_; }
    std::size_t extractValid() const noexcept { return valid_; }
    /// Niveau efficace (dB) de chaque tranche : 0 l'entrée du module, 1 sa sortie avec le réglage en cours, 2 avec le
    /// preset (sorties recalées sur l'entrée, latence du module retirée).
    const std::vector<float>& extractDb(int curve) const noexcept { return levels_[curve]; }
    double opacity() const noexcept { return cycle_.opacity(); }
    /// Passage du flux (positions de LiveBand) de l'extrait lu, pour son repère sur la bande ; faux sans extrait.
    bool extractSpan(const ShadowChain& chain, long long& begin, long long& end) const noexcept;

    void draw(Canvas& c, Rect area, const Labels& labels) const;

private:
    const char* module() const noexcept { return kind_ == Kind::Delay ? "delay" : "reverb"; }
    int outputStage() const noexcept { return stage_ + 1; }
    long long moduleDelay(const ShadowChain& chain) const noexcept;
    void measure(int which);
    double spanFor() const;      ///< durée à montrer pour les mesures
    double shownSpan() const noexcept;
    std::vector<EchoView::Tap> shownTaps(int which) const;
    double shownDecayDb(int which, std::size_t slice) const noexcept;
    long long stream(const ShadowChain& chain, long long at) const noexcept;  ///< position dans le flux d'un indice de l'entrée
    long long pick(const ShadowChain& chain, const LiveBand& band);
    bool keptBy(const ShadowChain& chain, long long begin) const noexcept;
    void load(const ShadowChain& chain, long long begin);
    void drawImpulse(Canvas& c, Rect plot, const Labels& labels) const;
    void drawExtract(Canvas& c, Rect plot, const Labels& labels) const;

    Kind kind_ = Kind::Delay;
    int stage_ = 9;  ///< étage de l'entrée du module dans la chaîne d'ombre
    double sampleRate_ = 48000.0;
    bool prepared_ = false;

    // Le son bref : mesuré, et ce qui était montré au dernier changement (glissade).
    std::vector<EchoView::Tap> taps_[2], tapsFrom_[2];
    ReverbView::Decay decay_[2];
    std::vector<double> decayFrom_[2];
    bool dirty_[2] = {true, true};
    bool measured_ = false;
    double sinceMeasure_ = 1e9, glide_ = kGlideSeconds;
    double spanFrom_ = 1.0, spanTo_ = 1.0;

    // L'extrait.
    long long slice_ = 480;
    std::size_t slices_ = 130, valid_ = 0;
    std::vector<float> levels_[3];
    ExtractCycle cycle_;
    std::vector<char> voicedCache_;  ///< voisement des tranches de la voix reçue, de la tranche cacheFirst_ (indice / slice_)
    long long cacheFirst_ = 0;

    EngineParams current_, initial_;
    bool differ_ = false;
    Gesture gesture_;
};

}  // namespace kbve::viz
