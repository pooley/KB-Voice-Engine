#include <algorithm>
#include <cmath>
#include <cstring>

#include "Draw.h"
#include "Format.h"
#include "kbve/viz/ModuleViews.h"

namespace kbve::viz {

namespace {
constexpr std::size_t kImpulseSize = 16384;  // réponse impulsionnelle : 0,37 s à 44,1 kHz, résonances comprises
constexpr std::size_t kVoiceSize = 8192;     // allure de la voix entrante : raies fines (harmoniques visibles)
constexpr std::size_t kWarmup = 2048;        // silence avant l'impulsion : réglages lissés déjà en place
constexpr double kInputEverySeconds = 0.25;  // allure de la voix remesurée au plus quatre fois par seconde
constexpr double kInputSpanDb = 40.0;        // dynamique montrée de l'allure de la voix
constexpr double kNoticeableDb = 1.0;

double toDb(double power) {
    return 10.0 * std::log10(power + 1e-20);
}

/// Durée pendant laquelle les résonances sonnent (ms, jusqu'à -60 dB).
double ringMsOf(const EngineParams& p) {
    const ResonatorParams& r = p.resonator;
    if (!p.resonatorEnabled || r.feedback <= 0.001 || r.frequencyHz <= 0.0) return 0.0;
    const double period = r.oddHarmonics ? 1.0 / (2.0 * r.frequencyHz) : 1.0 / r.frequencyHz;  // tour de boucle
    return 1000.0 * period * std::log(1000.0) / -std::log(std::min(r.feedback, 0.999));
}

/// Repère d'une fréquence de coupure : trait vertical discret et petit triangle sur l'axe.
void cutoffMarker(Canvas& c, float x, float top, float bottom, Color color) {
    c.line({x, top}, {x, bottom}, format::scaleAlpha(color, 0.55), 1.0f, true);
    const Point tip[3] = {{x - 4.0f, bottom}, {x, bottom - 6.0f}, {x + 4.0f, bottom}};
    c.fillPolygon(tip, 3, color);
}
}  // namespace

const char* ResponseView::module() const noexcept {
    return kind_ == Kind::LowCut ? "filter" : (kind_ == Kind::Band ? "band" : "resonator");
}

int ResponseView::stage() const noexcept {
    return kind_ == Kind::LowCut ? 3 : (kind_ == Kind::Band ? 8 : 5);
}

void ResponseView::prepare(double sampleRate) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    impulse_.prepare(sampleRate_, kImpulseSize, 50.0, 16000.0);
    voice_.prepare(sampleRate_, kVoiceSize, 50.0, 16000.0);
    for (int w = 0; w < 2; ++w) {
        response_[w].assign(kImpulseSize / 2 + 1, 1.0);
        from_[w] = response_[w];
    }
    input_.assign(kVoiceSize / 2 + 1, 0.0);
    hasInput_ = hasData_ = false;
    generation_[0] = generation_[1] = inputGeneration_ = ~std::uint64_t{0};
    inputAt_ = -1;
}

void ResponseView::computeResponse(int which, const EngineParams& params) {
    // Réponse du module seul : le moteur, avec tous les autres modules coupés, reçoit une impulsion. Les modules
    // coupés laissent passer le signal tel quel (retardé) : la transformée donne exactement la courbe du module.
    EngineParams p = params;
    p.pitchEnabled = p.compressorEnabled = p.ringModulatorEnabled = p.saturatorEnabled = p.bitcrusherEnabled = false;
    p.filterEnabled = kind_ == Kind::LowCut && params.filterEnabled;
    p.resonatorEnabled = kind_ == Kind::Resonator && params.resonatorEnabled;
    p.bandFilterEnabled = kind_ == Kind::Band && params.bandFilterEnabled;
    Engine engine;
    engine.setParams(p);
    engine.prepare({sampleRate_, 512, 1});
    const auto latency = static_cast<std::size_t>(engine.latencySamples());
    std::vector<float> x(kWarmup + latency + kImpulseSize, 0.0f);
    x[kWarmup] = 1.0f;
    float* channels[1] = {x.data()};
    engine.process(channels, 1, static_cast<int>(x.size()));
    const std::vector<float>& bins = impulse_.bins(x.data() + kWarmup + latency, false);
    response_[which].assign(bins.begin(), bins.end());
}

