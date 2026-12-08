#include "kbve/viz/PitchScreen.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "ScreenStyle.h"
#include "kbve/Pitch.h"

namespace kbve::viz {

using namespace screen;

namespace {

// Ce que montre l'écran, pour dire ce qu'un réglage touche (comme dans PitchView).
enum Element : unsigned { kInputCurve = 1, kCurrentCurve = 2, kNotes = 4, kZone = 8, kMean = 16 };

/// Ce que montre chaque réglage : ces éléments ressortent pendant son explication, les autres s'estompent.
unsigned litElements(PitchView::Focus focus) {
    using F = PitchView::Focus;
    switch (focus) {
    case F::Shift: return kInputCurve | kCurrentCurve | kNotes;  // l'écart entre la voix qui entre et la voix produite
    case F::Notes: return kNotes | kZone | kCurrentCurve;
    case F::Zone: return kZone | kNotes | kCurrentCurve;
    case F::Snap: return kNotes | kCurrentCurve;
    case F::Smoothing: return kCurrentCurve;
    case F::Monotone: return kNotes | kCurrentCurve;
    case F::Intonation: return kMean | kCurrentCurve | kInputCurve;
    case F::Syllable: return kInputCurve | kCurrentCurve;  // les coupures de la voix qui entre
    case F::Amount: return kInputCurve | kCurrentCurve | kNotes;
    case F::Module: return kInputCurve | kCurrentCurve;
    case F::Correction: return kInputCurve | kCurrentCurve | kNotes;
    case F::None: break;
    }
    return ~0u;
}

/// La correction agit : module actif, correction active, dosage non nul.
bool correcting(const PitchSettings& s) {
    return s.enabled && s.params.correctionEnabled && s.params.correction.amount > 0.0;
}

int pitchClass(int midi) {
    return ((midi % 12) + 12) % 12;
}

/// La note est permise (masque vide ou plein : toutes).
bool allowedNote(unsigned mask, int midi) {
    mask &= 0xFFFu;
    return mask == 0u || (mask & (1u << pitchClass(midi))) != 0u;
}

/// « Ré 3 » : nom de la note et octave (do 4 = MIDI 60), comme dans la fenêtre des réglages.
std::string noteName(int midi, const PitchLabels& l) {
    const int pc = pitchClass(midi);
    return std::string(l.noteNames[pc]) + " " + std::to_string((midi - pc) / 12 - 1);
}

/// Avancée d'une glissade (0..1) : départ vif, arrivée douce.
float ease(double t) {
    const double rest = 1.0 - std::clamp(t, 0.0, 1.0);
    return static_cast<float>(1.0 - rest * rest * rest);
}

}  // namespace

void PitchScreen::prepare(double sampleRate) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    detector_.prepare(sampleRate_, Pitch::kMinHz, Pitch::kMaxHz, Pitch::kHop);
    // Deux traversées de la bande : figée, elle montre la précédente pendant que la suivante s'écrit.
    model_.prepare(sampleRate_, 2.0 * LiveBand::kSweepSeconds);
    next_ = -1;
    voiced_ = false;
    seen_ = model_.revision();
    fromLow_ = toLow_ = 48.0f;
    fromHigh_ = toHigh_ = 72.0f;
    rangeAge_ = kRangeSeconds;
}

void PitchScreen::push(const float* samples, std::size_t count, long long end) {
    if (count == 0) return;
    const long long start = end - static_cast<long long>(count);
    if (start != next_) detector_.reset();  // discontinuité : l'analyse repart de zéro
    // Même conversion que le module : la fréquence du la 4 des réglages en cours.
    const double reference = current_.params.correction.referenceHz > 0.0 ? current_.params.correction.referenceHz : 440.0;
    for (std::size_t i = 0; i < count; ++i) {
        PitchDetector::Estimate e;
        if (!detector_.push(samples[i], start + static_cast<long long>(i), e)) continue;
        const double midi = e.voiced ? 69.0 + 12.0 * std::log2(sampleRate_ / e.periodSamples / reference) : 0.0;
        model_.push(PitchFrame{e.centerTime, e.voiced, midi, 0.0});
    }
    next_ = end;
}

void PitchScreen::setSettings(const PitchSettings& current, const PitchSettings& initial) {
    current_ = current;
    model_.setSettings(current, initial);
}

float PitchScreen::low() const noexcept {
    return fromLow_ + (toLow_ - fromLow_) * ease(rangeAge_ / kRangeSeconds);
}

float PitchScreen::high() const noexcept {
    return fromHigh_ + (toHigh_ - fromHigh_) * ease(rangeAge_ / kRangeSeconds);
}

