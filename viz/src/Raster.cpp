#include "kbve/viz/Raster.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace kbve::viz {

std::uint64_t Image::nextSerial() noexcept {
    static std::atomic<std::uint64_t> counter{0};
    return ++counter;
}

std::vector<std::uint8_t> Image::toRgba8(bool premultiplied) const {
    std::vector<std::uint8_t> out(static_cast<std::size_t>(width_ * height_) * 4);
    for (std::size_t i = 0, n = static_cast<std::size_t>(width_ * height_); i < n; ++i) {
        const float* p = pixels_.data() + i * 4;
        const float a = std::clamp(p[3], 0.0f, 1.0f);
        for (int c = 0; c < 3; ++c) {
            float v = p[c];
            if (!premultiplied) v = a > 0.0f ? v / a : 0.0f;
            out[i * 4 + static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
        }
        out[i * 4 + 3] = static_cast<std::uint8_t>(std::lround(a * 255.0f));
    }
    return out;
}

// --- feTurbulence : code de référence de la spécification (Filter Effects, W3C), transcrit tel quel -------------------

namespace {
constexpr int kBM = 0xff;
constexpr int kPerlinN = 0x1000;
constexpr long kRandM = 2147483647;  // 2^31 - 1
constexpr long kRandA = 16807;       // 7^5, racine primitive de m
constexpr long kRandQ = 127773;      // m / a
constexpr long kRandR = 2836;        // m % a

long setupSeed(long seed) {
    if (seed <= 0) seed = -(seed % (kRandM - 1)) + 1;
    if (seed > kRandM - 1) seed = kRandM - 1;
    return seed;
}

long nextRandom(long seed) {
    long result = kRandA * (seed % kRandQ) - kRandR * (seed / kRandQ);
    if (result <= 0) result += kRandM;
    return result;
}

double sCurve(double t) { return t * t * (3.0 - 2.0 * t); }
double lerp(double t, double a, double b) { return a + t * (b - a); }
}  // namespace

struct StitchInfo {
    int width, height, wrapX, wrapY;
};

Turbulence::Turbulence(long seed) {
    seed = setupSeed(seed);
    int i = 0;
    for (int k = 0; k < 4; ++k) {
        for (i = 0; i < kSize; ++i) {
            lattice_[static_cast<std::size_t>(i)] = i;
            for (int j = 0; j < 2; ++j) {
                seed = nextRandom(seed);
                gradient_[static_cast<std::size_t>(k)][static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] =
                    static_cast<double>((seed % (kSize + kSize)) - kSize) / kSize;
            }
            auto& g = gradient_[static_cast<std::size_t>(k)][static_cast<std::size_t>(i)];
            const double s = std::sqrt(g[0] * g[0] + g[1] * g[1]);
            g[0] /= s;
            g[1] /= s;
        }
    }
    while (--i) {
        const int k = lattice_[static_cast<std::size_t>(i)];
        seed = nextRandom(seed);
        const int j = static_cast<int>(seed % kSize);
        lattice_[static_cast<std::size_t>(i)] = lattice_[static_cast<std::size_t>(j)];
        lattice_[static_cast<std::size_t>(j)] = k;
    }
    for (i = 0; i < kSize + 2; ++i) {
        lattice_[static_cast<std::size_t>(kSize + i)] = lattice_[static_cast<std::size_t>(i)];
        for (int k = 0; k < 4; ++k)
            gradient_[static_cast<std::size_t>(k)][static_cast<std::size_t>(kSize + i)] =
                gradient_[static_cast<std::size_t>(k)][static_cast<std::size_t>(i)];
    }
}

double Turbulence::noise2(int channel, double vx, double vy, const StitchInfo* stitch) const {
    double t = vx + kPerlinN;
    int bx0 = static_cast<int>(t) & kBM;
    int bx1 = (bx0 + 1) & kBM;
    const double rx0 = t - static_cast<int>(t);
    const double rx1 = rx0 - 1.0;
    t = vy + kPerlinN;
    int by0 = static_cast<int>(t) & kBM;
    int by1 = (by0 + 1) & kBM;
    const double ry0 = t - static_cast<int>(t);
    const double ry1 = ry0 - 1.0;
    if (stitch != nullptr) {  // raccord de tuile : les points du réseau reviennent au début de la tuile
        if (bx0 >= stitch->wrapX) bx0 -= stitch->width;
        if (bx1 >= stitch->wrapX) bx1 -= stitch->width;
        if (by0 >= stitch->wrapY) by0 -= stitch->height;
        if (by1 >= stitch->wrapY) by1 -= stitch->height;
    }
    bx0 &= kBM;
    bx1 &= kBM;
    by0 &= kBM;
    by1 &= kBM;
    const auto& L = lattice_;
    const auto& G = gradient_[static_cast<std::size_t>(channel)];
    const int i = L[static_cast<std::size_t>(bx0)], j = L[static_cast<std::size_t>(bx1)];
    const auto& q00 = G[static_cast<std::size_t>(L[static_cast<std::size_t>(i + by0)])];
    const auto& q10 = G[static_cast<std::size_t>(L[static_cast<std::size_t>(j + by0)])];
    const auto& q01 = G[static_cast<std::size_t>(L[static_cast<std::size_t>(i + by1)])];
    const auto& q11 = G[static_cast<std::size_t>(L[static_cast<std::size_t>(j + by1)])];
    const double sx = sCurve(rx0), sy = sCurve(ry0);
    const double a = lerp(sx, rx0 * q00[0] + ry0 * q00[1], rx1 * q10[0] + ry0 * q10[1]);
    const double b = lerp(sx, rx0 * q01[0] + ry1 * q01[1], rx1 * q11[0] + ry1 * q11[1]);
    return lerp(sy, a, b);
}

double Turbulence::value(int channel, double x, double y, double baseFrequency, int octaves, bool fractalNoise, bool stitch,
                         double tileX, double tileY, double tileWidth, double tileHeight) const {
    double fx = baseFrequency, fy = baseFrequency;
    StitchInfo info{};
    const StitchInfo* pinfo = nullptr;
    if (stitch) {
        // Fréquences ajustées pour que les bords de la tuile se raccordent.
        if (fx != 0.0) {
            const double lo = std::floor(tileWidth * fx) / tileWidth, hi = std::ceil(tileWidth * fx) / tileWidth;
            fx = (fx / lo < hi / fx) ? lo : hi;
        }
        if (fy != 0.0) {
            const double lo = std::floor(tileHeight * fy) / tileHeight, hi = std::ceil(tileHeight * fy) / tileHeight;
            fy = (fy / lo < hi / fy) ? lo : hi;
        }
        info.width = static_cast<int>(tileWidth * fx + 0.5);
        info.wrapX = static_cast<int>(tileX * fx + kPerlinN + info.width);
        info.height = static_cast<int>(tileHeight * fy + 0.5);
        info.wrapY = static_cast<int>(tileY * fy + kPerlinN + info.height);
        pinfo = &info;
    }
    double sum = 0.0, vx = x * fx, vy = y * fy, ratio = 1.0;
    for (int octave = 0; octave < octaves; ++octave) {
        const double n = noise2(channel, vx, vy, pinfo);
        sum += (fractalNoise ? n : std::fabs(n)) / ratio;
        vx *= 2.0;
        vy *= 2.0;
        ratio *= 2.0;
        if (pinfo != nullptr) {
            info.width *= 2;
            info.wrapX = 2 * info.wrapX - kPerlinN;
            info.height *= 2;
            info.wrapY = 2 * info.wrapY - kPerlinN;
        }
    }
    return fractalNoise ? std::clamp((sum + 1.0) / 2.0, 0.0, 1.0) : std::clamp(sum, 0.0, 1.0);
}

// --- Grain ------------------------------------------------------------------------------------------------------------

namespace {
double linearToSrgb(double v) {
    return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055;
}
}  // namespace

Grain::Grain(int tileSize, double frequency, int octaves, float opacity) : size_(std::max(1, tileSize)) {
    // La lecture qui reproduit Chrome (mesuré sur la tuile de la maquette : même moyenne, même écart type, même
    // grosseur de grain) : bruit au coin du pixel, en lumière linéaire, mêlé à lui-même en « screen » (prémultiplié).
    const Turbulence noise(0);
    texels_.assign(static_cast<std::size_t>(size_) * size_ * 4, 0.0f);
    for (int y = 0; y < size_; ++y)
        for (int x = 0; x < size_; ++x) {
            double c[4];
            for (int k = 0; k < 4; ++k) c[k] = noise.value(k, x, y, frequency, octaves, true, true, 0.0, 0.0, size_, size_);
            const double a = c[3], screenA = 2.0 * a - a * a;
            float* t = texels_.data() + (static_cast<std::size_t>(y) * size_ + x) * 4;
            for (int k = 0; k < 3; ++k) {
                const double p = c[k] * a, screen = 2.0 * p - p * p;  // couleur prémultipliée
                t[k] = static_cast<float>(linearToSrgb(screenA > 0.0 ? screen / screenA : 0.0));
            }
            t[3] = static_cast<float>(opacity * screenA);
        }
}

// --- Boîtes -----------------------------------------------------------------------------------------------------------

namespace {

/// Distance signée au bord d'un rectangle arrondi (négative à l'intérieur) : centre, demi-côtés, rayons des coins du
/// haut et du bas.
float roundedRectDistance(float px, float py, float cx, float cy, float hx, float hy, float rTop, float rBottom) {
    float r = py < cy ? rTop : rBottom;
    r = std::clamp(r, 0.0f, std::min(hx, hy));
    const float qx = std::fabs(px - cx) - (hx - r), qy = std::fabs(py - cy) - (hy - r);
    const float ox = std::max(qx, 0.0f), oy = std::max(qy, 0.0f);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - r;
}

/// Part du pixel couverte, depuis la distance signée de son centre au bord : un bord lissé sur un pixel.
float coverage(float distance) { return std::clamp(0.5f - distance, 0.0f, 1.0f); }

/// Fonction d'erreur, approchée à mieux que 1,5e-7 (Abramowitz et Stegun, 7.1.26).
float erfApprox(float x) {
    const float sign = x < 0.0f ? -1.0f : 1.0f;
    x = std::fabs(x);
    const float t = 1.0f / (1.0f + 0.3275911f * x);
    const float poly = ((((1.061405429f * t - 1.453152027f) * t + 1.421413741f) * t - 0.284496736f) * t + 0.254829592f) * t;
    return sign * (1.0f - poly * std::exp(-x * x));
}

/// Couverture d'un rectangle arrondi flouté par une gaussienne d'écart type `sigma`, au point (px, py) : intégrale
/// exacte en x (fonction d'erreur), huit échantillons en y (méthode d'Evan Wallace pour les ombres de boîtes).
float blurredCoverage(float px, float py, float cx, float cy, float hx, float hy, float r, float rb, float sigma) {
    if (hx <= 0.0f || hy <= 0.0f) return 0.0f;
    if (sigma < 0.25f) return coverage(roundedRectDistance(px, py, cx, cy, hx, hy, r, rb));
    r = std::clamp(r, 0.0f, std::min(hx, hy));
    rb = std::clamp(rb, 0.0f, std::min(hx, hy));
    const float x = px - cx, y = py - cy;
    const float start = std::clamp(-3.0f * sigma, y - hy, y + hy), end = std::clamp(3.0f * sigma, y - hy, y + hy);
    constexpr int kSamples = 8;
    const float step = (end - start) / kSamples, k = 0.70710678f / sigma, norm = 1.0f / (2.5066283f * sigma);
    float value = 0.0f, s = start + 0.5f * step;
    for (int i = 0; i < kSamples; ++i, s += step) {
        const float row = y - s;  // rangée de la forme, à cette hauteur
        const float rr = row < 0.0f ? r : rb;
        const float delta = std::min(hy - rr - std::fabs(row), 0.0f);
        const float half = hx - rr + std::sqrt(std::max(0.0f, rr * rr - delta * delta));
        const float across = 0.5f * (erfApprox((x + half) * k) - erfApprox((x - half) * k));
        value += across * std::exp(-0.5f * s * s / (sigma * sigma)) * norm * step;
    }
    return std::clamp(value, 0.0f, 1.0f);
}

/// Forme nette (sans flou) : centre, demi-côtés, rayons du haut et du bas.
struct Shape {
    float cx, cy, hx, hy, r, rb;
    bool contains(float px, float py) const { return hx > 0.0f && hy > 0.0f && roundedRectDistance(px, py, cx, cy, hx, hy, r, rb) <= 0.0f; }
    float distance(float px, float py) const { return roundedRectDistance(px, py, cx, cy, hx, hy, r, rb); }
};

/// Part du pixel (x, y) dans `inside` sans être dans `outside` : 16 points par pixel près des bords (les liserés d'un
/// pixel le long d'une courbe), exacte ailleurs.
float differenceCoverage(int x, int y, const Shape& inside, const Shape& outside) {
    const float px = x + 0.5f, py = y + 0.5f;
    const float din = inside.distance(px, py), dout = outside.hx > 0.0f && outside.hy > 0.0f ? outside.distance(px, py) : 1e9f;
    if (din >= 1.0f || dout <= -1.0f) return 0.0f;
    if (din <= -1.0f && dout >= 1.0f) return 1.0f;
    int count = 0;
    for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 4; ++i) {
            const float sx = x + (i + 0.5f) / 4.0f, sy = y + (j + 0.5f) / 4.0f;
            count += inside.contains(sx, sy) && !outside.contains(sx, sy) ? 1 : 0;
        }
    return static_cast<float>(count) / 16.0f;
}

/// Pose une couleur (sRGB non prémultipliée) d'opacité `alpha` sur le pixel (composition « over », prémultipliée).
void over(float* dst, const float* rgb, float alpha) {
    if (alpha <= 0.0f) return;
    const float keep = 1.0f - alpha;
    for (int c = 0; c < 3; ++c) dst[c] = rgb[c] * alpha + dst[c] * keep;
    dst[3] = alpha + dst[3] * keep;
}

/// Couleur des arrêts d'un dégradé à la position `t` (unité des arrêts), non prémultipliée, interpolée en prémultiplié
/// comme en CSS. Deux arrêts à la même position : une transition nette.
Rgba colorAt(const std::vector<Gradient::Stop>& stops, float t) {
    if (stops.empty()) return {0.0f, 0.0f, 0.0f, 0.0f};
    if (stops.size() == 1 || t <= stops.front().at) return stops.front().color;
    if (t >= stops.back().at) return stops.back().color;
    for (std::size_t k = 1; k < stops.size(); ++k) {
        const Gradient::Stop& s0 = stops[k - 1];
        const Gradient::Stop& s1 = stops[k];
        if (t > s1.at) continue;
        const float u = s1.at > s0.at ? (t - s0.at) / (s1.at - s0.at) : 1.0f;
        const float alpha = s0.color.a + u * (s1.color.a - s0.color.a);
        const auto mix = [&](float c0, float c1) {
            const float p = c0 * s0.color.a + u * (c1 * s1.color.a - c0 * s0.color.a);
            return alpha > 0.0f ? p / alpha : 0.0f;
        };
        return {mix(s0.color.r, s1.color.r), mix(s0.color.g, s1.color.g), mix(s0.color.b, s1.color.b), alpha};
    }
    return stops.back().color;
}

/// Un dégradé posé sur une boîte (x, y, w, h) : ce qui ne dépend pas du pixel est calculé une fois. at() donne la
/// couleur au point (px, py), non prémultipliée, interpolée en prémultiplié comme en CSS.
class GradientField {
public:
    GradientField(const Gradient& g, float x, float y, float w, float h) : g_(g) {
        if (g.radial) {
            ox_ = x + g.cx * w;
            oy_ = y + g.cy * h;
            float rx = g.rx * w, ry = g.ry * h;
            if (rx <= 0.0f || ry <= 0.0f) {  // cercle jusqu'au coin le plus éloigné
                const float fx = std::max(ox_ - x, x + w - ox_), fy = std::max(oy_ - y, y + h - oy_);
                rx = ry = std::sqrt(fx * fx + fy * fy);
            }
            ux_ = rx > 0.0f ? 1.0f / rx : 0.0f;
            uy_ = ry > 0.0f ? 1.0f / ry : 0.0f;
        } else {
            const float a = g.angle * 3.14159265f / 180.0f, dx = std::sin(a), dy = -std::cos(a);
            const float length = std::fabs(w * dx) + std::fabs(h * dy);
            ox_ = x + 0.5f * w;
            oy_ = y + 0.5f * h;
            ux_ = length > 0.0f ? dx / length : 0.0f;
            uy_ = length > 0.0f ? dy / length : 0.0f;
        }
        rowOnly_ = g.stops.size() <= 1 || (!g.radial && std::fabs(ux_) * w < 1e-4f);
    }

    /// La couleur ne dépend que de la ligne (dégradé vertical, couleur unie) : une fois par ligne suffit.
    bool rowOnly() const { return rowOnly_; }

    Rgba at(float px, float py) const {
        const std::vector<Gradient::Stop>& stops = g_.stops;
        if (stops.size() <= 1) return colorAt(stops, 0.0f);
        float t;
        if (g_.radial) {
            const float u = (px - ox_) * ux_, v = (py - oy_) * uy_;
            t = std::sqrt(u * u + v * v);
        } else {
            t = (px - ox_) * ux_ + (py - oy_) * uy_ + 0.5f;
        }
        return colorAt(stops, t);
    }

private:
    const Gradient& g_;
    float ox_ = 0.0f, oy_ = 0.0f, ux_ = 0.0f, uy_ = 0.0f;
    bool rowOnly_ = false;
};

float overlayChannel(float backdrop, float source) {
    return backdrop <= 0.5f ? 2.0f * backdrop * source : 1.0f - 2.0f * (1.0f - backdrop) * (1.0f - source);
}

/// Géométrie d'une boîte en pixels physiques : centre, demi-côtés, rayons du haut et du bas.
struct Geometry {
    float cx, cy, hx, hy, r, rb;
};

/// Part du pixel de centre (px, py) couverte par la forme : exacte pour un rectangle sans arrondi (produit des parts
/// horizontale et verticale), lissée sur un pixel le long d'un arrondi.
float shapeCoverage(float px, float py, const Shape& s) {
    if (s.r < 0.5f && s.rb < 0.5f)
        return std::clamp(0.5f - (std::fabs(px - s.cx) - s.hx), 0.0f, 1.0f) * std::clamp(0.5f - (std::fabs(py - s.cy) - s.hy), 0.0f, 1.0f);
    return coverage(s.distance(px, py));
}

/// Comme un navigateur, la boîte est calée sur les pixels de l'écran : chaque bord est arrondi au pixel le plus proche
/// (des bords nets, et les mêmes positions que la maquette pour les tailles fractionnaires).
Geometry geometryOf(const Box& b, float scale) {
    const float x0 = std::round(b.x * scale), x1 = std::round((b.x + b.w) * scale);
    const float y0 = std::round(b.y * scale), y1 = std::round((b.y + b.h) * scale);
    const float hx = 0.5f * (x1 - x0), hy = 0.5f * (y1 - y0);
    const float bottom = b.radiusBottom < 0.0f ? b.radius : b.radiusBottom;
    return {0.5f * (x0 + x1), 0.5f * (y0 + y1), hx, hy, std::clamp(b.radius * scale, 0.0f, std::min(hx, hy)),
            std::clamp(bottom * scale, 0.0f, std::min(hx, hy))};
}

/// Intérieur d'un rectangle arrondi à plus de `m` de son bord, en deux bandes croisées (les coins exclus) : un test de
/// rectangle, sans racine carrée, pour écarter vite les pixels loin des bords.
struct Interior {
    float cx, cy, ax, ay, bx, by;
    bool contains(float px, float py) const {
        const float dx = std::fabs(px - cx), dy = std::fabs(py - cy);
        return (dx <= ax && dy <= ay) || (dx <= bx && dy <= by);
    }
};
Interior interiorOf(const Shape& s, float m) {
    const float r = std::max(s.r, s.rb);
    return {s.cx, s.cy, s.hx - m, s.hy - r - m, s.hx - r - m, s.hy - m};
}

/// Ombre intérieure préparée pour une boîte : la forme qui fait l'ombre est le « trou », la boîte décalée et resserrée
/// de l'étalement ; loin de ses bords (`quiet`), l'ombre est nulle.
struct Inset {
    Shape box, hole;
    float sigma;
    bool holeExists;
    Rgba color;
    Interior quiet;
};
Inset insetOf(const Shape& box, const Shadow& s, float scale) {
    const float spread = s.spread * scale, sigma = 0.5f * s.blur * scale;
    const Shape hole{box.cx + s.dx * scale, box.cy + s.dy * scale, box.hx - spread, box.hy - spread, std::max(0.0f, box.r - spread),
                     std::max(0.0f, box.rb - spread)};
    const bool holeExists = hole.hx > 0.0f && hole.hy > 0.0f;
    const Interior none{0.0f, 0.0f, -1.0f, -1.0f, -1.0f, -1.0f};
    return {box, hole, sigma, holeExists, s.color, holeExists ? interiorOf(hole, 3.0f * sigma + 1.0f) : none};
}

/// Pose une ombre intérieure sur la couleur prémultipliée du contenu de la boîte au pixel (x, y), couvert à `cov`.
void applyInset(float* layer, const Inset& s, int x, int y, float cov) {
    const float px = x + 0.5f, py = y + 0.5f;
    if (s.quiet.contains(px, py)) return;  // loin des bords : rien
    if (s.holeExists && s.hole.distance(px, py) < -3.0f * s.sigma - 1.0f) return;
    // Part du contenu de la boîte dans l'ombre (rapportée à sa couverture du pixel).
    float part = 0.0f;
    if (s.sigma < 0.25f) part = cov > 0.0f ? std::min(1.0f, differenceCoverage(x, y, s.box, s.hole) / cov) : 0.0f;
    else part = 1.0f - (s.holeExists ? blurredCoverage(px, py, s.hole.cx, s.hole.cy, s.hole.hx, s.hole.hy, s.hole.r, s.hole.rb, s.sigma) : 0.0f);
    const float a = s.color.a * part;
    if (a <= 0.0f) return;
    layer[0] = s.color.r * a + layer[0] * (1.0f - a);
    layer[1] = s.color.g * a + layer[1] * (1.0f - a);
    layer[2] = s.color.b * a + layer[2] * (1.0f - a);
    layer[3] = a + layer[3] * (1.0f - a);
}

}  // namespace

