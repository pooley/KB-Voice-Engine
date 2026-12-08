#include "kbve/viz/ResponseScreen.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "Draw.h"
#include "ScreenStyle.h"
#include "kbve/Engine.h"
#include "kbve/Modules.h"
#include "kbve/Parameters.h"
#include "kbve/Resonator.h"

namespace kbve::viz {

using namespace screen;

namespace {

constexpr std::size_t kImpulseSize = 16384;  // réponse impulsionnelle : 0,37 s à 44,1 kHz
constexpr std::size_t kVoiceSize = 4096;     // une fenêtre de la voix : 85 ms à 48 kHz
constexpr std::size_t kWarmup = 2048;        // silence avant l'impulsion : réglages lissés déjà en place
constexpr double kHeadroomDb = 4.0;          // marge au-dessus du plus haut de la courbe
constexpr double kVoiceShare = 0.85;         // la voix la plus forte monte à 85 % de la hauteur

// Ce qu'un réglage touche, pour le faire ressortir pendant son explication.
constexpr unsigned kCurve = 1u, kLow = 2u, kHigh = 4u, kPeak = 8u, kShelf = 16u, kVoice = 32u;

unsigned litElements(const std::string& focus) {
    if (focus == "filter.frequency" || focus == "band.low") return kCurve | kLow;
    if (focus == "resonator.frequency" || focus == "resonator.odd") return kCurve | kLow;  // kLow : les harmoniques
    if (focus == "resonator.feedback") return kCurve;
    if (focus == "resonator.dry" || focus == "resonator.wet") return kCurve | kVoice;
    if (focus == "band.high") return kCurve | kHigh;
    if (focus == "band.steep") return kCurve | kLow | kHigh;
    if (focus == "band.peakHz" || focus == "band.peakDb" || focus == "band.peakQ") return kCurve | kPeak;
    if (focus == "band.shelfHz" || focus == "band.shelfDb") return kCurve | kShelf;
    if (focus == "band.mix" || focus == "band.outputDb") return kCurve | kVoice;
    return kCurve | kLow | kHigh | kPeak | kShelf | kVoice;  // le module allumé ou coupé
}

double toDb(double power) {
    return 10.0 * std::log10(power + 1e-20);
}

/// Valeur à `hz` d'une courbe en dB par raie (entre deux raies, en ligne droite).
double atHz(const std::vector<float>& db, double binHz, double hz) {
    if (db.size() < 2) return 0.0;
    const double x = std::max(0.0, hz / binHz);
    const auto k = std::min(static_cast<std::size_t>(x), db.size() - 2);
    const double t = std::clamp(x - static_cast<double>(k), 0.0, 1.0);
    return static_cast<double>(db[k]) * (1.0 - t) + static_cast<double>(db[k + 1]) * t;
}

bool ofModule(const Parameter& p, const char* module) {
    const std::size_t n = std::strlen(module);
    return std::strncmp(p.id, module, n) == 0 && p.id[n] == '.';
}

/// Les réglages changent la voix qui entre à l'étage `stage` (entrée du module `stage`, compté depuis 0) : tous ceux
/// qui ne sont ni à ce module ni aux suivants (par prudence, ceux d'aucun module aussi), et la courbe de nivellement du
/// compresseur s'il précède.
bool upstreamDiffer(const EngineParams& a, const EngineParams& b, int stage) {
    for (const Parameter& p : parameters()) {
        bool after = false;
        for (int k = stage; k < Engine::kStages && !after; ++k) after = ofModule(p, Engine::stageModule(k));
        if (!after && p.get(a) != p.get(b)) return true;
    }
    return stage >= stageOf("compressor") && Gesture::differ(a, b, "compressor");
}

}  // namespace

ResponseScreen::ResponseScreen() = default;
ResponseScreen::~ResponseScreen() = default;

void ResponseScreen::prepare(double sampleRate) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    stage_ = stageOf(module()) - 1;
    engine_ = std::make_unique<Engine>();
    engine_->prepare({sampleRate_, 512, 1});
    impulse_.prepare(sampleRate_, kImpulseSize, kLowHz, 16000.0);
    voice_.prepare(sampleRate_, kVoiceSize, kLowHz, 16000.0);
    for (int w = 0; w < 2; ++w) {
        response_[w].assign(kImpulseSize / 2 + 1, 0.0f);
        responseFrom_[w] = response_[w];
        dirty_[w] = true;
    }
    hasResponse_ = false;
    sinceResponse_ = 1e9;
    glide_ = kGlideSeconds;
    topFrom_ = topTo_ = majorDb();
    highFrom_ = highTo_ = highHz();
    windows_.clear();
    windowsGeneration_ = ~std::uint64_t{0};
    lastProcessed_ = -1;
    shownBegin_ = shownEnd_ = -1;
    inputAt_ = -1;
    inputDirty_ = true;
    input_.assign(kVoiceSize / 2 + 1, -200.0f);
    inputFrom_ = input_;
    inputPower_.assign(kVoiceSize / 2 + 1, 0.0);
    hasInput_ = false;
    sinceInput_ = 1e9;
    inputGlide_ = kInputEverySeconds;
}

