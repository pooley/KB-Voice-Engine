#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "kbve/EngineParams.h"
#include "kbve/viz/Canvas.h"
#include "kbve/viz/Gesture.h"
#include "kbve/viz/LiveBand.h"
#include "kbve/viz/ShadowChain.h"

namespace kbve::viz {

/// L'écran de la saturation et celui du bitcrusher dans la fenêtre du plugin, sous la bande en direct (LiveBand) : ce
/// que le module fait à chaque valeur de la voix, et à sa forme.
///
/// - À gauche, la courbe de transfert (entrée en abscisse, sortie en ordonnée) sur l'étendue de la voix montrée : celle
///   du module (Saturator::transfer ; pour le bitcrusher, l'arrondi à son pas de quantification, en escalier), la
///   diagonale « sans effet », et en silhouette la répartition des valeurs de la voix qui entre (le passage que montre
///   la bande). Saturation : le seuil d'arrondi de chaque côté (là où la courbe s'écarte de 10 % de sa pente au repos),
///   en vert. Celle du preset, si elle diffère, en pointillés.
/// - À droite, un court extrait de la voix, avant le module (gris) et après (ambre), lu dans la chaîne d'ombre : le
///   moteur lui-même (anti-repliement et maintien compris). 20 ms pour la saturation (les crêtes arrondies), 5 ms pour le
///   bitcrusher (les marches). L'extrait est pris au passage le plus fort de la dernière seconde de voix, calé sur un
///   passage par zéro montant : il ne bouge pas. Il reste au moins 4 s, puis s'efface lentement et le suivant apparaît.
///   Quand la chaîne d'ombre a recalculé (un réglage a changé), il est relu au même endroit. Saturation : chaque courbe
///   est ramenée à la même hauteur (on compare leurs formes ; la courbe de transfert donne les niveaux) ; bitcrusher :
///   la sortie garde l'échelle de l'entrée (ses marches tombent sur les pas).
/// - Un réglage retouché est expliqué (focus(), emphasis() ; la phrase est écrite par l'hôte) : ce qu'il touche ressort.
/// - Figé (moins d'animations demandé par le système) : rien ne glisse ni ne s'efface ; un extrait n'est remplacé que si
///   la chaîne d'ombre l'a oublié.
///
/// Fil d'affichage uniquement.
class ShapeScreen {
public:
    enum class Kind { Saturator, Bitcrusher };

    /// Noms écrits sur l'écran (traduits par l'hôte).
    struct Labels {
        std::string input = "INPUT", current = "CURRENT SETTINGS", preset = "PRESET", noEffect = "NO EFFECT";
        std::string inputAxis = "INPUT", outputAxis = "OUTPUT", waiting = "Waiting for the voice", ms = "ms";
        char decimal = '.';
    };

    static constexpr double kGlideSeconds = 0.2;        ///< la courbe glisse vers sa nouvelle forme
    static constexpr double kHoldSeconds = 4.0;         ///< un extrait reste au moins autant
    static constexpr double kFadeSeconds = 0.6;         ///< il s'efface, puis le suivant apparaît
    static constexpr double kLevelsEverySeconds = 0.25; ///< répartition de la voix remesurée au plus quatre fois par seconde
    static constexpr double kNoKnee = 1e9;              ///< pas de seuil d'arrondi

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

    /// De la voix est montrée (dans le passage de la bande).
    bool hasVoice() const noexcept { return hasLevels_; }
    /// Un extrait est montré.
    bool hasExtract() const noexcept { return begin_ >= 0; }
    const std::string& focus() const noexcept { return gesture_.focus(); }
    double emphasis() const noexcept { return gesture_.emphasis(); }
    bool settingsDiffer() const noexcept { return differ_; }

    /// Courbe du module (sortie pour une entrée x), réglages tenus ; x s'il est coupé.
    static double shape(Kind kind, const EngineParams& params, double x) noexcept;
    /// Étendue des valeurs montrées en abscisse : la crête de la voix montrée, arrondie au dixième (0,1 à 2).
    double range() const noexcept { return range_; }
    /// Crête de la voix montrée (valeur absolue la plus haute, à l'entrée du module).
    double peak() const noexcept { return peak_; }
    /// Saturation : entrée où la courbe s'écarte de 10 % de sa pente au repos, du côté positif (side > 0) ou négatif
    /// (valeur positive) ; kNoKnee si elle ne s'en écarte pas (ou module coupé).
    double knee(int side) const noexcept;
    /// Saturation : part des valeurs de la voix montrée au-delà du seuil d'arrondi (0..1).
    double share() const noexcept { return share_; }
    /// Bitcrusher : nombre de niveaux de quantification que la voix montrée parcourt (de sa crête négative à sa crête
    /// positive) ; 0 si le module est coupé.
    double voiceLevels() const noexcept;

