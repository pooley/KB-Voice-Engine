#pragma once
#include <vector>

#include "klubbot/BandFilter.h"
#include "klubbot/Bitcrusher.h"
#include "klubbot/Chain.h"
#include "klubbot/Compressor.h"
#include "klubbot/Filter.h"
#include "klubbot/Pitch.h"
#include "klubbot/Resonator.h"
#include "klubbot/RingModulator.h"
#include "klubbot/Saturator.h"

namespace klubbot {

/// Réglages complets du moteur : ce qu'un preset définit. Chaque module peut être coupé ; les trois
/// derniers sont coupés par défaut.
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
};

/// Le moteur complet, tel qu'un hôte l'utilise : tous les modules, dans un ordre fixe
/// (hauteur, compresseur, coupe-bas, modulateur en anneau, résonateur, saturation, bitcrusher, filtre de bande).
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
    void reset() noexcept { chain_.reset(); }
    void process(float* const* channels, int numChannels, int numFrames) noexcept {
        chain_.process(channels, numChannels, numFrames);
    }
    int latencySamples() const noexcept { return chain_.latencySamples(); }

private:
    EngineParams params_;
    Pitch pitch_;
    Compressor compressor_;
    Filter filter_;
    RingModulator ringModulator_;
    Resonator resonator_;
    Saturator saturator_;
    Bitcrusher bitcrusher_;
    BandFilter bandFilter_;
    Chain chain_;
    std::vector<float> pitchBus_;
};

}  // namespace klubbot
