#pragma once
#include <deque>
#include <string>

#include "kbve/viz/PitchView.h"
#include "kbve/viz/PresetView.h"

namespace kbve::vst3 {

/// Textes des vues (kbve/viz), tirés des textes du plugin (Texts.h) : les vues gardent des pointeurs vers des
/// chaînes, qui vivent ici jusqu'à la fin du plugin. Fil de l'interface.
class ViewTexts {
public:
    static const ViewTexts& instance();

    const kbve::viz::PresetLabels& preset() const noexcept { return preset_; }
    /// Textes du modèle de la hauteur : noms des notes, explication du réglage qui vient de bouger, mesures.
    const kbve::viz::PitchLabels& pitch() const noexcept { return pitch_; }

private:
    ViewTexts();
    const char* keep(const char* key, const char* fallback);
    kbve::viz::FrameLabels frame();

    std::deque<std::string> storage_;  ///< une deque : ajouter ne déplace pas les chaînes déjà gardées
    kbve::viz::PresetLabels preset_;
    kbve::viz::PitchLabels pitch_;
};

/// Nom affiché d'un réglage pour les vues : le nom court (anglais) d'un module pour son interrupteur, sinon le libellé
/// traduit. Pointeur valable jusqu'à la fin du plugin.
const char* viewParameterName(const char* id);

}  // namespace kbve::vst3
