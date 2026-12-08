#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <vector>

#include "kbve/Chain.h"
#include "kbve/EngineParams.h"
#include "kbve/Modules.h"
#include "kbve/util/SmoothedValue.h"

namespace kbve {

/// Le moteur complet, tel qu'un hôte l'utilise : tous les modules, dans un ordre fixe
/// (hauteur, compresseur, coupe-bas, modulateur en anneau, résonateur, saturation, bitcrusher, filtre de bande,
/// de-esser, écho, réverbération).
///
/// Changer de preset ne change que des réglages : rien n'est alloué, tout est rejoint en douceur, on
/// peut donc le faire en plein traitement (fil audio, entre deux process()). Un module coupé l'est par
/// ses propres réglages (dosage à zéro, filtre ouvert) : sans clic, et sa latence reste la même. Son dosage
/// posé à zéro, il ne calcule plus (la hauteur garde son analyse, pour le bus et les mesures) ; rallumé, il
/// repart de son état de départ sous la montée du dosage. Coupe-bas, compresseur et de-esser coupés
/// continuent de tourner : ils coûtent peu, et le coupe-bas ouvert retire le continu.
/// Le module de hauteur publie la fondamentale de la voix sur un bus que lit le modulateur en anneau
/// (porteuse suiveuse).
class Engine {
public:
    Engine();
    Engine(const Engine&) = delete;  // la chaîne pointe sur les modules membres : ni copie ni déplacement
    Engine& operator=(const Engine&) = delete;

    /// Applique des réglages complets (fil audio, entre deux process(), ou avant prepare()).
    void setParams(const EngineParams& params) noexcept;

    /// Prépare tous les modules et le bus de hauteur qui relie le module de hauteur aux suivants.
    void prepare(const ProcessSpec& spec);
    void reset() noexcept;
    /// Traite en place (fil audio). Avant prepare() : la voix passe sans traitement. L'entrée est d'abord assainie
    /// (voir sanitize) ; si malgré tout une sortie devenait non finie, le sous-bloc est rendu muet et le moteur remis à
    /// zéro (compté par faults()).
    void process(float* const* channels, int numChannels, int numFrames) noexcept {
        if (!prepared_) return;
        const double started = loadTelemetry_ != nullptr ? loadClock_() : 0.0;
        sanitize(channels, numChannels, numFrames);
        if (inputTelemetry_ != nullptr) tapInput(channels, numChannels, numFrames);
        LevelFrame level;
        if (levelTelemetry_ != nullptr)
            measure(channels, numChannels, numFrames, level.inputPeak, level.inputSquares, level.inputSidePeak,
                    level.inputSideSquares);
        run(channels, numChannels, numFrames, nullptr, nullptr);
        if (levelTelemetry_ != nullptr) {
            measure(channels, numChannels, numFrames, level.outputPeak, level.outputSquares, level.outputSidePeak,
                    level.outputSideSquares);
            level.samples = numChannels * numFrames;
            level.frames = numFrames;
            levelTelemetry_->push(level);
        }
        if (loadTelemetry_ != nullptr) loadTelemetry_->push({static_cast<float>(loadClock_() - started), numFrames});
    }
    int latencySamples() const noexcept { return chain_.latencySamples(); }

    /// Modules dans l'ordre de la chaîne, par le préfixe de leurs réglages (« pitch », « compressor »…).
    static constexpr int kStages = kModuleCount;
    static const char* stageModule(int stage) noexcept;
    /// Identifiant du module réellement placé à la position `k` de la chaîne (doit être stageModule(k)).
    const char* chainModule(int k) const noexcept { return chain_.moduleId(static_cast<std::size_t>(k)); }
    /// Retard (échantillons) de la sortie du module à la position `k` sur l'entrée du moteur : la latence des modules
    /// 0..k. Après prepare().
    int latencyThrough(int k) const noexcept { return k < 0 ? 0 : chain_.latencyThrough(static_cast<std::size_t>(k)); }

    /// Comme process(), en recopiant le premier canal après chaque module : stages[k] reçoit la sortie du module
    /// stageModule(k). Pour les vues, qui montrent ce qui entre dans un module et ce qui en sort. `carrierPhase`
    /// (facultatif, numFrames valeurs) : la phase de la porteuse du modulateur en anneau à chaque échantillon (voir
    /// RingModulator::setPhaseTap).
    void processStages(float* const* channels, int numChannels, int numFrames, float* const* stages,
                       float* carrierPhase = nullptr) noexcept {
        if (!prepared_) return;
        sanitize(channels, numChannels, numFrames);
        run(channels, numChannels, numFrames, stages, carrierPhase);
    }

