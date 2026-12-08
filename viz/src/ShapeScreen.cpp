#include "kbve/viz/ShapeScreen.h"

#include <algorithm>
#include <cmath>

#include "ScreenStyle.h"
#include "kbve/Bitcrusher.h"
#include "kbve/Modules.h"
#include "kbve/Saturator.h"

namespace kbve::viz {

using namespace screen;

namespace {

constexpr std::size_t kBins = 48;           // répartition des valeurs de la voix
constexpr long long kLevelBlock = 1024;     // la voix est triée par blocs : ceux où elle parle comptent
constexpr double kKneeDeviation = 0.9;      // la courbe s'écarte de 10 % de sa pente au repos : elle commence à arrondir
constexpr std::size_t kGridPoints = 2001;   // courbe gardée pour sa glissade : [-2, 2], tous les 0,002
constexpr double kGridHalf = 2.0;
constexpr double kSearchSeconds = 1.0;      // l'extrait est pris dans la dernière seconde de voix
constexpr long long kSearchStep = 256;      // débuts essayés, tous les 256 échantillons
constexpr double kMarginSeconds = 0.0125;   // un passage par zéro montant est cherché sur 12,5 ms (une période à 80 Hz)
constexpr std::size_t kSmoothSteps = 400;   // au-delà, l'escalier se dessine comme une courbe
constexpr float kVoiceShare = 0.85f;        // l'extrait monte à 85 % de la demi-hauteur

// Ce qu'un réglage touche, pour le faire ressortir pendant son explication.
constexpr unsigned kCurve = 1u, kKnee = 2u, kVoice = 4u, kLevels = 8u;

unsigned litElements(const std::string& focus) {
    if (focus == "saturator.drive" || focus == "saturator.asymmetry") return kCurve | kKnee | kVoice;
    if (focus == "saturator.mix" || focus == "saturator.outputDb") return kCurve | kVoice;
    if (focus == "bitcrusher.bits") return kCurve | kLevels | kVoice;
    if (focus == "bitcrusher.rate") return kVoice;  // le maintien ne change pas la courbe : il allonge les marches
    if (focus == "bitcrusher.mix") return kCurve | kVoice;
    return kCurve | kKnee | kVoice | kLevels;  // le module allumé ou coupé
}

bool isOn(ShapeScreen::Kind kind, const EngineParams& p) {
    return kind == ShapeScreen::Kind::Saturator ? p.saturatorEnabled : p.bitcrusherEnabled;
}

double toDb(double power) {
    return 10.0 * std::log10(power + 1e-20);
}

/// « −0,5 », « +1,2 », « 0 » : une valeur de l'axe (la pleine échelle vaut 1).
std::string amplitude(double v, char decimal) {
    const long tenths = std::lround(std::fabs(v) * 10.0);
    if (tenths == 0) return "0";
    std::string s = v < 0.0 ? "\xE2\x88\x92" : "+";
    s += std::to_string(tenths / 10);
    if (tenths % 10 != 0) {
        s += decimal;
        s += std::to_string(tenths % 10);
    }
    return s;
}

}  // namespace

double ShapeScreen::shape(Kind kind, const EngineParams& params, double x) noexcept {
    if (!isOn(kind, params)) return x;
    if (kind == Kind::Saturator) return Saturator::transfer(params.saturator, x);  // la courbe même du module
    const BitcrusherParams& b = params.bitcrusher;
    const double step = Bitcrusher::quantizationStep(b.bits);
    const double mix = std::clamp(b.mix, 0.0, 1.0);
    return (1.0 - mix) * x + mix * std::round(x / step) * step;  // l'arrondi du module, au maintien près
}

void ShapeScreen::prepare(double sampleRate) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    stage_ = stageOf(module()) - 1;
    const double seconds = kind_ == Kind::Saturator ? 0.020 : 0.005;
    window_ = static_cast<std::size_t>(std::max(16L, std::lround(seconds * sampleRate_)));
    anchor_ = kind_ == Kind::Saturator ? window_ / 10 : window_ / 2;
    margin_ = static_cast<std::size_t>(std::max(16L, std::lround(kMarginSeconds * sampleRate_)));
    voiced_.clear();
    histogram_.clear();
    range_ = rangeFrom_ = 1.0;
    rangeGlide_ = kLevelsEverySeconds;
    peak_ = share_ = lowest_ = highest_ = 0.0;
    hasLevels_ = shareDirty_ = false;
    shownBegin_ = shownEnd_ = levelsAt_ = -1;
    levelsGeneration_ = ~std::uint64_t{0};
    sinceLevels_ = 1e9;
    from_.clear();
    glide_ = kGlideSeconds;
    forgetExtract();
    triedAt_ = -1;
    lastProcessed_ = -1;
    prepared_ = true;
}

