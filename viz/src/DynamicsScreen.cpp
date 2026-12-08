#include "kbve/viz/DynamicsScreen.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <string_view>

#include "ScreenStyle.h"
#include "kbve/DeEsser.h"
#include "kbve/Engine.h"
#include "kbve/Parameters.h"

namespace kbve::viz {

using namespace screen;

namespace {

constexpr float kNone = std::numeric_limits<float>::quiet_NaN();
constexpr double kGainSpanDb = 18.0;  // compresseur : gain appliqué de -18 à +18 dB
constexpr double kReducedDb = 1.0;    // de-esser : une baisse de plus d'1 dB compte comme réduite
constexpr long long kSpare = 64;      // tranches de l'anneau en plus des deux traversées de la bande

// Ce que montre l'écran, pour dire ce qu'un réglage touche (comme pour la hauteur).
enum Element : unsigned { kInputCurve = 1, kOutputCurve = 2, kThresholdLine = 4, kGainLane = 8 };

/// Ce que montre chaque réglage : ces éléments ressortent pendant son explication, les autres s'estompent.
unsigned litElements(const std::string& focus) {
    const std::string_view f = focus;
    const auto ends = [&](std::string_view tail) { return f.size() >= tail.size() && f.substr(f.size() - tail.size()) == tail; };
    if (ends(".enabled") || f == "deesser.frequency") return kInputCurve | kOutputCurve;
    if (f == "compressor.ratio") return kThresholdLine | kOutputCurve | kGainLane;
    if (ends(".threshold")) return kThresholdLine | kOutputCurve;
    return kOutputCurve | kGainLane;  // nivellement, attaque, retour, compensation, réduction max
}

/// Avancée d'une glissade (0..1) : départ vif, arrivée douce.
float ease(double t) {
    const double rest = 1.0 - std::clamp(t, 0.0, 1.0);
    return static_cast<float>(1.0 - rest * rest * rest);
}

double rmsDb(double squares, int count) {
    return 10.0 * std::log10(squares / static_cast<double>(std::max(1, count)) + 1e-20);
}

/// Écart entre passages forts et faibles : niveau dépassé 10 % du temps moins niveau dépassé 90 % du temps.
double gapDb(std::vector<double> levels) {
    if (levels.size() < 4) return 0.0;
    std::sort(levels.begin(), levels.end());
    const auto at = [&](double q) { return levels[static_cast<std::size_t>(q * static_cast<double>(levels.size() - 1))]; };
    return at(0.9) - at(0.1);
}

const char* prefixOf(DynamicsScreen::Kind kind) {
    return kind == DynamicsScreen::Kind::Compressor ? "compressor." : "deesser.";
}

bool ofModule(const Parameter& p, const char* prefix) {
    return std::strncmp(p.id, prefix, std::strlen(prefix)) == 0;
}

/// « −12 dB » : le moins typographique, une espace insécable avant l'unité.
std::string dbLabel(int db, const std::string& unit, bool sign) {
    std::string s = db < 0 ? "\xE2\x88\x92" : (sign && db > 0 ? "+" : "");
    return s + std::to_string(std::abs(db)) + "\xC2\xA0" + unit;
}

}  // namespace

void DynamicsScreen::prepare(double sampleRate) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    slice_ = std::max(1LL, std::llround(LiveBand::kSliceSeconds * sampleRate_));
    const long long sweep = std::max(2LL, std::llround(LiveBand::kSweepSeconds / LiveBand::kSliceSeconds));
    ring_.assign(static_cast<std::size_t>(2 * sweep + kSpare), Slot{});
    for (long long& d : done_) d = -1;
    generation_[0] = generation_[1] = ~std::uint64_t{0};
    processed_ = -1;
    bandHz_ = 0.0;
    voiced_ = false;
    glide_ = kGlideSeconds;
}

