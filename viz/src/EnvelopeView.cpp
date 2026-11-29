#include <algorithm>
#include <cmath>
#include <cstring>

#include "Draw.h"
#include "Format.h"
#include "kbve/viz/ModuleViews.h"

namespace kbve::viz {

namespace {
constexpr double kFloorDb = -60.0;
constexpr double kStepSeconds = 0.01;  // un point d'enveloppe toutes les 10 ms
constexpr int kInputStage = 1;         // entrée du compresseur : sortie du module de hauteur
constexpr int kOutputStage = 2;
constexpr double kGainSpanDb = 12.0;   // voie du gain appliqué : ±12 dB, échelle fixe (comparable d'un réglage à l'autre)
constexpr float kLaneMinPlot = 130.0f; // en deçà, la voie du gain est retirée : l'enveloppe garde la place

/// Écart entre passages forts et faibles : niveau dépassé 10 % du temps moins niveau dépassé 90 % du temps,
/// sur les points où la voix parle.
double gapDb(std::vector<double> levels) {
    if (levels.size() < 4) return 0.0;
    std::sort(levels.begin(), levels.end());
    const auto at = [&](double q) { return levels[static_cast<std::size_t>(q * static_cast<double>(levels.size() - 1))]; };
    return at(0.9) - at(0.1);
}
}  // namespace

void EnvelopeView::refresh(const ShadowChain& chain) {
    const long long oldest = chain.oldest(), processed = chain.processed();
    const bool regenerated = chain.generation(ShadowChain::Initial) != generation_[0] ||
                             chain.generation(ShadowChain::Current) != generation_[1];
    if (!regenerated && processed == processed_) return;
    sampleRate_ = chain.sampleRate();
    step_ = std::max<long long>(1, static_cast<long long>(kStepSeconds * sampleRate_));
    const long long first = (oldest + step_ - 1) / step_ * step_;
    const std::size_t count = processed > first ? static_cast<std::size_t>((processed - first) / step_) : 0;
    // Recalcul sur la même phrase (geste pendant l'arrêt sur image) : les courbes glissent vers leur nouvelle forme.
    const bool glide = regenerated && hasData_ && first == first_ && count == target_[0].size();
    if (glide) {
        for (int k = 0; k < 3; ++k)
            for (std::size_t i = 0; i < count; ++i) from_[k][i] = glided(from_[k][i], target_[k][i]);
        startGlide();
    }
    generation_[0] = chain.generation(ShadowChain::Initial);
    generation_[1] = chain.generation(ShadowChain::Current);
    processed_ = processed;
    first_ = first;
    std::vector<float> block(static_cast<std::size_t>(step_));
    const struct {
        ShadowChain::Which which;
        int stage;
    } sources[3] = {{ShadowChain::Current, kInputStage}, {ShadowChain::Initial, kOutputStage}, {ShadowChain::Current, kOutputStage}};
    std::vector<double> voiced[3];
    for (int k = 0; k < 3; ++k) {
        target_[k].resize(count);
        for (std::size_t i = 0; i < count; ++i) {
            chain.copy(sources[k].which, sources[k].stage, first + static_cast<long long>(i) * step_, block.size(), block.data());
            double sum = 0.0;
            for (float x : block) sum += static_cast<double>(x) * x;
            target_[k][i] = std::max(kFloorDb, 10.0 * std::log10(sum / static_cast<double>(block.size()) + 1e-20));
        }
        if (!glide) from_[k] = target_[k];
    }
    double gain = 0.0, lowest = 0.0;
    for (std::size_t i = 0; i < count; ++i)
        if (target_[0][i] > ShadowChain::kVoiceDb) {
            for (int k = 0; k < 3; ++k) voiced[k].push_back(target_[k][i]);
            gain += target_[2][i] - target_[0][i];
            lowest = std::min(lowest, target_[2][i] - target_[0][i]);
        }
    for (int k = 0; k < 3; ++k) gap_[k] = gapDb(voiced[k]);
    meanGain_ = voiced[0].empty() ? 0.0 : gain / static_cast<double>(voiced[0].size());
    maxReduction_ = lowest;
    hasData_ = !voiced[0].empty();
    touch();
}

std::vector<Metric> EnvelopeView::metrics(const ViewLabels& l) const {
    const auto db = [&](double v, bool sign) { return format::number(v, 0, sign, l.decimal); };
    const auto percent = [&](double v) { return format::fill(l.percent, format::number(100.0 * v, 0, false, l.decimal)); };
    return {{l.gap, format::withUnit(db(gap_[2], false), l.db), db(gap_[0], false), ""},
            {l.maxReduction, format::withUnit(db(maxReduction_, true), l.db), "", ""},
            {l.gain, format::withUnit(db(meanGain_, true), l.db), "", ""},
            {l.leveling, percent(current().compressor.amount),
             previousOf("compressor.amount", percent(initial().compressor.amount)), "compressor.amount"}};
}

std::string EnvelopeView::description(const ViewLabels& l) const {
    return l.compressorText;
}

std::string EnvelopeView::effect(const ViewLabels& l) const {
    return format::fill(l.gapEffect, {format::number(gapBefore_, 0, false, l.decimal), format::number(gap_[2], 0, false, l.decimal)});
}

void EnvelopeView::drawPlot(Canvas& c, float left, float top, float right, float bottom, const Theme& t,
                            const ViewLabels& l) {
    const std::size_t count = target_[0].size();
    if (count < 2) return;
    const float lh = c.lineHeight(), lhLabel = c.lineHeight(TextStyle::Label);
    // Deux étages : l'enveloppe (avant / après le module), et dessous, si la place le permet, le gain appliqué.
    const bool lane = bottom - top >= kLaneMinPlot;
    const float laneH = lane ? std::clamp(0.28f * (bottom - top), 40.0f, 72.0f) : 0.0f;
    const float envBottom = lane ? bottom - laneH - lhLabel - 8.0f : bottom;
    const float topDb = 0.0f, floorDb = static_cast<float>(kFloorDb);
    const auto X = [&](std::size_t i) { return left + static_cast<float>(i) / static_cast<float>(count - 1) * (right - left); };
    const auto Y = [&](double db) {
        return envBottom - static_cast<float>((std::clamp(db, kFloorDb, 0.0) - floorDb) / (topDb - floorDb)) * (envBottom - top);
    };
    draw::levelAxis(c, t, l.db, l.decimal, Y, topDb, floorDb, 20.0f, 10.0f, left, right);

    std::vector<Point> curves[3];
    for (int k = 0; k < 3; ++k)
        for (std::size_t i = 0; i < count; ++i) curves[k].push_back({X(i), Y(glided(from_[k][i], target_[k][i]))});
    c.clip(left, top, right - left, envBottom - top);
    draw::trio(c, t, curves[0], curves[1], curves[2], format::scaleAlpha(t.input, 1.0 - 0.65 * emphasis()), t.current);
    c.resetClip();

    // Gain appliqué (sortie − entrée) là où la voix parle : sous 0 dB le module baisse, au-dessus il remonte.
    const float laneTop = bottom - laneH;
    const auto G = [&](double db) {
        return laneTop + 0.5f * laneH - static_cast<float>(std::clamp(db, -kGainSpanDb, kGainSpanDb) / kGainSpanDb) * 0.5f * laneH;
    };
    if (lane) {
        c.text(left, laneTop - 4.0f - 0.5f * lhLabel, l.gainLane, t.inkSecondary, Align::Left, TextStyle::Label);
        c.line({left, G(0.0)}, {right, G(0.0)}, t.axis, 1.0f);
        for (double db : {kGainSpanDb, -kGainSpanDb}) {
            c.line({left, G(db)}, {right, G(db)}, format::scaleAlpha(t.grid, 0.6), 1.0f);
            c.text(left - 6.0f, G(db), format::number(db, 0, true, l.decimal).c_str(), t.inkSecondary, Align::Right);
        }
        c.text(left - 6.0f, G(0.0), format::withUnit("0", l.db).c_str(), t.inkSecondary, Align::Right);
        std::vector<Point> gains[2];
        c.clip(left, laneTop, right - left, laneH);
        const auto flush = [&]() {
            draw::trio(c, t, {}, gains[0], gains[1], t.input, t.current);
            gains[0].clear();
            gains[1].clear();
        };
        for (std::size_t i = 0; i < count; ++i) {
            if (target_[0][i] <= ShadowChain::kVoiceDb) {  // silence : pas de gain montré, le trait s'interrompt
                flush();
                continue;
            }
            const double in = glided(from_[0][i], target_[0][i]);
            for (int k = 0; k < 2; ++k) gains[k].push_back({X(i), G(glided(from_[k + 1][i], target_[k + 1][i]) - in)});
        }
        flush();
        c.resetClip();
    }

    // Temps : une graduation par seconde, comptée depuis la fin.
    const double seconds = static_cast<double>(count) * kStepSeconds;
    for (int k = 1; k <= static_cast<int>(seconds); ++k) {
        const float x = right - static_cast<float>(k / seconds) * (right - left);
        c.line({x, bottom}, {x, bottom + 4.0f}, t.axis, 1.0f);
        const std::string label = format::withUnit(format::kMinus + std::to_string(k), "s");
        if (x - 0.5f * c.textWidth(label.c_str()) >= left) c.text(x, bottom + 6.0f + 0.5f * lh, label.c_str(), t.inkSecondary, Align::Center);
    }
    c.line({left, bottom}, {right, bottom}, t.axis, 1.0f);

    if (!pointerInside_ || pointerX_ < left || pointerX_ > right || pointerY_ < top || pointerY_ > bottom) return;
    const auto i = static_cast<std::size_t>(std::lround((pointerX_ - left) / (right - left) * static_cast<float>(count - 1)));
    c.line({X(i), top}, {X(i), bottom}, t.axis, 1.0f);
    const auto db = [&](int k) { return format::withUnit(format::number(target_[k][i], 0, false, l.decimal), l.db); };
    for (int k = 0; k < 3; ++k) c.dot(curves[k][i], k == 1 ? 4.5f : 3.5f, k == 0 ? t.input : (k == 1 ? t.initial : t.current));
    std::vector<draw::TipRow> rows = {{std::string(l.frame.input) + l.colon + db(0), t.input, draw::kInputWidth},
                                      {std::string(l.frame.preset) + l.colon + db(1), t.initial, draw::kTraceWidth},
                                      {std::string(l.frame.current) + l.colon + db(2), t.current, draw::kLineWidth}};
    if (target_[0][i] > ShadowChain::kVoiceDb)
        rows.push_back({std::string(l.gainLane) + l.colon +
                            format::withUnit(format::number(target_[2][i] - target_[0][i], 0, true, l.decimal), l.db),
                        t.current, draw::kLineWidth});
    draw::tooltip(c, t, pointerX_, pointerY_, right + draw::kPad, top, bottom,
                  format::withUnit(format::number(-(static_cast<double>(count - 1 - i) * kStepSeconds), 2, false, l.decimal), "s"),
                  rows);
}

}  // namespace kbve::viz
