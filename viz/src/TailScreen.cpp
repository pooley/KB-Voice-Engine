#include "kbve/viz/TailScreen.h"

#include <algorithm>
#include <cmath>

#include "ScreenStyle.h"
#include "kbve/Delay.h"
#include "kbve/Modules.h"

namespace kbve::viz {

using namespace screen;

namespace {

constexpr double kMajorDb = 12.0;        // une ligne de l'échelle toutes les 12 dB
constexpr double kDelayFloorDb = -48.0;  // bas de l'échelle du son bref : écho (les répétitions plus faibles ne comptent plus)
constexpr double kReverbFloorDb = -60.0; // réverbération
constexpr double kMaxDelaySpan = 3.0;    // durée montrée après le son bref, au plus (écho)
constexpr float kCaption = 20.0f;        // place du nom de chaque plan, au-dessus de lui
constexpr float kInset = 10.0f;          // le son bref, à l'instant zéro, décollé du bord

// Ce qu'un réglage touche, pour le faire ressortir pendant son explication.
constexpr unsigned kResponse = 1u, kSlope = 2u, kTime = 4u, kVoice = 8u;

unsigned litElements(const std::string& focus) {
    if (focus == "delay.time") return kResponse | kTime;
    if (focus == "delay.feedback" || focus == "delay.tone") return kResponse | kSlope;
    if (focus == "delay.mix" || focus == "reverb.mix") return kResponse | kVoice;
    if (focus == "reverb.size" || focus == "reverb.decay" || focus == "reverb.tone") return kResponse | kSlope;
    if (focus == "reverb.predelay") return kResponse;
    return kResponse | kSlope | kTime | kVoice;  // le module allumé ou coupé, le ping-pong
}

bool isOn(TailScreen::Kind kind, const EngineParams& p) {
    return kind == TailScreen::Kind::Delay ? p.delayEnabled : p.reverbEnabled;
}

/// Une graduation de temps, dans l'unité de tout l'axe : « 250 ms » (`inSeconds` faux), « 0,25 s », « 1 s », « 1,5 s » ;
/// signée (« +0,5 s ») si `sign`.
std::string timeLabel(double seconds, const TailScreen::Labels& labels, bool sign, bool inSeconds) {
    const double v = std::fabs(seconds);
    if (v < 1e-9) return "0";
    std::string s = sign && seconds > 0.0 ? "+" : (seconds < 0.0 ? "\xE2\x88\x92" : "");
    if (!inSeconds) return s + std::to_string(static_cast<long>(std::lround(v * 1000.0))) + "\xC2\xA0" + labels.ms;
    const long hundredths = std::lround(v * 100.0);
    s += std::to_string(hundredths / 100);
    if (hundredths % 100 != 0) {
        s += labels.decimal;
        s += static_cast<char>('0' + hundredths % 100 / 10);
        if (hundredths % 10 != 0) s += static_cast<char>('0' + hundredths % 10);
    }
    return s + "\xC2\xA0" + labels.s;
}

/// Pas des repères de temps : au plus `most` repères sur `span`.
double tickFor(double span, double most) {
    for (const double candidate : {0.05, 0.1, 0.25, 0.5, 1.0, 2.0})
        if (span / candidate <= most) return candidate;
    return 5.0;
}

/// Niveau efficace (dB) de `n` échantillons.
float rmsDb(const float* x, std::size_t n) {
    double e = 0.0;
    for (std::size_t i = 0; i < n; ++i) e += static_cast<double>(x[i]) * x[i];
    return static_cast<float>(std::max(-120.0, 10.0 * std::log10(e / static_cast<double>(std::max<std::size_t>(1, n)) + 1e-20)));
}

/// L'échelle en dB d'un plan : une ligne toutes les 12 dB (0 dB marqué), noms à droite, posés plus tard (une ligne sur
/// deux si la place manque).
void levelGrid(Canvas& c, float left, float right, float top, float bottom, double floorDb, const std::string& unit, bool dimmed,
               std::vector<std::pair<float, std::string>>& ticks) {
    const auto lines = static_cast<int>(std::lround(-floorDb / kMajorDb));
    const int every = (bottom - top) / static_cast<float>(lines) >= 20.0f ? 1 : 2;
    for (int k = 0; k < lines; ++k) {
        const double db = -kMajorDb * k;
        const float y = std::round(bottom - static_cast<float>((db - floorDb) / -floorDb) * (bottom - top)) + 0.5f;
        c.line({left, y}, {right, y}, k == 0 ? shade(kSeparator, 0.55f, dimmed) : shade(kGrid, 1.0f, dimmed), 1.0f);
        if (k % every == 0) ticks.emplace_back(y, dbLabel(static_cast<int>(db), unit, false));
    }
    c.line({left, bottom + 0.5f}, {right, bottom + 0.5f}, shade(kLaneEdge, 1.0f, dimmed), 1.0f);
}

}  // namespace

void TailScreen::prepare(double sampleRate) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    stage_ = stageOf(module()) - 1;
    slice_ = std::max(1L, std::lround(kSliceSeconds * sampleRate_));
    slices_ = static_cast<std::size_t>(std::lround((kBeforeSeconds + kAfterSeconds) / kSliceSeconds));
    valid_ = 0;
    for (std::vector<float>& l : levels_) l.clear();
    cycle_.reset();
    voicedCache_.clear();
    for (int w = 0; w < 2; ++w) {
        taps_[w].clear();
        tapsFrom_[w].clear();
        decay_[w] = ReverbView::Decay{};
        decayFrom_[w].clear();
        dirty_[w] = true;
    }
    measured_ = false;
    sinceMeasure_ = 1e9;
    glide_ = kGlideSeconds;
    spanFrom_ = spanTo_ = 1.0;
    prepared_ = true;
}

