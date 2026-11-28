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

/// Assistante douce : voix lisse et numérique, entièrement traitée. Les bases de KlubBot Original, avec une
/// porteuse qui suit la voix une octave en dessous : les raies créées tombent sur des harmoniques, sans le
/// grésillement d'une porteuse fixe (9 dB de rugosité en moins). Correction plus franche, glissements plus lents.
inline EngineParams assistanteDouce() {
    EngineParams e = klubbotOriginal();
    e.ringModulator.trackRatio = 0.5;
    e.pitch.correction.smoothingMs = 70.0;
    e.pitch.correction.snapMinSemitones = 0.15;
    return e;
}

/// Roger Roger : fantassin robot à la voix fine, droite et métallique, réglé à l'oreille. Voix un peu
/// montée aux formants relevés, presque monocorde (intonation divisée par cinq, posée sur mi ou la, note
/// tenue jusqu'à une vraie pause), anneau qui suit la voix au tiers de sa hauteur, résonance métallique
/// à 600 Hz, grave coupé dès 460 Hz, saturation légère, nasillarde et très brillante.
inline EngineParams rogerRoger() {
    EngineParams e = klubbotOriginal();
    e.pitch.shiftSemitones = 4.0;
    e.pitch.formantFollow = 0.5;
    e.pitch.formantShiftSemitones = 4.5;
    e.pitch.mix = 0.9;
    e.pitch.outputDb = 1.6;
    e.pitch.correction.allowedNotes = (1u << 4) | (1u << 9);  // mi, la
    e.pitch.correction.amount = 1.0;
    e.pitch.correction.snapMinSemitones = 1.0;
    e.pitch.correction.snapMaxSemitones = 3.0;
    e.pitch.correction.smoothingMs = 0.0;     // sauts de note francs
    e.pitch.correction.intonation = 0.2;      // presque monocorde
    e.pitch.correction.syllableGapMs = 100.0;  // nouvelle note après une vraie pause seulement
    e.compressor.amount = 0.2;
    e.filter.frequencyHz = 460.0;
    e.ringModulator.frequencyHz = 700.0;  // porteuse hors de la voix (sons non voisés)
    e.ringModulator.trackRatio = 0.33;    // porteuse au tiers de la hauteur de la voix
    e.ringModulator.bias = 0.1;
    e.ringModulator.rectify = 0.2;
    e.ringModulator.spread = 0.25;
    e.ringModulator.mix = 1.0;
    e.resonator.frequencyHz = 600.0;
    e.resonator.oddHarmonics = true;
    e.resonator.feedback = 0.85;
    e.resonator.dry = 0.9;
    e.resonator.wet = 0.26;
    e.saturatorEnabled = true;
    e.saturator.driveDb = 10.0;
    e.saturator.asymmetry = 0.2;
    e.saturator.mix = 1.0;
    e.saturator.outputDb = -4.0;
    e.bandFilterEnabled = true;
    e.bandFilter.lowHz = 200.0;
    e.bandFilter.highHz = 8000.0;
    e.bandFilter.steep = false;
    e.bandFilter.peakHz = 1500.0;
    e.bandFilter.peakDb = 4.0;
    e.bandFilter.peakQ = 1.2;
    e.bandFilter.shelfHz = 2500.0;
    e.bandFilter.shelfDb = 11.0;
    e.bandFilter.mix = 1.0;
    e.bandFilter.outputDb = 0.0;
    return e;
}

/// Centurion de chrome : guerrier mécanique à la voix grave, parfaitement monocorde et bourdonnante. Toute la
/// voix ramenée sur un fa grave (87 Hz) et tenue sans la moindre inflexion, formants conservés, résonance
/// marquée sur toutes les harmoniques de cette note (bourdonnement de synthétiseur), modulation lente à
/// 31 Hz ; son centré sur le médium, comme un vieux synthétiseur vocal.
inline EngineParams centurionChrome() {
    EngineParams e = klubbotOriginal();
    e.pitch.shiftSemitones = 0.0;
    e.pitch.formantFollow = 0.0;  // formants conservés : la voix reste intelligible malgré la descente
    e.pitch.correction.monotoneMidi = 41;  // fa 2, 87,3 Hz
    e.pitch.correction.amount = 1.0;
    e.pitch.correction.smoothingMs = 4.0;  // lissage court : la note reste plate, sans les irrégularités de la voix
    e.pitch.outputDb = 0.0;
    e.filter.frequencyHz = 70.0;
    e.ringModulator.frequencyHz = 31.0;
    e.ringModulator.bias = 0.0;
    e.ringModulator.rectify = 0.0;
    e.ringModulator.spread = 0.15;
    e.ringModulator.mix = 0.8;
    e.resonator.frequencyHz = 87.307;
    e.resonator.oddHarmonics = false;
    e.resonator.feedback = 0.6;
    e.resonator.dry = 0.5;
    e.resonator.wet = 0.7;
    e.saturatorEnabled = true;
    e.saturator.driveDb = 12.0;
    e.saturator.asymmetry = 0.1;
    e.saturator.outputDb = -5.0;
    e.bandFilterEnabled = true;
    e.bandFilter.lowHz = 250.0;
    e.bandFilter.highHz = 5000.0;
    e.bandFilter.steep = true;
    e.bandFilter.peakHz = 1400.0;
    e.bandFilter.peakDb = 8.0;
    e.bandFilter.peakQ = 0.6;
    e.bandFilter.shelfHz = 2500.0;
    e.bandFilter.shelfDb = 5.0;
    return e;
}