void DynamicsScreen::setKind(Kind kind) {
    if (kind == kind_ && !ring_.empty()) return;
    kind_ = kind;
    const char* id = kind == Kind::Compressor ? "compressor" : "deesser";
    for (int k = 0; k < Engine::kStages; ++k)
        if (std::strcmp(Engine::stageModule(k), id) == 0) stage_ = k;  // l'entrée du module : la sortie du précédent
    focus_.clear();
    focusAge_ = kExplainSeconds + kFadeSeconds;
    prepare(sampleRate_);
    // Réglages déjà reçus : les mêmes, comparés pour ce module (aucun geste). Sinon, les premiers reçus ne seront pas un
    // geste non plus.
    if (hasSettings_) setSettings(current_, initial_);
}

unsigned DynamicsScreen::stages() const noexcept {
    return ShadowChain::stageBit(inputStage()) | ShadowChain::stageBit(outputStage());
}

void DynamicsScreen::setSettings(const EngineParams& current, const EngineParams& initial) {
    const char* prefix = prefixOf(kind_);
    if (hasSettings_) {
        // Un seul réglage du module qui change : un geste, expliqué. Plusieurs à la fois : un preset qu'on charge.
        const Parameter* moved = nullptr;
        int count = 0;
        for (const Parameter& p : parameters())
            if (ofModule(p, prefix) && p.get(current) != p.get(current_)) {
                moved = &p;
                ++count;
            }
        if (count == 1) {
            focus_ = moved->id;
            focusAge_ = 0.0;
        } else if (count > 1) {
            focus_.clear();
            focusAge_ = kExplainSeconds + kFadeSeconds;
        }
    }
    current_ = current;
    initial_ = initial;
    hasSettings_ = true;
    differ_ = false;
    for (const Parameter& p : parameters())
        if (ofModule(p, prefix) && p.get(current) != p.get(initial)) differ_ = true;
    if (kind_ == Kind::Compressor) {  // la courbe de nivellement n'est pas un réglage de la table
        const CompressorParams &a = current.compressor, &b = initial.compressor;
        if (a.points != b.points) differ_ = true;
        for (int k = 0; k < std::min(a.points, CompressorParams::kMaxPoints) && !differ_; ++k) {
            const auto u = static_cast<std::size_t>(k);
            differ_ = a.levelDb[u] != b.levelDb[u] || a.gainDb[u] != b.gainDb[u];
        }
    }
}

const std::string& DynamicsScreen::focus() const noexcept {
    static const std::string none;
    return emphasis() > 0.0 ? focus_ : none;
}

double DynamicsScreen::emphasis() const noexcept {
    if (focus_.empty()) return 0.0;
    if (focusAge_ <= kExplainSeconds) return 1.0;
    return std::max(0.0, 1.0 - (focusAge_ - kExplainSeconds) / kFadeSeconds);
}

DynamicsScreen::Slot& DynamicsScreen::slot(long long number) noexcept {
    Slot& s = ring_[static_cast<std::size_t>(number % static_cast<long long>(ring_.size()))];
    if (s.number != number) {
        s = Slot{};
        s.number = number;
        for (float& f : s.envFrom) f = kNone;
        for (float& f : s.gainFrom) f = kNone;
    }
    return s;
}

const DynamicsScreen::Slot* DynamicsScreen::find(long long number) const noexcept {
    if (ring_.empty() || number < 0) return nullptr;
    const Slot& s = ring_[static_cast<std::size_t>(number % static_cast<long long>(ring_.size()))];
    return s.number == number ? &s : nullptr;
}

bool DynamicsScreen::levels(long long position, float& input, float& output) const noexcept {
    const Slot* s = position >= 0 ? find(position / slice_) : nullptr;
    if (s == nullptr || s->count[kIn] == 0 || s->count[kOut] == 0) return false;
    input = targetEnvelope(*s, kIn);
    output = targetEnvelope(*s, kOut);
    return true;
}

bool DynamicsScreen::voicedSlot(const Slot& s) const noexcept {
    const int k = kind_ == Kind::DeEsser ? kVoice : kIn;
    return s.count[k] > 0 && rmsDb(s.squares[k], s.count[k]) > ShadowChain::kVoiceDb;
}

