#include "kbve/viz/Controls.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>

#include "Draw.h"
#include "Kit.h"

namespace kbve::viz {

namespace m = material;
using m::Tokens;

using namespace kit;

// --- Art -------------------------------------------------------------------------------------------------------------

bool Art::prepare(Rect r, float scale, const std::string& key) {
    const int x0 = static_cast<int>(std::floor(r.x * scale)), y0 = static_cast<int>(std::floor(r.y * scale));
    const int x1 = static_cast<int>(std::ceil((r.x + r.w) * scale)), y1 = static_cast<int>(std::ceil((r.y + r.h) * scale));
    return preparePixels(x0, y0, x1 - x0, y1 - y0, scale, key);
}

bool Art::preparePixels(int x, int y, int w, int h, float scale, const std::string& key) {
    w = std::max(w, 1);
    h = std::max(h, 1);
    const bool same = image_.width() == w && image_.height() == h && scale_ == scale && x_ == x && y_ == y && key_ == key;
    x_ = x;
    y_ = y;
    scale_ = scale;
    if (same) return false;
    key_ = key;
    if (image_.width() != w || image_.height() != h) image_ = Image(w, h);
    else image_.clear();
    return true;
}

void Art::draw(Canvas& c) {
    if (image_.empty()) return;
    c.image(static_cast<float>(x_) / scale_, static_cast<float>(y_) / scale_, static_cast<float>(image_.width()) / scale_,
            static_cast<float>(image_.height()) / scale_, image_);
}

// --- Control ---------------------------------------------------------------------------------------------------------

void Control::setLight(bool light) {
    if (light_ == light) return;
    light_ = light;
    touch();
}

void Control::setTip(Tip tip) {
    if (tip_ == tip) return;
    tip_ = std::move(tip);
    if (surface_ != nullptr) surface_->changed();
}

void Control::setVisible(bool visible) {
    if (visible_ == visible) return;
    visible_ = visible;
    touch();
    if (!visible && surface_ != nullptr) surface_->hidden(*this);
}

const Tokens& Control::tokens() const {
    static const Tokens dark = Tokens::dark(), light = Tokens::light();
    if (surface_ != nullptr) return surface_->tokens(light_);
    return light_ ? light : dark;
}

bool Control::hovered() const { return forced.hover || (surface_ != nullptr && surface_->hover_ == this); }
bool Control::held() const { return forced.active || (surface_ != nullptr && surface_->capture_ == this); }
bool Control::focused() const { return forced.focus || (surface_ != nullptr && surface_->focus_ == this); }
bool Control::focusVisible() const { return forced.focus || (surface_ != nullptr && surface_->focus_ == this && surface_->focusVisible_); }
Point Control::pointerAt() const { return surface_ != nullptr && surface_->inside_ ? surface_->pointer_ : Point{-1e9f, -1e9f}; }
bool Control::reducedMotion() const { return surface_ != nullptr && surface_->reducedMotion_; }

// --- Champ de saisie -------------------------------------------------------------------------------------------------

void TextField::begin(Rect box, std::string text, const EditOptions& options) {
    box_ = box;
    text_ = std::move(text);
    plain_ = options.plain;
    padLeft_ = options.padLeft;
    padRight_ = options.padRight;
    style_ = options.style;
    scroll_ = 0.0f;
    anchor_ = 0;
    caret_ = text_.size();  // tout sélectionné, comme input.select()
    selecting_ = false;
    edges_.clear();
    offsets_.clear();
}

void TextField::erase() {
    const std::size_t a = std::min(anchor_, caret_), b = std::max(anchor_, caret_);
    text_.erase(a, b - a);
    caret_ = anchor_ = a;
}

bool TextField::key(const KeyEvent& e) {
    const bool extend = e.modifiers.shift;
    switch (e.key) {
        case Key::Left:
            if (!extend && caret_ != anchor_) caret_ = anchor_ = std::min(caret_, anchor_);
            else caret_ = previousChar(text_, caret_);
            break;
        case Key::Right:
            if (!extend && caret_ != anchor_) caret_ = anchor_ = std::max(caret_, anchor_);
            else caret_ = nextChar(text_, caret_);
            break;
        case Key::Home: caret_ = 0; break;
        case Key::End: caret_ = text_.size(); break;
        case Key::Backspace:
            if (caret_ == anchor_) anchor_ = previousChar(text_, caret_);
            erase();
            return true;
        case Key::Delete:
            if (caret_ == anchor_) anchor_ = nextChar(text_, caret_);
            erase();
            return true;
        case Key::Space:
        case Key::Character: {
            const char32_t c = e.key == Key::Space ? U' ' : e.character;
            if (e.modifiers.control && (c == U'a' || c == U'A')) {  // tout sélectionner
                anchor_ = 0;
                caret_ = text_.size();
                return true;
            }
            if (c < 0x20 || e.modifiers.control) return true;
            erase();
            std::string add;
            appendUtf8(add, c);
            text_.insert(caret_, add);
            caret_ = anchor_ = caret_ + add.size();
            return true;
        }
        default: return false;
    }
    if (!extend) anchor_ = caret_;
    return true;
}

std::size_t TextField::caretAt(float x) const {
    if (edges_.empty()) return text_.size();
    std::size_t best = 0;
    for (std::size_t k = 1; k < edges_.size(); ++k)
        if (std::fabs(edges_[k] - x) < std::fabs(edges_[best] - x)) best = k;
    return offsets_[best];
}

void TextField::pointer(const PointerEvent& e) {
    switch (e.action) {
        case PointerAction::Down:
            if (e.clicks >= 2) {  // double-clic : tout le texte
                anchor_ = 0;
                caret_ = text_.size();
                return;
            }
            caret_ = anchor_ = caretAt(e.at.x);
            selecting_ = true;
            return;
        case PointerAction::Move:
            if (selecting_) caret_ = caretAt(e.at.x);
            return;
        default: selecting_ = false; return;
    }
}

void TextField::draw(Canvas& c, float scale, const Tokens& t) {
    // La saisie de la maquette (input.k-edit) : fond blanc, filet de la couleur du texte, texte centré en noir. Sans
    // fond (le champ est dessiné par son propriétaire) : texte calé à gauche, aux encres du cadre.
    if (!plain_) {
        if (art_.prepare({box_.x - 2, box_.y - 2, box_.w + 4, box_.h + 4}, scale, keyOf("%d", t.isLight ? 1 : 0))) {
            const Point o = art_.origin();
            Painter(art_.image(), scale).box(m::field(box_.x - o.x, box_.y - o.y, box_.w, box_.h, {1, 1, 1, 1}, t.text));
        }
        art_.draw(c);
    }
    const float textW = c.textWidth(text_.c_str(), style_), cy = box_.y + 0.5f * box_.h;
    const float room = box_.w - padLeft_ - padRight_;
    if (plain_) {
        // Le texte glisse pour que le curseur reste dans la boîte ; il revient au bord quand il tient.
        const float caretAt = c.textWidth(text_.substr(0, caret_).c_str(), style_);
        if (caretAt - scroll_ > room - 1.0f) scroll_ = caretAt - (room - 1.0f);
        if (caretAt - scroll_ < 0.0f) scroll_ = caretAt;
        scroll_ = std::clamp(scroll_, 0.0f, std::max(0.0f, textW - (room - 1.0f)));
    }
    const float left = plain_ ? box_.x + padLeft_ - scroll_ : box_.x + 0.5f * (box_.w - textW);
    // Limites des caractères : pour placer le curseur et la sélection, et pour les clics.
    edges_.clear();
    offsets_.clear();
    for (std::size_t i = 0;; i = nextChar(text_, i)) {
        offsets_.push_back(i);
        edges_.push_back(left + c.textWidth(text_.substr(0, i).c_str(), style_));
        if (i >= text_.size()) break;
    }
    const auto edgeOf = [&](std::size_t offset) {
        for (std::size_t k = 0; k < offsets_.size(); ++k)
            if (offsets_[k] == offset) return edges_[k];
        return left + textW;
    };
    const Color ink = plain_ ? Color{230, 233, 238, 255} : Color{0, 0, 0, 255};
    const float line = style_ == TextStyle::Item || style_ == TextStyle::ItemStrong ? 17.0f : 15.0f;
    if (plain_) c.clip(box_.x + padLeft_ - 1.0f, box_.y + 1, room + 2.0f, box_.h - 2);
    else c.clip(box_.x + 1, box_.y + 1, box_.w - 2, box_.h - 2);
    const std::size_t a = std::min(anchor_, caret_), b = std::max(anchor_, caret_);
    if (a != b) {
        const float x0 = edgeOf(a), x1 = edgeOf(b);
        c.fillRect(x0, cy - 0.5f * line, x1 - x0, line, {0, 120, 215, 255});
        c.text(left, cy, text_.substr(0, a).c_str(), ink, Align::Left, style_);
        c.text(x0, cy, text_.substr(a, b - a).c_str(), {255, 255, 255, 255}, Align::Left, style_);
        c.text(x1, cy, text_.substr(b).c_str(), ink, Align::Left, style_);
    } else {
        c.text(left, cy, text_.c_str(), ink, Align::Left, style_);
        const float x = edgeOf(caret_);
        c.fillRect(std::round(x * scale) / scale, cy - 0.5f * line + 0.5f, 1.0f, line - 1.0f, ink);  // curseur fixe
    }
    c.resetClip();
}

// --- Surface ---------------------------------------------------------------------------------------------------------

Surface::Surface() : dark_(Tokens::dark()), light_(Tokens::light()) {}

void Surface::add(Control& c) {
    c.surface_ = this;
    controls_.push_back(&c);
    ++revision_;
}

void Surface::clear() {
    for (Control* c : controls_) c->surface_ = nullptr;
    controls_.clear();
    hover_ = capture_ = focus_ = editOwner_ = nullptr;
    commit_ = {};
    editOptions_ = {};
    modal_ = nullptr;
    tipShown_ = false;
    tipOpacity_ = 0.0f;
    ++revision_;
}

Control* Surface::hit(Point p) const {
    for (auto it = controls_.rbegin(); it != controls_.rend(); ++it) {
        if ((*it)->visible() && ((*it)->clip.w <= 0.0f || (*it)->clip.contains(p)) && (*it)->hit(p)) return *it;
        if (*it == modal_) break;  // rien dessous la couche posée
    }
    return nullptr;
}

bool Surface::beneath(const Control* c) const {
    if (modal_ == nullptr || c == nullptr) return false;
    for (const Control* k : controls_) {
        if (k == modal_) return false;
        if (k == c) return true;
    }
    return false;
}

void Surface::setModal(const Control* first) {
    if (first == modal_) return;
    modal_ = first;
    if (beneath(editOwner_)) closeEdit(Close::Commit);
    if (beneath(focus_)) setFocus(nullptr, false);
    if (beneath(hover_)) setHover(inside_ ? hit(pointer_) : nullptr, pointer_);
    updateTip();
    ++revision_;
}

void Surface::hidden(Control& c) {
    if (editOwner_ == &c) closeEdit(Close::Silent);
    if (capture_ == &c) {
        capture_ = nullptr;
        PointerEvent cancel;
        cancel.action = PointerAction::Cancel;
        cancel.at = pointer_;
        c.pointer(cancel);  // un geste en cours se termine (fin de l'édition chez l'hôte)
    }
    if (focus_ == &c) setFocus(nullptr, false);
    if (hover_ == &c) setHover(inside_ ? hit(pointer_) : nullptr, pointer_);
    updateTip();
    ++revision_;
}

void Surface::setHover(Control* c, Point p) {
    const int part = c != nullptr ? c->part(p) : 0;
    if (c == hover_ && part == hoverPart_) return;
    hover_ = c;
    hoverPart_ = part;
    ++revision_;
}

void Surface::setFocus(Control* c, bool visible) {
    if (c == focus_ && visible == focusVisible_) return;
    focus_ = c;
    focusVisible_ = c != nullptr && visible;
    ++revision_;
}

void Surface::followOwner() {
    if (editOwner_ != nullptr && editOptions_.box) field_.moveTo(editOptions_.box());
}

void Surface::pointer(const PointerEvent& e) {
    pointer_ = e.at;
    inside_ = true;
    followOwner();
    if (editOwner_ != nullptr) {
        if (e.action == PointerAction::Down && field_.box().contains(e.at)) fieldCaptured_ = true;
        if (fieldCaptured_) {
            field_.pointer(e);
            if (e.action == PointerAction::Up || e.action == PointerAction::Cancel) fieldCaptured_ = false;
            ++revision_;
            return;
        }
        if (e.action == PointerAction::Down) closeEdit(Close::Commit);  // un clic ailleurs valide la saisie
    }
    if (capture_ != nullptr) {
        Control* c = capture_;
        if (e.action == PointerAction::Up || e.action == PointerAction::Cancel) capture_ = nullptr;
        c->pointer(e);
        ++revision_;
        if (capture_ == nullptr) setHover(hit(e.at), e.at);
        updateTip();
        return;
    }
    Control* c = hit(e.at);
    setHover(c, e.at);
    if (e.action == PointerAction::Down) {
        if (c == nullptr || !e.primary) {
            if (c == nullptr) setFocus(nullptr, false);
            updateTip();
            return;
        }
        setFocus(c->focusable() ? c : nullptr, false);
        capture_ = c;
        ++revision_;
        c->pointer(e);
    } else if (e.action == PointerAction::Move && c != nullptr) {
        c->pointer(e);
    }
    updateTip();
}

bool Surface::wheel(const WheelEvent& e) {
    Control* c = capture_ != nullptr ? capture_ : hit(e.at);
    if (c == nullptr || !c->wheel(e)) return false;
    ++revision_;
    return true;
}

bool Surface::key(const KeyEvent& e) {
    if (editOwner_ != nullptr) {
        if (e.key == Key::Enter) {
            closeEdit(Close::Enter);
            return true;
        }
        if (e.key == Key::Escape) {
            closeEdit(Close::Escape);
            return true;
        }
        if (e.key != Key::Tab) {
            const std::string before = field_.text();
            field_.key(e);
            ++revision_;
            if (field_.text() != before && editOptions_.change) {
                const std::function<void(const std::string&)> change = editOptions_.change;  // elle peut fermer la saisie
                change(field_.text());
            }
            return true;
        }
        closeEdit(Close::Commit);
    }
    if (e.key == Key::Tab) {
        std::vector<Control*> order;
        bool reached = modal_ == nullptr;  // sous une couche posée, seules ses commandes se parcourent
        for (Control* c : controls_) {
            reached = reached || c == modal_;
            if (reached && c->visible() && c->focusable()) order.push_back(c);
        }
        if (order.empty()) return false;
        const auto at = std::find(order.begin(), order.end(), focus_);
        const int n = static_cast<int>(order.size());
        int index = e.modifiers.shift ? n - 1 : 0;
        if (at != order.end()) index = (static_cast<int>(at - order.begin()) + (e.modifiers.shift ? n - 1 : 1)) % n;
        setFocus(order[static_cast<std::size_t>(index)], true);
        return true;
    }
    if (focus_ != nullptr) {
        // Une touche prise rend le focus visible (comme :focus-visible). Espace et Entrée ne basculent un interrupteur
        // que si le focus l'était déjà (mené au clavier) : après un clic, elles reviennent au logiciel audio.
        if (focus_->key(e)) {
            focusVisible_ = true;
            ++revision_;
            return true;
        }
    }
    return false;
}

void Surface::leave() {
    inside_ = false;
    if (capture_ == nullptr) setHover(nullptr, {});
    updateTip();
}

void Surface::focus(Control& c, bool visible) {
    if (c.visible() && c.focusable()) setFocus(&c, visible);
}

void Surface::lostFocus() {
    if (editOwner_ != nullptr) closeEdit(Close::Commit);
    setFocus(nullptr, false);
}

void Surface::edit(Control& owner, Rect box, std::string text, std::function<void(const std::string&)> commit, EditOptions options) {
    if (editOwner_ != nullptr) closeEdit(Close::Commit);
    editOwner_ = &owner;
    commit_ = std::move(commit);
    fieldCaptured_ = false;
    field_.begin(box, std::move(text), options);
    editOptions_ = std::move(options);
    ++revision_;
}

void Surface::closeEdit(Close how) {
    Control* owner = editOwner_;
    std::function<void(const std::string&)> done = std::move(commit_);
    EditOptions options = std::move(editOptions_);
    const std::string text = field_.text();
    editOwner_ = nullptr;
    commit_ = {};
    editOptions_ = {};
    fieldCaptured_ = false;
    ++revision_;
    if (owner != nullptr) owner->touch();
    if ((how == Close::Commit || how == Close::Enter) && done) done(text);
    if (how == Close::Enter && options.enter) options.enter(text);
    if (how == Close::Escape && options.cancel) options.cancel();
}

void Surface::setHoverTips(bool on) {
    if (hoverTips_ == on) return;
    hoverTips_ = on;
    updateTip();
}

void Surface::setReducedMotion(bool on) {
    if (reducedMotion_ == on) return;
    reducedMotion_ = on;
    ++revision_;
}

void Surface::updateTip() {
    TipRequest want;
    bool show = false;
    if (inside_ && hover_ != nullptr) {
        want = hover_->tipAt(pointer_);
        show = !want.tip.empty() && (hoverTips_ || want.always);
    }
    if (show) {
        const bool same = tipShown_ && want.tip == tip_.tip && want.anchor.x == tip_.anchor.x && want.anchor.y == tip_.anchor.y &&
                          want.anchor.w == tip_.anchor.w && want.anchor.h == tip_.anchor.h;
        if (!same) {
            tip_ = std::move(want);
            tipShown_ = true;
            ++revision_;
        }
    } else if (tipShown_) {
        tipShown_ = false;  // le contenu reste pour le fondu de sortie
        ++revision_;
    }
}

bool Surface::animate(double seconds) {
    bool moved = false;
    for (Control* c : controls_)
        if (c->visible()) moved = c->animate(seconds, reducedMotion_) || moved;
    updateTip();
    const float target = tipShown_ ? 1.0f : 0.0f;
    if (tipOpacity_ != target) {
        const float step = reducedMotion_ ? 1.0f : static_cast<float>(seconds / 0.12);  // fondu de 0,12 s
        tipOpacity_ = target > tipOpacity_ ? std::min(target, tipOpacity_ + step) : std::max(target, tipOpacity_ - step);
        moved = true;
    }
    if (moved) ++revision_;
    return moved;
}

std::uint64_t Surface::revision() const {
    std::uint64_t r = revision_;
    for (const Control* c : controls_) r += c->version();
    return r;
}

Cursor Surface::cursor() const {
    if (editOwner_ != nullptr && (fieldCaptured_ || field_.box().contains(pointer_))) return Cursor::Text;
    if (capture_ != nullptr) return capture_->cursor(pointer_);
    if (hover_ != nullptr) return hover_->cursor(pointer_);
    return Cursor::Default;
}

void Surface::draw(Canvas& c, float width, float height, float scale) {
    drawControls(c, scale);
    drawOverlays(c, width, height, scale);
}

void Surface::drawControls(Canvas& c, float scale, const Control* from, const Control* to) {
    bool drawing = from == nullptr;
    for (Control* control : controls_) {
        if (control == to) break;
        drawing = drawing || control == from;
        if (!drawing || !control->visible()) continue;
        const Rect clip = control->clip;
        if (clip.w > 0.0f) {
            if (clip.h <= 0.0f || control->frame.y > clip.y + clip.h + 40.0f || control->frame.y + control->frame.h < clip.y - 40.0f) continue;
            c.clip(clip.x, clip.y, clip.w, clip.h);
        }
        control->draw(c, scale);
        if (clip.w > 0.0f) c.resetClip();
    }
}

void Surface::drawOverlays(Canvas& c, float width, float height, float scale) {
    followOwner();
    if (editOwner_ != nullptr) field_.draw(c, scale, editOwner_->tokens());
    drawTip(c, width, height, scale);
}

void Surface::drawTip(Canvas& c, float width, float height, float scale) {
    if (tipOpacity_ <= 0.0f || tip_.tip.empty()) return;
    (void)height;
    // La bulle de la maquette : 290 px au plus, marges 10 × 8, titre en gras, texte, lignes discrètes (11 px).
    constexpr float kMax = 290.0f, kPadX = 10.0f, kPadY = 8.0f, kLine = 16.8f, kNoteLine = 15.4f, kNoteGap = 4.0f;
    struct Line {
        std::string text;
        TextStyle style;
        Color color;
        float height, before;
    };
    const float a = tipOpacity_;
    std::vector<Line> lines;
    const float inner = kMax - 2 * kPadX;
    for (const std::string& l : draw::wrap(c, tip_.tip.title, inner, TextStyle::Value, 4))
        lines.push_back({l, TextStyle::Value, ink({1, 1, 1, 1}, a), kLine, 0.0f});
    for (const std::string& l : draw::wrap(c, tip_.tip.body, inner, TextStyle::Body, 8))
        lines.push_back({l, TextStyle::Body, ink(hexColor(0xE6E9EE), a), kLine, 0.0f});
    for (const std::string& note : tip_.tip.notes) {
        bool first = true;
        for (const std::string& l : draw::wrap(c, note, inner, TextStyle::Label, 4)) {
            lines.push_back({l, TextStyle::Label, ink(hexColor(0x9AA1AB), a), kNoteLine, first && !lines.empty() ? kNoteGap : 0.0f});
            first = false;
        }
    }
    float textW = 0.0f, textH = 0.0f;
    for (const Line& l : lines) {
        textW = std::max(textW, c.textWidth(l.text.c_str(), l.style));
        textH += l.before + l.height;
    }
    const float w = std::min(kMax, std::ceil(textW) + 2 * kPadX), h = textH + 2 * kPadY;
    const Rect& an = tip_.anchor;
    float x = an.x + 0.5f * an.w - 0.5f * w, y = an.y - h - 8.0f;
    if (y < 4.0f) y = an.y + an.h + 8.0f;
    x = std::max(6.0f, std::min(width - w - 6.0f, x));
    x = std::round(x);
    y = std::round(y);
    if (tipArt_.prepare({x - 30, y - 20, w + 60, h + 60}, scale, keyOf("%.1f %.1f %.3f", w, h, a))) {
        const Point o = tipArt_.origin();
        Box b = m::tipBox(x - o.x, y - o.y, w, h);
        b.opacity = a;
        Painter(tipArt_.image(), scale).box(b);
    }
    tipArt_.draw(c);
    float ty = y + kPadY;
    for (const Line& l : lines) {
        ty += l.before;
        c.text(x + kPadX, ty + 0.5f * l.height, l.text.c_str(), l.color, Align::Left, l.style);
        ty += l.height;
    }
}

// --- Potard ----------------------------------------------------------------------------------------------------------

namespace {

constexpr float kLabelBlock = 25.3f;  ///< deux lignes de libellé (2,3 em de 11 px)
constexpr float kLabelLine = 12.65f;  ///< interligne 1,15
constexpr float kColumnGap = 2.0f;
constexpr float kDialMargin = 7.0f;
const float kValueHeight = normalLine(12.0f) + 2.0f;  ///< valeur : une ligne de 12 px et ses filets
constexpr float kArtMargin = 16.0f;                   ///< place des ombres et des marques autour du cadran

struct KnobLook {
    float tip, hatch;  ///< pointe chauffée à blanc et pas des hachures (degrés)
};
KnobLook lookOf(Knob::Size size) {
    switch (size) {
        case Knob::Size::L: return {2.4f, 2.6f};
        case Knob::Size::S: return {4.5f, 4.6f};
        case Knob::Size::M:
        default: return {3.0f, 3.4f};
    }
}

/// Les couches fixes d'un cadran (socle et cuvette, corps ; calotte), communes aux potards de même taille, de même
/// thème et de même densité : calculées une fois.
struct KnobLayers {
    Image base, cap;
};

const KnobLayers& knobLayers(Knob::Size size, bool light, float scale, int margin, int side) {
    static std::mutex lock;
    static std::map<std::string, std::unique_ptr<KnobLayers>> cache;
    const std::string key = keyOf("%d %d %.4f %d %d", static_cast<int>(size), light ? 1 : 0, static_cast<double>(scale), margin, side);
    const std::lock_guard<std::mutex> guard(lock);
    std::unique_ptr<KnobLayers>& slot = cache[key];
    if (slot) return *slot;
    auto layers = std::make_unique<KnobLayers>();
    const float s = Knob::diameter(size), c0 = static_cast<float>(margin) / scale + 0.5f * s;
    const Tokens t = light ? Tokens::light() : Tokens::dark();
    const Grain* grain = &m::grain();
    // Socle, adouci d'un flou de 0,25 px (filter: blur), puis cuvette et corps.
    Image back(side, side);
    Painter(back, scale, grain).box(m::knobBase(c0, c0, s, t));
    blur(back, 0.25f * scale);
    layers->base = Image(side, side);
    composite(layers->base, back, 0, 0);
    Painter base(layers->base, scale, grain);
    base.box(m::knobWell(c0, c0, s));
    base.box(m::knobBody(c0, c0, s, t));
    // Calotte, adoucie d'un flou de 0,5 px.
    layers->cap = Image(side, side);
    Painter(layers->cap, scale, grain).box(m::knobCap(c0, c0, s, t));
    blur(layers->cap, 0.5f * scale);
    slot = std::move(layers);
    return *slot;
}

/// Arrêts d'un dégradé conique, positions ramenées dans l'ordre (comme CSS : un arrêt avant le précédent s'y cale).
struct Stops {
    std::vector<Gradient::Stop> list;
    Stops& add(Rgba c, float at) {
        if (!list.empty()) at = std::max(at, list.back().at);
        list.push_back({c, at});
        return *this;
    }
};

/// Le fil de lumière d'un potard (k-amount de la maquette) : unipolaire depuis 7 h 30, ou bipolaire depuis le haut.
Ring amountRing(float c0, float s, double n, bool bipolar, float tip) {
    const Rgba c0c = m::kLedStart, c1 = m::kLedStop, hot = hexColor(0xDAF5AE), warm = hexColor(0xF9FFE6), white{1, 1, 1, 1};
    const Rgba none{0, 0, 0, 0};
    Ring r;
    r.cx = r.cy = c0;
    r.radius = 0.385f * s;
    // Épaisseur : 3 % du diamètre, au moins 2 px ; le fil est ainsi centré dans son canal (entre la cuvette et la
    // calotte) à chaque taille.
    r.thickness = std::max(2.0f, s * 0.03f);
    const float N = static_cast<float>(n);
    if (!bipolar) {
        const float span = N * 270.0f;
        Stops st;
        st.add(c0c, 0).add(c1, span).add(hot, span).add(warm, span + tip * 0.2f).add(white, span + tip * 0.4f).add(white, span + tip);
        st.add(m::kTrack, span + tip).add(m::kTrack, 270.0f).add(none, 270.0f);
        r.layers.push_back({-135.0f, st.list, false});
        return r;
    }
    const float sp = std::max(0.0f, (N - 0.5f) * 270.0f), sn = std::max(0.0f, (0.5f - N) * 270.0f);
    const float tp = tip * std::clamp((N - 0.5f) * 1000.0f, 0.0f, 1.0f), tn = tip * std::clamp((0.5f - N) * 1000.0f, 0.0f, 1.0f);
    const float angle = -135.0f + N * 270.0f;
    Stops pos, neg, track;
    pos.add(c0c, 0).add(c1, sp).add(hot, sp + tp * 0.2f).add(warm, sp + tp * 0.4f).add(white, sp + tp * 0.6f).add(white, sp + tp).add(none, sp + tp);
    neg.add(white, 0).add(white, tn * 0.4f).add(warm, tn * 0.6f).add(hot, tn * 0.8f).add(c1, tn).add(c0c, tn + sn).add(none, tn + sn);
    track.add(m::kTrack, 0).add(m::kTrack, 270.0f).add(none, 270.0f);
    r.layers.push_back({0.0f, pos.list, false});
    r.layers.push_back({angle - tn, neg.list, false});
    r.layers.push_back({-135.0f, track.list, false});
    return r;
}

}  // namespace

Knob::Knob(Size size) : size_(size) {}

void Knob::setSize(Size size) {
    if (size == size_) return;
    size_ = size;
    touch();
}

float Knob::diameter(Size size) {
    switch (size) {
        case Size::L: return 112.0f;
        case Size::S: return 60.0f;
        case Size::M:
        default: return 84.0f;
    }
}
float Knob::columnWidth(Size size) { return std::max(64.0f, diameter(size) + 2 * kDialMargin); }
float Knob::columnHeight(Size size, bool tight) {
    return (tight ? kLabelLine : kLabelBlock) + kColumnGap + diameter(size) + 2 * kDialMargin + kColumnGap + kValueHeight;
}
float Knob::labelBlock() const { return tight_ ? kLabelLine : kLabelBlock; }

void Knob::setTight(bool tight) {
    if (tight_ == tight) return;
    tight_ = tight;
    touch();
}

Point Knob::dialCenter() const { return {frame.x + 0.5f * frame.w, frame.y + labelBlock() + kColumnGap + kDialMargin + 0.5f * s()}; }

Rect Knob::valueBox() const {
    const float top = frame.y + labelBlock() + kColumnGap + s() + 2 * kDialMargin + kColumnGap;
    return {frame.x + 0.5f * (frame.w - valueWidth_), top, valueWidth_, kValueHeight};
}

Rect Knob::whyBox() const {
    const Rect v = valueBox();
    return {v.x + v.w + 2.0f, v.y + 0.5f * v.h - 6.5f, 13.0f, 13.0f};
}

void Knob::setValue(double n) {
    n = std::clamp(n, 0.0, 1.0);
    // Un aller-retour par l'hôte (position, valeur, position) peut changer le dernier bit : ce n'est pas un mouvement.
    if (placed_ && std::fabs(n - value_) < 1e-9) return;
    if (drag_.active || reducedMotion() || !placed_) {  // pendant un glisser, et au premier affichage : sans glisser
        value_ = shown_ = n;
        glideTime_ = -1.0;
    } else {
        glideFrom_ = shown_;
        value_ = n;
        glideTime_ = 0.0;
    }
    placed_ = true;
    touch();
}

void Knob::setPreset(double n) {
    n = std::clamp(n, 0.0, 1.0);
    if (n == preset_) return;
    preset_ = n;
    touch();
}
void Knob::setModified(bool modified) {
    if (modified == modified_) return;
    modified_ = modified;
    touch();
}
void Knob::setLabel(std::string label) {
    if (label == label_) return;
    label_ = std::move(label);
    touch();
}
void Knob::setValueText(std::string text) {
    if (text == valueText_) return;
    valueText_ = std::move(text);
    touch();
}
void Knob::setEditText(std::string text) { editText_ = std::move(text); }
void Knob::setSteps(int steps) { steps_ = std::max(0, steps); }
void Knob::setBipolar(bool bipolar) {
    if (bipolar == bipolar_) return;
    bipolar_ = bipolar;
    touch();
}
void Knob::setDisabled(bool disabled, std::string why) {
    if (disabled == disabled_ && why == why_) return;
    disabled_ = disabled;
    why_ = std::move(why);
    if (disabled_ && drag_.active) {
        drag_.active = false;
        if (onEnd) onEnd();
    }
    touch();
}
void Knob::setBypassed(bool bypassed) {
    if (bypassed == bypassed_) return;
    bypassed_ = bypassed;
    touch();
}

double Knob::snap(double n) const {
    n = std::clamp(n, 0.0, 1.0);
    if (steps_ > 0) n = std::round(n * steps_) / steps_;
    return n;
}

void Knob::move(double n) {
    n = snap(n);
    if (onBegin) onBegin();
    if (n != value_) {
        // La valeur part tout de suite (deux crans de molette entre deux images s'ajoutent) ; le propriétaire la
        // confirme ou la corrige ensuite par setValue.
        setValue(n);
        if (onChange) onChange(n);
    }
    if (onEnd) onEnd();
}

bool Knob::hit(Point p) const { return frame.contains(p) || whyBox().contains(p); }

int Knob::part(Point p) const {
    const Point c = dialCenter();
    const float dx = p.x - c.x, dy = p.y - c.y, r = 0.5f * s();
    if (dx * dx + dy * dy <= r * r) return kDial;
    if (valueBox().contains(p)) return kValue;
    if (disabled_ && !why_.empty() && whyBox().contains(p)) return kWhy;
    return kNone;
}

void Knob::pointer(const PointerEvent& e) {
    switch (e.action) {
        case PointerAction::Down:
            if (!e.primary || disabled_ || part(e.at) != kDial) return;
            if (e.clicks >= 2) {  // double-clic : la valeur du preset
                move(preset_);
                return;
            }
            drag_ = {true, e.at.y, value_, e.modifiers.shift};
            if (onBegin) onBegin();
            touch();
            return;
        case PointerAction::Move: {
            if (!drag_.active) return;
            if (e.modifiers.shift != drag_.shift) {  // réglage fin pris ou lâché : on repart d'ici, sans saut
                drag_.n = value_;
                drag_.y = e.at.y;
                drag_.shift = e.modifiers.shift;
            }
            const double range = drag_.shift ? 900.0 : 180.0;  // pixels pour toute la course
            const double n = snap(drag_.n + static_cast<double>(drag_.y - e.at.y) / range);
            if (n != value_) {
                value_ = shown_ = n;
                glideTime_ = -1.0;
                touch();
                if (onChange) onChange(n);
            }
            return;
        }
        case PointerAction::Up:
            if (drag_.active) {
                drag_.active = false;
                if (onEnd) onEnd();
                touch();
            } else if (!disabled_ && part(e.at) == kValue && surface() != nullptr) {
                // Un clic sur la valeur : sa saisie (78 px, au même endroit).
                const Rect v = valueBox();
                const float cx = v.x + 0.5f * v.w;
                const std::string text = editText_.empty() ? plainSpaces(valueText_) : editText_;
                surface()->edit(*this, {cx - 39.0f, v.y, 78.0f, v.h}, text, [this](const std::string& typed) {
                    if (!parse) return;
                    const double n = parse(typed);
                    if (std::isfinite(n)) move(n);
                });
            }
            return;
        case PointerAction::Cancel:
            if (drag_.active) {
                drag_.active = false;
                if (onEnd) onEnd();
                touch();
            }
            return;
    }
}

bool Knob::wheel(const WheelEvent& e) {
    if (disabled_) return false;
    double delta;
    if (steps_ > 0) {  // un pas par cran entier
        wheelRest_ += e.steps;
        const float whole = std::trunc(wheelRest_);
        if (whole == 0.0f) return true;
        wheelRest_ -= whole;
        delta = static_cast<double>(whole) / steps_;
    } else {
        delta = static_cast<double>(e.steps) * (e.modifiers.shift ? 0.002 : 0.01);
    }
    move(value_ + delta);
    return true;
}

bool Knob::key(const KeyEvent& e) {
    if (disabled_) return false;
    const double small = steps_ > 0 ? 1.0 / steps_ : e.modifiers.shift ? 0.001 : 0.01;
    double n;
    switch (e.key) {
        case Key::Up:
        case Key::Right: n = value_ + small; break;
        case Key::Down:
        case Key::Left: n = value_ - small; break;
        case Key::PageUp: n = value_ + 0.1; break;
        case Key::PageDown: n = value_ - 0.1; break;
        case Key::Home: n = 0.0; break;
        case Key::End: n = 1.0; break;
        default: return false;
    }
    move(n);
    return true;
}

TipRequest Knob::tipAt(Point p) const {
    if (part(p) == kWhy) return {{label_, why_, {}}, whyBox(), true};
    return {tip_, frame, false};
}

Cursor Knob::cursor(Point p) const {
    if (drag_.active) return Cursor::Grab;
    if (disabled_) return Cursor::Default;
    switch (part(p)) {
        case kDial: return Cursor::Grab;
        case kValue: return Cursor::Text;
        default: return Cursor::Default;
    }
}

bool Knob::animate(double seconds, bool reduced) {
    if (glideTime_ < 0.0) return false;
    glideTime_ += seconds;
    const double t = reduced ? 1.0 : std::min(1.0, glideTime_ / 0.2);  // transition de 0,2 s (--n)
    shown_ = glideFrom_ + (value_ - glideFrom_) * easeStandard(t);
    if (t >= 1.0) {
        shown_ = value_;
        glideTime_ = -1.0;
    }
    touch();
    return true;
}

void Knob::paintDial(float scale, bool bright) {
    const Tokens& t = tokens();
    const float sz = s();
    const Point ctr = dialCenter();
    const int left = static_cast<int>(std::lround((ctr.x - 0.5f * sz) * scale)), top = static_cast<int>(std::lround((ctr.y - 0.5f * sz) * scale));
    const int margin = static_cast<int>(std::ceil(kArtMargin * scale)), side = static_cast<int>(std::ceil(sz * scale)) + 2 * margin;
    const bool marks = modified_ && !disabled_;
    const std::string key = keyOf("%d %d %.5f %.5f %d%d%d%d%d%d", static_cast<int>(size_), light() ? 1 : 0, shown_, preset_, marks ? 1 : 0,
                                  disabled_ ? 1 : 0, bypassed_ ? 1 : 0, bright ? 1 : 0, focusVisible() ? 1 : 0, bipolar_ ? 1 : 0);
    if (!art_.preparePixels(left - margin, top - margin, side, side, scale, key)) return;
    Image& im = art_.image();
    const float c0 = static_cast<float>(margin) / scale + 0.5f * sz;  // centre du cadran dans l'image
    const KnobLook look = lookOf(size_);
    const KnobLayers& layers = knobLayers(size_, light(), scale, margin, side);
    Painter p(im, scale);
    // Socle, cuvette, corps ; le repère (tourné de l'angle de la valeur) ; la calotte qui couvre son bout.
    composite(im, layers.base, 0, 0);
    const float angle = -135.0f + static_cast<float>(shown_) * 270.0f;
    p.box(m::knobMarker(c0, c0, sz, bright, disabled_ || bypassed_), angle, {c0, c0});
    composite(im, layers.cap, 0, 0);
    // Le fil de lumière, au-dessus (z-index 1), avec son halo (drop-shadow) ; grisé, ou presque éteint.
    Image ring(side, side);
    Painter(ring, scale).ring(amountRing(c0, sz, shown_, bipolar_, look.tip));
    if (disabled_ || bypassed_) {
        grayscale(ring, 1.0f);
        opacity(ring, disabled_ ? 0.3f : 0.12f);
    } else {
        if (bright) brightness(ring, 1.12f);
        const Image glow = dropShadow(ring, 0, 0, (bright ? 3.0f : 1.5f) * scale, withAlpha(m::kLedStop, bright ? 0.7f : 0.45f));
        composite(im, glow, 0, 0);
    }
    composite(im, ring, 0, 0);
    // Retouche : l'écart entre le preset et la valeur, hachuré sur le fil (z-index 2), et l'encoche du preset.
    if (marks) {
        const double lo = std::min(shown_, preset_), hi = std::max(shown_, preset_);
        if (hi > lo) {
            Ring gap = amountRing(c0, sz, 0.0, false, 0.0f);
            const float from = -135.0f + static_cast<float>(lo) * 270.0f;
            const Rgba dark = rgb255(10, 12, 15, 0.85f), clear{0, 0, 0, 0};
            gap.layers = {{from, {{dark, 0.0f}, {dark, look.hatch * 0.5f}, {clear, look.hatch * 0.5f}, {clear, look.hatch}}, true}};
            gap.sectorStart = from;
            gap.sectorSpan = static_cast<float>(hi - lo) * 270.0f;
            p.ring(gap);
        }
        const float a = (-135.0f + static_cast<float>(preset_) * 270.0f) * kPi / 180.0f, cs = std::cos(a), sn = std::sin(a);
        const auto turn = [&](float x, float y) { return Point{c0 + x * cs - y * sn, c0 + x * sn + y * cs}; };
        const float d = 0.5f * sz + 5.0f;  // centre de l'encoche (8 × 6) au-dessus du socle
        p.polygon({turn(-4.0f, -d - 3.0f), turn(4.0f, -d - 3.0f), turn(0.0f, -d + 3.0f)}, t.mark);
    }
    // Zéro d'un bipolaire : un point au-dessus du socle.
    if (bipolar_) {
        Box zero = m::originRing(c0, c0 - 0.5f * sz - 4.0f, t.mark);
        zero.x += 1.5f;
        zero.y += 1.5f;
        zero.w = zero.h = 3.0f;
        zero.radius = 1.5f;
        zero.shadows.clear();
        zero.background = Gradient::solid(t.mark);
        zero.opacity = 0.55f;
        p.box(zero);
    }
    if (focusVisible()) p.box(m::focusRing(c0 - 0.5f * sz, c0 - 0.5f * sz, sz, sz, 0.5f * sz, 2.0f, t.focus));
}

void Knob::draw(Canvas& c, float scale) {
    const Tokens& t = tokens();
    const bool dialHover = forced.hover || (hovered() && part(pointerAt()) == kDial);
    const bool active = !disabled_ && (forced.active || drag_.active || focused());
    const bool bright = !disabled_ && (dialHover || active);
    paintDial(scale, bright);
    art_.draw(c);

    // Libellé : deux lignes au plus (une en rangée serrée), posées sur le bas de leur bloc ; le losange d'une retouche
    // après le texte.
    const float cx = frame.x + 0.5f * frame.w;
    const Color labelInk = ink(disabled_ ? t.textOff : t.text2);
    const std::vector<std::string> lines = draw::wrap(c, label_, std::min(120.0f, frame.w), TextStyle::Strong, tight_ ? 1 : 2);
    const float bottom = frame.y + labelBlock();
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const float y = bottom - (static_cast<float>(lines.size() - i) - 0.5f) * kLabelLine;
        c.text(cx, y, lines[i].c_str(), labelInk, Align::Center, TextStyle::Strong);
    }
    if (modified_ && !lines.empty()) {
        const float w = c.textWidth(lines.back().c_str(), TextStyle::Strong);
        const float dx = cx + 0.5f * w + 8.0f, dy = bottom - static_cast<float>(lines.size()) * kLabelLine + 5.66f;
        const Point diamond[4] = {{dx, dy - 4.24f}, {dx + 4.24f, dy}, {dx, dy + 4.24f}, {dx - 4.24f, dy}};
        c.fillPolygon(diamond, 4, ink(t.text));
    }

