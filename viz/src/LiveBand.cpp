#include "kbve/viz/LiveBand.h"

#include <algorithm>
#include <cmath>

#include "ScreenStyle.h"

namespace kbve::viz {

using namespace screen;

namespace {

/// Hauteur relative (0..1) d'un niveau linéaire, sur l'échelle des vu-mètres.
float level(float value) {
    const double db = 20.0 * std::log10(std::max(static_cast<double>(value), 1e-9));
    return static_cast<float>(std::clamp((db - LiveBand::kFloorDb) / -LiveBand::kFloorDb, 0.0, 1.0));
}

}  // namespace

void LiveBand::prepare(double sampleRate) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    sliceSamples_ = std::max(1LL, std::llround(kSliceSeconds * sampleRate_));
    slices_ = std::max(2LL, std::llround(kSweepSeconds / kSliceSeconds));
    gap_ = std::llround(kGapFraction * static_cast<double>(slices_));
    ring_.assign(static_cast<std::size_t>(2 * slices_), Slice{});
    head_ = -1;
    peak_ = 0.0f;
    sum_ = 0.0;
    count_ = 0;
    cursor_ = -1.0;
    frozen_ = false;
}

void LiveBand::push(const float* samples, std::size_t count, long long end) {
    if (ring_.empty() || count == 0) return;
    const long long start = end - static_cast<long long>(count);
    if (start != head_) {  // discontinuité : la tranche en cours repart de zéro
        peak_ = 0.0f;
        sum_ = 0.0;
        count_ = 0;
    }
    for (std::size_t i = 0; i < count; ++i) {
        const float x = samples[i];
        peak_ = std::max(peak_, std::abs(x));
        sum_ += static_cast<double>(x) * x;
        ++count_;
        const long long position = start + static_cast<long long>(i);
        if ((position + 1) % sliceSamples_ == 0) {  // dernier échantillon de sa tranche
            const long long number = position / sliceSamples_;
            ring_[static_cast<std::size_t>(number % (2 * slices_))] = {number, peak_, static_cast<float>(std::sqrt(sum_ / static_cast<double>(count_)))};
            peak_ = 0.0f;
            sum_ = 0.0;
            count_ = 0;
        }
    }
    head_ = end;
}

bool LiveBand::update(double seconds, bool frozen) {
    const double before = cursor_;
    const bool wasFrozen = frozen_;
    frozen_ = frozen;
    if (head_ >= 0) {
        if (frozen) {
            // La dernière traversée complète : le curseur au début de celle en cours.
            const double sweep = static_cast<double>(slices_ * sliceSamples_);
            cursor_ = std::floor(static_cast<double>(head_) / sweep) * sweep;
        } else {
            const double lag = kLagSeconds * sampleRate_, target = static_cast<double>(head_) - lag;
            if (cursor_ < 0.0 || wasFrozen || std::abs(target - cursor_) > 0.5 * sampleRate_) {
                cursor_ = std::max(0.0, target);
            } else if (seconds > 0.0) {
                // Au rythme du son, un peu plus vite ou plus lentement pour revenir au retrait voulu ; jamais au-delà du
                // son reçu.
                const double pace = std::clamp(1.0 + (target - cursor_) / lag, 0.5, 1.5);
                cursor_ = std::min(cursor_ + seconds * sampleRate_ * pace, static_cast<double>(head_));
            }
        }
    }
    return cursor_ != before || frozen_ != wasFrozen;
}

long long LiveBand::endShown() const noexcept {
    return cursor_ < 0.0 ? 0 : static_cast<long long>(std::floor(cursor_ / static_cast<double>(sliceSamples_)));
}

long long LiveBand::firstShown() const noexcept {
    return std::max(0LL, endShown() - (frozen_ ? slices_ : slices_ - gap_));
}

bool LiveBand::sliceAt(long long position, float& peak, float& rms) const noexcept {
    if (ring_.empty() || position < 0) return false;
    const long long number = position / sliceSamples_;
    if (number < firstShown() || number >= endShown()) return false;
    const Slice& s = ring_[static_cast<std::size_t>(number % (2 * slices_))];
    if (s.number != number) return false;
    peak = s.peak;
    rms = s.rms;
    return true;
}

