#include "kbve/viz/Library.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Draw.h"
#include "Kit.h"

namespace kbve::viz {

namespace m = material;
using m::Tokens;

using namespace kit;

// --- Champ de saisie ---------------------------------------------------------------------------------------------------

InputField::InputField(Kind kind) : kind_(kind) {}

void InputField::setText(std::string text) {
    if (text == text_) return;
    text_ = std::move(text);
    touch();
}

void InputField::setPlaceholder(std::string text) {
    if (text == placeholder_) return;
    placeholder_ = std::move(text);
    touch();
}

bool InputField::editing() const { return surface() != nullptr && surface()->editing(*this); }

void InputField::open() {
    Surface* s = surface();
    if (s == nullptr || !visible()) return;
    EditOptions o;
    o.plain = true;
    o.padLeft = padLeft();
    o.padRight = padRight();
    o.style = TextStyle::Item;
    o.change = [this](const std::string& t) {
        text_ = t;
        touch();
        if (onChange) onChange(t);
    };
    o.enter = [this](const std::string& t) {
        if (onEnter) onEnter(t);
    };
    o.cancel = [this] {
        if (onCancel) onCancel();
    };
    o.box = [this] { return frame; };
    s->focus(*this, s->showsFocus());
    s->edit(*this, frame, text_, [this](const std::string& t) { setText(t); }, std::move(o));
}

void InputField::pointer(const PointerEvent& e) {
    if (e.action == PointerAction::Up && frame.contains(e.at)) open();
}

bool InputField::key(const KeyEvent& e) {
    if (e.key != Key::Enter && e.key != Key::Space) return false;
    open();
    return true;
}

void InputField::draw(Canvas& c, float scale) {
    const float x = frame.x, y = frame.y, w = frame.w, h = frame.h;
    // La recherche montre le focus (contour de 2 px à 1 px du champ) pendant la saisie comme au clavier ; le nom a son
    // filet vert.
    const bool ring = kind_ == Kind::Search && (editing() || focusVisible());
    const std::string key = keyOf("%d %d %.2f %.2f", static_cast<int>(kind_), ring ? 1 : 0, static_cast<double>(w), static_cast<double>(h));
    if (art_.prepare({x - 6, y - 6, w + 12, h + 12}, scale, key)) {
        const Point o = art_.origin();
        const float bx = x - o.x, by = y - o.y;
        Painter p(art_.image(), scale);
        p.box(m::inputWell(bx, by, w, h, kind_ == Kind::Name));
        if (kind_ == Kind::Search) {
            // La loupe de la maquette : 14 px (repère 24), cercle de rayon 7 en (11, 11), manche de (20, 20) à (16,5 ; 16,5).
            const float u = 14.0f / 24.0f, ix = bx + 9.0f, iy = by + 0.5f * h - 7.0f, stroke = 2.2f * u;
            std::vector<Point> circle;
            for (int k = 0; k <= 48; ++k) {
                const float a = 2.0f * kPi * static_cast<float>(k) / 48.0f;
                circle.push_back({ix + u * (11.0f + 7.0f * std::cos(a)), iy + u * (11.0f + 7.0f * std::sin(a))});
            }
            const Rgba grey = hexColor(0x6E7581);
            p.stroke(circle, stroke, grey);
            p.stroke({{ix + u * 20.0f, iy + u * 20.0f}, {ix + u * 16.5f, iy + u * 16.5f}}, stroke, grey);
        }
        if (ring) p.box(m::focusRing(bx, by, w, h, 7.0f, 1.0f, tokens().focus));
    }
    art_.draw(c);
    if (editing()) return;  // la saisie ouverte se dessine par-dessus (Surface)
    const float room = w - padLeft() - padRight();
    const bool empty = text_.empty();
    const std::string shown = draw::truncate(c, empty ? placeholder_ : text_, room, TextStyle::Item);
    c.text(x + padLeft(), y + 0.5f * h, shown.c_str(), ink(empty ? m::kChromeText3 : m::kChromeText), Align::Left, TextStyle::Item);
}

// --- Liste des presets -------------------------------------------------------------------------------------------------

void PresetList::setRows(std::vector<Row> rows) {
    if (rows == rows_) return;
    // Le curseur du clavier suit son preset, pas sa ligne : la recherche change la forme de la liste.
    const bool held = cursor_ >= 0 && cursor_ < static_cast<int>(rows_.size()) && !rows_[static_cast<std::size_t>(cursor_)].heading;
    const int id = held ? rows_[static_cast<std::size_t>(cursor_)].id : 0;
    rows_ = std::move(rows);
    cursor_ = -1;
    for (std::size_t i = 0; held && i < rows_.size() && cursor_ < 0; ++i)
        if (!rows_[i].heading && rows_[i].id == id) cursor_ = static_cast<int>(i);
    pressed_ = -1;
    offset_ = std::clamp(offset_, 0.0f, maxOffset());
    touch();
}

void PresetList::setEmptyText(std::string text) {
    if (text == empty_) return;
    empty_ = std::move(text);
    touch();
}

float PresetList::contentHeight() const { return static_cast<float>(rows_.size()) * kRowHeight + kPadBottom; }
float PresetList::maxOffset() const { return std::max(0.0f, contentHeight() - frame.h); }

void PresetList::setOffset(float offset) {
    offset = std::clamp(offset, 0.0f, maxOffset());
    if (offset == offset_) return;
    offset_ = offset;
    touch();
}

void PresetList::setGutter(float gutter) {
    if (gutter == gutter_) return;
    gutter_ = gutter;
    touch();
}

void PresetList::scrollTo(float offset) {
    offset = std::clamp(offset, 0.0f, maxOffset());
    if (offset == offset_) return;
    offset_ = offset;
    touch();
    if (onScroll) onScroll(offset_);
}

Rect PresetList::rowBox(int index) const {
    return {frame.x + kPadX, frame.y - offset_ + static_cast<float>(index) * kRowHeight, frame.w - 2 * kPadX - gutter_, kRowHeight};
}

int PresetList::rowAt(Point p) const {
    if (!frame.contains(p)) return -1;
    const int index = static_cast<int>(std::floor((p.y - frame.y + offset_) / kRowHeight));
    if (index < 0 || index >= static_cast<int>(rows_.size())) return -1;
    const Rect b = rowBox(index);
    return p.x >= b.x && p.x < b.x + b.w ? index : -1;
}

void PresetList::show(int index) {
    if (index < 0) return;
    const Rect b = rowBox(index);
    if (b.y < frame.y) scrollTo(offset_ - (frame.y - b.y));
    else if (b.y + b.h > frame.y + frame.h) scrollTo(offset_ + (b.y + b.h - (frame.y + frame.h)));
}

void PresetList::reveal() {
    for (std::size_t i = 0; i < rows_.size(); ++i)
        if (rows_[i].current) {
            // Le titre de sa famille aussi, s'il le précède.
            if (i > 0 && rows_[i - 1].heading) show(static_cast<int>(i) - 1);
            show(static_cast<int>(i));
            return;
        }
}

int PresetList::step(int from, int direction) const {
    const int n = static_cast<int>(rows_.size());
    for (int i = from + direction; i >= 0 && i < n; i += direction)
        if (!rows_[static_cast<std::size_t>(i)].heading) return i;
    return -1;
}

int PresetList::part(Point p) const { return rowAt(p) + 1; }

void PresetList::pointer(const PointerEvent& e) {
    const int row = rowAt(e.at);
    if (e.action == PointerAction::Down) {
        pressed_ = row >= 0 && !rows_[static_cast<std::size_t>(row)].heading ? row : -1;
        touch();
    } else if (e.action == PointerAction::Up) {
        const int picked = row == pressed_ ? row : -1;
        pressed_ = -1;
        touch();
        if (picked >= 0) {
            cursor_ = picked;
            if (onPick) onPick(rows_[static_cast<std::size_t>(picked)].id);
        }
    } else if (e.action == PointerAction::Cancel) {
        pressed_ = -1;
        touch();
    }
}

bool PresetList::wheel(const WheelEvent& e) {
    if (maxOffset() <= 0.0f) return false;
    scrollTo(offset_ - 48.0f * e.steps);
    return true;
}

bool PresetList::key(const KeyEvent& e) {
    int start = cursor_;
    if (start < 0) {  // le focus arrive : sur le preset chargé, sinon le premier
        for (std::size_t i = 0; i < rows_.size() && start < 0; ++i)
            if (rows_[i].current) start = static_cast<int>(i);
        if (start < 0) start = step(-1, 1);
        if (start < 0) return false;
        if (e.key == Key::Up || e.key == Key::Down) {  // la première flèche montre où l'on est
            cursor_ = start;
            show(cursor_);
            touch();
            return true;
        }
    }
    int next = -1;
    switch (e.key) {
        case Key::Up: next = step(start, -1); break;
        case Key::Down: next = step(start, 1); break;
        case Key::Home: next = step(-1, 1); break;
        case Key::End: next = step(static_cast<int>(rows_.size()), -1); break;
        case Key::PageUp:
        case Key::PageDown: {
            const int direction = e.key == Key::PageUp ? -1 : 1;
            const int jump = std::max(1, static_cast<int>(frame.h / kRowHeight) - 1) * direction;
            next = std::clamp(start + jump, 0, static_cast<int>(rows_.size()) - 1);
            if (rows_[static_cast<std::size_t>(next)].heading) {  // un titre : le preset suivant, sinon le précédent
                const int alt = step(next, direction);
                next = alt >= 0 ? alt : step(next, -direction);
            }
            break;
        }
        case Key::Enter:
        case Key::Space:
            if (!focusVisible()) return false;  // après un clic, elles reviennent au logiciel audio
            cursor_ = start;
            touch();
            if (onPick) onPick(rows_[static_cast<std::size_t>(start)].id);
            return true;
        default: return false;
    }
    if (next < 0) next = start;
    cursor_ = next;
    show(cursor_);
    touch();
    return true;
}

TipRequest PresetList::tipAt(Point p) const {
    const int row = rowAt(p);
    if (row < 0 || rows_[static_cast<std::size_t>(row)].heading) return {};
    return {rows_[static_cast<std::size_t>(row)].tip, rowBox(row), false};
}

Cursor PresetList::cursor(Point p) const {
    const int row = rowAt(p);
    return row >= 0 && !rows_[static_cast<std::size_t>(row)].heading ? Cursor::Pointer : Cursor::Default;
}

void PresetList::draw(Canvas& c, float scale) {
    const Tokens& t = tokens();
    c.clip(frame.x, frame.y, frame.w, frame.h);
    if (rows_.empty()) {
        // La phrase de la liste vide : 12 px, 12 px au-dessus, 8 px de côté.
        float y = frame.y + 12.0f + 8.7f;
        for (const std::string& line : draw::wrap(c, empty_, frame.w - 2 * kPadX - 16.0f, TextStyle::Body, 5)) {
            c.text(frame.x + kPadX + 8.0f, y, line.c_str(), ink(m::kChromeText3), Align::Left, TextStyle::Body);
            y += 17.4f;
        }
        c.resetClip();
        return;
    }
    const Point at = pointerAt();
    const int hover = hovered() ? rowAt(at) : -1;
    if (focusVisible() && cursor_ < 0) {
        for (std::size_t i = 0; i < rows_.size() && cursor_ < 0; ++i)
            if (rows_[i].current) cursor_ = static_cast<int>(i);
        if (cursor_ < 0) cursor_ = step(-1, 1);
    }
    rowArts_.resize(3);  // la ligne du preset chargé, la ligne survolée, le focus
    const int first = std::max(0, static_cast<int>(std::floor(offset_ / kRowHeight))),
              last = std::min(static_cast<int>(rows_.size()) - 1, static_cast<int>(std::floor((offset_ + frame.h) / kRowHeight)));
    for (int i = first; i <= last; ++i) {
        const Row& row = rows_[static_cast<std::size_t>(i)];
        const Rect b = rowBox(i);
        if (row.heading) {
            // Titre de famille : 10 px, capitales espacées de 0,12 em, 12 px au-dessus, 4 dessous, 8 de côté.
            spacedText(c, b.x + 8.0f, b.y + 12.0f + 7.25f, row.text, ink(m::kChromeText3), TextStyle::Caps, 1.2f);
            continue;
        }
        const bool lit = row.current || i == hover || i == pressed_;
        if (lit) {
            Art& art = rowArts_[row.current ? 0 : 1];
            if (art.prepare({b.x - 4, b.y - 4, b.w + 8, b.h + 8}, scale, keyOf("%d %.2f %.2f", row.current ? 1 : 0, static_cast<double>(b.w), static_cast<double>(b.h)))) {
                const Point o = art.origin();
                Painter p(art.image(), scale);
                p.box(m::listRow(b.x - o.x, b.y - o.y, b.w, b.h, row.current));
                if (row.current) p.box(m::lamp(b.x - o.x + 8.0f + 3.0f, b.y - o.y + 0.5f * b.h, 6.0f, true));
            }
            art.draw(c);
        }
        if (i == cursor_ && focusVisible()) {
            Art& art = rowArts_[2];
            if (art.prepare({b.x - 4, b.y - 4, b.w + 8, b.h + 8}, scale, keyOf("%.2f %.2f", static_cast<double>(b.w), static_cast<double>(b.h)))) {
                const Point o = art.origin();
                Painter(art.image(), scale).box(m::focusRing(b.x - o.x, b.y - o.y, b.w, b.h, 6.0f, -2.0f, t.focus));
            }
            art.draw(c);
        }
        // Le nom : 8 px du bord ; le preset chargé, après son voyant (6 px, 8 d'écart), en gras.
        const float textX = b.x + 8.0f + (row.current ? 14.0f : 0.0f);
        const TextStyle style = row.current ? TextStyle::ItemStrong : TextStyle::Item;
        const std::string name = draw::truncate(c, row.text, b.x + b.w - 8.0f - textX, style);
        c.text(textX, b.y + 0.5f * b.h, name.c_str(), ink(row.current || lit ? m::kChromeText : m::kChromeText2), Align::Left, style);
    }
    c.resetClip();
}

}  // namespace kbve::viz
