#include "kbve/viz/SpectrumView.h"

#include <algorithm>
#include <cmath>

#include "Draw.h"
#include "Format.h"

namespace kbve::viz {

namespace {
constexpr double kSpanDb = 60.0;       // hauteur de l'échelle
constexpr double kNoticeableDb = 1.0;  // écart de zone mentionné dans la synthèse
}  // namespace

void SpectrumView::prepare(double sampleRate) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    size_ = sampleRate_ > 50000.0 ? 4096 : 2048;  // fenêtre d'environ 45 ms
    hop_ = size_ / 2;
    spectrum_.prepare(sampleRate_, size_, 50.0, std::min(16000.0, 0.45 * sampleRate_));
    frames_.assign(static_cast<std::size_t>(4.0 * sampleRate_) / hop_ + 2, Frame{});
    for (Frame& f : frames_)
        for (auto& p : f.power) p.assign(spectrum_.bands(), 0.0f);
    window_.assign(size_, 0.0f);
    for (int c = 0; c < 3; ++c) {
        target_[c].assign(spectrum_.bands(), -kSpanDb);
        from_[c] = target_[c];
    }
    frameStart_ = frameCount_ = 0;
    analyzed_ = 0;
    generation_[0] = generation_[1] = ~std::uint64_t{0};
    hasData_ = false;
}

void SpectrumView::analyze(const ShadowChain& chain, Frame& frame, int curve) {
    const long long begin = frame.end - static_cast<long long>(size_);
    if (curve == 0) chain.copy(ShadowChain::Current, 0, begin, size_, window_.data());
    else chain.copy(curve == 1 ? ShadowChain::Initial : ShadowChain::Current, ShadowChain::kStages, begin, size_, window_.data());
    if (curve == 0) {
        double sum = 0.0;
        for (float x : window_) sum += static_cast<double>(x) * x;
        frame.voiced = 10.0 * std::log10(sum / static_cast<double>(size_) + 1e-20) > ShadowChain::kVoiceDb;
    }
    spectrum_.analyze(window_.data(), frame.power[curve].data());
}

void SpectrumView::refresh(const ShadowChain& chain) {
    if (frames_.empty()) return;
    if (chain.received() < analyzed_) {  // chaîne remise à zéro (autre filtre suivi)
        frameStart_ = frameCount_ = 0;
        analyzed_ = 0;
        hasData_ = false;
    }
    const long long oldest = chain.oldest(), processed = chain.processed();
    while (frameCount_ > 0 && frames_[frameStart_].end - static_cast<long long>(size_) < oldest) {
        frameStart_ = (frameStart_ + 1) % frames_.size();
        --frameCount_;
    }
    bool changed = false, recomputed = false;
    // Voix produite recalculée (réglage changé) : son spectre est refait dans chaque trame gardée.
    for (int w = 0; w < 2; ++w) {
        const auto which = static_cast<ShadowChain::Which>(w);
        if (chain.generation(which) == generation_[w]) continue;
        generation_[w] = chain.generation(which);
        for (std::size_t k = 0; k < frameCount_; ++k) {
            Frame& f = frames_[(frameStart_ + k) % frames_.size()];
            if (f.end <= processed) analyze(chain, f, w + 1);
        }
        changed = recomputed = true;
    }
    // Nouvelles trames, une par saut, alignées sur les indices de la chaîne.
    const auto hop = static_cast<long long>(hop_);
    long long end = std::max(analyzed_ + hop, (oldest + static_cast<long long>(size_) + hop - 1) / hop * hop);
    for (; end <= processed; end += hop) {
        std::size_t slot;
        if (frameCount_ < frames_.size()) {
            slot = (frameStart_ + frameCount_) % frames_.size();
            ++frameCount_;
        } else {
            slot = frameStart_;
            frameStart_ = (frameStart_ + 1) % frames_.size();
        }
        frames_[slot].end = end;
        for (int c = 0; c < 3; ++c) analyze(chain, frames_[slot], c);
        analyzed_ = end;
        changed = true;
    }
    if (!changed) return;
    touch();
    if (recomputed && hasData_) {
        for (int c = 0; c < 3; ++c)
            for (std::size_t b = 0; b < spectrum_.bands(); ++b) from_[c][b] = shownDb(static_cast<Curve>(c), b);
        startGlide();
    }
    average();
}

