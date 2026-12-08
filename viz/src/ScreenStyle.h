#pragma once
#include <string>
#include <utility>
#include <vector>

#include "kbve/viz/Canvas.h"

/// Ce que les écrans des modules ont en commun (interne aux vues) : les couleurs de la maquette et quelques gestes de
/// dessin.
namespace kbve::viz::screen {

// L'entrée en gris, ce qu'on règle en vert, ce que le module produit dans sa couleur.
constexpr Color kInput{0x9A, 0xA3, 0x9E, 255};
constexpr Color kTuned{0xA6, 0xF0, 0x00, 255};
constexpr Color kOutput{0xF0, 0xB4, 0x3C, 255};
constexpr Color kGrid{0x27, 0x2C, 0x33, 255};
constexpr Color kLaneEdge{0x20, 0x24, 0x2A, 255};
constexpr Color kSeparator{0x56, 0x60, 0x5B, 255};
constexpr Color kPill{13, 15, 18, 199};  // rgba(13, 15, 18, .78)
constexpr Color kMark{0xE4, 0xE9, 0xEE, 255};

/// Couleur à l'opacité `alpha` ; `dimmed` : le filtre du module coupé (opacity: .5, saturate(.25)).
Color shade(Color c, float alpha, bool dimmed);
/// Avancée d'une glissade (0..1) : départ vif, arrivée douce.
float ease(double t);
/// « −12 dB », « +6 dB » (signe forcé si `sign`) : le moins typographique, une espace insécable avant l'unité.
std::string dbLabel(int db, const std::string& unit, bool sign);
/// « 500 Hz », « 1,5 kHz » : une fréquence de graduation ou de réglage (`decimal` : le séparateur décimal).
std::string hzLabel(double hz, char decimal);
/// Nom d'une graduation, détaché des courbes sur une pastille : aligné à gauche de `x` (ou à droite si `right`).
void tickLabel(Canvas& c, float x, float y, const std::string& text, bool right, bool dimmed);
/// Un trait et son halo (shadowBlur de la maquette), approché par des traits plus larges et translucides qui
/// s'additionnent : le halo s'éclaircit vers le trait, sans bord.
void glowing(Canvas& c, const std::vector<Point>& points, Color color, float width, float blur, float alpha, bool dimmed);
/// Rectangle arrondi plein (rayon `r`), en polygone.
void roundedRect(Canvas& c, float x, float y, float w, float h, float r, Color color);
/// Nom des courbes, écrit dans leur couleur au coin du plan (pas de légende à part), sur un fond qui le détache.
/// (x, y) : ligne de base de la maquette ; le texte est centré 3 px plus haut.
void laneLabel(Canvas& c, float x, float y, const std::vector<std::pair<const std::string*, Color>>& parts, bool dimmed);

}  // namespace kbve::viz::screen