    // Valeur : un champ au survol ; la saisie la remplace ; le « ? » d'un réglage sans effet à sa droite.
    const bool editing = surface() != nullptr && surface()->editing(*this);
    const float textW = c.textWidth(valueText_.c_str(), TextStyle::Value);
    const float width = std::max(56.0f, std::ceil(textW) + 14.0f);
    if (width != valueWidth_) valueWidth_ = width;
    const Rect v = valueBox();
    const int hoverPart = hovered() ? part(pointerAt()) : kNone;
    if (!editing && hoverPart == kValue && !disabled_) {
        Box field = m::field(v.x, v.y, v.w, v.h, t.fieldHover, t.border);
        Art& a = valueArt_;
        if (a.prepare({v.x - 1, v.y - 1, v.w + 2, v.h + 2}, scale, keyOf("%.2f %d", v.w, light() ? 1 : 0))) {
            const Point o = a.origin();
            field.x -= o.x;
            field.y -= o.y;
            Painter(a.image(), scale).box(field);
        }
        a.draw(c);
    }
    if (!editing) c.text(v.x + 0.5f * v.w, v.y + 0.5f * v.h, valueText_.c_str(), ink(disabled_ ? t.textOff : t.text), Align::Center, TextStyle::Value);
    if (disabled_ && !why_.empty()) {
        const Rect q = whyBox();
        const bool on = hoverPart == kWhy;
        if (whyArt_.prepare({q.x - 1, q.y - 1, q.w + 2, q.h + 2}, scale, keyOf("%d %d", on ? 1 : 0, light() ? 1 : 0))) {
            const Point o = whyArt_.origin();
            Box ring = m::field(q.x - o.x, q.y - o.y, q.w, q.h, {0, 0, 0, 0}, on ? t.text2 : t.text3);
            ring.radius = 6.5f;
            Painter(whyArt_.image(), scale).box(ring);
        }
        whyArt_.draw(c);
        c.text(q.x + 0.5f * q.w, q.y + 0.5f * q.h, "?", ink(on ? t.text : t.text2), Align::Center, TextStyle::Tiny);
    }
}

