#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "kbve/EngineParams.h"
#include "kbve/util/Biquad.h"
#include "kbve/viz/Canvas.h"
#include "kbve/viz/Gesture.h"
#include "kbve/viz/LiveBand.h"
#include "kbve/viz/ShadowChain.h"

namespace kbve::viz {

/// L'écran du compresseur et celui du de-esser dans la fenêtre du plugin, sous la bande en direct (LiveBand) et sur son
/// temps, comme celui de la hauteur : ce que le module reçoit et ce qu'il rend s'écrit au même curseur que le niveau
/// au-dessus. Les signaux sont ceux de la chaîne d'ombre (ShadowChain : le code même du moteur, avec le réglage en
/// cours et avec les valeurs du preset), recalés sur le temps de la bande (la latence des modules qui précèdent est
/// retirée), mesurés par tranches de 10 ms, comme la bande.
///
/// - Compresseur : en haut, le niveau crête de la voix avant le module (gris) et après (ambre), de -60 à 0 dB ; le seuil
///   de la compression classique en vert quand elle agit. Dessous, le gain appliqué (sortie - entrée), là où la voix
///   parle, de -18 à +18 dB : sous 0, le module baisse la voix ; au-dessus, il la remonte (le nivellement remonte les
///   passages faibles).
/// - De-esser : en haut, la bande des sifflantes (le passe-haut de détection du module, à la fréquence réglée), avant et
///   après le module, et le seuil ; dessous, la baisse de cette bande, de 0 à -12 dB (-24 si la réduction max le
///   demande).
/// - Un réglage retouché : la chaîne d'ombre recalcule la voix déjà écrite, et les courbes glissent vers leur nouvelle
///   forme ; la trace du preset apparaît en pointillés. Le réglage qui vient de bouger est expliqué (focus(),
///   emphasis() ; la phrase est écrite par l'hôte) : ce qu'il touche ressort, le reste s'estompe.
/// - Figé (moins d'animations demandé par le système) : l'écran montre, comme la bande, la dernière traversée
///   complète ; rien ne glisse.
///
/// Fil d'affichage uniquement.
class DynamicsScreen {
public:
    enum class Kind { Compressor, DeEsser };

    /// Noms écrits sur l'écran (traduits par l'hôte).
    struct Labels {
        std::string input = "INPUT", current = "CURRENT SETTINGS", preset = "PRESET", threshold = "THRESHOLD";
        std::string gain = "GAIN APPLIED", db = "dB";
    };

    static constexpr double kGlideSeconds = 0.2;  ///< les courbes glissent vers leur nouvelle forme
    static constexpr double kExplainSeconds = Gesture::kExplainSeconds;
    static constexpr double kFadeSeconds = Gesture::kFadeSeconds;
    static constexpr double kFloorDb = -60.0;  ///< bas de l'échelle des niveaux

    void prepare(double sampleRate);
    /// Le module montré ; en changer efface ce qui était écrit.
    void setKind(Kind kind);
    Kind kind() const noexcept { return kind_; }
    /// Étages de la chaîne d'ombre que l'écran lit (pour ShadowChain::setStages) : l'entrée et la sortie du module.
    unsigned stages() const noexcept;
    /// Réglage en cours et valeurs du preset. Un seul réglage du module qui change est un geste, expliqué.
    void setSettings(const EngineParams& current, const EngineParams& initial);
    /// Une image : reprend ce que la chaîne d'ombre a calculé, sur le passage que montre la bande. `seconds` : temps
    /// écoulé depuis la précédente. Vrai s'il faut redessiner.
    bool update(const ShadowChain& chain, const LiveBand& band, double seconds, bool frozen);

    /// De la voix est montrée.
    bool hasVoice() const noexcept { return voiced_; }
    /// Le réglage qui vient de bouger, pendant son explication : son identifiant (« compressor.threshold »,
    /// « compressor.enabled » quand on allume ou coupe le module) ; vide sinon.
    const std::string& focus() const noexcept { return gesture_.focus(); }
    /// Force de l'explication : 1 pendant kExplainSeconds, puis s'efface en kFadeSeconds.
    double emphasis() const noexcept { return gesture_.emphasis(); }

