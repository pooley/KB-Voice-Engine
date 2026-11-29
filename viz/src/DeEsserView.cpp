#include <algorithm>
#include <cmath>

#include "Draw.h"
#include "Format.h"
#include "kbve/util/Biquad.h"
#include "kbve/viz/ModuleViews.h"

namespace kbve::viz {

namespace {
constexpr double kFloorDb = -60.0;
constexpr double kStepSeconds = 0.01;  // un point toutes les 10 ms
constexpr int kInputStage = 8;         // entrée du de-esser : sortie du filtre de bande
constexpr int kOutputStage = 9;
constexpr double kLaneDb = 12.0;       // voie de la réduction : 0 à −12 dB, échelle fixe
constexpr double kReducedDb = 1.0;     // baisse de la bande au-delà de laquelle un passage compte comme réduit
constexpr float kLaneMinPlot = 130.0f;
}  // namespace

void DeEsserView::refresh(const ShadowChain& chain) {
    const long long oldest = chain.oldest(), processed = chain.processed();
    const double hz = current().deEsser.frequencyHz;
    const bool regenerated = chain.generation(ShadowChain::Initial) != generation_[0] ||
                             chain.generation(ShadowChain::Current) != generation_[1] || hz != measuredHz_;
    if (!regenerated && processed == processed_) return;
    sampleRate_ = chain.sampleRate();
    step_ = std::max<long long>(1, static_cast<long long>(kStepSeconds * sampleRate_));
    const long long first = (oldest + step_ - 1) / step_ * step_;
    const std::size_t count = processed > first ? static_cast<std::size_t>((processed - first) / step_) : 0;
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
    measuredHz_ = hz;
    // Bande des sifflantes : même passe-haut que la détection du module, à la fréquence du réglage en cours pour les
    // trois courbes (comparables entre elles). Crête toutes les 10 ms, comme le module mesure des crêtes.
    const std::size_t span = count * static_cast<std::size_t>(step_);
    std::vector<float> signal(span);
    const struct {
        ShadowChain::Which which;
        int stage;
    } sources[3] = {{ShadowChain::Current, kInputStage}, {ShadowChain::Initial, kOutputStage}, {ShadowChain::Current, kOutputStage}};
    std::vector<bool> voiced(count, false);
    for (int k = 0; k < 3; ++k) {
        target_[k].resize(count);
        if (span > 0) chain.copy(sources[k].which, sources[k].stage, first, span, signal.data());
        if (k == 0)
            for (std::size_t i = 0; i < count; ++i) {
                double sum = 0.0;
                for (std::size_t j = 0; j < static_cast<std::size_t>(step_); ++j) {
                    const double v = signal[i * static_cast<std::size_t>(step_) + j];
                    sum += v * v;
                }
                voiced[i] = 10.0 * std::log10(sum / static_cast<double>(step_) + 1e-20) > ShadowChain::kVoiceDb;
            }
        Biquad band;
        band.design(Biquad::Type::HighPass, sampleRate_, hz, 0.7071);
        for (std::size_t i = 0; i < count; ++i) {
            float peak = 0.0f;
            for (std::size_t j = 0; j < static_cast<std::size_t>(step_); ++j)
                peak = std::max(peak, std::fabs(band.process(signal[i * static_cast<std::size_t>(step_) + j])));
            target_[k][i] = std::max(kFloorDb, 20.0 * std::log10(static_cast<double>(peak) + 1e-12));
        }
        if (!glide) from_[k] = target_[k];
    }
    talking_.assign(voiced.begin(), voiced.end());
    // Mesures sur les passages où la voix parle : la baisse la plus forte, la part réduite (réglage en cours et preset).
    double lowest = 0.0;
    std::size_t talking = 0, reduced[2] = {0, 0};
    for (std::size_t i = 0; i < count; ++i) {
        if (!voiced[i]) continue;
        ++talking;
        lowest = std::min(lowest, target_[2][i] - target_[0][i]);
        for (int k = 0; k < 2; ++k)
            if (target_[k + 1][i] - target_[0][i] < -kReducedDb) ++reduced[k];
    }
    maxReduction_ = lowest;
    for (int k = 0; k < 2; ++k) share_[k] = talking > 0 ? static_cast<double>(reduced[k]) / static_cast<double>(talking) : 0.0;
    hasData_ = talking > 0;
    touch();
}

std::vector<Metric> DeEsserView::metrics(const ViewLabels& l) const {
    const auto db = [&](double v, bool sign) { return format::withUnit(format::number(v, 0, sign, l.decimal), l.db); };
    const auto percent = [&](double v) { return format::fill(l.percent, format::number(100.0 * v, 0, false, l.decimal)); };
    const auto hz = [&](double v) {  // « 6 kHz », « 5,5 kHz »
        return v >= 1000.0 ? format::withUnit(format::number(v / 1000.0, 1, false, l.decimal), "kHz")
                           : format::withUnit(format::number(v, 0, false, l.decimal), l.hz);
    };
    const DeEsserParams& c = current().deEsser;
    const DeEsserParams& i = initial().deEsser;
    return {{l.sibilance, percent(share_[1]), share_[0] != share_[1] ? percent(share_[0]) : std::string(), ""},
            {l.maxReduction, db(maxReduction_, true), "", "deesser.range"},
            {l.threshold, db(c.thresholdDb, false), previousOf("deesser.threshold", db(i.thresholdDb, false)), "deesser.threshold"},
            {l.frequency, hz(c.frequencyHz), previousOf("deesser.frequency", hz(i.frequencyHz)), "deesser.frequency"}};
}

std::string DeEsserView::description(const ViewLabels& l) const {
    return l.deesserText;
}

std::string DeEsserView::effect(const ViewLabels& l) const {
    return format::fill(l.sibilanceEffect, {format::number(100.0 * shareBefore_, 0, false, l.decimal),
                                            format::number(100.0 * share_[1], 0, false, l.decimal)});
}

void DeEsserView::drawPlot(Canvas& c, float left, float top, float right, float bottom, const Theme& t,
                           const ViewLabels& l) {
    const std::size_t count = target_[0].size();
    if (count < 2) return;
    const float lh = c.lineHeight(), lhLabel = c.lineHeight(TextStyle::Label);
    const bool lane = bottom - top >= kLaneMinPlot;
    const float laneH = lane ? std::clamp(0.28f * (bottom - top), 40.0f, 72.0f) : 0.0f;
    const float bandBottom = lane ? bottom - laneH - lhLabel - 8.0f : bottom;
    const auto X = [&](std::size_t i) { return left + static_cast<float>(i) / static_cast<float>(count - 1) * (right - left); };
    const auto Y = [&](double db) {
        return bandBottom - static_cast<float>((std::clamp(db, kFloorDb, 0.0) - kFloorDb) / (0.0 - kFloorDb)) * (bandBottom - top);
    };
    draw::levelAxis(c, t, l.db, l.decimal, Y, 0.0f, static_cast<float>(kFloorDb), 20.0f, 10.0f, left, right);

    // Seuil : trait tireté au réglage en cours, trace large au preset s'il diffère.
    const double threshold = current().deEsser.thresholdDb, presetThreshold = initial().deEsser.thresholdDb;
    if (presetThreshold != threshold)
        c.line({left, Y(presetThreshold)}, {right, Y(presetThreshold)}, format::scaleAlpha(t.initial, 0.5), draw::kTraceWidth);
    c.line({left, Y(threshold)}, {right, Y(threshold)}, t.current, 1.0f, true);
    c.text(right - 2.0f, Y(threshold) - 0.5f * lhLabel - 1.0f, l.threshold, t.inkSecondary, Align::Right, TextStyle::Label);

    std::vector<Point> curves[3];
    for (int k = 0; k < 3; ++k)
        for (std::size_t i = 0; i < count; ++i) curves[k].push_back({X(i), Y(glided(from_[k][i], target_[k][i]))});
    c.clip(left, top, right - left, bandBottom - top);
    draw::trio(c, t, curves[0], curves[1], curves[2], format::scaleAlpha(t.input, 1.0 - 0.65 * emphasis()), t.current);
    c.resetClip();

    // Réduction mesurée de la bande (sortie − entrée), là où la voix parle : 0 en haut, −12 dB en bas.
    const float laneTop = bottom - laneH;
    const auto G = [&](double db) { return laneTop + static_cast<float>(std::clamp(-db, 0.0, kLaneDb) / kLaneDb) * laneH; };
    if (lane) {
        c.text(left, laneTop - 4.0f - 0.5f * lhLabel, l.gainLane, t.inkSecondary, Align::Left, TextStyle::Label);
        c.line({left, G(0.0)}, {right, G(0.0)}, t.axis, 1.0f);
        c.line({left, G(-kLaneDb)}, {right, G(-kLaneDb)}, format::scaleAlpha(t.grid, 0.6), 1.0f);
        c.text(left - 6.0f, G(0.0), format::withUnit("0", l.db).c_str(), t.inkSecondary, Align::Right);
        c.text(left - 6.0f, G(-kLaneDb), format::number(-kLaneDb, 0, true, l.decimal).c_str(), t.inkSecondary, Align::Right);
        std::vector<Point> gains[2];
        c.clip(left, laneTop, right - left, laneH + 1.0f);
        const auto flush = [&]() {
            draw::trio(c, t, {}, gains[0], gains[1], t.input, t.current);
            gains[0].clear();
            gains[1].clear();
        };
        for (std::size_t i = 0; i < count; ++i) {
            if (i >= talking_.size() || !talking_[i]) {
                flush();
                continue;
            }
            const double in = glided(from_[0][i], target_[0][i]);
            for (int k = 0; k < 2; ++k) gains[k].push_back({X(i), G(std::min(0.0, glided(from_[k + 1][i], target_[k + 1][i]) - in))});
        }
        flush();
        c.resetClip();
    }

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
    if (i < talking_.size() && talking_[i])
        rows.push_back({std::string(l.gainLane) + l.colon +
                            format::withUnit(format::number(std::min(0.0, target_[2][i] - target_[0][i]), 0, true, l.decimal), l.db),
                        t.current, draw::kLineWidth});
    draw::tooltip(c, t, pointerX_, pointerY_, right + draw::kPad, top, bottom,
                  format::withUnit(format::number(-(static_cast<double>(count - 1 - i) * kStepSeconds), 2, false, l.decimal), "s"),
                  rows);
}

}  // namespace kbve::viz
