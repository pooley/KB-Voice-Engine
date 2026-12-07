#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "kbve/EngineParams.h"
#include "kbve/viz/Canvas.h"
#include "kbve/viz/ShadowChain.h"

namespace kbve::viz {

/// Le zoom de l'écran du modulateur en anneau dans la fenêtre du plugin (celui de la maquette), sous la bande en direct
/// (LiveBand) : deux plans, la voix et la porteuse superposées (on voit ce qui va être multiplié), puis le résultat.
/// 32 ms de son au ralenti ×1/100 : une seconde à l'écran montre 10 ms de son, un tiers de la largeur.
///
/// - La voix : un extrait de la voix réelle, pris dans la chaîne d'ombre (réglages en cours) à l'entrée du module ;
///   elle a donc passé les modules placés avant lui. L'extrait est le passage le plus fort de la dernière seconde de
///   voix ; son niveau est ramené à la hauteur du plan, et le résultat suit le même facteur.
/// - La porteuse : celle que le moteur a réellement multipliée avec la voix (sa phase, notée par le module : fréquence
///   fixe, ou qui suit la voix avec son glissement), canal gauche ; celle de droite, décalée par l'écart stéréo, en
///   pointillés. Module coupé, le moteur ne la calcule pas : elle est alors reconstituée (fréquence réglée, ou multiple
///   de la hauteur de la voix).
/// - Le résultat (canal gauche) est calculé ici avec les formules du module (RingModulator::carrier, son passe-haut) :
///   il suit aussitôt la forme de la porteuse et le dosage.
/// - L'extrait défile pendant 4 s, puis s'efface et un nouveau apparaît, pris dans le son le plus récent : la bande en
///   direct montre d'où il vient. Quand la chaîne d'ombre a recalculé (un réglage a changé), l'extrait est relu au
///   même endroit : la porteuse garde sa phase au milieu de l'écran, seules sa fréquence et sa forme changent. S'il
///   n'est plus gardé, un nouveau le remplace.
/// - Figé (moins d'animations demandé par le système) : rien ne défile ni ne s'efface ; un extrait n'est remplacé que si
///   la chaîne d'ombre l'a oublié.
class RingScope {
public:
    /// Noms des courbes, écrits à leur couleur au coin de leur plan (traduits par l'hôte).
    struct Labels {
        std::string voice = "VOICE", carrier = "CARRIER", right = "RIGHT DASHED", result = "RESULT";
    };

    static constexpr double kWindowSeconds = 0.032;  ///< son montré à l'écran
    static constexpr double kSlowdown = 100.0;       ///< une seconde à l'écran : 1/100 s de son
    static constexpr double kTravelSeconds = 0.04;   ///< son parcouru par un extrait (4 s à l'écran)
    static constexpr double kFadeSeconds = 0.6;      ///< un extrait s'efface, puis le suivant apparaît

    void prepare(double sampleRate);
    /// Une image : `seconds` écoulées depuis la précédente ; `params` : les réglages en cours (ceux de la copie
    /// Current de la chaîne) ; `frozen` : rien ne défile. Vrai s'il faut redessiner.
    bool update(const ShadowChain& chain, const EngineParams& params, double seconds, bool frozen);

    bool hasVoice() const noexcept { return !voice_.empty(); }
    /// Fréquence moyenne de la porteuse dans la fenêtre montrée (Hz) ; 0 sans voix.
    double carrierHz() const noexcept;
    /// Indice (chaîne d'ombre) du premier échantillon montré ; -1 sans voix.
    long long shownIndex() const noexcept;
    /// Échantillons montrés à la fois (32 ms de son).
    std::size_t windowSamples() const noexcept { return window_; }
    /// Opacité des courbes (0..1) : elles s'effacent entre deux extraits.
    double opacity() const noexcept { return fade_; }
    /// Ce que l'écran a calculé à l'indice `index` de la chaîne (dans l'extrait ; 0 en dehors) : la phase de la
    /// porteuse (cycles, déroulée, sans le déphasage stéréo) et la sortie du module, canal gauche.
    double carrierPhaseAt(long long index) const noexcept;
    float resultAt(long long index) const noexcept;

    /// Dessine les deux plans dans `plot` (sans voix : leurs seuls repères, l'hôte y écrit qu'il l'attend). `dimmed` :
    /// module coupé (courbes à demi effacées, presque grises). Les courbes débordent un peu : l'hôte découpe à `plot`.
    void draw(Canvas& c, Rect plot, const Labels& labels, bool dimmed) const;
    /// La forme de la porteuse sur une période : gauche, et droite en pointillés si l'écart stéréo la décale (l'hôte
    /// découpe à `plot`).
    static void drawShape(Canvas& c, Rect plot, const RingModulatorParams& params, bool dimmed);

private:
    enum class Stage { Empty, In, Shown, Out };
    /// Début (indice de la chaîne) du meilleur extrait gardé, -1 s'il n'y en a pas.
    long long pick(const ShadowChain& chain) const;
    /// Lit l'extrait qui commence à `begin`. `keepPhase` : la porteuse garde sa phase au milieu de l'écran.
    void load(const ShadowChain& chain, const EngineParams& params, long long begin, bool keepPhase);
    bool keptBy(const ShadowChain& chain) const noexcept;
    void computeResult(const EngineParams& params);
    std::size_t length() const noexcept { return preroll_ + window_ + travel_ + 2; }

    double sampleRate_ = 48000.0;
    std::size_t window_ = 1536, travel_ = 6144, preroll_ = 4800;
    Stage stage_ = Stage::Empty;
    long long begin_ = -1;             ///< indice de la chaîne du premier échantillon gardé (pré-roulement compris)
    std::vector<float> voice_;         ///< entrée du module
    std::vector<double> phase_;        ///< phase de la porteuse (cycles, déroulée)
    std::vector<float> result_;        ///< sortie du module, canal gauche
    float gain_ = 1.0f;                ///< ramène la voix à la hauteur du plan
    double cursor_ = 0.0;              ///< début de la fenêtre, en échantillons après le pré-roulement
    double fade_ = 0.0;
    bool stale_ = false;               ///< l'extrait doit être remplacé (la chaîne ne le garde plus)
    std::uint64_t generation_ = ~std::uint64_t{0};
    long long triedAt_ = -1;           ///< voix traitée par la chaîne à la dernière recherche vaine d'un extrait
    std::uint64_t triedGeneration_ = 0;
    RingModulatorParams computed_;     ///< réglages du résultat calculé
    bool computedOn_ = false;
};

}  // namespace kbve::viz