bool PitchScreen::update(const LiveBand& band, double seconds, bool frozen) {
    model_.animate(seconds);
    if (frozen) model_.finishGlide();
    bool redraw = model_.revision() != seen_ || model_.animating();
    seen_ = model_.revision();
    if (rangeAge_ < kRangeSeconds) {
        rangeAge_ = frozen ? kRangeSeconds : std::min(kRangeSeconds, rangeAge_ + std::max(0.0, seconds));
        redraw = true;
    }

    // Notes occupées par ce qui est montré : la voix qui entre et les voix produites (à leur forme d'arrivée, pour que
    // l'échelle ne suive pas une glissade), et la note du monocorde.
    const bool wasVoiced = voiced_;
    voiced_ = false;
    double lo = 1e9, hi = -1e9;
    long long begin = 0, end = 0;
    if (band.shown(begin, end)) {
        const bool differ = model_.settingsDiffer();
        for (std::size_t i = model_.size(); i-- > 0;) {
            const PitchView::Sample& s = model_.sample(i);
            if (s.time < begin) break;
            if (s.time >= end || !s.voiced) continue;
            voiced_ = true;
            lo = std::min({lo, s.input, s.current});
            hi = std::max({hi, s.input, s.current});
            if (differ) {
                lo = std::min(lo, s.initial);
                hi = std::max(hi, s.initial);
            }
        }
    }
    if (voiced_) {
        const CorrectionParams& cp = current_.params.correction;
        if (correcting(current_) && cp.monotoneMidi >= 0) {
            lo = std::min(lo, static_cast<double>(cp.monotoneMidi));
            hi = std::max(hi, static_cast<double>(cp.monotoneMidi));
        }
        float low = std::floor(static_cast<float>(lo)) - 1.0f;
        float high = std::ceil(static_cast<float>(hi)) + 1.0f;
        if (high - low < kMinSpan) {
            low = std::floor(0.5f * (low + high) - 0.5f * kMinSpan);
            high = low + kMinSpan;
        }
        // L'échelle ne bouge que si la voix en sort, ou si elle est devenue bien trop large : pas de va-et-vient. Elle
        // garde alors un demi-ton de marge de chaque côté.
        const bool outside = low < toLow_ || high > toHigh_;
        const bool wide = high - low < 0.5f * (toHigh_ - toLow_);
        if (outside || wide) {
            fromLow_ = this->low();
            fromHigh_ = this->high();
            toLow_ = low - 1.0f;
            toHigh_ = high + 1.0f;
            rangeAge_ = frozen ? kRangeSeconds : 0.0;
            redraw = true;
        }
    }
    return redraw || voiced_ != wasVoiced;
}

