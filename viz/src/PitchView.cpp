#include "kbve/viz/PitchView.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace kbve::viz {

namespace {
// Historique gardé avant la fenêtre montrée : la moyenne glissante de la correction (quelques secondes)
// s'y installe comme dans le moteur, et les courbes recalculées le rejoignent dès le début de la fenêtre.
constexpr double kWarmupSeconds = 9.0;
constexpr double kPauseSeconds = 1.0;        // voix absente depuis 1 s : la vue s'arrête sur la dernière phrase
constexpr double kPauseMarginSeconds = 0.5;  // marge laissée après la dernière voix, vue arrêtée
constexpr int kMaxRepeat = 1 << 12;          // silence regroupé : au-delà, l'état de la correction ne change plus
constexpr float kMinSpan = 12.0f;            // au moins une octave montrée
constexpr float kPad = 8.0f;
const char* const kMinus = "\xE2\x88\x92";   // signe moins typographique

bool sameCorrection(const CorrectionParams& a, const CorrectionParams& b) {
    return a.amount == b.amount && a.allowedNotes == b.allowedNotes && a.referenceHz == b.referenceHz &&
           a.snapMinSemitones == b.snapMinSemitones && a.snapMaxSemitones == b.snapMaxSemitones &&
           a.smoothingMs == b.smoothingMs && a.monotoneMidi == b.monotoneMidi && a.intonation == b.intonation &&
           a.syllableGapMs == b.syllableGapMs;
}

/// Mêmes hauteurs produites : seuls la transposition et la correction comptent (formants, dosage et gain
/// du module ne changent pas la hauteur).
bool samePitch(const PitchSettings& a, const PitchSettings& b) {
    return a.enabled == b.enabled && a.params.shiftSemitones == b.params.shiftSemitones &&
           a.params.correctionEnabled == b.params.correctionEnabled &&
           sameCorrection(a.params.correction, b.params.correction);
}

/// Hauteur de la voix produite : transposition, plus la correction si elle est active.
double produced(const PitchSettings& s, double midi, double offset) {
    if (!s.enabled) return midi;
    return midi + s.params.shiftSemitones + (s.params.correctionEnabled ? offset : 0.0);
}

int pitchClass(int midi) {
    return ((midi % 12) + 12) % 12;
}

/// « Ré 3 » : nom de la note et octave (do 4 = MIDI 60), comme dans la fenêtre des réglages.
std::string noteName(int midi, const PitchLabels& l) {
    const int pc = pitchClass(midi);
    return std::string(l.noteNames[pc]) + " " + std::to_string((midi - pc) / 12 - 1);
}

std::string signedInt(int v) {
    return (v < 0 ? std::string(kMinus) : std::string("+")) + std::to_string(std::abs(v));
}

/// « Ré 3 +12 cents » : la note la plus proche et l'écart à elle.
std::string pitchText(double midi, const PitchLabels& l) {
    const int n = static_cast<int>(std::lround(midi));
    const int cents = static_cast<int>(std::lround((midi - n) * 100.0));
    return noteName(n, l) + " " + signedInt(cents) + " " + l.cents;
}

/// « −2,3 s » : instant relatif à la fin de la fenêtre.
std::string secondsText(double seconds, int decimals, const PitchLabels& l) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, std::fabs(seconds));
    std::string s(buf);
    for (char& ch : s)
        if (ch == '.') ch = l.decimal;
    return (seconds < -1e-9 ? std::string(kMinus) : std::string()) + s + " " + l.seconds;
}

/// « (+4,44 demi-tons) » : la transposition qui déplace les notes choisies jusqu'à la voix produite ; vide sans
/// transposition.
std::string shiftText(double shift, const PitchLabels& l) {
    if (std::fabs(shift) < 0.005) return std::string();
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.2f", std::fabs(shift));
    std::string s(buf);
    while (s.back() == '0') s.pop_back();
    if (s.back() == '.') s.pop_back();
    for (char& ch : s)
        if (ch == '.') ch = l.decimal;
    return " (" + std::string(shift < 0.0 ? kMinus : "+") + s + " " + l.semitones + ")";
}