void TailScreen::setKind(Kind kind) {
    if (kind == kind_ && prepared_) return;
    kind_ = kind;
    gesture_.setModule(module());
    differ_ = Gesture::differ(current_, initial_, module());
    prepare(sampleRate_);
}

unsigned TailScreen::stages() const noexcept {
    return ShadowChain::stageBit(stage_) | ShadowChain::stageBit(outputStage());
}

void TailScreen::setSettings(const EngineParams& current, const EngineParams& initial) {
    gesture_.setModule(module());  // sans effet si c'est déjà lui
    gesture_.observe(current);
    // Le son bref ne dépend que des réglages du module.
    if (Gesture::differ(current, current_, module())) dirty_[1] = true;
    if (Gesture::differ(initial, initial_, module())) dirty_[0] = true;
    current_ = current;
    initial_ = initial;
    differ_ = Gesture::differ(current, initial, module());
}

void TailScreen::measure(int which) {
    const EngineParams& p = which == 1 ? current_ : initial_;
    if (kind_ == Kind::Delay) taps_[which] = EchoView::measureTaps(p, sampleRate_);
    else decay_[which] = ReverbView::measureDecay(p, sampleRate_);
    dirty_[which] = false;
}

int TailScreen::repeats(int which) const noexcept {
    int n = 0;
    for (const EchoView::Tap& tap : taps_[which]) n += tap.db >= EchoView::kAudibleDb ? 1 : 0;
    return n;
}

double TailScreen::decayDb(int which, double seconds) const noexcept {
    const std::vector<double>& curve = decay_[which].curve;
    const auto k = static_cast<std::size_t>(std::max(0.0, seconds / ReverbView::kSlice));
    return k < curve.size() ? curve[k] : ReverbView::kMissingDb;
}

double TailScreen::spanFor() const {
    if (kind_ == Kind::Reverb) {
        const double end = std::max(differ_ ? decay_[0].end : 0.0, decay_[1].end);
        return std::clamp(end * 1.05, 0.5, ReverbView::kSeconds);
    }
    // Écho : jusqu'à la dernière répétition visible, au moins trois répétitions et demie, au plus 3 s.
    double span = 0.4;
    for (int w = differ_ ? 0 : 1; w < 2; ++w) {
        const EngineParams& p = w == 1 ? current_ : initial_;
        const double period = Delay::periodSeconds(p.delay);
        double last = period;
        for (const EchoView::Tap& tap : taps_[w])
            if (tap.db >= kDelayFloorDb) last = tap.seconds;
        span = std::max({span, last + 0.5 * period, 3.5 * period});
    }
    return std::min(span, kMaxDelaySpan);
}

