#pragma once
#include <array>
#include <cstring>

#include "klubbot/Compressor.h"
#include "klubbot/Engine.h"
#include "klubbot/Filter.h"
#include "klubbot/Pitch.h"
#include "klubbot/Resonator.h"
#include "klubbot/RingModulator.h"

namespace klubbot::presets {

/// Preset d'usine « KlubBot Original » : la voix de KlubBot. Ordre de la chaîne : hauteur, compresseur,
/// filtre (coupe-bas et gain), modulateur en anneau, résonateur. Le coupe-bas vient après la transposition :
/// il retire aussi le grave que la transposition peut laisser.
namespace klubbot_original {

/// Voix montée de 4,44 demi-tons, formants qui suivent ; correction douce et collante vers ré, fa# et si.
inline PitchParams pitch() {
    PitchParams p;
    p.shiftSemitones = 4.44;
    p.formantFollow = 1.0;
    p.formantShiftSemitones = 0.0;
    p.correctionEnabled = true;
    p.correction.amount = 1.0;
    p.correction.allowedNotes = (1u << 2) | (1u << 6) | (1u << 11);  // ré, fa#, si
    p.correction.referenceHz = 440.0;
    p.correction.snapMinSemitones = 0.25;
    p.correction.snapMaxSemitones = 2.65;
    p.correction.smoothingMs = 50.0;
    p.correction.monotoneMidi = -1;
    p.mix = 1.0;
    p.outputDb = 1.15;  // la voix transposée de KlubBot ressort 1,15 dB plus forte que l'entrée
    return p;
}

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
/// (jusqu'à -2,7 dB), attaque en moins d'une milliseconde, retour rapide puis lent. Placé avant le gain
/// de -3,46 dB du filtre : niveaux de la courbe exprimés pour le signal à pleine échelle.
inline CompressorParams compressor() {
    CompressorParams p;
    constexpr double gains[] = {14.86, 14.86, 14.86, 14.86, 14.86, 14.86, 14.96, 14.59, 12.90, 10.71, 7.84,
                                5.12,  2.07,  -0.01, -0.68, -1.26, -1.71, -2.06, -2.33, -2.52, -2.69};
    p.points = static_cast<int>(sizeof(gains) / sizeof(gains[0]));
    for (int k = 0; k < p.points; ++k) {
        p.levelDb[static_cast<std::size_t>(k)] = -81.1826 + 4.0 * k;  // -84,6433 dB + 3,4607 dB du gain qui suit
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

/// KlubBot Original au complet.
inline EngineParams klubbotOriginal() {
    EngineParams e;
    e.pitch = klubbot_original::pitch();
    e.compressor = klubbot_original::compressor();
    e.filter = klubbot_original::filter();
    e.ringModulator = klubbot_original::ringModulator();
    e.resonator = klubbot_original::resonator();
    return e;
}

/// Assistante douce : voix lisse et numérique, dans l'esprit d'une assistante de science-fiction. Les bases de
/// KlubBot Original, avec une correction qui glisse plus doucement, des formants un peu moins « petits », un
/// anneau aigu et discret, une résonance à l'octave supérieure : 8,5 dB de grésillement en moins.
inline EngineParams assistanteDouce() {
    EngineParams e = klubbotOriginal();
    e.pitch.formantFollow = 0.75;
    e.pitch.correction.amount = 0.85;
    e.pitch.correction.smoothingMs = 90.0;
    e.ringModulator.frequencyHz = 210.0;
    e.ringModulator.mix = 0.25;
    e.resonator.frequencyHz = 239.174;
    e.resonator.dry = 0.6;
    e.resonator.wet = 0.5;
    return e;
}

/// Preset d'usine : identifiant stable (enregistré par les hôtes), nom affiché, réglages.
struct FactoryPreset {
    const char* id;
    const char* name;
    EngineParams (*make)();
};

inline const std::array<FactoryPreset, 2>& factoryPresets() {
    static const std::array<FactoryPreset, 2> list = {{
        {"klubbot_original", "KlubBot Original", &klubbotOriginal},
        {"assistante_douce", "Assistante douce", &assistanteDouce},
    }};
    return list;
}

/// Preset d'usine par identifiant ; nullptr s'il n'existe pas.
inline const FactoryPreset* findPreset(const char* id) {
    for (const FactoryPreset& p : factoryPresets())
        if (std::strcmp(p.id, id) == 0) return &p;
    return nullptr;
}

}  // namespace klubbot::presets