void ShapeScreen::forgetExtract() {
    begin_ = pending_ = -1;
    for (std::vector<float>& e : extract_) e.clear();
    show_ = Stage::Empty;
    fade_ = shownFor_ = 0.0;
    stale_ = false;
    generation_[0] = generation_[1] = ~std::uint64_t{0};
}

void ShapeScreen::setKind(Kind kind) {
    if (kind == kind_ && prepared_) return;
    kind_ = kind;
    gesture_.setModule(module());
    differ_ = Gesture::differ(current_, initial_, module());
    prepare(sampleRate_);
}

unsigned ShapeScreen::stages() const noexcept {
    return ShadowChain::stageBit(stage_) | ShadowChain::stageBit(outputStage());
}

void ShapeScreen::setSettings(const EngineParams& current, const EngineParams& initial) {
    gesture_.setModule(module());  // sans effet si c'est déjà lui
    gesture_.observe(current);
    const bool changed = Gesture::differ(current, current_, module());
    // La courbe de la saturation glisse de ce qu'elle montrait vers sa nouvelle forme (l'escalier du bitcrusher, net,
    // change d'un coup).
    if (changed && hasSettings_ && kind_ == Kind::Saturator) {
        std::vector<double> shown(kGridPoints);
        for (std::size_t g = 0; g < kGridPoints; ++g)
            shown[g] = shownShape(-kGridHalf + 2.0 * kGridHalf * static_cast<double>(g) / static_cast<double>(kGridPoints - 1));
        from_ = std::move(shown);
        glide_ = 0.0;
    }
    if (changed) shareDirty_ = true;
    current_ = current;
    initial_ = initial;
    differ_ = Gesture::differ(current, initial, module());
    hasSettings_ = true;
}

double ShapeScreen::shownShape(double x) const noexcept {
    const double to = shape(kind_, current_, x);
    if (glide_ >= kGlideSeconds || from_.size() != kGridPoints) return to;
    const double u = std::clamp((x + kGridHalf) / (2.0 * kGridHalf), 0.0, 1.0) * static_cast<double>(kGridPoints - 1);
    const auto k = std::min(static_cast<std::size_t>(u), kGridPoints - 2);
    const double t = u - static_cast<double>(k);
    const double from = from_[k] * (1.0 - t) + from_[k + 1] * t;
    return from + (to - from) * static_cast<double>(ease(glide_ / kGlideSeconds));
}

double ShapeScreen::shownRange() const noexcept {
    if (rangeGlide_ >= kLevelsEverySeconds) return range_;
    return rangeFrom_ + (range_ - rangeFrom_) * static_cast<double>(ease(rangeGlide_ / kLevelsEverySeconds));
}

double ShapeScreen::knee(int side) const noexcept {
    // Mesuré sur la courbe elle-même (intensité, asymétrie et dosage compris) : rapport entre la courbe et sa pente au
    // repos, cherché par dichotomie jusqu'à ce qu'il tombe à 90 %.
    if (kind_ != Kind::Saturator || !current_.saturatorEnabled) return kNoKnee;
    const double h = 1e-6;
    const double slope = (shape(kind_, current_, h) - shape(kind_, current_, -h)) / (2.0 * h);
    if (slope <= 0.0) return kNoKnee;
    const double sign = side < 0 ? -1.0 : 1.0;
    const auto ratio = [&](double x) { return shape(kind_, current_, sign * x) / (slope * sign * x); };
    double lo = 1e-4, hi = 4.0;
    if (ratio(hi) > kKneeDeviation) return kNoKnee;
    for (int k = 0; k < 50; ++k) {
        const double mid = 0.5 * (lo + hi);
        (ratio(mid) > kKneeDeviation ? lo : hi) = mid;
    }
    return hi;
}

double ShapeScreen::voiceLevels() const noexcept {
    if (kind_ != Kind::Bitcrusher || !hasLevels_ || !current_.bitcrusherEnabled) return 0.0;
    const double step = Bitcrusher::quantizationStep(current_.bitcrusher.bits);
    return std::round(highest_ / step) - std::round(lowest_ / step) + 1.0;
}

