#include "kbve/viz/PerformanceView.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "Draw.h"
#include "Format.h"

namespace kbve::viz {

namespace {
constexpr double kMaxBarLoad = 0.05;  // barre du CPU : 0 à 5 % au moins (s'élargit au-delà)
constexpr std::size_t kParagraphLines = 4;  // un conseil tient en entier à 320 px

std::string ms(double v, char decimal) {
    return format::withUnit(format::number(v, std::fabs(v) < 100.0 ? 1 : 0, false, decimal), "ms");
}

/// Temps de calcul : en µs sous la milliseconde.
std::string compute(double milliseconds, char decimal) {
    if (milliseconds < 1.0) return format::withUnit(format::number(1000.0 * milliseconds, 0, false, decimal), "\xC2\xB5s");
    return ms(milliseconds, decimal);
}

std::string percent(double share, char decimal) {
    return format::withUnit(format::number(100.0 * share, share < 0.1 ? 1 : 0, false, decimal), "%");
}

std::string khz(double hz, char decimal) {
    return format::withUnit(format::number(hz / 1000.0, 1, false, decimal), "kHz");
}

/// Une ligne de la vue : titre de section, réglage et sa valeur, détail, ou paragraphe. Les moins utiles
/// (priorité haute) disparaissent d'abord quand la place manque.
struct Item {
    enum class Kind { Section, Row, Detail, Paragraph, Bar } kind;
    int priority;
    std::string left, right;
    double bar = 0.0, barMax = kMaxBarLoad;
};
}  // namespace

void PerformanceView::prepare(double sampleRate) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    samples_.clear();
    audioTime_ = 0.0;
    lastFrames_ = 0;
    lastSeconds_ = 0.0;
    hadLoad_ = false;
    sinceLoad_ = 0.0;
    ++revision_;
}

void PerformanceView::setLatency(int samples) {
    if (samples == latency_) return;
    latency_ = std::max(0, samples);
    ++revision_;
}

void PerformanceView::setHost(const HostLatency& host) {
    if (host.hasSyncOffset == host_.hasSyncOffset && host.syncOffsetMs == host_.syncOffsetMs &&
        host.hasBuffering == host_.hasBuffering && host.bufferingMs == host_.bufferingMs &&
        host.bufferingFixed == host_.bufferingFixed)
        return;
    host_ = host;
    ++revision_;
}

void PerformanceView::pushLoad(const LoadFrame& frame) {
    if (frame.frames <= 0 || !(frame.seconds >= 0.0f)) return;
    const double audio = static_cast<double>(frame.frames) / sampleRate_;
    audioTime_ += audio;
    samples_.push_back({audioTime_, static_cast<double>(frame.seconds), audio});
    while (!samples_.empty() && samples_.front().at < audioTime_ - kPeakSeconds) samples_.pop_front();
    lastFrames_ = frame.frames;
    lastSeconds_ = frame.seconds;
    hadLoad_ = true;
    sinceLoad_ = 0.0;
    ++revision_;
}

void PerformanceView::animate(double seconds) noexcept {
    if (seconds <= 0.0) return;
    const bool stale = sinceLoad_ >= kStaleSeconds;
    sinceLoad_ += seconds;
    if (hadLoad_ && !stale && sinceLoad_ >= kStaleSeconds) ++revision_;  // passage en pause
}

ViewState PerformanceView::state() const noexcept {
    if (!hadLoad_) return ViewState::NoSignal;
    return sinceLoad_ >= kStaleSeconds ? ViewState::Paused : ViewState::Live;
}

double PerformanceView::averageLoad() const noexcept {
    double compute = 0.0, audio = 0.0;
    for (auto it = samples_.rbegin(); it != samples_.rend() && it->at > audioTime_ - kAverageSeconds; ++it) {
        compute += it->seconds;
        audio += it->audio;
    }
    return audio > 0.0 ? compute / audio : -1.0;
}

double PerformanceView::peakLoad() const noexcept {
    double peak = -1.0;
    for (const Sample& s : samples_)
        if (s.audio > 0.0) peak = std::max(peak, s.seconds / s.audio);
    return peak;
}