void ResponseScreen::setKind(Kind kind) {
    if (kind == kind_ && engine_) return;
    kind_ = kind;
    gesture_.setModule(module());
    differ_ = Gesture::differ(current_, initial_, module());
    prepare(sampleRate_);
}

unsigned ResponseScreen::stages() const noexcept {
    return ShadowChain::stageBit(stage_);
}

void ResponseScreen::setSettings(const EngineParams& current, const EngineParams& initial) {
    gesture_.setModule(module());  // sans effet si c'est déjà lui
    gesture_.observe(current);
    // La courbe ne dépend que des réglages du module (les autres sont coupés pour la mesurer).
    if (Gesture::differ(current, current_, module())) dirty_[1] = true;
    if (Gesture::differ(initial, initial_, module())) dirty_[0] = true;
    current_ = current;
    initial_ = initial;
    differ_ = Gesture::differ(current, initial, module());
}

void ResponseScreen::computeResponse(int which) {
    // Le moteur, tous les autres modules coupés et les réglages d'ensemble au neutre, reçoit une impulsion : les modules
    // coupés laissent passer le signal tel quel (retardé), la transformée donne exactement la courbe du module.
    engine_->setParams(soloModule(which == 1 ? current_ : initial_, module()));
    engine_->reset();
    const auto latency = static_cast<std::size_t>(engine_->latencySamples());
    scratch_.assign(kWarmup + latency + kImpulseSize, 0.0f);
    scratch_[kWarmup] = 1.0f;
    float* channels[1] = {scratch_.data()};
    engine_->process(channels, 1, static_cast<int>(scratch_.size()));
    const std::vector<float>& bins = impulse_.bins(scratch_.data() + kWarmup + latency, false);
    for (std::size_t k = 0; k < bins.size() && k < response_[which].size(); ++k) response_[which][k] = static_cast<float>(toDb(bins[k]));
    dirty_[which] = false;
}

double ResponseScreen::highHz() const noexcept {
    const double top = std::min(16000.0, 0.45 * sampleRate_);
    if (!linear()) return top;
    // Résonateur : une douzaine d'harmoniques, arrondi à 500 Hz.
    const double f0 = std::max(Resonator::kMinFrequencyHz, current_.resonator.frequencyHz);
    return std::min(top, std::clamp(std::ceil(12.0 * f0 / 500.0) * 500.0, 1000.0, 4000.0));
}