// --- Curseur ---------------------------------------------------------------------------------------------------------

Slider::Slider(double min, double max, double step, double from, double neutral, bool vertical)
    : min_(min), max_(max), step_(step), from_(from), neutral_(neutral), vertical_(vertical), value_(from) {}

void Slider::setValue(double value) {
    if (std::fabs(value - value_) < 1e-9 * (max_ - min_)) return;  // aller-retour par l'hôte : pas un mouvement
    value_ = value;
    touch();
}

double Slider::snap(double v) const {
    if (step_ > 0.0) v = std::round((v - min_) / step_) * step_ + min_;
    return std::clamp(v, min_, max_);
}

Rect Slider::body() const {
    if (vertical_) return {frame.x + 0.5f * (frame.w - thickness), frame.y, thickness, frame.h};
    return {frame.x, frame.y + 0.5f * (frame.h - thickness), frame.w, thickness};
}

double Slider::fromPointer(Point p) const {
    // La course de la calotte va d'une marge (10 % de l'épaisseur) à l'autre.
    const Rect b = body();
    const float t = 0.77f * thickness, mg = 0.1f * thickness;
    const float x = vertical_ ? (b.y + b.h - p.y - mg - 0.5f * t) / (b.h - 2 * mg - t) : (p.x - b.x - mg - 0.5f * t) / (b.w - 2 * mg - t);
    return min_ + std::clamp(static_cast<double>(x), 0.0, 1.0) * (max_ - min_);
}

