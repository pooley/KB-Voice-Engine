#pragma once
#include <cstddef>
#include <cstdint>

namespace kbve::viz {

class Image;  // Raster.h

struct Color {
    std::uint8_t r = 0, g = 0, b = 0, a = 255;
};

struct Point {
    float x = 0.0f, y = 0.0f;
};

/// Rectangle en pixels logiques.
struct Rect {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    bool contains(Point p) const { return p.x >= x && p.y >= y && p.x < x + w && p.y < y + h; }
};

enum class Align { Left, Center, Right };

/// Rôles typographiques des vues. L'hôte choisit la police ; les vues ne choisissent que le rôle.
/// - Body : texte courant (description, graduations, bulles) ;
/// - Label : libellé discret, plus petit (libellé d'une mesure, nom d'une zone) ;
/// - Value : valeur mesurée, mise en avant (graisse plus forte, chiffres alignés) ;
/// - Title : nom du module, en tête de la vue ;
/// - Strong : libellé d'une commande (11 px, gras) ;
/// - Caps : petit titre en capitales espacées, nom d'une note (10 px, gras) ;
/// - Small : graduation d'un vu-mètre ou d'un curseur (8,5 px) ;
/// - Tiny : marque minuscule en gras (« ? », CLIP, L et R ; 9 px) ;
/// - Heading : nom du module ouvert, en tête de son panneau (18 px, gras) ;
/// - TileName : nom court d'un module de la chaîne (10,5 px, gras) ;
/// - Display : nom du preset sur l'afficheur, en points allumés (police à points, 20 px) ;
/// - DisplayCount : nombre de retouches sur l'afficheur (police à points, 22 px) ;
/// - DisplayLabel : famille du preset sur l'afficheur (police de l'afficheur, 10 px, gras) ;
/// - DisplayNarrow, DisplayCountNarrow : nom et nombre sur l'afficheur d'une fenêtre étroite (17 et 16 px) ;
/// - Item, ItemStrong : un preset de la bibliothèque, le texte d'un champ de saisie (13 px), le preset chargé (gras).
enum class TextStyle {
    Body, Label, Value, Title, Strong, Caps, Small, Tiny, Heading, TileName, Display, DisplayCount, DisplayLabel, DisplayNarrow,
    DisplayCountNarrow, Item, ItemStrong
};
inline constexpr int kTextStyles = 17;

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
    /// Forme pleine fermée (silhouette d'un spectre, surface entre deux courbes).
    virtual void fillPolygon(const Point* points, std::size_t count, Color color) = 0;
    /// Disque plein (repère sur une courbe, voyant d'état).
    virtual void dot(Point center, float radius, Color color) = 0;

    /// Texte sur une ligne, centré verticalement sur `y`, aligné sur `x` selon `align`. UTF-8.
    virtual void text(float x, float y, const char* utf8, Color color, Align align, TextStyle style) = 0;
    virtual float textWidth(const char* utf8, TextStyle style) = 0;
    virtual float lineHeight(TextStyle style) = 0;

    // Texte courant (rôle Body).
    void text(float x, float y, const char* utf8, Color color, Align align) { text(x, y, utf8, color, align, TextStyle::Body); }
    float textWidth(const char* utf8) { return textWidth(utf8, TextStyle::Body); }
    float lineHeight() { return lineHeight(TextStyle::Body); }

    /// Ce qui suit n'est dessiné que dans ce rectangle, jusqu'à resetClip().
    virtual void clip(float x, float y, float w, float h) = 0;
    virtual void resetClip() = 0;

    /// Pose une image calculée (Raster.h : pixels physiques, couleurs prémultipliées) dans le rectangle (x, y, w, h) en
    /// pixels logiques : les matières de l'interface. L'hôte peut garder sa copie tant que l'image ne change pas
    /// (Image::serial, Image::version).
    virtual void image(float x, float y, float w, float h, const Image& image) = 0;
};

}  // namespace kbve::viz