void ShapeScreen::measureShare() {
    shareDirty_ = false;
    if (kind_ != Kind::Saturator || voiced_.empty()) {
        share_ = 0.0;
        return;
    }
    const double high = knee(1), low = knee(-1);
    std::size_t beyond = 0;
    for (const float v : voiced_) beyond += v > high || v < -low ? 1u : 0u;
    share_ = static_cast<double>(beyond) / static_cast<double>(voiced_.size());
}

bool ShapeScreen::measureLevels(const ShadowChain& chain, long long begin, long long end, bool frozen) {
    // Les blocs où la voix parle, parmi ceux du passage montré. Le bloc j couvre les indices gardés [j·n, (j+1)·n) de
    // l'étage ; son signal vient de l'entrée du moteur, en retard de la latence des modules d'avant : c'est à cette
    // place, dans le flux, que la bande l'a écrit.
    const long long n = kLevelBlock;
    const long long latency = chain.stageLatency(stage_);
    std::vector<float> block(static_cast<std::size_t>(n));
    voiced_.clear();
    for (long long j = (chain.oldest() + n - 1) / n; (j + 1) * n <= chain.processed(); ++j) {
        const long long center = chain.streamIndex(std::max(0LL, j * n + n / 2 - latency));
        if (center < begin || center >= end) continue;
        chain.copy(ShadowChain::Current, stage_, j * n, block.size(), block.data());
        double energy = 0.0;
        for (const float v : block) energy += static_cast<double>(v) * v;
        if (toDb(energy / static_cast<double>(n)) > ShadowChain::kVoiceDb) voiced_.insert(voiced_.end(), block.begin(), block.end());
    }
    if (voiced_.empty()) {
        const bool had = hasLevels_;
        hasLevels_ = false;
        share_ = 0.0;
        return had;
    }
    double lowest = 0.0, highest = 0.0;
    for (const float v : voiced_) {
        lowest = std::min(lowest, static_cast<double>(v));
        highest = std::max(highest, static_cast<double>(v));
    }
    const double peak = std::max(-lowest, highest);
    const double range = std::clamp(std::ceil(peak * 10.0) / 10.0, 0.1, 2.0);
    if (range != range_) {
        // L'étendue glisse de ce qu'elle montrait vers la nouvelle (d'un coup la première fois, et figé).
        rangeFrom_ = hasLevels_ && !frozen ? shownRange() : range;
        rangeGlide_ = hasLevels_ && !frozen ? 0.0 : kLevelsEverySeconds;
        range_ = range;
    }
    std::vector<double> histogram(kBins, 0.0);
    for (const float v : voiced_) {
        const auto bin = static_cast<std::size_t>(std::clamp((v + range_) / (2.0 * range_), 0.0, 0.999999) * static_cast<double>(kBins));
        histogram[bin] += 1.0;
    }
    const bool changed = !hasLevels_ || histogram != histogram_ || peak != peak_;
    histogram_ = std::move(histogram);
    peak_ = peak;
    lowest_ = lowest;
    highest_ = highest;
    hasLevels_ = true;
    measureShare();
    return changed;
}

