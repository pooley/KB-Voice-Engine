#include "kbve/viz/Chrome.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "Draw.h"
#include "Kit.h"

namespace kbve::viz {

namespace m = material;
using m::Tokens;

using namespace kit;

namespace {

Shadow outer(float dx, float dy, float blur, float spread, Rgba color) { return {dx, dy, blur, spread, color, false}; }
Shadow inner(float dx, float dy, float blur, float spread, Rgba color) { return {dx, dy, blur, spread, color, true}; }

Box plainBox(float x, float y, float w, float h, float radius, Rgba color, std::vector<Shadow> shadows = {}) {
    Box b;
    b.x = x;
    b.y = y;
    b.w = w;
    b.h = h;
    b.radius = radius;
    b.background = Gradient::solid(color);
    b.shadows = std::move(shadows);
    return b;
}

/// Losange (le signe des retouches) : un carré de côté `side` tourné de 45°, centré en (cx, cy).
void diamond(Canvas& c, float cx, float cy, float side, Color color) {
    const float r = side * 0.7071f;
    const Point points[] = {{cx, cy - r}, {cx + r, cy}, {cx, cy + r}, {cx - r, cy}};
    c.fillPolygon(points, 4, color);
}

// L'afficheur : le vert de l'écran de KlubBot (hsl(108, 100 %, 50 %)) et sa version éteinte (hsl(108, 70 %, 34 %)).
constexpr Rgba kLcd{51.0f / 255.0f, 1.0f, 0.0f, 1.0f};
constexpr Rgba kLcdDim{50.0f / 255.0f, 147.0f / 255.0f, 26.0f / 255.0f, 1.0f};

/// Texte allumé de l'afficheur : son halo (drop-shadow de la maquette) approché par des copies translucides autour du
/// tracé, puis le texte lui-même.
void litText(Canvas& c, float x, float y, const std::string& text, Align align, TextStyle style) {
    const Color halo = ink(kLcd, 0.16f);
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
            if (dx != 0 || dy != 0) c.text(x + static_cast<float>(dx), y + static_cast<float>(dy), text.c_str(), halo, align, style);
    c.text(x, y, text.c_str(), ink(kLcd), align, style);
}

}  // namespace

// --- Touche ----------------------------------------------------------------------------------------------------------

Keycap::Keycap(Kind kind) : kind_(kind) {}

void Keycap::setIcon(const Icon* icon) {
    if (icon == icon_) return;
    icon_ = icon;
    touch();
}
void Keycap::setText(std::string text) {
    if (text == text_) return;
    text_ = std::move(text);
    touch();
}
void Keycap::setEnabled(bool enabled) {
    if (enabled == enabled_) return;
    enabled_ = enabled;
    touch();
}
void Keycap::setLatched(bool latched) {
    if (latched == latched_) return;
    latched_ = latched;
    touch();
}
void Keycap::setFace(Face face) {
    if (face == face_) return;
    face_ = face;
    touch();
}
void Keycap::setArmed(bool armed) {
    if (armed == armed_) return;
    armed_ = armed;
    touch();
}

float Keycap::preferredWidth(Canvas& c) const {
    switch (kind_) {
        case Kind::Icon: return 34.0f;
        case Kind::Letter: return std::max(32.0f, std::ceil(c.textWidth(text_.c_str(), TextStyle::Value)) + 18.0f);
        case Kind::Button:
        default: return std::ceil(c.textWidth(text_.c_str(), TextStyle::Value)) + 24.0f;
    }
}

void Keycap::press() {
    if (enabled_ && onPress) onPress();
}

void Keycap::pointer(const PointerEvent& e) {
    if (e.action == PointerAction::Down || e.action == PointerAction::Cancel) touch();
    if (e.action == PointerAction::Up) {
        touch();
        if (frame.contains(e.at)) press();
    }
}

bool Keycap::key(const KeyEvent& e) {
    if (!enabled_ || !focusVisible() || (e.key != Key::Space && e.key != Key::Enter)) return false;
    press();
    return true;
}

void Keycap::draw(Canvas& c, float scale) {
    const Tokens& t = tokens();
    const bool lightPanel = light();
    const bool pressed = enabled_ && held() && frame.contains(pointerAt());
    const bool hover = enabled_ && hovered();
    const float x = frame.x, y = frame.y, w = frame.w, h = frame.h, down = pressed ? 1.0f : 0.0f;

    // Encre : celle des touches (lettres plus discrètes), plus vive au survol ou tenue, pâle quand la touche est grisée ;
    // sombre sur la face claire d'un bouton principal, rouge sur un bouton de danger, blanche s'il est armé.
    Rgba color = lightPanel ? hexColor(0x14171B) : (kind_ == Kind::Letter && !latched_ ? hexColor(0xA9B0BA) : hexColor(0xE6E9EE));
    if (hover) color = lightPanel ? Rgba{0, 0, 0, 1} : Rgba{1, 1, 1, 1};
    if (face_ == Face::Primary) color = hover ? Rgba{0, 0, 0, 1} : hexColor(0x14171B);
    if (face_ == Face::Danger) color = armed_ ? Rgba{1, 1, 1, 1} : (hover ? hexColor(0xFFB3B5) : hexColor(0xFF8A8E));
    if (!enabled_) color = face_ == Face::Danger ? hexColor(0xFF8A8E, 0.35f) : (lightPanel ? hexColor(0xA9AFB6) : hexColor(0xA9B0BA, 0.35f));
    m::KeyFace look = latched_ ? m::KeyFace::Latched : m::KeyFace::Normal;
    if (face_ == Face::Primary) look = m::KeyFace::Primary;
    if (face_ == Face::Danger && armed_) look = m::KeyFace::Armed;

    const std::string key = keyOf("%d %d %d%d%d%d%d%d %.2f %.2f %p %.3f %.3f %.3f %.3f", static_cast<int>(kind_), static_cast<int>(look), enabled_ ? 1 : 0, latched_ ? 1 : 0,
                                  pressed ? 1 : 0, focusVisible() ? 1 : 0, lightPanel ? 1 : 0, hover ? 1 : 0, static_cast<double>(w),
                                  static_cast<double>(h), static_cast<const void*>(icon_), static_cast<double>(color.r),
                                  static_cast<double>(color.g), static_cast<double>(color.b), static_cast<double>(color.a));
    if (art_.prepare({x - 10, y - 10, w + 20, h + 22}, scale, key)) {
        const Point o = art_.origin();
        const float bx = x - o.x, by = y - o.y;
        Painter p(art_.image(), scale, &m::grain());
        if (enabled_) {
            p.box(m::key(bx, by, w, h, t, look, pressed));
        } else {
            p.box(plainBox(bx, by, w, h, 4.0f, {0, 0, 0, 0}, {inner(0, 0, 0, 1, lightPanel ? Rgba{0, 0, 0, 0.1f} : Rgba{1, 1, 1, 0.07f})}));
        }
        if (latched_) p.box(m::led(bx + w - 6.0f, by + 6.0f + down, 4.0f, true));
        if (kind_ == Kind::Icon && icon_ != nullptr) paintIcon(p, *icon_, bx + 0.5f * (w - 16.0f), by + 0.5f * (h - 16.0f) + down, 16.0f, color);
        if (focusVisible()) p.box(m::focusRing(bx, by, w, h, 4.0f, 2.0f, t.focus));
    }
    art_.draw(c);
    if (kind_ != Kind::Icon && !text_.empty())
        c.text(x + 0.5f * w, y + 0.5f * h + down, text_.c_str(), ink(color), Align::Center, TextStyle::Value);
}

// --- Afficheur du preset ---------------------------------------------------------------------------------------------

void Display::setFamily(std::string family) {
    if (family == family_) return;
    family_ = std::move(family);
    touch();
}
void Display::setName(std::string name) {
    if (name == name_) return;
    name_ = std::move(name);
    touch();
}
void Display::setRetouches(int count) {
    if (count == retouches_) return;
    retouches_ = count;
    touch();
}
void Display::setNarrow(bool narrow) {
    if (narrow == narrow_) return;
    narrow_ = narrow;
    touch();
}

void Display::draw(Canvas& c, float scale) {
    const float x = frame.x, y = frame.y, w = frame.w, h = frame.h, cy = y + 0.5f * h;
    const float pad = narrow_ ? 10.0f : 16.0f;

    // Contenu centré : famille, 12 px, nom, 10 px, losange et nombre (8 px, 6 px, chiffres). La place du nombre est
    // gardée même sans retouche.
    constexpr float kFamilySpacing = 1.6f;  // 0,16 em
    const TextStyle nameStyle = narrow_ ? TextStyle::DisplayNarrow : TextStyle::Display;
    const TextStyle countStyle = narrow_ ? TextStyle::DisplayCountNarrow : TextStyle::DisplayCount;
    const std::string count = std::to_string(retouches_);
    const float countW = c.textWidth(count.c_str(), countStyle);
    const float modsW = 8.0f + 6.0f + countW;
    const bool family = !narrow_ && !family_.empty();
    const float familyW = family ? spacedWidth(c, family_, TextStyle::DisplayLabel, kFamilySpacing) : 0.0f;
    const float room = w - 2 * pad - (family ? familyW + 12.0f : 0.0f) - 10.0f - modsW;
    const std::string name = draw::truncate(c, name_, std::max(0.0f, room), nameStyle);
    const float nameW = c.textWidth(name.c_str(), nameStyle);
    const float total = (family ? familyW + 12.0f : 0.0f) + nameW + 10.0f + modsW;
    float at = std::round(x + 0.5f * (w - total));

    // La dalle, et un halo très doux sous le nom (la lumière des points se diffuse dans la dalle).
    const float nameX = at + (family ? familyW + 12.0f : 0.0f);
    if (art_.prepare({x - 6, y - 6, w + 12, h + 12}, scale, keyOf("%.2f %.2f %.1f %.1f", static_cast<double>(w), static_cast<double>(h),
                                                                    static_cast<double>(nameX - x), static_cast<double>(nameW)))) {
        const Point o = art_.origin();
        Painter p(art_.image(), scale);
        p.box(m::lcd(x - o.x, y - o.y, w, h));
        if (nameW > 0.0f)
            p.box(plainBox(nameX - o.x - 2.0f, cy - o.y - 7.0f, nameW + 4.0f, 14.0f, 7.0f, withAlpha(kLcd, 0.05f),
                           {outer(0, 0, 14, 2, withAlpha(kLcd, 0.10f))}));
    }
    art_.draw(c);

    c.clip(x + 3.0f, y + 3.0f, w - 6.0f, h - 6.0f);
    if (family) {
        spacedText(c, at, cy + 2.0f, family_, ink(kLcdDim), TextStyle::DisplayLabel, kFamilySpacing);
        at += familyW + 12.0f;
    }
    litText(c, at, cy, name, Align::Left, nameStyle);
    at += nameW + 10.0f;
    if (retouches_ > 0) {
        const Color halo = ink(kLcd, 0.3f);
        diamond(c, at + 4.0f, cy, 9.5f, halo);
        diamond(c, at + 4.0f, cy, 8.0f, ink(kLcd));
        litText(c, at + 14.0f, cy, count, Align::Left, countStyle);
    }
    c.resetClip();
}

// --- Module de la chaîne ---------------------------------------------------------------------------------------------

namespace {
struct TileMetrics {
    float minW, minH, padTop, padX, padBottom;
    bool name;
    TextStyle style;
};
TileMetrics metricsOf(Tile::Size size) {
    switch (size) {
        case Tile::Size::Compact: return {60.0f, 62.0f, 20.0f, 6.0f, 7.0f, true, TextStyle::Caps};
        case Tile::Size::IconOnly: return {46.0f, 46.0f, 12.0f, 6.0f, 8.0f, false, TextStyle::TileName};
        case Tile::Size::Normal:
        default: return {68.0f, 68.0f, 22.0f, 8.0f, 8.0f, true, TextStyle::TileName};
    }
}
constexpr float kTileIcon = 22.0f, kTileGap = 6.0f;
float nameHeight(TextStyle style) { return style == TextStyle::Caps ? 10.0f : 10.5f; }
}  // namespace

void Tile::setIcon(const Icon* icon) {
    if (icon == icon_) return;
    icon_ = icon;
    touch();
}
void Tile::setName(std::string name) {
    if (name == name_) return;
    name_ = std::move(name);
    touch();
}
void Tile::setSelected(bool selected) {
    if (selected == selected_) return;
    selected_ = selected;
    touch();
}
void Tile::setOn(bool on) {
    if (on == on_) return;
    on_ = on;
    touch();
}
void Tile::setRetouches(int count) {
    if (count == retouches_) return;
    retouches_ = count;
    touch();
}
void Tile::setSize(Size size) {
    if (size == size_) return;
    size_ = size;
    touch();
}

float Tile::preferredWidth(Canvas& c) const {
    const TileMetrics mt = metricsOf(size_);
    if (!mt.name) return mt.minW;
    return std::max(mt.minW, std::ceil(c.textWidth(name_.c_str(), mt.style)) + 2 * mt.padX);
}

float Tile::preferredHeight() const {
    const TileMetrics mt = metricsOf(size_);
    const float content = kTileIcon + (mt.name ? kTileGap + nameHeight(mt.style) : 0.0f);
    return std::max(mt.minH, mt.padTop + content + mt.padBottom);
}

Rect Tile::ledBox() const { return {frame.x + frame.w - 24.0f, frame.y + 2.0f + lift(), 22.0f, 22.0f}; }

int Tile::part(Point p) const { return ledBox().contains(p) ? 2 : 1; }

void Tile::pointer(const PointerEvent& e) {
    if (e.action == PointerAction::Down) {
        downOnLed_ = ledBox().contains(e.at);
        touch();
    } else if (e.action == PointerAction::Cancel) {
        touch();
    } else if (e.action == PointerAction::Up) {
        touch();
        if (!frame.contains(e.at)) return;
        if (downOnLed_) {
            if (ledBox().contains(e.at) && onPower) onPower();
        } else if (onSelect) {
            onSelect();
        }
    }
}

bool Tile::key(const KeyEvent& e) {
    switch (e.key) {
        case Key::Left:
            if (onStep) onStep(-1);
            return true;
        case Key::Right:
            if (onStep) onStep(1);
            return true;
        case Key::Space:
        case Key::Enter:
            if (!focusVisible()) return false;
            if (onSelect) onSelect();
            return true;
        default: return false;
    }
}

TipRequest Tile::tipAt(Point p) const {
    if (ledBox().contains(p)) return {on_ ? powerOnTip : powerOffTip, ledBox(), false};
    return {tip_, frame, false};
}

void Tile::draw(Canvas& c, float scale) {
    const TileMetrics mt = metricsOf(size_);
    const float x = frame.x, w = frame.w, h = frame.h, y = frame.y + lift();
    const bool hover = hovered() && !selected_ && on_;
    const bool pressedLed = held() && downOnLed_ && ledBox().contains(pointerAt());

    // Encres : nom et icône, selon l'état (choisi : sombres sur la face claire ; coupé : éteintes).
    Rgba nameInk = hexColor(0xA9B0BA), iconInk = hexColor(0xC3C9D1);
    if (selected_ && on_) {
        nameInk = hexColor(0x0F1114);
        iconInk = {0, 0, 0, 1};
    }
    if (!on_) {
        nameInk = hexColor(0x8A919C);
        iconInk = hexColor(0x737A85);
    }

    // Losange des retouches et leur nombre : une pastille claire au-dessus de la touche (dans son coin, si elle est
    // choisie).
    const std::string count = std::to_string(retouches_);
    const float countW = retouches_ > 0 ? c.textWidth(count.c_str(), TextStyle::Caps) : 0.0f;
    const float badgeW = 14.0f + 5.0f + 3.0f + countW, badgeH = 14.0f;
    float badgeX = x + 0.5f * (w - badgeW), badgeY = y - 5.0f;
    if (selected_) {
        badgeX = x + 4.0f;
        badgeY = y + 6.0f;
    } else if (size_ == Size::IconOnly) {
        badgeY = y - 9.0f;
    }

    const float iconX = x + 0.5f * (w - kTileIcon);
    const float nameH = mt.name ? kTileGap + nameHeight(mt.style) : 0.0f;
    const float iconY = y + h - mt.padBottom - nameH - kTileIcon;
    const std::string key = keyOf("%d %d%d%d%d%d %.2f %.2f %p %.2f %d", static_cast<int>(size_), selected_ ? 1 : 0, on_ ? 1 : 0,
                                  hover ? 1 : 0, focusVisible() ? 1 : 0, pressedLed ? 1 : 0, static_cast<double>(w), static_cast<double>(h),
                                  static_cast<const void*>(icon_), static_cast<double>(badgeW), retouches_ > 0 ? 1 : 0);
    if (art_.prepare({x - 16, frame.y - 16, w + 32, h + 34}, scale, key)) {
        const Point o = art_.origin();
        const float bx = x - o.x, by = frame.y - o.y, ly = y - o.y;
        Painter p(art_.image(), scale, &m::grain());
        if (!on_ && selected_) {
            p.box(plainBox(bx, ly, w, h, 11.0f, rgb255(37, 43, 53), {inner(0, 0, 0, 1, {1, 1, 1, 0.1f})}));
            p.box(m::focusRing(bx, ly, w, h, 11.0f, 2.0f, {1, 1, 1, 1}));
        } else {
            const m::TileState state = !on_ ? m::TileState::Bypassed
                                            : selected_ ? m::TileState::Selected
                                                        : hover ? m::TileState::Hover
                                                                : m::TileState::Normal;
            p.box(m::tile(bx, by, w, h, state));  // la matière choisie se lève d'elle-même
        }
        const Rect led = ledBox();
        p.box(m::led(led.x - o.x + 11.0f, led.y - o.y + 11.0f + (pressedLed ? 0.5f : 0.0f), 7.0f, on_));
        if (icon_ != nullptr) paintIcon(p, *icon_, iconX - o.x, iconY - o.y, kTileIcon, iconInk);
        if (retouches_ > 0) p.box(plainBox(badgeX - o.x, badgeY - o.y, badgeW, badgeH, 7.0f, hexColor(0xE6E9EE)));
        if (focusVisible()) p.box(m::focusRing(bx, ly, w, h, 11.0f, 3.0f, {1, 1, 1, 1}));
    }
    art_.draw(c);
    if (mt.name) c.text(x + 0.5f * w, y + h - mt.padBottom - 0.5f * nameHeight(mt.style), name_.c_str(), ink(nameInk), Align::Center, mt.style);
    if (retouches_ > 0) {
        const Color dark = ink(hexColor(0x0F1114));
        diamond(c, badgeX + 7.0f + 2.5f, badgeY + 0.5f * badgeH, 5.0f, dark);
        c.text(badgeX + 7.0f + 5.0f + 3.0f, badgeY + 0.5f * badgeH, count.c_str(), dark, Align::Left, TextStyle::Caps);
    }
}

// --- Barre de défilement ---------------------------------------------------------------------------------------------

void ScrollBar::setRange(float content, float view, float offset) {
    const float maxOffset = content > view ? content - view : 0.0f;
    offset = std::clamp(offset, 0.0f, maxOffset);
    if (content == content_ && view == view_ && offset == offset_) return;
    content_ = content;
    view_ = view;
    offset_ = offset;
    touch();
}

Rect ScrollBar::thumb() const {
    if (content_ <= view_ || content_ <= 0.0f) return {frame.x, frame.y, kWidth, frame.h};
    const float h = std::max(24.0f, frame.h * view_ / content_);
    const float travel = frame.h - h;
    return {frame.x, frame.y + travel * offset_ / maxOffset(), kWidth, h};
}

bool ScrollBar::hit(Point p) const { return Rect{frame.x - 3.0f, frame.y, kWidth + 6.0f, frame.h}.contains(p); }

void ScrollBar::scrollTo(float offset) {
    offset = std::clamp(offset, 0.0f, maxOffset());
    if (offset == offset_) return;
    offset_ = offset;
    touch();
    if (onScroll) onScroll(offset);
}

void ScrollBar::pointer(const PointerEvent& e) {
    const Rect t = thumb();
    if (e.action == PointerAction::Down) {
        if (e.at.y >= t.y && e.at.y < t.y + t.h) {
            dragging_ = true;
            grabY_ = e.at.y;
            grabOffset_ = offset_;
        } else {
            scrollTo(offset_ + (e.at.y < t.y ? -1.0f : 1.0f) * 0.9f * view_);  // une page
        }
        touch();
    } else if (e.action == PointerAction::Move && dragging_) {
        const float travel = frame.h - t.h;
        if (travel > 0.0f) scrollTo(grabOffset_ + (e.at.y - grabY_) * maxOffset() / travel);
    } else if (e.action == PointerAction::Up || e.action == PointerAction::Cancel) {
        dragging_ = false;
        touch();
    }
}

bool ScrollBar::wheel(const WheelEvent& e) {
    if (maxOffset() <= 0.0f) return false;
    scrollTo(offset_ - 48.0f * e.steps);
    return true;
}

void ScrollBar::draw(Canvas& c, float /*scale*/) {
    if (maxOffset() <= 0.0f) return;
    const Rect t = thumb();
    // Un trait plein aux bouts arrondis (rayon 3) : deux disques et un rectangle, dessinés par l'hôte.
    const Color color = light() ? Color{0, 0, 0, 255} : Color{255, 255, 255, 255};
    const float r = 0.5f * kWidth;
    c.dot({t.x + r, t.y + r}, r, color);
    c.dot({t.x + r, t.y + t.h - r}, r, color);
    c.fillRect(t.x, t.y + r, kWidth, t.h - 2 * r, color);
}

}  // namespace kbve::viz
