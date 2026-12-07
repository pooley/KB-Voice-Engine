#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>
#include <vector>

#include "kbve/viz/Canvas.h"

namespace kbve::viz {

/// Image en mémoire, couleurs prémultipliées en virgule flottante (0 à 1) : on y compose sans perte les matières de
/// l'interface (formes, dégradés, ombres, grain), puis l'hôte l'affiche en 8 bits. Pixels physiques de l'écran.
class Image {
public:
    Image() = default;
    Image(int width, int height)
        : width_(width), height_(height), pixels_(static_cast<std::size_t>(width * height) * 4, 0.0f), serial_(nextSerial()) {}
    Image(const Image& other) : width_(other.width_), height_(other.height_), pixels_(other.pixels_), serial_(nextSerial()) {}
    Image& operator=(const Image& other) {
        width_ = other.width_;
        height_ = other.height_;
        pixels_ = other.pixels_;
        serial_ = nextSerial();
        version_ = 0;
        return *this;
    }
    Image(Image&&) noexcept = default;
    Image& operator=(Image&&) noexcept = default;

    int width() const noexcept { return width_; }
    int height() const noexcept { return height_; }
    bool empty() const noexcept { return width_ <= 0 || height_ <= 0; }
    /// Rend tous les pixels transparents.
    void clear() noexcept {
        std::fill(pixels_.begin(), pixels_.end(), 0.0f);
        changed();
    }
    float* pixel(int x, int y) noexcept { return pixels_.data() + (static_cast<std::size_t>(y) * width_ + x) * 4; }
    const float* pixel(int x, int y) const noexcept { return pixels_.data() + (static_cast<std::size_t>(y) * width_ + x) * 4; }

    /// Identité de l'image (unique, une copie en a une autre) et version de son contenu : un hôte garde sa propre copie
    /// tant que les deux n'ont pas changé. Qui écrit dans les pixels appelle changed() (Painter le fait).
    std::uint64_t serial() const noexcept { return serial_; }
    std::uint64_t version() const noexcept { return version_; }
    void changed() noexcept { ++version_; }

    /// Pixels en 8 bits par canal, ligne par ligne, dans l'ordre R, G, B, A ; prémultipliés ou non.
    std::vector<std::uint8_t> toRgba8(bool premultiplied) const;

private:
    static std::uint64_t nextSerial() noexcept;

    int width_ = 0, height_ = 0;
    std::vector<float> pixels_;
    std::uint64_t serial_ = 0;
    std::uint64_t version_ = 0;
};

/// Bruit de feTurbulence (SVG), porté du code de référence de la spécification (W3C, Filter Effects) : pour une même
/// graine, les mêmes valeurs que les navigateurs. Quatre canaux indépendants (R, G, B, A).
class Turbulence {
public:
    explicit Turbulence(long seed = 0);

    /// Valeur d'un canal au point (x, y) : bruit fractal (fractalNoise, ramené entre 0 et 1) ou turbulence (somme des
    /// valeurs absolues). Avec `stitch`, les fréquences sont ajustées pour que la tuile [tileX, tileX + tileWidth] ×
    /// [tileY, tileY + tileHeight] se raccorde à elle-même (stitchTiles).
    double value(int channel, double x, double y, double baseFrequency, int octaves, bool fractalNoise, bool stitch,
                 double tileX, double tileY, double tileWidth, double tileHeight) const;

private:
    static constexpr int kSize = 0x100;
    double noise2(int channel, double vx, double vy, const struct StitchInfo* stitch) const;