double ResponseScreen::topFor() const noexcept {
    const double fLow = std::max(lowHz(), 1.0), fHigh = highHz();
    double peak = 0.0;
    for (int w = differ_ ? 0 : 1; w < 2; ++w)
        for (std::size_t k = 1; k < response_[w].size(); ++k) {
            const double f = static_cast<double>(k) * impulse_.binHz();
            if (f >= fLow && f <= fHigh) peak = std::max(peak, static_cast<double>(response_[w][k]));
        }
    const double major = majorDb(), headroom = linear() ? 2.0 : kHeadroomDb;
    return std::max(major, std::ceil((peak + headroom) / major) * major);
}

double ResponseScreen::shownHighHz() const noexcept {
    if (glide_ >= kGlideSeconds) return highTo_;
    return highFrom_ + (highTo_ - highFrom_) * static_cast<double>(ease(glide_ / kGlideSeconds));
}

float ResponseScreen::shownBinDb(int which, std::size_t bin) const noexcept {
    const float to = response_[which][bin];
    if (glide_ >= kGlideSeconds) return to;
    return responseFrom_[which][bin] + (to - responseFrom_[which][bin]) * ease(glide_ / kGlideSeconds);
}

double ResponseScreen::responseDb(int which, double hz) const noexcept {
    return atHz(response_[which], impulse_.binHz(), hz);
}

double ResponseScreen::shownResponseDb(int which, double hz) const noexcept {
    const double to = responseDb(which, hz);
    if (glide_ >= kGlideSeconds) return to;
    const double from = atHz(responseFrom_[which], impulse_.binHz(), hz);
    return from + (to - from) * static_cast<double>(ease(glide_ / kGlideSeconds));
}

double ResponseScreen::shownTopDb() const noexcept {
    if (glide_ >= kGlideSeconds) return topTo_;
    return topFrom_ + (topTo_ - topFrom_) * static_cast<double>(ease(glide_ / kGlideSeconds));
}

float ResponseScreen::shownInputDb(std::size_t bin) const noexcept {
    if (inputGlide_ >= kInputEverySeconds) return input_[bin];
    return inputFrom_[bin] + (input_[bin] - inputFrom_[bin]) * ease(inputGlide_ / kInputEverySeconds);
}

bool ResponseScreen::computeInput(const ShadowChain& chain, long long begin, long long end, bool frozen) {
    // Spectre moyen des fenêtres où la voix parle, parmi celles du passage montré. La fenêtre j couvre les indices
    // gardés [j·n, (j+1)·n) de l'étage ; son signal vient de l'entrée du moteur, en retard de la latence des modules
    // d'avant : c'est à cette place, dans le flux, que la bande l'a écrit.
    const auto n = static_cast<long long>(kVoiceSize);
    const long long oldest = chain.oldest(), processed = chain.processed();
    const long long latency = chain.stageLatency(stage_);
    while (!windows_.empty() && windows_.begin()->first * n < oldest) windows_.erase(windows_.begin());
    std::vector<double> sum(kVoiceSize / 2 + 1, 0.0);
    std::vector<float> samples(kVoiceSize);
    std::size_t count = 0;
    for (long long j = (oldest + n - 1) / n; (j + 1) * n <= processed; ++j) {
        const long long center = chain.streamIndex(std::max(0LL, j * n + n / 2 - latency));
        if (center < begin || center >= end) continue;
        auto it = windows_.find(j);
        if (it == windows_.end()) {
            Window window;
            chain.copy(ShadowChain::Current, stage_, j * n, kVoiceSize, samples.data());
            double energy = 0.0;
            for (const float v : samples) energy += static_cast<double>(v) * v;
            window.voiced = toDb(energy / static_cast<double>(n)) > ShadowChain::kVoiceDb;
            if (window.voiced) {
                const std::vector<float>& bins = voice_.bins(samples.data(), true);
                window.power.assign(bins.begin(), bins.end());
            }
            it = windows_.emplace(j, std::move(window)).first;
        }
        if (!it->second.voiced) continue;
        for (std::size_t k = 0; k < sum.size(); ++k) sum[k] += static_cast<double>(it->second.power[k]);
        ++count;
    }
    const bool had = hasInput_;
    if (count == 0) {
        hasInput_ = false;
        return had;
    }
    // La silhouette glisse de ce qu'elle montrait vers la nouvelle mesure.
    if (had && !frozen) {
        for (std::size_t k = 0; k < input_.size(); ++k) inputFrom_[k] = shownInputDb(k);
        inputGlide_ = 0.0;
    } else {
        inputGlide_ = kInputEverySeconds;
    }
    for (std::size_t k = 0; k < input_.size(); ++k) {
        inputPower_[k] = sum[k] / static_cast<double>(count);
        input_[k] = static_cast<float>(toDb(inputPower_[k]));
    }
    hasInput_ = true;
    return true;
}

