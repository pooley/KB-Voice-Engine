#include "kbve/viz/Materials.h"

#include <algorithm>
#include <utility>

namespace kbve::viz::material {

namespace {

Rgba hex(unsigned v, float a = 1.0f) { return rgb255(static_cast<int>((v >> 16) & 255u), static_cast<int>((v >> 8) & 255u), static_cast<int>(v & 255u), a); }
Rgba white(float a) { return {1.0f, 1.0f, 1.0f, a}; }
Rgba black(float a) { return {0.0f, 0.0f, 0.0f, a}; }
Shadow out(float dx, float dy, float blur, float spread, Rgba color) { return {dx, dy, blur, spread, color, false}; }
Shadow in(float dx, float dy, float blur, float spread, Rgba color) { return {dx, dy, blur, spread, color, true}; }

/// Dégradé de haut en bas (« linear-gradient(a, b) ») ou de bas en haut (« to top »).
Gradient downward(Rgba top, Rgba bottom) { return Gradient::vertical(top, bottom); }
Gradient upward(Rgba bottom, Rgba top) { return Gradient::linear(0.0f, {{bottom, 0.0f}, {top, 1.0f}}); }
/// Creux : sombre aux bords, un rien plus clair au milieu.
Gradient hollow(const Tokens& t) { return Gradient::linear(180.0f, {{t.middleStart, 0.0f}, {t.middleStop, 0.5f}, {t.middleStart, 1.0f}}); }

Box make(float x, float y, float w, float h, float radius, Gradient background, bool grain, std::vector<Shadow> shadows) {
    Box b;
    b.x = x;
    b.y = y;
    b.w = w;
    b.h = h;
    b.radius = radius;
    b.background = std::move(background);
    b.grain = grain;
    b.shadows = std::move(shadows);
    return b;
}

/// Le dégradé du panneau du module s'arrête aux trois quarts de sa hauteur.
constexpr float kPanelStop = 0.75f;

/// Le panneau du module à la fraction `f` de sa hauteur.
Rgba panelAt(const Tokens& t, float f) {
    const float s = std::clamp(f / kPanelStop, 0.0f, 1.0f);
    const Rgba& a = t.panelTop;
    const Rgba& b = t.panelBottom;
    return {a.r + s * (b.r - a.r), a.g + s * (b.g - a.g), a.b + s * (b.b - a.b), 1.0f};
}

/// Entre `a` et `b` à la fraction `s`, en alpha prémultiplié (comme un dégradé CSS).
Rgba mix(Rgba a, Rgba b, float s) {
    const float alpha = a.a + s * (b.a - a.a);
    if (alpha <= 0.0f) return {0.0f, 0.0f, 0.0f, 0.0f};
    const auto c = [&](float x, float y) { return (x * a.a + s * (y * b.a - x * a.a)) / alpha; };
    return {c(a.r, b.r), c(a.g, b.g), c(a.b, b.b), alpha};
}

/// `top` posée sur `under` (opaque) : la couleur vue à travers une matière translucide.
Rgba over(Rgba top, Rgba under) {
    const auto c = [&](float x, float y) { return x * top.a + y * (1.0f - top.a); };
    return {c(top.r, under.r), c(top.g, under.g), c(top.b, under.b), 1.0f};
}

/// Gradient radial des écrans : plus clair en haut, au centre.
Gradient screenLight() { return Gradient::ellipse(0.5f, 0.0f, 1.2f, 0.9f, {{hex(0x1B2026), 0.0f}, {hex(0x0D0F12), 0.75f}}); }

}  // namespace

const Grain& grain() {
    static const Grain shared;
    return shared;
}

Tokens Tokens::dark() {
    Tokens t;
    t.backStart = hex(0x323843);
    t.backStop = hex(0x19191E);
    t.middleStart = hex(0x12121A);
    t.middleStop = hex(0x15161C);
    t.highlight = white(0.1f);
    t.drop = black(0.5f);
    t.capDrop = black(0.65f);
    t.panelTop = hex(0x323843);
    t.panelBottom = hex(0x0F1114);
    t.panelEdge = {in(0, 1, 0, 0, white(0.1f)), out(0, 0, 0, 1, black(0.6f)), out(0, 12, 30, 0, black(0.45f))};
    t.cardTop = white(0.05f);  // un voile : la carte prend la couleur du panneau à sa hauteur, éclaircie
    t.cardBottom = white(0.015f);
    t.cardEdge = {in(0, 1, 0, 0, white(0.07f)), out(0, 0, 0, 1, black(0.45f)), out(0, 2, 6, 0, black(0.25f))};
    t.keyTop = hex(0x3A404A);
    t.keyBottom = hex(0x22262C);
    t.keyEdge = {in(0, 1, 0, 0, white(0.12f)), in(0, -1, 1, 0, black(0.25f)), out(0, 0, 0, 1, black(0.5f)), out(0, 3, 5, -1, black(0.5f))};
    t.keyDown = {in(0, 1, 3, 0, black(0.5f)), out(0, 0, 0, 1, black(0.5f))};
    t.bodyDrop = black(0.7f);
    t.text = hex(0xE4E7EC);
    t.text2 = hex(0xAEB3BD);
    t.text3 = hex(0x7B818D);
    t.textOff = hex(0x5C626C);
    t.mark = hex(0xE6E9EE);
    t.focus = hex(0xFFFFFF);
    t.border = white(0.14f);
    t.fieldHover = white(0.06f);
    t.keyText = hex(0xE6E9EE);
    t.isLight = false;
    return t;
}

Tokens Tokens::light() {
    Tokens t = dark();  // les creux restent sombres
    t.backStart = hex(0xDDDDDD);
    t.backStop = hex(0x7B7B7B);
    t.highlight = white(0.55f);
    t.drop = black(0.28f);
    t.capDrop = black(0.38f);
    t.panelTop = hex(0xE8EAEE);
    t.panelBottom = hex(0xB3B7BE);
    t.panelEdge = {in(0, 1, 0, 0, white(0.9f)), in(0, -1, 0, 0, black(0.06f)), out(0, 0, 0, 1, black(0.55f)), out(0, 12, 30, 0, black(0.45f))};
    t.cardTop = rgb255(237, 238, 245);
    t.cardBottom = rgb255(217, 221, 225);
    t.cardEdge = {in(0, 1, 0, 0, white(0.85f)), out(0, 0, 0, 1, rgb255(20, 23, 27, 0.08f)), out(0, 1, 2, 0, rgb255(20, 23, 27, 0.08f))};
    t.keyTop = hex(0xF6F7F8);
    t.keyBottom = hex(0xC9CDD2);
    t.keyEdge = {in(0, 1, 0, 0, white(0.9f)), in(0, -1, 1, 0, black(0.08f)), out(0, 0, 0, 1, black(0.16f)), out(0, 2, 4, -1, black(0.25f))};
    t.keyDown = {in(0, 1, 3, 0, black(0.25f)), out(0, 0, 0, 1, black(0.16f))};
    t.bodyDrop = black(0.4f);
    t.text = hex(0x15171B);
    t.text2 = hex(0x3D424A);
    t.text3 = hex(0x5C616A);
    t.textOff = hex(0xA3A9B0);
    t.mark = hex(0x2A2F36);
    t.focus = hex(0x14171B);
    t.border = hex(0xCDD2D8);
    t.fieldHover = white(0.6f);
    t.keyText = hex(0x14171B);
    t.isLight = true;
    return t;
}

Box frame(float w, float h) {
    return make(0, 0, w, h, 0, downward(hex(0x323843), hex(0x0F1114)), true, {in(0, 1, 1, 0, black(0.5f)), in(0, 2, 1, 0, white(0.33f))});
}

Box modulePanel(float x, float y, float w, float h, const Tokens& t) {
    return make(x, y, w, h, 14, Gradient::linear(180.0f, {{t.panelTop, 0.0f}, {t.panelBottom, kPanelStop}}), true, t.panelEdge);
}

Box card(float x, float y, float w, float h, const Tokens& t, float panelY, float panelH) {
    // Opaque dans les deux thèmes, avec son grain (la texture est celle du panneau, partout) ; sa couleur est celle de
    // la maquette : sa matière posée sur le panneau à sa hauteur. Entre deux arrêts, l'écart à ce mélange reste sous
    // 1/255 ; un arrêt de plus là où le dégradé du panneau s'arrête, s'il tombe sur la carte.
    std::vector<float> at{0.0f, 1.0f};
    const float stop = h > 0.0f ? (panelY + kPanelStop * panelH - y) / h : 0.0f;
    if (stop > 0.0f && stop < 1.0f) at.insert(at.begin() + 1, stop);
    std::vector<Gradient::Stop> stops;
    for (const float s : at) {
        const float f = panelH > 0.0f ? (y + s * h - panelY) / panelH : 0.0f;
        stops.push_back({over(mix(t.cardTop, t.cardBottom, s), panelAt(t, f)), s});
    }
    return make(x, y, w, h, 11, Gradient::linear(180.0f, std::move(stops)), true, t.cardEdge);
}

Box plate(float x, float y, float w, float h, const Tokens& t, bool large) {
    if (large)
        return make(x, y, w, h, 14, upward(t.backStart, t.backStop), true,
                    {out(0, -6, 5, -5, t.highlight), in(0, -2, 3, -2, t.highlight), out(0, 10, 16, -6, t.drop)});
    return make(x, y, w, h, 11, upward(t.backStart, t.backStop), true,
                {out(0, -4, 3, -3, t.highlight), in(0, -2, 3, -2, t.highlight), out(0, 6, 9, -4, t.drop)});
}

Box screen(float x, float y, float w, float h, bool large) {
    if (large)
        return make(x, y, w, h, 8, screenLight(), false,
                    {in(0, 1, 0, 1, black(0.9f)), in(0, 1, 3, 2, white(0.25f)), in(0, -1, 1, 2, black(0.9f)), in(0, -7, 2, -2, white(0.3f)),
                     in(0, 0, 30, 20, black(0.55f)), in(0, 8, 10, 2, black(0.45f)), in(0, 18, 30, 4, black(0.5f)), out(0, 1, 1, 0, white(0.05f))});
    return make(x, y, w, h, 7, screenLight(), false, {in(0, 0, 16, 4, black(0.55f)), in(0, 6, 8, 0, black(0.45f)), out(0, 1, 1, 0, white(0.05f))});
}

Box screenGlass(float x, float y, float w, float h) {
    Box b = make(x, y, w, h, 8, Gradient::linear(168.0f, {{white(0.07f), 0.0f}, {white(0.0f), 0.36f}}), false, {});
    b.dots = {3.0f, 0.7f, white(0.028f)};
    return b;
}

Box meterWell(float x, float y, float w, float h) {
    return make(x, y, w, h, 8, hollow(Tokens::dark()), false, {in(0, 0, 4, 0, black(0.3f)), in(0, 1, 5, 0, black(0.15f)), out(0, 1, 1, 0, white(0.05f))});
}

Box controlWell(float x, float y, float w, float h, float radius, float u) {
    return make(x, y, w, h, radius, hollow(Tokens::dark()), false,
                {in(0, 0, 7 * u + 1, 0, black(0.3f)), in(0, 1, 10 * u + 1, 0, black(0.15f)), out(0, 1, 1, 0, white(0.05f))});
}

Box relief(float x, float y, float w, float h, float radius, const Tokens& t, float u) {
    return make(x, y, w, h, radius, upward(t.backStart, t.backStop), true,
                {out(0, -15 * u, 12 * u, -12 * u, t.highlight), in(0, -2, 3, -2, t.highlight), out(0, 18 * u, 26 * u, -8 * u, t.drop)});
}

Box cap(float x, float y, float d, const Tokens& t, float u) {
    return make(x, y, d, d, 0.5f * d, downward(t.backStart, t.backStop), true, {in(0, 1.5f, 1, -0.5f, t.highlight), out(0, 12 * u, 14 * u, 2 * u, t.capDrop)});
}

Box tile(float x, float y, float w, float h, TileState state) {
    switch (state) {
        case TileState::Hover:
            return make(x, y, w, h, 11, downward(hex(0x353B45), hex(0x1D2026)), true,
                        {in(0, 1, 0, 0, white(0.12f)), in(0, -2, 3, 0, black(0.35f)), out(0, 0, 0, 1, black(0.55f)), out(0, 8, 14, -3, black(0.7f))});
        case TileState::Selected:  // la touche choisie se lève de 2 px
            return make(x, y - 2, w, h, 11, downward(hex(0xEEF2F7), hex(0xA8AEB9)), true,
                        {in(0, 1, 0, 0, white(0.16f)), in(0, -2, 3, 0, black(0.3f)), out(0, 0, 0, 1, black(0.6f)), out(0, 10, 16, -4, black(0.75f))});
        case TileState::Bypassed:
            return make(x, y, w, h, 11, Gradient::solid(rgb255(37, 43, 53)), false, {out(0, 1, 1, 0, white(0.1f)), in(0, 2, 5, 0, black(0.4f))});
        case TileState::Normal:
        default:
            return make(x, y, w, h, 11, downward(hex(0x353B45), hex(0x1D2026)), true,
                        {in(0, 1, 0, 0, white(0.09f)), in(0, -2, 3, 0, black(0.35f)), out(0, 0, 0, 1, black(0.55f)), out(0, 6, 10, -3, black(0.65f))});
    }
}

Box key(float x, float y, float w, float h, const Tokens& t, KeyFace face, bool down) {
    Gradient g = downward(t.keyTop, t.keyBottom);
    if (face == KeyFace::Primary) g = downward(hex(0xF6F7F8), hex(0xC9CDD2));
    else if (face == KeyFace::Latched) g = downward(hex(0x48505C), hex(0x2A2F37));
    else if (face == KeyFace::Armed) g = downward(hex(0xE8585D), hex(0xB52B2E));
    return make(x, down ? y + 1 : y, w, h, 4, std::move(g), true, down ? t.keyDown : t.keyEdge);
}

Box groove(float x, float y, float w, float h) {
    return make(x, y, w, h, 9, Gradient::solid(hex(0x12121A)), false,
                {in(0, 0, 3, 0, black(0.35f)), in(0, 1, 4, 0, black(0.2f)), out(0, 1, 0, 0, white(0.15f)), in(0, 0, 10, 0, black(0.33f))});
}

Box segment(float x, float y, float w, float h, const Tokens& t) {
    return make(x, y, w, h, 6, downward(t.keyTop, t.keyBottom), true, {in(0, 1, 0, 0, white(0.15f)), out(0, 1, 2, 0, black(0.4f))});
}

Box led(float cx, float cy, float d, bool lit) {
    const float x = cx - 0.5f * d, y = cy - 0.5f * d;
    if (lit)
        return make(x, y, d, d, 0.5f * d, Gradient::circle(0.4f, 0.35f, {{hex(0xF2FFD6), 0.0f}, {rgb255(0, 255, 0), 0.7f}}), false,
                    {out(0, 0, 4, 0, rgb255(196, 255, 53, 0.9f)), out(0, 0, 9, 2, rgb255(196, 255, 53, 0.22f)), out(0, 0, 0, 1, black(0.8f)),
                     out(0, 1, 0, 0, white(0.06f)), in(0, 0, 1, 1, black(0.33f))});
    return make(x, y, d, d, 0.5f * d, Gradient::circle(0.4f, 0.35f, {{hex(0x5A616C), 0.0f}, {hex(0x2A2E35), 1.0f}}), false,
                {out(0, -1, 1, 0, black(1.0f)), out(0, 1, 2, 0, white(0.66f)), in(0, 1, 1, 0, black(0.6f)), out(0, 1, 0, 0, white(0.06f)),
                 in(0, 0, 1, 1, black(0.33f))});
}

Box lcd(float x, float y, float w, float h) {
    return make(x, y, w, h, 9, Gradient::solid(hex(0x023202)), false,
                {in(0, -2, 1, 0, black(0.7f)), in(0, -3, 1, 0, black(0.7f)), in(0, -6, 2, -2, white(0.2f)), in(0, 0, 18, 6, black(0.6f)),
                 in(0, 4, 4, 2, black(0.3f)), in(0, 10, 18, 3, black(1.0f)), out(0, 0, 0, 2, black(0.25f)), out(0, 1, 1, 0, white(0.33f))});
}

// --- Pièces des commandes ------------------------------------------------------------------------------------------

namespace {
/// Boîte carrée de côté `d` centrée en (cx, cy), ronde.
Box disc(float cx, float cy, float d, Gradient background, bool grain, std::vector<Shadow> shadows) {
    return make(cx - 0.5f * d, cy - 0.5f * d, d, d, 0.5f * d, std::move(background), grain, std::move(shadows));
}
Rgba withAlpha(Rgba c, float a) { return {c.r, c.g, c.b, a}; }
/// Halo d'un voyant allumé (--led-glow).
std::vector<Shadow> ledGlow() { return {out(0, 0, 4, 0, withAlpha(kLedStop, 0.9f)), out(0, 0, 9, 2, withAlpha(kLedStop, 0.22f))}; }
}  // namespace

Box knobBase(float cx, float cy, float s, const Tokens& t) {
    const float u = s / 350.0f;
    return disc(cx, cy, s, upward(t.backStart, t.backStop), true, {out(0, -15 * u, 12 * u, -12 * u, t.highlight), in(0, -3, 4, -2, t.highlight)});
}

Box knobWell(float cx, float cy, float s) {
    return disc(cx, cy, s * 0.8286f, hollow(Tokens::dark()), false,
                {in(0, 0, 7, 0, black(0.3f)), in(0, 2, 10, 0, black(0.15f)), out(0, 2, 1, 1, white(0.05f))});
}

Box knobBody(float cx, float cy, float s, const Tokens& t) {
    const float u = s / 350.0f;
    return disc(cx, cy, s * 0.64f, downward(t.backStart, t.backStop), true, {in(0, 3, 2, -1, t.highlight), out(0, 40 * u, 30 * u, 10 * u, t.bodyDrop)});
}

Box knobCap(float cx, float cy, float s, const Tokens& t) {
    const float u = s / 350.0f;
    return disc(cx, cy, s * 0.43f, upward(t.backStart, t.backStop), true, {out(0, -15 * u, 12 * u, -12 * u, t.highlight), in(0, -3, 4, -2, t.highlight)});
}

Box knobMarker(float cx, float cy, float s, bool bright, bool off) {
    const float u = s / 350.0f;
    const float w = std::max(3.0f, 4 * u), h = std::max(9.0f, 16 * u);
    const float top = cy - 0.288f * s;
    std::vector<Shadow> shadows = {out(0, 0, 0, 2, black(0.15f)), out(0, 0, 1, 3, white(0.05f))};
    if (!off) {
        if (bright) {
            shadows.push_back(out(0, 0, 10, 0, withAlpha(kLedStop, 0.9f)));
            shadows.push_back(out(0, 0, 15, 5, withAlpha(kLedStop, 0.2f)));
        } else {
            shadows.push_back(out(0, 0, 8, 0, withAlpha(kLedStop, 0.7f)));
            shadows.push_back(out(0, 0, 12, 3, withAlpha(kLedStop, 0.15f)));
        }
    }
    return make(cx - 0.5f * w, top, w, h, 4, off ? downward(kLedOffA, kLedOffB) : downward(kLedStart, kLedStop), false, std::move(shadows));
}

Box switchLight(float x, float y, float h) {
    const float u = h / 66.0f, w = 2.24f * h;
    const float left = x + 0.3f * h, top = y + 0.35f * h, width = w - 0.3f * h - 0.8f * h, height = h - 0.7f * h;
    return make(left, top, width, height, 0.5f * height, Gradient::linear(90.0f, {{kLedStart, 0.0f}, {kLedStop, 1.0f}}), false,
                {out(0, 0, 10 * u + 2, 0, withAlpha(kLedStop, 0.45f)), in(0, 1, 1.5f, 0, white(0.35f)), in(0, -1.5f, 3, 0, rgb255(0, 60, 0, 0.35f))});
}

Box powerRing(float x, float y, float d, float u, bool lit) {
    if (!lit) return controlWell(x, y, d, d, 0.5f * d, u);
    return make(x, y, d, d, 0.5f * d, hollow(Tokens::dark()), false,
                {in(0, 0, 0, 4 * u + 1, kLedStop), in(0, 0, 10 * u + 2, 5 * u, withAlpha(kLedStop, 0.5f)), out(0, 0, 24 * u + 3, 0, withAlpha(kLedStop, 0.3f))});
}

Box capPressed(float x, float y, float d, const Tokens& t) {
    return make(x, y, d, d, 0.5f * d, downward(t.backStart, t.backStop), true, {in(0, 1.5f, 1, -0.5f, t.highlight), out(0, 1, 2, 0, black(0.6f))});
}

Box sliderRail(float x, float y, float w, float h) {
    return make(x, y, w, h, 6, Gradient::solid(black(0.35f)), false, {in(0, 1, 3, 0, black(0.6f)), out(0, 1, 0, 0, white(0.04f))});
}

Box sliderLight(float x, float y, float w, float h, float u, bool vertical) {
    return make(x, y, w, h, 6, Gradient::linear(vertical ? 0.0f : 90.0f, {{kLedStart, 0.0f}, {kLedStop, 1.0f}}), false,
                {out(0, 0, 12 * u + 2, 0, withAlpha(kLedStop, 0.55f)), in(0, 1, 1, 0, white(0.35f))});
}

Box lamp(float cx, float cy, float d, bool lit, Rgba off) {
    if (lit) return disc(cx, cy, d, Gradient::solid(kLedStart), false, ledGlow());
    return disc(cx, cy, d, Gradient::solid(off), false, {});
}

Box noteKey(float x, float y, float w, float h, bool sharp) {
    Box b = sharp ? make(x, y, w, h, 3, downward(hex(0x3A404A), hex(0x1D2026)), true,
                         {in(0, 1, 0, 0, white(0.12f)), out(0, 0, 0, 1, black(0.5f)), out(0, 2, 3, -1, black(0.4f))})
                  : make(x, y, w, h, 3, downward(hex(0xF6F7F8), hex(0xD2D6DA)), true,
                         {in(0, 1, 0, 0, white(1.0f)), out(0, 0, 0, 1, black(0.18f)), out(0, 2, 3, -1, black(0.3f))});
    b.radiusBottom = 6;
    return b;
}

Box meterCell(float x, float y, float w, float h, Rgba c0, Rgba c1, Rgba mid, CellState state) {
    const Rgba base = hex(0x16181B);
    const auto mixed = [&](float k) { return Rgba{mid.r * k + base.r * (1 - k), mid.g * k + base.g * (1 - k), mid.b * k + base.b * (1 - k), 1.0f}; };
    switch (state) {
        case CellState::On:
            return make(x, y, w, h, 0.5f, Gradient::linear(90.0f, {{c0, 0.0f}, {c1, 1.0f}}), false,
                        {out(0, 0, 4, 0, withAlpha(mid, 0.6f)), in(0, 1, 1, 0, white(0.35f))});
        case CellState::Peak:
            return make(x, y, w, h, 0.5f, Gradient::solid(mixed(0.7f)), false, {out(0, 0, 4, 0, withAlpha(mid, 0.35f))});
        case CellState::Clipped:
            return make(x, y, w, h, 0.5f, Gradient::solid(rgb255(255, 32, 32)), false,
                        {out(0, 0, 4, 0, rgb255(255, 32, 32, 0.6f)), in(0, 1, 1, 0, white(0.35f))});
        case CellState::Off:
        default:
            return make(x, y, w, h, 0.5f, Gradient::solid(mixed(0.13f)), false, {in(0, 1, 0, 0, white(0.04f))});
    }
}

Box jack(float cx, float cy) {
    return disc(cx, cy, 14, Gradient::circle(0.5f, 0.4f, {{hex(0x2A2F36), 0.0f}, {hex(0x050607), 0.7f}}), false,
                {out(0, 0, 0, 2, hex(0x5D636C)), out(0, 0, 0, 3, hex(0x1A1D22)), out(0, 2, 3, 2, black(0.4f))});
}

Box jackLight(float cx, float cy, float level) {
    Box b = disc(cx, cy, 6, Gradient::solid(kLedStart), false, ledGlow());
    b.opacity = std::clamp(level, 0.0f, 1.0f);
    return b;
}

Box clipLamp(float cx, float cy, bool lit) {
    if (lit)
        return disc(cx, cy, 8, Gradient::circle(0.4f, 0.35f, {{hex(0xFFD0D1), 0.0f}, {kClip, 0.7f}}), false,
                    {out(0, 0, 5, 0, withAlpha(kClip, 0.9f)), out(0, 0, 10, 2, withAlpha(kClip, 0.3f))});
    return disc(cx, cy, 8, Gradient::circle(0.4f, 0.35f, {{hex(0x6A3A3A), 0.0f}, {hex(0x2A1718), 1.0f}}), false,
                {in(0, 1, 1, 0, black(0.6f)), out(0, 1, 0, 0, white(0.06f))});
}

Box tipBox(float x, float y, float w, float h) {
    return make(x, y, w, h, 7, Gradient::solid(hex(0x0D0F12)), false, {out(0, 0, 0, 1, white(0.08f)), out(0, 8, 24, 0, black(0.35f))});
}

Box focusRing(float x, float y, float w, float h, float radius, float offset, Rgba color) {
    const float grow = offset + 2.0f;
    return make(x - grow, y - grow, w + 2 * grow, h + 2 * grow, radius + grow, Gradient::solid({0, 0, 0, 0}), false, {in(0, 0, 0, 2, color)});
}

Box originRing(float cx, float cy, Rgba color) {
    return disc(cx, cy, 6, Gradient::solid({0, 0, 0, 0}), false, {in(0, 0, 0, 1.5f, color)});
}

Box field(float x, float y, float w, float h, Rgba background, Rgba border) {
    return make(x, y, w, h, 4, Gradient::solid(background), false, {in(0, 0, 0, 1, border)});
}

Box drawer(float x, float y, float w, float h) {
    return make(x, y, w, h, 12, downward(hex(0x2A2F37), hex(0x16191D)), true, {out(0, 0, 0, 1, black(0.6f)), out(16, 0, 40, 0, black(0.5f))});
}

Box tab(float x, float y, float w, float h) {
    return make(x, y, w, h, 6, downward(hex(0x48505C), hex(0x2A2F37)), false, {in(0, 1, 0, 0, white(0.14f)), out(0, 1, 2, 0, black(0.5f))});
}

Box inputWell(float x, float y, float w, float h, bool ring) {
    if (ring) return make(x, y, w, h, 7, Gradient::solid(hex(0x0D0F12)), false, {in(0, 1, 3, 0, black(0.8f)), out(0, 0, 0, 1, kLedStop)});
    return make(x, y, w, h, 7, Gradient::solid(hex(0x0D0F12)), false, {in(0, 1, 3, 0, black(0.8f)), out(0, 1, 0, 0, white(0.06f))});
}

Box listRow(float x, float y, float w, float h, bool current) {
    if (current) return make(x, y, w, h, 6, downward(hex(0x3A404A), hex(0x2A2F37)), false, {in(0, 1, 0, 0, white(0.08f)), out(0, 0, 0, 1, black(0.4f))});
    return make(x, y, w, h, 6, Gradient::solid(white(0.05f)), false, {});
}

Box toast(float x, float y, float w, float h) {
    return make(x, y, w, h, 8, downward(hex(0x2A2F37), hex(0x16191D)), false,
                {in(0, 1, 0, 0, white(0.08f)), out(0, 0, 0, 1, black(0.6f)), out(0, 8, 20, 0, black(0.4f))});
}

Box sheet(float x, float y, float w, float h) {
    return make(x, y, w, h, 12, downward(hex(0x2A2F37), hex(0x16191D)), true,
                {out(0, 0, 0, 1, black(0.6f)), in(0, 1, 0, 0, white(0.08f)), out(0, 20, 50, 0, black(0.5f))});
}

Box keyLabel(float x, float y, float w, float h) {
    return make(x, y, w, h, 4, downward(hex(0x3A404A), hex(0x22262C)), false,
                {in(0, 1, 0, 0, white(0.12f)), out(0, 0, 0, 1, black(0.5f)), out(0, 1, 0, 1, black(0.3f))});
}

}  // namespace kbve::viz::material