enum class Swatch { Line, Dashed, Zone };

struct LegendItem {
    std::string text;
    Swatch kind;
    Color color;
    float width;
};

void drawSwatch(Canvas& c, float x, float y, const LegendItem& it) {
    if (it.kind == Swatch::Zone)
        c.fillRect(x, y - 5.0f, 18.0f, 10.0f, it.color);
    else
        c.line({x, y}, {x + 18.0f, y}, it.color, it.width, it.kind == Swatch::Dashed);
}
}  // namespace

void PitchView::prepare(double sampleRate, double visibleSeconds) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
    visibleSeconds_ = std::max(1.0, visibleSeconds);
    const double rate = sampleRate_ / Pitch::kHop;  // une mesure par saut d'analyse du module
    history_.assign(static_cast<std::size_t>(std::ceil((visibleSeconds_ + kWarmupSeconds) * rate)) + 16, Sample{});
    currentCorrector_.prepare(rate);
    initialCorrector_.prepare(rate);
    currentCorrector_.setParams(current_.params.correction);
    initialCorrector_.setParams(initial_.params.correction);
    clear();
}

void PitchView::clear() noexcept {
    start_ = count_ = 0;
    latest_ = lastVoiced_ = -1;
    currentCorrector_.reset();
    initialCorrector_.reset();
}

void PitchView::step(Sample& s, int times) noexcept {
    double c = 0.0, i = 0.0;
    for (int k = 0; k < times; ++k) {
        c = currentCorrector_.update(s.voiced, s.input);
        i = initialCorrector_.update(s.voiced, s.input);
    }
    s.current = produced(current_, s.input, c);
    s.initial = produced(initial_, s.input, i);
    double mean = 0.0;
    s.hasMean = currentCorrector_.mean(mean);
    s.mean = mean + (current_.enabled ? current_.params.shiftSemitones : 0.0);
}

void PitchView::replay() noexcept {
    currentCorrector_.reset();
    initialCorrector_.reset();
    for (std::size_t i = 0; i < count_; ++i) step(at(i), at(i).repeat);
}

void PitchView::append(const Sample& s) noexcept {
    if (count_ < history_.size()) {
        at(count_) = s;
        ++count_;
    } else {
        history_[start_] = s;
        start_ = (start_ + 1) % history_.size();
    }
}

void PitchView::push(const PitchFrame& frame) noexcept {
    if (history_.empty()) return;
    // Chaque mesure est datée au centre de la zone que le détecteur a comparée : deux mesures voisines
    // peuvent reculer de quelques millisecondes. Un recul d'une seconde, lui, veut dire un moteur reparti de zéro.
    if (latest_ >= 0 && static_cast<double>(latest_ - frame.time) > sampleRate_) clear();
    const bool wasPaused = paused();
    latest_ = std::max(latest_, frame.time);
    // Arrêt sur la dernière phrase : le silence qui suit n'est pas gardé mesure par mesure (il effacerait la
    // phrase de l'historique), mais compté, pour que la correction l'ait vu comme dans le moteur.
    if (wasPaused && !frame.voiced && count_ > 0 && at(count_ - 1).gap) {
        Sample& last = at(count_ - 1);
        if (last.repeat < kMaxRepeat) {  // au-delà, plus rien ne change dans la correction
            ++last.repeat;
            step(last, 1);
            last.fromMean = last.mean;
        }
        return;
    }
    Sample s;
    s.time = frame.time;
    s.voiced = frame.voiced;
    s.input = frame.voiced ? frame.midi : 0.0;
    s.gap = wasPaused && !frame.voiced;
    step(s, 1);
    s.fromCurrent = s.current;  // mesure nouvelle : déjà à sa place, rien à faire glisser
    s.fromInitial = s.initial;
    s.fromMean = s.mean;
    append(s);
    if (s.voiced) lastVoiced_ = std::max(lastVoiced_, s.time);
}

bool PitchView::paused() const noexcept {
    return lastVoiced_ >= 0 && static_cast<double>(latest_ - lastVoiced_) > kPauseSeconds * sampleRate_;
}

