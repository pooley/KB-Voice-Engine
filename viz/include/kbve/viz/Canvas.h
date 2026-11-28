#pragma once
#include <cstddef>
#include <cstdint>

namespace kbve::viz {

struct Color {
    std::uint8_t r = 0, g = 0, b = 0, a = 255;
};

struct Point {
    float x = 0.0f, y = 0.0f;
};

enum class Align { Left, Center, Right };

/// Surface de dessin minimale sur laquelle les vues se dessinent. Chaque hôte la fournit (OBS avec Qt
/// aujourd'hui, un plugin autonome demain) : les vues ne dépendent d'aucune bibliothèque graphique.
/// Coordonnées en pixels logiques, origine en haut à gauche.
class Canvas {
public:
    virtual ~Canvas() = default;

    virtual void fillRect(float x, float y, float w, float h, Color color) = 0;
    virtual void strokeRect(float x, float y, float w, float h, Color color, float width) = 0;
    virtual void line(Point a, Point b, Color color, float width, bool dashed = false) = 0;
    virtual void polyline(const Point* points, std::size_t count, Color color, float width, bool dashed = false) = 0;
    /// Disque plein (repère sur une courbe).
    virtual void dot(Point center, float radius, Color color) = 0;

    /// Texte sur une ligne, centré verticalement sur `y`, aligné sur `x` selon `align`. UTF-8.
    virtual void text(float x, float y, const char* utf8, Color color, Align align) = 0;
    virtual float textWidth(const char* utf8) = 0;
    virtual float lineHeight() = 0;

    /// Ce qui suit n'est dessiné que dans ce rectangle, jusqu'à resetClip().
    virtual void clip(float x, float y, float w, float h) = 0;
    virtual void resetClip() = 0;
};

}  // namespace kbve::viz
