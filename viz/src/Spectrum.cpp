#include "kbve/viz/Spectrum.h"

#include <algorithm>
#include <cmath>

namespace kbve::viz {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kBandsPerOctave = 6.0;
}  // namespace

void Spectrum::prepare(double sampleRate, std::size_t size, double lowHz, double highHz) {
    size_ = size;
    binHz_ = sampleRate / static_cast<double>(size);
    window_.resize(size);
    for (std::size_t i = 0; i < size; ++i)
        window_[i] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / static_cast<double>(size)));
    buffer_.assign(size, {});
    twiddles_.resize(size / 2);
    for (std::size_t k = 0; k < size / 2; ++k)
        twiddles_[k] = std::polar(1.0f, static_cast<float>(-2.0 * kPi * static_cast<double>(k) / static_cast<double>(size)));
    reversed_.resize(size);
    std::size_t bits = 0;
    while ((std::size_t{1} << bits) < size) ++bits;
    for (std::size_t i = 0; i < size; ++i) {
        std::size_t r = 0;
        for (std::size_t b = 0; b < bits; ++b)
            if (i & (std::size_t{1} << b)) r |= std::size_t{1} << (bits - 1 - b);
        reversed_[i] = r;
    }
    power_.assign(size / 2 + 1, 0.0f);
    centers_.clear();
    widths_.clear();
    const double ratio = std::exp2(0.5 / kBandsPerOctave);
    for (double f = lowHz; f <= highHz; f *= std::exp2(1.0 / kBandsPerOctave)) {
        centers_.push_back(f);
        widths_.push_back(f * ratio - f / ratio);
    }
}

const std::vector<float>& Spectrum::bins(const float* signal, bool hann) {
    for (std::size_t i = 0; i < size_; ++i) buffer_[reversed_[i]] = {hann ? signal[i] * window_[i] : signal[i], 0.0f};
    transform();
    return power_;
}

void Spectrum::transform() {
    for (std::size_t len = 2; len <= size_; len <<= 1) {
        const std::size_t half = len / 2, stride = size_ / len;
        for (std::size_t start = 0; start < size_; start += len)
            for (std::size_t k = 0; k < half; ++k) {
                const std::complex<float> t = twiddles_[k * stride] * buffer_[start + k + half];
                buffer_[start + k + half] = buffer_[start + k] - t;
                buffer_[start + k] += t;
            }
    }
    for (std::size_t k = 0; k <= size_ / 2; ++k) power_[k] = std::norm(buffer_[k]);
}

void Spectrum::analyze(const float* signal, float* out) {
    for (std::size_t i = 0; i < size_; ++i) buffer_[reversed_[i]] = {signal[i] * window_[i], 0.0f};
    transform();
    // Bande : moyenne des raies qu'elle couvre ; plus étroite qu'une raie (graves), raie interpolée en son centre.
    for (std::size_t b = 0; b < centers_.size(); ++b) {
        const double lo = (centers_[b] - 0.5 * widths_[b]) / binHz_, hi = (centers_[b] + 0.5 * widths_[b]) / binHz_;
        const auto k0 = static_cast<std::size_t>(std::ceil(lo)), k1 = static_cast<std::size_t>(std::floor(hi));
        if (k1 >= k0 + 1) {
            double sum = 0.0;
            for (std::size_t k = k0; k <= k1 && k < power_.size(); ++k) sum += power_[k];
            out[b] = static_cast<float>(sum / static_cast<double>(k1 - k0 + 1));
        } else {
            const double x = centers_[b] / binHz_;
            const auto k = std::min(static_cast<std::size_t>(x), power_.size() - 2);
            const double t = x - static_cast<double>(k);
            out[b] = static_cast<float>(power_[k] * (1.0 - t) + power_[k + 1] * t);
        }
    }
}

}  // namespace kbve::viz
