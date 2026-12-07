#pragma once
#include <string_view>
#include <vector>

#include "kbve/viz/Canvas.h"
#include "kbve/viz/Raster.h"

namespace kbve::viz {

/// Tracé SVG (attribut « d ») en lignes brisées : commandes M, L, H, V, C, S, Q, T, A et Z, absolues et relatives,
/// répétées sans lettre comme en SVG. Courbes et arcs découpés en segments assez courts pour un dessin net à toutes
/// les tailles d'icône. Un sous-tracé fermé (Z) finit sur son point de départ. Tracé illisible : ce qui a été lu
/// jusque-là.
std::vector<std::vector<Point>> parsePath(std::string_view d);

/// Icône vectorielle de la maquette, dans son repère (24 × 24) : des tracés à bouts et jointures ronds, et des cercles
/// (tracés ou pleins).
struct Icon {
    struct Path {
        std::vector<std::vector<Point>> lines;
        float opacity = 1.0f;
    };
    struct Circle {
        Point center;
        float radius = 0.0f;
        bool filled = false;
    };
    std::vector<Path> paths;
    std::vector<Circle> circles;
    float strokeWidth = 1.8f;  ///< épaisseur des traits dans le repère de l'icône
    float viewBox = 24.0f;
};

/// Icône d'un module de la chaîne, par son identifiant (« pitch », « ringmod »…) ; vide si l'identifiant est inconnu.
const Icon& moduleIcon(std::string_view moduleId);

/// Icônes des touches de la fenêtre.
enum class Glyph { Library, Previous, Next, Save, Revert, Undo, Redo, Settings, Close };
const Icon& glyph(Glyph g);

/// Le monogramme KB (repère 125 × 160) : quatre formes pleines.
const std::vector<std::vector<Point>>& monogram();
inline constexpr float kMonogramWidth = 125.0f, kMonogramHeight = 160.0f;

/// Peint une icône dans le carré (x, y, size) de l'image du peintre (pixels logiques), de la couleur donnée.
void paintIcon(Painter& painter, const Icon& icon, float x, float y, float size, Rgba color);
/// Peint le monogramme, haut `height` pixels logiques, coin en (x, y).
void paintMonogram(Painter& painter, float x, float y, float height, Rgba color);

}  // namespace kbve::viz