void PitchScreen::draw(Canvas& c, Rect area, const LiveBand& band, const Labels& labels, const PitchLabels& names) const {
    const bool dimmed = !current_.enabled;
    const float lo = low(), hi = high();
    const float top = area.y + 30.0f, bottom = area.y + area.h - 10.0f;  // le haut garde la place des noms des courbes
    if (bottom - top < 8.0f || hi <= lo) return;
    const float perNote = (bottom - top) / (hi - lo);
    const auto yOf = [&](double midi) { return bottom - static_cast<float>(midi - static_cast<double>(lo)) * perNote; };

    // Le réglage expliqué : ce qu'il touche ressort, le reste s'estompe.
    const PitchView::Focus focus = model_.focus();
    const float emphasis = static_cast<float>(model_.emphasis());
    const unsigned lit = litElements(focus);
    const auto weight = [&](unsigned element) {
        if (focus == PitchView::Focus::None) return 1.0f;
        return (lit & element) != 0u ? 1.0f + 0.8f * emphasis : 1.0f - 0.65f * emphasis;
    };

    const CorrectionParams& cp = current_.params.correction;
    const bool correction = correcting(current_);
    const bool monotone = correction && cp.monotoneMidi >= 0;
    const unsigned mask = cp.allowedNotes & 0xFFFu;
    const bool everyNote = mask == 0u || mask == 0xFFFu;
    std::vector<std::pair<float, std::string>> noteLabels;

    if (voiced_) {
        // La zone libre autour des notes permises, quand on la règle (ou les notes).
        const bool zone = correction && !monotone && emphasis > 0.0f &&
                          (focus == PitchView::Focus::Zone || focus == PitchView::Focus::Notes);
        for (int n = static_cast<int>(std::ceil(lo)); n <= static_cast<int>(std::floor(hi)); ++n) {
            const float y = std::round(yOf(n)) + 0.5f;
            if (y < top - 0.5f || y > bottom + 0.5f) continue;
            const bool note = correction && !monotone && allowedNote(mask, n);
            const bool octave = pitchClass(n) == 0;
            if (zone && note) {
                const float z0 = std::max(top, yOf(n + cp.snapMinSemitones)), z1 = std::min(bottom, yOf(n - cp.snapMinSemitones));
                if (z1 > z0) c.fillRect(area.x, z0, area.w, z1 - z0, shade(kTuned, 0.08f * emphasis, dimmed));
            }
            if (note) {
                const float alpha = (everyNote ? 0.12f : 0.24f) * weight(kNotes);
                c.line({area.x, y}, {area.x + area.w, y}, shade(kTuned, alpha, dimmed), 1.0f);
            } else if (octave) {
                c.line({area.x, y}, {area.x + area.w, y}, shade(kGrid, 1.0f, dimmed), 1.0f);
            } else {
                continue;
            }
            if (octave || (note && perNote >= 14.0f && !everyNote)) noteLabels.emplace_back(y, noteName(n, names));
        }
        if (monotone) {
            const float y = std::round(yOf(cp.monotoneMidi)) + 0.5f;
            if (y >= top - 0.5f && y <= bottom + 0.5f) {
                c.line({area.x, y}, {area.x + area.w, y}, shade(kTuned, 0.6f * weight(kNotes), dimmed), 1.5f);
                noteLabels.emplace_back(y, labels.monotone + " " + noteName(cp.monotoneMidi, names));
            }
        }
    }

    long long begin = 0, end = 0;
    if (voiced_ && band.shown(begin, end)) {
        // La hauteur moyenne, quand l'intonation en écarte la voix (ou qu'on la règle) : la référence de ses écarts.
        if (correction && !monotone && (cp.intonation != 1.0 || focus == PitchView::Focus::Intonation)) {
            std::vector<Point> mean;
            float lastX = -1e9f;
            const auto flushMean = [&] {
                if (mean.size() >= 2) c.polyline(mean.data(), mean.size(), shade(kTuned, 0.4f * weight(kMean), dimmed), 1.2f, true);
                mean.clear();
            };
            for (std::size_t i = 0; i < model_.size(); ++i) {
                const PitchView::Sample& s = model_.sample(i);
                if (s.time < begin || s.time >= end) continue;
                const float x = band.x(static_cast<double>(s.time), area);
                if (x < lastX || !s.hasMean) flushMean();  // une traversée qui recommence à gauche
                lastX = x;
                if (s.hasMean) mean.push_back({x, std::clamp(yOf(model_.shownMean(s)), top, bottom)});
            }
            flushMean();
        }

        // Les courbes, par passages voisés : le preset (s'il diffère) dessous, la voix qui entre, la voix produite.
        const bool differ = model_.settingsDiffer();
        std::vector<Point> input, current, preset;
        const auto flush = [&] {
            if (preset.size() >= 2) c.polyline(preset.data(), preset.size(), shade(kOutput, 0.5f, dimmed), 1.4f, true);
            if (input.size() >= 2) c.polyline(input.data(), input.size(), shade(kInput, std::min(1.0f, 0.85f * weight(kInputCurve)), dimmed), 1.6f);
            glowing(c, current, kOutput, 2.0f, 7.0f, std::min(1.0f, weight(kCurrentCurve)), dimmed);
            input.clear();
            current.clear();
            preset.clear();
        };
        float lastX = -1e9f;
        long long lastTime = -1;
        const long long hole = 3 * static_cast<long long>(Pitch::kHop);  // plus d'écart : une coupure regroupée
        for (std::size_t i = 0; i < model_.size(); ++i) {
            const PitchView::Sample& s = model_.sample(i);
            if (s.time < begin || s.time >= end) continue;
            const float x = band.x(static_cast<double>(s.time), area);
            if (!s.voiced || x < lastX || (lastTime >= 0 && s.time - lastTime > hole)) flush();
            lastX = x;
            lastTime = s.time;
            if (!s.voiced) continue;
            input.push_back({x, std::clamp(yOf(s.input), top, bottom)});
            current.push_back({x, std::clamp(yOf(model_.shownCurrent(s)), top, bottom)});
            if (differ) preset.push_back({x, std::clamp(yOf(model_.shownInitial(s)), top, bottom)});
        }
        flush();
    }

    // Le curseur de la bande, prolongé ici : la hauteur s'écrit au même temps que le niveau.
    if (!band.frozen() && band.cursor() >= 0.0) {
        const float x = band.x(band.cursor(), area);
        c.line({x, area.y + 2.0f}, {x, area.y + area.h - 2.0f}, shade(kMark, 0.3f, false), 1.0f);
    }

    // Noms des notes, à gauche, détachés des courbes.
    for (const auto& [y, name] : noteLabels) {
        if (y < top + 2.0f) continue;
        const float w = c.textWidth(name.c_str(), TextStyle::Tiny);
        roundedRect(c, area.x + 6.0f, y - 7.0f, w + 10.0f, 14.0f, 3.0f, shade(kPill, 1.0f, dimmed));
        c.text(area.x + 11.0f, y, name.c_str(), shade(kInput, 0.8f, dimmed), Align::Left, TextStyle::Tiny);
    }

    // Noms des courbes, à leur couleur (sans voix, l'hôte écrit à la place ce que l'écran attend).
    if (!voiced_) return;
    std::vector<std::pair<const std::string*, Color>> parts{{&labels.input, kInput}, {&labels.current, kOutput}};
    if (model_.settingsDiffer()) parts.push_back({&labels.preset, Color{0xF0, 0xB4, 0x3C, 150}});
    if (correction && !monotone) parts.push_back({&labels.notes, kTuned});
    laneLabel(c, area.x + 12.0f, area.y + 16.0f, parts, dimmed);
}

}  // namespace kbve::viz
