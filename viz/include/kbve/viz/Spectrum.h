#pragma once
#include <complex>
#include <cstddef>
#include <vector>

namespace kbve::viz {

/// Spectre de puissance d'une fenêtre de signal (transformée de Fourier rapide, fenêtre de Hann), regroupé en
/// bandes d'un sixième d'octave : la lecture d'un timbre, sans le détail inutile de chaque raie.
class Spectrum {
public:
    /// size : taille de la transformée (puissance de deux) ; bandes de lowHz à highHz.
    void prepare(double sampleRate, std::size_t size, double lowHz, double highHz);

    std::size_t size() const noexcept { return size_; }
    std::size_t bands() const noexcept { return centers_.size(); }
    double center(std::size_t band) const noexcept { return centers_[band]; }
    double width(std::size_t band) const noexcept { return widths_[band]; }

    /// Densité de puissance moyenne de chaque bande pour `size()` échantillons de `signal` (out : bands()).
    void analyze(const float* signal, float* out);

    /// Puissance de chaque raie (size()/2 + 1 raies) pour `size()` échantillons de `signal`, avec la fenêtre de Hann
    /// (signal continu) ou sans (réponse impulsionnelle, entièrement contenue dans la fenêtre).
    const std::vector<float>& bins(const float* signal, bool hann);
    double binHz() const noexcept { return binHz_; }

private:
    void transform();

    std::size_t size_ = 0;
    double binHz_ = 1.0;
    std::vector<float> window_;
    std::vector<std::complex<float>> buffer_;
    std::vector<std::complex<float>> twiddles_;
    std::vector<std::size_t> reversed_;
    std::vector<float> power_;
    std::vector<double> centers_, widths_;
};

}  // namespace kbve::viz