float DynamicsScreen::targetEnvelope(const Slot& s, int curve) const noexcept {
    if (s.count[curve] == 0) return kNone;
    return static_cast<float>(std::max(kFloorDb, 20.0 * std::log10(static_cast<double>(s.peak[curve]) + 1e-12)));
}

float DynamicsScreen::targetGain(const Slot& s, int which) const noexcept {
    const int out = which == 0 ? kPreset : kOut;
    if (s.count[out] == 0 || s.count[kIn] == 0) return kNone;
    const double g = rmsDb(s.squares[out], s.count[out]) - rmsDb(s.squares[kIn], s.count[kIn]);
    return static_cast<float>(kind_ == Kind::DeEsser ? std::min(0.0, g) : g);  // le de-esser ne fait que baisser
}

float DynamicsScreen::envelope(const Slot& s, int curve) const noexcept {
    const float to = targetEnvelope(s, curve), from = s.envFrom[curve];
    if (std::isnan(to) || std::isnan(from) || glide_ >= kGlideSeconds) return to;
    return from + (to - from) * ease(glide_ / kGlideSeconds);
}

float DynamicsScreen::gain(const Slot& s, int which) const noexcept {
    const float to = targetGain(s, which), from = s.gainFrom[which];
    if (std::isnan(to) || std::isnan(from) || glide_ >= kGlideSeconds) return to;
    return from + (to - from) * ease(glide_ / kGlideSeconds);
}

void DynamicsScreen::startGlide() {
    // Les courbes partent de ce qui est montré (rien à faire glisser si rien n'est encore mesuré).
    bool shown = false;
    for (Slot& s : ring_) {
        if (s.number < 0) continue;
        for (int c = 0; c < 3; ++c) {
            s.envFrom[c] = envelope(s, c);
            shown = shown || !std::isnan(s.envFrom[c]);
        }
        for (int w = 0; w < 2; ++w) s.gainFrom[w] = gain(s, w);
    }
    if (shown) glide_ = 0.0;
}

void DynamicsScreen::restart(int k, const ShadowChain& chain) {
    for (Slot& s : ring_) {
        s.peak[k] = 0.0f;
        s.squares[k] = 0.0;
        s.count[k] = 0;
    }
    done_[k] = chain.oldest();
    band_[k].reset();
    if (kind_ == Kind::DeEsser && k != kVoice) DeEsser::designDetector(band_[k], sampleRate_, current_.deEsser.frequencyHz);
}

void DynamicsScreen::advance(int k, const ShadowChain& chain, long long end, long long minNumber) {
    const bool out = k == kPreset || k == kOut;
    const int stage = out ? outputStage() : inputStage();
    const ShadowChain::Which which = k == kPreset ? ShadowChain::Initial : ShadowChain::Current;
    const bool filtered = kind_ == Kind::DeEsser && k != kVoice;
    // Le signal de l'étage à l'indice i vient de la voix entrée à i - latence : c'est là qu'il s'écrit sur la bande.
    const long long latency = chain.stageLatency(stage), oldest = chain.oldest();
    constexpr long long kRun = 512;
    for (long long at = std::max(done_[k], oldest); at < end; at += kRun) {
        const long long stop = std::min(end, at + kRun);
        // Décalage entre la voix gardée et le flux : le même sur tout le paquet s'il l'est à ses deux bouts.
        const long long first = at - latency, last = stop - 1 - latency;
        const bool steady = first >= oldest && chain.streamIndex(first) - first == chain.streamIndex(last) - last;
        const long long offset = steady ? chain.streamIndex(first) - first : 0;
        for (long long i = at; i < stop; ++i) {
            float x = chain.at(which, stage, i);
            if (filtered) x = band_[k].process(x);  // le filtre voit tout le signal, dans l'ordre
            const long long source = i - latency;
            if (source < oldest) continue;
            const long long position = steady ? source + offset : chain.streamIndex(source);
            const long long number = position / slice_;
            if (number < minNumber) continue;
            Slot& s = slot(number);
            const float a = std::fabs(x);
            if (a > s.peak[k]) s.peak[k] = a;
            s.squares[k] += static_cast<double>(x) * x;
            ++s.count[k];
        }
    }
    done_[k] = std::max(done_[k], end);
}

