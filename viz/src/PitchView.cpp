#include "kbve/viz/PitchView.h"

#include "Draw.h"
#include "Format.h"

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
    return (v < 0 ? std::string(format::kMinus) : std::string("+")) + std::to_string(std::abs(v));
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
    return (seconds < -1e-9 ? std::string(format::kMinus) : std::string()) + s + " " + l.seconds;
}

/// Le seul réglage de hauteur qui diffère entre `a` et `b` ; aucun s'il y en a plusieurs (preset chargé,
/// modifications annulées) : ce n'est plus un geste à expliquer.
PitchView::Focus singleChange(const PitchSettings& a, const PitchSettings& b) {
    using F = PitchView::Focus;
    const CorrectionParams& x = a.params.correction;
    const CorrectionParams& y = b.params.correction;
    F found = F::None;
    int count = 0;
    const auto check = [&](bool differs, F focus) {
        if (differs) {
            ++count;
            found = focus;
        }
    };
    check(a.enabled != b.enabled, F::Module);
    check(a.params.correctionEnabled != b.params.correctionEnabled, F::Correction);
    check(a.params.shiftSemitones != b.params.shiftSemitones, F::Shift);
    check(x.amount != y.amount, F::Amount);
    check(x.allowedNotes != y.allowedNotes, F::Notes);
    check(x.snapMinSemitones != y.snapMinSemitones, F::Zone);
    check(x.snapMaxSemitones != y.snapMaxSemitones, F::Snap);
    check(x.smoothingMs != y.smoothingMs, F::Smoothing);
    check(x.monotoneMidi != y.monotoneMidi, F::Monotone);
    check(x.intonation != y.intonation, F::Intonation);
    check(x.syllableGapMs != y.syllableGapMs, F::Syllable);
    return count == 1 ? found : F::None;
}

// Éléments de la vue, pour dire ce qu'un réglage touche.
enum Element : unsigned { kInput = 1, kCurrent = 2, kNotes = 4, kZone = 8, kMean = 16 };

/// Ce que montre chaque réglage : ces éléments ressortent, les autres s'estompent.
unsigned litElements(PitchView::Focus focus) {
    using F = PitchView::Focus;
    switch (focus) {
    case F::Shift: return kInput | kCurrent | kNotes;  // l'écart entre la voix d'origine et la voix produite
    case F::Notes: return kNotes | kZone | kCurrent;
    case F::Zone: return kZone | kNotes | kCurrent;
    case F::Snap: return kNotes | kCurrent;
    case F::Smoothing: return kCurrent;
    case F::Monotone: return kNotes | kCurrent;
    case F::Intonation: return kMean | kCurrent | kInput;
    case F::Syllable: return kInput | kCurrent;  // les coupures de la voix d'origine
    case F::Amount: return kInput | kCurrent | kNotes;
    case F::Module: return kInput | kCurrent;
    case F::Correction: return kInput | kCurrent | kNotes;
    case F::None: break;
    }
    return ~0u;
}

