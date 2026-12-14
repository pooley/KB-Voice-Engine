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
    Rgba cardTop, cardBottom;      ///< matière d'une carte, posée sur le panneau (pleine, ou un voile translucide)
    std::vector<Shadow> cardEdge;
    Rgba keyTop, keyBottom;        ///< faces des touches
    std::vector<Shadow> keyEdge, keyDown;
    Rgba bodyDrop;                 ///< ombre portée du corps d'un potard
    Rgba text, text2, text3;       ///< encres : valeurs, libellés, discrètes
    Rgba textOff;                  ///< libellé et valeur d'un réglage sans effet
    Rgba mark;                     ///< témoin d'origine (encoche du preset, anneau d'un interrupteur)
    Rgba focus;                    ///< contour du focus clavier
    Rgba border, fieldHover;       ///< valeur survolée d'un potard : filet et fond
    Rgba keyText;                  ///< texte d'une touche (choix d'un sélecteur)
    bool isLight = false;

    static Tokens dark();
    static Tokens light();
};

/// La lumière : du vert pur au vert-jaune (voyants, fils, repères), le repère éteint, la course non allumée d'un
/// potard, le rouge de l'écrêtage.
inline constexpr Rgba kLedStart{0.0f, 1.0f, 0.0f, 1.0f};
inline constexpr Rgba kLedStop{196.0f / 255.0f, 1.0f, 53.0f / 255.0f, 1.0f};
inline constexpr Rgba kLedOffA{84.0f / 255.0f, 90.0f / 255.0f, 113.0f / 255.0f, 1.0f};
inline constexpr Rgba kLedOffB{70.0f / 255.0f, 80.0f / 255.0f, 95.0f / 255.0f, 1.0f};
inline constexpr Rgba kTrack{1.0f, 1.0f, 1.0f, 0.06f};
inline constexpr Rgba kClip{1.0f, 59.0f / 255.0f, 48.0f / 255.0f, 1.0f};
/// Encres du cadre (toujours sombre) : texte, libellés, discrètes ; texte posé dans un creux.
inline constexpr Rgba kChromeText{230.0f / 255.0f, 233.0f / 255.0f, 238.0f / 255.0f, 1.0f};
inline constexpr Rgba kChromeText2{169.0f / 255.0f, 176.0f / 255.0f, 186.0f / 255.0f, 1.0f};
inline constexpr Rgba kChromeText3{110.0f / 255.0f, 117.0f / 255.0f, 129.0f / 255.0f, 1.0f};
inline constexpr Rgba kWellInk{174.0f / 255.0f, 179.0f / 255.0f, 189.0f / 255.0f, 1.0f};

/// Le boîtier : toute la fenêtre, dégradé du haut vers le bas, liseré clair sous le bord du haut.
Box frame(float w, float h);
/// Panneau du module (rayon 14) : la grande surface claire (ou sombre) sous les réglages.
Box modulePanel(float x, float y, float w, float h, const Tokens& t);
/// Carte posée sur le panneau (rayon 11) : un groupe de réglages. `panelY`, `panelH` : le panneau dessous (mêmes
/// coordonnées). Opaque et grainée dans les deux thèmes, comme le panneau (la texture est uniforme) ; sa couleur est sa
/// matière posée sur le panneau à sa hauteur : la couleur pleine du thème clair, le voile translucide du thème sombre.
Box card(float x, float y, float w, float h, const Tokens& t, float panelY, float panelH);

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

/// Touche (rayon 4) : face du thème, face claire (action principale), allumée (A/B choisi), rouge (suppression armée :
/// le second clic confirme) ; `down` : enfoncée.
enum class KeyFace { Normal, Primary, Latched, Armed };
Box key(float x, float y, float w, float h, const Tokens& t, KeyFace face, bool down);

/// Gorge d'un sélecteur (rayon 9) et touche choisie dans cette gorge (rayon 6).
Box groove(float x, float y, float w, float h);
Box segment(float x, float y, float w, float h, const Tokens& t);

/// Voyant rond (diamètre `d`, centre cx, cy) : éteint, ou allumé avec son halo.
Box led(float cx, float cy, float d, bool lit);
/// Afficheur du preset (rayon 9) : dalle vert nuit creusée par des ombres intérieures, lèvre claire en bas.
Box lcd(float x, float y, float w, float h);

// --- Pièces des commandes ------------------------------------------------------------------------------------------

