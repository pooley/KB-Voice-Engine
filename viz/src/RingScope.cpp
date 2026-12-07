#include "kbve/viz/RingScope.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "kbve/Modules.h"
#include "kbve/RingModulator.h"
#include "ScreenStyle.h"
#include "kbve/util/Biquad.h"

namespace kbve::viz {

using namespace screen;

namespace {

constexpr double kPrerollSeconds = 0.1;  // le passe-haut du module (15 Hz) s'installe avant la partie montrée
constexpr double kSearchSeconds = 1.0;   // l'extrait est pris dans la dernière seconde de voix
constexpr long long kSearchStep = 256;   // débuts essayés, tous les 256 échantillons
constexpr float kVoiceHeight = 0.9f;     // crête de la voix, en demi-hauteurs utiles du plan

int inputStage() { return stageOf("ringmod") - 1; }  // ce qui entre dans le module

bool sameShape(const RingModulatorParams& a, const RingModulatorParams& b) {
    return a.bias == b.bias && a.rectify == b.rectify && a.spread == b.spread && a.mix == b.mix;
}

}  // namespace

void RingScope::prepare(double sampleRate) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    window_ = static_cast<std::size_t>(std::lround(kWindowSeconds * sampleRate_));
    travel_ = static_cast<std::size_t>(std::lround(kTravelSeconds * sampleRate_));
    preroll_ = static_cast<std::size_t>(std::lround(kPrerollSeconds * sampleRate_));
    stage_ = Stage::Empty;
    begin_ = -1;
    voice_.clear();
    phase_.clear();
    result_.clear();
    cursor_ = 0.0;
    fade_ = 0.0;
    stale_ = false;
    generation_ = ~std::uint64_t{0};
    triedAt_ = -1;
}

bool RingScope::keptBy(const ShadowChain& chain) const noexcept {
    return begin_ >= chain.oldest() && begin_ + static_cast<long long>(length()) <= chain.processed();
}

long long RingScope::pick(const ShadowChain& chain) const {
    // Le passage le plus fort de la dernière seconde de voix (la partie montrée, après le pré-roulement).
    if (chain.lastVoiced() < 0) return -1;
    const long long end = std::min(chain.processed(), chain.lastVoiced());
    const auto need = static_cast<long long>(length());
    const long long lo = std::max(chain.oldest(), end - std::llround(kSearchSeconds * sampleRate_) - need);
    if (end - lo < need) return -1;
    const int stage = inputStage();
    std::vector<double> sums(static_cast<std::size_t>(end - lo) + 1, 0.0);
    for (long long i = lo; i < end; ++i) {
        const double x = chain.at(ShadowChain::Current, stage, i);
        sums[static_cast<std::size_t>(i - lo) + 1] = sums[static_cast<std::size_t>(i - lo)] + x * x;
    }
    const auto shown = static_cast<long long>(window_ + travel_);
    const auto energy = [&](long long start) {
        const auto from = static_cast<std::size_t>(start - lo) + preroll_;
        return sums[from + static_cast<std::size_t>(shown)] - sums[from];
    };
    long long best = end - need;  // le plus récent, à égalité
    double bestEnergy = energy(best);
    for (long long start = lo; start + need <= end; start += kSearchStep) {
        const double e = energy(start);
        if (e > bestEnergy) {
            bestEnergy = e;
            best = start;
        }
    }
    const double db = 10.0 * std::log10(bestEnergy / static_cast<double>(shown) + 1e-20);
    return db > ShadowChain::kVoiceDb ? best : -1;
}

