#include <algorithm>
#include <cmath>

#include "Draw.h"
#include "Format.h"
#include "kbve/Bitcrusher.h"
#include "kbve/RingModulator.h"
#include "kbve/viz/ModuleViews.h"

namespace kbve::viz {

namespace {
constexpr double kPhraseSeconds = 2.5;  // la fenêtre parcourt en boucle les dernières secondes de voix

/// Plus grande valeur absolue, au moins `floor` (pas d'échelle démesurée sur un silence).
double peakOf(const std::vector<float>& x, double floor) {
    double peak = floor;
    for (float v : x) peak = std::max(peak, static_cast<double>(std::fabs(v)));
    return peak;
}
}  // namespace

void ScopeView::prepare(double sampleRate) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    // Modulateur : 24 ms, quelques périodes de voix et de porteuse. Bitcrusher : 4 ms, pour voir les marches.
    window_ = static_cast<std::size_t>((kind_ == Kind::RingModulator ? 0.024 : 0.004) * sampleRate_);
    speed_ = kind_ == Kind::RingModulator ? 1.0 / 30.0 : 1.0 / 80.0;
    input_.assign(window_, 0.0f);
    for (auto& o : output_) o.assign(window_, 0.0f);
    carrierPhase_.assign(window_, 0.0);
    carrierPhaseInitial_.assign(window_, 0.0);
    cursor_ = -1.0;
    shown_ = -1;
    generation_[0] = generation_[1] = ~std::uint64_t{0};
    hasData_ = false;
}

double ScopeView::carrier(int which, double phaseCycles) const noexcept {
    const RingModulatorParams& r = (which == 0 ? initial() : current()).ringModulator;
    return RingModulator::carrier(phaseCycles, r.bias, r.rectify);  // la porteuse même du module
}

void ScopeView::refresh(const ShadowChain& chain) {
    // La dernière phrase, parcourue lentement en boucle : on voit les ondes se former.
    const auto window = static_cast<long long>(window_);
    const long long end = std::min(chain.processed(), chain.lastVoiced() >= 0 ? chain.lastVoiced() : chain.processed());
    const long long begin = std::max(chain.oldest(), end - static_cast<long long>(kPhraseSeconds * sampleRate_));
    if (end - begin < 2 * window) return;
    if (cursor_ < static_cast<double>(begin) || cursor_ > static_cast<double>(end - window)) cursor_ = static_cast<double>(begin);
    if (!paused_) cursor_ += frameSeconds_ * speed_ * sampleRate_;
    if (cursor_ > static_cast<double>(end - window)) cursor_ = static_cast<double>(begin);
    const auto start = static_cast<long long>(cursor_);
    const bool regenerated = chain.generation(ShadowChain::Initial) != generation_[0] ||
                             chain.generation(ShadowChain::Current) != generation_[1];
    if (start == shown_ && !regenerated && hasData_) return;  // arrêt sur image : rien de neuf à copier
    generation_[0] = chain.generation(ShadowChain::Initial);
    generation_[1] = chain.generation(ShadowChain::Current);
    shown_ = start;
    chain.copy(ShadowChain::Current, stage() - 1, start, window_, input_.data());
    chain.copy(ShadowChain::Initial, stage(), start, window_, output_[0].data());
    chain.copy(ShadowChain::Current, stage(), start, window_, output_[1].data());
    if (kind_ == Kind::RingModulator) {
        for (int w = 0; w < 2; ++w) {
            const auto which = static_cast<ShadowChain::Which>(w);
            const EngineParams& p = chain.params(which);
            double hz = p.ringModulator.frequencyHz;
            if (p.ringModulator.trackRatio > 0.0) {
                const float voice = chain.pitchHz(which, start + window / 2);
                if (voice > 0.0f) hz = p.ringModulator.trackRatio * voice;
            }
            carrierHz_[w] = p.ringModulatorEnabled ? hz : 0.0;
            std::vector<double>& phase = w == 0 ? carrierPhaseInitial_ : carrierPhase_;
            for (std::size_t i = 0; i < window_; ++i)
                phase[i] = static_cast<double>(start + static_cast<long long>(i)) * hz / sampleRate_;
        }
    }
    hasData_ = true;
    touch();
}

