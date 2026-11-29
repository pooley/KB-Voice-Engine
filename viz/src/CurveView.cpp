#include <algorithm>
#include <cmath>
#include <cstring>

#include "Draw.h"
#include "Format.h"
#include "kbve/viz/ModuleViews.h"

namespace kbve::viz {

namespace {
constexpr int kInputStage = 5;          // entrée de la saturation : sortie du résonateur
constexpr std::size_t kBins = 48;       // répartition des niveaux de la voix
constexpr std::size_t kVoiceBlock = 1024;
constexpr double kKneeDeviation = 0.9;  // la courbe s'écarte de 10 % de sa pente au repos : elle commence à arrondir
constexpr double kNoKnee = 1e9;
}  // namespace

double CurveView::shape(const EngineParams& p, double x) noexcept {
    if (!p.saturatorEnabled) return x;
    const SaturatorParams& s = p.saturator;
    const double drive = std::pow(10.0, std::clamp(s.driveDb, 0.0, 36.0) / 20.0);
    const double bias = 0.5 * std::clamp(s.asymmetry, 0.0, 1.0);
    const double mix = std::clamp(s.mix, 0.0, 1.0);
    const double wet = std::pow(10.0, s.outputDb / 20.0) * (std::tanh(drive * x + bias) - std::tanh(bias));
    return (1.0 - mix) * x + mix * wet;
}

double CurveView::knee(int side) const noexcept {
    // Mesuré sur la courbe elle-même (intensité, asymétrie et dosage compris) : rapport entre la courbe et sa pente
    // au repos, cherché par dichotomie jusqu'à ce qu'il tombe à 90 %.
    const EngineParams& p = current();
    if (!p.saturatorEnabled) return kNoKnee;
    const double h = 1e-6;
    const double slope = (shape(p, h) - shape(p, -h)) / (2.0 * h);
    if (slope <= 0.0) return kNoKnee;
    const double sign = side < 0 ? -1.0 : 1.0;
    const auto ratio = [&](double x) { return shape(p, sign * x) / (slope * sign * x); };
    double lo = 1e-4, hi = 4.0;
    if (ratio(hi) > kKneeDeviation) return kNoKnee;
    for (int k = 0; k < 50; ++k) {
        const double mid = 0.5 * (lo + hi);
        (ratio(mid) > kKneeDeviation ? lo : hi) = mid;
    }
    return hi;
}

void CurveView::computeCurves() {
    for (int w = 0; w < 2; ++w) {
        curve_[w].resize(kPoints);
        const EngineParams& p = w == 0 ? initial() : current();
        for (std::size_t i = 0; i < kPoints; ++i)
            curve_[w][i] = shape(p, -range_ + 2.0 * range_ * static_cast<double>(i) / static_cast<double>(kPoints - 1));
    }
    curveRange_ = range_;
}

void CurveView::refresh(const ShadowChain& chain) {
    const bool regenerated = chain.generation(ShadowChain::Initial) != generation_[0] ||
                             chain.generation(ShadowChain::Current) != generation_[1];
    if (!regenerated && chain.processed() == processed_) return;
    generation_[0] = chain.generation(ShadowChain::Initial);
    generation_[1] = chain.generation(ShadowChain::Current);
    processed_ = chain.processed();

    // Niveaux de la voix qui entre dans la saturation, sur les passages où elle parle.
    std::vector<float> block(kVoiceBlock), voiced;
    for (long long at = chain.oldest(); at + static_cast<long long>(kVoiceBlock) <= chain.processed();
         at += static_cast<long long>(kVoiceBlock)) {
        chain.copy(ShadowChain::Current, kInputStage, at, kVoiceBlock, block.data());
        double energy = 0.0;
        for (float v : block) energy += static_cast<double>(v) * v;
        if (10.0 * std::log10(energy / static_cast<double>(kVoiceBlock) + 1e-20) > ShadowChain::kVoiceDb)
            voiced.insert(voiced.end(), block.begin(), block.end());
    }
    if (voiced.empty()) return;  // pas de voix gardée : la vue garde ce qu'elle montre
    double peak = 0.0;
    for (float v : voiced) peak = std::max(peak, static_cast<double>(std::fabs(v)));
    range_ = std::clamp(std::ceil(peak * 10.0) / 10.0, 0.1, 2.0);
    histogram_.assign(kBins, 0.0);
    std::size_t beyond = 0;
    const double kneeHigh = knee(1), kneeLow = knee(-1);
    for (float v : voiced) {
        const auto bin = static_cast<std::size_t>(std::clamp((v + range_) / (2.0 * range_), 0.0, 0.999999) * kBins);
        histogram_[bin] += 1.0;
        beyond += v > kneeHigh || v < -kneeLow ? 1u : 0u;
    }
    share_ = static_cast<double>(beyond) / static_cast<double>(voiced.size());

    // Courbes : un réglage qui change les fait glisser ; une autre échelle les recalcule sans glissade.
    if (hasData_ && regenerated && curveRange_ == range_) {
        for (int w = 0; w < 2; ++w)
            for (std::size_t i = 0; i < kPoints; ++i) from_[w][i] = glided(from_[w][i], curve_[w][i]);
        computeCurves();
        startGlide();
    } else if (!hasData_ || regenerated || curveRange_ != range_) {
        computeCurves();
        from_[0] = curve_[0];
        from_[1] = curve_[1];
    }
    hasData_ = true;
    touch();
}

std::string CurveView::threshold(const ViewLabels& l) const {
    // Un seul seuil si la courbe est symétrique ; sinon « −0,02 / +0,05 » (côté négatif, côté positif).
    const double low = knee(-1), high = knee(1);
    if (low >= kNoKnee && high >= kNoKnee) return "\xE2\x80\x94";
    if (std::fabs(low - high) < 0.005) return format::number(high, 2, false, l.decimal);
    const auto side = [&](double v, double sign) { return v >= kNoKnee ? std::string("\xE2\x80\x94") : format::number(sign * v, 2, true, l.decimal); };
    return side(low, -1.0) + " / " + side(high, 1.0);
}

std::vector<Metric> CurveView::metrics(const ViewLabels& l) const {
    const auto db = [&](double v) { return format::number(v, 0, false, l.decimal); };
    const auto percent = [&](double v) { return format::fill(l.percent, format::number(100.0 * v, 0, false, l.decimal)); };
    const SaturatorParams& s = current().saturator;
    const SaturatorParams& p = initial().saturator;
    return {{l.drive, format::withUnit(db(s.driveDb), l.db), previousOf("saturator.drive", db(p.driveDb)), "saturator.drive"},
            {l.inCurve, percent(share_), "", ""},
            {l.threshold, threshold(l), "", ""},
            {l.amount, percent(s.mix), previousOf("saturator.mix", percent(p.mix)), "saturator.mix"}};
}

std::string CurveView::description(const ViewLabels& l) const {
    return current().saturator.asymmetry > 0.01 ? std::string(l.saturatorText) + l.asymmetric : std::string(l.saturatorText);
}

std::string CurveView::effect(const ViewLabels& l) const {
    return format::fill(l.shareEffect, format::number(100.0 * share_, 0, false, l.decimal));
}

float CurveView::leftMargin(Canvas& c, const ViewLabels& l) const {
    (void)l;
    return c.textWidth((std::string(format::kMinus) + "0,00").c_str()) + 8.0f;
}

void CurveView::drawPlot(Canvas& c, float left, float top, float right, float bottom, const Theme& t,
                         const ViewLabels& l) {
    const float lh = c.lineHeight(), lhLabel = c.lineHeight(TextStyle::Label);
    double yMax = range_;
    for (int w = 0; w < 2; ++w)
        for (std::size_t i = 0; i < kPoints; ++i) yMax = std::max(yMax, std::fabs(glided(from_[w][i], curve_[w][i])));
    yMax *= 1.05;
    const float midY = 0.5f * (top + bottom), half = 0.5f * (bottom - top);
    const auto X = [&](double x) { return left + static_cast<float>((x + range_) / (2.0 * range_)) * (right - left); };
    const auto Y = [&](double y) { return midY - static_cast<float>(y / yMax) * half; };

    // Où la voix se place : répartition de ses niveaux, en silhouette, depuis le bas.
    double most = 1.0;
    for (double h : histogram_) most = std::max(most, h);
    if (!histogram_.empty()) {
        const float binW = (right - left) / static_cast<float>(histogram_.size());
        std::vector<Point> outline;
        outline.reserve(histogram_.size() + 2);
        outline.push_back({left, bottom});
        for (std::size_t b = 0; b < histogram_.size(); ++b)
            outline.push_back({left + binW * (static_cast<float>(b) + 0.5f),
                               bottom - static_cast<float>(histogram_[b] / most) * 0.35f * (bottom - top)});
        outline.push_back({right, bottom});
        draw::silhouette(c, outline, bottom, format::scaleAlpha(t.input, draw::kSilhouetteAlpha * (1.0 - 0.5 * emphasis())));
    }
    // Repères : axes (entrée en abscisse, sortie en ordonnée), diagonale « sans effet », seuil d'arrondi.
    c.line({left, midY}, {right, midY}, t.grid, 1.0f);
    c.line({X(0.0), top}, {X(0.0), bottom}, t.grid, 1.0f);
    // « Entrée » sous l'axe, à son bout : pour une entrée positive, courbes et diagonale passent au-dessus.
    c.text(right - 2.0f, midY + 0.5f * lhLabel + 3.0f, l.inputAxis, t.inkSecondary, Align::Right, TextStyle::Label);
    c.text(X(0.0) + 5.0f, top + 0.5f * lhLabel, l.outputAxis, t.inkSecondary, Align::Left, TextStyle::Label);
    c.clip(left, top, right - left, bottom - top);
    c.line({X(-range_), Y(-range_)}, {X(range_), Y(range_)}, t.inkSecondary, 1.0f, true);
    {
        // Nom de la diagonale, posé du côté où la courbe du réglage en cours ne passe pas : au-dessus d'elle si la
        // courbe arrondit sous la diagonale, en dessous si elle passe au-dessus (gain de sortie).
        const double u = 0.6 * range_;
        const float w = c.textWidth(l.noEffect, TextStyle::Label);
        const bool curveAbove = shape(current(), u) > u;
        if (!curveAbove && X(u) - w > X(0.0) + 4.0f)
            c.text(X(u) - 4.0f, Y(u) - 0.5f * lhLabel - 3.0f, l.noEffect, t.inkSecondary, Align::Right, TextStyle::Label);
        else if (curveAbove && X(u) + 4.0f + w < right - 2.0f)
            c.text(X(u) + 4.0f, Y(u) + 0.5f * lhLabel + 3.0f, l.noEffect, t.inkSecondary, Align::Left, TextStyle::Label);
    }
    // Seuils d'arrondi, un de chaque côté (ils diffèrent avec de l'asymétrie).
    for (int side : {-1, 1})
        if (moduleOn("saturator") && knee(side) < range_) {
            const float x = X(side * knee(side));
            c.line({x, top}, {x, bottom}, format::scaleAlpha(t.current, 0.55), 1.0f, true);
        }
    std::vector<Point> curves[2];
    for (int w = 0; w < 2; ++w)
        for (std::size_t i = 0; i < kPoints; ++i) {
            const double x = -range_ + 2.0 * range_ * static_cast<double>(i) / static_cast<double>(kPoints - 1);
            curves[w].push_back({X(x), Y(glided(from_[w][i], curve_[w][i]))});
        }
    draw::trio(c, t, {}, curves[0], curves[1], t.input, t.current);
    c.resetClip();
    // Graduations : amplitudes (pleine échelle = 1), en entrée sous le tracé et en sortie à gauche.
    c.line({left, bottom}, {right, bottom}, t.axis, 1.0f);
    const auto amp = [&](double v) { return format::number(v, 2, true, l.decimal); };
    const float ty = bottom + 6.0f + 0.5f * lh;
    for (double x : {-range_, 0.0, range_}) c.line({X(x), bottom}, {X(x), bottom + 4.0f}, t.axis, 1.0f);
    c.text(left, ty, amp(-range_).c_str(), t.inkSecondary, Align::Left);
    c.text(X(0.0), ty, "0", t.inkSecondary, Align::Center);
    c.text(right, ty, amp(range_).c_str(), t.inkSecondary, Align::Right);
    c.text(left - 6.0f, Y(yMax / 1.05), amp(yMax / 1.05).c_str(), t.inkSecondary, Align::Right);
    c.text(left - 6.0f, Y(-yMax / 1.05), amp(-yMax / 1.05).c_str(), t.inkSecondary, Align::Right);

    if (!pointerInside_ || pointerX_ < left || pointerX_ > right || pointerY_ < top || pointerY_ > bottom) return;
    const double x = -range_ + static_cast<double>((pointerX_ - left) / (right - left)) * 2.0 * range_;
    c.line({pointerX_, top}, {pointerX_, bottom}, t.axis, 1.0f);
    const double out0 = shape(initial(), x), out1 = shape(current(), x);
    c.dot({pointerX_, Y(out0)}, 4.5f, t.initial);
    c.dot({pointerX_, Y(out1)}, 3.5f, t.current);
    draw::tooltip(c, t, pointerX_, pointerY_, right + draw::kPad, top, bottom, std::string(l.inputAxis) + l.colon + amp(x),
                  {{std::string(l.frame.preset) + l.colon + amp(out0), t.initial, draw::kTraceWidth},
                   {std::string(l.frame.current) + l.colon + amp(out1), t.current, draw::kLineWidth}});
}

}  // namespace kbve::viz