float LiveBand::xOf(double position, Rect area) const noexcept {
    const double sweep = static_cast<double>(slices_ * sliceSamples_);
    const double fraction = (position - std::floor(position / sweep) * sweep) / sweep;
    return area.x + static_cast<float>(fraction) * area.w;
}

bool LiveBand::span(long long begin, long long end, Rect area, float& x0, float& x1) const noexcept {
    if (ring_.empty() || cursor_ < 0.0 || end <= begin) return false;
    if (begin < firstShown() * sliceSamples_ || end > endShown() * sliceSamples_) return false;
    x0 = xOf(static_cast<double>(begin), area);
    x1 = xOf(static_cast<double>(end), area);
    if (x1 < x0) x1 = area.x + area.w;  // le passage enjambe le bord : il s'arrête au bord
    return true;
}

bool LiveBand::shown(long long& begin, long long& end) const noexcept {
    if (ring_.empty() || cursor_ < 0.0) return false;
    begin = firstShown() * sliceSamples_;
    end = endShown() * sliceSamples_;
    return true;
}

void LiveBand::draw(Canvas& c, Rect area, const std::string& label) const {
    const float mid = area.y + 0.5f * area.h, half = 0.5f * area.h - 3.0f;
    c.line({area.x, mid + 0.5f}, {area.x + area.w, mid + 0.5f}, kGrid, 1.0f);
    if (!ring_.empty() && cursor_ >= 0.0) {
        // Une suite de tranches voisines à la fois (la traversée en cours, puis la fin de la précédente) : crête en
        // voile, niveau efficace plus franc, symétriques autour de la ligne du milieu.
        const float sliceW = area.w / static_cast<float>(slices_);
        std::vector<Point> peaks, levels;
        const auto flush = [&] {
            for (auto* points : {&peaks, &levels}) {
                if (points->size() < 2) continue;
                const std::size_t n = points->size();
                for (std::size_t k = n; k-- > 0;) points->push_back({(*points)[k].x, 2.0f * mid - (*points)[k].y});
                c.fillPolygon(points->data(), points->size(), points == &peaks ? shade(kInput, 0.32f, false) : shade(kInput, 0.8f, false));
            }
            peaks.clear();
            levels.clear();
        };
        for (long long n = firstShown(); n < endShown(); ++n) {
            const long long slot = n % slices_;  // sa place dans la traversée
            const Slice& s = ring_[static_cast<std::size_t>(n % (2 * slices_))];
            if (slot == 0 || s.number != n) flush();
            if (s.number != n) continue;
            const float x0 = area.x + static_cast<float>(slot) * sliceW, x1 = x0 + sliceW;
            const float hp = half * level(s.peak), hr = half * level(s.rms);
            peaks.push_back({x0, mid - hp});
            peaks.push_back({x1, mid - hp});
            levels.push_back({x0, mid - hr});
            levels.push_back({x1, mid - hr});
        }
        flush();
        if (!frozen_) {
            const float x = xOf(cursor_, area);
            c.line({x, area.y + 2.0f}, {x, area.y + area.h - 2.0f}, shade(kMark, 0.55f, false), 1.0f);
        }
    }
    laneLabel(c, area.x + 12.0f, area.y + 16.0f, {{&label, kInput}}, false);
}

void LiveBand::drawMarker(Canvas& c, Rect area, long long begin, long long end, float alpha) const {
    float x0 = 0.0f, x1 = 0.0f;
    if (alpha <= 0.0f || !span(begin, end, area, x0, x1)) return;
    const float w = std::max(3.0f, x1 - x0), cx = 0.5f * (x0 + x1);
    c.fillRect(cx - 0.5f * w, area.y + 2.0f, w, area.h - 4.0f, shade(kMark, 0.16f * alpha, false));
    const float base = area.y + area.h;
    const Point tip[3] = {{cx - 4.0f, base - 1.0f}, {cx + 4.0f, base - 1.0f}, {cx, base + 4.0f}};
    c.fillPolygon(tip, 3, shade(kMark, 0.85f * alpha, false));
}

}  // namespace kbve::viz