std::string PerformanceView::summary(const PerformanceLabels& l) const {
    const char d = l.decimal;
    std::string s = std::string(l.latency) + l.colon + l.processing + " " + ms(processingMs(), d) + " (" +
                    format::fill(l.samplesAt, {std::to_string(latency_), khz(sampleRate_, d)}) + ", " + l.exact + "). ";
    s += std::string(l.host) + l.colon;
    std::vector<std::string> parts;
    if (lastFrames_ > 0) parts.push_back(std::string(l.blocks) + " " + ms(blockMs(), d) + " (" + l.measured + ")");
    if (host_.hasSyncOffset) parts.push_back(std::string(l.syncOffset) + " " + ms(host_.syncOffsetMs, d) + " (" + l.setting + ")");
    if (host_.hasBuffering)
        parts.push_back(std::string(l.buffering) + " " +
                        format::fill(host_.bufferingFixed ? l.bufferingFixed : l.bufferingDynamic, ms(host_.bufferingMs, d)) +
                        " (" + l.setting + ")");
    for (std::size_t k = 0; k < parts.size(); ++k) s += (k ? ", " : "") + parts[k];
    s += ". " + std::string(l.cpu) + l.colon + l.thisFilter + " ";
    const double average = averageLoad(), peak = peakLoad();
    if (average < 0.0) s += l.waiting;
    else s += percent(average, d) + " (" + l.average + "), " + format::fill(l.peak, percent(peak, d));
    return s + ".";
}