void Slider::change(double v) {
    v = snap(v);
    if (v == value_) return;
    value_ = v;
    touch();
    if (onChange) onChange(v);
}

void Slider::gesture(double v) {
    if (onBegin) onBegin();
    change(v);
    if (onEnd) onEnd();
}

void Slider::pointer(const PointerEvent& e) {
    switch (e.action) {
        case PointerAction::Down:
            if (!e.primary) return;
            if (e.clicks >= 2 && std::isfinite(neutral_)) {  // double-clic : la valeur neutre
                gesture(neutral_);
                return;
            }
            dragging_ = true;
            if (onBegin) onBegin();
            change(fromPointer(e.at));
            return;
        case PointerAction::Move:
            if (dragging_) change(fromPointer(e.at));
            return;
        case PointerAction::Up:
        case PointerAction::Cancel:
            if (!dragging_) return;
            dragging_ = false;
            if (onEnd) onEnd();
            return;
    }
}

bool Slider::wheel(const WheelEvent& e) {
    wheelRest_ += e.steps;
    const float whole = std::trunc(wheelRest_);
    if (whole != 0.0f) {
        wheelRest_ -= whole;
        gesture(value_ + static_cast<double>(whole) * step_);
    }
    return true;
}

bool Slider::key(const KeyEvent& e) {
    double v;
    switch (e.key) {
        case Key::Up:
        case Key::Right: v = value_ + step_; break;
        case Key::Down:
        case Key::Left: v = value_ - step_; break;
        case Key::PageUp: v = value_ + 10 * step_; break;
        case Key::PageDown: v = value_ - 10 * step_; break;
        case Key::Home: v = min_; break;
        case Key::End: v = max_; break;
        default: return false;
    }
    gesture(v);
    return true;
}