bool ResponseScreen::update(const ShadowChain& chain, const LiveBand& band, double seconds, bool frozen) {
    bool redraw = glide_ < kGlideSeconds || inputGlide_ < kInputEverySeconds;
    if (gesture_.advance(seconds)) redraw = true;  // l'explication s'efface
    seconds = std::max(0.0, seconds);
    glide_ = frozen ? kGlideSeconds : std::min(kGlideSeconds, glide_ + seconds);
    inputGlide_ = frozen ? kInputEverySeconds : std::min(kInputEverySeconds, inputGlide_ + seconds);
    sinceResponse_ += seconds;
    sinceInput_ += seconds;
    if (!engine_) return redraw;

    // La courbe : remesurée quand un réglage du module a changé, au plus quinze fois par seconde (tout de suite la
    // première fois, et figé). Elle glisse de ce qu'elle montrait vers la nouvelle mesure, l'échelle avec elle.
    if ((dirty_[0] || dirty_[1]) && (!hasResponse_ || frozen || sinceResponse_ >= kResponseEverySeconds)) {
        const double top = shownTopDb(), high = shownHighHz();
        if (hasResponse_)
            for (int w = 0; w < 2; ++w)
                for (std::size_t k = 0; k < response_[w].size(); ++k) {
                    const float e = glide_ >= kGlideSeconds ? 1.0f : ease(glide_ / kGlideSeconds);
                    responseFrom_[w][k] += (response_[w][k] - responseFrom_[w][k]) * e;
                }
        for (int w = 0; w < 2; ++w)
            if (dirty_[w]) computeResponse(w);
        topTo_ = topFor();
        highTo_ = highHz();
        if (!hasResponse_ || frozen) {
            for (int w = 0; w < 2; ++w) responseFrom_[w] = response_[w];
            topFrom_ = topTo_;
            highFrom_ = highTo_;
            glide_ = kGlideSeconds;
        } else {
            topFrom_ = top;
            highFrom_ = high;
            glide_ = 0.0;
        }
        hasResponse_ = true;
        sinceResponse_ = 0.0;
        redraw = true;
    }

    // La voix qui entre. Analysée par fenêtres, une fois : tout est réanalysé si la chaîne a été vidée, ou si un réglage
    // d'un module d'avant a changé la voix (un réglage de ce module, ou d'un suivant, ne la change pas). Étages pas
    // encore calculés (l'écran vient de s'ouvrir) : ce qui est montré reste.
    if (!chain.filled(ShadowChain::Current)) return redraw;
    const long long processed = chain.processed();
    if (processed < lastProcessed_) {
        windows_.clear();
        inputDirty_ = true;
    }
    lastProcessed_ = processed;
    if (chain.generation(ShadowChain::Current) != windowsGeneration_) {
        if (upstreamDiffer(chain.params(ShadowChain::Current), windowsParams_, stage_)) {
            windows_.clear();
            inputDirty_ = true;
        }
        windowsParams_ = chain.params(ShadowChain::Current);
        windowsGeneration_ = chain.generation(ShadowChain::Current);
    }
    long long begin = 0, end = 0;
    if (!band.shown(begin, end)) return redraw;
    const bool fresh = inputDirty_ || begin != shownBegin_ || end != shownEnd_ || processed != inputAt_;
    if (fresh && (frozen || sinceInput_ >= kInputEverySeconds)) {
        if (computeInput(chain, begin, end, frozen)) redraw = true;
        shownBegin_ = begin;
        shownEnd_ = end;
        inputAt_ = processed;
        inputDirty_ = false;
        sinceInput_ = 0.0;
    }
    return redraw;
}