void ResponseView::computeInput(const ShadowChain& chain) {
    // Allure de la voix qui entre dans le module : spectre moyen des passages où elle parle.
    std::vector<float> window(kVoiceSize);
    std::vector<double> sum(kVoiceSize / 2 + 1, 0.0);
    std::size_t count = 0;
    for (long long end = chain.oldest() + static_cast<long long>(kVoiceSize); end <= chain.processed();
         end += static_cast<long long>(kVoiceSize / 2)) {
        chain.copy(ShadowChain::Current, stage() - 1, end - static_cast<long long>(kVoiceSize), kVoiceSize, window.data());
        double energy = 0.0;
        for (float v : window) energy += static_cast<double>(v) * v;
        if (toDb(energy / static_cast<double>(kVoiceSize)) <= ShadowChain::kVoiceDb) continue;
        const std::vector<float>& bins = voice_.bins(window.data(), true);
        for (std::size_t k = 0; k < sum.size(); ++k) sum[k] += bins[k];
        ++count;
    }
    if (count == 0) return;  // pas de voix gardée : l'allure précédente reste
    for (std::size_t k = 0; k < sum.size(); ++k) input_[k] = sum[k] / static_cast<double>(count);
    hasInput_ = true;
}

void ResponseView::refresh(const ShadowChain& chain) {
    bool recomputed = false;
    for (int w = 0; w < 2; ++w) {
        const auto which = static_cast<ShadowChain::Which>(w);
        if (chain.generation(which) == generation_[w]) continue;
        if (hasData_)
            for (std::size_t k = 0; k < response_[w].size(); ++k) from_[w][k] = glided(from_[w][k], response_[w][k]);
        generation_[w] = chain.generation(which);
        computeResponse(w, chain.params(which));
        if (!hasData_) from_[w] = response_[w];
        recomputed = true;
    }
    if (recomputed && hasData_) startGlide();
    if (recomputed && generation_[0] != ~std::uint64_t{0} && generation_[1] != ~std::uint64_t{0}) hasData_ = true;
    if (recomputed) touch();
    const bool fresh = chain.generation(ShadowChain::Current) != inputGeneration_;
    if (fresh || static_cast<double>(chain.processed() - inputAt_) >= kInputEverySeconds * chain.sampleRate()) {
        inputGeneration_ = chain.generation(ShadowChain::Current);
        inputAt_ = chain.processed();
        computeInput(chain);
        touch();
    }
}

double ResponseView::responseDb(int which, double hz) const noexcept {
    const double x = hz / impulse_.binHz();
    const auto k = std::min(static_cast<std::size_t>(x), response_[which].size() - 2);
    const double t = x - static_cast<double>(k);
    return toDb(response_[which][k] * (1.0 - t) + response_[which][k + 1] * t);
}

double ResponseView::regionGainDb(std::size_t region) const noexcept {
    if (!hasInput_) return 0.0;
    double in = 0.0, out = 0.0;
    for (std::size_t k = 1; k < input_.size(); ++k) {
        const double f = static_cast<double>(k) * voice_.binHz();
        if (f < draw::kRegionEdges[region] || f >= draw::kRegionEdges[region + 1] || f < 50.0) continue;
        in += input_[k];
        out += input_[k] * std::pow(10.0, responseDb(1, f) / 10.0);
    }
    return in > 0.0 ? toDb(out) - toDb(in) : 0.0;
}


double ResponseView::ringMs() const noexcept {
    return ringMsOf(current());
}

std::vector<std::pair<std::size_t, double>> ResponseView::strongestRegions() const {
    std::vector<std::pair<std::size_t, double>> changes;
    for (std::size_t r = 0; r < draw::kRegions; ++r) {
        const double g = regionGainDb(r);
        if (std::fabs(g) >= kNoticeableDb) changes.emplace_back(r, g);
    }
    std::sort(changes.begin(), changes.end(), [](const auto& x, const auto& y) { return std::fabs(x.second) > std::fabs(y.second); });
    if (changes.size() > 2) changes.resize(2);
    return changes;
}

