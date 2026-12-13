#include <algorithm>
#include <cmath>

#include "Draw.h"
#include "Format.h"
#include "kbve/Reverb.h"
#include "kbve/util/Biquad.h"
#include "kbve/viz/ModuleViews.h"

namespace kbve::viz {

namespace {
constexpr double kFloorDb = -60.0;  // bas de l'échelle
constexpr double kProbeHz = 1000.0; // niveau mesuré à 1 kHz, au cœur de la voix
constexpr int kBlock = 4096;
}  // namespace

void ReverbView::prepare(double sampleRate) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    const auto slices = static_cast<std::size_t>(kSeconds / kSlice);
    for (int w = 0; w < 2; ++w) {
        curve_[w].assign(slices, kMissingDb);
        from_[w] = curve_[w];
        decay_[w] = end_[w] = 0.0;
    }
    generation_[0] = generation_[1] = ~std::uint64_t{0};
    hasData_ = false;
}

void ReverbView::compute(int which, const EngineParams& params) {
    Decay decay = measureDecay(params, sampleRate_);
    curve_[which] = std::move(decay.curve);
    decay_[which] = decay.seconds;
    end_[which] = decay.end;
}

ReverbView::Decay ReverbView::measureDecay(const EngineParams& params, double sampleRate) {
    // Le module seul reçoit un son bref (une impulsion, sur les deux canaux) ; la réverbération seule (la voix
    // retirée), filtrée autour de 1 kHz, donne son énergie par tranche de 10 ms, rapportée à celle de la voix.
    Decay out;
    std::vector<double>& curve = out.curve;
    curve.assign(static_cast<std::size_t>(kSeconds / kSlice), kMissingDb);
    if (!params.reverbEnabled || params.reverb.mix <= 0.0) return out;
    Reverb reverb;
    reverb.setParams(params.reverb);
    reverb.prepare({sampleRate, kBlock, 2});
    const auto total = static_cast<std::size_t>(kSeconds * sampleRate);
    std::vector<float> left(total, 0.0f), right(total, 0.0f);
    left[0] = right[0] = 1.0f;
    for (std::size_t start = 0; start < total; start += kBlock) {
        float* channels[2] = {left.data() + start, right.data() + start};
        reverb.process(channels, 2, static_cast<int>(std::min<std::size_t>(kBlock, total - start)));
    }
    left[0] -= 1.0f;  // la réverbération seule
    Biquad band, reference;
    band.design(Biquad::Type::BandPass, sampleRate, kProbeHz, 1.4);
    reference.design(Biquad::Type::BandPass, sampleRate, kProbeHz, 1.4);
    const auto slice = static_cast<std::size_t>(kSlice * sampleRate);
    double voice = 0.0;  // la voix (l'impulsion) dans la même bande, sur une tranche
    for (std::size_t i = 0; i < slice; ++i) {
        const double v = reference.process(i == 0 ? 1.0f : 0.0f);
        voice += v * v;
    }
    for (std::size_t k = 0; k < curve.size() && (k + 1) * slice <= total; ++k) {
        double e = 0.0;
        for (std::size_t i = k * slice; i < (k + 1) * slice; ++i) {
            const double v = band.process(left[i]);
            e += v * v;
        }
        curve[k] = 10.0 * std::log10(e / voice + 1e-30);
    }
    // Durée : pente de l'extinction entre -5 et -35 dB sous le maximum, prolongée jusqu'à -60 dB.
    const auto top = static_cast<std::size_t>(std::max_element(curve.begin(), curve.end()) - curve.begin());
    double t5 = -1.0, t35 = -1.0;
    for (std::size_t k = top; k < curve.size(); ++k) {
        if (t5 < 0.0 && curve[k] < curve[top] - 5.0) t5 = kSlice * static_cast<double>(k);
        if (t35 < 0.0 && curve[k] < curve[top] - 35.0) t35 = kSlice * static_cast<double>(k);
    }
    if (t5 >= 0.0 && t35 > t5) out.seconds = 2.0 * (t35 - t5);
    for (std::size_t k = curve.size(); k-- > top;)
        if (curve[k] >= kFloorDb) {
            out.end = kSlice * static_cast<double>(k + 1);
            break;
        }
    return out;
}

void ReverbView::refresh(const ShadowChain& chain) {
    bool changed = false;
    for (int w = 0; w < 2; ++w) changed = changed || chain.generation(static_cast<ShadowChain::Which>(w)) != generation_[w];
    if (!changed) return;
    // Départ de la glissade : les courbes telles qu'elles sont montrées à cet instant.
    for (int w = 0; w < 2; ++w)
        for (std::size_t k = 0; k < curve_[w].size(); ++k) from_[w][k] = glided(from_[w][k], curve_[w][k]);
    for (int w = 0; w < 2; ++w) {
        const auto which = static_cast<ShadowChain::Which>(w);
        if (chain.generation(which) == generation_[w]) continue;
        generation_[w] = chain.generation(which);
        compute(w, chain.params(which));
        if (!hasData_) from_[w] = curve_[w];
    }
    if (hasData_) startGlide();
    hasData_ = true;
    touch();
}

