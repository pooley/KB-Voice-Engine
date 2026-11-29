#include "kbve/viz/PresetView.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "Draw.h"
#include "Format.h"
#include "kbve/Parameters.h"

namespace kbve::viz {

namespace {
constexpr double kAverageSeconds = 0.3;  // moyenne des niveaux lissée sur 300 ms
constexpr double kPeakFallDbPerSecond = 20.0;
constexpr double kSilenceDb = -50.0;     // entrée sous ce niveau : pas de voix
constexpr double kPauseSeconds = 1.0;
// Modules dans l'ordre du traitement ; la correction (réglages « correction. ») suit la hauteur.
constexpr const char* kModules[] = {"pitch",      "correction", "compressor", "filter",  "ringmod", "resonator",
                                    "saturator",  "bitcrusher", "band",       "delay",   "reverb"};

double toDb(double amplitude) {
    return 20.0 * std::log10(amplitude + 1e-12);
}

bool startsWith(const char* s, const std::string& prefix) {
    return std::strncmp(s, prefix.c_str(), prefix.size()) == 0 && s[prefix.size()] == '.';
}

/// Module d'un réglage (« pitch » pour « pitch.shift »).
std::string moduleOf(const char* id) {
    const char* dot = std::strchr(id, '.');
    return dot ? std::string(id, static_cast<std::size_t>(dot - id)) : std::string(id);
}

bool enabled(const EngineParams& e, const std::string& module) {
    const Parameter* p = findParameter((module + ".enabled").c_str());
    const bool on = p != nullptr && p->get(e) >= 0.5;
    return module == "correction" ? on && e.pitchEnabled : on;
}

/// Le module diffère-t-il entre les deux jeux de réglages ?
bool differs(const EngineParams& a, const EngineParams& b, const std::string& module) {
    for (const Parameter& p : parameters())
        if (startsWith(p.id, module) && std::fabs(p.get(a) - p.get(b)) > 1e-9) return true;
    return false;
}

/// « 6 kHz », « 420 Hz ».
std::string frequency(double hz, char decimal) {
    return hz >= 1000.0 ? format::withUnit(format::number(hz / 1000.0, 1, false, decimal), "kHz")
                        : format::withUnit(format::number(hz, 0, false, decimal), "Hz");
}

/// Lignes d'au plus `width` pixels, coupées aux espaces ; au-delà de `maxLines`, la dernière est raccourcie.
std::vector<std::string> wrap(Canvas& c, const std::string& text, float width, TextStyle style, std::size_t maxLines) {
    std::vector<std::string> lines;
    std::string line;
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t end = text.find(' ', start);
        if (end == std::string::npos) end = text.size();
        const std::string word = text.substr(start, end - start);
        const std::string candidate = line.empty() ? word : line + " " + word;
        if (!line.empty() && c.textWidth(candidate.c_str(), style) > width) {
            lines.push_back(line);
            line = word;
        } else {
            line = candidate;
        }
        start = end + 1;
    }
    if (!line.empty()) lines.push_back(line);
    if (lines.size() > maxLines) {
        std::string rest = lines[maxLines - 1];
        for (std::size_t k = maxLines; k < lines.size(); ++k) rest += " " + lines[k];
        lines.resize(maxLines);
        lines.back() = draw::truncate(c, rest, width, style);
    }
    return lines;
}
}  // namespace

void PresetView::prepare(double sampleRate, int channels) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    channels_ = std::max(1, channels);
    hadSignal_ = false;
    inputSquare_ = outputSquare_ = 0.0;
    inputPeakDb_ = outputPeakDb_ = -1e9;
    inputHold_ = outputHold_ = kHoldSeconds;
    silentFor_ = 0.0;
    ++revision_;
}

void PresetView::setPreset(const PresetInfo& preset) {
    if (preset.name == preset_.name && preset.family == preset_.family && preset.description == preset_.description &&
        preset.modified == preset_.modified)
        return;
    preset_ = preset;
    ++revision_;
}