std::vector<Metric> ResponseView::metrics(const ViewLabels& l) const {
    const auto hz = [&](double v) { return format::number(v, 0, false, l.decimal); };
    std::vector<Metric> out;
    if (kind_ == Kind::Resonator) {
        const ResonatorParams& r = current().resonator;
        const ResonatorParams& p = initial().resonator;
        const auto ms = [&](double v) { return format::number(v, 0, false, l.decimal); };
        const double ringBefore = ringMsOf(initial()), ringNow = ringMs();
        out.push_back({l.frequency, format::withUnit(hz(r.frequencyHz), l.hz), previousOf("resonator.frequency", hz(p.frequencyHz)),
                       "resonator.frequency"});
        out.push_back({l.harmonics, r.oddHarmonics ? l.odd : l.all, previousOf("resonator.odd", p.oddHarmonics ? l.odd : l.all),
                       "resonator.odd"});
        out.push_back({l.ringing, format::withUnit(ms(ringNow), l.ms),
                       std::lround(ringBefore) != std::lround(ringNow) ? ms(ringBefore) : std::string(), "resonator.feedback"});
        return out;
    }
    if (kind_ == Kind::LowCut) {
        out.push_back({l.cutoff, format::withUnit(hz(current().filter.frequencyHz), l.hz),
                       previousOf("filter.frequency", hz(initial().filter.frequencyHz)), "filter.frequency"});
    } else {
        const BandFilterParams& b = current().bandFilter;
        const BandFilterParams& p = initial().bandFilter;
        const std::string dash = "\xE2\x80\x93";
        const bool moved = !previousOf("band.low", "x").empty() || !previousOf("band.high", "x").empty();
        out.push_back({l.band, format::withUnit(hz(b.lowHz) + dash + hz(b.highHz), l.hz),
                       moved ? hz(p.lowHz) + dash + hz(p.highHz) : std::string(),
                       explained() == "band.high" ? "band.high" : "band.low"});
    }
    for (const auto& [region, db] : strongestRegions())
        out.push_back({l.regionNames[region], format::withUnit(format::number(db, 0, true, l.decimal), l.db), "", ""});
    return out;
}

std::string ResponseView::description(const ViewLabels& l) const {
    return kind_ == Kind::LowCut ? l.lowCutText : (kind_ == Kind::Band ? l.bandText : l.resonatorText);
}

std::string ResponseView::effect(const ViewLabels& l) const {
    if (kind_ == Kind::Resonator) return format::fill(l.ringingEffect, format::number(ringMs(), 0, false, l.decimal));
    // Filtres : l'effet sur la voix qui entre, par zone (les deux qui changent le plus).
    std::string effects;
    for (const auto& [region, db] : strongestRegions())
        effects += (effects.empty() ? "" : ", ") + std::string(l.regionWords[region]) + " " +
                   format::withUnit(format::number(db, 0, true, l.decimal), l.db);
    return effects.empty() ? std::string(l.unchanged) : effects;
}

