#pragma once
#include "kbve/BandFilter.h"
#include "kbve/Bitcrusher.h"
#include "kbve/Compressor.h"
#include "kbve/DeEsser.h"
#include "kbve/Delay.h"
#include "kbve/Filter.h"
#include "kbve/Pitch.h"
#include "kbve/Resonator.h"
#include "kbve/Reverb.h"
#include "kbve/RingModulator.h"
#include "kbve/Saturator.h"

namespace kbve {

/// Réglages d'ensemble, appliqués par l'hôte par-dessus le preset : ils ne font pas partie des presets (absents
/// de la table des réglages) et ne changent pas d'un preset à l'autre.
struct MasterParams {
    double mix = 1.0;       ///< 0..1 : part de la voix traitée ; le reste est la voix d'origine, retardée d'autant
    double outputDb = 0.0;  ///< volume de sortie, en dB
};

/// Réglages complets du moteur : ce qu'un preset définit. Chaque module peut être coupé ; à partir de la
/// saturation, ils sont coupés par défaut. L'ordre des modules dans la chaîne est celui de kModules (Modules.h).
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

}  // namespace kbve