double TailScreen::shownSpan() const noexcept {
    if (glide_ >= kGlideSeconds) return spanTo_;
    return spanFrom_ + (spanTo_ - spanFrom_) * static_cast<double>(ease(glide_ / kGlideSeconds));
}

std::vector<EchoView::Tap> TailScreen::shownTaps(int which) const {
    // Même nombre de répétitions : elles glissent vers leur nouvelle place ; sinon, elles y sont d'emblée.
    std::vector<EchoView::Tap> shown = taps_[which];
    if (glide_ >= kGlideSeconds || tapsFrom_[which].size() != shown.size()) return shown;
    const double e = static_cast<double>(ease(glide_ / kGlideSeconds));
    for (std::size_t k = 0; k < shown.size(); ++k) {
        shown[k].seconds = tapsFrom_[which][k].seconds + (shown[k].seconds - tapsFrom_[which][k].seconds) * e;
        shown[k].db = tapsFrom_[which][k].db + (shown[k].db - tapsFrom_[which][k].db) * e;
    }
    return shown;
}

double TailScreen::shownDecayDb(int which, std::size_t slice) const noexcept {
    const std::vector<double>& curve = decay_[which].curve;
    if (slice >= curve.size()) return ReverbView::kMissingDb;
    const double to = curve[slice];
    const std::vector<double>& from = decayFrom_[which];
    if (glide_ >= kGlideSeconds || slice >= from.size()) return to;
    // Une tranche qui apparaît ou disparaît (pré-délai, fin de la courbe) ne glisse pas depuis « rien ».
    if (to <= ReverbView::kMissingDb + 1.0 || from[slice] <= ReverbView::kMissingDb + 1.0) return to;
    return from[slice] + (to - from[slice]) * static_cast<double>(ease(glide_ / kGlideSeconds));
}

long long TailScreen::moduleDelay(const ShadowChain& chain) const noexcept {
    return chain.stageLatency(outputStage()) - chain.stageLatency(stage_);
}

long long TailScreen::stream(const ShadowChain& chain, long long at) const noexcept {
    // Le signal de l'étage est en retard de sa latence sur l'entrée de la chaîne : c'est à cette place, dans le flux,
    // que la bande l'a écrit (et qu'un silence écarté le coupe).
    return chain.streamIndex(std::max(0LL, at - chain.stageLatency(stage_)));
}