void ResponseView::drawPlot(Canvas& c, float left, float top, float right, float bottom, const Theme& t,
                            const ViewLabels& l) {
    const float lh = c.lineHeight(), lhLabel = c.lineHeight(TextStyle::Label);
    const bool linear = kind_ == Kind::Resonator;
    const double fLow = linear ? 0.0 : 50.0;
    double fHigh = std::min(16000.0, 0.45 * sampleRate_);
    if (linear) {
        const double f0 = std::max(Resonator::kMinFrequencyHz, current().resonator.frequencyHz);
        fHigh = std::clamp(std::ceil(12.0 * f0 / 500.0) * 500.0, 1000.0, 4000.0);
    }
    const auto X = [&](double f) {
        const double u = linear ? (f - fLow) / (fHigh - fLow) : std::log(f / fLow) / std::log(fHigh / fLow);
        return left + static_cast<float>(u) * (right - left);
    };
    const auto F = [&](float x) {
        const double u = static_cast<double>((x - left) / (right - left));
        return linear ? fLow + u * (fHigh - fLow) : fLow * std::pow(fHigh / fLow, u);
    };
    // Une colonne par pixel ou presque : pour le résonateur, le maximum de chaque colonne (les pics restent).
    const int columns = std::max(2, static_cast<int>((right - left) / (linear ? 1.5f : 3.0f)));
    std::vector<double> freqs(static_cast<std::size_t>(columns));
    std::vector<double> shown[2];
    for (int w = 0; w < 2; ++w) shown[w].resize(freqs.size());
    double peak = -1e9;
    for (int i = 0; i < columns; ++i) {
        const float x0 = left + (right - left) * static_cast<float>(i) / static_cast<float>(columns);
        const float x1 = left + (right - left) * static_cast<float>(i + 1) / static_cast<float>(columns);
        const double f0 = std::max(1.0, F(x0)), f1 = F(x1);
        freqs[static_cast<std::size_t>(i)] = 0.5 * (f0 + f1);
        for (int w = 0; w < 2; ++w) {
            double best = -1e9;
            const auto k0 = static_cast<std::size_t>(f0 / impulse_.binHz()), k1 = static_cast<std::size_t>(f1 / impulse_.binHz());
            for (std::size_t k = k0; k <= std::max(k0, k1) && k + 1 < response_[w].size(); ++k)
                best = std::max(best, toDb(glided(from_[w][k], response_[w][k])));
            shown[w][static_cast<std::size_t>(i)] = best;
            peak = std::max(peak, best);
        }
    }
    // Échelle : filtres en multiples de 12 dB sur 48 dB ; résonateur plus serré (6 dB sur 30 dB), ses pics sont
    // de quelques dB. 0 dB (module sans effet) est toujours gradué.
    const float major = linear ? 6.0f : 12.0f;
    const float topDb = static_cast<float>(std::max(static_cast<double>(major), std::ceil((peak + 2.0) / major) * major));
    const float floorDb = topDb - (linear ? 30.0f : 48.0f);
    const auto Y = [&](double db) {
        return bottom - static_cast<float>((std::clamp(db, static_cast<double>(floorDb), static_cast<double>(topDb)) - floorDb) /
                                           (topDb - floorDb)) * (bottom - top);
    };

    // Allure de la voix entrante, en silhouette : sa propre échelle (sans graduation), pour voir où est son énergie.
    if (hasInput_) {
        std::vector<double> level(freqs.size(), -1e9);
        double loudest = -1e9;
        for (int i = 0; i < columns; ++i) {
            const double f0 = std::max(1.0, F(left + (right - left) * static_cast<float>(i) / static_cast<float>(columns)));
            const double f1 = F(left + (right - left) * static_cast<float>(i + 1) / static_cast<float>(columns));
            const auto k0 = static_cast<std::size_t>(f0 / voice_.binHz()), k1 = static_cast<std::size_t>(f1 / voice_.binHz());
            double best = 0.0;
            for (std::size_t k = k0; k <= std::max(k0, k1) && k < input_.size(); ++k) best = std::max(best, input_[k]);
            level[static_cast<std::size_t>(i)] = toDb(best);
            loudest = std::max(loudest, level[static_cast<std::size_t>(i)]);
        }
        std::vector<Point> outline;
        outline.reserve(freqs.size());
        for (int i = 0; i < columns; ++i) {
            const double u = std::clamp((level[static_cast<std::size_t>(i)] - (loudest - kInputSpanDb)) / kInputSpanDb, 0.0, 1.0);
            outline.push_back({X(freqs[static_cast<std::size_t>(i)]), bottom - static_cast<float>(u) * 0.85f * (bottom - top)});
        }
        draw::silhouette(c, outline, bottom, format::scaleAlpha(t.input, draw::kSilhouetteAlpha * (1.0 - 0.5 * emphasis())));
    }

    // Graduations : niveau du module en dB (0 dB = inchangé), fréquences.
    draw::levelAxis(c, t, l.db, l.decimal, Y, topDb, floorDb, major, 0.0f, left, right, 0.0);
    if (linear) {
        const double step = fHigh > 2000.0 ? 1000.0 : 500.0;
        bool first = true;
        for (double f = step; f < fHigh - 1.0; f += step) {
            const float x = X(f);
            c.line({x, bottom}, {x, bottom + 4.0f}, t.axis, 1.0f);
            const std::string label = first ? format::withUnit(draw::hz(f, l.decimal), l.hz) : draw::hz(f, l.decimal);
            if (x + 0.5f * c.textWidth(label.c_str()) <= right + draw::kPad)
                c.text(x, bottom + 6.0f + 0.5f * lh, label.c_str(), t.inkSecondary, Align::Center);
            first = false;
        }
        c.line({left, bottom}, {right, bottom}, t.axis, 1.0f);
        // Résonances du réglage en cours : repères au-dessus du tracé, les trois premières chiffrées.
        const ResonatorParams& r = current().resonator;
        if (moduleOn("resonator") && r.frequencyHz > 0.0) {
            int shownLabels = 0;
            float lastLabel = -1e9f;
            for (int k = 1; r.frequencyHz * k < fHigh; k += r.oddHarmonics ? 2 : 1) {
                // La fondamentale ressort : repère plus long et plus épais, fréquence en clair.
                const bool fundamental = k == 1;
                const float x = X(r.frequencyHz * k);
                c.line({x, top - (fundamental ? 6.0f : 4.0f)}, {x, top}, t.current, fundamental ? 2.5f : 1.5f);
                const std::string label = draw::hz(r.frequencyHz * k, l.decimal);
                const float w = c.textWidth(label.c_str(), TextStyle::Label);
                if (shownLabels < 3 && x - 0.5f * w > lastLabel + 6.0f && x + 0.5f * w <= right + draw::kPad) {
                    c.text(x, top - 0.5f * lhLabel - 5.0f - (fundamental ? 1.0f : 0.0f), label.c_str(),
                           fundamental ? t.ink : t.inkSecondary, Align::Center, TextStyle::Label);
                    lastLabel = x + 0.5f * w;
                    ++shownLabels;
                }
            }
        }
    } else {
        draw::frequencyAxis(c, t, l.regionNames, l.hz, l.decimal, X, fLow, fHigh, left, top, right, bottom);
        // Fréquences de coupure : celles du preset (s'il diffère), puis celles du réglage en cours.
        const auto cutoffs = [&](const EngineParams& p) {
            std::vector<double> f;
            if (kind_ == Kind::LowCut && p.filterEnabled) f.push_back(p.filter.frequencyHz);
            if (kind_ == Kind::Band && p.bandFilterEnabled) f = {p.bandFilter.lowHz, p.bandFilter.highHz};
            return f;
        };
        const std::vector<double> before = cutoffs(initial()), now = cutoffs(current());
        if (before != now)
            for (double f : before)
                if (f > fLow && f < fHigh) cutoffMarker(c, X(f), top, bottom, t.initial);
        for (double f : now)
            if (f > fLow && f < fHigh) cutoffMarker(c, X(f), top, bottom, t.current);
    }

    std::vector<Point> curves[2];
    for (int w = 0; w < 2; ++w)
        for (std::size_t i = 0; i < freqs.size(); ++i) curves[w].push_back({X(freqs[i]), Y(shown[w][i])});
    c.clip(left, top, right - left, bottom - top);
    draw::trio(c, t, {}, curves[0], curves[1], t.input, t.current);
    c.resetClip();

    if (!pointerInside_ || pointerX_ < left || pointerX_ > right || pointerY_ < top || pointerY_ > bottom) return;
    const double f = F(pointerX_);
    c.line({pointerX_, top}, {pointerX_, bottom}, t.axis, 1.0f);
    const auto db = [&](int w) { return format::withUnit(format::number(responseDb(w, f), 1, true, l.decimal), l.db); };
    c.dot({pointerX_, Y(responseDb(0, f))}, 4.5f, t.initial);
    c.dot({pointerX_, Y(responseDb(1, f))}, 3.5f, t.current);
    draw::tooltip(c, t, pointerX_, pointerY_, right + draw::kPad, top, bottom,
                  format::withUnit(format::number(f, 0, false, l.decimal), l.hz),
                  {{std::string(l.frame.preset) + l.colon + db(0), t.initial, draw::kTraceWidth},
                   {std::string(l.frame.current) + l.colon + db(1), t.current, draw::kLineWidth}});
}

}  // namespace kbve::viz