void Painter::box(const Box& b) {
    if (b.w <= 0.0f || b.h <= 0.0f || target_.empty()) return;
    for (std::size_t k = b.shadows.size(); k-- > 0;)  // la première ombre de la liste est au-dessus
        if (!b.shadows[k].inset) outerShadow(b, b.shadows[k]);
    fill(b);  // fond et ombres intérieures, composés à part puis posés selon la forme
    target_.changed();
}

void Painter::outerShadow(const Box& b, const Shadow& s) {
    const Geometry g = geometryOf(b, scale_);
    const float spread = s.spread * scale_, sigma = 0.5f * s.blur * scale_;
    const float cx = g.cx + s.dx * scale_, cy = g.cy + s.dy * scale_, hx = g.hx + spread, hy = g.hy + spread;
    if (hx <= 0.0f || hy <= 0.0f || s.color.a <= 0.0f) return;
    const float r = g.r > 0.0f ? std::max(0.0f, g.r + spread) : 0.0f;
    const float rb = g.rb > 0.0f ? std::max(0.0f, g.rb + spread) : 0.0f;
    const float reach = 3.0f * sigma + 1.0f;
    const int x0 = std::max(0, static_cast<int>(std::floor(cx - hx - reach))), x1 = std::min(target_.width(), static_cast<int>(std::ceil(cx + hx + reach)));
    const int y0 = std::max(0, static_cast<int>(std::floor(cy - hy - reach))), y1 = std::min(target_.height(), static_cast<int>(std::ceil(cy + hy + reach)));
    const float rgb[3] = {s.color.r, s.color.g, s.color.b};
    const Shape box{g.cx, g.cy, g.hx, g.hy, g.r, g.rb}, shadow{cx, cy, hx, hy, r, rb};
    const Interior under = interiorOf(box, 1.0f);
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            const float px = x + 0.5f, py = y + 0.5f;
            if (under.contains(px, py)) continue;
            // L'ombre se pose sur la part du pixel hors de la boîte, que la boîte, posée ensuite selon sa couverture,
            // laissera voir : sur cette part, son opacité est celle de l'ombre (pas de double atténuation au bord).
            const float inside = shapeCoverage(px, py, box);
            if (inside >= 1.0f) continue;  // une ombre portée ne se voit pas sous la boîte
            const float a = sigma < 0.25f ? differenceCoverage(x, y, shadow, box) / (1.0f - inside)  // liseré net
                                          : blurredCoverage(px, py, cx, cy, hx, hy, r, rb, sigma);
            over(target_.pixel(x, y), rgb, s.color.a * std::min(a, 1.0f) * b.opacity);
        }
}