long long TailScreen::pick(const ShadowChain& chain, const LiveBand& band) {
    // Les tranches de la voix reçue (l'entrée de la chaîne : c'est elle qui se tait, et non ce que les modules d'avant
    // y ajoutent, comme les répétitions de l'écho avant la réverbération), sur les dernières secondes gardées (grille
    // fixe : la même fin de phrase tombe toujours au même endroit). Une fin de phrase : une tranche voisée suivie d'au
    // moins kQuietSeconds sans voix avant que la voix reprenne, ou d'une seconde entière, ou d'un silence que la chaîne
    // n'a pas gardé. On garde celle que suit le plus long silence (la queue la plus visible), la plus récente à
    // égalité, parmi celles que montre la bande. L'extrait est lu à l'entrée du module, en retard de `latency`.
    long long shownBegin = 0, shownEnd = 0;
    if (!band.shown(shownBegin, shownEnd)) return -1;
    const long long n = slice_;
    const long long latency = chain.stageLatency(stage_);
    const long long processed = chain.processed() - latency - std::max(0LL, moduleDelay(chain));  // à l'entrée
    const long long reach = std::llround((kSearchSeconds + kBeforeSeconds + kAfterSeconds) * sampleRate_);
    const long long first = (std::max(chain.oldest(), processed - reach) + n - 1) / n;  // numéros de tranches
    const long long last = processed / n;
    if (last - first < 2) return -1;

    // Le voisement des tranches de la voix reçue ne change pas : gardé d'une recherche à l'autre.
    const long long cached = cacheFirst_ + static_cast<long long>(voicedCache_.size());
    if (first < cacheFirst_ || first > cached || last < cached) {  // la chaîne a été vidée
        voicedCache_.clear();
        cacheFirst_ = first;
    }
    if (first > cacheFirst_) {
        voicedCache_.erase(voicedCache_.begin(), voicedCache_.begin() + (first - cacheFirst_));
        cacheFirst_ = first;
    }
    std::vector<float> samples(static_cast<std::size_t>(n));
    while (cacheFirst_ + static_cast<long long>(voicedCache_.size()) < last) {
        const long long at = (cacheFirst_ + static_cast<long long>(voicedCache_.size())) * n;
        chain.copy(ShadowChain::Current, 0, at, samples.size(), samples.data());
        voicedCache_.push_back(rmsDb(samples.data(), samples.size()) > ShadowChain::kVoiceDb ? 1 : 0);
    }
    const auto m = static_cast<std::size_t>(last - first);
    const auto voiced = [&](std::size_t k) { return voicedCache_[k] != 0; };
    // Contiguë à la précédente dans le flux : aucun silence écarté entre les deux.
    std::vector<char> joined(m, 1);
    for (std::size_t k = 1; k < m; ++k) {
        const long long at = (first + static_cast<long long>(k)) * n;
        joined[k] = chain.streamIndex(at + n - 1) - chain.streamIndex(at - n) == 2 * n - 1 ? 1 : 0;
    }

    const auto before = static_cast<std::size_t>(std::lround(kBeforeSeconds / kSliceSeconds));
    const auto after = static_cast<std::size_t>(std::lround(kAfterSeconds / kSliceSeconds));
    const auto quiet = static_cast<std::size_t>(std::lround(kQuietSeconds / kSliceSeconds));
    // La voix s'est tue et la chaîne n'en garde plus le silence : rien ne viendra après la dernière tranche traitée.
    const bool settled = chain.paused() && chain.processed() >= chain.received();
    long long best = -1;
    std::size_t bestQuiet = 0;
    for (std::size_t k = before; k < m; ++k) {
        if (!voiced(k - 1) || voiced(k) || !joined[k]) continue;
        // La voix avant la fin : contiguë sur tout l'avant de l'extrait, et assez longue.
        bool whole = true;
        std::size_t spoken = 0;
        for (std::size_t j = k - before + 1; j < k && whole; ++j) whole = joined[j] != 0;
        for (std::size_t j = k - before; j < k; ++j) spoken += voiced(j) ? 1u : 0u;
        if (!whole || spoken < 5) continue;
        // Le silence qui suit : jusqu'à la reprise de la voix, un silence écarté (le plus long), une seconde, ou la fin
        // de ce que la chaîne garde quand la voix s'est tue.
        std::size_t q = 1;
        bool complete = false;
        while (q < after) {
            if (k + q >= m) {  // pas encore entendu : la fin n'est sûre que si rien ne viendra plus
                complete = settled;
                break;
            }
            if (!joined[k + q]) {
                q = after;
                break;
            }
            if (voiced(k + q)) {
                complete = true;
                break;
            }
            ++q;
        }
        complete = complete || q >= after;
        if (!complete || q < quiet) continue;
        const long long end = (first + static_cast<long long>(k)) * n;
        const long long at = chain.streamIndex(end);
        if (at < shownBegin || at >= shownEnd) continue;
        if (q >= bestQuiet) {
            bestQuiet = q;
            best = end + latency - static_cast<long long>(before) * n;  // à l'entrée du module
        }
    }
    return best;
}

bool TailScreen::keptBy(const ShadowChain& chain, long long begin) const noexcept {
    // Au moins l'avant de l'extrait et une tranche après la fin de la voix.
    const auto before = std::lround(kBeforeSeconds / kSliceSeconds);
    return begin >= chain.oldest() && begin + (before + 1) * slice_ + std::max(0LL, moduleDelay(chain)) <= chain.processed();
}

void TailScreen::load(const ShadowChain& chain, long long begin) {
    // Les tranches lues : contiguës dans le flux (un silence écarté coupe l'extrait) et déjà traitées par la chaîne.
    const long long n = slice_, delay = moduleDelay(chain);
    const long long start = stream(chain, begin);
    std::vector<float> samples(static_cast<std::size_t>(n));
    for (std::vector<float>& l : levels_) l.assign(slices_, -120.0f);
    valid_ = 0;
    for (std::size_t k = 0; k < slices_; ++k) {
        const long long at = begin + static_cast<long long>(k) * n;
        if (at + n + std::max(0LL, delay) > chain.processed() || stream(chain, at + n - 1) - start != at + n - 1 - begin) break;
        chain.copy(ShadowChain::Current, stage_, at, samples.size(), samples.data());
        levels_[0][k] = rmsDb(samples.data(), samples.size());
        chain.copy(ShadowChain::Current, outputStage(), at + delay, samples.size(), samples.data());
        levels_[1][k] = rmsDb(samples.data(), samples.size());
        chain.copy(ShadowChain::Initial, outputStage(), at + delay, samples.size(), samples.data());
        levels_[2][k] = rmsDb(samples.data(), samples.size());
        valid_ = k + 1;
    }
}

