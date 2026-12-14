#include "kbve/viz/Sheet.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Draw.h"
#include "Kit.h"

namespace kbve::viz {

namespace m = material;
using namespace kit;

namespace {

// Mesures de la maquette : marges de la fiche (16 en haut, 20 de côté, 18 en bas), en-tête de 32 px suivi de 10, rangées
// de 32 px, notes de 11 px (interligne 1,45), titre des raccourcis 18 px au-dessus et 10 dessous, raccourcis de 20 px
// espacés de 8, touches de 18 px (6 px de marge, 22 px au moins, 4 px entre elles).
constexpr float kPadTop = 16.0f, kPadX = 20.0f, kPadBottom = 18.0f, kHead = 32.0f, kHeadGap = 10.0f, kRow = 32.0f;
constexpr float kNoteLine = 16.0f, kNoteGap = 6.0f, kRowGap = 14.0f, kHeadingGap = 18.0f, kHeadingHeight = 14.0f, kHeadingAfter = 10.0f;
constexpr float kLine = 20.0f, kLineGap = 8.0f, kKeyHeight = 18.0f, kKeyPad = 6.0f, kKeyMin = 22.0f, kKeyGap = 4.0f, kAltGap = 6.0f;
constexpr float kNoteAfterList = 14.0f, kCloseWidth = 34.0f, kSwitchHeight = 24.0f;

std::vector<std::string> split(const std::string& text, const std::string& separator) {
    std::vector<std::string> parts;
    std::size_t from = 0;
    while (true) {
        const std::size_t at = text.find(separator, from);
        parts.push_back(text.substr(from, at == std::string::npos ? std::string::npos : at - from));
        if (at == std::string::npos) break;
        from = at + separator.size();
    }
    return parts;
}

}  // namespace

void SettingsSheet::setContent(Content content) {
    content_ = std::move(content);
    ++version_;
    touch();
}

SettingsSheet::Places SettingsSheet::layout(Canvas& c, float width, float height, float themeWidth) {
    window_ = {0.0f, 0.0f, width, height};
    frame = window_;
    const float w = std::min(kMaxWidth, width - 40.0f), inner = w - 2.0f * kPadX;
    themeNote_ = draw::wrap(c, content_.themeNote, inner, TextStyle::Label, 4);
    tipsNote_ = draw::wrap(c, content_.tipsNote, inner, TextStyle::Label, 5);
    shortcutsNote_ = draw::wrap(c, content_.shortcutsNote, inner, TextStyle::Label, 6);

    // Hauteurs depuis le haut de la fiche.
    float y = kPadTop;
    titleY_ = y + 0.5f * kHead;
    y += kHead + kHeadGap;
    const float themeTop = y;
    themeY_ = y + 0.5f * kRow;
    y += kRow + kNoteGap;
    themeNoteY_ = y;
    y += static_cast<float>(themeNote_.size()) * kNoteLine + kRowGap;
    tipsY_ = y + 0.5f * kRow;
    y += kRow + kNoteGap;
    tipsNoteY_ = y;
    y += static_cast<float>(tipsNote_.size()) * kNoteLine + kHeadingGap;
    headingY_ = y + 0.5f * kHeadingHeight;
    y += kHeadingHeight + kHeadingAfter;
    lines_.clear();
    for (const Shortcut& s : content_.shortcuts) {
        Line line;
        line.what = s.what;
        line.y = y + 0.5f * kLine;
        const std::vector<std::string> variants = split(s.keys, " \xC2\xB7 ");
        for (std::size_t v = 0; v < variants.size(); ++v) {
            if (v > 0) line.keys.push_back({"\xC2\xB7", {}, false});
            for (std::string token : split(variants[v], " ")) {
                if (token.empty()) continue;
                std::replace(token.begin(), token.end(), '_', ' ');
                line.keys.push_back({token, {}, token != "+"});
            }
        }
        lines_.push_back(std::move(line));
        y += kLine + kLineGap;
    }
    if (!lines_.empty()) y -= kLineGap;
    y += kNoteAfterList;
    noteY_ = y;
    y += static_cast<float>(shortcutsNote_.size()) * kNoteLine + kPadBottom;

    // La fiche, centrée (12 px du haut au moins), puis tout en coordonnées de la fenêtre.
    const float h = y, px = std::round(0.5f * (width - w)), py = std::round(std::max(12.0f, 0.5f * (height - h)));
    panel_ = {px, py, w, h};
    titleY_ += py;
    themeY_ += py;
    themeNoteY_ += py;
    tipsY_ += py;
    tipsNoteY_ += py;
    headingY_ += py;
    noteY_ += py;
    const float right = px + w - kPadX;
    for (Line& line : lines_) {
        line.y += py;
        // Les touches, calées à droite : largeur de chacune, puis placées de gauche à droite.
        float total = 0.0f;
        for (std::size_t i = 0; i < line.keys.size(); ++i) {
            Key& k = line.keys[i];
            const float tw = c.textWidth(k.text.c_str(), TextStyle::Strong);
            k.box.w = k.boxed ? std::max(kKeyMin, std::ceil(tw) + 2.0f * kKeyPad) : std::ceil(tw);
            k.box.h = kKeyHeight;
            if (i > 0) total += k.boxed && line.keys[i - 1].boxed ? kKeyGap : kAltGap;
            total += k.box.w;
        }
        float x = right - total;
        for (std::size_t i = 0; i < line.keys.size(); ++i) {
            Key& k = line.keys[i];
            if (i > 0) x += k.boxed && line.keys[i - 1].boxed ? kKeyGap : kAltGap;
            k.box.x = x;
            k.box.y = std::round(line.y - 0.5f * kKeyHeight);
            x += k.box.w;
        }
    }

    Places places;
    places.panel = panel_;
    places.close = {right - kCloseWidth, py + kPadTop, kCloseWidth, kHead};
    places.theme = {right - themeWidth, py + themeTop, themeWidth, kRow};
    const float switchWidth = 2.24f * kSwitchHeight;
    places.tips = {right - switchWidth, tipsY_ - 0.5f * kSwitchHeight, switchWidth, kSwitchHeight};
    return places;
}

void SettingsSheet::pointer(const PointerEvent& e) {
    if (e.action == PointerAction::Down && catching && !panel_.contains(e.at) && onDismiss) onDismiss();
}

void SettingsSheet::draw(Canvas& c, float scale) {
    // Le voile : la fenêtre assombrie (#050608 à 50 %).
    c.fillRect(window_.x, window_.y, window_.w, window_.h, {5, 6, 8, 128});

    // La fiche et ses touches dessinées, peintes ensemble ; l'ombre déborde de 60 px en bas, 40 en haut et de côté.
    const Rect& p = panel_;
    if (art_.prepare({p.x - 40.0f, p.y - 40.0f, p.w + 80.0f, p.h + 110.0f}, scale,
                     keyOf("%.2f %.2f %u", static_cast<double>(p.w), static_cast<double>(p.h), version_))) {
        const Point o = art_.origin();
        Painter painter(art_.image(), scale, &m::grain());
        painter.box(m::sheet(p.x - o.x, p.y - o.y, p.w, p.h));
        for (const Line& line : lines_)
            for (const Key& k : line.keys)
                if (k.boxed) painter.box(m::keyLabel(k.box.x - o.x, k.box.y - o.y, k.box.w, k.box.h));
    }
    art_.draw(c);

    const float left = p.x + kPadX;
    c.text(left, titleY_, content_.title.c_str(), ink(m::kChromeText), Align::Left, TextStyle::Title);
    c.text(left, themeY_, content_.theme.c_str(), ink(m::kChromeText2), Align::Left, TextStyle::Item);
    c.text(left, tipsY_, content_.tips.c_str(), ink(m::kChromeText2), Align::Left, TextStyle::Item);
    const auto note = [&](const std::vector<std::string>& lines, float top) {
        float y = top + 0.5f * kNoteLine;
        for (const std::string& line : lines) {
            c.text(left, y, line.c_str(), ink(m::kChromeText3), Align::Left, TextStyle::Label);
            y += kNoteLine;
        }
    };
    note(themeNote_, themeNoteY_);
    note(tipsNote_, tipsNoteY_);
    spacedText(c, left, headingY_, content_.shortcutsTitle, ink(m::kChromeText3), TextStyle::Caps, 1.0f);
    for (const Line& line : lines_) {
        const float keysLeft = line.keys.empty() ? p.x + p.w - kPadX : line.keys.front().box.x;
        const std::string what = draw::truncate(c, line.what, keysLeft - 16.0f - left, TextStyle::Item);
        c.text(left, line.y, what.c_str(), ink(m::kChromeText2), Align::Left, TextStyle::Item);
        for (const Key& k : line.keys)
            c.text(k.box.x + 0.5f * k.box.w, k.box.y + 0.5f * k.box.h, k.text.c_str(), ink(k.boxed ? m::kChromeText : m::kChromeText3), Align::Center,
                   TextStyle::Strong);
    }
    note(shortcutsNote_, noteY_);
}

}  // namespace kbve::viz