void Painter::fill(const Box& b) {
    const Geometry g = geometryOf(b, scale_);
    const float X = g.cx - g.hx, Y = g.cy - g.hy, W = 2.0f * g.hx, H = 2.0f * g.hy;
    const int x0 = std::max(0, static_cast<int>(std::floor(X))), x1 = std::min(target_.width(), static_cast<int>(std::ceil(X + W)));
    const int y0 = std::max(0, static_cast<int>(std::floor(Y))), y1 = std::min(target_.height(), static_cast<int>(std::ceil(Y + H)));
    const GradientField background(b.background, X, Y, W, H);
    const Shape shape{g.cx, g.cy, g.hx, g.hy, g.r, g.rb};
    const Interior solid = interiorOf(shape, 1.0f);  // là, le pixel est entièrement dans la boîte
    // Ombres intérieures, préparées une fois (la dernière de la liste d'abord : la première est au-dessus).
    std::vector<Inset> insets;
    for (std::size_t k = b.shadows.size(); k-- > 0;)
        if (b.shadows[k].inset && b.shadows[k].color.a > 0.0f) insets.push_back(insetOf(shape, b.shadows[k], scale_));
    const bool dots = b.dots.spacing > 0.0f && b.dots.color.a > 0.0f;
    const bool rowOnly = background.rowOnly() && !dots;
    const int grainX = static_cast<int>(std::floor(X)), grainY = static_cast<int>(std::floor(Y));
    const bool grained = b.grain && grain_ != nullptr;
    const int tile = grained ? grain_->tileSize() : 1;
    for (int y = y0; y < y1; ++y) {
        const Rgba row = rowOnly ? background.at(x0 + 0.5f, y + 0.5f) : Rgba{};
        // Grain : la ligne de la tuile, parcourue sans division (la tuile se répète).
        const float* grainRow = grained ? grain_->at(0, y - grainY) : nullptr;
        int gx = (((x0 - grainX) % tile) + tile) % tile;
        for (int x = x0; x < x1; ++x, gx = gx + 1 == tile ? 0 : gx + 1) {
            const float px = x + 0.5f, py = y + 0.5f;
            const float cov = solid.contains(px, py) ? 1.0f : shapeCoverage(px, py, shape);
            if (cov <= 0.0f) continue;
            Rgba back = rowOnly ? row : background.at(px, py);
            if (dots) {
                // Trame sous le fond : distance du point (pixels CSS) au centre de sa case ; bord adouci sur 0,1 px.
                const float cell = b.dots.spacing;
                const auto inCell = [cell](float t) {
                    const float r = std::fmod(t, cell);
                    return (r < 0.0f ? r + cell : r) - 0.5f * cell;
                };
                const float u = inCell((px - X) / scale_), v = inCell((py - Y) / scale_);
                const float d = std::sqrt(u * u + v * v);
                const float da = b.dots.color.a * std::clamp((b.dots.radius + 0.1f - d) / 0.1f, 0.0f, 1.0f);
                const float a = back.a + da * (1.0f - back.a);
                if (a > 0.0f) {
                    const float k = da * (1.0f - back.a);
                    back = {(back.r * back.a + b.dots.color.r * k) / a, (back.g * back.a + b.dots.color.g * k) / a, (back.b * back.a + b.dots.color.b * k) / a, a};
                }
            }
            float rgb[3] = {back.r, back.g, back.b};
            float alpha = back.a;
            if (grained) {
                // Grain mêlé au fond en overlay (background-blend-mode), tuile posée au coin de la boîte comme en CSS.
                const float* t = grainRow + 4 * gx;
                const float ga = t[3];
                if (back.a >= 1.0f) {  // fond opaque : le grain y reste opaque, sans division
                    for (int c = 0; c < 3; ++c) rgb[c] += ga * (overlayChannel(rgb[c], t[c]) - rgb[c]);
                } else {
                    float premult[3];
                    for (int c = 0; c < 3; ++c) {
                        const float mixed = (1.0f - back.a) * t[c] + back.a * overlayChannel(rgb[c], t[c]);
                        premult[c] = ga * mixed + back.a * rgb[c] * (1.0f - ga);
                    }
                    alpha = ga + back.a * (1.0f - ga);
                    for (int c = 0; c < 3; ++c) rgb[c] = alpha > 0.0f ? premult[c] / alpha : 0.0f;
                }
            }
            // Ombres intérieures, sur le contenu de la boîte seulement.
            float layer[4] = {rgb[0] * alpha, rgb[1] * alpha, rgb[2] * alpha, alpha};
            for (const Inset& inset : insets) applyInset(layer, inset, x, y, cov);
            const float a = cov * b.opacity;
            float* dst = target_.pixel(x, y);
            if (a >= 1.0f && layer[3] >= 1.0f) {  // opaque et entièrement couvert : posé tel quel
                for (int c = 0; c < 4; ++c) dst[c] = layer[c];
            } else {
                for (int c = 0; c < 4; ++c) dst[c] = layer[c] * a + dst[c] * (1.0f - layer[3] * a);
            }
        }
    }
}