void PresetView::setQuick(const QuickInfo& quick) {
    if (quick.intensity == quick_.intensity && quick.pitch == quick_.pitch && quick.volume == quick_.volume) return;
    quick_ = quick;
    ++revision_;
}

void PresetView::setSettings(const EngineParams& current, const EngineParams& reference) {
    // Un seul réglage a bougé, preset inchangé : c'est un geste, la pastille de son module est soulignée.
    bool referenceChanged = false, changed = false;
    const Parameter* moved = nullptr;
    int count = 0;
    for (const Parameter& p : parameters()) {
        referenceChanged = referenceChanged || p.get(reference) != p.get(reference_);
        if (p.get(current) != p.get(current_)) {
            moved = &p;
            ++count;
        }
    }
    changed = referenceChanged || count > 0;
    if (!referenceChanged && count == 1) {
        gestureModule_ = moduleOf(moved->id);
        gestureAge_ = 0.0;
    } else if (changed) {
        gestureModule_.clear();
    }
    current_ = current;
    reference_ = reference;
    if (changed) ++revision_;
}

void PresetView::setFilterEnabled(bool enabled) {
    if (enabled == filterEnabled_) return;
    filterEnabled_ = enabled;
    ++revision_;
}

void PresetView::pushLevels(const LevelFrame& level) noexcept {
    if (level.samples <= 0) return;
    const double seconds = static_cast<double>(level.samples) / (static_cast<double>(channels_) * sampleRate_);
    const double alpha = 1.0 - std::exp(-seconds / kAverageSeconds);
    const double inSquare = level.inputSquares / level.samples, outSquare = level.outputSquares / level.samples;
    inputSquare_ += alpha * (inSquare - inputSquare_);
    outputSquare_ += alpha * (outSquare - outputSquare_);
    const double inPeak = toDb(level.inputPeak), outPeak = toDb(level.outputPeak);
    if (inPeak >= inputPeakDb_) {
        inputPeakDb_ = inPeak;
        inputHold_ = 0.0;
    }
    if (outPeak >= outputPeakDb_) {
        outputPeakDb_ = outPeak;
        outputHold_ = 0.0;
    }
    const bool voice = 10.0 * std::log10(inSquare + 1e-24) > kSilenceDb;
    hadSignal_ = hadSignal_ || voice;
    silentFor_ = voice ? 0.0 : silentFor_ + seconds;
    ++revision_;
}

void PresetView::animate(double seconds) noexcept {
    if (seconds <= 0.0) return;
    const bool gestureBefore = gestureAge_ < kExplainSeconds;
    gestureAge_ = std::min(kExplainSeconds, gestureAge_ + seconds);
    if (gestureBefore && gestureAge_ >= kExplainSeconds) ++revision_;
    for (auto [peak, hold] : {std::pair<double*, double*>{&inputPeakDb_, &inputHold_}, {&outputPeakDb_, &outputHold_}}) {
        *hold += seconds;
        if (*hold > kHoldSeconds && *peak > kFloorDb - 10.0) {
            *peak -= kPeakFallDbPerSecond * seconds;
            ++revision_;
        }
    }
}

void PresetView::setPointer(bool inside, float x, float y) noexcept {
    pointerInside_ = inside;
    pointerX_ = x;
    pointerY_ = y;
}

bool PresetView::animating() const noexcept {
    return gestureAge_ < kExplainSeconds || inputHold_ <= kHoldSeconds || outputHold_ <= kHoldSeconds ||
           inputPeakDb_ > kFloorDb - 10.0 || outputPeakDb_ > kFloorDb - 10.0;
}

ViewState PresetView::state() const noexcept {
    if (!filterEnabled_) return ViewState::Inactive;
    if (!hadSignal_) return ViewState::NoSignal;
    return silentFor_ > kPauseSeconds ? ViewState::Paused : ViewState::Live;
}

double PresetView::inputAverageDb() const noexcept {
    return hadSignal_ ? 10.0 * std::log10(inputSquare_ + 1e-24) : -1e9;
}