double ResponseScreen::regionGainDb(std::size_t region) const noexcept {
    if (!hasInput_ || region >= draw::kRegions) return 0.0;
    double in = 0.0, out = 0.0;
    for (std::size_t k = 1; k < inputPower_.size(); ++k) {
        const double f = static_cast<double>(k) * voice_.binHz();
        if (f < kLowHz || f < draw::kRegionEdges[region] || f >= draw::kRegionEdges[region + 1]) continue;
        in += inputPower_[k];
        out += inputPower_[k] * std::pow(10.0, responseDb(1, f) / 10.0);
    }
    return in > 0.0 ? toDb(out) - toDb(in) : 0.0;
}

std::vector<std::pair<std::size_t, double>> ResponseScreen::strongestRegions() const {
    std::vector<std::pair<std::size_t, double>> changes;
    for (std::size_t r = 0; r < draw::kRegions; ++r) {
        const double g = regionGainDb(r);
        if (std::fabs(g) >= kNoticeableDb) changes.emplace_back(r, g);
    }
    std::sort(changes.begin(), changes.end(), [](const auto& x, const auto& y) { return std::fabs(x.second) > std::fabs(y.second); });
    if (changes.size() > 2) changes.resize(2);
    return changes;
}

void ResponseScreen::draw(Canvas& c, Rect area, const Labels& labels) const {
    if (!hasResponse_) return;
    const bool dimmed = !enabled(current_);
    // En haut, la place des noms des courbes ; en bas, celle des fréquences.
    const float left = area.x, right = area.x + area.w;
    const float top = area.y + 30.0f, bottom = area.y + area.h - 24.0f;
    if (bottom - top < 40.0f || right - left < 120.0f) return;
    // Fréquences : en octaves pour les filtres, linéaires pour le résonateur.
    const bool lin = linear();
    const double fLow = lowHz(), fHigh = shownHighHz();
    const double octaves = lin ? 1.0 : std::log(fHigh / fLow);
    const auto X = [&](double f) {
        const double g = std::clamp(f, fLow, fHigh);
        const double u = lin ? (g - fLow) / (fHigh - fLow) : std::log(g / fLow) / octaves;
        return left + static_cast<float>(u) * (right - left);
    };
    const auto F = [&](float x) {
        const double u = static_cast<double>((x - left) / (right - left));
        return lin ? fLow + u * (fHigh - fLow) : fLow * std::exp(u * octaves);
    };
    const double span = spanDb(), major = majorDb();
    const double topDb = shownTopDb(), floorDb = topDb - span;
    const auto Y = [&](double db) {
        return bottom - static_cast<float>((std::clamp(db, floorDb, topDb) - floorDb) / span) * (bottom - top);
    };

    // Le réglage expliqué : ce qu'il touche ressort, le reste s'estompe.
    const std::string& focused = focus();
    const float emphasis = static_cast<float>(this->emphasis());
    const unsigned lit = litElements(focused);
    const auto weight = [&](unsigned element) {
        if (focused.empty()) return 1.0f;
        return (lit & element) != 0u ? 1.0f + 0.8f * emphasis : 1.0f - 0.65f * emphasis;
    };

    // Échelle : une ligne toutes les 12 dB (6 pour le résonateur), 0 dB (la voix telle quelle) marquée ; noms à droite
    // (une ligne sur deux si la place manque), posés après les courbes.
    std::vector<std::pair<float, std::string>> ticks;
    const int step = static_cast<int>(major);
    const int named = (bottom - top) / static_cast<float>(span / major) >= 20.0f ? step : 2 * step;
    for (int db = static_cast<int>(std::floor(topDb / major)) * step; db > floorDb + 1e-6; db -= step) {
        const float y = std::round(Y(db)) + 0.5f;
        if (y < top + 4.0f) continue;
        c.line({left, y}, {right, y}, db == 0 ? shade(kSeparator, 0.55f, dimmed) : shade(kGrid, 1.0f, dimmed), 1.0f);
        if (db % named == 0) ticks.emplace_back(y, dbLabel(db, labels.db, true));
    }
    // Zones du spectre (filtres) : séparées par un trait, nommées en haut ; fréquences repères dessous.
    std::vector<std::pair<float, float>> regions;
    for (std::size_t r = 0; r < draw::kRegions && !lin; ++r) {
        const double lo = std::max(fLow, draw::kRegionEdges[r]), hi = std::min(fHigh, draw::kRegionEdges[r + 1]);
        if (hi <= lo) {
            regions.emplace_back(0.0f, 0.0f);
            continue;
        }
        const float x0 = X(lo), x1 = X(hi);
        regions.emplace_back(x0, x1);
        if (r > 0) {
            const float x = std::round(x0) + 0.5f;
            c.line({x, top}, {x, bottom}, shade(kGrid, 1.0f, dimmed), 1.0f);
        }
    }
    c.line({left, bottom + 0.5f}, {right, bottom + 0.5f}, shade(kLaneEdge, 1.0f, dimmed), 1.0f);
    std::vector<double> marks;  // fréquences repères : 100 Hz, 1 kHz, 10 kHz ; tous les 500 Hz ou 1 kHz en linéaire
    if (lin) {
        const double every = fHigh > 2000.0 ? 1000.0 : 500.0;
        for (double f = every; f < fHigh - 0.25 * every; f += every) marks.push_back(f);
    } else {
        marks = {100.0, 1000.0, 10000.0};
    }
    for (const double f : marks) {
        if (f <= fLow || f >= fHigh) continue;
        const float x = std::round(X(f)) + 0.5f;
        c.line({x, bottom + 1.0f}, {x, bottom + 5.0f}, shade(kSeparator, 1.0f, dimmed), 1.0f);
        c.text(x, bottom + 14.0f, hzLabel(f, labels.decimal).c_str(), shade(kInput, 0.7f, dimmed), Align::Center, TextStyle::Tiny);
    }

    // Une colonne toutes les 3 px (1,5 px en linéaire, où chaque pic doit rester) : les fréquences de la courbe et de
    // la voix. En linéaire, la courbe prend le plus haut de sa colonne : les pics étroits ne disparaissent pas.
    const int columns = std::max(2, static_cast<int>((right - left) / (lin ? 1.5f : 3.0f)));
    std::vector<double> lows(static_cast<std::size_t>(columns) + 1);
    for (int i = 0; i <= columns; ++i) lows[static_cast<std::size_t>(i)] = F(left + (right - left) * static_cast<float>(i) / static_cast<float>(columns));
    const auto centerOf = [&](int i) {
        const double a = lows[static_cast<std::size_t>(i)], b = lows[static_cast<std::size_t>(i) + 1];
        return lin ? 0.5 * (a + b) : std::sqrt(a * b);
    };
    const auto curveAt = [&](int which, int i) {
        if (!lin) return shownResponseDb(which, centerOf(i));
        const auto k0 = static_cast<std::size_t>(lows[static_cast<std::size_t>(i)] / impulse_.binHz());
        const auto k1 = static_cast<std::size_t>(lows[static_cast<std::size_t>(i) + 1] / impulse_.binHz());
        double best = -1e9;
        for (std::size_t k = k0; k <= std::max(k0, k1) && k < response_[which].size(); ++k)
            best = std::max(best, static_cast<double>(shownBinDb(which, k)));
        return best;
    };

    c.clip(left, top - 2.0f, right - left, bottom - top + 3.0f);
    // La voix : ce qui entre (gris), et ce qui sort, la même passée dans la courbe (ambre). Même pente que l'échelle :
    // l'écart entre les deux est celui de la courbe à 0 dB.
    if (hasInput_) {
        std::vector<double> level(static_cast<std::size_t>(columns));
        double loudest = -1e9;
        for (int i = 0; i < columns; ++i) {
            const auto k0 = static_cast<std::size_t>(lows[static_cast<std::size_t>(i)] / voice_.binHz());
            const auto k1 = static_cast<std::size_t>(lows[static_cast<std::size_t>(i) + 1] / voice_.binHz());
            double best = -1e9;
            for (std::size_t k = k0; k <= std::max(k0, k1) && k < input_.size(); ++k) best = std::max(best, static_cast<double>(shownInputDb(k)));
            level[static_cast<std::size_t>(i)] = best;
            loudest = std::max(loudest, best);
        }
        const double base = loudest - kVoiceShare * span;
        const auto yVoice = [&](double db) {
            return bottom - static_cast<float>(std::clamp((db - base) / span, 0.0, 1.0)) * (bottom - top);
        };
        std::vector<Point> in, out;
        for (int i = 0; i < columns; ++i) {
            const auto u = static_cast<std::size_t>(i);
            const float x = i == 0 ? left : (i == columns - 1 ? right : X(centerOf(i)));
            in.push_back({x, yVoice(level[u])});
            out.push_back({x, yVoice(level[u] + shownResponseDb(1, centerOf(i)))});
        }
        const float alpha = std::min(1.0f, weight(kVoice));
        const auto fill = [&](const std::vector<Point>& outline, Color color, float a) {
            std::vector<Point> shape(outline);
            shape.push_back({right, bottom});
            shape.push_back({left, bottom});
            c.fillPolygon(shape.data(), shape.size(), shade(color, a, dimmed));
        };
        fill(in, kInput, 0.16f * alpha);
        fill(out, kOutput, 0.16f * alpha);
        c.polyline(in.data(), in.size(), shade(kInput, 0.45f * alpha, dimmed), 1.0f);
        c.polyline(out.data(), out.size(), shade(kOutput, 0.55f * alpha, dimmed), 1.0f);
    }

    // Les réglages (vert) : la coupure, ou les bords de la bande ; ceux du preset, s'ils diffèrent, en trace pâle. Hors
    // de l'axe, le repère reste au bord.
    const auto cutoffs = [&](const EngineParams& p) {
        std::vector<std::pair<double, unsigned>> f;
        if (kind_ == Kind::LowCut) f.emplace_back(p.filter.frequencyHz, kLow);
        else if (kind_ == Kind::Band) f = {{p.bandFilter.lowHz, kLow}, {p.bandFilter.highHz, kHigh}};
        return f;
    };
    const auto now = cutoffs(current_);
    std::string fundamental;
    float fundamentalX = 0.0f;
    if (kind_ == Kind::Resonator) {
        // Les harmoniques réglées, en haut du plan : la fondamentale plus longue (et nommée), les autres plus courtes ;
        // en harmoniques impaires, une sur deux.
        const ResonatorParams& r = current_.resonator;
        const double f0 = std::max(Resonator::kMinFrequencyHz, r.frequencyHz);
        const float alpha = std::min(1.0f, 0.85f * weight(kLow));
        for (int k = 1; f0 * k < fHigh; k += r.oddHarmonics ? 2 : 1) {
            const float x = std::round(X(f0 * k)) + 0.5f;
            c.line({x, top}, {x, top + (k == 1 ? 12.0f : 7.0f)}, shade(kTuned, k == 1 ? alpha : 0.6f * alpha, dimmed), k == 1 ? 2.0f : 1.5f);
        }
        fundamental = hzLabel(f0, labels.decimal);
        fundamentalX = X(f0);
    }
    if (differ_) {
        const auto was = cutoffs(initial_);
        for (std::size_t i = 0; i < was.size(); ++i) {
            if (was[i].first == now[i].first) continue;
            const float x = std::round(X(was[i].first)) + 0.5f;
            c.line({x, top}, {x, bottom}, shade(kTuned, 0.2f, dimmed), 1.0f, true);
        }
    }
    for (const auto& [f, element] : now) {
        const float x = std::round(X(f)) + 0.5f;
        c.line({x, top}, {x, bottom}, shade(kTuned, std::min(1.0f, 0.45f * weight(element)), dimmed), 1.0f, true);
        const Point tip[3] = {{x - 4.5f, bottom}, {x, bottom - 6.0f}, {x + 4.5f, bottom}};
        c.fillPolygon(tip, 3, shade(kTuned, std::min(1.0f, 0.85f * weight(element)), dimmed));
    }

    // La courbe : celle du preset (s'il diffère) en pointillés, puis celle du réglage en cours.
    std::vector<Point> current, preset;
    for (int i = 0; i < columns; ++i) {
        const float x = i == 0 ? left : (i == columns - 1 ? right : X(centerOf(i)));
        current.push_back({x, Y(curveAt(1, i))});
        if (differ_) preset.push_back({x, Y(curveAt(0, i))});
    }
    if (preset.size() >= 2) c.polyline(preset.data(), preset.size(), shade(kOutput, 0.5f, dimmed), 1.4f, true);
    glowing(c, current, kOutput, 2.0f, 6.0f, std::min(1.0f, weight(kCurve)), dimmed);

    // Résonance et brillance du filtre de bande : un point sur la courbe quand elles agissent (pâle pendant qu'on règle
    // l'une d'elles sans effet).
    if (kind_ == Kind::Band) {
        const BandFilterParams& b = current_.bandFilter;
        const auto point = [&](double f, unsigned element, bool acting) {
            const bool explained = !focused.empty() && (lit & element) != 0u && lit != litElements(std::string());
            if (!acting && !explained) return;
            const Point p{X(f), Y(shownResponseDb(1, f))};
            c.dot(p, 5.0f, shade(kPill, 1.0f, dimmed));
            c.dot(p, 3.5f, shade(kTuned, std::min(1.0f, (acting ? 0.9f : 0.35f) * weight(element)), dimmed));
        };
        point(b.peakHz, kPeak, b.peakDb != 0.0);
        point(b.shelfHz, kShelf, b.shelfDb != 0.0);
    }
    c.resetClip();

    // Noms : graduations à droite, zones en haut (s'il y a la place), courbes au coin.
    for (const auto& [y, name] : ticks) tickLabel(c, right - 6.0f, y, name, true, dimmed);
    for (std::size_t r = 0; r < regions.size(); ++r) {
        const auto [x0, x1] = regions[r];
        const float w = c.textWidth(labels.regions[r].c_str(), TextStyle::Tiny) + 10.0f;
        if (w > x1 - x0 - 8.0f) continue;
        tickLabel(c, std::round(0.5f * (x0 + x1) - 0.5f * w), top + 10.0f, labels.regions[r], false, dimmed);
    }
    if (!fundamental.empty()) {
        const float w = c.textWidth(fundamental.c_str(), TextStyle::Tiny) + 10.0f;
        const bool fits = fundamentalX + 6.0f + w <= right - 6.0f;
        tickLabel(c, fits ? fundamentalX + 6.0f : fundamentalX - 6.0f, top + 7.0f, fundamental, !fits, dimmed);
    }
    std::vector<std::pair<const std::string*, Color>> parts;
    if (hasInput_) parts.push_back({&labels.input, kInput});
    parts.push_back({&labels.current, kOutput});
    if (differ_) parts.push_back({&labels.preset, Color{0xF0, 0xB4, 0x3C, 150}});
    laneLabel(c, left + 12.0f, area.y + 16.0f, parts, dimmed);
}

}  // namespace kbve::viz