/// Potard de diamètre `s` centré en (cx, cy) (unité u = s / 350) : socle (100 %), cuvette (82,86 %), corps (64 %, avec
/// son ombre portée), calotte (43 %).
Box knobBase(float cx, float cy, float s, const Tokens& t);
Box knobWell(float cx, float cy, float s);
Box knobBody(float cx, float cy, float s, const Tokens& t);
Box knobCap(float cx, float cy, float s, const Tokens& t);
/// Repère d'un potard, droit : son bout extérieur à 28,8 % du diamètre au-dessus du centre ; à tourner autour du
/// centre de l'angle de la valeur. `bright` : survolé ou tenu (halo plus fort) ; `off` : éteint, gris.
Box knobMarker(float cx, float cy, float s, bool bright, bool off);

/// Lumière d'un interrupteur de hauteur `h` posé en (x, y), largeur 2,24 h (avant le dévoilement).
Box switchLight(float x, float y, float h);
/// Anneau creux du bouton marche (diamètre `d`), éteint ou empli de lumière.
Box powerRing(float x, float y, float d, float u, bool lit);
/// Face enfoncée du bouton marche (ombre réduite).
Box capPressed(float x, float y, float d, const Tokens& t);
/// Rail d'un curseur et sa lumière (de gauche à droite, ou de bas en haut si `vertical`).
Box sliderRail(float x, float y, float w, float h);
Box sliderLight(float x, float y, float w, float h, float u, bool vertical);

/// Voyant plat d'un choix (sélecteur, note permise), diamètre `d` : allumé avec son halo, ou de la couleur donnée.
Box lamp(float cx, float cy, float d, bool lit, Rgba off = {212.0f / 255.0f, 212.0f / 255.0f, 213.0f / 255.0f, 0.75f});
/// Touche du sélecteur de notes : blanche ou noire (dièse), coins de 3 px en haut et 6 px en bas.
Box noteKey(float x, float y, float w, float h, bool sharp);

/// Cellule d'un vu-mètre : éteinte (13 % de sa couleur), allumée (tranche du dégradé c0 → c1, halo), crête (70 %),
/// ou rouge (écrêtage). `mid` : couleur du milieu de la cellule.
enum class CellState { Off, On, Peak, Clipped };
Box meterCell(float x, float y, float w, float h, Rgba c0, Rgba c1, Rgba mid, CellState state);
/// Prise d'un vu-mètre (14 px) et son voyant de signal (`level` : opacité, 0,4 au repos).
Box jack(float cx, float cy);
Box jackLight(float cx, float cy, float level);
/// Voyant CLIP (8 px), éteint ou allumé en rouge.
Box clipLamp(float cx, float cy, bool lit);

/// Bulle d'aide (rayon 7).
Box tipBox(float x, float y, float w, float h);
/// Contour du focus clavier : 2 px, à `offset` px autour de la boîte (rayon suivi).
Box focusRing(float x, float y, float w, float h, float radius, float offset, Rgba color);
/// Anneau du témoin d'origine (6 px, bord 1,5 px) centré en (cx, cy).
Box originRing(float cx, float cy, Rgba color);
/// Champ : fond et filet d'un pixel (valeur survolée, saisie), rayon 4.
Box field(float x, float y, float w, float h, Rgba background, Rgba border);

// Bibliothèque de presets.
/// Tiroir (rayon 12) : la matière du cadre, plus sombre (#2A2F37 → #16191D, grain), un filet noir et une ombre portée
/// vers la droite. Ses coins gauches sont posés hors de la fenêtre.
Box drawer(float x, float y, float w, float h);
/// Onglet choisi dans la gorge du tiroir (Usine, Mes presets), rayon 6.
Box tab(float x, float y, float w, float h);
/// Champ de saisie du tiroir (recherche, nom d'un preset), rayon 7 : un creux sombre ; `ring` : le filet vert du nom.
Box inputWell(float x, float y, float w, float h, bool ring);
/// Ligne de la liste des presets (rayon 6) : celle du preset chargé (`current`), une touche discrète ; sinon la ligne
/// survolée, à peine éclairée.
Box listRow(float x, float y, float w, float h, bool current);
/// Message bref après une action (rayon 8) : une pastille sombre.
Box toast(float x, float y, float w, float h);

// Fiche des paramètres.
/// Fiche (rayon 12) : la matière du tiroir, un reflet en haut et une ombre portée vers le bas.
Box sheet(float x, float y, float w, float h);
/// Touche de clavier dessinée dans la liste des raccourcis (rayon 4).
Box keyLabel(float x, float y, float w, float h);

}  // namespace kbve::viz::material