double PresetView::outputAverageDb() const noexcept {
    return hadSignal_ ? 10.0 * std::log10(outputSquare_ + 1e-24) : -1e9;
}

std::vector<PresetView::Chip> PresetView::chips(const PresetLabels& l) const {
    const EngineParams& e = current_;
    const auto name = [&](const std::string& module) {
        const std::string id = module + ".enabled";
        const char* text = l.parameterName ? l.parameterName(id.c_str()) : nullptr;
        return std::string(text ? text : id.c_str());
    };
    const auto num = [&](double v, int decimals, bool sign = false) { return format::number(v, decimals, sign, l.decimal); };
    std::vector<Chip> out;
    for (const char* module : kModules) {
        if (!enabled(e, module)) continue;
        const std::string m = module;
        std::string value;
        if (m == "pitch") {
            value = format::withUnit(num(e.pitch.shiftSemitones, 2, true), l.semitones);
        } else if (m == "correction") {
            const CorrectionParams& c = e.pitch.correction;
            if (c.monotoneMidi >= 0) {
                const int pc = ((c.monotoneMidi % 12) + 12) % 12;
                value = std::string(l.noteNames[pc]) + " " + std::to_string(c.monotoneMidi / 12 - 1);
            } else if (c.amount > 0.0) {
                const unsigned mask = c.allowedNotes & 0xFFFu;
                if (mask == 0u || mask == 0xFFFu) value = l.allNotes;
                else
                    for (int k = 0; k < 12; ++k)
                        if (mask & (1u << k)) value += (value.empty() ? "" : " ") + std::string(l.noteNames[k]);
            } else {
                value = std::string(l.intonation) + " \xC3\x97" + num(c.intonation, 2);
            }
        } else if (m == "compressor") {
            value = format::fill(l.percent, num(100.0 * e.compressor.amount, 0));
        } else if (m == "filter") {
            value = frequency(e.filter.frequencyHz, l.decimal);
        } else if (m == "ringmod") {
            value = e.ringModulator.trackRatio > 0.0 ? "\xC3\x97" + num(e.ringModulator.trackRatio, 2)
                                                     : frequency(e.ringModulator.frequencyHz, l.decimal);
        } else if (m == "resonator") {
            value = frequency(e.resonator.frequencyHz, l.decimal);
        } else if (m == "saturator") {
            value = format::withUnit(num(e.saturator.driveDb, 0), "dB");
        } else if (m == "bitcrusher") {
            value = frequency(e.bitcrusher.rateHz, l.decimal) + " \xC2\xB7 " + format::withUnit(num(e.bitcrusher.bits, 1), "bits");
        } else if (m == "band") {
            value = frequency(e.bandFilter.lowHz, l.decimal) + "\xE2\x80\x93" + frequency(e.bandFilter.highHz, l.decimal);
        } else if (m == "delay") {
            value = format::withUnit(num(e.delay.timeMs, 0), "ms");
        } else if (m == "reverb") {
            value = format::withUnit(num(e.reverb.decaySeconds, 1), "s");
        }
        out.push_back({m, name(m), value, differs(current_, reference_, m)});
    }
    return out;
}

std::string PresetView::moduleAt(float x, float y) const {
    for (const Box& b : boxes_)
        if (x >= b.x && x <= b.x + b.w && y >= b.y && y <= b.y + b.h) return b.module;
    return std::string();
}

bool PresetView::revertHit(float x, float y) const noexcept {
    return revertBox_.w > 0.0f && x >= revertBox_.x && x <= revertBox_.x + revertBox_.w && y >= revertBox_.y &&
           y <= revertBox_.y + revertBox_.h;
}

void PresetView::moveFocus(int step) noexcept {
    const int n = static_cast<int>(boxes_.size());
    if (n == 0) {
        focus_ = -1;
    } else if (focus_ < 0) {
        focus_ = step < 0 ? n - 1 : 0;
    } else {
        focus_ = ((focus_ + step) % n + n) % n;
    }
    ++revision_;
}

