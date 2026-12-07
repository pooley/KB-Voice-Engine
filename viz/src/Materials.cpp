#include "kbve/viz/Materials.h"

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
    t.cardTop = white(0.05f);
    t.cardBottom = white(0.015f);
    t.cardEdge = {in(0, 1, 0, 0, white(0.07f)), out(0, 0, 0, 1, black(0.45f)), out(0, 2, 6, 0, black(0.25f))};
    t.keyTop = hex(0x3A404A);
    t.keyBottom = hex(0x22262C);
    t.keyEdge = {in(0, 1, 0, 0, white(0.12f)), in(0, -1, 1, 0, black(0.25f)), out(0, 0, 0, 1, black(0.5f)), out(0, 3, 5, -1, black(0.5f))};
    t.keyDown = {in(0, 1, 3, 0, black(0.5f)), out(0, 0, 0, 1, black(0.5f))};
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
    t.isLight = true;
    return t;
}

Box frame(float w, float h) {
    return make(0, 0, w, h, 0, downward(hex(0x323843), hex(0x0F1114)), true, {in(0, 1, 1, 0, black(0.5f)), in(0, 2, 1, 0, white(0.33f))});
}

Box modulePanel(float x, float y, float w, float h, const Tokens& t) {
    return make(x, y, w, h, 14, Gradient::linear(180.0f, {{t.panelTop, 0.0f}, {t.panelBottom, 0.75f}}), true, t.panelEdge);
}

Box card(float x, float y, float w, float h, const Tokens& t) {
    return make(x, y, w, h, 11, downward(t.cardTop, t.cardBottom), false, t.cardEdge);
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

}  // namespace kbve::viz::material