long long ShapeScreen::pick(const ShadowChain& chain) const {
    // Le passage le plus fort de la dernière seconde de voix, à l'entrée du module, puis calé sur un passage par zéro
    // montant (à 10 % du bord gauche pour la saturation, au milieu pour le bitcrusher).
    if (chain.lastVoiced() < 0) return -1;
    const long long delay = chain.stageLatency(outputStage()) - chain.stageLatency(stage_);
    const long long end = std::min(chain.processed() - std::max(0LL, delay), chain.lastVoiced() + chain.stageLatency(stage_));
    const auto need = static_cast<long long>(window_ + margin_);
    const long long lo = std::max(chain.oldest(), end - std::llround(kSearchSeconds * sampleRate_) - need);
    if (end - lo < need) return -1;
    std::vector<float> voice(static_cast<std::size_t>(end - lo));
    chain.copy(ShadowChain::Current, stage_, lo, voice.size(), voice.data());
    std::vector<double> sums(voice.size() + 1, 0.0);
    for (std::size_t i = 0; i < voice.size(); ++i) sums[i + 1] = sums[i] + static_cast<double>(voice[i]) * voice[i];
    const auto energy = [&](long long start) {
        const auto from = static_cast<std::size_t>(start - lo);
        return sums[from + static_cast<std::size_t>(need)] - sums[from];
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
    if (toDb(bestEnergy / static_cast<double>(need)) <= ShadowChain::kVoiceDb) return -1;
    const auto at = [&](long long i) { return voice[static_cast<std::size_t>(i - lo)]; };
    const auto anchor = static_cast<long long>(anchor_);
    for (long long z = best + anchor + 1; z < best + anchor + static_cast<long long>(margin_); ++z)
        if (at(z - 1) < 0.0f && at(z) >= 0.0f) return z - anchor;
    return best;
}

bool ShapeScreen::keptBy(const ShadowChain& chain, long long begin) const noexcept {
    const long long delay = chain.stageLatency(outputStage()) - chain.stageLatency(stage_);
    return begin >= chain.oldest() && begin + std::min(0LL, delay) >= chain.oldest() &&
           begin + std::max(0LL, delay) + static_cast<long long>(window_) <= chain.processed();
}

void ShapeScreen::load(const ShadowChain& chain, long long begin) {
    // L'entrée du module, et sa sortie au même moment de la voix : l'étage de sortie est en retard de la latence du
    // module.
    const long long delay = chain.stageLatency(outputStage()) - chain.stageLatency(stage_);
    for (std::vector<float>& e : extract_) e.resize(window_);
    chain.copy(ShadowChain::Current, stage_, begin, window_, extract_[0].data());
    chain.copy(ShadowChain::Current, outputStage(), begin + delay, window_, extract_[1].data());
    chain.copy(ShadowChain::Initial, outputStage(), begin + delay, window_, extract_[2].data());
    begin_ = begin;
    stale_ = false;
    generation_[0] = chain.generation(ShadowChain::Initial);
    generation_[1] = chain.generation(ShadowChain::Current);
}

bool ShapeScreen::extractSpan(const ShadowChain& chain, long long& begin, long long& end) const noexcept {
    if (begin_ < 0) return false;
    const long long latency = chain.stageLatency(stage_);
    begin = chain.streamIndex(std::max(0LL, begin_ - latency));
    end = chain.streamIndex(std::max(0LL, begin_ + static_cast<long long>(window_) - latency));
    return true;
}

bool ShapeScreen::update(const ShadowChain& chain, const LiveBand& band, double seconds, bool frozen) {
    bool redraw = glide_ < kGlideSeconds || rangeGlide_ < kLevelsEverySeconds;
    if (gesture_.advance(seconds)) redraw = true;  // l'explication s'efface
    seconds = std::max(0.0, seconds);
    glide_ = frozen ? kGlideSeconds : std::min(kGlideSeconds, glide_ + seconds);
    rangeGlide_ = frozen ? kLevelsEverySeconds : std::min(kLevelsEverySeconds, rangeGlide_ + seconds);
    sinceLevels_ += seconds;
    if (!prepared_) return redraw;
    if (shareDirty_ && hasLevels_) {
        measureShare();
        redraw = true;
    }
    // Étages pas encore calculés (l'écran vient de s'ouvrir) : ce qui est montré reste.
    if (!chain.filled(ShadowChain::Current) || !chain.filled(ShadowChain::Initial)) return redraw;
    const long long processed = chain.processed();
    if (processed < lastProcessed_) {  // la chaîne a été vidée
        if (show_ != Stage::Empty) redraw = true;
        forgetExtract();
        triedAt_ = -1;
    }
    lastProcessed_ = processed;

    // La voix qui entre, sur le passage que montre la bande : au plus quatre fois par seconde (tout de suite figé).
    long long shownBegin = 0, shownEnd = 0;
    if (band.shown(shownBegin, shownEnd)) {
        const std::uint64_t generation = chain.generation(ShadowChain::Current);
        const bool fresh = shownBegin != shownBegin_ || shownEnd != shownEnd_ || processed != levelsAt_ || generation != levelsGeneration_;
        if (fresh && (frozen || sinceLevels_ >= kLevelsEverySeconds)) {
            if (measureLevels(chain, shownBegin, shownEnd, frozen)) redraw = true;
            shownBegin_ = shownBegin;
            shownEnd_ = shownEnd;
            levelsAt_ = processed;
            levelsGeneration_ = generation;
            sinceLevels_ = 0.0;
        }
    }

    // La chaîne a recalculé (un réglage a changé) : l'extrait est relu au même endroit, ou remplacé s'il n'est plus
    // gardé.
    if (show_ != Stage::Empty &&
        (chain.generation(ShadowChain::Initial) != generation_[0] || chain.generation(ShadowChain::Current) != generation_[1])) {
        if (keptBy(chain, begin_)) {
            load(chain, begin_);
            redraw = true;
        } else {
            stale_ = true;
        }
    }

    // L'extrait reste au moins kHoldSeconds ; ensuite, s'il y a de la voix nouvelle ailleurs, il s'efface et le suivant
    // apparaît. Figé : il ne change que si la chaîne l'a oublié.
    bool next = show_ == Stage::Empty;
    if (show_ != Stage::Empty) {
        if (frozen) {
            if (fade_ != 1.0 || show_ != Stage::Shown) redraw = true;
            fade_ = 1.0;
            show_ = Stage::Shown;
            next = stale_;
        } else if (seconds > 0.0) {
            shownFor_ += seconds;
            if (show_ == Stage::In) {
                fade_ = std::min(1.0, fade_ + seconds / kFadeSeconds);
                if (fade_ >= 1.0) show_ = Stage::Shown;
                redraw = true;
            } else if (show_ == Stage::Shown) {
                if (stale_) {
                    show_ = Stage::Out;
                } else if (shownFor_ >= kHoldSeconds && processed != triedAt_) {
                    const long long at = pick(chain);
                    triedAt_ = processed;
                    if (at >= 0 && at != begin_) {
                        pending_ = at;
                        show_ = Stage::Out;
                    }
                }
            }
            if (show_ == Stage::Out) {
                fade_ = std::max(0.0, fade_ - seconds / kFadeSeconds);
                next = fade_ <= 0.0;
                redraw = true;
            }
        }
    }
    if (next) {
        long long at = -1;
        if (pending_ >= 0 && keptBy(chain, pending_)) {
            at = pending_;
        } else if (show_ != Stage::Empty || processed != triedAt_) {
            at = pick(chain);
            triedAt_ = processed;
        }
        pending_ = -1;
        if (at >= 0) {
            load(chain, at);
            show_ = frozen ? Stage::Shown : Stage::In;
            fade_ = frozen ? 1.0 : 0.0;
            shownFor_ = 0.0;
            redraw = true;
        } else if (show_ != Stage::Empty) {
            forgetExtract();
            redraw = true;
        }
    }
    return redraw;
}

void ShapeScreen::draw(Canvas& c, Rect area, const Labels& labels) const {
    // En haut, la place des noms des courbes ; en bas, celle des valeurs et de la durée.
    const float top = area.y + 30.0f, bottom = area.y + area.h - 24.0f;
    if (bottom - top < 40.0f || area.w < 240.0f) return;
    // À gauche, la courbe de transfert, carrée (plus large que haute si l'écran est bas) ; à droite, l'extrait.
    const float wide = std::round(std::min(0.42f * area.w, 2.0f * (bottom - top)));
    const float high = std::min(bottom - top, wide);
    const Rect transfer{area.x + 14.0f, bottom - high, wide, high};
    const float extractLeft = transfer.x + transfer.w + 28.0f;
    const Rect extract{extractLeft, top, area.x + area.w - 14.0f - extractLeft, bottom - top};
    drawTransfer(c, transfer, labels);
    if (extract.w > 60.0f) drawExtract(c, extract, labels);

    const bool dimmed = !isOn(kind_, current_);
    std::vector<std::pair<const std::string*, Color>> parts;
    if (hasLevels_ || hasExtract()) parts.push_back({&labels.input, kInput});
    parts.push_back({&labels.current, kOutput});
    if (differ_) parts.push_back({&labels.preset, Color{0xF0, 0xB4, 0x3C, 150}});
    laneLabel(c, area.x + 12.0f, area.y + 16.0f, parts, dimmed);
}

void ShapeScreen::drawTransfer(Canvas& c, Rect plot, const Labels& labels) const {
    const bool dimmed = !isOn(kind_, current_);
    const float left = plot.x, right = plot.x + plot.w, top = plot.y, bottom = plot.y + plot.h;
    const float midY = 0.5f * (top + bottom), half = 0.5f * plot.h;
    const double range = shownRange();

    // Le réglage expliqué : ce qu'il touche ressort, le reste s'estompe.
    const std::string& focused = focus();
    const float emphasis = static_cast<float>(this->emphasis());
    const unsigned lit = litElements(focused);
    const auto weight = [&](unsigned element) {
        if (focused.empty()) return 1.0f;
        return (lit & element) != 0u ? 1.0f + 0.8f * emphasis : 1.0f - 0.65f * emphasis;
    };

    // Les courbes, entrée en abscisse : la saturation par colonnes de 1,5 px ; l'escalier du bitcrusher exactement (ses
    // marches et ses contremarches), sauf s'il a trop de marches pour qu'on les voie.
    const auto curve = [&](const EngineParams& p, bool shown) {
        std::vector<std::pair<double, double>> xy;
        const BitcrusherParams& b = p.bitcrusher;
        const double step = Bitcrusher::quantizationStep(b.bits);
        if (kind_ == Kind::Bitcrusher && p.bitcrusherEnabled && 2.0 * range / step <= static_cast<double>(kSmoothSteps)) {
            const double mix = std::clamp(b.mix, 0.0, 1.0);
            const auto line = [&](double x, double level) { return (1.0 - mix) * x + mix * level; };
            double a = -range;
            while (a < range) {
                const double level = std::round(a / step + 1e-9) * step;
                const double edge = std::min(range, (std::round(a / step + 1e-9) + 0.5) * step);
                xy.emplace_back(a, line(a, level));
                xy.emplace_back(edge, line(edge, level));
                if (edge <= a) break;
                a = edge;
            }
            return xy;
        }
        const int columns = std::max(2, static_cast<int>(plot.w / 1.5f));
        for (int i = 0; i <= columns; ++i) {
            const double x = -range + 2.0 * range * static_cast<double>(i) / static_cast<double>(columns);
            xy.emplace_back(x, shown ? shownShape(x) : shape(kind_, p, x));
        }
        return xy;
    };
    const auto now = curve(current_, true);
    const auto was = differ_ ? curve(initial_, false) : std::vector<std::pair<double, double>>{};
    double yMax = range;
    for (const auto& points : {now, was})
        for (const auto& [x, y] : points) yMax = std::max(yMax, std::fabs(y));
    yMax *= 1.05;
    const auto X = [&](double x) { return left + static_cast<float>((x + range) / (2.0 * range)) * plot.w; };
    const auto Y = [&](double y) { return midY - static_cast<float>(y / yMax) * half; };

    // Repères : le cadre, les axes (entrée, sortie) et leurs noms.
    c.line({left, top + 0.5f}, {right, top + 0.5f}, shade(kGrid, 1.0f, dimmed), 1.0f);
    c.line({left + 0.5f, top}, {left + 0.5f, bottom}, shade(kGrid, 1.0f, dimmed), 1.0f);
    c.line({right - 0.5f, top}, {right - 0.5f, bottom}, shade(kGrid, 1.0f, dimmed), 1.0f);
    c.line({left, bottom + 0.5f}, {right, bottom + 0.5f}, shade(kLaneEdge, 1.0f, dimmed), 1.0f);
    const float zeroX = std::round(X(0.0)) + 0.5f, zeroY = std::round(midY) + 0.5f;
    c.line({left, zeroY}, {right, zeroY}, shade(kSeparator, 0.55f, dimmed), 1.0f);
    c.line({zeroX, top}, {zeroX, bottom}, shade(kSeparator, 0.55f, dimmed), 1.0f);

    c.clip(left, top, plot.w, plot.h + 1.0f);
    // Bitcrusher : les niveaux de quantification, en traits pâles, s'ils sont assez espacés pour se voir.
    if (kind_ == Kind::Bitcrusher && current_.bitcrusherEnabled) {
        const double step = Bitcrusher::quantizationStep(current_.bitcrusher.bits);
        if (static_cast<double>(half) * step / yMax >= 6.0) {
            const Color level = shade(kTuned, std::min(1.0f, 0.12f * weight(kLevels)), dimmed);
            for (double q = std::ceil(-yMax / step) * step; q <= yMax; q += step) {
                if (std::fabs(q) < 0.5 * step) continue;
                const float y = std::round(Y(q)) + 0.5f;
                c.line({left, y}, {right, y}, level, 1.0f);
            }
        }
    }
    // Où la voix se place : la répartition de ses valeurs, en silhouette depuis le bas.
    if (hasLevels_ && !histogram_.empty()) {
        double most = 1.0;
        for (const double h : histogram_) most = std::max(most, h);
        std::vector<Point> outline;
        outline.push_back({X(-range_), bottom});
        for (std::size_t b = 0; b < histogram_.size(); ++b) {
            const double v = -range_ + 2.0 * range_ * (static_cast<double>(b) + 0.5) / static_cast<double>(histogram_.size());
            outline.push_back({X(v), bottom - static_cast<float>(histogram_[b] / most) * 0.35f * plot.h});
        }
        outline.push_back({X(range_), bottom});
        const float alpha = 1.0f - 0.5f * static_cast<float>(focused.empty() ? 0.0 : emphasis);
        c.fillPolygon(outline.data(), outline.size(), shade(kInput, 0.16f * alpha, dimmed));
        c.polyline(outline.data() + 1, outline.size() - 2, shade(kInput, 0.4f * alpha, dimmed), 1.0f);
    }
    // La diagonale « sans effet » : la sortie égale à l'entrée.
    c.line({X(-range), Y(-range)}, {X(range), Y(range)}, shade(kInput, 0.5f, dimmed), 1.0f, true);
    // Saturation : le seuil d'arrondi de chaque côté (ils diffèrent avec de l'asymétrie).
    for (const int s : {-1, 1}) {
        const double k = knee(s);
        if (k >= range) continue;
        const float x = std::round(X(s * k)) + 0.5f;
        c.line({x, top}, {x, bottom}, shade(kTuned, std::min(1.0f, 0.45f * weight(kKnee)), dimmed), 1.0f, true);
        const Point tip[3] = {{x - 4.5f, bottom}, {x, bottom - 6.0f}, {x + 4.5f, bottom}};
        c.fillPolygon(tip, 3, shade(kTuned, std::min(1.0f, 0.85f * weight(kKnee)), dimmed));
    }
    // La courbe : celle du preset (s'il diffère) en pointillés, puis celle du réglage en cours.
    const auto points = [&](const std::vector<std::pair<double, double>>& xy) {
        std::vector<Point> out;
        out.reserve(xy.size());
        for (const auto& [x, y] : xy) out.push_back({X(x), Y(y)});
        return out;
    };
    if (was.size() >= 2) {
        const std::vector<Point> p = points(was);
        c.polyline(p.data(), p.size(), shade(kOutput, 0.5f, dimmed), 1.4f, true);
    }
    glowing(c, points(now), kOutput, 2.0f, 6.0f, std::min(1.0f, weight(kCurve)), dimmed);
    c.resetClip();

    // Noms : la diagonale, du côté où la courbe ne passe pas ; les axes ; les valeurs de l'entrée dessous.
    {
        // Courbe sous la diagonale (elle arrondit) : le nom au-dessus, à gauche du point ; courbe au-dessus (elle
        // amplifie) : en dessous, à droite d'un point plus proche du centre.
        const float w = c.textWidth(labels.noEffect.c_str(), TextStyle::Tiny) + 10.0f;
        const bool above = shownShape(0.6 * range) > 0.6 * range;
        const double u = (above ? 0.25 : 0.6) * range;
        const float x = X(u), y = Y(u);
        if (!above && x - 6.0f - w > zeroX + 4.0f) tickLabel(c, x - 6.0f, y - 10.0f, labels.noEffect, true, dimmed);
        else if (above && x + 6.0f + w < right - 4.0f) tickLabel(c, x + 6.0f, y + 10.0f, labels.noEffect, false, dimmed);
    }
    c.text(right - 6.0f, zeroY + 10.0f, labels.inputAxis.c_str(), shade(kInput, 0.7f, dimmed), Align::Right, TextStyle::Tiny);
    c.text(zeroX + 6.0f, top + 9.0f, labels.outputAxis.c_str(), shade(kInput, 0.7f, dimmed), Align::Left, TextStyle::Tiny);
    const float ty = bottom + 14.0f;
    c.text(left, ty, amplitude(-range, labels.decimal).c_str(), shade(kInput, 0.7f, dimmed), Align::Left, TextStyle::Tiny);
    c.text(zeroX, ty, "0", shade(kInput, 0.7f, dimmed), Align::Center, TextStyle::Tiny);
    c.text(right, ty, amplitude(range, labels.decimal).c_str(), shade(kInput, 0.7f, dimmed), Align::Right, TextStyle::Tiny);
}

void ShapeScreen::drawExtract(Canvas& c, Rect plot, const Labels& labels) const {
    const bool dimmed = !isOn(kind_, current_);
    const float left = plot.x, right = plot.x + plot.w, top = plot.y, bottom = plot.y + plot.h;
    const float midY = std::round(0.5f * (top + bottom)) + 0.5f, half = 0.5f * plot.h;
    c.line({left, midY}, {right, midY}, shade(kSeparator, 0.55f, dimmed), 1.0f);
    c.line({left, bottom + 0.5f}, {right, bottom + 0.5f}, shade(kLaneEdge, 1.0f, dimmed), 1.0f);
    // La durée de l'extrait, sous lui.
    const double ms = 1000.0 * static_cast<double>(window_) / sampleRate_;
    const std::string duration = std::to_string(static_cast<long>(std::lround(ms))) + "\xC2\xA0" + labels.ms;
    for (const float x : {left + 0.5f, right - 0.5f}) c.line({x, bottom + 1.0f}, {x, bottom + 5.0f}, shade(kSeparator, 1.0f, dimmed), 1.0f);
    c.text(0.5f * (left + right), bottom + 14.0f, duration.c_str(), shade(kInput, 0.7f, dimmed), Align::Center, TextStyle::Tiny);
    if (!hasExtract() || extract_[0].size() < 2) {
        c.text(0.5f * (left + right), midY - 14.0f, labels.waiting.c_str(), shade(kInput, 0.7f, dimmed), Align::Center, TextStyle::Small);
        return;
    }

    const std::string& focused = focus();
    const float emphasis = static_cast<float>(this->emphasis());
    const unsigned lit = litElements(focused);
    const auto weight = [&](unsigned element) {
        if (focused.empty()) return 1.0f;
        return (lit & element) != 0u ? 1.0f + 0.8f * emphasis : 1.0f - 0.65f * emphasis;
    };
    const float alpha = static_cast<float>(fade_);
    const std::size_t n = extract_[0].size();
    const auto peakOf = [](const std::vector<float>& v) {
        float p = 0.0f;
        for (const float x : v) p = std::max(p, std::fabs(x));
        return std::max(p, 1e-6f);
    };
    // Échelles : saturation, chaque courbe à la même hauteur (on compare leurs formes) ; bitcrusher, une échelle commune
    // (les marches tombent sur les niveaux).
    float gains[3];
    if (kind_ == Kind::Saturator) {
        for (int k = 0; k < 3; ++k) gains[k] = kVoiceShare * half / peakOf(extract_[k]);
    } else {
        float p = std::max(peakOf(extract_[0]), peakOf(extract_[1]));
        if (differ_) p = std::max(p, peakOf(extract_[2]));
        gains[0] = gains[1] = gains[2] = kVoiceShare * half / p;
    }
    const auto X = [&](std::size_t i) { return left + plot.w * static_cast<float>(i) / static_cast<float>(n - 1); };

    c.clip(left, top, plot.w, plot.h);
    // Repères verts : bitcrusher, les niveaux de quantification ; saturation, le seuil d'arrondi sur la voix qui entre
    // (là où elle le passe, la sortie s'aplatit).
    if (kind_ == Kind::Bitcrusher && current_.bitcrusherEnabled) {
        const double step = Bitcrusher::quantizationStep(current_.bitcrusher.bits);
        const double spacing = step * static_cast<double>(gains[1]);
        if (spacing >= 6.0) {
            const Color level = shade(kTuned, std::min(1.0f, 0.12f * weight(kLevels)) * alpha, dimmed);
            const int count = static_cast<int>(static_cast<double>(half) / spacing);
            for (int k = -count; k <= count; ++k) {
                if (k == 0) continue;
                const float y = std::round(midY - static_cast<float>(k * spacing)) + 0.5f;
                c.line({left, y}, {right, y}, level, 1.0f);
            }
        }
    } else if (kind_ == Kind::Saturator) {
        for (const int s : {-1, 1}) {
            const double k = knee(s);
            if (k >= kNoKnee) continue;
            const float y = std::round(midY - static_cast<float>(s * k) * gains[0]) + 0.5f;
            if (y <= top || y >= bottom) continue;
            c.line({left, y}, {right, y}, shade(kTuned, std::min(1.0f, 0.35f * weight(kKnee)) * alpha, dimmed), 1.0f, true);
        }
    }
    // Saturation : en ligne ; bitcrusher : en marches (chaque échantillon tenu jusqu'au suivant).
    const auto trace = [&](int k) {
        std::vector<Point> out;
        const std::vector<float>& v = extract_[k];
        const auto y = [&](std::size_t i) { return midY - v[i] * gains[k]; };
        for (std::size_t i = 0; i < n; ++i) {
            if (kind_ == Kind::Bitcrusher && k != 0 && i > 0) out.push_back({X(i), y(i - 1)});
            out.push_back({X(i), y(i)});
        }
        return out;
    };
    const std::vector<Point> in = trace(0);
    c.polyline(in.data(), in.size(), shade(kInput, 0.7f * alpha, dimmed), 1.2f);
    if (differ_) {
        const std::vector<Point> preset = trace(2);
        c.polyline(preset.data(), preset.size(), shade(kOutput, 0.5f * alpha, dimmed), 1.4f, true);
    }
    glowing(c, trace(1), kOutput, 2.0f, 6.0f, std::min(1.0f, weight(kVoice)) * alpha, dimmed);
    c.resetClip();
}

}  // namespace kbve::viz
