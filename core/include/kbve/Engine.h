#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <vector>

#include "kbve/BandFilter.h"
#include "kbve/Bitcrusher.h"
#include "kbve/Chain.h"
#include "kbve/Compressor.h"
#include "kbve/DeEsser.h"
#include "kbve/Delay.h"
#include "kbve/Filter.h"
#include "kbve/Pitch.h"
#include "kbve/Resonator.h"
#include "kbve/Reverb.h"
#include "kbve/RingModulator.h"
#include "kbve/Saturator.h"
#include "kbve/util/SmoothedValue.h"

namespace kbve {

/// Réglages d'ensemble, appliqués par l'hôte par-dessus le preset : ils ne font pas partie des presets (absents
/// de la table des réglages) et ne changent pas d'un preset à l'autre.
struct MasterParams {
    double mix = 1.0;       ///< 0..1 : part de la voix traitée ; le reste est la voix d'origine, retardée d'autant
    double outputDb = 0.0;  ///< volume de sortie, en dB
};

/// Réglages complets du moteur : ce qu'un preset définit. Chaque module peut être coupé ; à partir de la
/// saturation, ils sont coupés par défaut.
struct EngineParams {
    bool pitchEnabled = true;
    PitchParams pitch;
    bool compressorEnabled = true;
    CompressorParams compressor;
    bool filterEnabled = true;
    FilterParams filter;
    bool ringModulatorEnabled = true;
    RingModulatorParams ringModulator;
    bool resonatorEnabled = true;
    ResonatorParams resonator;
    bool saturatorEnabled = false;
    SaturatorParams saturator;
    bool bitcrusherEnabled = false;
    BitcrusherParams bitcrusher;
    bool bandFilterEnabled = false;
    BandFilterParams bandFilter;
    bool deEsserEnabled = false;
    DeEsserParams deEsser;
    bool delayEnabled = false;
    DelayParams delay;
    bool reverbEnabled = false;
    ReverbParams reverb;
    MasterParams master;  ///< hors preset (voir MasterParams)
};

/// Le moteur complet, tel qu'un hôte l'utilise : tous les modules, dans un ordre fixe
/// (hauteur, compresseur, coupe-bas, modulateur en anneau, résonateur, saturation, bitcrusher, filtre de bande,
/// de-esser, écho, réverbération).
///
/// Changer de preset ne change que des réglages : rien n'est alloué, tout est rejoint en douceur, on
/// peut donc le faire en plein traitement (fil audio, entre deux process()). Un module coupé l'est par
/// ses propres réglages (dosage à zéro, filtre ouvert) : sans clic, et sa latence reste la même.
/// Le module de hauteur publie la fondamentale de la voix sur un bus que lit le modulateur en anneau
/// (porteuse suiveuse).
class Engine {
public:
    Engine();
    Engine(const Engine&) = delete;  // la chaîne pointe sur les modules membres : ni copie ni déplacement
    Engine& operator=(const Engine&) = delete;

    /// Applique des réglages complets (fil audio, entre deux process(), ou avant prepare()).
    void setParams(const EngineParams& params) noexcept;
    const EngineParams& params() const noexcept { return params_; }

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
        if (levelTelemetry_ != nullptr) measure(channels, numChannels, numFrames, level.inputPeak, level.inputSquares);
        run(channels, numChannels, numFrames, nullptr);
        if (levelTelemetry_ != nullptr) {
            measure(channels, numChannels, numFrames, level.outputPeak, level.outputSquares);
            level.samples = numChannels * numFrames;
            levelTelemetry_->push(level);
        }
        if (loadTelemetry_ != nullptr) loadTelemetry_->push({static_cast<float>(loadClock_() - started), numFrames});
    }
    int latencySamples() const noexcept { return chain_.latencySamples(); }

    /// Modules dans l'ordre de la chaîne, par le préfixe de leurs réglages (« pitch », « compressor »…).
    static constexpr int kStages = 11;
    static const char* stageModule(int stage) noexcept;

    /// Comme process(), en recopiant le premier canal après chaque module : stages[k] reçoit la sortie du module
    /// stageModule(k). Pour les vues, qui montrent ce qui entre dans un module et ce qui en sort.
    void processStages(float* const* channels, int numChannels, int numFrames, float* const* stages) noexcept {
        if (!prepared_) return;
        sanitize(channels, numChannels, numFrames);
        run(channels, numChannels, numFrames, stages);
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
    /// Crête et somme des carrés d'un bloc, tous canaux (lecture seule).
    static void measure(const float* const* channels, int numChannels, int numFrames, float& peak, float& squares) noexcept;
    /// La chaîne, puis le mélange avec la voix d'origine et le volume (MasterParams). La voix d'origine est
    /// toujours gardée (retardée de la latence de la chaîne) : passer d'un dosage à l'autre ne fait pas de clic.
    /// Dosage complet et volume à 0 dB : la sortie de la chaîne passe telle quelle.
    void run(float* const* channels, int numChannels, int numFrames, float* const* stages) noexcept;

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