long long PitchView::viewEnd() const noexcept {
    if (paused()) return lastVoiced_ + static_cast<long long>(kPauseMarginSeconds * sampleRate_);
    return std::max(0LL, latest_);
}

double PitchView::targetShift() const noexcept {
    return current_.enabled ? current_.params.shiftSemitones : 0.0;
}

double PitchView::targetMonotone() const noexcept {
    const CorrectionParams& cp = current_.params.correction;
    const bool on = current_.enabled && current_.params.correctionEnabled && cp.monotoneMidi >= 0 && cp.amount > 0.0;
    return on ? static_cast<double>(cp.monotoneMidi) : -1.0;
}

double PitchView::shownShift() const noexcept {
    return glided(fromShift_, targetShift());
}

double PitchView::shownZone() const noexcept {
    return glided(fromZone_, current_.params.correction.snapMinSemitones);
}

double PitchView::shownMonotone() const noexcept {
    const double target = targetMonotone();
    return target < 0.0 || fromMonotone_ < 0.0 ? target : glided(fromMonotone_, target);
}

void PitchView::startGlide() noexcept {
    for (std::size_t i = 0; i < count_; ++i) {
        Sample& s = at(i);
        s.fromCurrent = shownCurrent(s);
        s.fromInitial = shownInitial(s);
        s.fromMean = s.hasMean ? shownMean(s) : std::nan("");  // moyenne absente : elle apparaîtra en place
    }
    fromShift_ = shownShift();
    fromZone_ = shownZone();
    fromMonotone_ = shownMonotone();
}

void PitchView::setSettings(const PitchSettings& current, const PitchSettings& initial) noexcept {
    differ_ = !samePitch(current, initial);
    if (samePitch(current, current_) && samePitch(initial, initial_)) return;
    // Départ de la glissade : ce qui est montré à cet instant, même au milieu d'une glissade précédente (un
    // curseur qu'on tire change le réglage sans cesse : les courbes le suivent sans à-coup).
    const bool glide = count_ > 0;
    if (glide) startGlide();
    current_ = current;
    initial_ = initial;
    currentCorrector_.setParams(current_.params.correction);
    initialCorrector_.setParams(initial_.params.correction);
    replay();
    if (!glide) {
        fromShift_ = targetShift();
        fromZone_ = current_.params.correction.snapMinSemitones;
        fromMonotone_ = targetMonotone();
        return;
    }
    for (std::size_t i = 0; i < count_; ++i) {
        Sample& s = at(i);
        if (std::isnan(s.fromMean)) s.fromMean = s.mean;
    }
    glide_ = 0.0;
}

void PitchView::animate(double seconds) noexcept {
    if (seconds > 0.0) glide_ = std::min(kGlideSeconds, glide_ + seconds);
}

void PitchView::setPointer(bool inside, float x, float y) noexcept {
    pointerInside_ = inside;
    pointerX_ = x;
    pointerY_ = y;
}

void PitchView::updateRange(long long from, long long to) noexcept {
    double lo = 1e9, hi = -1e9;
    for (std::size_t i = 0; i < count_; ++i) {
        const Sample& s = sample(i);
        if (!s.voiced || s.time < from || s.time > to) continue;
        const double current = shownCurrent(s), initial = shownInitial(s);
        lo = std::min({lo, s.input, current, initial});
        hi = std::max({hi, s.input, current, initial});
    }
    if (lo > hi) return;  // aucune voix montrée : l'échelle reste
    float low = std::floor(static_cast<float>(lo)) - 1.0f;
    float high = std::ceil(static_cast<float>(hi)) + 1.0f;
    if (high - low < kMinSpan) {
        low = std::floor(0.5f * (low + high) - 0.5f * kMinSpan);
        high = low + kMinSpan;
    }
    // L'échelle ne bouge que si la voix en sort, ou si elle est devenue bien trop large : pas de va-et-vient.
    const bool outside = low < rangeLow_ || high > rangeHigh_;
    const bool tooWide = (rangeHigh_ - rangeLow_) > (high - low) + 6.0f;
    if (outside || tooWide) {
        rangeLow_ = low;
        rangeHigh_ = high;
    }
}

