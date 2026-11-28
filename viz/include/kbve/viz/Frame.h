#pragma once
#include <string>
#include <vector>

#include "kbve/viz/Canvas.h"

namespace kbve::viz {

/// Cadre commun à toutes les vues, de haut en bas, sur des bandes fixes :
/// 1. en-tête : nom du module (choix de la vue s'il est cliquable) et état, toujours en haut à droite ;
/// 2. légende courte : Entrée, Preset, Actuel ;
/// 3. mesures : quelques valeurs clés (« Coupure 460 Hz »), la valeur mise en avant, la valeur du preset
///    rappelée si elle diffère ;
/// 4. description : une phrase en mots ; pendant un geste, l'explication de ce geste ;
/// 5. le graphique, puis son axe horizontal.
/// Quand la place manque, les informations secondaires disparaissent d'abord (description, puis mesures en
/// trop), plutôt que de tout rétrécir.

/// État d'une vue, toujours au même endroit.
enum class ViewState {
    Live,      ///< voix reçue il y a moins d'une seconde
    Paused,    ///< voix tue : la dernière phrase reste affichée
    NoSignal,  ///< aucune voix reçue pour ce filtre
    Inactive,  ///< module coupé (prioritaire)
};

/// Textes du cadre, traduits par l'hôte.
struct FrameLabels {
    const char* input = "Input";
    const char* preset = "Preset";
    const char* current = "Current";
    const char* live = "Live";
    const char* paused = "Paused";
    const char* noSignal = "No signal";
    const char* inactive = "Inactive";
    const char* noSignalHint = "Play the audio source to see the processing.";
};

/// Une entrée de la légende : un échantillon de trait et son nom.
struct LegendEntry {
    std::string text;
    Color color;
    float width;
    bool dashed;
};

/// Une mesure : libellé discret, valeur mise en avant. `previous` : la valeur du preset enregistré quand elle
/// diffère (affichée « avant → après ») ; `param` : le réglage qu'elle montre (mise en avant pendant son geste).
struct Metric {
    std::string label;
    std::string value;
    std::string previous;
    std::string param;
};

}  // namespace kbve::viz