void Slider::draw(Canvas& c, float scale) {
    const Tokens& t = tokens();
    const Rect b = body();
    const float h = thickness, u = h / 78.0f, tt = 0.77f * h, mg = 0.1f * h;
    const double n = std::clamp(norm(value_), 0.0, 1.0), f = std::clamp(norm(from_), 0.0, 1.0);
    const double lo = std::min(n, f), hi = std::max(n, f);
    const std::string key = keyOf("%.5f %.5f %.5f %d %d %.2f %.2f", n, lo, hi, focusVisible() ? 1 : 0, light() ? 1 : 0, static_cast<double>(b.w),
                                  static_cast<double>(b.h));
    if (art_.prepare({b.x - 24, b.y - 24, b.w + 48, b.h + 48}, scale, key)) {
        const Point o = art_.origin();
        const float x = b.x - o.x, y = b.y - o.y;
        Painter p(art_.image(), scale, &m::grain());
        const float len = vertical_ ? b.h : b.w;
        const float bed = 0.128f * h, rail = std::max(4.0f, 0.154f * h);
        const float travel = len - 2 * mg - tt, railLen = len - 2 * mg - tt;
        if (!vertical_) {
            p.box(m::relief(x, y, b.w, h, 0.5f * h, t, u));
            p.box(m::controlWell(x + bed, y + bed, b.w - 2 * bed, h - 2 * bed, 0.5f * (h - 2 * bed), u));
            const float rx = x + mg + 0.5f * tt, ry = y + 0.5f * (h - rail);
            p.box(m::sliderRail(rx, ry, railLen, rail));
            if (hi > lo) p.box(m::sliderLight(rx + static_cast<float>(lo) * railLen, ry, static_cast<float>(hi - lo) * railLen, rail, u, false));
            p.box(m::cap(x + mg + static_cast<float>(n) * travel, y + 0.5f * (h - tt), tt, t, u));
        } else {
            p.box(m::relief(x, y, h, b.h, 0.5f * h, t, u));
            p.box(m::controlWell(x + bed, y + bed, h - 2 * bed, b.h - 2 * bed, 0.5f * (h - 2 * bed), u));
            const float rx = x + 0.5f * (h - rail), ry = y + mg + 0.5f * tt;
            p.box(m::sliderRail(rx, ry, rail, railLen));
            if (hi > lo) p.box(m::sliderLight(rx, ry + railLen - static_cast<float>(hi) * railLen, rail, static_cast<float>(hi - lo) * railLen, u, true));
            p.box(m::cap(x + 0.5f * (h - tt), y + b.h - mg - tt - static_cast<float>(n) * travel, tt, t, u));
        }
        if (focusVisible()) p.box(m::focusRing(x, y, b.w, b.h, 0.5f * h, 2.0f, t.focus));
    }
    art_.draw(c);
}

// --- Interrupteur ----------------------------------------------------------------------------------------------------

Switch::Switch(float height) : h_(height) {}

bool Switch::hit(Point p) const { return Rect{frame.x, frame.y, width(), h_}.contains(p); }

double Switch::slide() const {
    if (duration_ <= 0.0 || time_ >= duration_) return slideTo_;
    return slideFrom_ + (slideTo_ - slideFrom_) * easeStandard(time_ / duration_);
}

double Switch::fade() const {
    if (duration_ <= 0.0 || time_ >= duration_) return fadeTo_;
    return fadeFrom_ + (fadeTo_ - fadeFrom_) * easeDefault(time_ / duration_);
}

void Switch::setOn(bool on) {
    if (placed_ && on == on_) return;
    const double target = on ? 1.0 : 0.0;
    if (!placed_ || reducedMotion()) {
        slideFrom_ = slideTo_ = fadeFrom_ = fadeTo_ = target;
        time_ = duration_ = 0.0;
    } else {
        // La calotte (--ease) et la lumière (ease) en 0,3 s ; renversé en route, le mouvement repart d'où il est, sur
        // une durée raccourcie d'autant.
        const double s = slide(), f = fade();
        slideFrom_ = s;
        fadeFrom_ = f;
        slideTo_ = fadeTo_ = target;
        time_ = 0.0;
        duration_ = 0.3 * std::fabs(target - s);
    }
    on_ = on;
    placed_ = true;
    touch();
}

void Switch::setOrigin(bool modified, bool presetOn) {
    if (modified == modified_ && presetOn == presetOn_) return;
    modified_ = modified;
    presetOn_ = presetOn;
    touch();
}
void Switch::setDisabled(bool disabled) {
    if (disabled == disabled_) return;
    disabled_ = disabled;
    touch();
}
void Switch::setBypassed(bool bypassed) {
    if (bypassed == bypassed_) return;
    bypassed_ = bypassed;
    touch();
}

void Switch::toggle() {
    const bool next = !on_;
    setOn(next);  // la calotte part tout de suite ; le propriétaire confirme ensuite par setOn
    if (onToggle) onToggle(next);
}

void Switch::pointer(const PointerEvent& e) {
    if (e.action == PointerAction::Up && !disabled_ && hit(e.at)) toggle();
}

bool Switch::key(const KeyEvent& e) {
    // Espace et Entrée seulement quand on mène l'interface au clavier : après un clic, la barre d'espace reste au
    // logiciel audio (lecture, arrêt).
    if (disabled_ || !focusVisible() || (e.key != Key::Space && e.key != Key::Enter)) return false;
    toggle();
    return true;
}

bool Switch::animate(double seconds, bool reduced) {
    if (time_ >= duration_) return false;
    time_ = reduced ? duration_ : time_ + seconds;
    touch();
    return true;
}