bool TailScreen::extractSpan(const ShadowChain& chain, long long& begin, long long& end) const noexcept {
    const long long at = cycle_.begin();
    if (at < 0 || valid_ == 0) return false;
    begin = stream(chain, at);
    end = stream(chain, at + static_cast<long long>(valid_) * slice_);
    return true;
}

bool TailScreen::update(const ShadowChain& chain, const LiveBand& band, double seconds, bool frozen) {
    bool redraw = glide_ < kGlideSeconds;
    if (gesture_.advance(seconds)) redraw = true;  // l'explication s'efface
    seconds = std::max(0.0, seconds);
    glide_ = frozen ? kGlideSeconds : std::min(kGlideSeconds, glide_ + seconds);
    sinceMeasure_ += seconds;
    if (!prepared_) return redraw;

    // Le son bref : remesuré quand un réglage du module a changé, au plus huit fois par seconde (tout de suite la
    // première fois, et figé). Il glisse de ce qu'il montrait vers la nouvelle mesure, l'échelle des temps avec lui.
    if ((dirty_[0] || dirty_[1]) && (!measured_ || frozen || sinceMeasure_ >= kMeasureEverySeconds)) {
        const double span = shownSpan();
        for (int w = 0; w < 2; ++w) {
            tapsFrom_[w] = shownTaps(w);
            std::vector<double> shown(decay_[w].curve.size());
            for (std::size_t k = 0; k < shown.size(); ++k) shown[k] = shownDecayDb(w, k);
            decayFrom_[w] = std::move(shown);
        }
        for (int w = 0; w < 2; ++w)
            if (dirty_[w]) measure(w);
        spanTo_ = spanFor();
        if (!measured_ || frozen) {
            spanFrom_ = spanTo_;
            glide_ = kGlideSeconds;
        } else {
            spanFrom_ = span;
            glide_ = 0.0;
        }
        measured_ = true;
        sinceMeasure_ = 0.0;
        redraw = true;
    }

    // La fin de la dernière phrase. Étages pas encore calculés (l'écran vient de s'ouvrir) : ce qui est montré reste.
    if (!chain.filled(ShadowChain::Current) || !chain.filled(ShadowChain::Initial)) return redraw;
    if (cycle_.update(
            chain, seconds, frozen, [&](const ShadowChain& c) { return pick(c, band); },
            [&](const ShadowChain& c, long long at) { return keptBy(c, at); }, [&](const ShadowChain& c, long long at) { load(c, at); },
            [&] {
                for (std::vector<float>& l : levels_) l.clear();
                valid_ = 0;
            }))
        redraw = true;
    return redraw;
}

void TailScreen::draw(Canvas& c, Rect area, const Labels& labels) const {
    if (!measured_) return;
    // En haut, la place des noms des courbes ; en bas, celle des temps.
    const float top = area.y + 30.0f, bottom = area.y + area.h - 24.0f;
    if (bottom - top < 60.0f || area.w < 260.0f) return;
    // À gauche, le son bref ; à droite, la fin de la dernière phrase.
    const float inner = area.w - 28.0f - 28.0f;
    const float wide = std::round(0.54f * inner);
    const Rect impulse{area.x + 14.0f, top, wide, bottom - top};
    const Rect phrase{impulse.x + impulse.w + 28.0f, top, inner - wide, bottom - top};
    drawImpulse(c, impulse, labels);
    drawExtract(c, phrase, labels);

    const bool dimmed = !isOn(kind_, current_);
    std::vector<std::pair<const std::string*, Color>> parts;
    parts.push_back({&labels.input, kInput});
    parts.push_back({&labels.current, kOutput});
    if (differ_) parts.push_back({&labels.preset, Color{0xF0, 0xB4, 0x3C, 150}});
    laneLabel(c, area.x + 12.0f, area.y + 16.0f, parts, dimmed);
}

