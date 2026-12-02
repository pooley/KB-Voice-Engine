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

/// File d'échantillons audio du fil audio vers un fil d'affichage, par paquets : un seul écrivain, un seul
/// lecteur, ni verrou ni allocation. File pleine : les échantillons en trop sont perdus, le traitement n'attend
/// jamais.
template <std::size_t Capacity>
class SampleQueue {
    static_assert(Capacity >= 2 && (Capacity & (Capacity - 1)) == 0, "capacité : puissance de deux");

public:
    /// Fil audio. Renvoie le nombre d'échantillons gardés.
    std::size_t push(const float* data, std::size_t count) noexcept {
        const std::size_t head = head_.load(std::memory_order_relaxed);
        const std::size_t room = Capacity - (head - tail_.load(std::memory_order_acquire));
        const std::size_t n = count < room ? count : room;
        for (std::size_t i = 0; i < n; ++i) samples_[(head + i) & (Capacity - 1)] = data[i];
        head_.store(head + n, std::memory_order_release);
        return n;
    }

    /// Fil d'affichage. Renvoie le nombre d'échantillons lus (au plus `max`).
    std::size_t pop(float* out, std::size_t max) noexcept {
        const std::size_t tail = tail_.load(std::memory_order_relaxed);
        const std::size_t available = head_.load(std::memory_order_acquire) - tail;
        const std::size_t n = max < available ? max : available;
        for (std::size_t i = 0; i < n; ++i) out[i] = samples_[(tail + i) & (Capacity - 1)];
        tail_.store(tail + n, std::memory_order_release);
        return n;
    }

private:
    std::array<float, Capacity> samples_{};
    std::atomic<std::size_t> head_{0};
    std::atomic<std::size_t> tail_{0};
};

/// Voix d'entrée du moteur (canaux mélangés), pour les vues qui la retraitent : environ 1,5 s à 44,1 kHz.
using AudioTelemetry = SampleQueue<65536>;

/// Niveaux d'un bloc traité : à l'entrée du moteur (avant toute la chaîne) et à sa sortie (après tout, réglages
/// d'ensemble compris). Crête échantillon (valeur absolue la plus grande ; pas de « true peak », qui demanderait un
/// suréchantillonnage) et somme des carrés (moyenne = somme / nombre), pour un vu-mètre.
///
/// - Tous canaux ensemble : inputPeak, inputSquares, outputPeak, outputSquares, sur `samples` échantillons.
/// - Par côté, pour des vu-mètres gauche / droite ([0] gauche = canal 0, [1] droite = canal 1), sur `frames`
///   échantillons chacun. En mono, les deux côtés sont le même canal ; au-delà de deux canaux (5.1, 7.1), la paire
///   avant seule.
struct LevelFrame {
    float inputPeak = 0.0f;
    float inputSquares = 0.0f;
    float outputPeak = 0.0f;
    float outputSquares = 0.0f;
    int samples = 0;  ///< échantillons comptés (images × canaux)
    std::array<float, 2> inputSidePeak{};
    std::array<float, 2> inputSideSquares{};
    std::array<float, 2> outputSidePeak{};
    std::array<float, 2> outputSideSquares{};
    int frames = 0;  ///< images du bloc (échantillons comptés par côté)
};

/// Niveaux des derniers blocs (environ 10 s de blocs de 10 ms).
using LevelTelemetry = TelemetryQueue<LevelFrame, 1024>;

/// Coût d'un bloc traité par le moteur : temps de calcul (temps écoulé sur une horloge monotone, du début à la fin
/// du traitement du bloc) et nombre d'images du bloc. Rapporté à la durée du bloc (images / fréquence), il donne
/// la part du temps réel d'un cœur de processeur prise par cette instance. Temps écoulé et non temps processeur :
/// une interruption du fil audio par le système compte aussi, d'où des pointes possibles ; la moyenne est fiable.
struct LoadFrame {
    float seconds = 0.0f;  ///< temps passé dans le moteur pour ce bloc
    int frames = 0;        ///< images (échantillons par canal) du bloc
};

/// Coût des derniers blocs (environ 10 s de blocs de 10 ms).
using LoadTelemetry = TelemetryQueue<LoadFrame, 1024>;

}  // namespace kbve
