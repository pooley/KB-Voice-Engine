#include "kbve/viz/ChainView.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "Draw.h"
#include "Format.h"
#include "kbve/Parameters.h"

namespace kbve::viz {

namespace {
bool sameParams(const EngineParams& a, const EngineParams& b) {
    for (const Parameter& p : parameters())
        if (p.get(a) != p.get(b)) return false;
    return true;
}

/// Le seul réglage qui diffère entre `a` et `b` ; nullptr s'il y en a plusieurs (ou aucun).
const Parameter* singleChange(const EngineParams& a, const EngineParams& b) {
    const Parameter* found = nullptr;
    for (const Parameter& p : parameters())
        if (p.get(a) != p.get(b)) {
            if (found) return nullptr;
            found = &p;
        }
    return found;
}
}  // namespace

bool ChainView::explains(const char* id) const {
    const char* m = module();
    if (m == nullptr) return true;
    const std::size_t n = std::strlen(m);
    return std::strncmp(id, m, n) == 0 && id[n] == '.';
}

void ChainView::setSettings(const EngineParams& current, const EngineParams& initial) {
    const bool initialChanged = !sameParams(initial, initial_);
    const bool currentChanged = !sameParams(current, current_);
    differ_ = !sameParams(current, initial);
    if (!initialChanged && !currentChanged) return;
    // Un seul réglage a bougé, preset inchangé : c'est un geste, il est expliqué s'il concerne cette vue. Un même
    // réglage tiré en continu garde l'état « avant » du début du geste.
    const Parameter* moved = initialChanged ? nullptr : singleChange(current_, current);
    if (moved != nullptr && explains(moved->id)) {
        if (changed_ != moved->id || emphasis() <= 0.0) gestureStarted();
        changed_ = moved->id;
        changedValue_ = moved->get(current);
        focusAge_ = 0.0;
    } else {
        changed_.clear();
        focusAge_ = kExplainSeconds + kFadeSeconds;
    }
    current_ = current;
    initial_ = initial;
    touch();
}

void ChainView::update(const ShadowChain& chain, double seconds) {
    if (seconds > 0.0) {
        glide_ = std::min(kGlideSeconds, glide_ + seconds);
        focusAge_ = std::min(kExplainSeconds + kFadeSeconds, focusAge_ + seconds);
    }
    if (chain.paused() != paused_ || (chain.lastVoiced() >= 0) != voiced_) touch();
    paused_ = chain.paused();
    voiced_ = chain.lastVoiced() >= 0;
    frameSeconds_ = std::max(0.0, seconds);
    refresh(chain);
}

void ChainView::setPointer(bool inside, float x, float y) noexcept {
    pointerInside_ = inside;
    pointerX_ = x;
    pointerY_ = y;
}

double ChainView::emphasis() const noexcept {
    if (changed_.empty()) return 0.0;
    if (focusAge_ <= kExplainSeconds) return 1.0;
    return std::max(0.0, 1.0 - (focusAge_ - kExplainSeconds) / kFadeSeconds);
}

bool ChainView::animating() const noexcept {
    const bool fading = !changed_.empty() && focusAge_ > kExplainSeconds && focusAge_ < kExplainSeconds + kFadeSeconds;
    return glide_ < kGlideSeconds || fading || (moving() && hasData_);
}

ViewState ChainView::state() const noexcept {
    if (module() != nullptr && !moduleOn(module())) return ViewState::Inactive;
    if (!voiced_) return ViewState::NoSignal;
    return paused_ ? ViewState::Paused : ViewState::Live;
}

double ChainView::glided(double from, double to) const noexcept {
    if (glide_ >= kGlideSeconds) return to;
    const double rest = 1.0 - glide_ / kGlideSeconds;
    return to + (from - to) * rest * rest * rest;
}

std::string ChainView::name(const ViewLabels& l, const std::string& id) {
    const char* text = l.parameterName ? l.parameterName(id.c_str()) : nullptr;
    return std::string(text ? text : id.c_str());
}

bool ChainView::moduleOn(const char* module) const noexcept {
    const Parameter* p = findParameter((std::string(module) + ".enabled").c_str());
    return p == nullptr || p->get(current_) >= 0.5;
}

std::string ChainView::previousOf(const char* id, const std::string& formatted) const {
    const Parameter* p = findParameter(id);
    return p != nullptr && p->get(initial_) != p->get(current_) ? formatted : std::string();
}

float ChainView::leftMargin(Canvas& c, const ViewLabels& l) const {
    (void)l;
    return c.textWidth((std::string(format::kMinus) + "60 dB").c_str()) + 8.0f;
}

std::string ChainView::explanation(const ViewLabels& l) const {
    if (emphasis() <= 0.0) return std::string();
    const Parameter* p = findParameter(changed_.c_str());
    if (p == nullptr) return std::string();
    const std::string id = p->id;
    const std::size_t dot = id.find('.');
    // Vue d'un module : son nom est déjà en tête. Vue du timbre : le module du réglage est rappelé.
    const std::string prefix = module() == nullptr ? name(l, id.substr(0, dot) + ".enabled") + " \xC2\xB7 " : std::string();
    std::string text;
    if (id.compare(dot + 1, std::string::npos, "enabled") == 0) {
        text = name(l, id.substr(0, dot) + ".enabled") + " " + (changedValue_ >= 0.5 ? l.on : l.off);
    } else {
        std::string value;
        if (p->kind == Parameter::Kind::Toggle) value = changedValue_ >= 0.5 ? l.on : l.off;
        else value = format::number(changedValue_, p->kind == Parameter::Kind::Integer ? 0 : 2, false, l.decimal);
        const std::string unit = p->unit;
        if (unit == "st") value += std::string("\xC2\xA0") + l.semitones;
        else if (!unit.empty()) value += "\xC2\xA0" + unit;
        text = prefix + name(l, id) + " " + value;
    }
    const std::string measured = effect(l);
    return measured.empty() ? text : text + l.colon + measured;
}

void ChainView::draw(Canvas& c, float width, float height, const Theme& t, const ViewLabels& l) {
    draw::FrameContent f;
    f.title = title_;
    f.selectable = selectable_;
    f.state = state();
    f.legend = {inputAsSilhouette() ? LegendEntry{l.frame.input, format::scaleAlpha(t.input, draw::kSilhouetteAlpha), 6.0f, false}
                                    : LegendEntry{l.frame.input, t.input, draw::kInputWidth, false},
                {l.frame.preset, t.initial, draw::kTraceWidth, false},
                {l.frame.current, t.current, draw::kLineWidth, false}};
    f.metrics = metrics(l);
    f.highlight = explained();
    f.description = f.state == ViewState::Inactive ? format::fill(l.moduleOff, name(l, std::string(module()) + ".enabled"))
                                                   : description(l);
    f.explanation = explanation(l);
    f.explanationAlpha = emphasis();
    f.leftMargin = leftMargin(c, l);
    f.rightMargin = rightMargin(c, l);
    f.topExtra = topExtra(c);
    const draw::PlotArea a = draw::frame(c, t, l.frame, width, height, f);
    titleRight_ = a.titleRight;
    headerBottom_ = a.headerBottom;
    if (!a.visible) return;
    if (!hasData_) {
        draw::noSignal(c, t, l.frame, a);
        return;
    }
    drawPlot(c, a.left, a.top, a.right, a.bottom, t, l);
    if (f.state == ViewState::Inactive) draw::dim(c, t, a);
}

}  // namespace kbve::viz