double ReverbView::levelDb(int which, double seconds) const noexcept {
    const auto k = static_cast<std::size_t>(std::max(0.0, seconds / kSlice));
    return k < curve_[which].size() ? curve_[which][k] : kMissingDb;
}

std::vector<Metric> ReverbView::metrics(const ViewLabels& l) const {
    const ReverbParams& r = current().reverb;
    const ReverbParams& p = initial().reverb;
    const auto seconds = [&](double v) { return format::number(v, 1, false, l.decimal); };
    const auto percent = [&](double v) { return format::fill(l.percent, format::number(100.0 * v, 0, false, l.decimal)); };
    const bool decayMoved = std::fabs(decay_[0] - decay_[1]) >= 0.05 && decay_[0] > 0.0;
    return {{l.decay, decay_[1] > 0.0 ? format::withUnit(seconds(decay_[1]), "s") : std::string("\xE2\x80\x94"),
             decayMoved ? seconds(decay_[0]) : std::string(), "reverb.decay"},
            {l.size, percent(r.size), previousOf("reverb.size", percent(p.size)), "reverb.size"},
            {l.level, percent(r.mix), previousOf("reverb.mix", percent(p.mix)), "reverb.mix"}};
}

std::string ReverbView::description(const ViewLabels& l) const {
    return l.reverbText;
}

std::string ReverbView::effect(const ViewLabels& l) const {
    return format::fill(l.decayEffect, format::number(decay_[1], 1, false, l.decimal));
}

void ReverbView::drawPlot(Canvas& c, float left, float top, float right, float bottom, const Theme& t,
                          const ViewLabels& l) {
    const float lh = c.lineHeight();
    // Durée montrée : jusqu'à l'extinction de la plus longue des deux courbes, au moins 0,5 s.
    const double span = std::clamp(std::max(end_[0], end_[1]) * 1.05, 0.5, kSeconds);
    const float inset = 8.0f;  // la voix, à l'instant zéro, décollée de l'axe
    const auto X = [&](double s) { return left + inset + static_cast<float>(s / span) * (right - left - inset); };
    const auto Y = [&](double db) {
        return bottom - static_cast<float>((std::clamp(db, kFloorDb, 0.0) - kFloorDb) / -kFloorDb) * (bottom - top);
    };
    draw::levelAxis(c, t, l.db, l.decimal, Y, 0.0f, static_cast<float>(kFloorDb), 20.0f, 10.0f, left, right);

    double tick = 0.1;
    for (double candidate : {0.1, 0.25, 0.5, 1.0, 2.0})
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

    // La voix (son bref, 0 dB), puis l'extinction de la réverbération : trace du preset, réglage en cours.
    const Color input = format::scaleAlpha(t.input, 1.0 - 0.5 * emphasis());
    c.line({X(0.0), bottom}, {X(0.0), Y(0.0)}, input, 2.0f);
    c.dot({X(0.0), Y(0.0)}, 3.0f, input);
    std::vector<Point> curves[2];
    for (int w = 0; w < 2; ++w)
        for (std::size_t k = 0; k < curve_[w].size(); ++k) {
            const double s = kSlice * (static_cast<double>(k) + 0.5);
            if (s > span) break;
            const double db = glided(from_[w][k], curve_[w][k]);
            if (db < kFloorDb) {  // pas encore commencée (pré-délai), ou éteinte : la courbe s'arrête là
                if (!curves[w].empty()) break;
                continue;
            }
            curves[w].push_back({X(s), Y(db)});
        }
    c.clip(left, top, right - left, bottom - top);
    draw::trio(c, t, {}, curves[0], curves[1], t.input, t.current);
    c.resetClip();

    if (!pointerInside_ || pointerX_ < left || pointerX_ > right || pointerY_ < top || pointerY_ > bottom) return;
    const double s = std::clamp(static_cast<double>((pointerX_ - X(0.0)) / (right - X(0.0))) * span, 0.0, span);
    c.line({pointerX_, top}, {pointerX_, bottom}, t.axis, 1.0f);
    const auto row = [&](int w) {
        const double db = levelDb(w, s);
        return db <= kMissingDb + 1.0 ? std::string("\xE2\x80\x94") : format::withUnit(format::number(db, 0, false, l.decimal), l.db);
    };
    draw::tooltip(c, t, pointerX_, pointerY_, right + draw::kPad, top, bottom,
                  format::withUnit(format::number(s, 2, false, l.decimal), "s"),
                  {{std::string(l.frame.preset) + l.colon + row(0), t.initial, draw::kTraceWidth},
                   {std::string(l.frame.current) + l.colon + row(1), t.current, draw::kLineWidth}});
}

}  // namespace kbve::viz