void RingScope::load(const ShadowChain& chain, const EngineParams& params, long long begin, bool keepPhase) {
    const std::size_t n = length();
    const int stage = inputStage();
    std::vector<float> voice(n);
    std::vector<double> phase(n, 0.0);
    bool engine = true;
    for (std::size_t i = 0; i < n; ++i) {
        const long long at = begin + static_cast<long long>(i);
        voice[i] = chain.at(ShadowChain::Current, stage, at);
        const float p = chain.carrierPhase(ShadowChain::Current, at);
        if (p < 0.0f) engine = false;
        phase[i] = p;
    }
    if (engine) {
        // La phase du moteur, déroulée (elle repasse de 1 à 0 à chaque période).
        double previous = phase[0], unwrapped = phase[0];
        for (std::size_t i = 1; i < n; ++i) {
            const double raw = phase[i];
            double step = raw - previous;
            step -= std::floor(step);
            previous = raw;
            unwrapped += step;
            phase[i] = unwrapped;
        }
    } else {
        // Module coupé : le moteur ne calcule pas la porteuse ; on la reconstitue (fréquence réglée, ou multiple de la
        // hauteur de la voix, gardée pendant les sons non voisés).
        const RingModulatorParams& r = params.ringModulator;
        double hz = std::max(0.0, r.frequencyHz);
        double cycles = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            if (r.trackRatio > 0.0 && i % 256 == 0) {
                const float voiceHz = chain.pitchHz(ShadowChain::Current, begin + static_cast<long long>(i));
                if (voiceHz > 0.0f) hz = r.trackRatio * voiceHz;
            }
            phase[i] = cycles;
            cycles += hz / sampleRate_;
        }
    }
    if (keepPhase && phase_.size() == n) {
        // La porteuse garde sa phase au milieu de l'écran : seules sa fréquence et sa forme changent.
        const std::size_t middle = std::min(n - 1, preroll_ + static_cast<std::size_t>(cursor_) + window_ / 2);
        const double offset = phase_[middle] - phase[middle];
        for (double& p : phase) p += offset;
    }
    float peak = 0.0f;
    for (std::size_t i = preroll_; i < n; ++i) peak = std::max(peak, std::abs(voice[i]));
    gain_ = kVoiceHeight / std::max(peak, 1e-6f);
    voice_ = std::move(voice);
    phase_ = std::move(phase);
    begin_ = begin;
    stale_ = false;
    computeResult(params);
}

void RingScope::computeResult(const EngineParams& params) {
    // Le canal gauche du module (porteuse en avance de l'écart stéréo), avec ses formules : porteuse, multiplication,
    // passe-haut, dosage.
    const RingModulatorParams& r = params.ringModulator;
    computed_ = r;
    computedOn_ = params.ringModulatorEnabled;
    const auto mix = static_cast<float>(computedOn_ ? std::clamp(r.mix, 0.0, 1.0) : 0.0);
    const double offset = 0.25 * std::clamp(r.spread, 0.0, 1.0);
    const double rectify = std::clamp(r.rectify, -1.0, 1.0);
    Biquad highPass;
    RingModulator::designHighPass(highPass, sampleRate_);
    result_.resize(voice_.size());
    for (std::size_t i = 0; i < voice_.size(); ++i) {
        const float x = voice_[i];
        const double wave = RingModulator::carrier(phase_[i] + offset, r.bias, rectify);
        const float wet = highPass.process(static_cast<float>(x * wave));
        result_[i] = x + mix * (wet - x);
    }
}