    /// L'extrait : indice (chaîne d'ombre, entrée du module) de son premier échantillon, -1 sans extrait ; sa longueur ;
    /// son opacité (il s'efface entre deux extraits) ; ses échantillons : 0 l'entrée du module, 1 sa sortie avec le
    /// réglage en cours, 2 avec le preset (les sorties sont recalées sur l'entrée, latence du module retirée).
    long long extractIndex() const noexcept { return begin_; }
    std::size_t extractSamples() const noexcept { return window_; }
    double opacity() const noexcept { return fade_; }
    const std::vector<float>& extract(int curve) const noexcept { return extract_[curve]; }
    /// Passage du flux (positions de LiveBand) de la voix montrée dans l'extrait, pour son repère sur la bande ; faux
    /// sans extrait.
    bool extractSpan(const ShadowChain& chain, long long& begin, long long& end) const noexcept;

    void draw(Canvas& c, Rect area, const Labels& labels) const;

private:
    enum class Stage { Empty, In, Shown, Out };
    const char* module() const noexcept { return kind_ == Kind::Saturator ? "saturator" : "bitcrusher"; }
    int outputStage() const noexcept { return stage_ + 1; }
    /// Courbe du réglage en cours montrée en `x` (glissade comprise).
    double shownShape(double x) const noexcept;
    double shownRange() const noexcept;
    /// Valeurs de la voix qui entre, sur le passage [begin, end) du flux ; vrai si ce qui est montré a changé.
    bool measureLevels(const ShadowChain& chain, long long begin, long long end, bool frozen);
    void measureShare();
    void forgetExtract();
    long long pick(const ShadowChain& chain) const;
    bool keptBy(const ShadowChain& chain, long long begin) const noexcept;
    void load(const ShadowChain& chain, long long begin);
    void drawTransfer(Canvas& c, Rect plot, const Labels& labels) const;
    void drawExtract(Canvas& c, Rect plot, const Labels& labels) const;

    Kind kind_ = Kind::Saturator;
    int stage_ = 5;  ///< étage de l'entrée du module dans la chaîne d'ombre
    double sampleRate_ = 48000.0;

    // La voix montrée par la bande : ses valeurs (passages où elle parle), leur répartition, sa crête.
    std::vector<float> voiced_;
    std::vector<double> histogram_;
    double range_ = 1.0, peak_ = 0.0, share_ = 0.0, lowest_ = 0.0, highest_ = 0.0;
    double rangeFrom_ = 1.0, rangeGlide_ = kLevelsEverySeconds;  ///< l'étendue glisse vers sa nouvelle valeur
    bool hasLevels_ = false, shareDirty_ = false;
    long long shownBegin_ = -1, shownEnd_ = -1, levelsAt_ = -1;
    std::uint64_t levelsGeneration_ = ~std::uint64_t{0};
    double sinceLevels_ = 1e9;

    // La courbe (saturation) : ce qu'elle montrait au dernier réglage, sur une grille fixe de [-2, 2].
    std::vector<double> from_;
    double glide_ = kGlideSeconds;

    // L'extrait.
    std::size_t window_ = 960, anchor_ = 96, margin_ = 600;  ///< longueur, place du passage par zéro, recherche
    long long begin_ = -1, pending_ = -1;
    std::vector<float> extract_[3];
    Stage show_ = Stage::Empty;
    double fade_ = 0.0, shownFor_ = 0.0;
    bool stale_ = false;
    std::uint64_t generation_[2] = {~std::uint64_t{0}, ~std::uint64_t{0}};
    long long triedAt_ = -1;  ///< voix traitée par la chaîne à la dernière recherche d'un extrait
    long long lastProcessed_ = -1;

    EngineParams current_, initial_;
    bool differ_ = false, hasSettings_ = false, prepared_ = false;
    Gesture gesture_;
};

}  // namespace kbve::viz