/// Exterminator : robot menaçant et théâtral, rauque et grésillant. Voix plus grave à l'intonation exagérée
/// (aucune note imposée), modulation en anneau à 36 Hz sans voix d'origine, saturation forte et asymétrique,
/// médium agressif.
inline EngineParams exterminator() {
    EngineParams e = klubbotOriginal();
    e.pitch.shiftSemitones = -5.0;
    e.pitch.formantFollow = 0.2;
    e.pitch.correction.amount = 0.0;      // aucune note imposée : seule l'intonation est amplifiée
    e.pitch.correction.intonation = 2.0;  // déclamation
    e.filter.frequencyHz = 120.0;
    e.ringModulator.frequencyHz = 36.0;
    e.ringModulator.bias = 0.0;
    e.ringModulator.rectify = 0.0;
    e.ringModulator.spread = 0.0;
    e.ringModulator.mix = 1.0;
    e.resonatorEnabled = false;
    e.saturatorEnabled = true;
    e.saturator.driveDb = 22.0;
    e.saturator.asymmetry = 0.3;
    e.saturator.outputDb = -8.0;
    e.bandFilterEnabled = true;
    e.bandFilter.lowHz = 280.0;
    e.bandFilter.highHz = 7000.0;
    e.bandFilter.steep = true;
    e.bandFilter.peakHz = 900.0;
    e.bandFilter.peakDb = 8.0;
    e.bandFilter.peakQ = 0.7;
    e.bandFilter.shelfHz = 3000.0;
    e.bandFilter.shelfDb = 4.0;
    e.bandFilter.outputDb = -8.0;  // saturée, la voix paraît plus forte : ramenée au niveau des autres
    return e;
}

/// GLaGLa : intelligence artificielle froide, à la diction chantée. Chaque syllabe (ou chaque mot quand les
/// syllabes s'enchaînent sans consonne) est posée sur une note parfaitement plate : intonation largement
/// amplifiée pour une vraie mélodie, note choisie à la reprise de la voix puis tenue malgré ses glissements,
/// sauts nets d'une note à l'autre ; un peu plus grave, voile métallique, claire.
inline EngineParams glagla() {
    EngineParams e = klubbotOriginal();
    e.pitch.shiftSemitones = -2.0;
    e.pitch.formantFollow = 0.3;
    e.pitch.correction.allowedNotes = 0xFFFu;
    e.pitch.correction.amount = 1.0;
    e.pitch.correction.snapMinSemitones = 0.0;
    e.pitch.correction.snapMaxSemitones = 3.5;  // accroche : la syllabe garde sa note
    e.pitch.correction.smoothingMs = 4.0;       // notes plates, sauts nets
    e.pitch.correction.intonation = 2.5;
    e.pitch.correction.syllableGapMs = 20.0;
    e.pitch.outputDb = 0.0;
    e.filter.frequencyHz = 100.0;
    e.ringModulator.frequencyHz = 77.0;
    e.ringModulator.bias = 0.0;
    e.ringModulator.mix = 0.25;
    e.resonator.frequencyHz = 160.0;
    e.resonator.oddHarmonics = false;
    e.resonator.feedback = 0.4;
    e.resonator.dry = 0.7;
    e.resonator.wet = 0.4;
    e.bandFilterEnabled = true;
    e.bandFilter.lowHz = 150.0;
    e.bandFilter.highHz = 8000.0;
    e.bandFilter.steep = false;
    e.bandFilter.peakHz = 1200.0;
    e.bandFilter.peakDb = 7.0;
    e.bandFilter.peakQ = 0.5;
    e.bandFilter.shelfHz = 2500.0;
    e.bandFilter.shelfDb = 6.0;
    return e;
}