std::vector<Metric> ScopeView::metrics(const ViewLabels& l) const {
    const auto hz = [&](double v) { return format::number(v, 0, false, l.decimal); };
    const auto percent = [&](double v) { return format::fill(l.percent, format::number(100.0 * v, 0, false, l.decimal)); };
    std::vector<Metric> out;
    if (kind_ == Kind::RingModulator) {
        const RingModulatorParams& r = current().ringModulator;
        const RingModulatorParams& p = initial().ringModulator;
        // Porteuse : sa fréquence au milieu de la fenêtre (elle suit la voix si le suivi est réglé).
        const bool tracking = r.trackRatio > 0.0;
        out.push_back({l.carrier, carrierHz_[1] > 0.0 ? format::withUnit(hz(carrierHz_[1]), l.hz) : std::string("\xE2\x80\x94"),
                       std::lround(carrierHz_[0]) != std::lround(carrierHz_[1]) && carrierHz_[0] > 0.0 ? hz(carrierHz_[0]) : std::string(),
                       tracking ? "ringmod.track" : "ringmod.frequency"});
        if (tracking)
            out.push_back({l.follows, "\xC3\x97" + format::number(r.trackRatio, 2, false, l.decimal),
                           previousOf("ringmod.track", "\xC3\x97" + format::number(p.trackRatio, 2, false, l.decimal)), "ringmod.track"});
        out.push_back({l.amount, percent(r.mix), previousOf("ringmod.mix", percent(p.mix)), "ringmod.mix"});
        return out;
    }
    const BitcrusherParams& b = current().bitcrusher;
    const BitcrusherParams& p = initial().bitcrusher;
    const auto bits = [&](double v) { return format::number(v, 1, false, l.decimal); };
    out.push_back({l.rate, format::withUnit(hz(b.rateHz), l.hz), previousOf("bitcrusher.rate", hz(p.rateHz)), "bitcrusher.rate"});
    out.push_back({l.resolution, format::withUnit(bits(b.bits), l.bits), previousOf("bitcrusher.bits", bits(p.bits)), "bitcrusher.bits"});
    out.push_back({l.amount, percent(b.mix), previousOf("bitcrusher.mix", percent(p.mix)), "bitcrusher.mix"});
    return out;
}

std::string ScopeView::description(const ViewLabels& l) const {
    if (kind_ == Kind::RingModulator) return current().ringModulator.trackRatio > 0.0 ? l.ringTrackText : l.ringFixedText;
    return format::fill(l.crushText,
                        format::number(std::round(Bitcrusher::levelCount(current().bitcrusher.bits)), 0, false, l.decimal));
}

float ScopeView::leftMargin(Canvas& c, const ViewLabels& l) const {
    if (kind_ != Kind::RingModulator) return 0.0f;
    return 10.0f + std::max({c.textWidth(l.laneVoice, TextStyle::Label), c.textWidth(l.laneCarrier, TextStyle::Label),
                             c.textWidth(l.laneProduct, TextStyle::Label)});
}

