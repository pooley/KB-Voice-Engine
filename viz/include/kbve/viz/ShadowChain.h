#pragma once
#include <algorithm>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "kbve/Engine.h"
#include "kbve/Telemetry.h"

namespace kbve::viz {

/// Copies du moteur pour les vues : la voix d'entrée des dernières secondes, passée dans le moteur avec les
/// valeurs enregistrées du preset et avec le réglage en cours. Le signal est gardé après chaque module : une
/// vue montre ce qui entre dans son module et ce qui en sort, calculé par le code même du moteur. La phase de la
/// porteuse du modulateur en anneau est gardée aussi.
///
/// - Un réglage qui change recalcule la voix concernée sur toute la voix gardée (au plus quatre fois par
///   seconde : un curseur qu'on tire ne fige pas l'affichage) ; seule la voix dont le réglage a changé est
///   retraitée.
/// - En fond (setBackground) : les recalculs tournent dans un fil de travail. Le fil d'affichage ne les attend
///   jamais ; update() reprend chaque résultat dès qu'il est prêt, et jusque-là la voix concernée continue avec
///   ses anciens réglages. Sans (par défaut), update() recalcule sur place : même résultat, au bit près.
/// - Voix tue depuis une seconde : le silence n'est plus gardé, la dernière phrase reste.
/// - Inactive (aucune vue qui s'en sert à l'écran), elle garde la voix sans la traiter ; réactivée, tout est
///   recalculé.
///
/// Copies mono (canaux mélangés) : le déphasage stéréo de la porteuse du modulateur en anneau n'y est pas.
/// Toutes les méthodes : fil d'affichage uniquement (le fil de travail est interne).
class ShadowChain {
public:
    static constexpr int kStages = Engine::kStages;
    static constexpr unsigned kAllStages = (1u << kStages) - 1u;
    enum Which { Initial = 0, Current = 1 };

    ShadowChain() = default;
    ~ShadowChain();  ///< attend la fin du recalcul en cours, s'il y en a un
    ShadowChain(const ShadowChain&) = delete;
    ShadowChain& operator=(const ShadowChain&) = delete;

    void prepare(double sampleRate, double historySeconds = 3.0);
    void clear();
    void setActive(bool active);
    /// Étages gardés : le bit s - 1 garde la sortie du module s (1..kStages) ; l'entrée l'est toujours, et la phase de
    /// la porteuse avec la sortie du modulateur en anneau. Par défaut, tous. Un étage non gardé se lit nul. En changer
    /// fait tout recalculer ; garder peu d'étages permet un long historique sans beaucoup de mémoire.
    void setStages(unsigned mask);
    unsigned stages() const noexcept { return mask_; }
    /// Bit d'un étage pour setStages : la sortie du module s (1..kStages).
    static constexpr unsigned stageBit(int stage) noexcept { return stage >= 1 && stage <= kStages ? 1u << (stage - 1) : 0u; }
    /// Retard (échantillons) du signal de l'étage `stage` sur l'entrée : 0 pour l'entrée, la latence des modules
    /// 1..stage pour la sortie du module `stage`. Le signal de l'étage à l'indice i vient de l'entrée à i - retard.
    int stageLatency(int stage) const noexcept { return stage <= 0 ? 0 : latency_[std::min(stage, kStages)]; }
    /// Recalculs dans un fil de travail (true) ou sur place, dans update() (false, par défaut).
    void setBackground(bool background);
    /// Attend que les recalculs lancés soient finis et les reprend (fond seulement ; utile aux tests).
    void finishPending();

    /// Voix d'entrée du moteur (canaux mélangés).
    void push(const float* samples, std::size_t count);
    /// Réglages : valeurs enregistrées du preset et réglage en cours. Le recalcul a lieu dans update().
    void setSettings(const EngineParams& current, const EngineParams& initial);
    /// Temps écoulé depuis l'appel précédent : recalculs finis repris, recalculs en attente lancés quand le délai
    /// est passé.
    void update(double seconds);

    double sampleRate() const noexcept { return sampleRate_; }
    long long received() const noexcept { return received_; }  ///< échantillons gardés
    /// Échantillons reçus par push(), silences non gardés compris : la position dans le flux de la voix.
    long long pushed() const noexcept { return pushed_; }
    /// Position dans le flux (silences compris, comme pushed()) de l'échantillon gardé `index`.
    long long streamIndex(long long index) const noexcept;
    /// Échantillons traités par les deux copies (le signal des deux voix est valable jusque-là).
    long long processed() const noexcept { return std::min(processed_[0], processed_[1]); }
    long long oldest() const noexcept;                           ///< plus ancien échantillon encore gardé
    long long lastVoiced() const noexcept { return lastVoiced_; }
    bool paused() const noexcept;

