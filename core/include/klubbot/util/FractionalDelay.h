#pragma once
#include <algorithm>
#include <cstddef>
#include <vector>

namespace klubbot {

/// Ligne à retard circulaire, lue à un retard fractionnaire par interpolation d'Hermite sur 4 points
/// (Catmull-Rom) : accord précis des résonances, quel que soit le retard.
class FractionalDelay {
public:
    /// Alloue pour un retard maximal (hors fil audio).
    void prepare(int maxDelaySamples) {
        std::size_t size = 1;
        while (size < static_cast<std::size_t>(maxDelaySamples) + 4) size <<= 1;
        buffer_.assign(size, 0.0f);
        mask_ = size - 1;
        write_ = 0;
    }

    void reset() noexcept {
        std::fill(buffer_.begin(), buffer_.end(), 0.0f);
        write_ = 0;
    }

    /// Valeur écrite il y a `delay` échantillons (2 ≤ delay ≤ retard maximal), interpolée.
    /// À appeler avant write() pour le même pas de temps.
    float read(double delay) const noexcept {
        const auto k = static_cast<std::size_t>(delay);
        const float t = static_cast<float>(delay - static_cast<double>(k));
        // Points autour de la position lue : pm1 le plus récent (k - 1 pas), puis p0, p1, p2 (k + 2 pas).
        const float pm1 = ago(k - 1);
        const float p0 = ago(k);
        const float p1 = ago(k + 1);
        const float p2 = ago(k + 2);
        const float t2 = t * t;
        const float t3 = t2 * t;
        return pm1 * (-0.5f * t3 + t2 - 0.5f * t)
             + p0 * (1.5f * t3 - 2.5f * t2 + 1.0f)
             + p1 * (-1.5f * t3 + 2.0f * t2 + 0.5f * t)
             + p2 * (0.5f * t3 - 0.5f * t2);
    }

    /// Écrit l'échantillon du pas de temps courant.
    void write(float value) noexcept {
        buffer_[write_] = value;
        write_ = (write_ + 1) & mask_;
    }

private:
    /// Échantillon écrit il y a `steps` pas (1 = le dernier écrit).
    float ago(std::size_t steps) const noexcept { return buffer_[(write_ - steps) & mask_]; }

    std::vector<float> buffer_;
    std::size_t mask_ = 0;
    std::size_t write_ = 0;
};

}  // namespace klubbot