void DynamicsScreen::measure(long long begin, long long end) {
    std::vector<double> levels[3];
    double gainSum = 0.0, lowest = 0.0;
    std::size_t talking = 0, reduced[2] = {0, 0};
    for (long long n = begin / slice_; n < (end + slice_ - 1) / slice_; ++n) {
        const Slot* s = find(n);
        if (s == nullptr || !voicedSlot(*s) || s->count[kIn] == 0 || s->count[kOut] == 0) continue;
        ++talking;
        const double in = rmsDb(s->squares[kIn], s->count[kIn]);
        const double out = rmsDb(s->squares[kOut], s->count[kOut]);
        levels[0].push_back(in);
        levels[2].push_back(out);
        if (s->count[kPreset] > 0) levels[1].push_back(rmsDb(s->squares[kPreset], s->count[kPreset]));
        gainSum += out - in;
        lowest = std::min(lowest, out - in);
        for (int w = 0; w < 2; ++w) {
            const float g = targetGain(*s, w);
            if (!std::isnan(g) && g < -kReducedDb) ++reduced[w];
        }
    }
    for (int k = 0; k < 3; ++k) gap_[k] = gapDb(levels[k]);
    meanGain_ = talking > 0 ? gainSum / static_cast<double>(talking) : 0.0;
    maxReduction_ = kind_ == Kind::DeEsser ? std::min(0.0, lowest) : lowest;
    for (int w = 0; w < 2; ++w) share_[w] = talking > 0 ? static_cast<double>(reduced[w]) / static_cast<double>(talking) : 0.0;
}

bool DynamicsScreen::update(const ShadowChain& chain, const LiveBand& band, double seconds, bool frozen) {
    const bool fading = !focus_.empty() && focusAge_ > kExplainSeconds && focusAge_ < kExplainSeconds + kFadeSeconds;
    bool redraw = glide_ < kGlideSeconds || fading;
    seconds = std::max(0.0, seconds);
    glide_ = frozen ? kGlideSeconds : std::min(kGlideSeconds, glide_ + seconds);
    focusAge_ = std::min(kExplainSeconds + kFadeSeconds, focusAge_ + seconds);
    if (ring_.empty()) return redraw;

    // Ce qui est à refaire : une voix recalculée par la chaîne d'ombre, une autre bande des sifflantes, une voix
    // perdue (chaîne vidée, ou restée trop longtemps sans être lue).
    const long long processed = chain.processed(), oldest = chain.oldest();
    const bool currentGeneration = chain.generation(ShadowChain::Current) != generation_[1];
    const bool initialGeneration = chain.generation(ShadowChain::Initial) != generation_[0];
    const bool otherBand = kind_ == Kind::DeEsser && current_.deEsser.frequencyHz != bandHz_;
    bool again[kSignals] = {};
    bool any = false;
    for (int k = 0; k < kSignals; ++k) {
        if (k == kVoice && kind_ == Kind::Compressor) continue;  // la voix entière est l'entrée du module
        again[k] = done_[k] < 0 || done_[k] < oldest || processed < processed_ || (k == kPreset ? initialGeneration : currentGeneration) ||
                   (otherBand && k != kVoice);
        any = any || again[k];
    }
    if (any) {
        startGlide();
        if (frozen) glide_ = kGlideSeconds;
        for (int k = 0; k < kSignals; ++k)
            if (again[k]) restart(k, chain);
        redraw = true;
    }
    generation_[0] = chain.generation(ShadowChain::Initial);
    generation_[1] = chain.generation(ShadowChain::Current);
    bandHz_ = current_.deEsser.frequencyHz;

    if (processed > 0) {
        // Seules les tranches que l'anneau peut garder : les plus récentes.
        const long long newest = chain.streamIndex(processed - 1) / slice_;
        const long long minNumber = newest - static_cast<long long>(ring_.size()) + kSpare;
        for (int k = 0; k < kSignals; ++k) {
            if (k == kVoice && kind_ == Kind::Compressor) continue;
            if (done_[k] < processed) {
                advance(k, chain, processed, minNumber);
                redraw = true;
            }
        }
    }
    processed_ = processed;

    const bool wasVoiced = voiced_;
    voiced_ = false;
    long long begin = 0, end = 0;
    if (band.shown(begin, end)) {
        for (long long n = begin / slice_; n < (end + slice_ - 1) / slice_ && !voiced_; ++n) {
            const Slot* s = find(n);
            voiced_ = s != nullptr && voicedSlot(*s);
        }
        measure(begin, end);
    }
    return redraw || voiced_ != wasVoiced;
}