/// Réglage de la table du cœur que montre chaque geste expliqué (sa mesure est soulignée).
const char* focusId(PitchView::Focus focus) {
    using F = PitchView::Focus;
    switch (focus) {
    case F::Shift: return "pitch.shift";
    case F::Notes: return "correction.notes";
    case F::Zone: return "correction.snapMin";
    case F::Snap: return "correction.snapMax";
    case F::Smoothing: return "correction.smoothing";
    case F::Monotone: return "correction.monotone";
    case F::Intonation: return "correction.intonation";
    case F::Syllable: return "correction.syllableGap";
    case F::Amount: return "correction.amount";
    case F::Module: return "pitch.enabled";
    case F::Correction: return "correction.enabled";
    case F::None: break;
    }
    return "";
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
    ++revision_;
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
    ++revision_;
    // Un seul réglage a bougé, preset inchangé : c'est un geste, il est expliqué. Sinon l'explication s'arrête.
    const Focus moved = samePitch(initial, initial_) ? singleChange(current_, current) : Focus::None;
    focus_ = moved;
    focusAge_ = moved != Focus::None ? 0.0 : kExplainSeconds + kFadeSeconds;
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

double PitchView::emphasis() const noexcept {
    if (focus_ == Focus::None) return 0.0;
    if (focusAge_ <= kExplainSeconds) return 1.0;
    return std::max(0.0, 1.0 - (focusAge_ - kExplainSeconds) / kFadeSeconds);
}

std::string PitchView::explanation(const PitchLabels& l) const {
    const PitchParams& p = current_.params;
    const CorrectionParams& c = p.correction;
    switch (focus()) {
    case Focus::Shift: return format::fill(l.explainShift, format::number(p.shiftSemitones, 2, true, l.decimal));
    case Focus::Notes: {
        const unsigned mask = c.allowedNotes & 0xFFFu;
        if (mask == 0u || mask == 0xFFFu) return l.explainAllNotes;
        std::string names;
        for (int k = 0; k < 12; ++k)
            if (mask & (1u << k)) names += (names.empty() ? "" : ", ") + std::string(l.noteNames[k]);
        return format::fill(l.explainNotes, names);
    }
    case Focus::Zone: return format::fill(l.explainZone, format::number(c.snapMinSemitones, 2, false, l.decimal));
    case Focus::Snap: return format::fill(l.explainSnap, format::number(c.snapMaxSemitones, 2, false, l.decimal));
    case Focus::Smoothing: return format::fill(l.explainSmoothing, format::number(c.smoothingMs, 0, false, l.decimal));
    case Focus::Monotone:
        return c.monotoneMidi >= 0 ? format::fill(l.explainMonotone, noteName(c.monotoneMidi, l)) : l.explainMonotoneOff;
    case Focus::Intonation: return format::fill(l.explainIntonation, format::number(c.intonation, 2, false, l.decimal));
    case Focus::Syllable:
        return c.syllableGapMs > 0.0 ? format::fill(l.explainSyllable, format::number(c.syllableGapMs, 0, false, l.decimal))
                                     : l.explainSyllableOff;
    case Focus::Amount: return format::fill(l.explainAmount, format::number(100.0 * c.amount, 0, false, l.decimal));
    case Focus::Module: return current_.enabled ? l.explainModuleOn : l.explainModuleOff;
    case Focus::Correction: return p.correctionEnabled ? l.explainCorrectionOn : l.explainCorrectionOff;
    case Focus::None: break;
    }
    return std::string();
}

std::vector<Metric> PitchView::metrics(const PitchLabels& l) const {
    const PitchParams& p = current_.params;
    const PitchParams& q = initial_.params;
    const CorrectionParams& c = p.correction;
    const CorrectionParams& d = q.correction;
    const auto st = [&](double v) { return format::number(v, 2, true, l.decimal); };
    const auto times = [&](double v) { return "\xC3\x97" + format::number(v, 2, false, l.decimal); };
    const auto percent = [&](double v) { return format::fill(l.percent, format::number(100.0 * v, 0, false, l.decimal)); };
    std::vector<Metric> out;
    out.push_back({l.shift, format::withUnit(st(p.shiftSemitones), l.semitones),
                   q.shiftSemitones != p.shiftSemitones ? st(q.shiftSemitones) : std::string(), "pitch.shift"});
    if (!p.correctionEnabled || c.amount <= 0.0) {
        out.push_back({l.correction, l.off, "", p.correctionEnabled ? "correction.amount" : "correction.enabled"});
        return out;
    }
    if (c.monotoneMidi >= 0) {
        out.push_back({l.monotone, noteName(c.monotoneMidi, l),
                       d.monotoneMidi >= 0 && d.monotoneMidi != c.monotoneMidi ? noteName(d.monotoneMidi, l) : std::string(),
                       "correction.monotone"});
    } else {
        const unsigned mask = c.allowedNotes & 0xFFFu;
        std::string names;
        if (mask == 0u || mask == 0xFFFu) names = l.allNotes;
        else
            for (int k = 0; k < 12; ++k)
                if (mask & (1u << k)) names += (names.empty() ? "" : " ") + std::string(l.noteNames[k]);
        out.push_back({l.notes, names, "", "correction.notes"});
        out.push_back({l.intonation, times(c.intonation), d.intonation != c.intonation ? times(d.intonation) : std::string(),
                       "correction.intonation"});
    }
    if (c.amount < 0.995)
        out.push_back({l.amount, percent(c.amount), d.amount != c.amount ? percent(d.amount) : std::string(), "correction.amount"});
    return out;
}

std::string PitchView::description(const PitchLabels& l) const {
    if (!current_.enabled) return l.moduleOff;
    const PitchParams& p = current_.params;
    const CorrectionParams& c = p.correction;
    if (!p.correctionEnabled || c.amount <= 0.0) return l.keepText;
    return c.monotoneMidi >= 0 ? l.monotoneText : l.notesText;
}

ViewState PitchView::state() const noexcept {
    if (!current_.enabled) return ViewState::Inactive;
    if (lastVoiced_ < 0) return ViewState::NoSignal;
    return paused() ? ViewState::Paused : ViewState::Live;
}

bool PitchView::animating() const noexcept {
    const bool fading = focus_ != Focus::None && focusAge_ > kExplainSeconds && focusAge_ < kExplainSeconds + kFadeSeconds;
    return glide_ < kGlideSeconds || fading;
}

void PitchView::animate(double seconds) noexcept {
    if (seconds <= 0.0) return;
    glide_ = std::min(kGlideSeconds, glide_ + seconds);
    focusAge_ = std::min(kExplainSeconds + kFadeSeconds, focusAge_ + seconds);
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
    const CorrectionParams& cp = current_.params.correction;
    const bool correcting = current_.enabled && current_.params.correctionEnabled;
    const bool monotone = correcting && cp.monotoneMidi >= 0 && cp.amount > 0.0;
    const bool showNotes = correcting && cp.monotoneMidi < 0 && cp.amount > 0.0;
    const bool showZone = showNotes && cp.snapMinSemitones > 0.0;
    const bool showMean = correcting && cp.monotoneMidi < 0 && std::fabs(cp.intonation - 1.0) > 1e-3;

    // Explication du réglage qui vient de bouger : ce qu'il touche ressort, le reste s'estompe, sauf la trace du
    // preset enregistré (la référence de la comparaison).
    const double e = emphasis();
    const unsigned lit = e > 0.0 ? litElements(focus_) : ~0u;
    const auto styled = [&](Color color, unsigned element) {
        return (lit & element) ? color : format::scaleAlpha(color, 1.0 - 0.65 * e);
    };
    const auto boost = [&](unsigned element) { return e > 0.0 && (lit & element) ? e : 0.0; };
    const Color noteColor = styled(format::mix(t.axis, t.ink, 0.6 * boost(kNotes)), kNotes);
    const float noteWidth = 1.5f + static_cast<float>(boost(kNotes));
    // Détails montrés seulement le temps d'expliquer leur réglage, puis effacés avec l'explication : la zone
    // libre (zone libre, notes permises) et la hauteur moyenne (intonation). Le reste du temps, la vue s'en
    // tient à l'essentiel.
    const double zoneLevel = showZone && (focus_ == Focus::Zone || focus_ == Focus::Notes) ? e : 0.0;
    const double meanLevel = showMean && focus_ == Focus::Intonation ? e : 0.0;
    const Color zoneColor = format::scaleAlpha(t.zone, 3.0 * zoneLevel);
    const Color meanColor = format::scaleAlpha(t.ink, meanLevel);
    const float meanWidth = 1.5f;

    // --- Cadre commun : nom, état, légende, mesures, description ou explication du geste ---
    draw::FrameContent f;
    f.title = title_;
    f.selectable = selectable_;
    f.state = state();
    f.legend = {{l.frame.input, t.input, draw::kInputWidth, false},
                {l.frame.preset, t.initial, draw::kTraceWidth, false},
                {l.frame.current, t.current, draw::kLineWidth, false}};
    if (showNotes) f.legend.push_back({l.allowed, t.axis, 1.5f, false});
    if (monotone) f.legend.push_back({l.monotone, t.axis, 1.5f, false});
    if (zoneLevel > 0.0) f.legend.push_back({l.freeZone, format::scaleAlpha(t.zone, 3.0), 4.0f, false});
    if (meanLevel > 0.0) f.legend.push_back({l.mean, t.ink, meanWidth, true});
    f.metrics = metrics(l);
    f.highlight = focusId(focus());
    f.description = description(l);
    f.explanation = explanation(l);
    f.explanationAlpha = e;
    f.leftMargin = c.textWidth("Sol# 4") + 8.0f;
    f.rightMargin = c.textWidth("Sol#") + 8.0f;
    const draw::PlotArea area = draw::frame(c, t, l.frame, width, height, f);
    titleRight_ = area.titleRight;
    headerBottom_ = area.headerBottom;
    if (!area.visible) return;
    if (lastVoiced_ < 0) {
        draw::noSignal(c, t, l.frame, area);
        return;
    }
    const float left = area.left, right = area.right, top = area.top, bottom = area.bottom;
    const float lh = c.lineHeight();

    const long long end = viewEnd();
    const double span = visibleSeconds_ * sampleRate_;
    const long long start = end - static_cast<long long>(span);
    updateRange(start, end);
    const float lo = rangeLow_, hi = rangeHigh_;
    const auto X = [&](long long time) { return left + static_cast<float>((time - start) / span) * (right - left); };
    const auto Y = [&](double midi) { return bottom - static_cast<float>((midi - lo) / (hi - lo)) * (bottom - top); };
    const float semitone = (bottom - top) / (hi - lo);

    // Fond : un repère par octave (les do, nommés) ; les demi-tons, à peine marqués, seulement s'il y a la place.
    // Les notes qui comptent (notes permises) sont nommées à droite.
    for (int n = static_cast<int>(std::ceil(lo)); n <= static_cast<int>(std::floor(hi)); ++n) {
        const float y = Y(n);
        if (pitchClass(n) == 0) {
            c.line({left, y}, {right, y}, t.grid, 1.0f);
            c.text(left - 6.0f, y, noteName(n, l).c_str(), t.inkSecondary, Align::Right);
        } else if (semitone >= 6.0f) {
            c.line({left, y}, {right, y}, format::scaleAlpha(t.grid, 0.45), 1.0f);
        }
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
    if (zoneLevel > 0.0) {
        for (std::size_t k = 0; k < notes.size(); ++k) {
            const double below = k > 0 ? 0.5 * (notes[k].position - notes[k - 1].position) : 1e9;
            const double above = k + 1 < notes.size() ? 0.5 * (notes[k + 1].position - notes[k].position) : 1e9;
            const float y0 = Y(notes[k].position + std::min(zone, above));
            const float y1 = Y(notes[k].position - std::min(zone, below));
            c.fillRect(left, y0, right - left, y1 - y0, zoneColor);
        }
    }
    // Note visée en ce moment : la dernière sur laquelle la voix produite a été tenue (à moins d'un quart de
    // demi-ton ; les glissades de fin de syllabe ne comptent pas). Elle ressort des autres notes permises : on
    // distingue d'un coup d'œil la voix d'origine (gris) et la note visée.
    std::size_t held = notes.size();
    for (std::size_t i = count_; i-- > 0 && held == notes.size();) {
        const Sample& s = sample(i);
        if (s.time < start) break;
        if (!s.voiced || s.time > end) continue;
        const double produced = shownCurrent(s);
        for (std::size_t k = 0; k < notes.size(); ++k)
            if (std::fabs(notes[k].position - produced) < 0.25) held = k;
    }
    const Color heldColor = format::mix(noteColor, t.ink, 0.4);
    for (std::size_t k = 0; k < notes.size(); ++k) {
        const float y = Y(notes[k].position);
        c.line({left, y}, {right, y}, k == held ? heldColor : noteColor, k == held ? noteWidth + 0.75f : noteWidth);
    }
    c.resetClip();
    float minGap = 1e9f;
    for (std::size_t k = 1; k < notes.size(); ++k)
        minGap = std::min(minGap, semitone * static_cast<float>(notes[k].position - notes[k - 1].position));
    if (minGap >= 1.05f * lh)
        for (std::size_t k = 0; k < notes.size(); ++k) {
            const float y = Y(notes[k].position);
            if (y >= top && y <= bottom)
                c.text(right + 6.0f, y, l.noteNames[pitchClass(notes[k].note)], k == held ? t.ink : styled(t.inkSecondary, kNotes),
                       Align::Left);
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
    // Un liseré de la couleur du fond (halo) détache un trait de ce qu'il croise.
    const auto curve = [&](auto value, bool voicedOnly, bool (*keep)(const Sample&), Color color, float lineWidth,
                           bool dashed, bool halo = false) {
        points.clear();
        long long previous = -1;
        const auto flush = [&] {
            if (points.size() >= 2) {
                if (halo) c.polyline(points.data(), points.size(), t.surface, lineWidth + Theme::kHalo, false);
                c.polyline(points.data(), points.size(), color, lineWidth, dashed);
            }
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
    if (meanLevel > 0.0)
        curve([this](const Sample& s) { return shownMean(s); }, false, withMean, meanColor, meanWidth, true);
    // Ordre : voix d'origine (avec son liseré), liseré du trait vif, trace du preset, trait vif. Le liseré du trait
    // vif coupe la voix d'origine et les lignes de notes, mais passe sous la trace, qui reste visible autour de lui.
    curve([](const Sample& s) { return s.input; }, true, always, styled(t.input, kInput), draw::kInputWidth, false, true);
    curve([this](const Sample& s) { return shownCurrent(s); }, true, always, t.surface, draw::kLineWidth + Theme::kHalo, false);
    curve([this](const Sample& s) { return shownInitial(s); }, true, always, t.initial, draw::kTraceWidth, false);
    // Dans sa trace, le trait vif garde un liseré étroit : il se détache du bleu sombre, la trace reste visible
    // de part et d'autre.
    curve([this](const Sample& s) { return shownCurrent(s); }, true, always, t.surface, draw::kLineWidth + 1.5f, false);
    curve([this](const Sample& s) { return shownCurrent(s); }, true, always, styled(t.current, kCurrent), draw::kLineWidth, false);
    c.resetClip();

    // --- Axe du temps : une graduation par seconde, chiffrée toutes les deux secondes ---
    c.line({left, bottom}, {right, bottom}, t.axis, 1.0f);
    const float ty = bottom + 6.0f + 0.5f * lh;
    for (int k = 1; k <= static_cast<int>(visibleSeconds_); ++k) {
        const float x = X(end - static_cast<long long>(k * sampleRate_));
        if (x < left - 0.5f) break;
        c.line({x, bottom}, {x, bottom + 4.0f}, t.axis, 1.0f);
        const std::string label = secondsText(-k, 0, l);
        const float half = 0.5f * c.textWidth(label.c_str());
        if (k % 2 == 0 && x - half >= left) c.text(x, ty, label.c_str(), t.inkSecondary, Align::Center);
    }
    if (f.state == ViewState::Inactive) draw::dim(c, t, area);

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
    const auto value = [&](double v) { return s.voiced ? pitchText(v, l) : std::string(l.unvoiced); };
    if (s.voiced) {
        c.dot({x, Y(s.input)}, 3.5f, t.input);
        c.dot({x, Y(shownInitial(s))}, 4.5f, t.initial);
        c.dot({x, Y(shownCurrent(s))}, 3.5f, t.current);
    }
    draw::tooltip(c, t, pointerX_, pointerY_, width, top, bottom,
                  secondsText(static_cast<double>(s.time - end) / sampleRate_, 1, l),
                  {{std::string(l.frame.input) + l.colon + value(s.input), t.input, draw::kInputWidth},
                   {std::string(l.frame.preset) + l.colon + value(s.initial), t.initial, draw::kTraceWidth},
                   {std::string(l.frame.current) + l.colon + value(s.current), t.current, draw::kLineWidth}});
}

}  // namespace kbve::viz
