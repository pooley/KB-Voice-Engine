#pragma once
#include <cmath>
#include <cstdint>

namespace kbve {

/// Continuité du flux audio d'un hôte, d'après l'horodatage de chaque bloc. Un bloc qui n'arrive pas à la suite du
/// précédent (filtre réactivé, source reprise après une pause, périphérique redémarré, média qui boucle) signale que
/// l'état du traitement est périmé : l'hôte remet alors le moteur à zéro, sans quoi la voix d'avant l'interruption et
/// les anciennes queues d'écho et de réverbération ressortiraient. Sans allocation : utilisable dans le fil audio.
class StreamContinuity {
public:
    /// Écart toléré entre l'horodatage attendu et celui reçu : la gigue des hôtes reste bien en deçà.
    static constexpr std::uint64_t kToleranceNs = 250'000'000;  // 250 ms

    /// Bloc de `frames` images commençant à `timestampNs`. Renvoie true s'il ne suit pas le précédent (trou ou retour
    /// en arrière au-delà de kToleranceNs). Le premier bloc, ou un horodatage nul (hôte qui n'en donne pas), ne
    /// signale jamais rien.
    bool interrupted(std::uint64_t timestampNs, int frames, double sampleRate) noexcept {
        if (timestampNs == 0 || !(sampleRate > 0.0) || frames < 0) {
            known_ = false;
            return false;
        }
        const bool gap = known_ && (timestampNs > expected_ + kToleranceNs || timestampNs + kToleranceNs < expected_);
        expected_ = timestampNs + static_cast<std::uint64_t>(std::llround(static_cast<double>(frames) * 1e9 / sampleRate));
        known_ = true;
        return gap;
    }

    /// Oublie le dernier bloc (le suivant ne signalera rien).
    void forget() noexcept { known_ = false; }

private:
    std::uint64_t expected_ = 0;
    bool known_ = false;
};

}  // namespace kbve