void SpectrumView::average() {
    const std::size_t bands = spectrum_.bands();
    std::vector<double> sum[3];
    for (auto& s : sum) s.assign(bands, 0.0);
    std::size_t voiced = 0;
    for (std::size_t k = 0; k < frameCount_; ++k) {
        const Frame& f = frames_[(frameStart_ + k) % frames_.size()];
        if (!f.voiced) continue;
        ++voiced;
        for (int c = 0; c < 3; ++c)
            for (std::size_t b = 0; b < bands; ++b) sum[c][b] += f.power[c][b];
    }
    if (voiced == 0) return;  // aucune voix gardée : la vue garde ce qu'elle montre
    // Énergie de chaque bande (densité × largeur), rapportée à l'énergie totale : niveaux égalisés.
    for (int c = 0; c < 3; ++c) {
        double total = 0.0, weighted = 0.0;
        for (std::size_t b = 0; b < bands; ++b) {
            const double energy = sum[c][b] * spectrum_.width(b);
            total += energy;
            weighted += energy * spectrum_.center(b);
        }
        for (std::size_t b = 0; b < bands; ++b)
            target_[c][b] = 10.0 * std::log10(std::max(sum[c][b] * spectrum_.width(b) / std::max(total, 1e-30), 1e-12));
        brightness_[c] = total > 0.0 ? weighted / total : 0.0;
    }
    if (!hasData_)
        for (int c = 0; c < 3; ++c) from_[c] = target_[c];
    hasData_ = true;
}

double SpectrumView::regionDb(Curve curve, std::size_t region) const noexcept {
    double sum = 0.0;
    for (std::size_t b = 0; b < spectrum_.bands(); ++b)
        if (spectrum_.center(b) >= draw::kRegionEdges[region] && spectrum_.center(b) < draw::kRegionEdges[region + 1])
            sum += std::pow(10.0, levelDb(curve, b) / 10.0);
    return 10.0 * std::log10(sum + 1e-30);
}

std::vector<Metric> SpectrumView::metrics(const ViewLabels& l) const {
    std::vector<Metric> out;
    if (!hasData_) return out;
    const Curve reference = differ() ? Curve::Initial : Curve::Input;
    const auto hz = [&](double v) { return format::number(v, 0, false, l.decimal) + "\xC2\xA0" + l.hz; };
    out.push_back({l.brightness, hz(brightness(Curve::Current)), format::number(brightness(reference), 0, false, l.decimal), ""});
    // Les deux zones qui changent le plus par rapport à la référence.
    struct Change {
        std::size_t region;
        double db;
    };
    std::vector<Change> changes;
    for (std::size_t r = 0; r < draw::kRegions; ++r) {
        const double diff = regionDb(Curve::Current, r) - regionDb(reference, r);
        if (std::fabs(diff) >= kNoticeableDb && std::isfinite(diff)) changes.push_back({r, diff});
    }
    std::sort(changes.begin(), changes.end(), [](const Change& a, const Change& b) { return std::fabs(a.db) > std::fabs(b.db); });
    for (std::size_t k = 0; k < changes.size() && k < 2; ++k)
        out.push_back({l.regionNames[changes[k].region], format::number(changes[k].db, 0, true, l.decimal) + "\xC2\xA0" + l.db, "", ""});
    return out;
}

std::string SpectrumView::description(const ViewLabels& l) const {
    return differ() ? l.timbreVsPreset : l.timbreVsInput;
}

std::string SpectrumView::effect(const ViewLabels& l) const {
    return format::fill(l.brightnessEffect, {format::number(brightnessBefore_, 0, false, l.decimal),
                                             format::number(brightness_[2], 0, false, l.decimal)});
}