bool RingScope::update(const ShadowChain& chain, const EngineParams& params, double seconds, bool frozen) {
    if (chain.sampleRate() != sampleRate_) prepare(chain.sampleRate());
    bool changed = false;
    const std::uint64_t generation = chain.generation(ShadowChain::Current);

    // La chaîne a recalculé (un réglage a changé) : l'extrait est relu au même endroit, ou remplacé s'il n'est plus
    // gardé.
    if (stage_ != Stage::Empty && generation != generation_) {
        if (keptBy(chain)) {
            load(chain, params, begin_, true);
            generation_ = generation;
            changed = true;
        } else {
            stale_ = true;
        }
    }

    // Défilement et fondus.
    bool next = stage_ == Stage::Empty;
    if (stage_ != Stage::Empty) {
        if (frozen) {
            if (fade_ != 1.0 || stage_ != Stage::Shown) changed = true;
            fade_ = 1.0;
            stage_ = Stage::Shown;
            next = stale_;
        } else if (seconds > 0.0) {
            cursor_ = std::min(cursor_ + seconds * sampleRate_ / kSlowdown, static_cast<double>(travel_));
            const double fadeSamples = kFadeSeconds * sampleRate_ / kSlowdown;  // l'effacement se fait en défilant
            if (stage_ != Stage::Out && (stale_ || cursor_ >= static_cast<double>(travel_) - fadeSamples)) stage_ = Stage::Out;
            if (stage_ == Stage::In) {
                fade_ = std::min(1.0, fade_ + seconds / kFadeSeconds);
                if (fade_ >= 1.0) stage_ = Stage::Shown;
            } else if (stage_ == Stage::Out) {
                fade_ = std::max(0.0, fade_ - seconds / kFadeSeconds);
                next = fade_ <= 0.0;
            }
            changed = true;
        }
    }

    // Un nouvel extrait ; sans voix gardée, l'écran attend la voix (et ne cherche de nouveau que si la chaîne a du
    // nouveau).
    if (next) {
        long long at = -1;
        if (stage_ != Stage::Empty || chain.processed() != triedAt_ || generation != triedGeneration_) {
            at = pick(chain);
            triedAt_ = chain.processed();
            triedGeneration_ = generation;
        }
        if (at >= 0) {
            cursor_ = 0.0;
            load(chain, params, at, false);
            generation_ = generation;
            stage_ = frozen ? Stage::Shown : Stage::In;
            fade_ = frozen ? 1.0 : 0.0;
            changed = true;
        } else if (stage_ != Stage::Empty) {
            stage_ = Stage::Empty;
            begin_ = -1;
            voice_.clear();
            phase_.clear();
            result_.clear();
            fade_ = 0.0;
            changed = true;
        }
    }

    // Forme de la porteuse ou dosage changés : le résultat suit aussitôt.
    if (stage_ != Stage::Empty && (!sameShape(computed_, params.ringModulator) || computedOn_ != params.ringModulatorEnabled)) {
        computeResult(params);
        changed = true;
    }
    return changed;
}

double RingScope::carrierHz() const noexcept {
    if (phase_.empty()) return 0.0;
    const std::size_t a = std::min(phase_.size() - 1, preroll_ + static_cast<std::size_t>(cursor_));
    const std::size_t b = std::min(phase_.size() - 1, a + window_);
    return b > a ? (phase_[b] - phase_[a]) * sampleRate_ / static_cast<double>(b - a) : 0.0;
}

long long RingScope::shownIndex() const noexcept {
    return voice_.empty() ? -1 : begin_ + static_cast<long long>(preroll_) + static_cast<long long>(cursor_);
}

double RingScope::carrierPhaseAt(long long index) const noexcept {
    const long long i = index - begin_;
    return phase_.empty() || i < 0 || i >= static_cast<long long>(phase_.size()) ? 0.0 : phase_[static_cast<std::size_t>(i)];
}

float RingScope::resultAt(long long index) const noexcept {
    const long long i = index - begin_;
    return result_.empty() || i < 0 || i >= static_cast<long long>(result_.size()) ? 0.0f : result_[static_cast<std::size_t>(i)];
}