    /// Signal à l'indice `index` : stage 0 = entrée du moteur ; stage k (1..kStages) = sortie du k-ième module.
    float at(Which which, int stage, long long index) const noexcept;
    /// `count` échantillons à partir de `begin` (indices gardés).
    void copy(Which which, int stage, long long begin, std::size_t count, float* out) const noexcept;
    /// Fondamentale de la voix produite par le module de hauteur vers l'indice `index` (Hz ; 0 non voisée).
    float pitchHz(Which which, long long index) const noexcept;
    /// Phase de la porteuse du modulateur en anneau à l'indice `index` (cycles, 0..1, celle que le moteur a multipliée
    /// avec la voix) ; -1 si le module était coupé ou si rien n'a encore été calculé.
    float carrierPhase(Which which, long long index) const noexcept;

    const EngineParams& params(Which which) const noexcept { return params_[which]; }
    /// Augmente à chaque recalcul complet de cette voix (repris) : les vues refont alors leurs mesures.
    std::uint64_t generation(Which which) const noexcept { return generation_[which]; }
    /// Les étages gardés de cette voix sont calculés. Faux après un changement d'étages (setStages, prepare), jusqu'à la
    /// reprise du recalcul qui les remplit : en attendant, ils se lisent nuls, et une vue garde ce qu'elle montrait.
    bool filled(Which which) const noexcept { return filled_[which]; }

    static constexpr double kVoiceDb = -50.0;  ///< niveau efficace sous lequel il n'y a pas de voix

private:
    struct PitchPoint {
        long long time = 0;
        float hz = 0.0f;
    };
    /// Une copie du moteur et ce qu'elle a produit. Celle d'une voix publiée, ou celle d'un recalcul.
    struct Copy {
        std::unique_ptr<Engine> engine;
        std::unique_ptr<PitchTelemetry> queue;
        EngineParams params;               ///< réglages de ce moteur
        std::vector<PitchPoint> pitch;     ///< anneau, une mesure par saut d'analyse
        std::size_t pitchCount = 0;
    };
    /// Recalcul d'une voix sur [begin, end) : entrée recopiée, signal après chaque module, et le moteur prêt à
    /// continuer au-delà de `end`.
    struct Job {
        enum class State { Idle, Queued, Running, Done };
        State state = State::Idle;
        std::uint64_t epoch = 0;
        double sampleRate = 48000.0;
        long long begin = 0, end = 0;
        unsigned mask = kAllStages;  ///< étages gardés au lancement
        std::vector<float> input;
        std::vector<float> stages[kStages];
        std::vector<float> phase;  ///< phase de la porteuse
        Copy copy;
    };

    std::size_t ring(long long index) const noexcept { return static_cast<std::size_t>(index) % input_.size(); }
    static bool keeps(unsigned mask, int s) noexcept { return (mask & (1u << s)) != 0u; }  ///< s : 0..kStages-1
    static bool keepsPhase(unsigned mask) noexcept;  ///< la sortie du modulateur en anneau est gardée
    void allocate();  ///< anneaux des étages gardés, à la capacité
    void launch(int which);
    void adopt(int which);
    void collectFinished();
    void stopWorker();
    void workerLoop();
    static void compute(Job& job);
    static void newEngine(Copy& copy, double sampleRate);
    static void drainPitch(Copy& copy);
    /// La copie publiée de `which` traite [processed_[which], end) et range le signal dans l'anneau.
    void processUpTo(int which, long long end);

    double sampleRate_ = 48000.0;
    bool active_ = false;
    unsigned mask_ = kAllStages;
    std::size_t capacity_ = 0;
    int latency_[kStages + 1] = {};  ///< retard de chaque étage (0 : l'entrée)
    std::vector<float> input_;
    std::vector<float> stages_[2][kStages];
    std::vector<float> phase_[2];  ///< phase de la porteuse, même anneau
    long long received_ = 0, lastVoiced_ = -1;
    long long pushed_ = 0;
    /// Décalages entre le flux et la voix gardée, qui changent à chaque silence écarté : (premier indice gardé,
    /// position dans le flux moins indice gardé), du plus ancien au plus récent.
    std::vector<std::pair<long long, long long>> offsets_;
    long long processed_[2] = {0, 0};

    Copy copies_[2];
    std::size_t pitchCapacity_ = 16;
    EngineParams params_[2];
    bool dirty_[2] = {true, true};
    double sinceRebuild_ = 1e9;
    std::uint64_t generation_[2] = {0, 0};
    bool filled_[2] = {false, false};
    std::uint64_t epoch_ = 0;  ///< change à chaque prepare()/clear() : un recalcul lancé avant est ignoré

    // Fil de travail : un recalcul par voix au plus ; l'état de chaque Job passe sous le verrou.
    Job jobs_[2];
    bool background_ = false;
    bool stopping_ = false;
    std::thread worker_;
    std::mutex mutex_;
    std::condition_variable wake_, finished_;
};

}  // namespace kbve::viz