std::string PresetView::focusedModule() const {
    return focus_ >= 0 && focus_ < static_cast<int>(boxes_.size()) ? boxes_[static_cast<std::size_t>(focus_)].module
                                                                   : std::string();
}

std::string PresetView::summary(const PresetLabels& l) const {
    std::string s = preset_.name;
    if (!preset_.family.empty()) s += ", " + preset_.family;
    if (preset_.modified) s += ", " + std::string(l.modified);
    s += ". ";
    if (!filterEnabled_) s += std::string(l.filterOff) + " ";
    else if (!preset_.description.empty()) s += preset_.description + " ";
    s += std::string(l.chain) + l.colon;
    const std::vector<Chip> list = chips(l);
    if (list.empty()) s += l.noModule;
    for (std::size_t k = 0; k < list.size(); ++k) {
        s += (k ? ", " : "") + list[k].name + " " + list[k].value;
        if (list[k].retouched) s += " (" + std::string(l.retouched) + ")";
    }
    s += ". ";
    const auto level = [&](double average, double peak) {
        return average < kFloorDb ? std::string("\xE2\x80\x94")
                                  : format::withUnit(format::number(average, 0, false, l.decimal), "dB") + " / " +
                                        format::withUnit(format::number(peak, 0, false, l.decimal), "dB");
    };
    s += std::string(l.levels) + l.colon + l.input + " " + level(inputAverageDb(), inputPeakDb_) + ", " + l.output + " " +
         level(outputAverageDb(), outputPeakDb_) + ".";
    return s;
}