void RingScope::draw(Canvas& c, Rect plot, const Labels& labels, bool dimmed) const {
    // Deux plans : la voix et la porteuse superposées (on voit ce qui va être multiplié), puis le résultat.
    const float pad = 8.0f, laneH = (plot.h - 2.0f * pad) / 2.0f;
    for (int lane = 0; lane < 2; ++lane) {
        const float y0 = plot.y + pad + static_cast<float>(lane) * laneH, mid = y0 + laneH / 2.0f;
        c.line({plot.x, mid + 0.5f}, {plot.x + plot.w, mid + 0.5f}, shade(kGrid, 1.0f, dimmed), 1.0f);
        if (lane > 0) c.line({plot.x, y0 + 0.5f}, {plot.x + plot.w, y0 + 0.5f}, shade(kLaneEdge, 1.0f, dimmed), 1.0f);
    }
    if (voice_.empty()) return;

    // Un point par échantillon : la courbe glisse d'un bloc, sans scintiller.
    const double start = static_cast<double>(preroll_) + cursor_;
    const double perSample = static_cast<double>(plot.w) / static_cast<double>(window_);
    const std::size_t first = static_cast<std::size_t>(std::max(0.0, std::floor(start) - 1.0));
    const std::size_t last = std::min(voice_.size() - 1, static_cast<std::size_t>(std::ceil(start)) + window_ + 1);
    const double offset = 0.25 * std::clamp(computed_.spread, 0.0, 1.0);
    const double rectify = std::clamp(computed_.rectify, -1.0, 1.0);
    const bool right = computed_.spread > 0.01;
    const auto alpha = static_cast<float>(fade_);
    std::vector<Point> points(last - first + 1);
    const auto trace = [&](float mid, float amp, auto&& value) {
        for (std::size_t i = first; i <= last; ++i) {
            const auto x = static_cast<float>(plot.x + (static_cast<double>(i) - start) * perSample);
            points[i - first] = {x, mid - std::clamp(static_cast<float>(value(i)), -1.2f, 1.2f) * amp};
        }
    };

    const float y0 = plot.y + pad, mid0 = y0 + laneH / 2.0f, amp = laneH * 0.42f;
    trace(mid0, amp, [&](std::size_t i) { return voice_[i] * gain_; });
    c.polyline(points.data(), points.size(), shade(kInput, alpha, dimmed), 1.6f);
    if (right) {
        trace(mid0, amp, [&](std::size_t i) { return 0.85 * RingModulator::carrier(phase_[i] - offset, computed_.bias, rectify); });
        c.polyline(points.data(), points.size(), shade(kTuned, 0.45f * alpha, dimmed), 1.4f, true);
    }
    trace(mid0, amp, [&](std::size_t i) { return 0.85 * RingModulator::carrier(phase_[i] + offset, computed_.bias, rectify); });
    glowing(c, points, kTuned, 1.8f, 6.0f, alpha, dimmed);

    const float y1 = y0 + laneH, mid1 = y1 + laneH / 2.0f;
    trace(mid1, amp, [&](std::size_t i) { return result_[i] * gain_; });
    glowing(c, points, kOutput, 2.0f, 7.0f, alpha, dimmed);

    std::vector<std::pair<const std::string*, Color>> top = {{&labels.voice, kInput}, {&labels.carrier, kTuned}};
    if (right) top.push_back({&labels.right, Color{166, 240, 0, 115}});
    laneLabel(c, plot.x + 12.0f, y0 + 16.0f, top, dimmed);
    laneLabel(c, plot.x + 12.0f, y1 + 16.0f, {{&labels.result, kOutput}}, dimmed);
}

void RingScope::drawShape(Canvas& c, Rect plot, const RingModulatorParams& params, bool dimmed) {
    // Une période de la porteuse (biais, redressement) ; celle de droite en pointillés si l'écart stéréo la décale.
    const float mid = plot.y + plot.h * 0.56f, amp = plot.h * 0.3f;
    c.line({plot.x + 6.0f, mid + 0.5f}, {plot.x + plot.w - 6.0f, mid + 0.5f}, shade(kGrid, 1.0f, dimmed), 1.0f);
    const double quarter = 0.25 * std::clamp(params.spread, 0.0, 1.0), rectify = std::clamp(params.rectify, -1.0, 1.0);
    const auto one = [&](double offset, bool dashed) {
        std::vector<Point> points;
        const float span = std::max(1.0f, plot.w - 12.0f);
        for (float x = 0.0f; x <= span + 0.01f; x += 1.0f) {
            const double phase = static_cast<double>(x / span) + offset;
            points.push_back({plot.x + 6.0f + x, mid - static_cast<float>(RingModulator::carrier(phase, params.bias, rectify)) * amp});
        }
        if (dashed) c.polyline(points.data(), points.size(), shade(kTuned, 0.45f, dimmed), 1.6f, true);
        else glowing(c, points, kTuned, 1.6f, 5.0f, 1.0f, dimmed);
    };
    if (params.spread > 0.01) one(-quarter, true);
    one(quarter, false);
}

}  // namespace kbve::viz
