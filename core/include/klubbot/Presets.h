#pragma once
#include "klubbot/Compressor.h"
#include "klubbot/Filter.h"
#include "klubbot/Resonator.h"
#include "klubbot/RingModulator.h"

namespace klubbot::presets {

/// Preset d'usine « KlubBot Original » : la voix de KlubBot. Ordre de la chaîne : filtre, compresseur,
/// (hauteur et correction, à venir), modulateur en anneau, résonateur.
namespace klubbot_original {

/// Coupe-bas de la voix : passe-haut d'ordre 2 à 154,35 Hz (Q 0,68), puis -3,46 dB.
inline FilterParams filter() {
    FilterParams p;
    p.type = Biquad::Type::HighPass;
    p.frequencyHz = 154.35;
    p.q = 0.68;
    p.outputDb = -3.4607;
    return p;
}

/// Compresseur : remonte les passages faibles (+14,9 dB dans le silence), atténue les forts
/// (jusqu'à -2,7 dB), attaque en moins d'une milliseconde, retour rapide puis lent.
inline CompressorParams compressor() {
    CompressorParams p;
    constexpr double gains[] = {14.86, 14.86, 14.86, 14.86, 14.86, 14.86, 14.96, 14.59, 12.90, 10.71, 7.84,
                                5.12,  2.07,  -0.01, -0.68, -1.26, -1.71, -2.06, -2.33, -2.52, -2.69};
    p.points = static_cast<int>(sizeof(gains) / sizeof(gains[0]));
    for (int k = 0; k < p.points; ++k) {
        p.levelDb[static_cast<std::size_t>(k)] = -84.6433 + 4.0 * k;
        p.gainDb[static_cast<std::size_t>(k)] = gains[k];
    }
    p.amount = 1.0;
    p.detectorReleaseMs = 0.738;
    p.attackMs = 0.759;
    p.fastReleaseMs = 4.63;
    p.slowReleaseMs = 508.0;
    p.fastShare = 0.6275;
    return p;
}

/// Porteuse sinusoïdale à 70 Hz, très légèrement redressée, avec une part de signal direct ; stéréo élargie.
inline RingModulatorParams ringModulator() {
    RingModulatorParams p;
    p.frequencyHz = 70.0;
    p.bias = 0.1;
    p.rectify = -0.02;
    p.spread = 0.3;
    p.mix = 1.0;
    return p;
}

/// Résonance métallique sur les harmoniques impaires de 119,587 Hz.
inline ResonatorParams resonator() {
    ResonatorParams p;
    p.frequencyHz = 119.587;
    p.oddHarmonics = true;
    p.feedback = 0.76839;
    p.dry = 0.30735;
    p.wet = 0.76383;
    return p;
}

}  // namespace klubbot_original
}  // namespace klubbot::presets