void SpectrumView::drawPlot(Canvas& c, float left, float top, float right, float bottom, const Theme& t,
                            const ViewLabels& l) {
    const double fLow = spectrum_.center(0), fHigh = spectrum_.center(spectrum_.bands() - 1);
    double peak = -1e9;
    for (int k = 0; k < 3; ++k)
        for (std::size_t b = 0; b < spectrum_.bands(); ++b) peak = std::max(peak, shownDb(static_cast<Curve>(k), b));
    const float topDb = static_cast<float>(std::ceil((peak + 1.0) / 10.0) * 10.0);
    const float floorDb = topDb - static_cast<float>(kSpanDb);
    const auto X = [&](double f) {
        return left + static_cast<float>(std::log(f / fLow) / std::log(fHigh / fLow)) * (right - left);
    };
    const auto Y = [&](double db) {
        return bottom - static_cast<float>((std::clamp(db, static_cast<double>(floorDb), static_cast<double>(topDb)) - floorDb) /
                                           (topDb - floorDb)) * (bottom - top);
    };
    draw::levelAxis(c, t, l.db, l.decimal, Y, topDb, floorDb, 20.0f, 10.0f, left, right);
    draw::frequencyAxis(c, t, l.regionNames, l.hz, l.decimal, X, fLow, fHigh, left, top, right, bottom);

    std::vector<Point> curves[3];
    for (int k = 0; k < 3; ++k)
        for (std::size_t b = 0; b < spectrum_.bands(); ++b)
            curves[k].push_back({X(spectrum_.center(b)), Y(shownDb(static_cast<Curve>(k), b))});
    // Pendant l'explication, l'entrée s'estompe : le réglage en cours et le preset se comparent.
    const double e = emphasis();
    c.clip(left, top, right - left, bottom - top);
    draw::trio(c, t, curves[0], curves[1], curves[2], format::scaleAlpha(t.input, 1.0 - 0.65 * e), t.current);
    // Brillance du réglage en cours (et du preset s'il diffère) : repère pointillé, sa valeur posée en haut.
    for (int k = 2; k >= 1; --k) {
        const double f = brightness_[k];
        if (f <= fLow || f >= fHigh || (k == 1 && !differ())) continue;
        const Color color = k == 2 ? t.current : t.initial;
        c.line({X(f), top}, {X(f), bottom}, t.surface, 1.5f + Theme::kHalo, false);
        c.line({X(f), top}, {X(f), bottom}, color, 1.5f, true);
    }
    c.resetClip();
    {
        const double f = brightness_[2];
        if (f > fLow && f < fHigh) {
            const std::string value = format::number(f, 0, false, l.decimal) + "\xC2\xA0" + l.hz;
            const float w = c.textWidth(value.c_str(), TextStyle::Label);
            const float x = std::clamp(X(f) + 4.0f, left, right - w);
            c.fillRect(x - 2.0f, top + 1.0f, w + 4.0f, c.lineHeight(TextStyle::Label), format::scaleAlpha(t.surface, 0.85));
            c.text(x, top + 1.0f + 0.5f * c.lineHeight(TextStyle::Label), value.c_str(), t.ink, Align::Left, TextStyle::Label);
        }
    }

    // Bulle d'information sous le pointeur : la bande la plus proche.
    if (!pointerInside_ || pointerX_ < left || pointerX_ > right || pointerY_ < top || pointerY_ > bottom) return;
    std::size_t nearest = 0;
    for (std::size_t b = 1; b < spectrum_.bands(); ++b)
        if (std::fabs(X(spectrum_.center(b)) - pointerX_) < std::fabs(X(spectrum_.center(nearest)) - pointerX_)) nearest = b;
    const float x = X(spectrum_.center(nearest));
    c.line({x, top}, {x, bottom}, t.axis, 1.0f);
    const auto db = [&](Curve w) { return format::number(levelDb(w, nearest), 0, false, l.decimal) + "\xC2\xA0" + l.db; };
    for (int k = 0; k < 3; ++k) c.dot(curves[k][nearest], k == 1 ? 4.0f : 3.0f, k == 0 ? t.input : (k == 1 ? t.initial : t.current));
    draw::tooltip(c, t, pointerX_, pointerY_, right + 8.0f, top, bottom,
                  draw::hz(spectrum_.center(nearest), l.decimal) + " " + l.hz + " (" + l.equalized + ")",
                  {{std::string(l.frame.input) + l.colon + db(Curve::Input), t.input, draw::kInputWidth},
                   {std::string(l.frame.preset) + l.colon + db(Curve::Initial), t.initial, draw::kTraceWidth},
                   {std::string(l.frame.current) + l.colon + db(Curve::Current), t.current, draw::kLineWidth}});
}

}  // namespace kbve::viz
