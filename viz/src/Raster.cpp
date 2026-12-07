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

/// Distance signée au bord d'un rectangle arrondi (négative à l'intérieur) : centre, demi-côtés, rayon.
float roundedRectDistance(float px, float py, float cx, float cy, float hx, float hy, float r) {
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
float blurredCoverage(float px, float py, float cx, float cy, float hx, float hy, float r, float sigma) {
    if (hx <= 0.0f || hy <= 0.0f) return 0.0f;
    if (sigma < 0.25f) return coverage(roundedRectDistance(px, py, cx, cy, hx, hy, r));
    r = std::clamp(r, 0.0f, std::min(hx, hy));
    const float x = px - cx, y = py - cy;
    const float start = std::clamp(-3.0f * sigma, y - hy, y + hy), end = std::clamp(3.0f * sigma, y - hy, y + hy);
    constexpr int kSamples = 8;
    const float step = (end - start) / kSamples, k = 0.70710678f / sigma, norm = 1.0f / (2.5066283f * sigma);
    float value = 0.0f, s = start + 0.5f * step;
    for (int i = 0; i < kSamples; ++i, s += step) {
        const float row = y - s;  // rangée de la forme, à cette hauteur
        const float delta = std::min(hy - r - std::fabs(row), 0.0f);
        const float half = hx - r + std::sqrt(std::max(0.0f, r * r - delta * delta));
        const float across = 0.5f * (erfApprox((x + half) * k) - erfApprox((x - half) * k));
        value += across * std::exp(-0.5f * s * s / (sigma * sigma)) * norm * step;
    }
    return std::clamp(value, 0.0f, 1.0f);
}

/// Forme nette (sans flou) : centre, demi-côtés, rayon.
struct Shape {
    float cx, cy, hx, hy, r;
    bool contains(float px, float py) const { return hx > 0.0f && hy > 0.0f && roundedRectDistance(px, py, cx, cy, hx, hy, r) <= 0.0f; }
    float distance(float px, float py) const { return roundedRectDistance(px, py, cx, cy, hx, hy, r); }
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
        if (stops.empty()) return {0.0f, 0.0f, 0.0f, 0.0f};
        if (stops.size() == 1) return stops.front().color;
        float t;
        if (g_.radial) {
            const float u = (px - ox_) * ux_, v = (py - oy_) * uy_;
            t = std::sqrt(u * u + v * v);
        } else {
            t = (px - ox_) * ux_ + (py - oy_) * uy_ + 0.5f;
        }
        if (t <= stops.front().at) return stops.front().color;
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

private:
    const Gradient& g_;
    float ox_ = 0.0f, oy_ = 0.0f, ux_ = 0.0f, uy_ = 0.0f;
    bool rowOnly_ = false;
};

float overlayChannel(float backdrop, float source) {
    return backdrop <= 0.5f ? 2.0f * backdrop * source : 1.0f - 2.0f * (1.0f - backdrop) * (1.0f - source);
}

/// Géométrie d'une boîte en pixels physiques.
struct Geometry {
    float cx, cy, hx, hy, r;
};

/// Part du pixel de centre (px, py) couverte par la forme : exacte pour un rectangle sans arrondi (produit des parts
/// horizontale et verticale), lissée sur un pixel le long d'un arrondi.
float shapeCoverage(float px, float py, float cx, float cy, float hx, float hy, float r) {
    if (r < 0.5f)
        return std::clamp(0.5f - (std::fabs(px - cx) - hx), 0.0f, 1.0f) * std::clamp(0.5f - (std::fabs(py - cy) - hy), 0.0f, 1.0f);
    return coverage(roundedRectDistance(px, py, cx, cy, hx, hy, r));
}

/// Comme un navigateur, la boîte est calée sur les pixels de l'écran : chaque bord est arrondi au pixel le plus proche
/// (des bords nets, et les mêmes positions que la maquette pour les tailles fractionnaires).
Geometry geometryOf(const Box& b, float scale) {
    const float x0 = std::round(b.x * scale), x1 = std::round((b.x + b.w) * scale);
    const float y0 = std::round(b.y * scale), y1 = std::round((b.y + b.h) * scale);
    const float hx = 0.5f * (x1 - x0), hy = 0.5f * (y1 - y0);
    return {0.5f * (x0 + x1), 0.5f * (y0 + y1), hx, hy, std::clamp(b.radius * scale, 0.0f, std::min(hx, hy))};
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
Interior interiorOf(const Shape& s, float m) { return {s.cx, s.cy, s.hx - m, s.hy - s.r - m, s.hx - s.r - m, s.hy - m}; }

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
    const Shape hole{box.cx + s.dx * scale, box.cy + s.dy * scale, box.hx - spread, box.hy - spread, std::max(0.0f, box.r - spread)};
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
    else part = 1.0f - (s.holeExists ? blurredCoverage(px, py, s.hole.cx, s.hole.cy, s.hole.hx, s.hole.hy, s.hole.r, s.sigma) : 0.0f);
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
    const float reach = 3.0f * sigma + 1.0f;
    const int x0 = std::max(0, static_cast<int>(std::floor(cx - hx - reach))), x1 = std::min(target_.width(), static_cast<int>(std::ceil(cx + hx + reach)));
    const int y0 = std::max(0, static_cast<int>(std::floor(cy - hy - reach))), y1 = std::min(target_.height(), static_cast<int>(std::ceil(cy + hy + reach)));
    const float rgb[3] = {s.color.r, s.color.g, s.color.b};
    const Shape box{g.cx, g.cy, g.hx, g.hy, g.r}, shadow{cx, cy, hx, hy, r};
    const Interior under = interiorOf(box, 1.0f);
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            const float px = x + 0.5f, py = y + 0.5f;
            if (under.contains(px, py)) continue;
            // L'ombre se pose sur la part du pixel hors de la boîte, que la boîte, posée ensuite selon sa couverture,
            // laissera voir : sur cette part, son opacité est celle de l'ombre (pas de double atténuation au bord).
            const float inside = shapeCoverage(px, py, g.cx, g.cy, g.hx, g.hy, g.r);
            if (inside >= 1.0f) continue;  // une ombre portée ne se voit pas sous la boîte
            const float a = sigma < 0.25f ? differenceCoverage(x, y, shadow, box) / (1.0f - inside)  // liseré net
                                          : blurredCoverage(px, py, cx, cy, hx, hy, r, sigma);
            over(target_.pixel(x, y), rgb, s.color.a * std::min(a, 1.0f) * b.opacity);
        }
}

void Painter::fill(const Box& b) {
    const Geometry g = geometryOf(b, scale_);
    const float X = g.cx - g.hx, Y = g.cy - g.hy, W = 2.0f * g.hx, H = 2.0f * g.hy;
    const int x0 = std::max(0, static_cast<int>(std::floor(X))), x1 = std::min(target_.width(), static_cast<int>(std::ceil(X + W)));
    const int y0 = std::max(0, static_cast<int>(std::floor(Y))), y1 = std::min(target_.height(), static_cast<int>(std::ceil(Y + H)));
    const GradientField background(b.background, X, Y, W, H);
    const Shape shape{g.cx, g.cy, g.hx, g.hy, g.r};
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
            const float cov = solid.contains(px, py) ? 1.0f : shapeCoverage(px, py, g.cx, g.cy, g.hx, g.hy, g.r);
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

}  // namespace kbve::viz