// --- Boîte tournée, anneau, trait, polygone ---------------------------------------------------------------------------

namespace {

constexpr float kPi = 3.14159265f;

/// Portée des ombres portées d'une boîte autour d'elle (pixels CSS).
float shadowReach(const Box& b) {
    float reach = 1.0f;
    for (const Shadow& s : b.shadows)
        if (!s.inset) reach = std::max(reach, std::max(std::fabs(s.dx), std::fabs(s.dy)) + std::max(0.0f, s.spread) + 1.5f * s.blur + 1.0f);
    return reach;
}

/// Lecture bilinéaire d'une image prémultipliée au point (x, y), en pixels de l'image (centres en + 0,5) ; hors de
/// l'image : transparent.
void sample(const Image& image, float x, float y, float out[4]) {
    x -= 0.5f;
    y -= 0.5f;
    const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    const float fx = x - static_cast<float>(x0), fy = y - static_cast<float>(y0);
    for (int c = 0; c < 4; ++c) out[c] = 0.0f;
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 2; ++i) {
            const int xi = x0 + i, yj = y0 + j;
            if (xi < 0 || yj < 0 || xi >= image.width() || yj >= image.height()) continue;
            const float w = (i != 0 ? fx : 1.0f - fx) * (j != 0 ? fy : 1.0f - fy);
            const float* p = image.pixel(xi, yj);
            for (int c = 0; c < 4; ++c) out[c] += w * p[c];
        }
}