void TailScreen::drawImpulse(Canvas& c, Rect plot, const Labels& labels) const {
    const bool dimmed = !isOn(kind_, current_);
    const float left = plot.x, right = plot.x + plot.w, top = plot.y + kCaption, bottom = plot.y + plot.h;
    const double span = shownSpan();
    const double floorDb = kind_ == Kind::Delay ? kDelayFloorDb : kReverbFloorDb;
    const auto X = [&](double s) { return left + kInset + static_cast<float>(s / span) * (right - left - kInset); };
    const auto Y = [&](double db) {
        return bottom - static_cast<float>((std::clamp(db, floorDb, 0.0) - floorDb) / -floorDb) * (bottom - top);
    };

    // Le réglage expliqué : ce qu'il touche ressort, le reste s'estompe.
    const std::string& focused = focus();
    const float emphasis = static_cast<float>(this->emphasis());
    const unsigned lit = litElements(focused);
    const auto weight = [&](unsigned element) {
        if (focused.empty()) return 1.0f;
        return (lit & element) != 0u ? 1.0f + 0.8f * emphasis : 1.0f - 0.65f * emphasis;
    };

    std::vector<std::pair<float, std::string>> ticks;
    levelGrid(c, left, right, top, bottom, floorDb, labels.db, dimmed, ticks);
    // Les temps, dessous : en millisecondes sous une seconde, sinon en secondes.
    const double tick = tickFor(span, 4.0);
    for (int k = 1; k * tick <= span + 1e-9; ++k) {
        const double s = k * tick;
        const float x = std::round(X(s)) + 0.5f;
        c.line({x, bottom + 1.0f}, {x, bottom + 5.0f}, shade(kSeparator, 1.0f, dimmed), 1.0f);
        const std::string text = timeLabel(s, labels, false, span >= 1.0);
        if (x + 0.5f * c.textWidth(text.c_str(), TextStyle::Tiny) <= right)
            c.text(x, bottom + 14.0f, text.c_str(), shade(kInput, 0.7f, dimmed), Align::Center, TextStyle::Tiny);
    }

    c.clip(left, top - 4.0f, plot.w, bottom - top + 5.0f);
    // Le son bref, à l'instant zéro, à 0 dB.
    const float x0 = std::round(X(0.0)) + 0.5f;
    c.line({x0, bottom}, {x0, Y(0.0)}, shade(kInput, 0.85f, dimmed), 2.0f);
    c.dot({x0, Y(0.0)}, 3.0f, shade(kInput, 0.85f, dimmed));

    if (kind_ == Kind::Delay) {
        const std::vector<EchoView::Tap> now = shownTaps(1);
        // Preset : un repère à son niveau (visible même quand les temps coïncident).
        if (differ_)
            for (const EchoView::Tap& tap : shownTaps(0))
                if (tap.db >= floorDb && tap.seconds <= span)
                    c.line({X(tap.seconds) - 7.0f, Y(tap.db)}, {X(tap.seconds) + 7.0f, Y(tap.db)}, shade(kOutput, 0.55f, dimmed), 1.4f);
        // L'extinction, d'une tête à l'autre (vert, en pointillés), puis les répétitions.
        std::vector<Point> heads;
        for (const EchoView::Tap& tap : now)
            if (tap.db >= floorDb && tap.seconds <= span) heads.push_back({X(tap.seconds), Y(tap.db)});
        if (heads.size() >= 2) c.polyline(heads.data(), heads.size(), shade(kTuned, std::min(1.0f, 0.45f * weight(kSlope)), dimmed), 1.0f, true);
        for (const Point& head : heads) {
            glowing(c, {{head.x, bottom}, head}, kOutput, 2.0f, 5.0f, std::min(1.0f, weight(kResponse)), dimmed);
            c.dot(head, 3.0f, shade(kOutput, std::min(1.0f, weight(kResponse)), dimmed));
        }
        // Le temps entre deux répétitions : un repère vert sous la première.
        const double period = Delay::periodSeconds(current_.delay);
        if (period <= span) {
            const float x = std::round(X(period)) + 0.5f;
            const Point tip[3] = {{x - 4.5f, bottom}, {x, bottom - 6.0f}, {x + 4.5f, bottom}};
            c.fillPolygon(tip, 3, shade(kTuned, std::min(1.0f, 0.85f * weight(kTime)), dimmed));
        }
    } else {
        // L'extinction : la courbe du preset en pointillés, celle du réglage en cours dessus, un voile dessous. Lissée
        // sur 70 ms (l'énergie des tranches de 10 ms bat d'une tranche à l'autre ; on lit sa pente).
        const auto smoothed = [&](int which) {
            const std::size_t count = decay_[which].curve.size();
            std::vector<double> raw(count), out(count, ReverbView::kMissingDb);
            for (std::size_t k = 0; k < count; ++k) raw[k] = shownDecayDb(which, k);
            for (std::size_t k = 0; k < count; ++k) {
                if (raw[k] <= ReverbView::kMissingDb + 1.0) continue;
                double power = 0.0;
                int present = 0;
                for (std::size_t j = k >= 3 ? k - 3 : 0; j <= std::min(count - 1, k + 3); ++j)
                    if (raw[j] > ReverbView::kMissingDb + 1.0) {
                        power += std::pow(10.0, 0.1 * raw[j]);
                        ++present;
                    }
                out[k] = 10.0 * std::log10(power / present + 1e-30);
            }
            return out;
        };
        const std::vector<double> levels[2] = {differ_ ? smoothed(0) : std::vector<double>{}, smoothed(1)};
        const auto curve = [&](int which) {
            std::vector<Point> points;
            const std::size_t count = levels[which].size();
            for (std::size_t k = 0; k < count; ++k) {
                const double s = ReverbView::kSlice * (static_cast<double>(k) + 0.5);
                if (s > span) break;
                const double db = levels[which][k];
                if (db < floorDb) {  // pas encore commencée (pré-délai), ou éteinte : la courbe s'arrête là
                    if (!points.empty()) break;
                    continue;
                }
                points.push_back({X(s), Y(db)});
            }
            return points;
        };
        if (differ_) {
            const std::vector<Point> was = curve(0);
            if (was.size() >= 2) c.polyline(was.data(), was.size(), shade(kOutput, 0.5f, dimmed), 1.4f, true);
        }
        const std::vector<Point> now = curve(1);
        if (now.size() >= 2) {
            std::vector<Point> veil(now);
            veil.push_back({now.back().x, bottom});
            veil.push_back({now.front().x, bottom});
            c.fillPolygon(veil.data(), veil.size(), shade(kOutput, 0.10f * std::min(1.0f, weight(kResponse)), dimmed));
            glowing(c, now, kOutput, 2.0f, 6.0f, std::min(1.0f, weight(kResponse)), dimmed);
        }
        // La durée : la pente mesurée (60 dB en decaySeconds), tirée de son plus haut jusqu'au bas de l'échelle (vert,
        // en pointillés) ; la durée elle-même est écrite dans l'en-tête.
        const std::vector<double>& now1 = levels[1];
        const double seconds = decay_[1].seconds;
        if (seconds > 0.0 && !now1.empty() && glide_ >= kGlideSeconds) {
            const auto peak = static_cast<std::size_t>(std::max_element(now1.begin(), now1.end()) - now1.begin());
            const double t = ReverbView::kSlice * (static_cast<double>(peak) + 0.5), db = now1[peak];
            const double slope = 60.0 / seconds;  // dB par seconde
            const double reach = std::max(0.0, (db - floorDb) / slope);
            const float alpha = std::min(1.0f, 0.75f * weight(kSlope));
            c.line({X(t), Y(db)}, {X(t + reach), Y(db - slope * reach)}, shade(kTuned, alpha, dimmed), 1.2f, true);
        }
    }
    c.resetClip();

    for (const auto& [y, name] : ticks) tickLabel(c, right - 6.0f, y, name, true, dimmed);
    tickLabel(c, left, plot.y + 8.0f, labels.impulse, false, dimmed);
}