    std::array<int, kSize + kSize + 2> lattice_{};
    std::array<std::array<std::array<double, 2>, kSize + kSize + 2>, 4> gradient_{};
};

/// Couleur sRGB, composantes de 0 à 1, non prémultipliée.
struct Rgba {
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
};
/// Couleur depuis des composantes de 0 à 255 (comme en CSS : rgb(…), rgba(…)).
inline Rgba rgb255(int r, int g, int b, float a = 1.0f) {
    return {static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f, static_cast<float>(b) / 255.0f, a};
}

/// Dégradé CSS, arrêts aux positions 0 à 1 ; un seul arrêt : une couleur unie.
/// - linéaire (linear-gradient) : angle en degrés (180 : de haut en bas, « to bottom » ; 0 : de bas en haut) ;
/// - radial (radial-gradient) : centre et rayons en fractions de la boîte (« 120% 90% at 50% 0% ») ; rayons nuls :
///   un cercle qui va jusqu'au coin le plus éloigné (« circle at 40% 35% »).
struct Gradient {
    struct Stop {
        Rgba color;
        float at = 0.0f;
    };
    float angle = 180.0f;
    std::vector<Stop> stops;
    bool radial = false;
    float cx = 0.5f, cy = 0.5f, rx = 0.0f, ry = 0.0f;

    static Gradient solid(Rgba color) { return linear(180.0f, {{color, 0.0f}}); }
    static Gradient vertical(Rgba top, Rgba bottom) { return linear(180.0f, {{top, 0.0f}, {bottom, 1.0f}}); }
    static Gradient linear(float angle, std::vector<Stop> stops) { return {angle, std::move(stops), false, 0.5f, 0.5f, 0.0f, 0.0f}; }
    static Gradient ellipse(float cx, float cy, float rx, float ry, std::vector<Stop> stops) {
        return {180.0f, std::move(stops), true, cx, cy, rx, ry};
    }
    static Gradient circle(float cx, float cy, std::vector<Stop> stops) { return {180.0f, std::move(stops), true, cx, cy, 0.0f, 0.0f}; }
};

/// Ombre CSS (box-shadow) : décalage, flou, étalement, couleur ; portée sous la boîte, ou intérieure (inset). Pixels CSS.
struct Shadow {
    float dx = 0.0f, dy = 0.0f, blur = 0.0f, spread = 0.0f;
    Rgba color;
    bool inset = false;
};

/// Trame de points sous le fond d'une boîte, comme « radial-gradient(couleur r, transparent r + 0,1px) 0 0 / pas pas » :
/// un point de rayon `radius` au centre de chaque case de `spacing` pixels CSS. Pas nul : pas de trame.
struct Dots {
    float spacing = 0.0f, radius = 0.0f;
    Rgba color{0.0f, 0.0f, 0.0f, 0.0f};
};

/// Boîte CSS : rectangle aux coins arrondis (un rayon de la moitié du plus petit côté donne un cercle ou une pilule),
/// fond en dégradé (sur une trame de points, s'il y en a une), grain, ombres (la première de la liste est au-dessus,
/// comme en CSS). Pixels CSS. `radiusBottom` : rayon des deux coins du bas quand il diffère de celui du haut (touche
/// de clavier : 3 px en haut, 6 px en bas) ; négatif : le même.
struct Box {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f, radius = 0.0f;
    Gradient background;
    bool grain = false;
    std::vector<Shadow> shadows;
    float opacity = 1.0f;
    Dots dots;
    float radiusBottom = -1.0f;
};

/// Dégradé conique (conic-gradient) : angle de départ en degrés (0 en haut, sens des aiguilles d'une montre), arrêts
/// en degrés comptés depuis ce départ. `repeating` : le motif entre le premier et le dernier arrêt se répète
/// (repeating-conic-gradient). Avant le premier arrêt et après le dernier : leurs couleurs.
struct Conic {
    float from = 0.0f;
    std::vector<Gradient::Stop> stops;
    bool repeating = false;
};

/// Anneau de lumière d'un potard : un disque de rayon `radius` (centre cx, cy ; pixels CSS) découpé par le masque
/// radial de la maquette (transparent jusqu'à radius − thickness − 1, plein de radius − thickness à radius − 0,6,
/// transparent au bord), rempli de dégradés coniques superposés (le premier de la liste au-dessus, comme les fonds
/// CSS). `sectorSpan` < 360 : seul l'arc de `sectorStart` à sectorStart + sectorSpan (degrés) est gardé (masque
/// conique net).
struct Ring {
    float cx = 0.0f, cy = 0.0f, radius = 0.0f, thickness = 0.0f;
    std::vector<Conic> layers;
    float sectorStart = 0.0f, sectorSpan = 360.0f;
};

/// Le grain des matières : la tuile feTurbulence de la maquette (fractalNoise 0,65, 3 octaves, tuile raccordée de 500,
/// calculée en lumière linéaire puis mêlée à elle-même en « screen », opacité 0,5), posée en overlay sur le fond.
/// Une maille par pixel physique : aussi fin que l'écran le permet. Calculée une fois, gardée en mémoire.
class Grain {
public:
    explicit Grain(int tileSize = 500, double frequency = 0.65, int octaves = 3, float opacity = 0.5f);
    int tileSize() const noexcept { return size_; }
    /// Couleur (sRGB, non prémultipliée) et opacité du grain au pixel physique (x, y).
    const float* at(int x, int y) const noexcept {
        const int tx = ((x % size_) + size_) % size_, ty = ((y % size_) + size_) % size_;
        return texels_.data() + (static_cast<std::size_t>(ty) * size_ + tx) * 4;
    }

private:
    int size_;
    std::vector<float> texels_;
};

/// Dessine des boîtes dans une image, comme un navigateur : ombres portées sous la boîte (hors de sa forme), fond
/// (dégradé, grain mêlé en overlay), ombres intérieures par-dessus. Boîtes calées sur les pixels de l'écran (bords
/// arrondis au pixel le plus proche), arrondis lissés, flous gaussiens calculés analytiquement. `scale` : pixels
/// physiques par pixel CSS.
class Painter {
public:
    Painter(Image& target, float scale, const Grain* grain = nullptr) : target_(target), scale_(scale), grain_(grain) {}