void PerformanceView::draw(Canvas& c, float width, float height, const Theme& t, const PerformanceLabels& l) {
    draw::FrameContent f;
    f.title = title_;
    f.selectable = selectable_;
    f.state = state();
    const draw::PlotArea area = draw::frame(c, t, l.frame, width, height, f);
    titleRight_ = area.titleRight;
    headerBottom_ = area.headerBottom;

    const char d = l.decimal;
    const float pad = draw::kPad, right = width - pad, bottom = height - pad;
    const float textWidth = right - pad;
    std::vector<Item> items;
    using K = Item::Kind;
    // Latence : le traitement (exact), puis l'hôte, séparé.
    items.push_back({K::Section, 0, l.latency, ""});
    items.push_back({K::Row, 0, l.processing, ms(processingMs(), d)});
    items.push_back({K::Detail, 1, format::fill(l.samplesAt, {std::to_string(latency_), khz(sampleRate_, d)}) + " \xC2\xB7 " + l.exact, ""});
    items.push_back({K::Section, 0, l.host, ""});
    if (lastFrames_ > 0) items.push_back({K::Row, 0, l.blocks, ms(blockMs(), d) + " \xC2\xB7 " + l.measured});
    if (host_.hasSyncOffset) items.push_back({K::Row, 0, l.syncOffset, ms(host_.syncOffsetMs, d) + " \xC2\xB7 " + l.setting});
    if (host_.hasBuffering) {
        items.push_back({K::Row, 0, l.buffering,
                         format::fill(host_.bufferingFixed ? l.bufferingFixed : l.bufferingDynamic, ms(host_.bufferingMs, d))});
        items.push_back({K::Detail, 2, std::string(l.setting) + (host_.bufferingFixed ? "" : std::string(" \xC2\xB7 ") + l.notPublished), ""});
    }
    // Conseil relatif : on ne sait pas quel décalage la source aurait sans ce filtre (une caméra peut en demander un),
    // seulement de combien le filtre retarde la voix.
    if (latency_ > 0)
        items.push_back({K::Paragraph, 2,
                         format::fill(l.compensate, {ms(compensationMs(), d),
                                                     host_.hasSyncOffset ? ms(host_.syncOffsetMs, d) : std::string("\xE2\x80\x94")}),
                         ""});
    // CPU de cette instance.
    items.push_back({K::Section, 0, l.cpu, ""});
    const double average = averageLoad(), peak = peakLoad();
    if (average < 0.0) {
        items.push_back({K::Row, 0, l.thisFilter, l.waiting});
    } else {
        items.push_back({K::Row, 0, l.thisFilter, percent(average, d)});
        Item bar{K::Bar, 1, "", ""};
        bar.bar = average;
        bar.barMax = std::max(kMaxBarLoad, std::ceil(peak / kMaxBarLoad) * kMaxBarLoad);
        items.push_back(bar);
        items.push_back({K::Detail, 1, std::string(l.average) + " \xC2\xB7 " + format::fill(l.peak, percent(peak, d)), ""});
        items.push_back({K::Detail, 2, format::fill(l.perBlock, {compute(blockComputeMs(), d), ms(blockMs(), d)}), ""});
    }
    items.push_back({K::Paragraph, 3, l.cpuNote, ""});

    const float lhBody = c.lineHeight(TextStyle::Body), lhLabel = c.lineHeight(TextStyle::Label);
    const float lhValue = c.lineHeight(TextStyle::Value);
    const auto heightOf = [&](const Item& it) {
        switch (it.kind) {
            case K::Section: return lhLabel + 8.0f;
            case K::Row: return std::max(lhBody, lhValue) + 2.0f;
            case K::Detail: return lhLabel + 2.0f;
            case K::Bar: return 10.0f;
            case K::Paragraph:
            default: return static_cast<float>(draw::wrap(c, it.left, textWidth, TextStyle::Label, kParagraphLines).size()) * lhLabel + 6.0f;
        }
    };
    // Priorité la plus haute qui tient dans la place.
    const float room = bottom - (headerBottom_ + 4.0f);
    int shown = 0;
    for (int p = 0; p <= 3; ++p) {
        float h = 0.0f;
        for (const Item& it : items)
            if (it.priority <= p) h += heightOf(it);
        if (h <= room || p == 0) shown = p;
        if (h > room) break;
    }

    float y = headerBottom_ + 4.0f;
    for (const Item& it : items) {
        if (it.priority > shown) continue;
        const float h = heightOf(it);
        if (y + h > bottom + 1.0f) break;
        switch (it.kind) {
            case K::Section:
                y += 4.0f;
                c.text(pad, y + 0.5f * lhLabel, it.left.c_str(), t.inkSecondary, Align::Left, TextStyle::Label);
                c.line({pad, y + lhLabel + 2.0f}, {right, y + lhLabel + 2.0f}, t.border, 1.0f);
                y += lhLabel + 4.0f;
                break;
            case K::Row: {
                const float mid = y + 0.5f * std::max(lhBody, lhValue);
                const float valueW = c.textWidth(it.right.c_str(), TextStyle::Value);
                c.text(right, mid, it.right.c_str(), t.ink, Align::Right, TextStyle::Value);
                c.text(pad, mid, draw::truncate(c, it.left, std::max(20.0f, textWidth - valueW - 8.0f), TextStyle::Body).c_str(),
                       t.inkSecondary, Align::Left);
                y += h;
                break;
            }
            case K::Detail:
                c.text(pad, y + 0.5f * lhLabel, draw::truncate(c, it.left, textWidth, TextStyle::Label).c_str(), t.inkSecondary,
                       Align::Left, TextStyle::Label);
                y += h;
                break;
            case K::Bar: {
                const float w = textWidth, top = y + 2.0f;
                c.fillRect(pad, top, w, 6.0f, t.grid);
                const float fill = static_cast<float>(std::clamp(it.bar / it.barMax, 0.0, 1.0)) * w;
                c.fillRect(pad, top, std::max(1.0f, fill), 6.0f, t.current);
                y += h;
                break;
            }
            case K::Paragraph:
                y += 4.0f;
                for (const std::string& line : draw::wrap(c, it.left, textWidth, TextStyle::Label, kParagraphLines)) {
                    c.text(pad, y + 0.5f * lhLabel, line.c_str(), format::mix(t.inkSecondary, t.ink, 0.25), Align::Left, TextStyle::Label);
                    y += lhLabel;
                }
                y += 2.0f;
                break;
        }
    }
}

}  // namespace kbve::viz