void Switch::draw(Canvas& c, float scale) {
    const Tokens& t = tokens();
    const double slide = this->slide(), fade = this->fade();
    const float h = h_, w = width(), u = h / 66.0f;
    const std::string key = keyOf("%.4f %.4f %d %d%d%d%d %d", slide, fade, light() ? 1 : 0, disabled_ ? 1 : 0, bypassed_ ? 1 : 0, modified_ ? 1 : 0,
                                  presetOn_ ? 1 : 0, focusVisible() ? 1 : 0);
    if (art_.prepare({frame.x - 20, frame.y - 20, w + 40, h + 40}, scale, key)) {
        const Point o = art_.origin();
        const float x = frame.x - o.x, y = frame.y - o.y;
        Image& im = art_.image();
        Painter p(im, scale, &m::grain());
        p.box(m::relief(x, y, w, h, 0.5f * h, t, u));
        const float well = 0.15f * h;
        p.box(m::controlWell(x + well, y + well, w - 2 * well, h - 2 * well, 0.5f * (h - 2 * well), u));
        // La lumière, dévoilée de gauche à droite (clip-path) et en fondu, derrière la calotte qui glisse.
        if (fade > 0.0) {
            Image light(im.width(), im.height());
            Box fill = m::switchLight(x, y, h);
            if (bypassed_) fill.shadows.clear();
            Painter(light, scale).box(fill);
            const float k = static_cast<float>(slide);
            const float right = fill.x + fill.w - ((1.0f - k) * fill.w - 12.0f * k);
            const float cl = fill.x - 12.0f * k, ct = fill.y - 12.0f * k, cb = fill.y + fill.h + 12.0f * k;
            clipToRoundedRect(light, scale, cl, ct, right - cl, cb - ct, 0.5f * std::min(right - cl, cb - ct));
            if (bypassed_) {
                grayscale(light, 1.0f);
                brightness(light, 0.45f);
            }
            opacity(light, static_cast<float>(fade));
            composite(im, light, 0, 0);
        }
        p.box(m::cap(x + 0.076f * h + static_cast<float>(slide) * (w - h), y + 0.076f * h, 0.848f * h, t, u));
        if (modified_) p.box(m::originRing(presetOn_ ? x + w - 0.5f * h : x + 0.5f * h, y + h + 7.0f, t.mark));
        if (focusVisible()) p.box(m::focusRing(x, y, w, h, 0.5f * h, 2.0f, t.focus));
        if (disabled_) opacity(im, 0.45f);
    }
    art_.draw(c);
}

// --- Bouton marche ---------------------------------------------------------------------------------------------------

PowerButton::PowerButton(float diameter) : p_(diameter) {}

bool PowerButton::hit(Point p) const {
    const float r = 0.5f * p_, dx = p.x - frame.x - r, dy = p.y - frame.y - r;
    return dx * dx + dy * dy <= r * r;
}

void PowerButton::setOn(bool on) {
    if (on == on_) return;
    on_ = on;
    touch();
}
void PowerButton::setOrigin(bool modified, bool presetOn) {
    if (modified == modified_ && presetOn == presetOn_) return;
    modified_ = modified;
    presetOn_ = presetOn;
    touch();
}

void PowerButton::toggle() {
    const bool next = !on_;
    setOn(next);
    if (onToggle) onToggle(next);
}

void PowerButton::pointer(const PointerEvent& e) {
    if (e.action == PointerAction::Down || e.action == PointerAction::Cancel) touch();
    if (e.action == PointerAction::Up) {
        touch();
        if (hit(e.at)) toggle();
    }
}

bool PowerButton::key(const KeyEvent& e) {
    if (!focusVisible() || (e.key != Key::Space && e.key != Key::Enter)) return false;
    toggle();
    return true;
}

namespace {
/// L'icône marche (24 × 24 : un trait de 3,5 à 11,5, un arc de rayon 7,5 ouvert en haut), en lignes brisées.
std::vector<std::vector<Point>> powerIcon(float x, float y, float size) {
    const float k = size / 24.0f;
    std::vector<Point> bar = {{x + 12 * k, y + 3.5f * k}, {x + 12 * k, y + 11.5f * k}};
    std::vector<Point> arc;
    const float cx = 12.0f, cy = 7.0f + std::sqrt(7.5f * 7.5f - 5.4f * 5.4f);
    const float a0 = std::atan2(7.0f - cy, 6.6f - cx), a1 = std::atan2(7.0f - cy, 17.4f - cx) - 2.0f * kPi;
    for (int i = 0; i <= 64; ++i) {
        const float a = a0 + (a1 - a0) * static_cast<float>(i) / 64.0f;
        arc.push_back({x + (cx + 7.5f * std::cos(a)) * k, y + (cy + 7.5f * std::sin(a)) * k});
    }
    return {bar, arc};
}
}  // namespace

void PowerButton::draw(Canvas& c, float scale) {
    const Tokens& t = tokens();
    const bool pressed = held() && hit(pointerAt());
    const float p = p_, u = p / 112.0f;
    const std::string key = keyOf("%d %d %d%d%d %d", on_ ? 1 : 0, pressed ? 1 : 0, modified_ ? 1 : 0, presetOn_ ? 1 : 0, focusVisible() ? 1 : 0, light() ? 1 : 0);
    if (art_.prepare({frame.x - 24, frame.y - 24, p + 48, p + 48}, scale, key)) {
        const Point o = art_.origin();
        const float x = frame.x - o.x, y = frame.y - o.y, cx = x + 0.5f * p, cy = y + 0.5f * p;
        Image& im = art_.image();
        Painter painter(im, scale, &m::grain());
        painter.box(m::relief(x, y, p, p, 0.5f * p, t, u));
        const float ring = 0.8f * p;
        painter.box(m::powerRing(cx - 0.5f * ring, cy - 0.5f * ring, ring, u, on_));
        // La face (et son icône) s'enfonce d'un pixel et rétrécit un peu sous le doigt.
        const float face = 0.75f * ring * (pressed ? 0.97f : 1.0f), shift = pressed ? 1.0f : 0.0f;
        painter.box(pressed ? m::capPressed(cx - 0.5f * face, cy - 0.5f * face + shift, face, t) : m::cap(cx - 0.5f * face, cy - 0.5f * face, face, t, u));
        const float icon = 0.3f * p * (pressed ? 0.97f : 1.0f);
        Image glyph(im.width(), im.height());
        Painter g(glyph, scale);
        const Rgba color = on_ ? m::kLedStop : hexColor(0x5D6470);
        for (const auto& line : powerIcon(cx - 0.5f * icon, cy - 0.5f * icon + shift, icon)) g.stroke(line, 2.4f * icon / 24.0f, color);
        if (on_) {
            // Lueur de l'icône allumée ; sur le thème clair, un léger relief (sombre en haut, clair en bas) avant.
            const auto addShadow = [&](float dx, float dy, float blurRadius, Rgba tint) {
                Image layer = dropShadow(glyph, dx * scale, dy * scale, 0.5f * blurRadius * scale, tint);
                composite(layer, glyph, 0, 0);
                glyph = std::move(layer);
            };
            if (t.isLight) {
                addShadow(0, -0.5f, 0, rgb255(0, 0, 0, 0.35f));
                addShadow(0, 0.75f, 0, {1, 1, 1, 0.75f});
                addShadow(0, 0, 6 * u + 1, withAlpha(m::kLedStop, 0.6f));
            } else {
                addShadow(0, 0, 6 * u + 1, withAlpha(m::kLedStop, 0.85f));
            }
        }
        composite(im, glyph, 0, 0);
        if (modified_) painter.box(m::originRing(cx, y + p + 7.0f, t.mark));
        if (focusVisible()) painter.box(m::focusRing(x, y, p, p, 0.5f * p, 2.0f, t.focus));
    }
    art_.draw(c);
}

// --- Sélecteur -------------------------------------------------------------------------------------------------------

Selector::Selector(std::vector<std::string> options) : options_(std::move(options)) {}

void Selector::setSelected(int index) {
    if (index == selected_) return;
    selected_ = index;
    touch();
}
void Selector::setOrigin(int presetIndex) {
    if (presetIndex == origin_) return;
    origin_ = presetIndex;
    touch();
}
void Selector::setTabs(bool tabs) {
    if (tabs == tabs_) return;
    tabs_ = tabs;
    touch();
}

float Selector::preferredWidth(Canvas& c) const {
    float w = 6.0f + 2.0f * static_cast<float>(std::max<std::size_t>(1, options_.size()) - 1);
    for (const std::string& o : options_) w += std::ceil(c.textWidth(o.c_str(), TextStyle::Value)) + 32.0f;
    return w;
}

int Selector::indexAt(Point p) const {
    for (std::size_t i = 0; i < buttons_.size(); ++i)
        if (buttons_[i].contains(p)) return static_cast<int>(i);
    return -1;
}

int Selector::part(Point p) const { return indexAt(p) + 1; }

void Selector::choose(int index) {
    index = std::clamp(index, 0, static_cast<int>(options_.size()) - 1);
    if (index == selected_) return;
    selected_ = index;
    touch();
    if (onSelect) onSelect(index);
}

void Selector::pointer(const PointerEvent& e) {
    if (e.action == PointerAction::Up) {
        const int i = indexAt(e.at);
        if (i >= 0) choose(i);
    }
}

bool Selector::key(const KeyEvent& e) {
    switch (e.key) {
        case Key::Left:
        case Key::Up: choose(selected_ - 1); return true;
        case Key::Right:
        case Key::Down: choose(selected_ + 1); return true;
        case Key::Home: choose(0); return true;
        case Key::End: choose(static_cast<int>(options_.size()) - 1); return true;
        default: return false;
    }
}