    void box(const Box& b);
    /// Boîte tournée de `degrees` (sens des aiguilles d'une montre) autour de `pivot` (pixels CSS), ombres comprises,
    /// comme un élément sous transform: rotate() : peinte à part, droite et suréchantillonnée, puis posée tournée.
    void box(const Box& b, float degrees, Point pivot);
    /// Anneau à dégradés coniques (Ring).
    void ring(const Ring& r);
    /// Trait d'une ligne brisée (pixels CSS), bouts et jointures ronds, comme un trait SVG stroke-linecap="round".
    void stroke(const std::vector<Point>& points, float width, Rgba color);
    /// Polygone plein (pixels CSS), bords lissés (16 points par pixel le long des bords).
    void polygon(const std::vector<Point>& points, Rgba color);

private:
    void outerShadow(const Box& b, const Shadow& s);
    void fill(const Box& b);  ///< fond, grain et ombres intérieures, posés selon la forme

    Image& target_;
    float scale_;
    const Grain* grain_;
};

/// Pose `source` sur `target` (composition « over », couleurs prémultipliées), son coin en (x, y) pixels physiques de
/// `target`, avec une opacité.
void composite(Image& target, const Image& source, int x, int y, float opacity = 1.0f);
/// Flou gaussien (filter: blur()) d'écart type `sigma` en pixels physiques.
void blur(Image& image, float sigma);
/// Ombre portée d'un calque (filter: drop-shadow()) : son opacité floutée (écart type `sigma`, pixels physiques),
/// décalée de (dx, dy) pixels physiques et teinte de `color`. À poser sous le calque.
Image dropShadow(const Image& layer, float dx, float dy, float sigma, Rgba color);
/// Filtres de couleur (filter) : luminosité multipliée par `factor` (brightness), passage au gris d'une part
/// `amount` (grayscale, coefficients de la spécification), opacité multipliée (opacity).
/// Ne garde du calque que ce qui est dans le rectangle arrondi (x, y, w, h, rayon ; pixels CSS), bords lissés, sans
/// calage sur les pixels (clip-path: inset(… round …)).
void clipToRoundedRect(Image& image, float scale, float x, float y, float w, float h, float radius);
void brightness(Image& image, float factor);
void grayscale(Image& image, float amount);
void opacity(Image& image, float factor);

}  // namespace kbve::viz