/// Pose une couleur prémultipliée sur un pixel (« over »).
void overPremultiplied(float* dst, const float* src) {
    const float keep = 1.0f - src[3];
    for (int c = 0; c < 4; ++c) dst[c] = src[c] + dst[c] * keep;
}

float wrapDegrees(float d) {
    d = std::fmod(d, 360.0f);
    return d < 0.0f ? d + 360.0f : d;
}

/// Couleur d'un dégradé conique à l'angle `degrees` (0 en haut, sens des aiguilles d'une montre).
Rgba conicAt(const Conic& c, float degrees) {
    float t = wrapDegrees(degrees - c.from);
    if (c.repeating && c.stops.size() > 1) {
        const float first = c.stops.front().at, period = c.stops.back().at - first;
        if (period > 0.0f) {
            t = std::fmod(t - first, period);
            if (t < 0.0f) t += period;
            t += first;
        }
    }
    return colorAt(c.stops, t);
}

/// Distance du point p au segment [a, b].
float segmentDistance(float px, float py, float ax, float ay, float bx, float by) {
    const float vx = bx - ax, vy = by - ay, length2 = vx * vx + vy * vy;
    float t = length2 > 0.0f ? ((px - ax) * vx + (py - ay) * vy) / length2 : 0.0f;
    t = std::clamp(t, 0.0f, 1.0f);
    const float dx = px - (ax + t * vx), dy = py - (ay + t * vy);
    return std::sqrt(dx * dx + dy * dy);
}