void ScopeView::drawPlot(Canvas& c, float left, float top, float right, float bottom, const Theme& t,
                         const ViewLabels& l) {
    const float lh = c.lineHeight();
    const auto X = [&](std::size_t i) { return left + static_cast<float>(i) / static_cast<float>(window_ - 1) * (right - left); };
    const auto lane = [&](const std::vector<double>& values, float y0, float y1, double scale) {
        std::vector<Point> p;
        p.reserve(values.size());
        const float mid = 0.5f * (y0 + y1), half = 0.5f * (y1 - y0);
        for (std::size_t i = 0; i < values.size(); ++i)
            p.push_back({X(i), mid - static_cast<float>(std::clamp(values[i] / scale, -1.0, 1.0)) * half});
        return p;
    };
    const auto asDouble = [](const std::vector<float>& v) { return std::vector<double>(v.begin(), v.end()); };
    const Color inputColor = format::scaleAlpha(t.input, 1.0 - 0.5 * emphasis());
    // Échelle de temps : la largeur de la fenêtre, sous l'axe à gauche.
    c.line({left, bottom}, {right, bottom}, t.axis, 1.0f);
    for (float x : {left, right}) c.line({x, bottom}, {x, bottom + 4.0f}, t.axis, 1.0f);
    const std::string span =
        format::withUnit(format::number(1000.0 * static_cast<double>(window_) / sampleRate_, 0, false, l.decimal), l.ms);
    c.text(left, bottom + 6.0f + 0.5f * lh, span.c_str(), t.inkSecondary, Align::Left);

    if (kind_ == Kind::RingModulator) {
        // Trois voies : la voix, la porteuse, et leur produit (ce qui sort du module).
        const float gap = 8.0f, laneH = (bottom - 4.0f - top - 2.0f * gap) / 3.0f;
        const char* names[3] = {l.laneVoice, l.laneCarrier, l.laneProduct};
        float y = top;
        std::vector<double> carriers[2];
        for (int w = 0; w < 2; ++w) {
            const std::vector<double>& phase = w == 0 ? carrierPhaseInitial_ : carrierPhase_;
            for (double ph : phase) carriers[w].push_back(carrierHz_[w] > 0.0 ? carrier(w, ph) : 1.0);
        }
        double carrierScale = 1.0;
        for (const auto& cw : carriers)
            for (double v : cw) carrierScale = std::max(carrierScale, std::fabs(v));
        const double outScale = std::max(peakOf(output_[0], 1e-4), peakOf(output_[1], 1e-4)) * 1.1;
        for (int k = 0; k < 3; ++k) {
            const float y1 = y + laneH, mid = 0.5f * (y + y1);
            c.line({left, mid}, {right, mid}, t.grid, 1.0f);
            c.text(left - 8.0f, mid, names[k], t.inkSecondary, Align::Right, TextStyle::Label);
            c.clip(left, y, right - left, laneH);
            if (k == 0) {
                const std::vector<Point> p = lane(asDouble(input_), y, y1, peakOf(input_, 1e-4) * 1.1);
                draw::trio(c, t, p, {}, {}, inputColor, t.current);
            } else if (k == 1) {
                draw::trio(c, t, {}, lane(carriers[0], y, y1, carrierScale * 1.1), lane(carriers[1], y, y1, carrierScale * 1.1),
                           inputColor, t.current);
            } else {
                draw::trio(c, t, {}, lane(asDouble(output_[0]), y, y1, outScale), lane(asDouble(output_[1]), y, y1, outScale),
                           inputColor, t.current);
            }
            c.resetClip();
            y = y1 + gap;
        }
        return;
    }

    // Bitcrusher : la voix et ses marches, une seule voie ; niveaux de quantification marqués s'ils sont peu nombreux.
    const float plotBottom = bottom - 4.0f;
    const double scale = std::max({peakOf(input_, 1e-4), peakOf(output_[0], 1e-4), peakOf(output_[1], 1e-4)}) * 1.15;
    const float mid = 0.5f * (top + plotBottom), half = 0.5f * (plotBottom - top);
    c.line({left, mid}, {right, mid}, t.grid, 1.0f);
    if (moduleOn("bitcrusher")) {
        const double step = Bitcrusher::quantizationStep(current().bitcrusher.bits);
        if (2.0 * scale / step <= 40.0)
            for (double v = step; v < scale; v += step)
                for (double s : {v, -v}) {
                    const float yy = mid - static_cast<float>(s / scale) * half;
                    c.line({left, yy}, {right, yy}, format::scaleAlpha(t.grid, 0.6), 1.0f);
                }
    }
    c.clip(left, top, right - left, plotBottom - top);
    draw::trio(c, t, lane(asDouble(input_), top, plotBottom, scale), lane(asDouble(output_[0]), top, plotBottom, scale),
               lane(asDouble(output_[1]), top, plotBottom, scale), inputColor, t.current);
    c.resetClip();
}

}  // namespace kbve::viz