void Selector::draw(Canvas& c, float scale) {
    const Tokens& t = tokens();
    // Gorge : 3 px autour, 2 px entre les choix ; chaque choix : 20 px à gauche (voyant), 12 à droite, 26 de haut.
    // Onglets : les choix se partagent la largeur, chacun son texte centré entre le voyant et le bord.
    buttons_.clear();
    std::vector<float> widths;
    float x = frame.x + 3.0f;
    const float n = static_cast<float>(std::max<std::size_t>(1, options_.size()));
    const float share = (frame.w - 6.0f - 2.0f * (n - 1.0f)) / n;
    for (const std::string& o : options_) {
        const float tw = c.textWidth(o.c_str(), TextStyle::Value);
        widths.push_back(tw);
        const float bw = tabs_ ? share : std::ceil(tw) + 32.0f;
        buttons_.push_back({x, frame.y + 3.0f, bw, 26.0f});
        x += bw + 2.0f;
    }
    const float w = x - 2.0f + 3.0f - frame.x;
    std::string key = keyOf("%d %d %d %d %d %.2f", selected_, origin_, focusVisible() ? 1 : 0, light() ? 1 : 0, tabs_ ? 1 : 0, static_cast<double>(w));
    if (art_.prepare({frame.x - 16, frame.y - 16, w + 32, kHeight + 32}, scale, key)) {
        const Point o = art_.origin();
        Painter p(art_.image(), scale, &m::grain());
        p.box(m::groove(frame.x - o.x, frame.y - o.y, w, kHeight));
        for (std::size_t i = 0; i < buttons_.size(); ++i) {
            const Rect& b = buttons_[i];
            const bool on = static_cast<int>(i) == selected_;
            if (on) p.box(tabs_ ? m::tab(b.x - o.x, b.y - o.y, b.w, b.h) : m::segment(b.x - o.x, b.y - o.y, b.w, b.h, t));
            p.box(m::lamp(b.x - o.x + 10.5f, b.y - o.y + 0.5f * b.h, 5.0f, on));
            if (static_cast<int>(i) == origin_) p.box(m::originRing(b.x - o.x + 0.5f * b.w, b.y - o.y + b.h + 7.0f, t.mark));
            if (on && focusVisible()) p.box(m::focusRing(b.x - o.x, b.y - o.y, b.w, b.h, 6.0f, 1.0f, m::kChromeText));
        }
    }
    art_.draw(c);
    for (std::size_t i = 0; i < buttons_.size(); ++i) {
        const Rect& b = buttons_[i];
        const bool on = static_cast<int>(i) == selected_;
        if (tabs_) {
            c.text(b.x + 20.0f + 0.5f * (b.w - 32.0f), b.y + 0.5f * b.h, options_[i].c_str(), ink(on ? m::kChromeText : m::kChromeText2), Align::Center,
                   TextStyle::Value);
            continue;
        }
        c.text(b.x + 20.0f + 0.5f * widths[i], b.y + 0.5f * b.h, options_[i].c_str(), on ? ink(t.keyText) : Color{212, 212, 213, 255}, Align::Center,
               TextStyle::Value);
    }
}

// --- Sélecteur de notes ----------------------------------------------------------------------------------------------

NotePicker::NotePicker(std::array<std::string, 12> names) : names_(std::move(names)) {}

void NotePicker::setMask(int mask) {
    if (mask == mask_) return;
    mask_ = mask;
    touch();
}
void NotePicker::setPresetMask(int mask) {
    if (mask == preset_) return;
    preset_ = mask;
    touch();
}
void NotePicker::setDisabled(bool disabled) {
    if (disabled == disabled_) return;
    disabled_ = disabled;
    touch();
}

Rect NotePicker::keyBox(int i) const {
    const float w = (frame.w - 11 * 3.0f) / 12.0f;
    return {frame.x + static_cast<float>(i) * (w + 3.0f), frame.y, w, kHeight};
}

int NotePicker::indexAt(Point p) const {
    for (int i = 0; i < 12; ++i)
        if (keyBox(i).contains(p)) return i;
    return -1;
}

int NotePicker::part(Point p) const { return indexAt(p) + 1; }

void NotePicker::pointer(const PointerEvent& e) {
    const int i = indexAt(e.at);
    switch (e.action) {
        case PointerAction::Down:
            if (!e.primary || i < 0) return;
            pressedIndex_ = i;
            focusIndex_ = i;
            touch();
            return;
        case PointerAction::Up:
            if (pressedIndex_ >= 0 && i == pressedIndex_ && onToggle) onToggle(i);
            pressedIndex_ = -1;
            touch();
            return;
        case PointerAction::Cancel:
            pressedIndex_ = -1;
            touch();
            return;
        default: return;
    }
}

bool NotePicker::key(const KeyEvent& e) {
    switch (e.key) {
        case Key::Left: focusIndex_ = std::max(0, focusIndex_ - 1); break;
        case Key::Right: focusIndex_ = std::min(11, focusIndex_ + 1); break;
        case Key::Home: focusIndex_ = 0; break;
        case Key::End: focusIndex_ = 11; break;
        case Key::Space:
        case Key::Enter:
            if (!focusVisible()) return false;
            if (onToggle) onToggle(focusIndex_);
            return true;
        default: return false;
    }
    touch();
    return true;
}

void NotePicker::draw(Canvas& c, float scale) {
    const Tokens& t = tokens();
    const std::string key = keyOf("%d %d %d %d %d %d %.2f", mask_, preset_, pressedIndex_, focusVisible() ? focusIndex_ : -1, disabled_ ? 1 : 0,
                                  light() ? 1 : 0, static_cast<double>(frame.w));
    if (art_.prepare({frame.x - 10, frame.y - 10, frame.w + 20, kHeight + 20}, scale, key)) {
        const Point o = art_.origin();
        Image& im = art_.image();
        Painter p(im, scale, &m::grain());
        for (int i = 0; i < 12; ++i) {
            const Rect b = keyBox(i);
            const bool sharp = names_[static_cast<std::size_t>(i)].find('#') != std::string::npos;
            const float down = i == pressedIndex_ ? 1.0f : 0.0f;
            const float x = b.x - o.x, y = b.y - o.y + down;
            p.box(m::noteKey(x, y, b.w, b.h, sharp));
            // Voyant : allumé si la note est permise ; cerclé si elle diffère du preset.
            const bool on = ((mask_ >> i) & 1) != 0, changed = (((mask_ ^ preset_) >> i) & 1) != 0;
            Box lamp = m::lamp(x + 0.5f * b.w, y + 9.0f, 6.0f, on, hexColor(0x8E949C));
            if (!on) lamp.shadows = {{0, 1, 1, 0, rgb255(0, 0, 0, 0.35f), true}};
            if (changed)
                lamp.shadows = {{0, 0, 0, 2, sharp ? hexColor(0x3A404A) : hexColor(0xF6F7F8), false},
                                {0, 0, 0, 3.5f, sharp ? hexColor(0xE6E9EE) : hexColor(0x14171B), false}};
            p.box(lamp);
            if (focusVisible() && i == focusIndex_) p.box(m::focusRing(x, y, b.w, b.h, 3.0f, 2.0f, t.focus));
        }
        if (disabled_) opacity(im, 0.5f);
    }
    art_.draw(c);
    for (int i = 0; i < 12; ++i) {
        const Rect b = keyBox(i);
        const std::string& name = names_[static_cast<std::size_t>(i)];
        const bool sharp = name.find('#') != std::string::npos;
        const float down = i == pressedIndex_ ? 1.0f : 0.0f;
        const Color color = sharp ? Color{195, 201, 209, 255} : Color{74, 80, 88, 255};
        c.text(b.x + 0.5f * b.w, b.y + b.h - 7.0f - 0.5f * normalLine(10.0f) + down, name.c_str(), disabled_ ? Color{color.r, color.g, color.b, 128} : color,
               Align::Center, TextStyle::Caps);
    }
}

// --- Vu-mètre --------------------------------------------------------------------------------------------------------

namespace {

constexpr double kFloor = -60.0;
/// Graduation non linéaire du kit : plus de place pour le haut de l'échelle, là où l'on règle.
constexpr double kMeterPoints[7][2] = {{-60, 0}, {-48, 0.17}, {-36, 0.34}, {-24, 0.51}, {-12, 0.71}, {-6, 0.86}, {0, 1}};
/// Dégradé calé sur la graduation : −60 vert électrique, −24 lime, −12 jaune, −6 orange, 0 rouge.
constexpr double kMeterColors[5][4] = {{0, 0, 255, 60}, {0.51, 157, 255, 0}, {0.71, 255, 232, 0}, {0.86, 255, 140, 0}, {1, 255, 32, 32}};

Rgba meterColor(double p) {
    for (int i = 1; i < 5; ++i) {
        const double* c0 = kMeterColors[i - 1];
        const double* c1 = kMeterColors[i];
        if (p <= c1[0]) {
            const double k = (p - c0[0]) / (c1[0] - c0[0]);
            const auto ch = [&](int j) { return static_cast<int>(std::lround(c0[j] + k * (c1[j] - c0[j]))); };
            return rgb255(ch(1), ch(2), ch(3));
        }
    }
    return rgb255(255, 32, 32);
}

constexpr float kHeadHeight = 16.4f, kRowGap = 4.0f, kBlockHeight = 36.0f, kJack = 14.0f, kJackGap = 8.0f;

}  // namespace

std::string Meter::defaultFormat(double db, char decimal) {
    if (db < kFloor) return "\xE2\x80\x94\xC2\xA0" "dB";
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%.1f", std::fabs(db));
    std::string text = buffer;
    for (char& ch : text)
        if (ch == '.' || ch == ',') ch = decimal;  // le séparateur du C peut dépendre des réglages de langue
    if (db < 0.0 && std::fabs(db) >= 0.05) text = "\xE2\x88\x92" + text;  // pas de « −0,0 »
    return text + "\xC2\xA0" "dB";
}

Meter::Meter(std::string label, bool output)
    : formatDb([](double db) { return defaultFormat(db); }), label_(std::move(label)), output_(output) {}

double Meter::position(double db) {
    if (db <= kFloor) return 0.0;
    if (db >= 0.0) return 1.0;
    for (int i = 1; i < 7; ++i)
        if (db <= kMeterPoints[i][0]) {
            const double* a = kMeterPoints[i - 1];
            const double* b = kMeterPoints[i];
            return a[1] + (db - a[0]) / (b[0] - a[0]) * (b[1] - a[1]);
        }
    return 1.0;
}

void Meter::prepare(double sampleRate) {
    rate_ = sampleRate;
    recent_.clear();
}

void Meter::push(const kbve::LevelFrame& f) {
    if (rate_ <= 0.0 || f.frames <= 0) return;
    std::array<Window, 2> w;
    for (int ch = 0; ch < 2; ++ch) {
        const std::size_t k = static_cast<std::size_t>(ch);
        w[k].squares = output_ ? f.outputSideSquares[k] : f.inputSideSquares[k];
        w[k].peak = output_ ? f.outputSidePeak[k] : f.inputSidePeak[k];
        w[k].frames = f.frames;
    }
    recent_.push_back(w);
    // Les 300 dernières millisecondes.
    int frames = 0;
    for (const auto& r : recent_) frames += r[0].frames;
    while (recent_.size() > 1 && frames - recent_.front()[0].frames >= static_cast<int>(0.3 * rate_)) {
        frames -= recent_.front()[0].frames;
        recent_.erase(recent_.begin());
    }
    for (std::size_t ch = 0; ch < 2; ++ch) {
        double squares = 0.0, peak = 0.0;
        for (const auto& r : recent_) {
            squares += r[ch].squares;
            peak = std::max(peak, r[ch].peak);
        }
        const double average = 10.0 * std::log10(squares / std::max(1, frames) + 1e-12), top = 20.0 * std::log10(peak + 1e-9);
        if (average != average_[ch] || top != peak_[ch]) touch();  // du silence qui passe ne redessine rien
        average_[ch] = average;
        peak_[ch] = top;
    }
}

