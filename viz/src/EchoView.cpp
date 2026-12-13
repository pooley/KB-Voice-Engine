#include <algorithm>
#include <cmath>

#include "Draw.h"
#include "Format.h"
#include "kbve/Delay.h"
#include "kbve/viz/ModuleViews.h"

namespace kbve::viz {

namespace {
constexpr double kMaxSeconds = 3.0;       // durée montrée après le son bref
constexpr double kComputeSeconds = 12.0;  // durée calculée : les répétitions audibles sont toutes comptées
constexpr double kFloorDb = -48.0;        // bas de l'échelle ; les répétitions plus faibles ne sont plus dessinées
constexpr double kProbeHz = 1000.0;       // niveau d'une répétition : son gain à 1 kHz, au cœur de la voix
constexpr double kTwoPi = 6.28318530717958647692;
constexpr int kBlock = 4096;
}  // namespace

void EchoView::prepare(double sampleRate) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    for (int w = 0; w < 2; ++w) {
        taps_[w].clear();
        from_[w].clear();
    }
    generation_[0] = generation_[1] = ~std::uint64_t{0};
    hasData_ = false;
}

void EchoView::compute(int which, const EngineParams& params) {
    taps_[which] = measureTaps(params, sampleRate_);
}

std::vector<EchoView::Tap> EchoView::measureTaps(const EngineParams& params, double sampleRate) {
    // Le module seul reçoit un son bref (une impulsion). Chaque répétition est mesurée autour de son instant par son
    // gain à 1 kHz (le maximum d'une impulsion filtrée sous-estimerait ce qu'on entend d'une voix).
    std::vector<Tap> taps;
    if (!params.delayEnabled || params.delay.mix <= 0.0) return taps;
    Delay delay;
    delay.setParams(params.delay);
    delay.prepare({sampleRate, kBlock, 1});
    const double period = Delay::periodSeconds(params.delay);
    const auto step = static_cast<std::size_t>(std::lround(period * sampleRate));
    const std::size_t total = static_cast<std::size_t>(kComputeSeconds * sampleRate) + step;
    std::vector<float> x(total, 0.0f);
    x[0] = 1.0f;
    for (std::size_t start = 0; start < total; start += kBlock) {
        float* channel[1] = {x.data() + start};
        delay.process(channel, 1, static_cast<int>(std::min<std::size_t>(kBlock, total - start)));
    }
    const std::size_t before = std::min(step / 4, static_cast<std::size_t>(0.002 * sampleRate));
    const std::size_t after = std::min(step / 2, static_cast<std::size_t>(0.010 * sampleRate));
    const double w = kTwoPi * kProbeHz / sampleRate;
    for (std::size_t k = 1; k * step + after < total; ++k) {
        double re = 0.0, im = 0.0;
        for (std::size_t i = k * step - before; i < k * step + after; ++i) {
            re += static_cast<double>(x[i]) * std::cos(w * static_cast<double>(i));
            im += static_cast<double>(x[i]) * std::sin(w * static_cast<double>(i));
        }
        const double db = 20.0 * std::log10(std::sqrt(re * re + im * im) + 1e-12);
        if (db < kFloorDb - 12.0) break;
        taps.push_back({static_cast<double>(k) * period, db});
    }
    return taps;
}

void EchoView::refresh(const ShadowChain& chain) {
    bool changed = false;
    for (int w = 0; w < 2; ++w) changed = changed || chain.generation(static_cast<ShadowChain::Which>(w)) != generation_[w];
    if (!changed) return;
    // Départ de la glissade : ce qui est montré à cet instant, pour les deux courbes.
    std::vector<Tap> shown[2];
    for (int w = 0; w < 2; ++w) {
        shown[w] = taps_[w];
        for (std::size_t k = 0; k < shown[w].size() && k < from_[w].size(); ++k) {
            shown[w][k].seconds = glided(from_[w][k].seconds, taps_[w][k].seconds);
            shown[w][k].db = glided(from_[w][k].db, taps_[w][k].db);
        }
    }
    for (int w = 0; w < 2; ++w) {
        const auto which = static_cast<ShadowChain::Which>(w);
        if (chain.generation(which) != generation_[w]) {
            generation_[w] = chain.generation(which);
            compute(w, chain.params(which));
        }
        // Même nombre de répétitions : elles glissent vers leur nouvelle place ; sinon, elles y sont d'emblée.
        from_[w] = hasData_ && shown[w].size() == taps_[w].size() ? shown[w] : taps_[w];
    }
    if (hasData_) startGlide();
    hasData_ = true;
    touch();
}

int EchoView::repeats(int which) const noexcept {
    int n = 0;
    for (const Tap& tap : taps_[which]) n += tap.db >= kAudibleDb ? 1 : 0;
    return n;
}

std::vector<Metric> EchoView::metrics(const ViewLabels& l) const {
    const DelayParams& d = current().delay;
    const DelayParams& p = initial().delay;
    const auto ms = [&](double v) { return format::number(v, 0, false, l.decimal); };
    const auto percent = [&](double v) { return format::fill(l.percent, format::number(100.0 * v, 0, false, l.decimal)); };
    const auto count = [&](int v) { return format::number(v, 0, false, l.decimal); };
    return {{l.time, format::withUnit(ms(d.timeMs), l.ms), previousOf("delay.time", ms(p.timeMs)), "delay.time"},
            {l.repeats, count(repeats(1)), repeats(0) != repeats(1) ? count(repeats(0)) : std::string(), "delay.feedback"},
            {l.level, percent(d.mix), previousOf("delay.mix", percent(p.mix)), "delay.mix"}};
}