void PresetView::draw(Canvas& c, float width, float height, const Theme& t, const PresetLabels& l) {
    // En-tête commun : nom de la vue (choix de la vue), état.
    draw::FrameContent f;
    f.title = title_;
    f.selectable = selectable_;
    f.state = state();
    const draw::PlotArea area = draw::frame(c, t, l.frame, width, height, f);
    titleRight_ = area.titleRight;
    headerBottom_ = area.headerBottom;
    boxes_.clear();
    revertBox_ = Box();

    const float pad = draw::kPad, right = width - pad, bottom = height - pad;
    const float lhTitle = c.lineHeight(TextStyle::Title), lhLabel = c.lineHeight(TextStyle::Label);
    const float lhBody = c.lineHeight(TextStyle::Body), lhValue = c.lineHeight(TextStyle::Value);
    const float textWidth = right - pad;

    // Pastilles : disposition d'abord (combien de rangées), dessin ensuite.
    const std::vector<Chip> list = chips(l);
    const float chipH = lhValue + 8.0f, chipGap = 6.0f;
    const char* arrow = "\xE2\x80\xBA";
    const float arrowW = c.textWidth(arrow, TextStyle::Label) + 2.0f * chipGap;
    struct Placed {
        float x, row, w;
    };
    std::vector<Placed> placed;
    {
        float x = pad, row = 0.0f;
        for (const Chip& chip : list) {
            const float w = std::min(textWidth, 16.0f + c.textWidth((chip.name + " ").c_str(), TextStyle::Label) +
                                                   c.textWidth(chip.value.c_str(), TextStyle::Value) + (chip.retouched ? 8.0f : 0.0f));
            if (x > pad && x + w > right) {
                x = pad;
                row += 1.0f;
            }
            placed.push_back({x, row, w});
            x += w + arrowW;
        }
    }
    const int rows = placed.empty() ? 1 : static_cast<int>(placed.back().row) + 1;

    // Place : identité, chaîne et niveaux d'abord ; puis la description, les réglages rapides, l'échelle.
    const std::string description = filterEnabled_ ? preset_.description : std::string(l.filterOff);
    const bool quickShown = std::fabs(quick_.intensity - 100.0) > 1e-6 || std::fabs(quick_.pitch) > 1e-6 || std::fabs(quick_.volume) > 1e-6;
    const float identityH = lhTitle + lhLabel + 6.0f;
    const float chainH = lhLabel + 4.0f + static_cast<float>(rows) * (chipH + chipGap);
    const float meterRow = std::max(lhLabel, 10.0f) + 6.0f;
    const float levelsH = lhLabel + 4.0f + 2.0f * meterRow;
    float room = bottom - (headerBottom_ + 2.0f) - identityH - chainH - levelsH;
    std::size_t descLines = 0;
    bool quickLine = false, scaleLine = false;
    const std::vector<std::string> descText = description.empty() ? std::vector<std::string>()
                                                                  : wrap(c, description, textWidth, TextStyle::Body, 2);
    if (!descText.empty() && room >= lhBody + 6.0f) {
        descLines = 1;
        room -= lhBody + 6.0f;
    }
    if (quickShown && room >= lhLabel + 6.0f) {
        quickLine = true;
        room -= lhLabel + 6.0f;
    }
    if (descText.size() > 1 && descLines == 1 && room >= lhBody) {
        descLines = 2;
        room -= lhBody;
    }
    if (room >= lhLabel + 2.0f) scaleLine = true;

    float y = headerBottom_ + 2.0f;
    // 1. Identité.
    c.text(pad, y + 0.5f * lhTitle, draw::truncate(c, preset_.name, textWidth, TextStyle::Title).c_str(), t.ink, Align::Left,
           TextStyle::Title);
    y += lhTitle + 2.0f;
    {
        float x = pad;
        const float mid = y + 0.5f * lhLabel;
        const std::string family = preset_.family;
        c.text(x, mid, family.c_str(), t.inkSecondary, Align::Left, TextStyle::Label);
        x += c.textWidth(family.c_str(), TextStyle::Label);
        if (preset_.modified) {
            const std::string mark = std::string(family.empty() ? "" : " \xC2\xB7 ") + l.modified;
            c.text(x, mid, mark.c_str(), t.ink, Align::Left, TextStyle::Label);
            x += c.textWidth(mark.c_str(), TextStyle::Label) + 10.0f;
            const float w = c.textWidth(l.revert, TextStyle::Label);
            if (x + w <= right) {
                c.text(x, mid, l.revert, t.current, Align::Left, TextStyle::Label);
                c.line({x, mid + 0.5f * lhLabel - 1.0f}, {x + w, mid + 0.5f * lhLabel - 1.0f}, format::scaleAlpha(t.current, 0.6), 1.0f);
                revertBox_ = {std::string(), x - 2.0f, mid - 0.5f * lhLabel - 2.0f, w + 4.0f, lhLabel + 4.0f};
            }
        }
        y += lhLabel + 4.0f;
    }
    // 2. Ce qu'on entend.
    for (std::size_t k = 0; k < descLines; ++k) {
        c.text(pad, y + 0.5f * lhBody, descText[k].c_str(), format::mix(t.inkSecondary, t.ink, 0.35), Align::Left);
        y += lhBody;
    }
    if (descLines > 0) y += 6.0f;

    // 3. La chaîne.
    c.text(pad, y + 0.5f * lhLabel, l.chain, t.inkSecondary, Align::Left, TextStyle::Label);
    y += lhLabel + 4.0f;
    const float chainTop = y;
    if (list.empty()) c.text(pad, y + 0.5f * chipH, l.noModule, t.inkSecondary, Align::Left);
    const double gesture = gestureAge_ < kExplainSeconds ? std::clamp((kExplainSeconds - gestureAge_) / 0.5, 0.0, 1.0) : 0.0;
    for (std::size_t k = 0; k < list.size(); ++k) {
        const Chip& chip = list[k];
        const float x = placed[k].x, top = chainTop + placed[k].row * (chipH + chipGap), w = placed[k].w;
        const bool hover = pointerInside_ && pointerX_ >= x && pointerX_ <= x + w && pointerY_ >= top && pointerY_ <= top + chipH;
        const bool focus = focused_ && focus_ == static_cast<int>(k);
        c.strokeRect(x, top, w, chipH, focus ? t.current : (hover ? t.axis : format::mix(t.border, t.axis, 0.5)),
                     focus ? 1.5f : 1.0f);
        const float mid = top + 0.5f * chipH;
        const std::string label = chip.name + " ";
        const float available = w - 16.0f - (chip.retouched ? 8.0f : 0.0f);
        const std::string shownName = draw::truncate(c, label, std::max(10.0f, available - c.textWidth(chip.value.c_str(), TextStyle::Value)), TextStyle::Label);
        c.text(x + 8.0f, mid, shownName.c_str(), t.inkSecondary, Align::Left, TextStyle::Label);
        c.text(x + 8.0f + c.textWidth(shownName.c_str(), TextStyle::Label), mid, chip.value.c_str(), t.ink, Align::Left, TextStyle::Value);
        if (chip.retouched) c.dot({x + w - 7.0f, top + 6.0f}, 2.5f, t.current);  // retouché (texte : bulle, résumé)
        if (gesture > 0.0 && chip.module == gestureModule_)
            c.line({x + 6.0f, top + chipH - 3.0f}, {x + w - 6.0f, top + chipH - 3.0f}, format::scaleAlpha(t.current, gesture), 2.0f);
        if (k + 1 < list.size() && placed[k + 1].row == placed[k].row)
            c.text(x + w + chipGap, mid, arrow, t.inkSecondary, Align::Left, TextStyle::Label);
        boxes_.push_back({chip.module, x, top, w, chipH});
    }
    if (focus_ >= static_cast<int>(boxes_.size())) focus_ = boxes_.empty() ? -1 : static_cast<int>(boxes_.size()) - 1;
    y = chainTop + static_cast<float>(rows) * (chipH + chipGap);
    if (!filterEnabled_) draw::dim(c, t, {pad, chainTop, right, y - chipGap, true, 0.0f, 0.0f});

    // 4. Réglages rapides, s'ils ne sont pas neutres.
    if (quickLine) {
        std::string q = std::string(l.quick) + l.colon;
        std::vector<std::string> parts;
        if (std::fabs(quick_.intensity - 100.0) > 1e-6)
            parts.push_back(std::string(l.intensity) + " " + format::fill(l.percent, format::number(quick_.intensity, 0, false, l.decimal)));
        if (std::fabs(quick_.pitch) > 1e-6)
            parts.push_back(std::string(l.pitchOffset) + " " + format::withUnit(format::number(quick_.pitch, 1, true, l.decimal), l.semitones));
        if (std::fabs(quick_.volume) > 1e-6)
            parts.push_back(std::string(l.volume) + " " + format::withUnit(format::number(quick_.volume, 1, true, l.decimal), "dB"));
        for (std::size_t k = 0; k < parts.size(); ++k) q += (k ? " \xC2\xB7 " : "") + parts[k];
        c.text(pad, y + 0.5f * lhLabel, draw::truncate(c, q, textWidth, TextStyle::Label).c_str(), t.inkSecondary, Align::Left,
               TextStyle::Label);
        y += lhLabel + 6.0f;
    }

    // 5. Niveaux : moyenne (barre) et crête (repère), entrée et sortie sur la même échelle.
    const bool nearClip = outputPeakDb_ > kNearClipDb;
    c.text(pad, y + 0.5f * lhLabel, l.levels, t.inkSecondary, Align::Left, TextStyle::Label);
    if (nearClip) c.text(right, y + 0.5f * lhLabel, l.nearClip, t.warning, Align::Right, TextStyle::Label);
    y += lhLabel + 4.0f;
    const float labelW = std::max(c.textWidth(l.input, TextStyle::Label), c.textWidth(l.output, TextStyle::Label)) + 10.0f;
    const std::string widest = std::string("\xE2\x88\x92") + "60 / " + "\xE2\x88\x92" + "60" + "\xC2\xA0" + "dB";
    const float valueW = c.textWidth(widest.c_str(), TextStyle::Label) + 10.0f;
    const float x0 = pad + labelW, x1 = std::max(x0 + 20.0f, right - valueW);
    const auto X = [&](double db) { return x0 + static_cast<float>((std::clamp(db, kFloorDb, 0.0) - kFloorDb) / -kFloorDb) * (x1 - x0); };
    const struct {
        const char* name;
        double average, peak;
        Color color;
    } meters[2] = {{l.input, inputAverageDb(), inputPeakDb_, t.input}, {l.output, outputAverageDb(), outputPeakDb_, t.current}};
    for (const auto& m : meters) {
        const float mid = y + 0.5f * meterRow;
        c.text(pad, mid, m.name, t.inkSecondary, Align::Left, TextStyle::Label);
        c.fillRect(x0, mid - 4.0f, x1 - x0, 8.0f, t.grid);
        if (m.average > kFloorDb) c.fillRect(x0, mid - 4.0f, X(m.average) - x0, 8.0f, m.color);
        const bool clip = m.peak > kNearClipDb;
        if (m.peak > kFloorDb) c.line({X(m.peak), mid - 6.0f}, {X(m.peak), mid + 6.0f}, clip ? t.warning : t.ink, 2.0f);
        const std::string value = m.average > kFloorDb
                                      ? format::number(m.average, 0, false, l.decimal) + " / " +
                                            format::withUnit(format::number(m.peak, 0, false, l.decimal), "dB")
                                      : std::string("\xE2\x80\x94");
        c.text(right, mid, value.c_str(), clip ? t.warning : t.ink, Align::Right, TextStyle::Label);
        y += meterRow;
    }
    if (scaleLine) {
        // Échelle commune : graduations chiffrées qui ne se chevauchent pas, « 0 dB » d'abord.
        float lastLeft = 1e9f;
        for (double db : {0.0, -6.0, -12.0, -24.0, -48.0}) {
            const std::string label = db == 0.0 ? format::withUnit("0", "dB") : format::number(db, 0, false, l.decimal);
            const float w = c.textWidth(label.c_str(), TextStyle::Label), x = X(db);
            const float left = db == 0.0 ? x - w : x - 0.5f * w;
            if (left + w > lastLeft - 6.0f || left < x0 - 2.0f) continue;
            c.line({x, y - 4.0f}, {x, y - 1.0f}, t.axis, 1.0f);
            c.text(x, y + 0.5f * lhLabel, label.c_str(), t.inkSecondary, db == 0.0 ? Align::Right : Align::Center,
                   TextStyle::Label);
            lastLeft = left;
        }
    }
    if (state() == ViewState::NoSignal && y + lhBody <= bottom)
        c.text(pad, std::min(bottom - 0.5f * lhBody, y + (scaleLine ? lhLabel + 4.0f : 0.0f) + 0.5f * lhBody),
               draw::truncate(c, l.frame.noSignalHint, textWidth, TextStyle::Body).c_str(), t.inkSecondary, Align::Left);

    // Bulle d'une pastille survolée : nom, valeur, retouche en mots.
    if (pointerInside_)
        for (std::size_t k = 0; k < boxes_.size(); ++k) {
            const Box& b = boxes_[k];
            if (pointerX_ < b.x || pointerX_ > b.x + b.w || pointerY_ < b.y || pointerY_ > b.y + b.h) continue;
            std::vector<draw::TipRow> tip = {{list[k].value, t.current, draw::kLineWidth}};
            if (list[k].module == "pitch" && std::fabs(current_.pitch.formantShiftSemitones) > 1e-6)
                tip.push_back({std::string(l.formants) + " " +
                                    format::withUnit(format::number(current_.pitch.formantShiftSemitones, 1, true, l.decimal), l.semitones),
                                t.current, draw::kLineWidth});
            if (list[k].retouched) tip.push_back({l.retouched, t.current, draw::kLineWidth});
            draw::tooltip(c, t, pointerX_, pointerY_, width, headerBottom_, bottom, list[k].name, tip);
        }
}

}  // namespace kbve::viz
