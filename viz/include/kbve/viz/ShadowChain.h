#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "kbve/Engine.h"
#include "kbve/Telemetry.h"

namespace kbve::viz {

/// Copies du moteur pour les vues : la voix d'entrée des dernières secondes, passée dans le moteur avec les
/// valeurs enregistrées du preset et avec le réglage en cours. Le signal est gardé après chaque module : une
/// vue montre ce qui entre dans son module et ce qui en sort, calculé par le code même du moteur.
///
/// - Un réglage qui change recalcule la voix concernée sur toute la voix gardée (au plus quatre fois par
///   seconde : un curseur qu'on tire ne fige pas l'affichage) ; seule la voix dont le réglage a changé est
///   retraitée.
/// - Voix tue depuis une seconde : le silence n'est plus gardé, la dernière phrase reste.
/// - Inactive (aucune vue qui s'en sert à l'écran), elle garde la voix sans la traiter ; réactivée, tout est
///   recalculé.
///
/// Copies mono (canaux mélangés) : le déphasage stéréo de la porteuse du modulateur en anneau n'y est pas.
/// Fil d'affichage uniquement.
class ShadowChain {
public:
    static constexpr int kStages = Engine::kStages;
    enum Which { Initial = 0, Current = 1 };

    void prepare(double sampleRate, double historySeconds = 3.0);
    void clear();
    void setActive(bool active);

    /// Voix d'entrée du moteur (canaux mélangés).
    void push(const float* samples, std::size_t count);
    /// Réglages : valeurs enregistrées du preset et réglage en cours. Le recalcul a lieu dans update().
    void setSettings(const EngineParams& current, const EngineParams& initial);
    /// Temps écoulé depuis l'appel précédent : recalculs en attente quand le délai est passé.
    void update(double seconds);

    double sampleRate() const noexcept { return sampleRate_; }
    std::size_t capacity() const noexcept { return input_.size(); }
    long long received() const noexcept { return received_; }    ///< échantillons gardés
    long long processed() const noexcept { return processed_; }  ///< échantillons traités par les copies
    long long oldest() const noexcept;                           ///< plus ancien échantillon encore gardé
    long long lastVoiced() const noexcept { return lastVoiced_; }
    bool paused() const noexcept;
    bool active() const noexcept { return active_; }

    /// Signal à l'indice `index` : stage 0 = entrée du moteur ; stage k (1..8) = sortie du k-ième module.
    float at(Which which, int stage, long long index) const noexcept;
    /// `count` échantillons à partir de `begin` (indices gardés).
    void copy(Which which, int stage, long long begin, std::size_t count, float* out) const noexcept;
    /// Fondamentale de la voix produite par le module de hauteur vers l'indice `index` (Hz ; 0 non voisée).
    float pitchHz(Which which, long long index) const noexcept;

    const EngineParams& params(Which which) const noexcept { return params_[which]; }
    bool differ() const noexcept { return differ_; }
    /// Augmente à chaque recalcul complet de cette voix : les vues refont alors leurs mesures.
    std::uint64_t generation(Which which) const noexcept { return generation_[which]; }

    static constexpr double kVoiceDb = -50.0;  ///< niveau efficace sous lequel il n'y a pas de voix

private:
    std::size_t ring(long long index) const noexcept { return static_cast<std::size_t>(index) % input_.size(); }
    void rebuild();
    void rebuildOne(int which);
    void newEngine(int which);
    void processUpTo(long long end);
    void run(int which, long long begin, long long end);
    void drainPitch(int which);

    double sampleRate_ = 48000.0;
    bool active_ = false;
    std::vector<float> input_;
    std::vector<float> stages_[2][kStages];
    long long received_ = 0, processed_ = 0, lastVoiced_ = -1;

    std::unique_ptr<Engine> engines_[2];
    std::unique_ptr<PitchTelemetry> pitchQueues_[2];
    struct PitchPoint {
        long long time = 0;
        float hz = 0.0f;
    };
    std::vector<PitchPoint> pitch_[2];  ///< anneau, une mesure par saut d'analyse
    std::size_t pitchCount_[2] = {0, 0};

    EngineParams params_[2];
    bool dirty_[2] = {true, true};
    bool differ_ = false;
    double sinceRebuild_ = 1e9;
    std::uint64_t generation_[2] = {0, 0};
};

}  // namespace kbve::viz
