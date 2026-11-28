#pragma once
#include <array>
#include <atomic>
#include <cstddef>

namespace kbve {

/// File de mesures du fil audio vers un fil d'affichage : un seul écrivain (le traitement), un seul lecteur.
/// Taille fixe, ni verrou ni allocation : utilisable en plein traitement. File pleine (lecteur absent ou en
/// retard) : la nouvelle mesure est perdue, le traitement n'attend jamais.
template <typename T, std::size_t Capacity>
class TelemetryQueue {
    static_assert(Capacity >= 2 && (Capacity & (Capacity - 1)) == 0, "capacité : puissance de deux");

public:
    /// Fil audio. false si la file est pleine (mesure perdue).
    bool push(const T& item) noexcept {
        const std::size_t head = head_.load(std::memory_order_relaxed);
        if (head - tail_.load(std::memory_order_acquire) >= Capacity) return false;
        items_[head & (Capacity - 1)] = item;
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

    /// Fil d'affichage. false si la file est vide.
    bool pop(T& item) noexcept {
        const std::size_t tail = tail_.load(std::memory_order_relaxed);
        if (tail == head_.load(std::memory_order_acquire)) return false;
        item = items_[tail & (Capacity - 1)];
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }

private:
    std::array<T, Capacity> items_{};
    std::atomic<std::size_t> head_{0};  ///< mesures écrites (écrivain)
    std::atomic<std::size_t> tail_{0};  ///< mesures lues (lecteur)
};

/// Une estimation du module de hauteur, telle que la correction l'a reçue.
struct PitchFrame {
    long long time = 0;  ///< instant analysé (échantillon d'entrée)
    bool voiced = false;
    double midi = 0.0;   ///< hauteur de la voix d'entrée (note MIDI fractionnaire ; 0 si non voisée)
    double offset = 0.0; ///< correction rendue par le moteur à cet instant, en demi-tons
};

/// Environ 1,5 s de mesures à 44,1 kHz (une toutes les 128 entrées) : le lecteur a de la marge.
using PitchTelemetry = TelemetryQueue<PitchFrame, 512>;

}  // namespace kbve
