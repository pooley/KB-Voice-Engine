#pragma once
#include <array>
#include <cstring>

#include "kbve/Compressor.h"
#include "kbve/Engine.h"
#include "kbve/Filter.h"
#include "kbve/Pitch.h"
#include "kbve/Resonator.h"
#include "kbve/RingModulator.h"

namespace kbve::presets {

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

/// KlubBot Clear : la voix de KlubBot, plus claire et plus présente. Réglée à l'oreille dans OBS à partir de KlubBot
/// Original : porteuse pure, résonance un peu plus marquée, et un filtre de bande large qui relève la présence et
/// surtout les aigus (brillance), au même niveau que les autres voix. L'intonation reste celle d'Original (1) : celle
/// qui était amplifiée (1,5) a été ramenée à l'oreille, dans OBS, en décembre 2026.
inline EngineParams klubbotClear() {
    EngineParams e = klubbotOriginal();
    e.pitchEnabled = true;
    e.pitch.shiftSemitones = 4.44;
    e.pitch.formantFollow = 1.0;
    e.pitch.formantShiftSemitones = 0.0;
    e.pitch.mix = 1.0;
    e.pitch.outputDb = 1.15;
    e.pitch.correctionEnabled = true;
    e.pitch.correction.amount = 1.0;
    e.pitch.correction.allowedNotes = 2116u;
    e.pitch.correction.snapMinSemitones = 0.25;
    e.pitch.correction.snapMaxSemitones = 2.65;
    e.pitch.correction.smoothingMs = 50.0;
    e.pitch.correction.monotoneMidi = -1;
    e.pitch.correction.intonation = 1.0;
    e.pitch.correction.syllableGapMs = 0.0;
    e.compressorEnabled = true;
    e.compressor.amount = 1.0;
    e.filterEnabled = true;
    e.filter.frequencyHz = 154.35;
    e.ringModulatorEnabled = true;
    e.ringModulator.frequencyHz = 70.0;
    e.ringModulator.trackRatio = 0.0;
    e.ringModulator.bias = 0.0;
    e.ringModulator.rectify = 0.0;
    e.ringModulator.spread = 0.3;
    e.ringModulator.mix = 1.0;
    e.resonatorEnabled = true;
    e.resonator.frequencyHz = 119.587;
    e.resonator.oddHarmonics = true;
    e.resonator.feedback = 0.8;
    e.resonator.dry = 0.3;
    e.resonator.wet = 0.8;
    e.saturatorEnabled = false;
    e.saturator.driveDb = 12.0;
    e.saturator.asymmetry = 0.0;
    e.saturator.mix = 1.0;
    e.saturator.outputDb = 0.0;
    e.bitcrusherEnabled = false;
    e.bitcrusher.rateHz = 8000.0;
    e.bitcrusher.bits = 8.0;
    e.bitcrusher.mix = 1.0;
    e.bandFilterEnabled = true;
    e.bandFilter.lowHz = 100.0;
    e.bandFilter.highHz = 15000.0;
    e.bandFilter.steep = true;
    e.bandFilter.peakHz = 3301.8;
    e.bandFilter.peakDb = 2.4;
    e.bandFilter.peakQ = 2.02;
    e.bandFilter.shelfHz = 4000.0;
    e.bandFilter.shelfDb = 9.0;
    e.bandFilter.mix = 0.7;
    e.bandFilter.outputDb = -0.6;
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

/// Exterminator : robot menaçant et théâtral, rauque et grésillant. Réglé à l'oreille dans OBS. Voix plus grave
/// à l'intonation exagérée (aucune note imposée), modulation en anneau très lente (20 Hz) sans voix d'origine,
/// saturation forte et asymétrique, médium agressif et aigus poussés.
inline EngineParams exterminator() {
    EngineParams e = klubbotOriginal();
    e.pitchEnabled = true;
    e.pitch.shiftSemitones = -5.0;
    e.pitch.formantFollow = 0.2;
    e.pitch.formantShiftSemitones = 0.0;
    e.pitch.mix = 1.0;
    e.pitch.outputDb = 1.15;
    e.pitch.correctionEnabled = true;
    e.pitch.correction.amount = 0.0;
    e.pitch.correction.allowedNotes = 2116u;
    e.pitch.correction.snapMinSemitones = 0.25;
    e.pitch.correction.snapMaxSemitones = 2.65;
    e.pitch.correction.smoothingMs = 50.0;
    e.pitch.correction.monotoneMidi = -1;
    e.pitch.correction.intonation = 2.0;
    e.pitch.correction.syllableGapMs = 0.0;
    e.compressorEnabled = true;
    e.compressor.amount = 1.0;
    e.filterEnabled = true;
    e.filter.frequencyHz = 20.0;
    e.ringModulatorEnabled = true;
    e.ringModulator.frequencyHz = 20.0;
    e.ringModulator.trackRatio = 0.0;
    e.ringModulator.bias = 0.0;
    e.ringModulator.rectify = 0.0;
    e.ringModulator.spread = 0.0;
    e.ringModulator.mix = 1.0;
    e.resonatorEnabled = false;
    e.resonator.frequencyHz = 119.587;
    e.resonator.oddHarmonics = true;
    e.resonator.feedback = 0.76839;
    e.resonator.dry = 0.30735;
    e.resonator.wet = 0.76383;
    e.saturatorEnabled = true;
    e.saturator.driveDb = 23.0;
    e.saturator.asymmetry = 0.15;
    e.saturator.mix = 1.0;
    e.saturator.outputDb = -8.0;
    e.bitcrusherEnabled = false;
    e.bitcrusher.rateHz = 8000.0;
    e.bitcrusher.bits = 8.0;
    e.bitcrusher.mix = 1.0;
    e.bandFilterEnabled = true;
    e.bandFilter.lowHz = 280.0;
    e.bandFilter.highHz = 7000.0;
    e.bandFilter.steep = true;
    e.bandFilter.peakHz = 900.0;
    e.bandFilter.peakDb = 8.0;
    e.bandFilter.peakQ = 0.7;
    e.bandFilter.shelfHz = 2000.0;
    e.bandFilter.shelfDb = 5.0;
    e.bandFilter.mix = 1.0;
    e.bandFilter.outputDb = -8.0;
    return e;
}

/// GLaGLa : intelligence artificielle froide, à la diction chantée. Réglé à l'oreille dans OBS. Chaque syllabe est
/// posée sur une note plate, la plus proche parmi toutes : note choisie à la reprise de la voix puis tenue malgré
/// ses glissements, sauts nets d'une note à l'autre, intonation un peu amplifiée ; voix plus grave aux formants
/// légèrement remontés (côté artificiel), voile métallique (résonances à 100 Hz, harmoniques impaires), claire.
inline EngineParams glagla() {
    EngineParams e = klubbotOriginal();
    e.pitchEnabled = true;
    e.pitch.shiftSemitones = -3.0;
    e.pitch.formantFollow = 0.15;
    e.pitch.formantShiftSemitones = 1.5;
    e.pitch.mix = 1.0;
    e.pitch.outputDb = 0.0;
    e.pitch.correctionEnabled = true;
    e.pitch.correction.amount = 1.0;
    e.pitch.correction.allowedNotes = 0xFFFu;  // toutes les notes : chaque syllabe sur le demi-ton le plus proche
    e.pitch.correction.snapMinSemitones = 0.0;
    e.pitch.correction.snapMaxSemitones = 3.5;  // accroche : la syllabe garde sa note
    e.pitch.correction.smoothingMs = 4.0;  // notes plates, sauts nets
    e.pitch.correction.monotoneMidi = -1;
    e.pitch.correction.intonation = 1.4;
    e.pitch.correction.syllableGapMs = 40.0;
    e.compressorEnabled = true;
    e.compressor.amount = 0.7;
    e.filterEnabled = true;
    e.filter.frequencyHz = 150.0;
    e.ringModulatorEnabled = false;
    e.ringModulator.frequencyHz = 54.0;
    e.ringModulator.trackRatio = 0.0;
    e.ringModulator.bias = 0.0;
    e.ringModulator.rectify = 0.0;
    e.ringModulator.spread = 0.67;
    e.ringModulator.mix = 0.25;
    e.resonatorEnabled = true;
    e.resonator.frequencyHz = 100.0;
    e.resonator.oddHarmonics = true;
    e.resonator.feedback = 0.59;
    e.resonator.dry = 0.5;
    e.resonator.wet = 0.66;
    e.saturatorEnabled = false;
    e.saturator.driveDb = 12.0;
    e.saturator.asymmetry = 0.0;
    e.saturator.mix = 1.0;
    e.saturator.outputDb = 0.0;
    e.bitcrusherEnabled = false;
    e.bitcrusher.rateHz = 8000.0;
    e.bitcrusher.bits = 8.0;
    e.bitcrusher.mix = 1.0;
    e.bandFilterEnabled = true;
    e.bandFilter.lowHz = 150.0;
    e.bandFilter.highHz = 8000.0;
    e.bandFilter.steep = false;
    e.bandFilter.peakHz = 3000.0;
    e.bandFilter.peakDb = 2.5;
    e.bandFilter.peakQ = 0.5;
    e.bandFilter.shelfHz = 2500.0;
    e.bandFilter.shelfDb = 3.6;
    e.bandFilter.mix = 1.0;
    e.bandFilter.outputDb = 0.0;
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

/// MUR-e : petite créature électronique qui gazouille. Voix bien plus aiguë aux formants remontés moins que la
/// hauteur (pas d'effet « hélium »), aucune note imposée : la mélodie d'origine, très amplifiée, glisse librement.
/// Porteuse à la hauteur de la voix (harmoniques électroniques, sans grésillement), petit corps métallique
/// (résonance aiguë et courte), grain de vieux circuit, petit haut-parleur sans grave.
inline EngineParams murE() {
    EngineParams e = klubbotOriginal();
    e.pitchEnabled = true;
    e.pitch.shiftSemitones = 7.0;
    e.pitch.formantFollow = 0.5;
    e.pitch.formantShiftSemitones = 2.0;
    e.pitch.mix = 1.0;
    e.pitch.outputDb = 0.0;
    e.pitch.correctionEnabled = true;
    e.pitch.correction.amount = 0.0;
    e.pitch.correction.allowedNotes = 0xFFFu;
    e.pitch.correction.snapMinSemitones = 0.0;
    e.pitch.correction.snapMaxSemitones = 2.0;
    e.pitch.correction.smoothingMs = 80.0;
    e.pitch.correction.monotoneMidi = -1;
    e.pitch.correction.intonation = 3.0;
    e.pitch.correction.syllableGapMs = 0.0;
    e.compressorEnabled = true;
    e.compressor.amount = 0.8;
    e.filterEnabled = true;
    e.filter.frequencyHz = 250.0;
    e.ringModulatorEnabled = true;
    e.ringModulator.frequencyHz = 70.0;
    e.ringModulator.trackRatio = 1.0;
    e.ringModulator.bias = 0.3;
    e.ringModulator.rectify = 0.0;
    e.ringModulator.spread = 0.2;
    e.ringModulator.mix = 0.35;
    e.resonatorEnabled = true;
    e.resonator.frequencyHz = 1200.0;
    e.resonator.oddHarmonics = false;
    e.resonator.feedback = 0.4;
    e.resonator.dry = 0.9;
    e.resonator.wet = 0.25;
    e.saturatorEnabled = false;
    e.saturator.driveDb = 12.0;
    e.saturator.asymmetry = 0.0;
    e.saturator.mix = 1.0;
    e.saturator.outputDb = 0.0;
    e.bitcrusherEnabled = true;
    e.bitcrusher.rateHz = 11025.0;
    e.bitcrusher.bits = 8.0;
    e.bitcrusher.mix = 0.25;
    e.bandFilterEnabled = true;
    e.bandFilter.lowHz = 400.0;
    e.bandFilter.highHz = 7000.0;
    e.bandFilter.steep = true;
    e.bandFilter.peakHz = 2500.0;
    e.bandFilter.peakDb = 5.0;
    e.bandFilter.peakQ = 1.0;
    e.bandFilter.shelfHz = 4000.0;
    e.bandFilter.shelfDb = 2.0;
    e.bandFilter.mix = 1.0;
    e.bandFilter.outputDb = 4.5;
    return e;
}

// --- Presets grand public : radio et téléphone, créatures, fun ---
// Ils partent d'une voix neutre (tous les modules coupés) et n'allument que ce dont ils ont besoin. Seuls des
// réglages de la table (Parameters.h) sont touchés : un hôte qui ne garde que ceux-là les retrouve à l'identique.
// Le gain de sortie du filtre de bande (dernier module) ramène chaque voix au niveau des voix de robot.

/// Voix neutre : tous les modules coupés, rien ne change la voix.
inline EngineParams cleanVoice() {
    EngineParams e = klubbotOriginal();
    e.pitchEnabled = false;
    e.pitch.shiftSemitones = 0.0;
    e.pitch.formantFollow = 0.0;
    e.pitch.formantShiftSemitones = 0.0;
    e.pitch.outputDb = 0.0;
    e.pitch.correctionEnabled = false;
    e.pitch.correction.amount = 0.0;
    e.pitch.correction.intonation = 1.0;
    e.compressorEnabled = false;
    e.filterEnabled = false;
    e.ringModulatorEnabled = false;
    e.resonatorEnabled = false;
    e.saturatorEnabled = false;
    e.bitcrusherEnabled = false;
    e.bandFilterEnabled = false;
    return e;
}

/// Clean Speech : la voix telle quelle, nettoyée pour la diffusion (église, école, conférence, stream). Coupe-bas à
/// 90 Hz (souffle, bruits de pied de micro, grondement), compression classique légère (2,5:1 au-dessus de -18 dB
/// crête, attaque 10 ms, retour 150 ms) qui tient les pointes sans écraser la voix, de-esser (sifflantes au-dessus
/// de 6 kHz, seuil -32 dB, 6 dB au plus). Rien d'autre : ni hauteur, ni timbre, ni effet. Contrairement aux voix
/// créatives, elle garde le niveau moyen de la voix d'origine (compensation réglée sur le corpus de référence) :
/// on l'ajoute à un micro sans que le volume ne change.
inline EngineParams cleanSpeech() {
    EngineParams e = cleanVoice();
    e.compressorEnabled = true;
    e.compressor.amount = 0.0;  // pas de nivellement KlubBot (il remonterait le bruit de fond)
    e.compressor.thresholdDb = -18.0;
    e.compressor.ratio = 2.5;
    e.compressor.classicAttackMs = 10.0;
    e.compressor.classicReleaseMs = 150.0;
    e.compressor.makeupDb = 5.7;
    e.filterEnabled = true;
    e.filter.frequencyHz = 90.0;
    e.deEsserEnabled = true;
    e.deEsser.frequencyHz = 6000.0;
    e.deEsser.thresholdDb = -32.0;
    e.deEsser.rangeDb = 6.0;
    return e;
}

// Les autres voix de la famille « Voix et parole » partent de Clean Speech (coupe-bas, compression classique,
// de-esser) et ont chacune leur signature. Bases de travail : réglées sur la voix de synthèse du corpus, à affiner
// sur de vrais micros. Toutes gardent le niveau moyen de la voix d'origine (gain de sortie du filtre de bande).

/// Couleur d'une voix « Voix et parole » : filtre de bande ouvert (20 Hz – `highHz`, 12 dB par octave), dont seules
/// la cloche et l'étagère d'aigus colorent la voix.
inline void voiceTone(EngineParams& e, double peakHz, double peakDb, double peakQ, double shelfHz, double shelfDb,
                      double highHz, double outputDb) {
    e.bandFilterEnabled = true;
    e.bandFilter.lowHz = 20.0;
    e.bandFilter.highHz = highHz;
    e.bandFilter.steep = false;
    e.bandFilter.peakHz = peakHz;
    e.bandFilter.peakDb = peakDb;
    e.bandFilter.peakQ = peakQ;
    e.bandFilter.shelfHz = shelfHz;
    e.bandFilter.shelfDb = shelfDb;
    e.bandFilter.mix = 1.0;
    e.bandFilter.outputDb = outputDb;
}

/// Warm Voice : la chaleur. Harmoniques paires d'une saturation légère (3,6 % sur un son tenu), corps relevé vers
/// 180 Hz, air un peu adouci, compression douce (2:1).
inline EngineParams warmVoice() {
    EngineParams e = cleanSpeech();
    e.filter.frequencyHz = 70.0;
    e.compressor.thresholdDb = -20.0;
    e.compressor.ratio = 2.0;
    e.compressor.classicAttackMs = 15.0;
    e.compressor.classicReleaseMs = 200.0;
    e.saturatorEnabled = true;
    e.saturator.driveDb = 12.0;
    e.saturator.asymmetry = 0.35;
    e.saturator.mix = 0.4;
    e.saturator.outputDb = 0.0;
    voiceTone(e, 180.0, 3.0, 0.8, 6000.0, -2.0, 12000.0, -7.47);
    e.deEsser.rangeDb = 4.0;
    return e;
}

/// Broadcast : la densité. Un peu de nivellement KlubBot (30 % : les passages faibles remontent, le bruit de la pièce
/// aussi) et une compression ferme (4:1 au-dessus de -24 dB) ; corps plein vers 150 Hz, présence large.
inline EngineParams broadcast() {
    EngineParams e = cleanSpeech();
    e.filter.frequencyHz = 100.0;
    e.compressor.amount = 0.3;
    e.compressor.thresholdDb = -24.0;
    e.compressor.ratio = 4.0;
    e.compressor.classicAttackMs = 5.0;
    e.compressor.classicReleaseMs = 120.0;
    voiceTone(e, 150.0, 2.5, 0.7, 3000.0, 2.0, 20000.0, 3.71);
    e.deEsser.thresholdDb = -30.0;
    return e;
}

/// Soft Spoken : la douceur. Dynamique presque intacte (1,5:1, attaque lente), creux dans la zone dure vers 3 kHz,
/// air adouci, sifflantes tenues de près.
inline EngineParams softSpoken() {
    EngineParams e = cleanSpeech();
    e.filter.frequencyHz = 60.0;
    e.compressor.thresholdDb = -26.0;
    e.compressor.ratio = 1.5;
    e.compressor.classicAttackMs = 30.0;
    e.compressor.classicReleaseMs = 300.0;
    voiceTone(e, 3000.0, -2.5, 0.7, 6000.0, -3.0, 20000.0, 0.90);
    e.deEsser.frequencyHz = 5500.0;
    e.deEsser.thresholdDb = -36.0;
    e.deEsser.rangeDb = 8.0;
    return e;
}

/// Clear & Present : la clarté qui passe devant le jeu. Moins de grave (coupe-bas à 160 Hz), présence et air
/// nettement relevés, compression rapide (3:1) ; le de-esser tient les sifflantes que le relief fait ressortir.
inline EngineParams clearPresent() {
    EngineParams e = cleanSpeech();
    e.filter.frequencyHz = 160.0;
    e.compressor.thresholdDb = -22.0;
    e.compressor.ratio = 3.0;
    e.compressor.classicAttackMs = 3.0;
    e.compressor.classicReleaseMs = 100.0;
    voiceTone(e, 4000.0, 5.0, 1.0, 8000.0, 5.0, 20000.0, 3.39);
    e.deEsser.frequencyHz = 6500.0;
    e.deEsser.thresholdDb = -30.0;
    e.deEsser.rangeDb = 8.0;
    return e;
}

/// Bande passante d'un petit haut-parleur ou d'une ligne : `low`–`high` Hz, résonance `peakDb` à `peakHz`.
inline void band(EngineParams& e, double low, double high, bool steep, double peakHz, double peakDb, double peakQ,
                 double outputDb) {
    e.bandFilterEnabled = true;
    e.bandFilter.lowHz = low;
    e.bandFilter.highHz = high;
    e.bandFilter.steep = steep;
    e.bandFilter.peakHz = peakHz;
    e.bandFilter.peakDb = peakDb;
    e.bandFilter.peakQ = peakQ;
    e.bandFilter.shelfHz = 4000.0;
    e.bandFilter.shelfDb = 0.0;
    e.bandFilter.mix = 1.0;
    e.bandFilter.outputDb = outputDb;
}

/// Écho : répétitions toutes les `timeMs`, renvoyées à `feedback`, assombries au-dessus de `toneHz`.
inline void withDelay(EngineParams& e, double timeMs, double feedback, double toneHz, double mix, bool pingPong = false) {
    e.delayEnabled = true;
    e.delay.timeMs = timeMs;
    e.delay.feedback = feedback;
    e.delay.toneHz = toneHz;
    e.delay.pingPong = pingPong;
    e.delay.mix = mix;
}

/// Réverbération : pièce de taille `size` (0..1), extinction en `decaySeconds`, aigus éteints plus vite au-dessus
/// de `toneHz`, premières réflexions après `preDelayMs`.
inline void withReverb(EngineParams& e, double size, double decaySeconds, double toneHz, double preDelayMs, double mix) {
    e.reverbEnabled = true;
    e.reverb.size = size;
    e.reverb.decaySeconds = decaySeconds;
    e.reverb.toneHz = toneHz;
    e.reverb.preDelayMs = preDelayMs;
    e.reverb.mix = mix;
}

/// Vieille radio : poste à lampes des années 40. Bande étroite au médium nasillard, chaleur d'une saturation douce,
/// léger grain d'un vieil enregistrement, dynamique tassée ; le poste joue dans une petite pièce.
inline EngineParams vieilleRadio() {
    EngineParams e = cleanVoice();
    e.compressorEnabled = true;
    e.compressor.amount = 0.6;
    e.saturatorEnabled = true;
    e.saturator.driveDb = 12.0;
    e.saturator.asymmetry = 0.15;
    e.saturator.mix = 0.6;
    e.saturator.outputDb = -4.0;
    e.bitcrusherEnabled = true;
    e.bitcrusher.rateHz = 11025.0;
    e.bitcrusher.bits = 10.0;
    e.bitcrusher.mix = 0.2;
    withReverb(e, 0.2, 0.5, 4000.0, 5.0, 0.12);
    band(e, 300.0, 3500.0, true, 1200.0, 4.0, 0.7, -8.0);  // même niveau que les voix de robot
    return e;
}

/// Téléphone : ligne numérique. Bande téléphonique (300 Hz–3,4 kHz), échantillonnage à 8 kHz, un peu de dureté.
inline EngineParams telephone() {
    EngineParams e = cleanVoice();
    e.compressorEnabled = true;
    e.compressor.amount = 0.6;
    e.saturatorEnabled = true;
    e.saturator.driveDb = 6.0;
    e.saturator.mix = 0.3;
    e.saturator.outputDb = -2.0;
    e.bitcrusherEnabled = true;
    e.bitcrusher.rateHz = 8000.0;
    e.bitcrusher.bits = 12.0;
    e.bitcrusher.mix = 0.5;
    band(e, 300.0, 3400.0, true, 1800.0, 3.0, 1.0, -3.5);  // même niveau que les voix de robot
    return e;
}

/// Talkie-walkie : radio portative poussée à fond. Bande très étroite, médium criard, saturation forte, et le grain
/// bien audible d'une transmission numérique bas de gamme.
inline EngineParams talkieWalkie() {
    EngineParams e = cleanVoice();
    e.compressorEnabled = true;
    e.compressor.amount = 0.8;
    e.saturatorEnabled = true;
    e.saturator.driveDb = 20.0;
    e.saturator.asymmetry = 0.2;
    e.saturator.mix = 0.8;
    e.saturator.outputDb = -8.0;
    e.bitcrusherEnabled = true;
    e.bitcrusher.rateHz = 5000.0;
    e.bitcrusher.bits = 6.0;
    e.bitcrusher.mix = 0.45;
    band(e, 500.0, 2800.0, true, 1500.0, 6.0, 1.2, -6.5);  // même niveau que les voix de robot
    return e;
}

/// Mégaphone : pavillon qui sature, en plein air. Bande de haut-parleur à pavillon, médium aigu très présent,
/// saturation forte, légère résonance de cornet ; l'écho court d'une façade et la réverbération de la rue.
inline EngineParams megaphone() {
    EngineParams e = cleanVoice();
    e.compressorEnabled = true;
    e.compressor.amount = 0.8;
    e.resonatorEnabled = true;
    e.resonator.frequencyHz = 700.0;
    e.resonator.oddHarmonics = false;
    e.resonator.feedback = 0.3;
    e.resonator.dry = 0.9;
    e.resonator.wet = 0.3;
    e.saturatorEnabled = true;
    e.saturator.driveDb = 24.0;
    e.saturator.asymmetry = 0.1;
    e.saturator.mix = 1.0;
    e.saturator.outputDb = -10.0;
    withDelay(e, 110.0, 0.15, 2500.0, 0.25);
    withReverb(e, 0.8, 1.6, 3000.0, 40.0, 0.18);
    band(e, 600.0, 4000.0, true, 2000.0, 8.0, 1.0, -8.0);  // même niveau que les voix de robot
    return e;
}

/// Alien : voix venue d'ailleurs. Hauteur un peu montée mais formants très descendus (un corps qui ne colle pas
/// à la voix), intonation qui ondule, battement d'une porteuse fixe mêlé à la voix, petite résonance ; un écho qui
/// passe d'un côté à l'autre.
inline EngineParams alien() {
    EngineParams e = cleanVoice();
    e.pitchEnabled = true;
    e.pitch.shiftSemitones = 2.0;
    e.pitch.formantFollow = 0.0;
    e.pitch.formantShiftSemitones = -5.0;
    e.pitch.correctionEnabled = true;
    e.pitch.correction.amount = 0.0;  // aucune note imposée : seule l'intonation est amplifiée
    e.pitch.correction.intonation = 1.8;
    e.ringModulatorEnabled = true;
    e.ringModulator.frequencyHz = 180.0;
    e.ringModulator.trackRatio = 0.0;
    e.ringModulator.bias = 0.4;
    e.ringModulator.rectify = 0.0;
    e.ringModulator.spread = 0.3;
    e.ringModulator.mix = 0.4;
    e.resonatorEnabled = true;
    e.resonator.frequencyHz = 300.0;
    e.resonator.oddHarmonics = false;
    e.resonator.feedback = 0.5;
    e.resonator.dry = 0.8;
    e.resonator.wet = 0.3;
    withDelay(e, 180.0, 0.35, 4000.0, 0.25, true);
    band(e, 150.0, 8000.0, false, 2500.0, 3.0, 1.0, -2.0);  // même niveau que les voix de robot
    return e;
}

/// Géant : grand corps. Voix bien plus grave aux formants qui descendent en partie (une grande cage
/// thoracique, pas un ralenti), poitrine renforcée, aigus adoucis ; la voix remplit une caverne.
inline EngineParams geant() {
    EngineParams e = cleanVoice();
    e.pitchEnabled = true;
    e.pitch.shiftSemitones = -7.0;
    e.pitch.formantFollow = 0.6;
    e.compressorEnabled = true;
    e.compressor.amount = 0.5;
    withReverb(e, 0.9, 2.2, 3500.0, 30.0, 0.2);
    band(e, 40.0, 9000.0, false, 120.0, 3.0, 0.7, -5.0);  // même niveau que les voix de robot
    e.bandFilter.shelfHz = 4000.0;
    e.bandFilter.shelfDb = -3.0;
    return e;
}

/// Lutin : petit être espiègle. Voix montée aux formants de petit gabarit, intonation sautillante, brillante ; dans
/// une petite pièce claire.
inline EngineParams lutin() {
    EngineParams e = cleanVoice();
    e.pitchEnabled = true;
    e.pitch.shiftSemitones = 6.0;
    e.pitch.formantFollow = 0.6;
    e.pitch.formantShiftSemitones = 1.0;
    e.pitch.correctionEnabled = true;
    e.pitch.correction.amount = 0.0;
    e.pitch.correction.intonation = 1.6;
    withReverb(e, 0.25, 0.6, 9000.0, 5.0, 0.12);
    band(e, 200.0, 10000.0, false, 3000.0, 2.0, 1.0, -6.0);  // même niveau que les voix de robot
    e.bandFilter.shelfHz = 6000.0;
    e.bandFilter.shelfDb = 3.0;
    return e;
}

/// Démon : voix d'outre-tombe. Une octave plus bas, formants très graves, grondement d'une porteuse lente,
/// saturation rauque et asymétrique, grave poitrinaire ; une réverbération vaste et sombre.
inline EngineParams demon() {
    EngineParams e = cleanVoice();
    e.pitchEnabled = true;
    e.pitch.shiftSemitones = -12.0;
    e.pitch.formantFollow = 0.4;
    e.pitch.formantShiftSemitones = -3.0;
    e.compressorEnabled = true;
    e.compressor.amount = 0.6;
    e.ringModulatorEnabled = true;
    e.ringModulator.frequencyHz = 40.0;
    e.ringModulator.trackRatio = 0.0;
    e.ringModulator.bias = 0.5;
    e.ringModulator.rectify = 0.0;
    e.ringModulator.spread = 0.2;
    e.ringModulator.mix = 0.35;
    e.saturatorEnabled = true;
    e.saturator.driveDb = 18.0;
    e.saturator.asymmetry = 0.4;
    e.saturator.mix = 0.7;
    e.saturator.outputDb = -6.0;
    withReverb(e, 1.0, 3.5, 2000.0, 60.0, 0.3);
    band(e, 40.0, 6000.0, false, 200.0, 5.0, 0.8, -11.5);  // même niveau que les voix de robot
    return e;
}

/// Console 8 bits : voix de jeu vidéo rétro. Notes en marches nettes (chaque syllabe sur un demi-ton), voix montée,
/// son réduit à 4 bits et 6 kHz, petit haut-parleur.
inline EngineParams console8Bits() {
    EngineParams e = cleanVoice();
    e.pitchEnabled = true;
    e.pitch.shiftSemitones = 3.0;
    e.pitch.formantFollow = 1.0;
    e.pitch.correctionEnabled = true;
    e.pitch.correction.amount = 1.0;
    e.pitch.correction.allowedNotes = 0xFFFu;
    e.pitch.correction.snapMinSemitones = 0.0;
    e.pitch.correction.snapMaxSemitones = 1.0;
    e.pitch.correction.smoothingMs = 0.0;
    e.pitch.correction.monotoneMidi = -1;
    e.pitch.correction.intonation = 1.5;
    e.pitch.correction.syllableGapMs = 30.0;
    e.bitcrusherEnabled = true;
    e.bitcrusher.rateHz = 6000.0;
    e.bitcrusher.bits = 4.0;
    e.bitcrusher.mix = 1.0;
    band(e, 200.0, 5000.0, true, 1500.0, 0.0, 1.0, -6.5);  // même niveau que les voix de robot
    return e;
}

/// Hélium : la voix après un ballon d'hélium. Bien plus aiguë, formants qui suivent entièrement.
inline EngineParams helium() {
    EngineParams e = cleanVoice();
    e.pitchEnabled = true;
    e.pitch.shiftSemitones = 9.0;
    e.pitch.formantFollow = 1.0;
    band(e, 150.0, 12000.0, false, 1500.0, 0.0, 1.0, -6.5);  // même niveau que les voix de robot
    return e;
}

/// Écho de montagne : la voix renvoyée par la vallée. Répétitions espacées, qui s'assombrissent et s'éloignent, dans
/// le souffle de la vallée.
inline EngineParams echoMontagne() {
    EngineParams e = cleanVoice();
    e.delayEnabled = true;
    e.delay.timeMs = 420.0;
    e.delay.feedback = 0.45;
    e.delay.toneHz = 3500.0;
    e.delay.pingPong = false;
    e.delay.mix = 0.5;
    withReverb(e, 1.0, 2.5, 3000.0, 80.0, 0.15);
    band(e, 80.0, 12000.0, false, 1500.0, 0.0, 1.0, -7.0);  // même niveau que les voix de robot
    return e;
}

/// Fête foraine : l'aboyeur au micro, sur les haut-parleurs du manège. Bande de sono criarde, saturée, l'écho des
/// haut-parleurs lointains et le plein air.
inline EngineParams feteForaine() {
    EngineParams e = cleanVoice();
    e.compressorEnabled = true;
    e.compressor.amount = 0.8;
    e.saturatorEnabled = true;
    e.saturator.driveDb = 14.0;
    e.saturator.asymmetry = 0.1;
    e.saturator.mix = 0.6;
    e.saturator.outputDb = -6.0;
    withDelay(e, 160.0, 0.2, 3000.0, 0.3);
    withReverb(e, 0.9, 1.8, 3500.0, 50.0, 0.2);
    band(e, 400.0, 5000.0, true, 2200.0, 6.0, 1.0, -5.5);  // même niveau que les voix de robot
    return e;
}

/// DJ old school : la voix d'antenne des radios FM. Très compressée, poitrine et brillance poussées, un soupçon de
/// saturation, un écho « dub » et une petite réverbération de studio.
inline EngineParams djOldSchool() {
    EngineParams e = cleanVoice();
    e.compressorEnabled = true;
    e.compressor.amount = 1.0;
    e.saturatorEnabled = true;
    e.saturator.driveDb = 8.0;
    e.saturator.mix = 0.3;
    e.saturator.outputDb = -2.0;
    withDelay(e, 375.0, 0.35, 2500.0, 0.2);
    withReverb(e, 0.4, 1.2, 7000.0, 10.0, 0.12);
    band(e, 60.0, 12000.0, false, 150.0, 4.0, 0.7, -9.0);  // même niveau que les voix de robot
    e.bandFilter.shelfHz = 5000.0;
    e.bandFilter.shelfDb = 4.0;
    return e;
}

/// Stade : l'annonceur sur la sono d'un stade. Bande de haut-parleur, voix tassée, l'écho des tribunes d'en face et
/// la longue réverbération de l'enceinte.
inline EngineParams stade() {
    EngineParams e = cleanVoice();
    e.compressorEnabled = true;
    e.compressor.amount = 0.9;
    withDelay(e, 180.0, 0.25, 2500.0, 0.3);
    withReverb(e, 1.0, 2.8, 3000.0, 90.0, 0.3);
    band(e, 250.0, 6000.0, true, 2500.0, 4.0, 1.0, -4.0);  // même niveau que les voix de robot
    return e;
}

/// Cathédrale : la voix sous les voûtes. Longue réverbération claire, premières réflexions lointaines.
inline EngineParams cathedrale() {
    EngineParams e = cleanVoice();
    withReverb(e, 1.0, 5.5, 5000.0, 40.0, 0.4);
    band(e, 100.0, 12000.0, false, 1500.0, 0.0, 1.0, -7.5);  // même niveau que les voix de robot
    return e;
}

/// Fantôme : une présence qui flotte. Voix un peu plus grave, mélodie aplatie (étrange, sans émotion), échos qui
/// passent d'un côté à l'autre, longue réverbération sourde.
inline EngineParams fantome() {
    EngineParams e = cleanVoice();
    e.pitchEnabled = true;
    e.pitch.shiftSemitones = -3.0;
    e.pitch.formantFollow = 0.0;
    e.pitch.formantShiftSemitones = 1.0;
    e.pitch.correctionEnabled = true;
    e.pitch.correction.amount = 0.0;
    e.pitch.correction.intonation = 0.4;
    withDelay(e, 300.0, 0.4, 3000.0, 0.25, true);
    withReverb(e, 0.9, 4.0, 3000.0, 30.0, 0.4);
    band(e, 200.0, 7000.0, false, 1500.0, 0.0, 1.0, -4.0);  // même niveau que les voix de robot
    return e;
}

/// Preset d'usine : identifiant stable (enregistré par les hôtes), nom affiché, réglages, famille (« robots »,
/// « radio », « creatures », « lieux », « fun » : l'hôte en traduit le nom).
struct FactoryPreset {
    const char* id;
    const char* name;
    EngineParams (*make)();
    const char* category;
};

/// Familles, dans l'ordre de la liste.
inline const auto& presetCategories() {
    static const std::array list{"parole", "robots", "radio", "creatures", "lieux", "fun"};
    return list;
}

/// Presets d'usine, dans l'ordre de la liste (la taille vient de la liste elle-même).
inline const auto& factoryPresets() {
    static const std::array list{
        FactoryPreset{"klubbot_original", "KlubBot Original", &klubbotOriginal, "robots"},
        FactoryPreset{"klubbot_clear", "KlubBot Clear", &klubbotClear, "robots"},
        FactoryPreset{"assistante_douce", "Assistante douce", &assistanteDouce, "robots"},
        FactoryPreset{"roger_roger", "Roger Roger", &rogerRoger, "robots"},
        FactoryPreset{"centurion_chrome", "Centurion de chrome", &centurionChrome, "robots"},
        FactoryPreset{"exterminator", "Exterminator", &exterminator, "robots"},
        FactoryPreset{"glagla", "GLaGLa", &glagla, "robots"},
        FactoryPreset{"al", "AL", &al, "robots"},
        FactoryPreset{"mur_e", "MUR-e", &murE, "robots"},
        FactoryPreset{"vieille_radio", "Vieille radio", &vieilleRadio, "radio"},
        FactoryPreset{"telephone", "Téléphone", &telephone, "radio"},
        FactoryPreset{"talkie_walkie", "Talkie-walkie", &talkieWalkie, "radio"},
        FactoryPreset{"megaphone", "Mégaphone", &megaphone, "radio"},
        FactoryPreset{"alien", "Alien", &alien, "creatures"},
        FactoryPreset{"geant", "Géant", &geant, "creatures"},
        FactoryPreset{"lutin", "Lutin", &lutin, "creatures"},
        FactoryPreset{"demon", "Démon", &demon, "creatures"},
        FactoryPreset{"fantome", "Fantôme", &fantome, "creatures"},
        FactoryPreset{"echo_montagne", "Écho de montagne", &echoMontagne, "lieux"},
        FactoryPreset{"stade", "Stade", &stade, "lieux"},
        FactoryPreset{"cathedrale", "Cathédrale", &cathedrale, "lieux"},
        FactoryPreset{"console_8_bits", "Console 8 bits", &console8Bits, "fun"},
        FactoryPreset{"helium", "Hélium", &helium, "fun"},
        FactoryPreset{"fete_foraine", "Fête foraine", &feteForaine, "fun"},
        FactoryPreset{"dj_old_school", "DJ old school", &djOldSchool, "fun"},
        FactoryPreset{"clean_speech", "Clean Speech", &cleanSpeech, "parole"},
        FactoryPreset{"warm_voice", "Warm Voice", &warmVoice, "parole"},
        FactoryPreset{"broadcast", "Broadcast", &broadcast, "parole"},
        FactoryPreset{"soft_spoken", "Soft Spoken", &softSpoken, "parole"},
        FactoryPreset{"clear_present", "Clear & Present", &clearPresent, "parole"},
    };
    return list;
}

/// Preset des filtres neufs, et de repli quand un preset a disparu : désigné par son identifiant, et non par sa place
/// dans la liste (réordonner la liste ne doit jamais changer le preset d'un filtre).
inline constexpr const char* kDefaultPresetId = "klubbot_original";

/// Preset d'usine par identifiant ; nullptr s'il n'existe pas.
inline const FactoryPreset* findPreset(const char* id) {
    for (const FactoryPreset& p : factoryPresets())
        if (std::strcmp(p.id, id) == 0) return &p;
    return nullptr;
}

}  // namespace kbve::presets