/// Point dans un polygone (règle pair-impair).
bool insidePolygon(const std::vector<Point>& p, float x, float y) {
    bool in = false;
    for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++)
        if ((p[i].y > y) != (p[j].y > y) && x < (p[j].x - p[i].x) * (y - p[i].y) / (p[j].y - p[i].y) + p[i].x) in = !in;
    return in;
}

/// Flou gaussien séparable de données entrelacées (`channels` valeurs par pixel) ; hors de l'image : transparent.
void blurInterleaved(float* data, int w, int h, int channels, float sigma) {
    if (data == nullptr || sigma < 0.05f || w <= 0 || h <= 0) return;
    const int radius = std::max(1, static_cast<int>(std::ceil(3.0f * sigma)));
    std::vector<float> kernel(static_cast<std::size_t>(2 * radius + 1));
    float sum = 0.0f;
    for (int k = -radius; k <= radius; ++k) {
        const float v = std::exp(-0.5f * static_cast<float>(k * k) / (sigma * sigma));
        kernel[static_cast<std::size_t>(k + radius)] = v;
        sum += v;
    }
    for (float& v : kernel) v /= sum;
    const auto at = [w, channels](int x, int y, int c) { return (static_cast<std::size_t>(y) * w + x) * channels + c; };
    std::vector<float> tmp(static_cast<std::size_t>(w) * h * channels, 0.0f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            for (int k = std::max(-radius, -x); k <= std::min(radius, w - 1 - x); ++k) {
                const float kv = kernel[static_cast<std::size_t>(k + radius)];
                for (int c = 0; c < channels; ++c) tmp[at(x, y, c)] += kv * data[at(x + k, y, c)];
            }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float acc[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            for (int k = std::max(-radius, -y); k <= std::min(radius, h - 1 - y); ++k) {
                const float kv = kernel[static_cast<std::size_t>(k + radius)];
                for (int c = 0; c < channels; ++c) acc[c] += kv * tmp[at(x, y + k, c)];
            }
            for (int c = 0; c < channels; ++c) data[at(x, y, c)] = acc[c];
        }
}

/// Les pixels d'une image, à la suite (null si vide).
float* pixels(Image& image) { return image.empty() ? nullptr : image.pixel(0, 0); }

}  // namespace