void TailScreen::drawExtract(Canvas& c, Rect plot, const Labels& labels) const {
    const bool dimmed = !isOn(kind_, current_);
    const float left = plot.x, right = plot.x + plot.w, top = plot.y + kCaption, bottom = plot.y + plot.h;
    const double length = kBeforeSeconds + kAfterSeconds;
    const auto X = [&](double t) { return left + static_cast<float>((t + kBeforeSeconds) / length) * plot.w; };
    const auto Y = [&](double db) {
        return bottom - static_cast<float>((std::clamp(db, kFloorDb, 0.0) - kFloorDb) / -kFloorDb) * (bottom - top);
    };
    const std::string& focused = focus();
    const float emphasis = static_cast<float>(this->emphasis());
    const unsigned lit = litElements(focused);
    const auto weight = [&](unsigned element) {
        if (focused.empty()) return 1.0f;
        return (lit & element) != 0u ? 1.0f + 0.8f * emphasis : 1.0f - 0.65f * emphasis;
    };

    std::vector<std::pair<float, std::string>> ticks;
    levelGrid(c, left, right, top, bottom, kFloorDb, labels.db, dimmed, ticks);
    // La fin de la voix (0), puis les temps après elle.
    const float end = std::round(X(0.0)) + 0.5f;
    c.line({end, top}, {end, bottom}, shade(kSeparator, 0.8f, dimmed), 1.0f, true);
    for (const double t : {0.0, 0.5, 1.0}) {
        const float x = std::round(X(t)) + 0.5f;
        c.line({x, bottom + 1.0f}, {x, bottom + 5.0f}, shade(kSeparator, 1.0f, dimmed), 1.0f);
        const std::string text = timeLabel(t, labels, true, true);
        const float w = c.textWidth(text.c_str(), TextStyle::Tiny);
        c.text(std::min(x, right - 0.5f * w), bottom + 14.0f, text.c_str(), shade(kInput, 0.7f, dimmed), Align::Center, TextStyle::Tiny);
    }
    // Écho : là où retombent les répétitions de la fin de la voix (vert, en haut).
    if (kind_ == Kind::Delay && current_.delayEnabled) {
        const double period = Delay::periodSeconds(current_.delay);
        const float alpha = std::min(1.0f, 0.8f * weight(kTime));
        for (int k = 1; k * period <= kAfterSeconds; ++k) {
            const float x = std::round(X(k * period)) + 0.5f;
            c.line({x, top}, {x, top + 8.0f}, shade(kTuned, k == 1 ? alpha : 0.6f * alpha, dimmed), k == 1 ? 2.0f : 1.5f);
        }
    }

    if (!hasExtract() || valid_ < 2) {
        c.text(0.5f * (left + right), 0.5f * (top + bottom), labels.waiting.c_str(), shade(kInput, 0.7f, dimmed), Align::Center,
               TextStyle::Small);
    } else {
        const float alpha = static_cast<float>(opacity());
        const auto trace = [&](int curve) {
            std::vector<Point> points;
            for (std::size_t k = 0; k < valid_; ++k) {
                const double t = kSliceSeconds * (static_cast<double>(k) + 0.5) - kBeforeSeconds;
                points.push_back({X(t), Y(levels_[curve][k])});
            }
            return points;
        };
        c.clip(left, top - 2.0f, plot.w, bottom - top + 3.0f);
        // La voix qui entre, en silhouette ; ce qui sort, avec le preset (s'il diffère) en pointillés.
        const std::vector<Point> in = trace(0);
        std::vector<Point> shape(in);
        shape.push_back({in.back().x, bottom});
        shape.push_back({in.front().x, bottom});
        c.fillPolygon(shape.data(), shape.size(), shade(kInput, 0.16f * alpha, dimmed));
        c.polyline(in.data(), in.size(), shade(kInput, 0.45f * alpha, dimmed), 1.0f);
        if (differ_) {
            const std::vector<Point> preset = trace(2);
            c.polyline(preset.data(), preset.size(), shade(kOutput, 0.5f * alpha, dimmed), 1.4f, true);
        }
        glowing(c, trace(1), kOutput, 2.0f, 6.0f, std::min(1.0f, weight(kVoice)) * alpha, dimmed);
        c.resetClip();
    }

    for (const auto& [y, name] : ticks) tickLabel(c, right - 6.0f, y, name, true, dimmed);
    tickLabel(c, left, plot.y + 8.0f, labels.phrase, false, dimmed);
}

}  // namespace kbve::viz