std::string EchoView::description(const ViewLabels& l) const {
    return current().delay.pingPong ? std::string(l.echoText) + l.pingPongText : std::string(l.echoText);
}

std::string EchoView::effect(const ViewLabels& l) const {
    return format::fill(l.repeatsEffect, format::number(repeats(1), 0, false, l.decimal));
}

void EchoView::drawPlot(Canvas& c, float left, float top, float right, float bottom, const Theme& t,
                        const ViewLabels& l) {
    const float lh = c.lineHeight();
    // Répétitions telles qu'elles sont montrées (en cours de glissade éventuellement).
    std::vector<Tap> shown[2];
    for (int w = 0; w < 2; ++w) {
        shown[w] = taps_[w];
        for (std::size_t k = 0; k < shown[w].size() && k < from_[w].size(); ++k) {
            shown[w][k].seconds = glided(from_[w][k].seconds, taps_[w][k].seconds);
            shown[w][k].db = glided(from_[w][k].db, taps_[w][k].db);
        }
    }
    // Durée montrée : jusqu'à la dernière répétition visible, au moins trois répétitions et demie, au plus 3 s.
    double span = 0.4;
    for (int w = 0; w < 2; ++w) {
        if (shown[w].empty()) continue;
        const double period = shown[w].front().seconds;
        double last = period;
        for (const Tap& tap : shown[w])
            if (tap.db >= kFloorDb) last = tap.seconds;
        span = std::max({span, last + 0.5 * period, 3.5 * period});
    }
    span = std::min(span, kMaxSeconds);
    const float inset = 8.0f;  // la voix, à l'instant zéro, décollée de l'axe
    const auto X = [&](double s) { return left + inset + static_cast<float>(s / span) * (right - left - inset); };
    const auto Y = [&](double db) {
        return bottom - static_cast<float>((std::clamp(db, kFloorDb, 0.0) - kFloorDb) / -kFloorDb) * (bottom - top);
    };
    draw::levelAxis(c, t, l.db, l.decimal, Y, 0.0f, static_cast<float>(kFloorDb), 12.0f, 0.0f, left, right);

    // Temps : graduations régulières, la première chiffrée avec son unité.
    double tick = 0.05;
    for (double candidate : {0.05, 0.1, 0.25, 0.5, 1.0})
        if (span / candidate <= 6.0) {
            tick = candidate;
            break;
        }
    c.line({left, bottom}, {right, bottom}, t.axis, 1.0f);
    bool first = true;
    for (double s = tick; s <= span + 1e-9; s += tick) {
        const float x = X(s);
        c.line({x, bottom}, {x, bottom + 4.0f}, t.axis, 1.0f);
        const std::string value = format::number(s, 2, false, l.decimal);
        const std::string label = first ? format::withUnit(value, "s") : value;
        if (x + 0.5f * c.textWidth(label.c_str()) <= right + draw::kPad)
            c.text(x, bottom + 6.0f + 0.5f * lh, label.c_str(), t.inkSecondary, Align::Center);
        first = false;
    }

    // La voix (son bref, 0 dB), puis les répétitions : trace du preset dessous, réglage en cours dessus.
    const Color input = format::scaleAlpha(t.input, 1.0 - 0.5 * emphasis());
    c.line({X(0.0), bottom}, {X(0.0), Y(0.0)}, input, 2.0f);
    c.dot({X(0.0), Y(0.0)}, 3.0f, input);
    c.clip(left, top - 4.0f, right - left, bottom - top + 4.0f);
    // Preset : un repère à son niveau (visible même quand les temps coïncident avec le réglage en cours).
    for (const Tap& tap : shown[0])
        if (tap.db >= kFloorDb && tap.seconds <= span)
            c.line({X(tap.seconds) - 7.0f, Y(tap.db)}, {X(tap.seconds) + 7.0f, Y(tap.db)}, t.initial, draw::kTraceWidth);
    for (const Tap& tap : shown[1]) {
        if (tap.db < kFloorDb || tap.seconds > span) continue;
        const Point foot{X(tap.seconds), bottom}, head{X(tap.seconds), Y(tap.db)};
        c.line(foot, head, t.surface, draw::kLineWidth + 1.5f);
        c.line(foot, head, t.current, draw::kLineWidth);
        c.dot(head, 3.0f, t.current);
    }
    c.resetClip();

    if (!pointerInside_ || pointerX_ < left || pointerX_ > right || pointerY_ < top || pointerY_ > bottom || shown[1].empty())
        return;
    std::size_t nearest = 0;
    for (std::size_t k = 1; k < shown[1].size(); ++k)
        if (std::fabs(X(shown[1][k].seconds) - pointerX_) < std::fabs(X(shown[1][nearest].seconds) - pointerX_)) nearest = k;
    const auto row = [&](const Tap& tap) {
        return format::withUnit(format::number(tap.seconds, 2, false, l.decimal), "s") + " \xC2\xB7 " +
               format::withUnit(format::number(tap.db, 0, false, l.decimal), l.db);
    };
    std::vector<draw::TipRow> rows;
    if (nearest < shown[0].size())
        rows.push_back({std::string(l.frame.preset) + l.colon + row(shown[0][nearest]), t.initial, draw::kTraceWidth});
    rows.push_back({std::string(l.frame.current) + l.colon + row(shown[1][nearest]), t.current, draw::kLineWidth});
    c.line({X(shown[1][nearest].seconds), top}, {X(shown[1][nearest].seconds), bottom}, t.axis, 1.0f);
    draw::tooltip(c, t, pointerX_, pointerY_, right + draw::kPad, top, bottom,
                  std::string(l.repeats) + " " + format::number(static_cast<double>(nearest + 1), 0, false, l.decimal), rows);
}

}  // namespace kbve::viz