void Painter::box(const Box& b, float degrees, Point pivot) {
    if (wrapDegrees(degrees) == 0.0f) {
        box(b);
        return;
    }
    if (b.w <= 0.0f || b.h <= 0.0f || target_.empty()) return;
    // La boîte et ses ombres, droites, dans une image à part, deux fois plus fine.
    constexpr float k = 2.0f;
    const float reach = shadowReach(b);
    const float ox = b.x - reach, oy = b.y - reach, ow = b.w + 2.0f * reach, oh = b.h + 2.0f * reach;
    Image local(static_cast<int>(std::ceil(ow * scale_ * k)), static_cast<int>(std::ceil(oh * scale_ * k)));
    Box moved = b;
    moved.x -= ox;
    moved.y -= oy;
    Painter(local, scale_ * k, grain_).box(moved);
    // Rotation dans le sens des aiguilles d'une montre (l'axe des y descend) ; on lit la boîte droite au point qui
    // vient se poser sur chaque pixel de la cible.
    const float a = degrees * kPi / 180.0f, cs = std::cos(a), sn = std::sin(a);
    float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
    for (const Point corner : {Point{ox, oy}, Point{ox + ow, oy}, Point{ox, oy + oh}, Point{ox + ow, oy + oh}}) {
        const float dx = corner.x - pivot.x, dy = corner.y - pivot.y;
        const float x = pivot.x + dx * cs - dy * sn, y = pivot.y + dx * sn + dy * cs;
        minX = std::min(minX, x);
        maxX = std::max(maxX, x);
        minY = std::min(minY, y);
        maxY = std::max(maxY, y);
    }
    const int x0 = std::max(0, static_cast<int>(std::floor(minX * scale_))), x1 = std::min(target_.width(), static_cast<int>(std::ceil(maxX * scale_)));
    const int y0 = std::max(0, static_cast<int>(std::floor(minY * scale_))), y1 = std::min(target_.height(), static_cast<int>(std::ceil(maxY * scale_)));
    const float toLocal = scale_ * k;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            float acc[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            for (int j = 0; j < 2; ++j)
                for (int i = 0; i < 2; ++i) {
                    const float px = (static_cast<float>(x) + (static_cast<float>(i) + 0.5f) * 0.5f) / scale_;
                    const float py = (static_cast<float>(y) + (static_cast<float>(j) + 0.5f) * 0.5f) / scale_;
                    const float dx = px - pivot.x, dy = py - pivot.y;
                    const float lx = pivot.x + dx * cs + dy * sn, ly = pivot.y - dx * sn + dy * cs;
                    float s[4];
                    sample(local, (lx - ox) * toLocal, (ly - oy) * toLocal, s);
                    for (int c = 0; c < 4; ++c) acc[c] += 0.25f * s[c];
                }
            if (acc[3] > 0.0f) overPremultiplied(target_.pixel(x, y), acc);
        }
    target_.changed();
}

void Painter::ring(const Ring& r) {
    if (r.radius <= 0.0f || r.layers.empty() || target_.empty()) return;
    const float s = scale_, cx = r.cx * s, cy = r.cy * s, R = r.radius * s;
    const float in0 = (r.radius - r.thickness - 1.0f) * s, in1 = (r.radius - r.thickness) * s, out0 = (r.radius - 0.6f) * s;
    const int x0 = std::max(0, static_cast<int>(std::floor(cx - R))), x1 = std::min(target_.width(), static_cast<int>(std::ceil(cx + R)));
    const int y0 = std::max(0, static_cast<int>(std::floor(cy - R))), y1 = std::min(target_.height(), static_cast<int>(std::ceil(cy + R)));
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            const float dx = static_cast<float>(x) + 0.5f - cx, dy = static_cast<float>(y) + 0.5f - cy;
            const float d = std::sqrt(dx * dx + dy * dy);
            if (d >= R || d <= in0) continue;
            // Masque radial : montée sur 1 px au bord intérieur, descente sur 0,6 px au bord extérieur.
            const float mask = d < in1 ? (d - in0) / (in1 - in0) : d <= out0 ? 1.0f : (R - d) / (R - out0);
            const float degrees = std::atan2(dx, -dy) * 180.0f / kPi;
            if (r.sectorSpan < 360.0f && wrapDegrees(degrees - r.sectorStart) > r.sectorSpan) continue;
            float acc[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            for (std::size_t k = r.layers.size(); k-- > 0;) {  // le premier dégradé de la liste est au-dessus
                const Rgba c = conicAt(r.layers[k], degrees);
                const float src[4] = {c.r * c.a, c.g * c.a, c.b * c.a, c.a};
                overPremultiplied(acc, src);
            }
            for (float& v : acc) v *= mask;
            overPremultiplied(target_.pixel(x, y), acc);
        }
    target_.changed();
}

void Painter::stroke(const std::vector<Point>& points, float width, Rgba color) {
    if (points.empty() || width <= 0.0f || target_.empty()) return;
    const float hw = 0.5f * width * scale_;
    float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
    for (const Point& p : points) {
        minX = std::min(minX, p.x * scale_);
        maxX = std::max(maxX, p.x * scale_);
        minY = std::min(minY, p.y * scale_);
        maxY = std::max(maxY, p.y * scale_);
    }
    const int x0 = std::max(0, static_cast<int>(std::floor(minX - hw - 1.0f))), x1 = std::min(target_.width(), static_cast<int>(std::ceil(maxX + hw + 1.0f)));
    const int y0 = std::max(0, static_cast<int>(std::floor(minY - hw - 1.0f))), y1 = std::min(target_.height(), static_cast<int>(std::ceil(maxY + hw + 1.0f)));
    const float rgb[3] = {color.r, color.g, color.b};
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            const float px = static_cast<float>(x) + 0.5f, py = static_cast<float>(y) + 0.5f;
            float d = 1e9f;
            if (points.size() == 1) d = segmentDistance(px, py, points[0].x * scale_, points[0].y * scale_, points[0].x * scale_, points[0].y * scale_);
            for (std::size_t k = 1; k < points.size(); ++k)
                d = std::min(d, segmentDistance(px, py, points[k - 1].x * scale_, points[k - 1].y * scale_, points[k].x * scale_, points[k].y * scale_));
            const float cov = std::clamp(0.5f - (d - hw), 0.0f, 1.0f);
            if (cov > 0.0f) over(target_.pixel(x, y), rgb, color.a * cov);
        }
    target_.changed();
}

