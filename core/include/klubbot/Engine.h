#pragma once
#include "klubbot/Chain.h"
#include "klubbot/Compressor.h"
#include "klubbot/Filter.h"
#include "klubbot/Pitch.h"
#include "klubbot/Resonator.h"
#include "klubbot/RingModulator.h"

namespace klubbot {

/// Réglages complets du moteur : ce qu'un preset définit. Chaque module peut être coupé.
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
};

/// Le moteur complet, tel qu'un hôte l'utilise : tous les modules, dans un ordre fixe
/// (hauteur, compresseur, filtre, modulateur en anneau, résonateur).
///
/// Changer de preset ne change que des réglages : rien n'est alloué, tout est rejoint en douceur, on
/// peut donc le faire en plein traitement (fil audio, entre deux process()). Un module coupé l'est par
/// ses propres réglages (dosage à zéro, filtre ouvert) : sans clic, et sa latence reste la même.
class Engine {
public:
    Engine();

    /// Applique des réglages complets (fil audio, entre deux process(), ou avant prepare()).
    void setParams(const EngineParams& params) noexcept;
    const EngineParams& params() const noexcept { return params_; }

    void prepare(const ProcessSpec& spec) { chain_.prepare(spec); }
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
    Chain chain_;
};

}  // namespace klubbot