    /// Entrée assainie, en place : un échantillon non fini (NaN) devient 0, un échantillon au-delà de ±kMaxSample (dont
    /// ±infini) est ramené à ±kMaxSample. Une entrée normale passe telle quelle (au bit près). Sans cela, un seul
    /// échantillon invalide (venu d'un autre filtre, d'un pilote) empoisonnerait pour toujours l'état des filtres.
    static void sanitize(float* const* channels, int numChannels, int numFrames) noexcept;
    static constexpr float kMaxSample = 1.0e6f;

    /// Nombre de remises à zéro de secours (sortie devenue non finie) depuis la création. Lu par n'importe quel fil.
    std::uint32_t faults() const noexcept { return faults_.load(std::memory_order_relaxed); }

    /// Mesures de hauteur pour l'affichage (voir Pitch::setTelemetry). Sans effet sur le son.
    void setPitchTelemetry(PitchTelemetry* telemetry) noexcept { pitch_.setTelemetry(telemetry); }

    /// Voix d'entrée pour l'affichage (canaux mélangés, avant tout traitement). Sans effet sur le son.
    void setInputTelemetry(AudioTelemetry* telemetry) noexcept { inputTelemetry_ = telemetry; }

    /// Niveaux d'entrée et de sortie de chaque bloc, pour un vu-mètre (voir LevelFrame). Sans effet sur le son.
    void setLevelTelemetry(LevelTelemetry* telemetry) noexcept { levelTelemetry_ = telemetry; }

    /// Horloge de la mesure du coût : secondes, monotone ; lue deux fois par bloc, sans verrou ni allocation.
    using LoadClock = double (*)() noexcept;
    /// Horloge monotone du système (std::chrono::steady_clock).
    static double steadySeconds() noexcept {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    /// Coût de chaque bloc traité (voir LoadFrame), mesuré seulement si une file est donnée. Sans effet sur le son.
    /// `clock` : l'horloge de la mesure (une horloge factice pour les tests).
    void setLoadTelemetry(LoadTelemetry* telemetry, LoadClock clock = &Engine::steadySeconds) noexcept {
        loadClock_ = clock != nullptr ? clock : &Engine::steadySeconds;
        loadTelemetry_ = telemetry;
    }

private:
    void tapInput(const float* const* channels, int numChannels, int numFrames) noexcept;
    /// Crête et somme des carrés d'un bloc, tous canaux puis par côté (voir LevelFrame ; lecture seule).
    static void measure(const float* const* channels, int numChannels, int numFrames, float& peak, float& squares,
                        std::array<float, 2>& sidePeak, std::array<float, 2>& sideSquares) noexcept;
    /// La chaîne, puis le mélange avec la voix d'origine et le volume (MasterParams). La voix d'origine est
    /// toujours gardée (retardée de la latence de la chaîne) : passer d'un dosage à l'autre ne fait pas de clic.
    /// Dosage complet et volume à 0 dB : la sortie de la chaîne passe telle quelle.
    void run(float* const* channels, int numChannels, int numFrames, float* const* stages, float* carrierPhase) noexcept;

    AudioTelemetry* inputTelemetry_ = nullptr;
    LevelTelemetry* levelTelemetry_ = nullptr;
    LoadTelemetry* loadTelemetry_ = nullptr;
    LoadClock loadClock_ = &Engine::steadySeconds;
    EngineParams params_;
    Pitch pitch_;
    Compressor compressor_;
    Filter filter_;
    RingModulator ringModulator_;
    Resonator resonator_;
    Saturator saturator_;
    Bitcrusher bitcrusher_;
    BandFilter bandFilter_;
    DeEsser deEsser_;
    Delay delay_;
    Reverb reverb_;
    Chain chain_;
    std::vector<float> pitchBus_;
    // Voix d'origine retardée de la latence de la chaîne : un tampon circulaire par canal.
    std::vector<std::vector<float>> dry_;
    std::size_t dryWrite_ = 0;
    int latency_ = 0;
    int maxBlock_ = 512;
    SmoothedValue mix_, gain_;
    bool prepared_ = false;
    std::atomic<std::uint32_t> faults_{0};
};

}  // namespace kbve
