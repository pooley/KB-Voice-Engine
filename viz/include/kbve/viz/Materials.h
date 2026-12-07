#pragma once
#include <vector>

#include "kbve/viz/Raster.h"

namespace kbve::viz::material {

/// Les matières du kit d'interface, telles que la maquette validée les définit (jetons et règles de sa feuille de
/// styles), en boîtes prêtes à peindre (Raster.h). Pixels CSS. Le grain est posé sur la famille du relief (cadre,
/// panneau, socles, corps, calottes, tuiles, touches) ; les creux, les écrans et les cartes n'en ont pas.
///
/// `u` : l'unité d'une commande, rapportée à la taille du modèle d'origine (interrupteur : hauteur / 66 ; bouton
/// marche : diamètre / 112 ; curseur : hauteur / 78). Les ombres des commandes en dépendent.

/// Le grain des matières (la tuile de la maquette), calculé à la première demande puis gardé pour tout le programme.
const Grain& grain();

/// Les valeurs d'un thème. Le cadre (barre du haut, baie, chaîne, bibliothèque) est toujours sombre ; le panneau du
/// module est clair ou sombre. Les creux restent sombres dans les deux thèmes : la lumière s'y lit.
struct Tokens {
    Rgba backStart, backStop;      ///< relief : socle, corps, calotte (du bas vers le haut pour un socle)
    Rgba middleStart, middleStop;  ///< creux
    Rgba highlight;                ///< lumière sur les arêtes
    Rgba drop, capDrop;            ///< ombres portées d'un socle, d'une calotte
    Rgba panelTop, panelBottom;    ///< panneau du module
    std::vector<Shadow> panelEdge;
    Rgba cardTop, cardBottom;      ///< carte posée sur le panneau
    std::vector<Shadow> cardEdge;
    Rgba keyTop, keyBottom;        ///< faces des touches
    std::vector<Shadow> keyEdge, keyDown;
    bool isLight = false;

    static Tokens dark();
    static Tokens light();
};

/// Le boîtier : toute la fenêtre, dégradé du haut vers le bas, liseré clair sous le bord du haut.
Box frame(float w, float h);
/// Panneau du module (rayon 14) : la grande surface claire (ou sombre) sous les réglages.
Box modulePanel(float x, float y, float w, float h, const Tokens& t);
/// Carte posée sur le panneau (rayon 11) : un groupe de réglages.
Box card(float x, float y, float w, float h, const Tokens& t);

/// Socle en relief d'un écran ou d'un vu-mètre : `large` pour l'écran du module (rayon 14), sinon le socle d'une
/// forme ou d'un vu-mètre (rayon 11).
Box plate(float x, float y, float w, float h, const Tokens& t, bool large);
/// Écran sombre creusé dans son socle : `large` pour l'écran du module (rayon 8), sinon une petite forme (rayon 7).
Box screen(float x, float y, float w, float h, bool large);
/// Vitre de l'écran du module, posée sur ce qu'il affiche : reflet en biais et trame de points, très légers.
Box screenGlass(float x, float y, float w, float h);
/// Creux d'un vu-mètre (rayon 8).
Box meterWell(float x, float y, float w, float h);
/// Creux d'une commande : rail d'un interrupteur ou d'un curseur, anneau d'un bouton marche.
Box controlWell(float x, float y, float w, float h, float radius, float u);

/// Corps en relief d'une commande (interrupteur, bouton marche, curseur), avec son ombre portée.
Box relief(float x, float y, float w, float h, float radius, const Tokens& t, float u);
/// Calotte ronde posée sur un corps (poignée d'un interrupteur, face d'un bouton marche), diamètre `d`.
Box cap(float x, float y, float d, const Tokens& t, float u);

/// Module de la chaîne (rayon 11) : au repos, survolé, choisi (face claire), coupé (sans relief).
enum class TileState { Normal, Hover, Selected, Bypassed };
Box tile(float x, float y, float w, float h, TileState state);

/// Touche (rayon 4) : face du thème, face claire (action principale), allumée (A/B choisi) ; `down` : enfoncée.
enum class KeyFace { Normal, Primary, Latched };
Box key(float x, float y, float w, float h, const Tokens& t, KeyFace face, bool down);

/// Gorge d'un sélecteur (rayon 9) et touche choisie dans cette gorge (rayon 6).
Box groove(float x, float y, float w, float h);
Box segment(float x, float y, float w, float h, const Tokens& t);

/// Voyant rond (diamètre `d`, centre cx, cy) : éteint, ou allumé avec son halo.
Box led(float cx, float cy, float d, bool lit);
/// Afficheur du preset (rayon 9) : dalle vert nuit creusée par des ombres intérieures, lèvre claire en bas.
Box lcd(float x, float y, float w, float h);

}  // namespace kbve::viz::material