void PitchView::draw(Canvas& c, float width, float height, const Theme& t, const PitchLabels& l) {
    c.fillRect(0.0f, 0.0f, width, height, t.surface);
    const float lh = c.lineHeight();
    const CorrectionParams& cp = current_.params.correction;
    const bool correcting = current_.enabled && current_.params.correctionEnabled;
    const bool monotone = correcting && cp.monotoneMidi >= 0 && cp.amount > 0.0;
    const bool showNotes = correcting && cp.monotoneMidi < 0 && cp.amount > 0.0;
    const bool showZone = showNotes && cp.snapMinSemitones > 0.0;
    const bool showMean = correcting && cp.monotoneMidi < 0 && std::fabs(cp.intonation - 1.0) > 1e-3;
    const double shift = current_.enabled ? current_.params.shiftSemitones : 0.0;

    // --- Légende : une ligne, ou plusieurs si le panneau est étroit ---
    std::vector<LegendItem> items;
    items.push_back({l.input, Swatch::Line, t.input, 1.5f});
    items.push_back({std::string(l.initial) + (differ_ ? "" : l.same), Swatch::Line, t.initial, 5.0f});
    items.push_back({l.current, Swatch::Line, t.current, 2.0f});
    // Les notes choisies sont tracées là où tombe la voix produite : la légende rappelle la transposition.
    const std::string shifted = shiftText(shift, l);
    if (showNotes) items.push_back({l.allowed + shifted, Swatch::Line, t.axis, 1.5f});
    if (showZone) items.push_back({l.freeZone, Swatch::Zone, t.zone, 0.0f});
    if (monotone)
        items.push_back({std::string(l.monotone) + " " + noteName(cp.monotoneMidi, l) + shifted, Swatch::Line, t.axis, 1.5f});
    if (showMean) items.push_back({l.mean, Swatch::Dashed, t.inkSecondary, 1.0f});
    float lx = kPad, ly = kPad + 0.5f * lh;
    for (const LegendItem& it : items) {
        const float w = 24.0f + c.textWidth(it.text.c_str());
        if (lx > kPad && lx + w > width - kPad) {
            lx = kPad;
            ly += lh + 2.0f;
        }
        drawSwatch(c, lx, ly, it);
        c.text(lx + 24.0f, ly, it.text.c_str(), t.inkSecondary, Align::Left);
        lx += w + 16.0f;
    }

    // --- Zone du tracé ---
    const float left = kPad + c.textWidth("Sol# 4") + 8.0f;
    const float right = width - kPad - c.textWidth("Sol#") - 8.0f;
    const float top = ly + 0.5f * lh + 10.0f;
    const float bottom = height - kPad - lh - 6.0f;
    if (right - left < 60.0f || bottom - top < 40.0f) return;  // panneau trop petit pour un tracé lisible

    const long long end = viewEnd();
    const double span = visibleSeconds_ * sampleRate_;
    const long long start = end - static_cast<long long>(span);
    updateRange(start, end);
    const float lo = rangeLow_, hi = rangeHigh_;
    const auto X = [&](long long time) { return left + static_cast<float>((time - start) / span) * (right - left); };
    const auto Y = [&](double midi) { return bottom - static_cast<float>((midi - lo) / (hi - lo)) * (bottom - top); };
    const float semitone = (bottom - top) / (hi - lo);

    // Demi-tons : lignes de fond ; libellés aussi serrés que la hauteur du texte le permet.
    int step = 12;
    for (int candidate : {1, 2, 3, 4, 6, 12})
        if (semitone * static_cast<float>(candidate) >= 1.1f * lh) {
            step = candidate;
            break;
        }
    for (int n = static_cast<int>(std::ceil(lo)); n <= static_cast<int>(std::floor(hi)); ++n) {
        const float y = Y(n);
        c.line({left, y}, {right, y}, t.grid, 1.0f);
        if (pitchClass(n) % step == 0) c.text(left - 6.0f, y, noteName(n, l).c_str(), t.inkSecondary, Align::Right);
    }

    // Notes permises, là où tombe la voix transposée, et leur zone libre (bornée à mi-chemin des voisines).
    // Transposition, zone libre et note du monocorde glissent avec les courbes quand le réglage change.
    const double lineShift = shownShift();
    const double zone = shownZone();
    struct NoteLine {
        double position;  ///< hauteur de la voix produite (MIDI)
        int note;         ///< note choisie dans les réglages (son nom est affiché)
    };
    std::vector<NoteLine> notes;
    if (showNotes) {
        const unsigned mask = cp.allowedNotes & 0xFFFu;
        for (int n = static_cast<int>(std::floor(lo - lineShift)) - 2; n <= static_cast<int>(std::ceil(hi - lineShift)) + 2; ++n)
            if (mask == 0u || (mask & (1u << pitchClass(n)))) notes.push_back({n + lineShift, n});
    } else if (monotone) {
        notes.push_back({shownMonotone() + lineShift, cp.monotoneMidi});
    }
    c.clip(left, top, right - left, bottom - top);
    if (showZone) {
        for (std::size_t k = 0; k < notes.size(); ++k) {
            const double below = k > 0 ? 0.5 * (notes[k].position - notes[k - 1].position) : 1e9;
            const double above = k + 1 < notes.size() ? 0.5 * (notes[k + 1].position - notes[k].position) : 1e9;
            const float y0 = Y(notes[k].position + std::min(zone, above));
            const float y1 = Y(notes[k].position - std::min(zone, below));
            c.fillRect(left, y0, right - left, y1 - y0, t.zone);
        }
    }
    for (const NoteLine& n : notes) {
        const float y = Y(n.position);
        c.line({left, y}, {right, y}, t.axis, 1.5f);
    }
    c.resetClip();
    float minGap = 1e9f;
    for (std::size_t k = 1; k < notes.size(); ++k)
        minGap = std::min(minGap, semitone * static_cast<float>(notes[k].position - notes[k - 1].position));
    if (minGap >= 1.05f * lh)
        for (const NoteLine& n : notes) {
            const float y = Y(n.position);
            if (y >= top && y <= bottom) c.text(right + 6.0f, y, l.noteNames[pitchClass(n.note)], t.inkSecondary, Align::Left);
        }

    // --- Courbes : moyenne (pivot de l'intonation), voix d'origine, preset enregistré, réglage en cours ---
    std::size_t first = count_;
    for (std::size_t i = count_; i-- > 0;) {
        if (sample(i).time < start) break;
        first = i;
    }
    std::vector<Point> points;
    points.reserve(count_ - std::min(first, count_) + 1);
    const long long maxGap = 4LL * Pitch::kHop;  // au-delà, des mesures manquent : la courbe est coupée
    // Chaque courbe est dessinée telle qu'elle est montrée en ce moment (en cours de glissade éventuellement).
    const auto curve = [&](auto value, bool voicedOnly, bool (*keep)(const Sample&), Color color, float lineWidth,
                           bool dashed) {
        points.clear();
        long long previous = -1;
        const auto flush = [&] {
            if (points.size() >= 2) c.polyline(points.data(), points.size(), color, lineWidth, dashed);
            points.clear();
        };
        for (std::size_t i = first; i < count_; ++i) {
            const Sample& s = sample(i);
            const bool on = (!voicedOnly || s.voiced) && keep(s);
            if (!on || (previous >= 0 && s.time - previous > maxGap && voicedOnly)) flush();
            if (on) points.push_back({X(s.time), Y(value(s))});
            previous = s.time;
        }
        flush();
    };
    const auto always = [](const Sample&) { return true; };
    const auto withMean = [](const Sample& s) { return s.hasMean; };
    c.clip(left, top, right - left, bottom - top);
    if (showMean) curve([this](const Sample& s) { return shownMean(s); }, false, withMean, t.inkSecondary, 1.0f, true);
    curve([](const Sample& s) { return s.input; }, true, always, t.input, 1.5f, false);
    curve([this](const Sample& s) { return shownInitial(s); }, true, always, t.initial, 5.0f, false);
    curve([this](const Sample& s) { return shownCurrent(s); }, true, always, t.current, 2.0f, false);
    c.resetClip();
    if (lastVoiced_ < 0) c.text(0.5f * (left + right), 0.5f * (top + bottom), l.waiting, t.inkSecondary, Align::Center);

    // --- Axe du temps et état de la vue ---
    c.line({left, bottom}, {right, bottom}, t.axis, 1.0f);
    const char* status = paused() ? l.paused : (!current_.enabled ? l.moduleOff : l.live);
    const float statusLeft = right - c.textWidth(status) - 12.0f;
    const float ty = bottom + 6.0f + 0.5f * lh;
    c.text(right, ty, status, t.inkSecondary, Align::Right);
    for (int k = 1; k <= static_cast<int>(visibleSeconds_); ++k) {
        const float x = X(end - static_cast<long long>(k * sampleRate_));
        if (x < left - 0.5f) break;
        c.line({x, bottom}, {x, bottom + 4.0f}, t.axis, 1.0f);
        const std::string label = secondsText(-k, 0, l);
        const float half = 0.5f * c.textWidth(label.c_str());
        if (k % 2 == 0 && x + half < statusLeft && x - half > left - 8.0f) c.text(x, ty, label.c_str(), t.inkSecondary, Align::Center);
    }

    // --- Bulle d'information sous le pointeur ---
    if (!pointerInside_ || pointerX_ < left || pointerX_ > right || pointerY_ < top || pointerY_ > bottom || first >= count_)
        return;
    const double pointerTime = start + (pointerX_ - left) / (right - left) * span;
    std::size_t nearest = first;
    for (std::size_t i = first; i < count_; ++i)
        if (std::fabs(sample(i).time - pointerTime) < std::fabs(sample(nearest).time - pointerTime)) nearest = i;
    const Sample& s = sample(nearest);
    const float x = X(s.time);
    c.line({x, top}, {x, bottom}, t.axis, 1.0f);
    const std::string header = secondsText(static_cast<double>(s.time - end) / sampleRate_, 1, l);
    struct Row {
        std::string text;
        Color color;
        float width;
    };
    const auto value = [&](double v) { return s.voiced ? pitchText(v, l) : std::string(l.unvoiced); };
    const Row rows[] = {{std::string(l.input) + l.colon + value(s.input), t.input, 1.5f},
                        {std::string(l.initial) + l.colon + value(s.initial), t.initial, 5.0f},
                        {std::string(l.current) + l.colon + value(s.current), t.current, 2.0f}};
    if (s.voiced) {
        c.dot({x, Y(s.input)}, 3.5f, t.input);
        c.dot({x, Y(shownInitial(s))}, 4.5f, t.initial);
        c.dot({x, Y(shownCurrent(s))}, 3.5f, t.current);
    }
    float boxW = c.textWidth(header.c_str());
    for (const Row& r : rows) boxW = std::max(boxW, 24.0f + c.textWidth(r.text.c_str()));
    boxW += 16.0f;
    const float boxH = 4.0f * lh + 12.0f;
    float bx = pointerX_ + 14.0f;
    if (bx + boxW > width - kPad) bx = pointerX_ - 14.0f - boxW;
    bx = std::max(kPad, bx);
    const float by = std::clamp(pointerY_ - 0.5f * boxH, top, std::max(top, bottom - boxH));
    c.fillRect(bx, by, boxW, boxH, t.surface);
    c.strokeRect(bx, by, boxW, boxH, t.axis, 1.0f);
    float ry = by + 6.0f + 0.5f * lh;
    c.text(bx + 8.0f, ry, header.c_str(), t.ink, Align::Left);
    for (const Row& r : rows) {
        ry += lh;
        c.line({bx + 8.0f, ry}, {bx + 26.0f, ry}, r.color, r.width);
        c.text(bx + 32.0f, ry, r.text.c_str(), t.ink, Align::Left);
    }
}

}  // namespace kbve::viz