void DynamicsScreen::draw(Canvas& c, Rect area, const LiveBand& band, const Labels& labels) const {
    const bool deEsser = kind_ == Kind::DeEsser;
    const bool dimmed = deEsser ? !current_.deEsserEnabled : !current_.compressorEnabled;

    // Le curseur de la bande, prolongé ici : le module écrit au même temps que le niveau.
    if (!band.frozen() && band.cursor() >= 0.0) {
        const float x = band.x(band.cursor(), area);
        c.line({x, area.y + 2.0f}, {x, area.y + area.h - 2.0f}, shade(kMark, 0.3f, false), 1.0f);
    }
    long long begin = 0, end = 0;
    if (!voiced_ || !band.shown(begin, end)) return;

    // Deux plans : le niveau (avant / après le module), et dessous, si la place le permet, le gain appliqué.
    const float top = area.y + 30.0f, bottom = area.y + area.h - 8.0f;  // le haut garde la place des noms des courbes
    if (bottom - top < 40.0f) return;
    const bool lane = bottom - top >= 140.0f;
    const float laneH = lane ? std::round(std::clamp(0.3f * (bottom - top), 40.0f, 80.0f)) : 0.0f;
    const float laneTop = bottom - laneH;
    const float envTop = top, envBottom = lane ? laneTop - 12.0f : bottom;
    const auto yEnv = [&](double db) {
        return envBottom - static_cast<float>((std::clamp(db, kFloorDb, 0.0) - kFloorDb) / -kFloorDb) * (envBottom - envTop);
    };
    double laneSpan = kGainSpanDb;  // de-esser : 12 dB, 24 si la réduction max le demande
    if (deEsser) laneSpan = std::max(current_.deEsser.rangeDb, initial_.deEsser.rangeDb) > 12.0 ? 24.0 : 12.0;
    const float laneMid = laneTop + 0.5f * laneH;
    const auto yGain = [&](double db) {
        if (deEsser) return laneTop + static_cast<float>(std::clamp(-db, 0.0, laneSpan) / laneSpan) * laneH;
        return laneMid - static_cast<float>(std::clamp(db, -laneSpan, laneSpan) / laneSpan) * 0.5f * laneH;
    };
    const float zeroGain = deEsser ? laneTop : laneMid;

    // Le réglage expliqué : ce qu'il touche ressort, le reste s'estompe.
    const std::string& focused = focus();
    const float emphasis = static_cast<float>(this->emphasis());
    const unsigned lit = litElements(focused);
    const auto weight = [&](unsigned element) {
        if (focused.empty()) return 1.0f;
        return (lit & element) != 0u ? 1.0f + 0.8f * emphasis : 1.0f - 0.65f * emphasis;
    };

    // Graduations des niveaux, toutes les 12 dB (24 si la place manque) ; noms à droite, détachés des courbes.
    std::vector<std::pair<float, std::string>> ticks;
    const int every = (envBottom - envTop) / 5.0f >= 18.0f ? 12 : 24;
    for (int db = -every; db > static_cast<int>(kFloorDb); db -= every) {
        const float y = std::round(yEnv(db)) + 0.5f;
        c.line({area.x, y}, {area.x + area.w, y}, shade(kGrid, 1.0f, dimmed), 1.0f);
        ticks.emplace_back(y, dbLabel(db, labels.db, false));
    }
    if (lane) {
        const float y = std::round(laneTop - 6.0f) + 0.5f;
        c.line({area.x, y}, {area.x + area.w, y}, shade(kLaneEdge, 1.0f, dimmed), 1.0f);
        const float zero = std::round(zeroGain) + 0.5f;
        c.line({area.x, zero}, {area.x + area.w, zero}, shade(kSeparator, 0.55f, dimmed), 1.0f);
        ticks.emplace_back(zero + (deEsser ? 7.0f : 0.0f), dbLabel(0, labels.db, false));
        for (const double db : deEsser ? std::vector<double>{-12.0, -24.0} : std::vector<double>{12.0, -12.0}) {
            if (std::fabs(db) > laneSpan) continue;
            const float y2 = std::round(yGain(db)) + 0.5f;
            c.line({area.x, y2}, {area.x + area.w, y2}, shade(kGrid, 1.0f, dimmed), 1.0f);
            ticks.emplace_back(y2 - (deEsser && std::fabs(db) == laneSpan ? 7.0f : 0.0f), dbLabel(static_cast<int>(db), labels.db, !deEsser));
        }
    }

    // Seuil : la compression classique quand elle agit (ou qu'on la règle), le seuil du de-esser ; celui du preset, s'il
    // diffère, en trace pâle.
    const bool classic = !deEsser && current_.compressor.ratio > 1.0;
    const bool thresholdFocus = (lit & kThresholdLine) != 0u && !focused.empty();
    const bool showThreshold = deEsser || classic || thresholdFocus;
    if (showThreshold) {
        const double db = deEsser ? current_.deEsser.thresholdDb : current_.compressor.thresholdDb;
        const double was = deEsser ? initial_.deEsser.thresholdDb : initial_.compressor.thresholdDb;
        const bool wasShown = deEsser || initial_.compressor.ratio > 1.0;
        if (wasShown && was != db) {
            const float y = std::round(yEnv(was)) + 0.5f;
            c.line({area.x, y}, {area.x + area.w, y}, shade(kTuned, 0.22f, dimmed), 1.0f, true);
        }
        const float y = std::round(yEnv(db)) + 0.5f;
        const float alpha = (classic || deEsser ? 0.6f : 0.35f) * weight(kThresholdLine);
        c.line({area.x, y}, {area.x + area.w, y}, shade(kTuned, std::min(1.0f, alpha), dimmed), 1.2f, true);
    }

    // Les courbes, par suites de tranches voisines : le preset (s'il diffère) dessous, l'entrée, la sortie.
    const float inputAlpha = std::min(1.0f, 0.85f * weight(kInputCurve));
    const float outputAlpha = std::min(1.0f, weight(kOutputCurve));
    const float gainAlpha = std::min(1.0f, weight(kGainLane));
    std::vector<Point> input, output, preset, gainNow, gainPreset;
    const auto flushEnvelope = [&] {
        if (differ_ && preset.size() >= 2) c.polyline(preset.data(), preset.size(), shade(kOutput, 0.5f, dimmed), 1.4f, true);
        if (input.size() >= 2) c.polyline(input.data(), input.size(), shade(kInput, inputAlpha, dimmed), 1.4f);
        glowing(c, output, kOutput, 1.8f, 6.0f, outputAlpha, dimmed);
        input.clear();
        output.clear();
        preset.clear();
    };
    const auto flushGain = [&] {
        if (gainNow.size() >= 2) {
            // La surface entre 0 et le gain : ce que le module retire (ou ajoute).
            std::vector<Point> area2(gainNow);
            area2.push_back({gainNow.back().x, zeroGain});
            area2.push_back({gainNow.front().x, zeroGain});
            c.fillPolygon(area2.data(), area2.size(), shade(kOutput, 0.12f * gainAlpha, dimmed));
        }
        if (differ_ && gainPreset.size() >= 2)
            c.polyline(gainPreset.data(), gainPreset.size(), shade(kOutput, std::min(0.5f, 0.5f * gainAlpha), dimmed), 1.4f, true);
        glowing(c, gainNow, kOutput, 1.6f, 5.0f, gainAlpha, dimmed);
        gainNow.clear();
        gainPreset.clear();
    };
    c.clip(area.x, envTop, area.w, envBottom - envTop + 1.0f);
    float lastX = -1e9f;
    for (long long n = begin / slice_; n < end / slice_; ++n) {
        const Slot* s = find(n);
        const float x = band.x(static_cast<double>(n * slice_ + slice_ / 2), area);
        if (s == nullptr || x < lastX) flushEnvelope();  // un trou, ou une traversée qui recommence à gauche
        lastX = x;
        if (s == nullptr) continue;
        const float in = envelope(*s, kIn), out = envelope(*s, kOut), was = envelope(*s, kPreset);
        // Rien à montrer : pas de mesure, ou un silence (tout au bas de l'échelle), qui ferait un trait sur le plancher.
        constexpr float kSilent = static_cast<float>(kFloorDb) + 0.5f;
        if (std::isnan(in) || std::isnan(out) || (in <= kSilent && out <= kSilent && (std::isnan(was) || was <= kSilent))) {
            flushEnvelope();
            continue;
        }
        input.push_back({x, yEnv(in)});
        output.push_back({x, yEnv(out)});
        if (!std::isnan(was)) preset.push_back({x, yEnv(was)});
    }
    flushEnvelope();
    c.resetClip();

    if (lane) {
        c.clip(area.x, laneTop - 1.0f, area.w, laneH + 2.0f);
        lastX = -1e9f;
        for (long long n = begin / slice_; n < end / slice_; ++n) {
            const Slot* s = find(n);
            const float x = band.x(static_cast<double>(n * slice_ + slice_ / 2), area);
            const bool talking = s != nullptr && voicedSlot(*s);  // le gain n'a de sens que là où la voix parle
            if (!talking || x < lastX) flushGain();
            lastX = x;
            if (!talking) continue;
            const float now = gain(*s, 1), was = gain(*s, 0);
            if (std::isnan(now)) {
                flushGain();
                continue;
            }
            gainNow.push_back({x, yGain(now)});
            if (!std::isnan(was)) gainPreset.push_back({x, yGain(was)});
        }
        flushGain();
        c.resetClip();
    }

    // Noms des graduations, à droite.
    for (const auto& [y, name] : ticks) {
        const float w = c.textWidth(name.c_str(), TextStyle::Tiny);
        const float x = area.x + area.w - 6.0f - w - 10.0f;
        roundedRect(c, x, y - 7.0f, w + 10.0f, 14.0f, 3.0f, shade(kPill, 1.0f, dimmed));
        c.text(x + 5.0f, y, name.c_str(), shade(kInput, 0.8f, dimmed), Align::Left, TextStyle::Tiny);
    }

    // Noms des courbes, à leur couleur, et celui de la voie du gain.
    std::vector<std::pair<const std::string*, Color>> parts{{&labels.input, kInput}, {&labels.current, kOutput}};
    if (differ_) parts.push_back({&labels.preset, Color{0xF0, 0xB4, 0x3C, 150}});
    if (showThreshold) parts.push_back({&labels.threshold, kTuned});
    laneLabel(c, area.x + 12.0f, area.y + 16.0f, parts, dimmed);
    if (lane) laneLabel(c, area.x + 12.0f, laneTop + 14.0f, {{&labels.gain, kInput}}, dimmed);
}

}  // namespace kbve::viz
