#pragma once
#include <algorithm>
#include <vector>

#include "kbve/Module.h"
#include "kbve/util/FractionalDelay.h"
#include "kbve/util/SmoothedValue.h"

namespace kbve {

/// Réglages de l'écho.
struct DelayParams {
    double timeMs = 350.0;   ///< temps entre deux répétitions, 20..2000 ms
    double feedback = 0.4;   ///< 0..0.95 : part de chaque répétition renvoyée (plus haut, plus de répétitions)
    double toneHz = 6000.0;  ///< 500..20000 Hz : les répétitions perdent leurs aigus au-dessus, un peu plus à chaque passage
    bool pingPong = false;   ///< répétitions alternées gauche / droite (stéréo)
    double mix = 0.35;       ///< 0..1 : niveau des répétitions, ajoutées à la voix (qui reste entière)
};

/// Écho : la voix répétée à intervalles réguliers, chaque répétition plus faible et plus sombre que la précédente,
/// comme un écho à bande ou un écho de montagne.
///
/// - Une ligne à retard par canal, lue à un retard fractionnaire ; le temps est lissé : le changer fait glisser
///   l'écho (comme une bande qui ralentit), sans clic.
/// - Dans la boucle, un passe-bas (couleur des répétitions) et un passe-haut fixe à 100 Hz (le grave ne s'accumule
///   pas). Répétitions renvoyées au plus à 95 % : l'écho s'éteint toujours.
/// - Ping-pong : la voix (canaux mélangés) entre à gauche, chaque répétition passe de l'autre côté. L'allumer ou
///   l'éteindre fait passer en 20 ms ce qui entre dans les lignes d'un trajet à l'autre : pas de clic, et les
///   répétitions déjà en route continuent.
/// - Sortie : la voix, plus les répétitions à leur niveau. Niveau nul : la voix passe telle quelle, au bit près.
/// - Sans latence ; un silence reste un silence.
class Delay final : public Module {
public:
    const char* id() const noexcept override { return "delay"; }
    static constexpr double kMinTimeMs = 20.0;
    static constexpr double kMaxTimeMs = 2000.0;

    void setParams(const DelayParams& params) noexcept;

    /// Temps entre deux répétitions, en secondes (le réglage ramené à 20..2000 ms).
    static double periodSeconds(const DelayParams& params) noexcept {
        return std::clamp(params.timeMs, kMinTimeMs, kMaxTimeMs) * 0.001;
    }

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(float* const* channels, int numChannels, int numFrames) noexcept override;

private:
    /// Coupé (niveau à zéro, lissage terminé), le module laisse passer la voix sans calculer. Il repart de
    /// son état de départ quand on le rallume, sous la montée du dosage (restart : tout sauf le dosage).
    void restart() noexcept;
    /// Filtres de la boucle d'un canal (un pôle chacun).
    struct Loop {
        float low = 0.0f;   ///< état du passe-bas
        float high = 0.0f;  ///< état du passe-haut (grave retiré)
    };
    float filter(Loop& loop, float x) const noexcept;

    DelayParams params_;
    double sampleRate_ = 44100.0;
    SmoothedValue time_, feedback_, mix_, tone_;
    SmoothedValue pingPong_;  ///< 1 : ping-pong ; 0 : écho par canal ; entre les deux, le fondu d'une bascule
    float highCoeff_ = 0.0f;
    std::vector<FractionalDelay> lines_;
    std::vector<Loop> loops_;
};

}  // namespace kbve