    // Mesures sur la voix montrée, aux passages où elle parle (réglage en cours, sauf indication).
    /// Écart entre passages forts et faibles (dB ; niveau dépassé 10 % du temps moins niveau dépassé 90 % du temps) :
    /// 0 avant le module, 1 après avec le preset, 2 après avec le réglage en cours.
    double gap(int curve) const noexcept { return gap_[curve]; }
    /// Gain moyen appliqué (dB).
    double meanGain() const noexcept { return meanGain_; }
    /// Plus forte baisse (dB, négative ; 0 si le module ne baisse jamais).
    double maxReduction() const noexcept { return maxReduction_; }
    /// De-esser : part des passages où la bande des sifflantes baisse de plus d'1 dB (0..1) : 0 preset, 1 réglage en
    /// cours.
    double reducedShare(int which) const noexcept { return share_[which]; }
    /// Les valeurs du preset diffèrent du réglage en cours (pour ce module).
    bool settingsDiffer() const noexcept { return differ_; }
    /// Niveaux crête (dB, au plus bas kFloorDb) de ce qui entre dans le module et de ce qui en sort (réglage en cours ;
    /// la bande des sifflantes pour le de-esser), dans la tranche de 10 ms qui contient `position` (dans le flux, comme
    /// la bande) ; faux s'ils n'y sont pas.
    bool levels(long long position, float& input, float& output) const noexcept;

    void draw(Canvas& c, Rect area, const LiveBand& band, const Labels& labels) const;

private:
    /// Signaux mesurés : l'entrée du module, sa sortie avec le preset, sa sortie avec le réglage en cours (bande des
    /// sifflantes pour le de-esser), et la voix entière qui entre (pour savoir où elle parle).
    enum Signal { kIn = 0, kPreset = 1, kOut = 2, kVoice = 3, kSignals = 4 };
    struct Slot {
        long long number = -1;
        float peak[kSignals] = {};
        double squares[kSignals] = {};
        int count[kSignals] = {};
        float envFrom[3] = {};   ///< niveau montré au dernier recalcul (glissade) ; NaN : rien
        float gainFrom[2] = {};  ///< gain montré au dernier recalcul : preset, réglage en cours ; NaN : rien
    };

    const char* module() const noexcept { return kind_ == Kind::Compressor ? "compressor" : "deesser"; }
    int inputStage() const noexcept { return stage_; }
    int outputStage() const noexcept { return stage_ + 1; }
    Slot& slot(long long number) noexcept;
    const Slot* find(long long number) const noexcept;
    /// Niveau crête (dB) et gain (dB, sortie - entrée en efficace) que l'écran montre pour une tranche.
    float envelope(const Slot& s, int curve) const noexcept;
    float gain(const Slot& s, int which) const noexcept;  ///< 0 preset, 1 réglage en cours
    float targetEnvelope(const Slot& s, int curve) const noexcept;
    float targetGain(const Slot& s, int which) const noexcept;
    bool voicedSlot(const Slot& s) const noexcept;
    /// Recommence le signal `k` depuis le plus ancien échantillon gardé.
    void restart(int k, const ShadowChain& chain);
    /// Mesure le signal `k` jusqu'à `end` (indices gardés), dans les tranches à partir de `minNumber`.
    void advance(int k, const ShadowChain& chain, long long end, long long minNumber);
    void startGlide();
    void measure(long long begin, long long end);

    Kind kind_ = Kind::Compressor;
    int stage_ = 1;  ///< étage de l'entrée du module dans la chaîne d'ombre
    double sampleRate_ = 48000.0;
    long long slice_ = 480;
    std::vector<Slot> ring_;
    long long done_[kSignals] = {-1, -1, -1, -1};  ///< prochain indice gardé à mesurer, par signal
    Biquad band_[kSignals];                        ///< passe-haut des sifflantes (de-esser), par signal
    double bandHz_ = 0.0;
    std::uint64_t generation_[2] = {~std::uint64_t{0}, ~std::uint64_t{0}};
    long long processed_ = -1;

    EngineParams current_, initial_;
    bool differ_ = false;
    Gesture gesture_;
    double glide_ = kGlideSeconds;
    bool voiced_ = false;

    double gap_[3] = {0.0, 0.0, 0.0};
    double meanGain_ = 0.0, maxReduction_ = 0.0;
    double share_[2] = {0.0, 0.0};
};

}  // namespace kbve::viz