void Meter::setLevels(double averageLeft, double peakLeft, double averageRight, double peakRight) {
    average_[0] = averageLeft;
    peak_[0] = peakLeft;
    average_[1] = averageRight;
    peak_[1] = peakRight;
    for (int ch = 0; ch < 2; ++ch)
        if (peak_[ch] > held_[ch]) held_[ch] = peak_[ch];
    if (std::max(peakLeft, peakRight) > -0.3) {
        latched_ = true;
        clipLeft_ = 1.5;
    }
    touch();
}

bool Meter::animate(double seconds, bool /*reducedMotion*/) {
    // Vrai seulement si l'aspect change : au repos (plus de mesures, crête retombée), rien n'est redessiné.
    bool changed = false;
    for (int ch = 0; ch < 2; ++ch) {
        if (peak_[ch] >= held_[ch]) {  // crête tenue 1,5 s, puis qui descend de 36 dB par seconde
            changed = changed || held_[ch] != peak_[ch];
            held_[ch] = peak_[ch];
            holdAge_[ch] = 0.0;
        } else {
            holdAge_[ch] += seconds;
            if (holdAge_[ch] > 1.5 && held_[ch] >= kFloor) {
                held_[ch] -= 36.0 * seconds;
                changed = true;
            }
        }
    }
    if (std::max(peak_[0], peak_[1]) > -0.3) {
        changed = changed || !latched_ || clipLeft_ != 1.5;
        latched_ = true;
        clipLeft_ = 1.5;
    } else if (clipLeft_ > 0.0) {
        clipLeft_ = std::max(0.0, clipLeft_ - seconds);
        changed = true;
    }
    if (changed) touch();
    return changed;
}

Rect Meter::blockBox() const {
    const float y = frame.y + kHeadHeight + kRowGap;
    if (output_) return {frame.x, y, frame.w - kJack - kJackGap, kBlockHeight};
    return {frame.x + kJack + kJackGap, y, frame.w - kJack - kJackGap, kBlockHeight};
}

Rect Meter::clipBox() const { return {frame.x + frame.w - clipWidth_, frame.y, clipWidth_, kHeadHeight}; }

int Meter::cellCount() const {
    const float bar = blockBox().w - 6.0f - 13.0f - 13.0f;  // socle, marges du creux, lettre du canal et son écart
    return std::max(8, static_cast<int>(std::floor((bar + 2.0f) / 6.0f)));
}

int Meter::part(Point p) const { return clipBox().contains(p) ? 1 : 0; }

void Meter::pointer(const PointerEvent& e) {
    if (e.action == PointerAction::Up && clipBox().contains(e.at) && latched_) {
        latched_ = false;  // le voyant CLIP s'efface au clic
        clipLeft_ = 0.0;
        touch();
    }
}

TipRequest Meter::tipAt(Point p) const {
    if (clipBox().contains(p)) return {latched_ ? clipOnTip : clipOffTip, clipBox(), false};
    return {tip_, frame, false};
}

Cursor Meter::cursor(Point p) const { return clipBox().contains(p) ? Cursor::Pointer : Cursor::Default; }

Point Meter::jack() const {
    const Rect b = blockBox();
    return output_ ? Point{frame.x + frame.w - 0.5f * kJack, b.y + 0.5f * b.h} : Point{frame.x + 0.5f * kJack, b.y + 0.5f * b.h};
}

float Meter::signal() const {
    const double average = std::max(average_[0], average_[1]);
    return std::clamp(static_cast<float>((average + 48.0) / 30.0), 0.25f, 1.0f);
}

void Meter::draw(Canvas& c, float scale) {
    static const Tokens dark = Tokens::dark();
    const Rect b = blockBox();
    const int n = cellCount();
    const bool clipped = clipLeft_ > 0.0;

    // Le bloc (socle et creux) et la prise, fixes ; le voyant de la prise suit le niveau.
    const Point jackAt = jack();
    const float signal = this->signal();
    if (art_.prepare({frame.x - 16, b.y - 16, frame.w + 32, b.h + 32}, scale, keyOf("%.2f", static_cast<double>(frame.w)))) {
        const Point o = art_.origin();
        Painter p(art_.image(), scale, &m::grain());
        p.box(m::plate(b.x - o.x, b.y - o.y, b.w, b.h, dark, false));
        p.box(m::meterWell(b.x - o.x + 3, b.y - o.y + 3, b.w - 6, b.h - 6));
        p.box(m::jack(jackAt.x - o.x, jackAt.y - o.y));
    }
    art_.draw(c);
    if (jackArt_.prepare({jackAt.x - 12, jackAt.y - 12, 24, 24}, scale, keyOf("%.2f", static_cast<double>(signal)))) {
        const Point o = jackArt_.origin();
        Painter(jackArt_.image(), scale).box(m::jackLight(jackAt.x - o.x, jackAt.y - o.y, signal));
    }
    jackArt_.draw(c);

    // Deux barres de cellules : chacune a sa matière, repeinte quand son état change.
    if (cells_[0].size() != static_cast<std::size_t>(n)) {
        cells_[0].assign(static_cast<std::size_t>(n), Art());
        cells_[1].assign(static_cast<std::size_t>(n), Art());
    }
    const float barX = b.x + 3.0f + 6.0f + 7.0f + 6.0f, rowTop = b.y + 3.0f + 5.0f;
    for (int ch = 0; ch < 2; ++ch) {
        const float rowY = rowTop + static_cast<float>(ch) * 12.0f;
        c.text(b.x + 3.0f + 6.0f + 3.5f, rowY + 4.0f, ch == 0 ? "L" : "R", ink(m::kWellInk), Align::Center, TextStyle::Tiny);
        const int lit = static_cast<int>(std::lround(position(average_[ch]) * n));
        const double pk = held_[ch] < kFloor ? 0.0 : position(held_[ch]);
        const int peak = pk > 0.02 ? std::min(n - 1, static_cast<int>(std::ceil(pk * n)) - 1) : -1;
        for (int i = 0; i < n; ++i) {
            m::CellState state = m::CellState::Off;
            if (clipped) state = m::CellState::Clipped;
            else if (i < lit) state = m::CellState::On;
            else if (i == peak) state = m::CellState::Peak;
            Art& art = cells_[static_cast<std::size_t>(ch)][static_cast<std::size_t>(i)];
            const float x = barX + static_cast<float>(i) * 6.0f, y = rowY + 1.0f;
            if (art.prepare({x - 7, y - 7, 18, 20}, scale, keyOf("%d %d %d", static_cast<int>(state), i, n))) {
                const Point o = art.origin();
                const double k = static_cast<double>(i) / n;
                Painter(art.image(), scale)
                    .box(m::meterCell(x - o.x, y - o.y, 4, 6, meterColor(k), meterColor(k + 1.0 / n), meterColor(k + 0.5 / n), state));
            }
            art.draw(c);
        }
    }

    // Graduation alignée sur les cellules.
    const float barW = static_cast<float>(n) * 6.0f - 2.0f, scaleY = b.y + b.h + kRowGap + 5.0f;
    const Color scaleInk = ink(m::kChromeText3);
    // Un vu-mètre étroit perd les valeurs intermédiaires qui toucheraient leur voisine (les bornes restent).
    struct Mark {
        std::string text;
        float left, right;
    };
    Mark marks[7];
    for (int i = 0; i < 7; ++i) {
        const int db = static_cast<int>(kMeterPoints[i][0]);
        Mark& mk = marks[i];
        mk.text = db < 0 ? "\xE2\x88\x92" + std::to_string(-db) : std::to_string(db);
        const float w = c.textWidth(mk.text.c_str(), TextStyle::Small);
        const float x = i == 0 ? barX : i == 6 ? barX + barW : barX + static_cast<float>(kMeterPoints[i][1]) * barW;
        mk.left = i == 0 ? x : i == 6 ? x - w : x - 0.5f * w;
        mk.right = mk.left + w;
    }
    constexpr float kMarkGap = 4.0f;
    float drawnRight = -1e9f;
    for (int i = 0; i < 7; ++i) {
        const Mark& mk = marks[i];
        if (i > 0 && i < 6 && (mk.left < drawnRight + kMarkGap || mk.right > marks[6].left - kMarkGap)) continue;
        c.text(mk.left, scaleY, mk.text.c_str(), scaleInk, Align::Left, TextStyle::Small);
        drawnRight = mk.right;
    }

    // En-tête : nom (capitales espacées), niveau, voyant CLIP. Le niveau se place entre le nom et le voyant ; sans la
    // place, il perd son unité, puis disparaît (les cellules le montrent toujours).
    const float headY = frame.y + 0.5f * kHeadHeight;
    spacedText(c, frame.x, headY, label_, ink(m::kChromeText2), TextStyle::Caps, 1.4f);
    const float labelRight = frame.x + spacedWidth(c, label_, TextStyle::Caps, 1.4f);
    const float clipText = spacedWidth(c, "CLIP", TextStyle::Tiny, 0.9f);
    clipWidth_ = 4.0f + 8.0f + 5.0f + clipText;
    const Rect cb = clipBox();
    if (clipArt_.prepare({cb.x - 10, cb.y - 6, 30, cb.h + 12}, scale, keyOf("%d", latched_ ? 1 : 0))) {
        const Point o = clipArt_.origin();
        Painter(clipArt_.image(), scale).box(m::clipLamp(cb.x + 4.0f + 4.0f - o.x, headY - o.y, latched_));
    }
    clipArt_.draw(c);
    spacedText(c, cb.x + 17.0f, headY, "CLIP", latched_ ? Color{255, 138, 142, 255} : ink(m::kChromeText3), TextStyle::Tiny, 0.9f);
    const double average = std::max(average_[0], average_[1]);
    std::string level = average < kFloor || !formatDb ? defaultFormat(average) : formatDb(average);
    const float room = cb.x - 8.0f - (labelRight + 8.0f);
    if (c.textWidth(level.c_str(), TextStyle::Value) > room) {
        const std::size_t unit = level.find("\xC2\xA0" "dB");
        if (unit != std::string::npos) level.erase(unit);
    }
    if (c.textWidth(level.c_str(), TextStyle::Value) <= room)
        c.text(cb.x - 8.0f, headY, level.c_str(), clipped ? Color{255, 138, 142, 255} : ink(m::kChromeText), Align::Right, TextStyle::Value);
}

}  // namespace kbve::viz