/// AL : ordinateur de bord qui parle par l'interphone. Voix calme un peu plus grave, intonation libre, réduite
/// à la bande d'un téléphone (500 Hz–3,4 kHz) avec un médium nasillard, grain de ligne et numérisation
/// grossière.
inline EngineParams al() {
    EngineParams e = klubbotOriginal();
    e.pitch.shiftSemitones = -4.0;
    e.pitch.formantFollow = 0.5;
    e.pitch.correctionEnabled = false;
    e.pitch.outputDb = 0.0;
    e.filter.frequencyHz = 250.0;
    e.ringModulatorEnabled = false;
    e.resonatorEnabled = false;
    e.saturatorEnabled = true;
    e.saturator.driveDb = 12.0;
    e.saturator.asymmetry = 0.15;
    e.saturator.outputDb = -5.0;
    e.bitcrusherEnabled = true;
    e.bitcrusher.rateHz = 11025.0;
    e.bitcrusher.bits = 11.0;
    e.bitcrusher.mix = 0.5;
    e.bandFilterEnabled = true;
    e.bandFilter.lowHz = 500.0;
    e.bandFilter.highHz = 3400.0;
    e.bandFilter.steep = true;
    e.bandFilter.peakHz = 1700.0;
    e.bandFilter.peakDb = 10.0;
    e.bandFilter.peakQ = 0.8;
    e.bandFilter.shelfHz = 2500.0;
    e.bandFilter.shelfDb = 2.0;
    return e;
}

/// MUR-e : petit robot attachant, clair et électronique. Voix un peu montée aux formants de petit gabarit,
/// intonation amplifiée sur des notes, rejointes par des glissements que la porteuse suiveuse (deux fois la
/// hauteur) et une résonance métallique rendent synthétiques ; grain numérique léger.
inline EngineParams murE() {
    EngineParams e = klubbotOriginal();
    e.pitch.shiftSemitones = 3.0;
    e.pitch.formantFollow = 1.0;
    e.pitch.formantShiftSemitones = 4.0;
    e.pitch.correction.allowedNotes = 0xFFFu;
    e.pitch.correction.amount = 1.0;
    e.pitch.correction.snapMinSemitones = 0.0;
    e.pitch.correction.snapMaxSemitones = 2.0;
    e.pitch.correction.smoothingMs = 80.0;  // lissage long : la voix glisse d'une note à l'autre
    e.pitch.correction.intonation = 2.5;
    e.pitch.correction.syllableGapMs = 20.0;
    e.filter.frequencyHz = 200.0;
    e.ringModulator.trackRatio = 2.0;
    e.ringModulator.mix = 0.5;
    e.resonator.frequencyHz = 440.0;
    e.resonator.oddHarmonics = false;
    e.resonator.feedback = 0.6;
    e.resonator.dry = 0.8;
    e.resonator.wet = 0.4;
    e.bitcrusherEnabled = true;
    e.bitcrusher.rateHz = 16000.0;
    e.bitcrusher.bits = 10.0;
    e.bitcrusher.mix = 0.3;
    e.bandFilterEnabled = true;
    e.bandFilter.lowHz = 200.0;
    e.bandFilter.highHz = 6000.0;
    e.bandFilter.steep = true;
    e.bandFilter.peakHz = 2000.0;
    e.bandFilter.peakDb = 4.0;
    e.bandFilter.peakQ = 0.8;
    e.bandFilter.shelfHz = 3000.0;
    e.bandFilter.shelfDb = 3.0;
    e.bandFilter.outputDb = 4.0;  // niveau des autres voix
    return e;
}

/// Preset d'usine : identifiant stable (enregistré par les hôtes), nom affiché, réglages.
struct FactoryPreset {
    const char* id;
    const char* name;
    EngineParams (*make)();
};

inline const std::array<FactoryPreset, 8>& factoryPresets() {
    static const std::array<FactoryPreset, 8> list = {{
        {"klubbot_original", "KlubBot Original", &klubbotOriginal},
        {"assistante_douce", "Assistante douce", &assistanteDouce},
        {"roger_roger", "Roger Roger", &rogerRoger},
        {"centurion_chrome", "Centurion de chrome", &centurionChrome},
        {"exterminator", "Exterminator", &exterminator},
        {"glagla", "GLaGLa", &glagla},
        {"al", "AL", &al},
        {"mur_e", "MUR-e", &murE},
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