void Painter::polygon(const std::vector<Point>& points, Rgba color) {
    if (points.size() < 3 || target_.empty()) return;
    std::vector<Point> p;
    float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
    for (const Point& q : points) {
        p.push_back({q.x * scale_, q.y * scale_});
        minX = std::min(minX, p.back().x);
        maxX = std::max(maxX, p.back().x);
        minY = std::min(minY, p.back().y);
        maxY = std::max(maxY, p.back().y);
    }
    const int x0 = std::max(0, static_cast<int>(std::floor(minX))), x1 = std::min(target_.width(), static_cast<int>(std::ceil(maxX)));
    const int y0 = std::max(0, static_cast<int>(std::floor(minY))), y1 = std::min(target_.height(), static_cast<int>(std::ceil(maxY)));
    const float rgb[3] = {color.r, color.g, color.b};
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            int count = 0;
            for (int j = 0; j < 4; ++j)
                for (int i = 0; i < 4; ++i)
                    count += insidePolygon(p, static_cast<float>(x) + (static_cast<float>(i) + 0.5f) / 4.0f,
                                           static_cast<float>(y) + (static_cast<float>(j) + 0.5f) / 4.0f)
                                 ? 1
                                 : 0;
            if (count > 0) over(target_.pixel(x, y), rgb, color.a * static_cast<float>(count) / 16.0f);
        }
    target_.changed();
}

// --- Calques : composition, flou, filtres ------------------------------------------------------------------------------

void composite(Image& target, const Image& source, int x, int y, float opacity) {
    if (target.empty() || source.empty() || opacity <= 0.0f) return;
    const int sx0 = std::max(0, -x), sy0 = std::max(0, -y);
    const int sx1 = std::min(source.width(), target.width() - x), sy1 = std::min(source.height(), target.height() - y);
    for (int sy = sy0; sy < sy1; ++sy)
        for (int sx = sx0; sx < sx1; ++sx) {
            const float* s = source.pixel(sx, sy);
            if (s[3] <= 0.0f) continue;
            const float src[4] = {s[0] * opacity, s[1] * opacity, s[2] * opacity, s[3] * opacity};
            overPremultiplied(target.pixel(x + sx, y + sy), src);
        }
    target.changed();
}

void blur(Image& image, float sigma) {
    blurInterleaved(pixels(image), image.width(), image.height(), 4, sigma);
    image.changed();
}

Image dropShadow(const Image& layer, float dx, float dy, float sigma, Rgba color) {
    Image out(layer.width(), layer.height());
    if (layer.empty()) return out;
    const int w = layer.width(), h = layer.height();
    std::vector<float> alpha(static_cast<std::size_t>(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) alpha[static_cast<std::size_t>(y) * w + x] = layer.pixel(x, y)[3];
    blurInterleaved(alpha.data(), w, h, 1, sigma);
    const int ox = static_cast<int>(std::lround(dx)), oy = static_cast<int>(std::lround(dy));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int sx = x - ox, sy = y - oy;
            if (sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
            const float a = color.a * alpha[static_cast<std::size_t>(sy) * w + sx];
            float* p = out.pixel(x, y);
            p[0] = color.r * a;
            p[1] = color.g * a;
            p[2] = color.b * a;
            p[3] = a;
        }
    out.changed();
    return out;
}

void clipToRoundedRect(Image& image, float scale, float x, float y, float w, float h, float radius) {
    if (image.empty()) return;
    if (w <= 0.0f || h <= 0.0f) {
        image.clear();
        return;
    }
    const float hx = 0.5f * w * scale, hy = 0.5f * h * scale, cx = x * scale + hx, cy = y * scale + hy;
    const float r = std::clamp(radius * scale, 0.0f, std::min(hx, hy));
    for (int py = 0; py < image.height(); ++py)
        for (int px = 0; px < image.width(); ++px) {
            const float k = coverage(roundedRectDistance(static_cast<float>(px) + 0.5f, static_cast<float>(py) + 0.5f, cx, cy, hx, hy, r, r));
            if (k >= 1.0f) continue;
            float* p = image.pixel(px, py);
            for (int c = 0; c < 4; ++c) p[c] *= k;
        }
    image.changed();
}

void brightness(Image& image, float factor) {
    float* p = pixels(image);
    if (p == nullptr) return;
    for (std::size_t i = 0, n = static_cast<std::size_t>(image.width()) * image.height(); i < n; ++i, p += 4)
        for (int c = 0; c < 3; ++c) p[c] = std::min(p[c] * factor, p[3]);
    image.changed();
}

void grayscale(Image& image, float amount) {
    float* p = pixels(image);
    if (p == nullptr) return;
    const float k = 1.0f - std::clamp(amount, 0.0f, 1.0f);
    const float m[9] = {0.2126f + 0.7874f * k, 0.7152f - 0.7152f * k, 0.0722f - 0.0722f * k,
                        0.2126f - 0.2126f * k, 0.7152f + 0.2848f * k, 0.0722f - 0.0722f * k,
                        0.2126f - 0.2126f * k, 0.7152f - 0.7152f * k, 0.0722f + 0.9278f * k};
    for (std::size_t i = 0, n = static_cast<std::size_t>(image.width()) * image.height(); i < n; ++i, p += 4) {
        const float r = p[0], g = p[1], b = p[2];
        p[0] = m[0] * r + m[1] * g + m[2] * b;
        p[1] = m[3] * r + m[4] * g + m[5] * b;
        p[2] = m[6] * r + m[7] * g + m[8] * b;
    }
    image.changed();
}

void opacity(Image& image, float factor) {
    float* p = pixels(image);
    if (p == nullptr) return;
    for (std::size_t i = 0, n = static_cast<std::size_t>(image.width()) * image.height() * 4; i < n; ++i) p[i] *= factor;
    image.changed();
}

}  // namespace kbve::viz
