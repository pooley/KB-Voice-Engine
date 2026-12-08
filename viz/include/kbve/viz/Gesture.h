#pragma once
#include <string>

#include "kbve/EngineParams.h"

namespace kbve::viz {

/// Le dernier geste sur un module, pour les écrans du plugin : le réglage qui vient de bouger est expliqué
/// kExplainSeconds (l'hôte écrit la phrase, ce qu'il touche ressort à l'écran), puis l'explication s'efface en
/// kFadeSeconds. Un seul réglage du module qui change est un geste ; plusieurs à la fois (un preset qu'on charge, le
/// module qu'on rétablit), aucun. Les premiers réglages reçus ne sont pas un geste.
class Gesture {
public:
    static constexpr double kExplainSeconds = 2.5;
    static constexpr double kFadeSeconds = 0.5;

    /// Le module suivi, par le préfixe de ses réglages (« compressor », « band »…) ; efface le geste en cours.
    void setModule(const char* module);
    /// Nouveaux réglages en cours.
    void observe(const EngineParams& current);
    /// Temps écoulé ; vrai si l'explication est en train de s'effacer (à redessiner).
    bool advance(double seconds);

    /// Identifiant du réglage expliqué (« compressor.threshold », « band.enabled »…), vide hors explication.
    const std::string& focus() const noexcept;
    /// Force de l'explication : 1, puis vers 0 pendant qu'elle s'efface.
    double emphasis() const noexcept;
    /// Les réglages du module diffèrent entre `a` et `b`.
    static bool differ(const EngineParams& a, const EngineParams& b, const char* module);

private:
    std::string module_;
    EngineParams last_;
    bool seen_ = false;
    std::string focus_;
    double age_ = kExplainSeconds + kFadeSeconds;
};

}  // namespace kbve::viz
