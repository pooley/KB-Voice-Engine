// Tests du cœur DSP de KB Voice Engine.
// - Règles communes : sortie indépendante du découpage en blocs, remise à zéro reproductible,
//   silence en entrée = silence en sortie, aucune valeur non finie même sur une entrée extrême.
// - Compression classique, de-esser, Clean Speech, coût du traitement, fichiers de presets (version 0.2).
// - Valeurs de référence du preset KlubBot Original : réponse impulsionnelle du filtre et du
//   résonateur, gains du compresseur, composition spectrale du modulateur en anneau. Ce sont des
//   tests de non-régression du son.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "kbve/BandFilter.h"
#include "kbve/Bitcrusher.h"
#include "kbve/Chain.h"
#include "kbve/Compressor.h"
#include "kbve/DeEsser.h"
#include "kbve/Delay.h"
#include "kbve/Reverb.h"
#include "kbve/util/Biquad.h"
#include "kbve/Engine.h"
#include "kbve/Saturator.h"
#include "kbve/Filter.h"
#include "kbve/Pitch.h"
#include "kbve/PitchCorrector.h"
#include "kbve/Modules.h"
#include "kbve/EditHistory.h"
#include "kbve/ParameterValues.h"
#include "kbve/Preferences.h"
#include "kbve/PresetLibrary.h"
#include "kbve/QuickSettings.h"
#include "kbve/Parameters.h"
#include "kbve/PresetFile.h"
#include "kbve/Presets.h"
#include "kbve/Resonator.h"
#include "kbve/Texts.h"
#include "kbve/RingModulator.h"
#include "kbve/util/PitchDetector.h"
#include "kbve/util/StreamContinuity.h"

namespace {

int g_failures = 0;
int g_checks = 0;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        ++g_checks;                                                                    \
        if (!(cond)) {                                                                 \
            ++g_failures;                                                              \
            std::fprintf(stderr, "ÉCHEC %s:%d : %s\n", __FILE__, __LINE__, #cond);     \
        }                                                                              \
    } while (0)

#define CHECK_NEAR(a, b, tol)                                                                          \
    do {                                                                                               \
        ++g_checks;                                                                                    \
        const double va_ = (a), vb_ = (b);                                                             \
        if (!(std::fabs(va_ - vb_) <= (tol))) {                                                        \
            ++g_failures;                                                                              \
            std::fprintf(stderr, "ÉCHEC %s:%d : %s = %.6f, attendu %.6f ± %g\n", __FILE__, __LINE__, #a, \
                         va_, vb_, static_cast<double>(tol));                                          \
        }                                                                                              \
    } while (0)

constexpr double kRate = 44100.0;
constexpr double kPi = 3.14159265358979323846;

using Signal = std::vector<std::vector<float>>;  // [canal][échantillon]

/// Bruit pseudo-aléatoire reproductible + sinus : signal de test riche et non muet.
Signal testSignal(int channels, int frames) {
    Signal s(static_cast<std::size_t>(channels), std::vector<float>(static_cast<std::size_t>(frames)));
    std::uint32_t state = 12345;
    for (int i = 0; i < frames; ++i) {
        for (int c = 0; c < channels; ++c) {
            state = state * 1664525u + 1013904223u;
            const float noise = static_cast<float>(state >> 8) / 16777216.0f - 0.5f;
            // enveloppe lente : le compresseur passe par toute sa courbe
            const float level = 0.5f * (1.0f + static_cast<float>(std::sin(2.0 * kPi * 3.0 * i / kRate)));
            s[static_cast<std::size_t>(c)][static_cast<std::size_t>(i)] =
                level * (0.3f * noise + 0.4f * static_cast<float>(std::sin(2.0 * kPi * 220.0 * i / kRate + c)));
        }
    }
    return s;
}

Signal sine(int channels, int frames, double freq, double amplitude) {
    Signal s(static_cast<std::size_t>(channels), std::vector<float>(static_cast<std::size_t>(frames)));
    for (int i = 0; i < frames; ++i)
        for (auto& ch : s) ch[static_cast<std::size_t>(i)] = static_cast<float>(amplitude * std::sin(2.0 * kPi * freq * i / kRate));
    return s;
}

/// Traite un signal avec une chaîne fraîchement préparée, en blocs de `block` échantillons.
Signal render(const std::function<void(kbve::Chain&)>& build, Signal s, int block) {
    kbve::Chain chain;
    build(chain);
    const int channels = static_cast<int>(s.size());
    const int frames = static_cast<int>(s[0].size());
    chain.prepare({kRate, block, channels});
    std::vector<float*> p(s.size());
    for (int start = 0; start < frames; start += block) {
        const int n = std::min(block, frames - start);
        for (std::size_t c = 0; c < s.size(); ++c) p[c] = s[c].data() + start;
        chain.process(p.data(), channels, n);
    }
    return s;
}

bool identical(const Signal& a, const Signal& b) {
    for (std::size_t c = 0; c < a.size(); ++c)
        if (std::memcmp(a[c].data(), b[c].data(), a[c].size() * sizeof(float)) != 0) return false;
    return true;
}

/// Amplitude de la composante à `freq` (Hz) sur `frames` échantillons à partir de `start` (projection exacte).
double amplitudeAt(const std::vector<float>& x, double freq, int start, int frames) {
    double re = 0.0, im = 0.0;
    for (int i = 0; i < frames; ++i) {
        const double ph = 2.0 * kPi * freq * i / kRate;
        re += x[static_cast<std::size_t>(start + i)] * std::cos(ph);
        im += x[static_cast<std::size_t>(start + i)] * std::sin(ph);
    }
    return 2.0 * std::sqrt(re * re + im * im) / frames;
}

// Modules du preset KlubBot, recréés pour chaque rendu (état de départ identique).
struct KlubBotModules {
    kbve::Filter filter;
    kbve::Compressor compressor;
    kbve::Pitch pitch;
    kbve::RingModulator ringModulator;
    kbve::Resonator resonator;
    KlubBotModules() {
        filter.setParams(kbve::presets::klubbot_original::filter());
        compressor.setParams(kbve::presets::klubbot_original::compressor());
        pitch.setParams(kbve::presets::klubbot_original::pitch());
        ringModulator.setParams(kbve::presets::klubbot_original::ringModulator());
        resonator.setParams(kbve::presets::klubbot_original::resonator());
    }
    void addTo(kbve::Chain& c) {  // ordre du preset KlubBot Original
        c.add(pitch);
        c.add(compressor);
        c.add(filter);
        c.add(ringModulator);
        c.add(resonator);
    }
};

/// Son harmonique (fondamentale f0, 10 harmoniques décroissantes) : comme une voyelle tenue.
Signal harmonicTone(int channels, int frames, double f0, double amplitude) {
    Signal s(static_cast<std::size_t>(channels), std::vector<float>(static_cast<std::size_t>(frames)));
    for (int i = 0; i < frames; ++i) {
        double v = 0.0;
        for (int k = 1; k <= 10; ++k) v += std::pow(0.7, k - 1) * std::sin(2.0 * kPi * k * f0 * i / kRate);
        for (auto& ch : s) ch[static_cast<std::size_t>(i)] = static_cast<float>(amplitude * v / 2.5);
    }
    return s;
}

/// Fréquence dominante entre lo et hi (balayage fin de la projection exacte).
double dominantFrequency(const std::vector<float>& x, int start, int frames, double lo, double hi) {
    double best = lo, bestAmp = -1.0;
    for (double f = lo; f <= hi; f += 0.05) {
        const double a = amplitudeAt(x, f, start, frames);
        if (a > bestAmp) {
            bestAmp = a;
            best = f;
        }
    }
    return best;
}

void testBlockSizeIndependence() {
    const Signal input = testSignal(2, 20000);
    KlubBotModules ref;
    const Signal expected = render([&](kbve::Chain& c) { ref.addTo(c); }, input, 20000);
    for (int block : {1, 7, 64, 441, 480, 512, 1024, 4096}) {
        KlubBotModules m;
        const Signal out = render([&](kbve::Chain& c) { m.addTo(c); }, input, block);
        CHECK(identical(out, expected));
        if (!identical(out, expected)) std::fprintf(stderr, "   (blocs de %d)\n", block);
    }
}

void testResetReproducible() {
    KlubBotModules m;
    kbve::Chain chain;
    m.addTo(chain);
    chain.prepare({kRate, 512, 2});
    Signal a = testSignal(2, 8000), b = a;
    std::vector<float*> pa = {a[0].data(), a[1].data()}, pb = {b[0].data(), b[1].data()};
    chain.process(pa.data(), 2, 8000);
    chain.reset();
    chain.process(pb.data(), 2, 8000);
    CHECK(identical(a, b));
}

void testSilenceAndExtremes() {
    KlubBotModules m;
    Signal silence(2, std::vector<float>(5000, 0.0f));
    const Signal outSilence = render([&](kbve::Chain& c) { m.addTo(c); }, silence, 512);
    bool allZero = true;
    for (const auto& ch : outSilence)
        for (float v : ch) allZero = allZero && v == 0.0f;
    CHECK(allZero);

    KlubBotModules m2;
    Signal loud(2, std::vector<float>(20000));
    for (std::size_t i = 0; i < loud[0].size(); ++i) loud[0][i] = loud[1][i] = (i % 2 ? 1.0e6f : -1.0e6f);
    const Signal outLoud = render([&](kbve::Chain& c) { m2.addTo(c); }, loud, 512);
    bool finite = true;
    for (const auto& ch : outLoud)
        for (float v : ch) finite = finite && std::isfinite(v);
    CHECK(finite);
}

void testLatency() {
    KlubBotModules m;
    kbve::Chain chain;
    m.addTo(chain);
    chain.prepare({kRate, 512, 2});
    CHECK(m.pitch.latencySamples() == 1041);  // deux périodes à 85 Hz (44,1 kHz), sous les 24,4 ms visés
    CHECK(chain.latencySamples() == kbve::Compressor::kBlock + m.pitch.latencySamples());
}

void testPitchDetector() {
    // Sons harmoniques tenus : hauteur retrouvée à 3 cents près ; bruit et silence : non voisés.
    for (double f0 : {95.0, 150.0, 220.0, 330.0, 500.0}) {
        kbve::PitchDetector detector;
        detector.prepare(kRate, kbve::Pitch::kMinHz, kbve::Pitch::kMaxHz, kbve::Pitch::kHop);
        const Signal tone = harmonicTone(1, static_cast<int>(kRate), f0, 0.3);
        std::vector<double> cents;
        for (int i = 0; i < static_cast<int>(kRate); ++i) {
            kbve::PitchDetector::Estimate e;
            if (detector.push(tone[0][static_cast<std::size_t>(i)], i, e) && e.voiced)
                cents.push_back(1200.0 * std::log2(kRate / e.periodSamples / f0));
        }
        CHECK(cents.size() > 300);
        std::sort(cents.begin(), cents.end());
        const double median = cents.empty() ? 1e9 : cents[cents.size() / 2];
        CHECK_NEAR(median, 0.0, 3.0);
    }
    kbve::PitchDetector detector;
    detector.prepare(kRate, kbve::Pitch::kMinHz, kbve::Pitch::kMaxHz, kbve::Pitch::kHop);
    std::uint32_t state = 7;
    int estimates = 0, voiced = 0;
    for (int i = 0; i < static_cast<int>(kRate); ++i) {
        state = state * 1664525u + 1013904223u;
        kbve::PitchDetector::Estimate e;
        if (detector.push(0.2f * (static_cast<float>(state >> 8) / 16777216.0f - 0.5f), i, e)) {
            ++estimates;
            voiced += e.voiced ? 1 : 0;
        }
    }
    CHECK(voiced < estimates / 5);
}

void testPitchCorrector() {
    // Règle KlubBot autour de ré3 (MIDI 50) : libre à moins de 0,25 demi-ton, collée au-delà.
    const auto settle = [](kbve::PitchCorrector& c, double midi) {
        double offset = 0.0;
        for (int k = 0; k < 2000; ++k) offset = c.update(true, midi);
        return offset;
    };
    kbve::PitchCorrector corrector;
    corrector.prepare(kRate / kbve::Pitch::kHop);
    corrector.setParams(kbve::presets::klubbot_original::pitch().correction);
    for (double dev : {-0.8, -0.3, 0.3, 0.8, 1.8}) {
        corrector.reset();
        CHECK_NEAR(settle(corrector, 50.0 + dev), -dev, 0.01);
    }
    // Sans note en cours, 48,2 va sur si2 (47), la plus proche ; accrochée à ré3, la voix y reste.
    corrector.reset();
    CHECK_NEAR(settle(corrector, 48.2), -1.2, 0.01);
    corrector.reset();
    settle(corrector, 50.0);
    CHECK_NEAR(settle(corrector, 48.2), 1.8, 0.01);
    for (double dev : {-0.2, -0.1, 0.0, 0.1, 0.2}) {
        corrector.reset();
        CHECK_NEAR(settle(corrector, 50.0 + dev), 0.0, 0.01);
    }
    // Accroche : sur si2 (47), la voix montée à 49,5 reste sur si2 ; à 50, elle passe sur ré3.
    corrector.reset();
    settle(corrector, 47.0);
    CHECK_NEAR(settle(corrector, 49.5), -2.5, 0.01);
    CHECK_NEAR(settle(corrector, 50.0), 0.0, 0.01);

    // Intonation ×2 sans correction : un écart bref d'un demi-ton à la moyenne de la voix en devient deux.
    kbve::CorrectionParams expressive;
    expressive.amount = 0.0;
    expressive.smoothingMs = 0.0;
    expressive.intonation = 2.0;
    corrector.setParams(expressive);
    corrector.reset();
    for (int k = 0; k < 4000; ++k) corrector.update(true, 50.0);
    double offset = 0.0;
    for (int k = 0; k < 20; ++k) offset = corrector.update(true, 51.0);
    CHECK_NEAR(offset, 1.0, 0.05);

    // Une note par syllabe : avec une forte accroche, la voix qui glisse garde sa note ; après une coupure
    // non voisée plus longue que syllableGapMs, la reprise choisit la note la plus proche.
    kbve::CorrectionParams syllables;
    syllables.snapMinSemitones = 0.0;
    syllables.snapMaxSemitones = 3.5;
    syllables.smoothingMs = 0.0;
    syllables.syllableGapMs = 20.0;
    for (const bool gap : {false, true}) {
        corrector.setParams(syllables);
        corrector.reset();
        settle(corrector, 50.0);
        CHECK_NEAR(corrector.update(true, 51.4), -1.4, 1e-9);
        for (int k = 0; k < (gap ? 10 : 3); ++k) corrector.update(false, 0.0);  // 29 ms ou 9 ms de consonne
        CHECK_NEAR(corrector.update(true, 51.4), gap ? -0.4 : -1.4, 1e-9);
    }

    // Notes permises changées en cours de note : la note tenue, devenue interdite, est remplacée aussitôt.
    kbve::CorrectionParams onlyD;
    onlyD.allowedNotes = 1u << 2;  // ré
    onlyD.snapMinSemitones = 0.0;
    onlyD.snapMaxSemitones = 6.0;
    onlyD.smoothingMs = 0.0;
    corrector.setParams(onlyD);
    corrector.reset();
    CHECK_NEAR(corrector.update(true, 51.0), -1.0, 1e-9);  // ré 3 (50)
    kbve::CorrectionParams onlyE = onlyD;
    onlyE.allowedNotes = 1u << 4;  // mi
    corrector.setParams(onlyE);
    CHECK_NEAR(corrector.update(true, 51.0), 1.0, 1e-9);  // mi 3 (52), sans attendre la syllabe suivante
}

void testPitchShift() {
    // Transposition seule de +4,44 demi-tons sur un son harmonique à 220 Hz : fondamentale à 284,3 Hz.
    for (double formantFollow : {1.0, 0.0}) {
        kbve::Pitch pitch;
        kbve::PitchParams p;
        p.shiftSemitones = 4.44;
        p.formantFollow = formantFollow;
        pitch.setParams(p);
        const Signal y = render([&](kbve::Chain& c) { c.add(pitch); },
                                harmonicTone(1, 2 * static_cast<int>(kRate), 220.0, 0.3), 512);
        const double expected = 220.0 * std::exp2(4.44 / 12.0);
        CHECK_NEAR(dominantFrequency(y[0], static_cast<int>(kRate) / 2, static_cast<int>(kRate), expected - 4.0, expected + 4.0),
                   expected, 0.3);
    }
    // Descente de 7 et 17 demi-tons : plus rien de la fondamentale d'origine (220 Hz, qui ne tombe sur aucune
    // harmonique de la nouvelle), signe que tous les grains voisés sont bien transposés.
    for (double shift : {-7.0, -17.0}) {
        kbve::Pitch pitch;
        kbve::PitchParams p;
        p.shiftSemitones = shift;
        p.formantFollow = 0.5;
        pitch.setParams(p);
        const Signal y = render([&](kbve::Chain& c) { c.add(pitch); },
                                harmonicTone(1, 2 * static_cast<int>(kRate), 220.0, 0.3), 512);
        const double expected = 220.0 * std::exp2(shift / 12.0);
        const int start = static_cast<int>(kRate) / 2, length = static_cast<int>(kRate);
        const double leak = 20.0 * std::log10(amplitudeAt(y[0], 220.0, start, length) / amplitudeAt(y[0], expected, start, length));
        CHECK(leak < -30.0);
    }
}

void testFilterImpulse() {
    // Réponse de référence du coupe-bas KlubBot à 44,1 kHz : 0,66060 / -0,02134 / -0,02097.
    kbve::Filter filter;
    filter.setParams(kbve::presets::klubbot_original::filter());
    Signal impulse(1, std::vector<float>(64, 0.0f));
    impulse[0][0] = 1.0f;
    const Signal h = render([&](kbve::Chain& c) { c.add(filter); }, impulse, 512);
    CHECK_NEAR(h[0][0], 0.66060, 3e-4);
    CHECK_NEAR(h[0][1], -0.02134, 3e-4);
    CHECK_NEAR(h[0][2], -0.02097, 3e-4);
}

void testCompressorCurve() {
    // Sinus de 1 kHz : à -40 dBFS de crête, gain de référence +7,22 dB ; à -20 dBFS, -1,36 dB.
    for (const auto& [level, expected] : {std::pair<double, double>{-40.0, 7.22}, {-20.0, -1.36}}) {
        kbve::Compressor compressor;
        compressor.setParams(kbve::presets::klubbot_original::compressor());
        const double amplitude = std::pow(10.0, level / 20.0);
        const Signal y = render([&](kbve::Chain& c) { c.add(compressor); },
                                sine(1, 2 * static_cast<int>(kRate), 1000.0, amplitude), 512);
        const double gainDb = 20.0 * std::log10(amplitudeAt(y[0], 1000.0, static_cast<int>(kRate), static_cast<int>(kRate)) / amplitude);
        CHECK_NEAR(gainDb, expected, 0.4);
    }
}

void testResonatorImpulse() {
    // Réponse impulsionnelle de référence (preset KlubBot Original, 44,1 kHz) : 0,3074 au départ, rien
    // avant le premier écho, puis -0,0556 / +0,5467 / +0,3076 / -0,0348 autour de 184,38 échantillons.
    kbve::Resonator resonator;
    resonator.setParams(kbve::presets::klubbot_original::resonator());
    Signal impulse(1, std::vector<float>(1000, 0.0f));
    impulse[0][0] = 1.0f;
    const Signal h = render([&](kbve::Chain& c) { c.add(resonator); }, impulse, 512);
    CHECK_NEAR(h[0][0], 0.30735, 1e-5);
    bool quiet = true;
    for (int i = 1; i < 183; ++i) quiet = quiet && h[0][static_cast<std::size_t>(i)] == 0.0f;
    CHECK(quiet);
    CHECK_NEAR(h[0][183], -0.0556, 5e-4);
    CHECK_NEAR(h[0][184], 0.5467, 5e-4);
    CHECK_NEAR(h[0][185], 0.3076, 5e-4);
    CHECK_NEAR(h[0][186], -0.0348, 5e-4);
    CHECK_NEAR(h[0][369], -0.3422, 1e-3);  // deuxième écho, de signe opposé (rétroaction négative)
}

void testRingModulatorSpectrum() {
    // Spectre de référence (preset KlubBot Original) pour un sinus à 1000 Hz d'amplitude 0,5 : raies à 930
    // et 1070 Hz à 0,490 × l'amplitude d'entrée, part directe à 1000 Hz à 0,0873, harmonique 2 à 0,0042.
    kbve::RingModulator ringModulator;
    ringModulator.setParams(kbve::presets::klubbot_original::ringModulator());
    const Signal y = render([&](kbve::Chain& c) { c.add(ringModulator); },
                            sine(2, 3 * static_cast<int>(kRate), 1000.0, 0.5), 512);
    const int start = static_cast<int>(kRate), n = static_cast<int>(kRate);  // seconde du milieu : régime établi
    for (int c = 0; c < 2; ++c) {
        const auto& ch = y[static_cast<std::size_t>(c)];
        CHECK_NEAR(amplitudeAt(ch, 1070.0, start, n) / 0.5, 0.4900, 2e-3);
        CHECK_NEAR(amplitudeAt(ch, 930.0, start, n) / 0.5, 0.4900, 2e-3);
        CHECK_NEAR(amplitudeAt(ch, 1000.0, start, n) / 0.5, 0.0873, 5e-4);
        CHECK_NEAR(amplitudeAt(ch, 1140.0, start, n) / 0.5, 0.0042, 3e-4);
    }
}

void testEngineAndPresets() {
    // Le moteur réglé sur KlubBot Original = la chaîne des mêmes modules, au bit près.
    const Signal input = testSignal(2, 20000);
    KlubBotModules m;
    const Signal expected = render([&](kbve::Chain& c) { m.addTo(c); }, input, 512);
    kbve::Engine engine;
    engine.setParams(kbve::presets::klubbotOriginal());
    engine.prepare({kRate, 512, 2});
    Signal out = input;
    std::vector<float*> p = {out[0].data(), out[1].data()};
    for (int start = 0; start < 20000; start += 512) {
        float* blockPtrs[2] = {p[0] + start, p[1] + start};
        engine.process(blockPtrs, 2, std::min(512, 20000 - start));
    }
    CHECK(identical(out, expected));
    CHECK(engine.latencySamples() == kbve::Compressor::kBlock + m.pitch.latencySamples());

    // Chaque preset d'usine : silence en entrée = silence en sortie, rien de non fini sur un signal fort.
    for (const auto& preset : kbve::presets::factoryPresets()) {
        kbve::Engine e;
        e.setParams(preset.make());
        e.prepare({kRate, 512, 2});
        Signal silence(2, std::vector<float>(8000, 0.0f));
        Signal loud = testSignal(2, 8000);
        for (auto& ch : loud)
            for (float& v : ch) v *= 3.0f;
        bool zero = true, finite = true;
        for (Signal* s : {&silence, &loud}) {
            e.reset();
            float* ptrs[2] = {(*s)[0].data(), (*s)[1].data()};
            e.process(ptrs, 2, 8000);
        }
        for (const auto& ch : silence)
            for (float v : ch) zero = zero && v == 0.0f;
        for (const auto& ch : loud)
            for (float v : ch) finite = finite && std::isfinite(v);
        CHECK(zero);
        CHECK(finite);
        if (!zero || !finite) std::fprintf(stderr, "   (preset %s)\n", preset.id);
    }
}

/// Traite un signal avec un moteur fraîchement préparé, en blocs de `block` échantillons.
Signal renderEngine(const kbve::EngineParams& params, Signal s, int block) {
    kbve::Engine engine;
    engine.setParams(params);
    const int channels = static_cast<int>(s.size());
    const int frames = static_cast<int>(s[0].size());
    engine.prepare({kRate, block, channels});
    std::vector<float*> p(s.size());
    for (int start = 0; start < frames; start += block) {
        for (std::size_t c = 0; c < s.size(); ++c) p[c] = s[c].data() + start;
        engine.process(p.data(), channels, std::min(block, frames - start));
    }
    return s;
}

void testNewModules() {
    // Bitcrusher : sur 3 bits, toutes les valeurs sont des multiples du pas de 0,25 ; à 8 kHz, la valeur
    // tenue ne change pas plus souvent que la cadence simulée.
    {
        kbve::Bitcrusher crusher;
        kbve::BitcrusherParams p;
        p.bits = 3.0;
        p.rateHz = kRate;
        crusher.setParams(p);
        const Signal y = render([&](kbve::Chain& c) { c.add(crusher); }, sine(1, 4000, 440.0, 0.7), 512);
        bool quantized = true;
        for (float v : y[0]) quantized = quantized && std::fabs(v / 0.25f - std::round(v / 0.25f)) < 1e-5f;
        CHECK(quantized);
        kbve::Bitcrusher held;
        p.bits = 24.0;
        p.rateHz = 8000.0;
        held.setParams(p);
        const Signal z = render([&](kbve::Chain& c) { c.add(held); }, testSignal(1, 4000), 512);
        int changes = 0;
        for (std::size_t i = 1; i < z[0].size(); ++i) changes += z[0][i] != z[0][i - 1] ? 1 : 0;
        CHECK(changes <= static_cast<int>(4000 * 8000.0 / kRate) + 2);
    }
    // Saturation : transparente à faible niveau sans gain d'entrée, bornée à fort niveau.
    {
        kbve::Saturator light;
        kbve::SaturatorParams p;
        p.driveDb = 0.0;
        light.setParams(p);
        const Signal y = render([&](kbve::Chain& c) { c.add(light); }, sine(1, static_cast<int>(kRate), 1000.0, 0.01), 512);
        CHECK_NEAR(amplitudeAt(y[0], 1000.0, static_cast<int>(kRate) / 2, static_cast<int>(kRate) / 2) / 0.01, 1.0, 0.01);
        kbve::Saturator hard;
        p.driveDb = 36.0;
        p.asymmetry = 0.5;
        hard.setParams(p);
        const Signal z = render([&](kbve::Chain& c) { c.add(hard); }, sine(1, static_cast<int>(kRate), 200.0, 0.9), 512);
        float peak = 0.0f;
        for (float v : z[0]) peak = std::max(peak, std::fabs(v));
        CHECK(peak <= 1.5f);  // bornée : la courbe décalée peut atteindre 1 + tanh(0,25) avant le recentrage
    }
    // Filtre de bande 300–3400 Hz à 24 dB par octave : 30 dB ou plus d'atténuation à 100 Hz et à 10 kHz,
    // à peine 1 dB au milieu de la bande.
    for (const auto& [freq, lo, hi] : {std::tuple<double, double, double>{100.0, -200.0, -30.0}, {1000.0, -1.0, 1.0}, {10000.0, -200.0, -30.0}}) {
        kbve::BandFilter band;
        band.setParams(kbve::BandFilterParams{});
        const Signal y = render([&](kbve::Chain& c) { c.add(band); }, sine(1, static_cast<int>(kRate), freq, 0.5), 512);
        const double gainDb = 20.0 * std::log10(amplitudeAt(y[0], freq, static_cast<int>(kRate) / 2, static_cast<int>(kRate) / 2) / 0.5);
        CHECK(gainDb >= lo && gainDb <= hi);
        if (!(gainDb >= lo && gainDb <= hi)) std::fprintf(stderr, "   (filtre de bande à %.0f Hz : %.2f dB)\n", freq, gainDb);
    }
    // Brillance +9 dB au-dessus de 3 kHz (bande ouverte 20 Hz–20 kHz) : rien à 200 Hz, +4,5 dB à 3 kHz, +9 dB à 12 kHz.
    for (const auto& [freq, expected] : {std::pair<double, double>{200.0, 0.0}, {3000.0, 4.5}, {12000.0, 9.0}}) {
        kbve::BandFilterParams p;
        p.lowHz = 20.0;
        p.highHz = 20000.0;
        p.steep = false;
        p.shelfHz = 3000.0;
        p.shelfDb = 9.0;
        kbve::BandFilter band;
        band.setParams(p);
        const Signal y = render([&](kbve::Chain& c) { c.add(band); }, sine(1, static_cast<int>(kRate), freq, 0.1), 512);
        CHECK_NEAR(20.0 * std::log10(amplitudeAt(y[0], freq, static_cast<int>(kRate) / 2, static_cast<int>(kRate) / 2) / 0.1), expected, 0.6);
    }
}

void testParameters() {
    // Table des réglages : identifiants uniques, et chaque réglage relu tel qu'écrit à ses deux bornes.
    const auto& table = kbve::parameters();
    for (std::size_t i = 0; i < table.size(); ++i) {
        for (std::size_t j = i + 1; j < table.size(); ++j) CHECK(std::strcmp(table[i].id, table[j].id) != 0);
        CHECK(kbve::findParameter(table[i].id) == &table[i]);
        for (double v : {table[i].min, table[i].max}) {
            kbve::EngineParams e;
            kbve::setParameter(e, table[i], v);
            CHECK_NEAR(table[i].get(e), v, 1e-9);
        }
    }
    CHECK(kbve::findParameter("inconnu") == nullptr);
}

kbve::EngineParams allModulesOn();

void testEngineAllModules() {
    // Les onze modules actifs (porteuse suiveuse comprise) : résultat indépendant du découpage, au bit près.
    const kbve::EngineParams params = allModulesOn();
    const Signal input = testSignal(2, 20000);
    const Signal expected = renderEngine(params, input, 20000);
    for (int block : {1, 7, 441, 4096}) {
        const Signal out = renderEngine(params, input, block);
        CHECK(identical(out, expected));
        if (!identical(out, expected)) std::fprintf(stderr, "   (moteur complet, blocs de %d)\n", block);
    }
}

void testDelay() {
    // Écho seul, sur une impulsion : la voix, puis des répétitions à intervalles réguliers, chacune plus faible.
    const int t = static_cast<int>(0.1 * kRate);  // 100 ms
    const auto impulse = [](int channels, int frames) {
        Signal s(static_cast<std::size_t>(channels), std::vector<float>(static_cast<std::size_t>(frames), 0.0f));
        for (auto& ch : s) ch[0] = 1.0f;
        return s;
    };
    const auto run = [](kbve::Delay& d, Signal s, int block) {
        std::vector<float*> p(s.size());
        for (int start = 0; start < static_cast<int>(s[0].size()); start += block) {
            for (std::size_t c = 0; c < s.size(); ++c) p[c] = s[c].data() + start;
            d.process(p.data(), static_cast<int>(s.size()), std::min(block, static_cast<int>(s[0].size()) - start));
        }
        return s;
    };
    const auto peak = [](const std::vector<float>& x, int from, int to) {
        float m = 0.0f;
        for (int i = from; i < to; ++i) m = std::max(m, std::fabs(x[static_cast<std::size_t>(i)]));
        return m;
    };
    kbve::DelayParams p;
    p.timeMs = 100.0;
    p.feedback = 0.5;
    p.toneHz = 20000.0;
    p.mix = 0.5;
    {
        kbve::Delay d;
        d.setParams(p);
        d.prepare({kRate, 512, 1});
        const Signal out = run(d, impulse(1, 4 * t), 512);
        const float first = peak(out[0], t - 8, t + 32), second = peak(out[0], 2 * t - 8, 2 * t + 32);
        CHECK(out[0][0] == 1.0f);                  // la voix, entière
        CHECK(peak(out[0], 1, t - 8) < 1e-6f);     // rien avant la première répétition
        CHECK(first > 0.3f && first < 0.55f);      // à son niveau (filtres de la boucle compris)
        CHECK(second > 0.35f * first && second < 0.55f * first);  // chaque répétition renvoyée à 50 %
    }
    {  // Indépendant du découpage, au bit près.
        kbve::Delay a, b;
        for (kbve::Delay* d : {&a, &b}) {
            d->setParams(p);
            d->prepare({kRate, 4096, 2});
        }
        const Signal input = testSignal(2, 20000);
        CHECK(identical(run(a, input, 4096), run(b, input, 1)));
    }
    {  // Niveau nul : la voix passe telle quelle, au bit près.
        kbve::DelayParams off = p;
        off.mix = 0.0;
        kbve::Delay d;
        d.setParams(off);
        d.prepare({kRate, 512, 2});
        const Signal input = testSignal(2, 20000);
        CHECK(identical(run(d, input, 512), input));
    }
    {  // Ping-pong : la première répétition à gauche, la deuxième à droite.
        kbve::DelayParams pp = p;
        pp.pingPong = true;
        kbve::Delay d;
        d.setParams(pp);
        d.prepare({kRate, 512, 2});
        const Signal out = run(d, impulse(2, 4 * t), 512);
        CHECK(peak(out[0], t - 8, t + 32) > 0.3f && peak(out[1], t - 8, t + 32) < 1e-6f);
        CHECK(peak(out[1], 2 * t - 8, 2 * t + 32) > 0.1f && peak(out[0], 2 * t - 8, 2 * t + 32) < 1e-6f);
    }
    {  // Temps changé en plein traitement, répétitions au maximum : rien de non fini, l'écho s'éteint.
        kbve::DelayParams loud = p;
        loud.feedback = 0.95;
        kbve::Delay d;
        d.setParams(loud);
        d.prepare({kRate, 512, 2});
        Signal s = testSignal(2, 20000);
        s = run(d, s, 512);
        loud.timeMs = 20.0;
        d.setParams(loud);
        Signal tail(2, std::vector<float>(static_cast<std::size_t>(30 * kRate), 0.0f));
        tail = run(d, tail, 512);
        bool finite = true;
        for (const auto& ch : tail)
            for (float v : ch) finite = finite && std::isfinite(v);
        CHECK(finite && peak(tail[0], static_cast<int>(29 * kRate), static_cast<int>(30 * kRate)) < 1e-4f);
    }
}

void testReverb() {
    const auto run = [](kbve::Reverb& r, Signal s, int block) {
        std::vector<float*> p(s.size());
        for (int start = 0; start < static_cast<int>(s[0].size()); start += block) {
            for (std::size_t c = 0; c < s.size(); ++c) p[c] = s[c].data() + start;
            r.process(p.data(), static_cast<int>(s.size()), std::min(block, static_cast<int>(s[0].size()) - start));
        }
        return s;
    };
    kbve::ReverbParams p;
    p.size = 0.6;
    p.decaySeconds = 1.5;
    p.toneHz = 8000.0;
    p.preDelayMs = 50.0;
    p.mix = 1.0;
    const int frames = static_cast<int>(3.0 * kRate);
    Signal impulse(2, std::vector<float>(static_cast<std::size_t>(frames), 0.0f));
    impulse[0][0] = impulse[1][0] = 1.0f;
    kbve::Reverb r;
    r.setParams(p);
    r.prepare({kRate, 512, 2});
    Signal wet = run(r, impulse, 512);
    for (auto& ch : wet) ch[0] -= 1.0f;  // la réverbération seule (la voix reste entière)

    // Rien avant la fin du pré-délai.
    double early = 0.0;
    for (int i = 0; i < static_cast<int>(0.05 * kRate) - 1; ++i) early = std::max(early, static_cast<double>(std::fabs(wet[0][static_cast<std::size_t>(i)])));
    CHECK(early < 1e-9);

    // Durée : extinction mesurée à 1 kHz (énergie par tranches de 10 ms, pente entre -5 et -35 dB), proche du réglage.
    kbve::Biquad band;
    band.design(kbve::Biquad::Type::BandPass, kRate, 1000.0, 1.4);
    std::vector<double> envelope;
    const int slice = static_cast<int>(0.01 * kRate);
    for (int start = 0; start + slice <= frames; start += slice) {
        double e = 0.0;
        for (int i = start; i < start + slice; ++i) {
            const double v = band.process(wet[0][static_cast<std::size_t>(i)]);
            e += v * v;
        }
        envelope.push_back(10.0 * std::log10(e + 1e-30));
    }
    const std::size_t top = static_cast<std::size_t>(std::max_element(envelope.begin(), envelope.end()) - envelope.begin());
    double t5 = -1.0, t35 = -1.0;
    for (std::size_t k = top; k < envelope.size(); ++k) {
        if (t5 < 0.0 && envelope[k] < envelope[top] - 5.0) t5 = 0.01 * static_cast<double>(k);
        if (t35 < 0.0 && envelope[k] < envelope[top] - 35.0) t35 = 0.01 * static_cast<double>(k);
    }
    const double t60 = 2.0 * (t35 - t5);
    CHECK(t5 > 0.0 && t35 > t5 && t60 > 1.1 && t60 < 1.9);
    if (!(t60 > 1.1 && t60 < 1.9)) std::fprintf(stderr, "   (réverbération : durée mesurée %.2f s pour 1,5 s)\n", t60);

    // Stéréo : gauche et droite décorrélées.
    double lr = 0.0, ll = 0.0, rr = 0.0;
    for (std::size_t i = 0; i < wet[0].size(); ++i) {
        lr += static_cast<double>(wet[0][i]) * wet[1][i];
        ll += static_cast<double>(wet[0][i]) * wet[0][i];
        rr += static_cast<double>(wet[1][i]) * wet[1][i];
    }
    CHECK(std::fabs(lr) / std::sqrt(ll * rr) < 0.5);

    {  // Indépendant du découpage, au bit près.
        kbve::Reverb a, b;
        for (kbve::Reverb* x : {&a, &b}) {
            x->setParams(p);
            x->prepare({kRate, 4096, 2});
        }
        const Signal input = testSignal(2, 20000);
        CHECK(identical(run(a, input, 4096), run(b, input, 1)));
    }
    {  // Niveau nul : la voix passe telle quelle, au bit près.
        kbve::ReverbParams off = p;
        off.mix = 0.0;
        kbve::Reverb x;
        x.setParams(off);
        x.prepare({kRate, 512, 2});
        const Signal input = testSignal(2, 20000);
        CHECK(identical(run(x, input, 512), input));
    }
    {  // Taille, durée et pré-délai changés en plein traitement : rien de non fini, puis la queue s'éteint.
        kbve::ReverbParams big = p;
        big.size = 1.0;
        big.decaySeconds = 10.0;
        kbve::Reverb x;
        x.setParams(big);
        x.prepare({kRate, 512, 2});
        run(x, testSignal(2, 20000), 512);
        big.size = 0.0;
        big.decaySeconds = 0.5;
        big.preDelayMs = 0.0;
        x.setParams(big);
        Signal tail(2, std::vector<float>(static_cast<std::size_t>(10 * kRate), 0.0f));
        tail = run(x, tail, 512);
        bool finite = true;
        float last = 0.0f;
        for (const auto& ch : tail)
            for (std::size_t i = 0; i < ch.size(); ++i) {
                finite = finite && std::isfinite(ch[i]);
                if (i > ch.size() - static_cast<std::size_t>(kRate)) last = std::max(last, std::fabs(ch[i]));
            }
        CHECK(finite && last < 1e-5f);
    }
}

void testMaster() {
    // Réglages d'ensemble (hors preset) : dosage avec la voix d'origine, volume de sortie.
    const kbve::EngineParams params = kbve::presets::rogerRoger();
    const Signal input = testSignal(2, 20000);
    const Signal wet = renderEngine(params, input, 441);
    kbve::Engine probe;
    probe.prepare({kRate, 441, 2});
    const int latency = probe.latencySamples();

    // Dosage nul : la voix d'origine, retardée exactement de la latence du moteur (au bit près).
    kbve::EngineParams dryOnly = params;
    dryOnly.master.mix = 0.0;
    const Signal dry = renderEngine(dryOnly, input, 441);
    bool delayed = true;
    for (std::size_t c = 0; c < 2; ++c)
        for (std::size_t i = 0; i < dry[c].size(); ++i)
            delayed = delayed && dry[c][i] == (i >= static_cast<std::size_t>(latency) ? input[c][i - latency] : 0.0f);
    CHECK(delayed);

    // Moitié, et -6 dB : mélange des deux, au gain près ; indépendant du découpage.
    kbve::EngineParams half = params;
    half.master.mix = 0.5;
    half.master.outputDb = 20.0 * std::log10(0.5);
    const Signal mixed = renderEngine(half, input, 441);
    double worst = 0.0;
    for (std::size_t c = 0; c < 2; ++c)
        for (std::size_t i = 0; i < mixed[c].size(); ++i)
            worst = std::max(worst, std::fabs(static_cast<double>(mixed[c][i]) - 0.5 * (0.5 * wet[c][i] + 0.5 * dry[c][i])));
    CHECK(worst < 1e-6);
    CHECK(identical(renderEngine(half, input, 7), mixed));

    // Dosage changé en plein traitement : il glisse, sans saut (pas de clic), puis rejoint la cible.
    kbve::Engine engine;
    engine.setParams(params);
    engine.prepare({kRate, 441, 2});
    Signal s = input;
    std::vector<float*> p(2);
    double jump = 0.0;
    for (int start = 0; start < 20000; start += 441) {
        if (start == 8820) {
            kbve::EngineParams quiet = params;
            quiet.master.mix = 0.0;
            engine.setParams(quiet);
        }
        for (std::size_t c = 0; c < 2; ++c) p[c] = s[c].data() + start;
        engine.process(p.data(), 2, std::min(441, 20000 - start));
    }
    for (std::size_t i = 8821; i < 9261; ++i)
        jump = std::max(jump, std::fabs(static_cast<double>(s[0][i] - s[0][i - 1]) - (wet[0][i] - wet[0][i - 1])));
    CHECK(jump < 0.2);
    CHECK(s[0][19999] == dry[0][19999]);  // dosage nul rejoint : la voix d'origine, au bit près
}

// --- Version 0.2 : compression classique, de-esser, Clean Speech, coût du traitement, fichiers de presets ---

double toDb(double amplitude) {
    return 20.0 * std::log10(amplitude + 1e-12);
}

/// Crête de `x` entre `start` et la fin.
double peakFrom(const std::vector<float>& x, std::size_t start) {
    float p = 0.0f;
    for (std::size_t i = start; i < x.size(); ++i) p = std::max(p, std::fabs(x[i]));
    return p;
}

void testCompressorClassic() {
    // Courbe statique : rien sous le seuil (coude compris), puis 1 dB pour `ratio` dB ; raccord continu dans le coude.
    CHECK(kbve::Compressor::classicGain(-30.0, -18.0, 4.0) == 0.0);
    CHECK(kbve::Compressor::classicGain(-21.0, -18.0, 4.0) == 0.0);           // bas du coude (seuil - 3 dB)
    CHECK_NEAR(kbve::Compressor::classicGain(-18.0, -18.0, 4.0), -0.5625, 1e-12);  // au seuil : 0,75 × 3² / 12
    CHECK_NEAR(kbve::Compressor::classicGain(-15.0, -18.0, 4.0), -2.25, 1e-12);    // haut du coude : 0,75 × 3
    CHECK_NEAR(kbve::Compressor::classicGain(-6.0, -18.0, 4.0), -9.0, 1e-12);
    CHECK(kbve::Compressor::classicGain(0.0, -18.0, 1.0) == 0.0);  // taux de 1 : aucune compression

    // Sur un son tenu à -6 dB crête (seuil -18 dB, taux 4) : sortie vers -15 dB une fois l'attaque passée. Sans la
    // courbe KlubBot (dosage nul) : seule la compression classique agit.
    kbve::CompressorParams p = kbve::presets::klubbot_original::compressor();
    p.amount = 0.0;
    p.thresholdDb = -18.0;
    p.ratio = 4.0;
    p.classicAttackMs = 5.0;
    p.classicReleaseMs = 100.0;
    {
        kbve::Compressor c;
        c.setParams(p);
        const Signal y = render([&](kbve::Chain& ch) { ch.add(c); }, sine(1, static_cast<int>(kRate), 300.0, 0.5), 512);
        CHECK_NEAR(toDb(peakFrom(y[0], static_cast<std::size_t>(kRate) / 2)), -15.0, 0.6);
    }
    // Sous le seuil : la voix passe telle quelle (retardée de 8 échantillons), compensation comprise.
    {
        kbve::CompressorParams q = p;
        q.makeupDb = 6.0;
        kbve::Compressor c;
        c.setParams(q);
        const Signal x = sine(1, 20000, 300.0, 0.03);  // -30 dB crête
        const Signal y = render([&](kbve::Chain& ch) { ch.add(c); }, x, 441);
        double worst = 0.0;
        for (std::size_t i = 10000; i < 20000; ++i)
            worst = std::max(worst, std::fabs(y[0][i] - std::pow(10.0, 6.0 / 20.0) * x[0][i - kbve::Compressor::kBlock]));
        CHECK(worst < 1e-5);
    }
    // Indépendante du découpage, au bit près.
    {
        const Signal input = testSignal(2, 20000);
        kbve::Compressor ref;
        ref.setParams(p);
        const Signal expected = render([&](kbve::Chain& ch) { ch.add(ref); }, input, 20000);
        for (int block : {1, 7, 441, 4096}) {
            kbve::Compressor c;
            c.setParams(p);
            CHECK(identical(render([&](kbve::Chain& ch) { ch.add(c); }, input, block), expected));
        }
    }
    // Module coupé : ni compression classique ni compensation (le moteur les neutralise).
    {
        kbve::EngineParams off = kbve::presets::cleanVoice();
        kbve::EngineParams offTuned = off;
        offTuned.compressor.thresholdDb = -40.0;
        offTuned.compressor.ratio = 8.0;
        offTuned.compressor.makeupDb = 12.0;
        const Signal input = testSignal(2, 8000);
        CHECK(identical(renderEngine(off, input, 512), renderEngine(offTuned, input, 512)));
    }
}

void testDeEsser() {
    const int frames = static_cast<int>(kRate);
    kbve::DeEsserParams p;  // 6 kHz, seuil -30 dB, 6 dB au plus
    // Grave et médium seuls (300 Hz, -6 dB) : la bande des sifflantes reste sous le seuil, la voix passe au bit près.
    {
        kbve::DeEsser d;
        d.setParams(p);
        const Signal x = sine(2, frames, 300.0, 0.5);
        CHECK(identical(render([&](kbve::Chain& c) { c.add(d); }, x, 512), x));
    }
    // Sifflante forte (8 kHz, -10 dB) : réduite de l'étagère à -6 dB (sa valeur à 8 kHz, calculée à part), une fois
    // l'attaque passée ; le 300 Hz qui l'accompagne ne bouge pas.
    {
        Signal x = sine(1, frames, 300.0, 0.25);
        const Signal hiss = sine(1, frames, 8000.0, 0.316);
        for (std::size_t i = 0; i < x[0].size(); ++i) x[0][i] += hiss[0][i];
        kbve::DeEsser d;
        d.setParams(p);
        const Signal y = render([&](kbve::Chain& c) { c.add(d); }, x, 480);
        CHECK_NEAR(d.reductionDb(), 6.0, 1e-6);  // dépassement de 20 dB : plafonné à la réduction maximale
        kbve::Biquad shelf;
        shelf.design(kbve::Biquad::Type::HighShelf, kRate, 6000.0, 0.7071, -6.0);
        const Signal probe = render([&](kbve::Chain&) {}, hiss, 512);
        std::vector<float> filtered(probe[0].size());
        for (std::size_t i = 0; i < filtered.size(); ++i) filtered[i] = shelf.process(probe[0][i]);
        const int half = frames / 2;
        const double expected = toDb(amplitudeAt(filtered, 8000.0, half, half) / 0.316);
        CHECK(expected < -3.0);
        CHECK_NEAR(toDb(amplitudeAt(y[0], 8000.0, half, half) / 0.316), expected, 0.2);
        CHECK_NEAR(toDb(amplitudeAt(y[0], 300.0, half, half) / 0.25), 0.0, 0.1);
    }
    // Réduction maximale nulle : jamais rien, même sur une sifflante très forte.
    {
        kbve::DeEsserParams none = p;
        none.rangeDb = 0.0;
        kbve::DeEsser d;
        d.setParams(none);
        const Signal x = sine(2, frames, 8000.0, 0.9);
        CHECK(identical(render([&](kbve::Chain& c) { c.add(d); }, x, 512), x));
    }
    // Après la sifflante, retour à zéro : la sortie redevient exactement l'entrée.
    {
        Signal x = sine(1, frames, 300.0, 0.25);
        const Signal hiss = sine(1, frames / 4, 8000.0, 0.316);
        for (std::size_t i = 0; i < hiss[0].size(); ++i) x[0][i] += hiss[0][i];
        kbve::DeEsser d;
        d.setParams(p);
        const Signal y = render([&](kbve::Chain& c) { c.add(d); }, x, 256);
        CHECK(d.reductionDb() == 0.0);
        bool tail = true;
        for (std::size_t i = static_cast<std::size_t>(frames) - 2000; i < static_cast<std::size_t>(frames); ++i)
            tail = tail && y[0][i] == x[0][i];
        CHECK(tail);
    }
    // Indépendant du découpage, au bit près ; silence = silence ; entrée extrême : rien de non fini.
    {
        Signal input = testSignal(2, 20000);
        const Signal hiss = sine(2, 20000, 7000.0, 0.3);
        for (std::size_t c = 0; c < 2; ++c)
            for (std::size_t i = 0; i < input[c].size(); ++i) input[c][i] += (i / 2000) % 2 ? hiss[c][i] : 0.0f;
        kbve::DeEsser ref;
        ref.setParams(p);
        const Signal expected = render([&](kbve::Chain& c) { c.add(ref); }, input, 20000);
        CHECK(!identical(expected, input));  // il a bien agi
        for (int block : {1, 7, 441, 4096}) {
            kbve::DeEsser d;
            d.setParams(p);
            CHECK(identical(render([&](kbve::Chain& c) { c.add(d); }, input, block), expected));
        }
        kbve::DeEsser quiet;
        quiet.setParams(p);
        const Signal silence(2, std::vector<float>(5000, 0.0f));
        CHECK(identical(render([&](kbve::Chain& c) { c.add(quiet); }, silence, 512), silence));
        kbve::DeEsser loud;
        loud.setParams(p);
        Signal extreme(2, std::vector<float>(20000));
        for (std::size_t i = 0; i < extreme[0].size(); ++i) extreme[0][i] = extreme[1][i] = (i % 2 ? 1.0e6f : -1.0e6f);
        bool finite = true;
        for (const auto& ch : render([&](kbve::Chain& c) { c.add(loud); }, extreme, 512))
            for (float v : ch) finite = finite && std::isfinite(v);
        CHECK(finite);
    }
    CHECK(kbve::DeEsser().latencySamples() == 0);
    CHECK(kbve::DeEsser::reductionFor(-40.0, p) == 0.0);
    CHECK_NEAR(kbve::DeEsser::reductionFor(-25.0, p), 3.75, 1e-12);  // 5 dB au-dessus : 0,75 × 5
}

void testCleanSpeech() {
    const kbve::EngineParams e = kbve::presets::cleanSpeech();
    const kbve::presets::FactoryPreset* preset = kbve::presets::findPreset("clean_speech");
    CHECK(preset != nullptr && std::strcmp(preset->category, "parole") == 0);
    // Coupe-bas, compression classique légère, de-esser ; rien d'autre, et pas de nivellement KlubBot.
    CHECK(e.filterEnabled && e.compressorEnabled && e.deEsserEnabled);
    CHECK(!e.pitchEnabled && !e.ringModulatorEnabled && !e.resonatorEnabled && !e.saturatorEnabled &&
          !e.bitcrusherEnabled && !e.bandFilterEnabled && !e.delayEnabled && !e.reverbEnabled);
    CHECK(e.compressor.amount == 0.0 && e.compressor.ratio > 1.0 && e.compressor.ratio <= 3.0);
    // Ses valeurs sont toutes dans la table : un hôte qui ne garde que la table le retrouve à l'identique.
    kbve::EngineParams rebuilt = kbve::presets::klubbotOriginal();
    for (const kbve::Parameter& p : kbve::parameters()) kbve::setParameter(rebuilt, p, p.get(e));
    const Signal input = testSignal(2, 20000);
    CHECK(identical(renderEngine(rebuilt, input, 512), renderEngine(e, input, 512)));
    // Grave sous le coupe-bas atténué ; voix à -30 dB crête (sous le seuil) : passe, au gain de compensation près.
    const Signal low = renderEngine(e, sine(1, static_cast<int>(kRate), 40.0, 0.03), 512);
    const Signal mid = renderEngine(e, sine(1, static_cast<int>(kRate), 1000.0, 0.03), 512);
    const int half = static_cast<int>(kRate) / 2;
    const double midGain = toDb(amplitudeAt(mid[0], 1000.0, half, half) / 0.03);
    CHECK_NEAR(midGain, e.compressor.makeupDb + kbve::presets::klubbot_original::filter().outputDb, 0.1);
    CHECK(toDb(amplitudeAt(low[0], 40.0, half, half) / 0.03) < midGain - 12.0);
}

void testVoiceFamily() {
    // Les cinq voix « Voix et parole » : même base (coupe-bas, compression classique, de-esser, rien qui transforme la
    // voix), chacune avec sa différence de construction ; toutes retrouvées à l'identique depuis la table des réglages.
    const char* ids[] = {"clean_speech", "warm_voice", "broadcast", "soft_spoken", "clear_present"};
    const Signal input = testSignal(2, 8000);
    for (const char* id : ids) {
        const kbve::presets::FactoryPreset* p = kbve::presets::findPreset(id);
        CHECK(p != nullptr && std::strcmp(p->category, "parole") == 0);
        if (!p) continue;
        const kbve::EngineParams e = p->make();
        CHECK(e.filterEnabled && e.compressorEnabled && e.deEsserEnabled && e.compressor.ratio > 1.0);
        CHECK(!e.pitchEnabled && !e.ringModulatorEnabled && !e.resonatorEnabled && !e.bitcrusherEnabled &&
              !e.delayEnabled && !e.reverbEnabled);
        kbve::EngineParams rebuilt = kbve::presets::klubbotOriginal();
        for (const kbve::Parameter& q : kbve::parameters()) kbve::setParameter(rebuilt, q, q.get(e));
        CHECK(identical(renderEngine(rebuilt, input, 512), renderEngine(e, input, 512)));
    }
    const kbve::EngineParams clean = kbve::presets::cleanSpeech(), warm = kbve::presets::warmVoice();
    const kbve::EngineParams dense = kbve::presets::broadcast(), soft = kbve::presets::softSpoken();
    const kbve::EngineParams clear = kbve::presets::clearPresent();
    CHECK(warm.saturatorEnabled && !clean.saturatorEnabled && !dense.saturatorEnabled && !soft.saturatorEnabled &&
          !clear.saturatorEnabled);                                                       // chaleur : harmoniques
    CHECK(dense.compressor.amount > 0.0 && dense.compressor.ratio > clear.compressor.ratio);  // densité : nivellement
    CHECK(soft.compressor.ratio < clean.compressor.ratio && soft.bandFilter.shelfDb < 0.0);  // douceur
    CHECK(clear.filter.frequencyHz > dense.filter.frequencyHz && clear.bandFilter.shelfDb > 0.0 &&
          clear.bandFilter.peakDb > 0.0);                                                 // clarté : moins de grave, plus d'aigus
}

double g_fakeTime = 0.0;
double fakeClock() noexcept {
    g_fakeTime += 0.25e-3;  // chaque lecture avance de 0,25 ms : un bloc « coûte » 0,25 ms
    return g_fakeTime;
}

void testLoadTelemetry() {
    // Le coût de chaque bloc est publié (temps entre le début et la fin du traitement, images du bloc) sans
    // changer le son ; horloge factice : exactement 0,25 ms par bloc.
    const kbve::EngineParams params = kbve::presets::rogerRoger();
    const Signal input = testSignal(2, 4410);
    const Signal expected = renderEngine(params, input, 441);
    kbve::Engine engine;
    kbve::LoadTelemetry load;
    engine.setParams(params);
    engine.prepare({kRate, 441, 2});
    engine.setLoadTelemetry(&load, &fakeClock);
    Signal s = input;
    std::vector<float*> p(2);
    for (int start = 0; start < 4410; start += 441) {
        for (std::size_t c = 0; c < 2; ++c) p[c] = s[c].data() + start;
        engine.process(p.data(), 2, 441);
    }
    CHECK(identical(s, expected));
    kbve::LoadFrame f;
    int count = 0;
    bool exact = true;
    while (load.pop(f)) {
        ++count;
        exact = exact && f.frames == 441 && std::fabs(f.seconds - 0.25e-3f) < 1e-9f;
    }
    CHECK(count == 10 && exact);
    // Horloge réelle : des durées positives et finies.
    kbve::Engine real;
    kbve::LoadTelemetry realLoad;
    real.setParams(params);
    real.prepare({kRate, 441, 2});
    real.setLoadTelemetry(&realLoad);
    Signal t = input;
    for (std::size_t c = 0; c < 2; ++c) p[c] = t[c].data();
    real.process(p.data(), 2, 441);
    CHECK(realLoad.pop(f) && f.frames == 441 && f.seconds >= 0.0f && std::isfinite(f.seconds));
}

/// Crête et somme des carrés d'un canal, sur [start, start + n).
std::pair<float, double> channelLevel(const std::vector<float>& x, std::size_t start, std::size_t n) {
    float peak = 0.0f;
    double sum = 0.0;
    for (std::size_t i = start; i < start + n; ++i) {
        peak = std::max(peak, std::fabs(x[i]));
        sum += static_cast<double>(x[i]) * x[i];
    }
    return {peak, sum};
}

void testLevelsPerSide() {
    // Niveaux par côté, pour les vu-mètres gauche / droite : canal 0 à gauche, canal 1 à droite (mono : le même
    // canal des deux côtés ; 5.1 : la paire avant seule), à l'entrée et à la sortie ; sans effet sur le son.
    for (int channels : {1, 2, 6}) {
        const kbve::EngineParams params = kbve::presets::rogerRoger();
        Signal input = testSignal(channels, 2048);
        for (std::size_t c = 1; c < input.size(); ++c)
            for (float& v : input[c]) v *= 0.5f / static_cast<float>(c);  // des côtés de niveaux différents
        const Signal expected = renderEngine(params, input, 512);
        kbve::Engine engine;
        kbve::LevelTelemetry levels;
        engine.setParams(params);
        engine.prepare({kRate, 512, channels});
        engine.setLevelTelemetry(&levels);
        Signal s = input;
        std::vector<float*> p(input.size());
        bool exact = true;
        for (std::size_t start = 0; start < 2048; start += 512) {
            for (std::size_t c = 0; c < s.size(); ++c) p[c] = s[c].data() + start;
            engine.process(p.data(), channels, 512);
            kbve::LevelFrame level;
            exact = exact && levels.pop(level) && level.frames == 512 && level.samples == 512 * channels;
            for (int side = 0; side < 2; ++side) {
                const auto c = static_cast<std::size_t>(channels == 1 ? 0 : side);
                const auto in = channelLevel(input[c], start, 512), out = channelLevel(s[c], start, 512);
                const auto k = static_cast<std::size_t>(side);
                exact = exact && level.inputSidePeak[k] == in.first && level.inputSideSquares[k] == static_cast<float>(in.second) &&
                        level.outputSidePeak[k] == out.first && level.outputSideSquares[k] == static_cast<float>(out.second);
            }
            float allPeak = 0.0f;  // tous canaux : comme avant
            for (std::size_t c = 0; c < s.size(); ++c) allPeak = std::max(allPeak, channelLevel(s[c], start, 512).first);
            exact = exact && level.outputPeak == allPeak;
        }
        CHECK(exact);
        CHECK(identical(s, expected));
        if (!exact) std::fprintf(stderr, "   (niveaux par côté, %d canaux)\n", channels);
    }
}

void testPresetFile() {
    namespace pf = kbve::presetfile;
    const kbve::EngineParams base = kbve::presets::klubbotOriginal();
    // Aller-retour : tous les presets d'usine, valeurs de la table relues à l'identique.
    std::vector<kbve::NamedPreset> all;
    for (const auto& p : kbve::presets::factoryPresets()) all.push_back({p.name, p.make()});
    all.push_back({"Guillemets \" et \\ barre, tab\tici, \xC3\xA9t\xC3\xA9", kbve::presets::cleanSpeech()});
    const std::string text = pf::write(all);
    const pf::ReadResult r = pf::read(text, base);
    CHECK(r.ok() && r.version == pf::kVersion && r.presets.size() == all.size());
    bool same = r.presets.size() == all.size();
    for (std::size_t k = 0; same && k < all.size(); ++k) {
        same = r.presets[k].name == pf::cleanName(all[k].name);
        for (const kbve::Parameter& p : kbve::parameters()) same = same && p.get(r.presets[k].params) == p.get(all[k].params);
    }
    CHECK(same);
    CHECK(r.issues.empty());  // noms déjà nettoyés à l'écriture (la tabulation du dernier devient une espace)
    CHECK(text.find("\"format\": \"kb-voice-engine.presets\"") != std::string::npos);

    // Refus : JSON invalide, autre format, version plus récente ou absente, aucun preset, trop gros, trop imbriqué.
    CHECK(pf::read("{\"presets\": [", base).error == pf::Error::NotJson);
    CHECK(pf::read("[1, 2]", base).error == pf::Error::NotPresetFile);
    CHECK(pf::read("{\"format\": \"autre\", \"version\": 1, \"presets\": []}", base).error == pf::Error::NotPresetFile);
    CHECK(pf::read("{\"format\": \"kb-voice-engine.presets\", \"version\": 2, \"presets\": []}", base).error == pf::Error::NewerVersion);
    CHECK(pf::read("{\"format\": \"kb-voice-engine.presets\", \"presets\": []}", base).error == pf::Error::BadVersion);
    CHECK(pf::read("{\"format\": \"kb-voice-engine.presets\", \"version\": 1.5, \"presets\": []}", base).error == pf::Error::BadVersion);
    CHECK(pf::read("{\"format\": \"kb-voice-engine.presets\", \"version\": 1, \"presets\": []}", base).error == pf::Error::NoPreset);
    CHECK(pf::read(std::string(pf::kMaxBytes + 1, ' '), base).error == pf::Error::TooLarge);
    CHECK(pf::read(std::string(200, '[') + std::string(200, ']'), base).error == pf::Error::NotJson);
    {
        std::string many = "{\"presets\": [";
        for (std::size_t k = 0; k <= pf::kMaxPresets; ++k) many += k ? ",{}" : "{}";
        CHECK(pf::read(many + "]}", base).error == pf::Error::TooManyPresets);
    }

    // Lecture prudente : réglage inconnu ignoré, valeur hors plage ramenée, texte au lieu d'un nombre ignoré,
    // réglages absents pris dans la base ; entrée sans nom ou qui n'est pas un preset : ignorée.
    const pf::ReadResult careful = pf::read(
        "\xEF\xBB\xBF{\"format\": \"kb-voice-engine.presets\", \"version\": 1, \"presets\": ["
        "{\"name\": \"  Voix \\u00e9t\\u00e9 \\ud83c\\udfa4  \", \"params\": {\"pitch.shift\": 99, \"futur.reglage\": 1,"
        " \"reverb.mix\": \"fort\", \"deesser.enabled\": true}},"
        "{\"name\": \"\", \"params\": {}}, 42]}",
        base);
    CHECK(careful.ok() && careful.presets.size() == 1);
    if (careful.ok() && !careful.presets.empty()) {
        const kbve::EngineParams& e = careful.presets[0].params;
        CHECK(careful.presets[0].name == "Voix \xC3\xA9t\xC3\xA9 \xF0\x9F\x8E\xA4");
        CHECK(e.pitch.shiftSemitones == 24.0 && e.deEsserEnabled);
        CHECK(e.reverb.mix == base.reverb.mix && e.resonator.feedback == base.resonator.feedback);
    }
    const auto has = [&](pf::Warning w, const std::string& detail) {
        for (const pf::Issue& i : careful.issues)
            if (i.kind == w && (detail.empty() || i.detail == detail)) return true;
        return false;
    };
    CHECK(has(pf::Warning::OutOfRange, "pitch.shift") && has(pf::Warning::UnknownParameter, "futur.reglage") &&
          has(pf::Warning::NotANumber, "reverb.mix") && has(pf::Warning::UnnamedPreset, "") &&
          has(pf::Warning::InvalidPreset, "") &&
          has(pf::Warning::MissingParameters, std::to_string(kbve::parameters().size() - 2)) &&
          has(pf::Warning::NameShortened, ""));

    // Le fichier presets.json du filtre OBS (sans « format ») : lu comme une version 0.
    const pf::ReadResult legacy = pf::read("{\"presets\":[{\"name\":\"Perso\",\"params\":{\"pitch.enabled\":1.0}}]}", base);
    CHECK(legacy.ok() && legacy.version == 0 && legacy.presets.size() == 1 && legacy.presets[0].params.pitchEnabled);

    // Noms : contrôles remplacés, espaces retirés, longueur bornée sans couper un caractère, UTF-8 invalide remplacé.
    CHECK(pf::cleanName("  a\nb  ") == "a b");
    CHECK(pf::cleanName("   ").empty());
    CHECK(pf::cleanName("\xC3(") == "?(");
    const std::string longName = pf::cleanName(std::string(pf::kMaxNameBytes - 1, 'a') + "\xC3\xA9\xC3\xA9");
    CHECK(longName.size() == pf::kMaxNameBytes - 1 && longName.back() == 'a');
}

// --- Empreintes du son des presets d'usine (filet de sécurité des corrections et des optimisations) ---

/// Signal de test des empreintes : une voix synthétique (fondamentale qui glisse de 120 à 260 Hz, six harmoniques,
/// syllabes), des sifflantes (bruit éclairci), des silences ; deux canaux légèrement différents. Déterministe.
Signal goldenSignal(double rate, int frames) {
    Signal s(2, std::vector<float>(static_cast<std::size_t>(frames)));
    std::uint32_t state = 2024;
    double phase = 0.0;
    float previousNoise = 0.0f;
    for (int i = 0; i < frames; ++i) {
        const double t = i / rate;
        const double f0 = 120.0 + 140.0 * (0.5 - 0.5 * std::cos(2.0 * kPi * 0.35 * t));
        phase += 2.0 * kPi * f0 / rate;
        double voice = 0.0;
        for (int k = 1; k <= 6; ++k) voice += std::sin(k * phase) / k;
        const double syllable = 0.5 - 0.5 * std::cos(2.0 * kPi * 4.0 * t);
        const bool silent = std::fmod(t, 1.0) > 0.85;
        state = state * 1664525u + 1013904223u;
        const float noise = static_cast<float>(state >> 8) / 16777216.0f - 0.5f;
        const float hiss = noise - previousNoise;  // bruit éclairci : une sifflante
        previousNoise = noise;
        const bool sibilant = std::fmod(t, 0.5) < 0.06;
        const double v = silent ? 0.0 : 0.3 * syllable * voice + (sibilant ? 0.25 * hiss : 0.0);
        s[0][static_cast<std::size_t>(i)] = static_cast<float>(v);
        s[1][static_cast<std::size_t>(i)] = static_cast<float>(0.9 * v + (sibilant ? 0.05 * hiss : 0.0));
    }
    return s;
}

/// Empreinte FNV-1a 64 bits d'un rendu ; −0 et +0 comptent pareil (seule la valeur compte).
std::uint64_t fingerprint(const Signal& s) {
    std::uint64_t h = 1469598103934665603ull;
    for (const auto& channel : s)
        for (float v : channel) {
            if (v == 0.0f) v = 0.0f;
            std::uint32_t bits;
            std::memcpy(&bits, &v, sizeof bits);
            for (int k = 0; k < 4; ++k) {
                h ^= (bits >> (8 * k)) & 0xFFu;
                h *= 1099511628211ull;
            }
        }
    return h;
}

std::uint64_t presetFingerprint(const kbve::presets::FactoryPreset& p, double rate) {
    kbve::Engine engine;
    engine.setParams(p.make());
    engine.prepare({rate, 480, 2});
    Signal s = goldenSignal(rate, static_cast<int>(2.0 * rate));
    std::vector<float*> ptr(2);
    for (std::size_t start = 0; start < s[0].size(); start += 480) {
        for (std::size_t c = 0; c < 2; ++c) ptr[c] = s[c].data() + start;
        engine.process(ptr.data(), 2, static_cast<int>(std::min<std::size_t>(480, s[0].size() - start)));
    }
    return fingerprint(s);
}

void testRobustness() {
    // Échantillons invalides (NaN, ±infini, valeurs démesurées) dans l'entrée de chaque preset : la sortie est
    // exactement celle de la même entrée où ils sont remplacés par 0 ou ±1e6 — rien ne reste empoisonné ensuite.
    const int frames = static_cast<int>(0.5 * kRate);
    const Signal clean = goldenSignal(kRate, frames);
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    const struct {
        int at;
        float bad, expected;
    } faults[] = {{1000, nan, 0.0f}, {5000, inf, kbve::Engine::kMaxSample}, {9000, -inf, -kbve::Engine::kMaxSample},
                  {13000, 3.0e38f, kbve::Engine::kMaxSample}, {17000, -3.0e38f, -kbve::Engine::kMaxSample}};
    Signal poisoned = clean, expected = clean;
    for (const auto& f : faults)
        for (std::size_t c = 0; c < 2; ++c) {
            poisoned[c][static_cast<std::size_t>(f.at + static_cast<int>(c))] = f.bad;
            expected[c][static_cast<std::size_t>(f.at + static_cast<int>(c))] = f.expected;
        }
    bool same = true, finiteOut = true;
    for (const auto& p : kbve::presets::factoryPresets()) {
        const Signal a = renderEngine(p.make(), poisoned, 441), b = renderEngine(p.make(), expected, 441);
        same = same && identical(a, b);
        for (const auto& ch : a)
            for (float v : ch) finiteOut = finiteOut && std::isfinite(v);
        if (!identical(a, b)) std::fprintf(stderr, "   (entrée invalide : %s)\n", p.id);
    }
    CHECK(same && finiteOut);

    // Réglages invalides : une valeur non finie écrite par un hôte est ignorée ; dans des réglages complets, elle est
    // remplacée par la valeur par défaut. Le son reste fini.
    kbve::EngineParams e = kbve::presets::rogerRoger();
    const double shift = e.pitch.shiftSemitones;
    kbve::setParameter(e, *kbve::findParameter("pitch.shift"), std::numeric_limits<double>::quiet_NaN());
    kbve::setParameter(e, *kbve::findParameter("pitch.shift"), std::numeric_limits<double>::infinity());
    CHECK(e.pitch.shiftSemitones == shift);
    e.resonator.feedback = std::numeric_limits<double>::quiet_NaN();
    e.master.mix = std::numeric_limits<double>::quiet_NaN();
    e.compressor.attackMs = std::numeric_limits<double>::infinity();
    bool finiteParams = true;
    for (const auto& ch : renderEngine(e, clean, 441))
        for (float v : ch) finiteParams = finiteParams && std::isfinite(v);
    CHECK(finiteParams);

    // Moteur pas encore préparé : la voix passe sans traitement, sans plantage.
    {
        kbve::Engine engine;
        engine.setParams(kbve::presets::rogerRoger());
        Signal s = clean;
        std::vector<float*> ptr = {s[0].data(), s[1].data()};
        engine.process(ptr.data(), 2, 512);
        CHECK(identical(s, clean) && engine.faults() == 0);
    }

    // Intensité et volume qui changent en cours de route : même sortie quel que soit le découpage de l'hôte.
    const auto renderChange = [&](int block) {
        kbve::Engine engine;
        kbve::EngineParams p = kbve::presets::cathedrale();
        engine.setParams(p);
        engine.prepare({kRate, block, 2});
        Signal s = goldenSignal(kRate, frames);
        std::vector<float*> ptr(2);
        for (int start = 0; start < frames;) {
            if (start == 8820) {
                p.master.mix = 0.35;
                p.master.outputDb = -7.0;
                engine.setParams(p);
            }
            const int end = start < 8820 ? std::min(8820, start + block) : std::min(frames, start + block);
            for (std::size_t c = 0; c < 2; ++c) ptr[c] = s[c].data() + start;
            engine.process(ptr.data(), 2, end - start);
            start = end;
        }
        return s;
    };
    const Signal reference = renderChange(4096);
    for (int block : {1, 7, 441, 480}) CHECK(identical(renderChange(block), reference));
}

void testContinuity() {
    // Interruption du flux de l'hôte : un trou ou un retour en arrière au-delà de 250 ms est signalé ; la gigue
    // ordinaire ne l'est pas ; un horodatage nul (hôte qui n'en donne pas) ne signale jamais rien.
    kbve::StreamContinuity s;
    const double rate = 48000.0;  // 480 images = 10 ms
    std::uint64_t t = 1'000'000'000ull;
    CHECK(!s.interrupted(t, 480, rate));
    t += 10'000'000ull;
    CHECK(!s.interrupted(t, 480, rate));
    t += 10'000'000ull + 60'000'000ull;  // 60 ms de gigue
    CHECK(!s.interrupted(t, 480, rate));
    t += 10'000'000ull + 300'000'000ull;  // trou de 300 ms (filtre désactivé, source en pause)
    CHECK(s.interrupted(t, 480, rate));
    t -= 400'000'000ull;  // retour en arrière (média qui boucle)
    CHECK(s.interrupted(t, 480, rate));
    CHECK(!s.interrupted(0, 480, rate));
    CHECK(!s.interrupted(t + 5'000'000'000ull, 480, rate));  // après un horodatage nul : comme un premier bloc

    // La remise à zéro d'un moteur qui a déjà traité de la voix donne exactement le son d'un moteur neuf : plus rien de
    // la voix d'avant (ni queue d'écho ni de réverbération).
    const kbve::EngineParams p = kbve::presets::stade();
    const Signal before = goldenSignal(kRate, 20000), after = testSignal(2, 20000);
    kbve::Engine used;
    used.setParams(p);
    used.prepare({kRate, 441, 2});
    Signal a = before, b = after;
    std::vector<float*> ptr(2);
    for (std::size_t c = 0; c < 2; ++c) ptr[c] = a[c].data();
    used.process(ptr.data(), 2, 20000);
    used.reset();
    for (std::size_t c = 0; c < 2; ++c) ptr[c] = b[c].data();
    used.process(ptr.data(), 2, 20000);
    CHECK(identical(b, renderEngine(p, after, 20000)));

    // Le preset des filtres neufs existe (désigné par son identifiant, pas par sa place dans la liste).
    CHECK(kbve::presets::findPreset(kbve::presets::kDefaultPresetId) != nullptr);
}

/// Lit un fichier de textes du dossier locale/ (lignes clé="valeur"). `wellFormed` passe à faux si le fichier manque,
/// si une ligne n'a pas cette forme ou si une clé revient deux fois.
std::map<std::string, std::string> readLocale(const char* name, bool& wellFormed) {
    std::map<std::string, std::string> texts;
    std::ifstream in(std::filesystem::u8path(std::string(KBVE_LOCALE_DIR) + "/" + name), std::ios::binary);
    wellFormed = static_cast<bool>(in);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos || eq == 0 || line.size() < eq + 3 || line[eq + 1] != '"' || line.back() != '"') {
            std::fprintf(stderr, "   %s : ligne mal formée : %s\n", name, line.c_str());
            wellFormed = false;
            continue;
        }
        if (!texts.emplace(line.substr(0, eq), line.substr(eq + 2, line.size() - eq - 3)).second) {
            std::fprintf(stderr, "   %s : clé en double : %s\n", name, line.substr(0, eq).c_str());
            wellFormed = false;
        }
    }
    return texts;
}

void testLocaleFiles() {
    // Textes traduits communs à tous les hôtes (dossier locale/ du dépôt).
    bool frOk = false, enOk = false;
    const auto fr = readLocale("fr-FR.ini", frOk);
    const auto en = readLocale("en-US.ini", enOk);
    CHECK(frOk && enOk && !fr.empty());
    // Mêmes clés dans chaque langue, aucune valeur vide.
    CHECK(fr.size() == en.size());
    for (const auto& [key, value] : fr) {
        const bool both = en.count(key) == 1 && !value.empty() && !en.at(key).empty();
        if (!both) std::fprintf(stderr, "   texte absent ou vide dans une langue : %s\n", key.c_str());
        CHECK(both);
    }
    const auto has = [&fr, &en](const std::string& key) {
        const bool found = fr.count(key) == 1 && en.count(key) == 1;
        if (!found) std::fprintf(stderr, "   texte manquant : %s\n", key.c_str());
        return found;
    };
    // Un libellé par réglage, sauf l'interrupteur d'un module : son nom vient du cœur, en anglais dans toutes les
    // langues (moduleNameOfToggle), et ne doit pas être traduit en douce.
    for (const kbve::Parameter& p : kbve::parameters()) {
        if (kbve::moduleNameOfToggle(p.id) != nullptr) {
            CHECK(fr.count(p.id) == 0 && en.count(p.id) == 0 && fr.count(std::string(p.id) + ".Help") == 0);
        } else {
            CHECK(has(p.id));
        }
    }
    CHECK(kbve::moduleNameOfToggle("ringmod.enabled") != nullptr &&
          std::strcmp(kbve::moduleNameOfToggle("ringmod.enabled"), "Ring Modulator") == 0);
    CHECK(kbve::moduleNameOfToggle("correction.enabled") == nullptr);
    CHECK(kbve::moduleNameOfToggle("ringmod.mix") == nullptr);
    // Module de chaque réglage (titres des réglages dans un hôte) : la correction appartient à Pitch & Correction.
    CHECK(kbve::moduleInfoOf("correction.amount") == kbve::moduleInfoOf("pitch.shift"));
    CHECK(kbve::moduleInfoOf("pitch.shift") != nullptr && std::strcmp(kbve::moduleInfoOf("pitch.shift")->id, "pitch") == 0);
    CHECK(std::strcmp(kbve::moduleInfoOf("ringmod.mix")->shortName, "Ring Mod") == 0);
    CHECK(kbve::moduleInfoOf("inconnu.x") == nullptr);
    bool everyModule = true;
    for (const kbve::Parameter& p : kbve::parameters()) everyModule = everyModule && kbve::moduleInfoOf(p.id) != nullptr;
    CHECK(everyModule);
    // Fenêtre du plugin : un libellé court par réglage (sous les potards), la phrase de chaque module (en-tête du
    // panneau, bulle d'un module de la chaîne) ; chaque module a son écran, plus aucun n'est « à concevoir ».
    for (const kbve::Parameter& p : kbve::parameters())
        if (kbve::moduleNameOfToggle(p.id) == nullptr) CHECK(has(std::string(p.id) + ".Short"));
    const auto gone = [&fr, &en](const std::string& key) { return fr.count(key) == 0 && en.count(key) == 0; };
    for (const kbve::ModuleInfo& m : kbve::kModules) CHECK(has(std::string("Module.Desc.") + m.id) && gone(std::string("Module.Todo.") + m.id));
    CHECK(gone("Ui.Screen.Todo") && gone("Ui.Screen.TodoTitle") && gone("Ui.Screen.TodoBody"));
    // La bibliothèque de presets : son tiroir, ses actions, ses messages ; l'ancienne bulle de la touche Enregistrer.
    CHECK(gone("Ui.Save"));
    // Historique, A/B, fiche des paramètres et raccourcis : plus rien n'est « pas encore disponible ».
    CHECK(gone("Ui.Later"));
    for (const char* key : {"Ui.Undo.None", "Ui.Redo.None", "Ui.SlotB.Help", "Ui.CopyAB.Done", "Ui.History.Revert", "Ui.Settings.Title",
                            "Ui.Settings.Close", "Ui.Settings.Theme", "Ui.Settings.Theme.Note", "Ui.Settings.Light", "Ui.Settings.Dark",
                            "Ui.Settings.Tips", "Ui.Settings.Tips.Note", "Ui.Settings.Shortcuts", "Ui.Settings.Shortcuts.Note"})
        CHECK(has(key));
    for (const char* shortcut : {"Undo", "Redo", "Close", "Sheet", "Focus", "Fine", "Steps"})
        CHECK(has(std::string("Ui.Shortcut.") + shortcut) && has(std::string("Ui.Shortcut.") + shortcut + ".Keys"));
    for (const char* key : {"Ui.Save.User", "Ui.Save.UpToDate", "Ui.Save.Factory", "Ui.Library.Search", "Ui.Library.Factory", "Ui.Library.User",
                            "Ui.Library.NoMatch", "Ui.Library.NoUser", "Ui.Library.Save", "Ui.Library.Save.Help", "Ui.Library.SaveAs",
                            "Ui.Library.SaveAs.Help", "Ui.Library.Name", "Ui.Library.Ok", "Ui.Library.Duplicate", "Ui.Library.Duplicate.Help",
                            "Ui.Library.Rename", "Ui.Library.Rename.Help", "Ui.Library.Rename.Factory", "Ui.Library.Export",
                            "Ui.Library.Export.Help", "Ui.Library.Export.Title", "Ui.Library.Import", "Ui.Library.Import.Help",
                            "Ui.Library.Import.Title", "Ui.Library.NoDialog", "Ui.Library.Delete", "Ui.Library.Delete.Confirm",
                            "Ui.Library.Delete.Help", "Ui.Library.Delete.Factory", "Ui.Library.Untitled", "Ui.Toast.ExportFailed",
                            "Ui.Toast.ImportFailed", "Preset.Category.user"})
        CHECK(has(key));
    for (const char* key : {"RingMod.Screen.Kind", "RingMod.Screen.Voice", "RingMod.Screen.Carrier", "RingMod.Screen.Right", "RingMod.Screen.Result",
                            "RingMod.Screen.Waiting", "RingMod.Screen.Waiting.Body", "Pitch.Screen.Kind", "Pitch.Screen.Waiting",
                            "Pitch.Screen.Waiting.Body", "Ui.Screen.Live", "Ui.Screen.Frozen", "Ui.Screen.Waiting", "Compressor.Screen.Kind",
                            "Compressor.Screen.Waiting.Body", "DeEsser.Screen.Kind", "DeEsser.Screen.Waiting.Body", "Viz.Explain.Comp.RatioOff",
                            "Viz.Explain.Comp.On", "Viz.Explain.Comp.Off", "Viz.Explain.DeEsser.On", "Viz.Explain.DeEsser.Off",
                            "Chain.Metric.Gap", "Chain.Metric.Gain", "Chain.Metric.MaxReduction", "Chain.Metric.Sibilance",
                            "Chain.Metric.Threshold", "Chain.GainLane", "LowCut.Screen.Kind", "Band.Screen.Kind", "Chain.Metric.Cutoff",
                            "Chain.Metric.Band", "Viz.Explain.LowCut.On", "Viz.Explain.LowCut.Off", "Viz.Explain.Band.Steep",
                            "Viz.Explain.Band.SteepOff", "Viz.Explain.Band.PeakIdle", "Viz.Explain.Band.ShelfIdle", "Viz.Explain.Band.On",
                            "Viz.Explain.Band.Off", "Spectrum.Region.0", "Spectrum.Region.1", "Spectrum.Region.2", "Spectrum.Region.3",
                            "Resonator.Screen.Kind", "Saturator.Screen.Kind", "Bitcrusher.Screen.Kind", "Chain.Metric.Frequency",
                            "Chain.Metric.Harmonics", "Chain.Metric.Odd", "Chain.Metric.All", "Chain.Metric.Ringing", "Chain.Metric.Drive",
                            "Chain.Metric.InCurve", "Chain.Metric.Resolution", "Chain.Metric.Rate", "Chain.NoEffect", "Chain.InputAxis",
                            "Chain.OutputAxis", "Viz.Explain.Res.OddOn", "Viz.Explain.Res.OddOff", "Viz.Explain.Res.On",
                            "Viz.Explain.Res.Off", "Viz.Explain.Sat.On", "Viz.Explain.Sat.Off", "Viz.Explain.Crush.On",
                            "Viz.Explain.Crush.Off", "Delay.Screen.Kind", "Reverb.Screen.Kind", "Tail.Screen.Impulse",
                            "Tail.Screen.Phrase", "Chain.Metric.Time", "Chain.Metric.Repeats", "Chain.Metric.Level",
                            "Chain.Metric.Size", "Chain.Metric.Decay", "Viz.Explain.Delay.PingPongOn", "Viz.Explain.Delay.PingPongOff",
                            "Viz.Explain.Delay.On", "Viz.Explain.Delay.Off", "Viz.Explain.Reverb.On", "Viz.Explain.Reverb.Off"})
        CHECK(has(key));
    // Modèles à remplir : autant de « %s » dans chaque langue.
    for (const char* key : {"Ui.Retouch.One", "Ui.Retouch.Many", "Ui.Hidden.One", "Ui.Hidden.Many", "Ui.Retouches.Help", "Ui.RetouchLine",
                            "Ui.Advanced.None", "Ui.More", "RingMod.Screen.Slow", "RingMod.Screen.Fixed",
                            "RingMod.Screen.Track", "DeEsser.Screen.From", "Viz.Explain.Comp.Amount", "Viz.Explain.Comp.Threshold",
                            "Viz.Explain.Comp.Ratio", "Viz.Explain.Comp.Idle", "Viz.Explain.Comp.Attack", "Viz.Explain.Comp.Release",
                            "Viz.Explain.Comp.Makeup", "Viz.Explain.DeEsser.Frequency", "Viz.Explain.DeEsser.Threshold",
                            "Viz.Explain.DeEsser.Range", "Viz.Explain.LowCut.Frequency", "Viz.Explain.Band.Low", "Viz.Explain.Band.High",
                            "Viz.Explain.Band.PeakHz", "Viz.Explain.Band.PeakDb", "Viz.Explain.Band.PeakQ", "Viz.Explain.Band.ShelfHz",
                            "Viz.Explain.Band.ShelfDb", "Viz.Explain.Band.Mix", "Viz.Explain.Band.Output", "Viz.Explain.Res.Frequency",
                            "Viz.Explain.Res.Feedback", "Viz.Explain.Res.Dry", "Viz.Explain.Res.Wet", "Viz.Explain.Sat.Drive",
                            "Viz.Explain.Sat.Asymmetry", "Viz.Explain.Sat.Mix", "Viz.Explain.Sat.Output", "Viz.Explain.Crush.Rate",
                            "Viz.Explain.Crush.Bits", "Viz.Explain.Crush.Mix", "Bitcrusher.Screen.Levels", "Viz.Explain.Delay.Time",
                            "Viz.Explain.Delay.Feedback", "Viz.Explain.Delay.Tone", "Viz.Explain.Delay.Mix", "Viz.Explain.Reverb.Size",
                            "Viz.Explain.Reverb.Decay", "Viz.Explain.Reverb.Tone", "Viz.Explain.Reverb.PreDelay",
                            "Viz.Explain.Reverb.Mix", "Ui.Library.Perso", "Ui.Library.Copy", "Ui.Toast.Saved", "Ui.Toast.UpToDate",
                            "Ui.Toast.SaveFailed", "Ui.Toast.Renamed", "Ui.Toast.RenameFailed", "Ui.Toast.Deleted", "Ui.Toast.DeleteFailed",
                            "Ui.Toast.Exported", "Ui.Toast.Imported.One", "Ui.Toast.Imported.Many", "Ui.History.Preset",
                            "Ui.History.RevertModule", "Ui.History.On", "Ui.History.Off", "Ui.History.Change", "Ui.History.Set",
                            "Ui.History.Notes", "Ui.History.Many", "Ui.History.Quick"}) {
        const auto holes = [](const std::string& s) {
            int n = 0;
            for (std::size_t at = s.find("%s"); at != std::string::npos; at = s.find("%s", at + 2)) ++n;
            return n;
        };
        CHECK(has(key) && holes(fr.at(key)) > 0 && holes(fr.at(key)) == holes(en.at(key)));
    }
    // Chaque preset d'usine : nom, description et famille traduits ; le nom français est celui du cœur.
    for (const auto& p : kbve::presets::factoryPresets()) {
        const std::string name = std::string("Preset.Name.") + p.id;
        CHECK(has(name) && has(std::string("Preset.Desc.") + p.id) && has(std::string("Preset.Category.") + p.category));
        CHECK(fr.count(name) == 1 && fr.at(name) == p.name);
    }
    for (const char* category : kbve::presets::presetCategories()) CHECK(has(std::string("Preset.Category.") + category));
    for (int n = 0; n < 12; ++n) CHECK(has("Note." + std::to_string(n)));
    // Typographie française : espace insécable (et non espace ordinaire) dans les guillemets et devant : ; ? ! %.
    for (const auto& [key, value] : fr) {
        bool plainSpace = false;
        for (const char* bad : {" :", " ;", " ?", " !", " »", "« "})
            plainSpace = plainSpace || value.find(bad) != std::string::npos;
        for (std::size_t at = value.find(" %"); at != std::string::npos; at = value.find(" %", at + 1)) {
            const char next = at + 2 < value.size() ? value[at + 2] : '\0';
            plainSpace = plainSpace || (next != 's' && next != 'd');  // « %s » : une valeur insérée, pas un pourcentage
        }
        if (plainSpace) std::fprintf(stderr, "   espace ordinaire devant une ponctuation : %s\n", key.c_str());
        CHECK(!plainSpace);
    }
    // Lecture par TextTable (celle du plugin VST3, qui intègre ces fichiers) : exactement les mêmes textes.
    for (const char* name : {"fr-FR.ini", "en-US.ini"}) {
        std::ifstream in(std::filesystem::u8path(std::string(KBVE_LOCALE_DIR) + "/" + name), std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const kbve::TextTable table = kbve::TextTable::parse(text);
        const auto& reference = std::strcmp(name, "fr-FR.ini") == 0 ? fr : en;
        bool same = table.size() == reference.size();
        for (const auto& [key, value] : reference) same = same && table.find(key) != nullptr && *table.find(key) == value;
        CHECK(same);
    }
    const kbve::TextTable t =
        kbve::TextTable::parse("\xEF\xBB\xBF; commentaire\r\na=\"un\"\r\nmal formée\nb=\"\"\nc=sans guillemets\na=\"deux\"");
    CHECK(t.size() == 2 && t.get("a", "?") == "deux" && t.get("b", "?").empty() && t.find("c") == nullptr);
    CHECK(t.get("z", "défaut") == "défaut");
}

void testHostLogic() {
    // Règles de la fenêtre, communes à tous les hôtes. Réglage sans effet : il dépend des autres réglages.
    kbve::EngineParams e = kbve::presets::klubbotOriginal();
    const auto active = [&e](const char* id) { return kbve::parameterActive(*kbve::findParameter(id), e); };
    e.ringModulator.trackRatio = 1.0;
    CHECK(!active("ringmod.frequency") && active("ringmod.track"));
    e.ringModulator.trackRatio = 0.0;
    CHECK(active("ringmod.frequency"));
    e.compressor.ratio = 1.0;
    CHECK(!active("compressor.threshold") && !active("compressor.attack") && !active("compressor.release"));
    e.compressor.ratio = 4.0;
    CHECK(active("compressor.threshold"));
    e.bandFilter.peakDb = 0.0;
    e.bandFilter.shelfDb = 0.0;
    CHECK(!active("band.peakHz") && !active("band.peakQ") && !active("band.shelfHz"));
    e.pitch.correction.monotoneMidi = 57;
    CHECK(!active("correction.intonation") && !active("correction.notes") && !active("correction.snapMax"));
    e.pitch.correction.monotoneMidi = -1;
    e.pitch.correction.amount = 0.0;
    CHECK(active("correction.intonation") && !active("correction.notes") && !active("correction.syllableGap"));

    // Réglages rapides : neutres, ils ne changent rien ; un décalage de hauteur sur un preset sans module de hauteur
    // l'allume en simple transposition ; valeurs hors plage ramenées, valeurs non finies neutres.
    const kbve::EngineParams original = kbve::presets::klubbotOriginal();
    const kbve::EngineParams neutral = kbve::withQuickSettings(original, kbve::QuickSettings{});
    CHECK(kbve::sameParameters(neutral, original) && neutral.master.mix == 1.0 && neutral.master.outputDb == 0.0);
    kbve::EngineParams noPitch = original;
    noPitch.pitchEnabled = false;
    kbve::QuickSettings q;
    q.pitch = 3.0;
    q.intensity = 40.0;
    q.volume = 30.0;
    const kbve::EngineParams shifted = kbve::withQuickSettings(noPitch, q);
    CHECK(shifted.pitchEnabled && !shifted.pitch.correctionEnabled && shifted.pitch.shiftSemitones == 3.0 &&
          shifted.pitch.formantFollow == 0.0);
    CHECK(shifted.master.mix == 0.4 && shifted.master.outputDb == kbve::kQuickVolume.max);
    CHECK(kbve::withQuickSettings(original, q).pitch.shiftSemitones == original.pitch.shiftSemitones + 3.0);
    q.intensity = std::numeric_limits<double>::quiet_NaN();
    q.pitch = std::numeric_limits<double>::infinity();
    const kbve::EngineParams guarded = kbve::withQuickSettings(original, q);
    CHECK(guarded.master.mix == 1.0 && guarded.pitch.shiftSemitones == original.pitch.shiftSemitones);
    CHECK(kbve::kQuickIntensity.number == 1 && kbve::kQuickPitch.number == 2 && kbve::kQuickVolume.number == 3);
    CHECK(kbve::findParameterByNumber(kbve::kQuickVolume.number) == nullptr);  // numéros réservés aux hôtes

    // Annuler / rétablir : un geste sans effet n'est pas gardé ; un nouveau geste oublie ce qu'on pouvait rétablir ;
    // la capacité fait oublier les plus anciens.
    kbve::EditHistory<int> history(3);
    history.commit("rien", 1, 1);
    CHECK(!history.canUndo());
    history.commit("a", 1, 2);
    history.commit("b", 2, 3);
    CHECK(history.undoLabel() == "b" && history.redoLabel().empty());
    CHECK(history.undo() == std::optional<int>(2) && history.redoLabel() == "b");
    CHECK(history.redo() == std::optional<int>(3));
    CHECK(history.undo() == std::optional<int>(2) && history.undo() == std::optional<int>(1) && !history.undo());
    CHECK(history.canRedo());
    history.commit("c", 1, 5);
    CHECK(!history.canRedo() && history.undoLabel() == "c");
    history.commit("d", 5, 6);
    history.commit("e", 6, 7);
    history.commit("f", 7, 8);  // capacité 3 : « c » est oublié
    CHECK(history.undo() == std::optional<int>(7) && history.undo() == std::optional<int>(6) &&
          history.undo() == std::optional<int>(5) && !history.canUndo());

    // A/B : la première fois, B reçoit une copie de A ; chaque emplacement garde son état ; « A → B » copie.
    kbve::ABSlots<int> ab;
    CHECK(ab.current() == kbve::ABSlots<int>::Slot::A);
    CHECK(ab.switchTo(kbve::ABSlots<int>::Slot::B, 10) == 10);  // B : copie de A
    CHECK(ab.switchTo(kbve::ABSlots<int>::Slot::A, 20) == 10);  // B réglé à 20, retour à A (10)
    CHECK(ab.switchTo(kbve::ABSlots<int>::Slot::B, 11) == 20);  // A réglé à 11, B retrouvé
    ab.copyToOther(20);
    CHECK(ab.switchTo(kbve::ABSlots<int>::Slot::A, 21) == 20);  // A avait reçu la copie de B
    CHECK(ab.switchTo(kbve::ABSlots<int>::Slot::A, 22) == 22);  // déjà affiché : rien ne change
    ab.reset();
    CHECK(ab.current() == kbve::ABSlots<int>::Slot::A && ab.switchTo(kbve::ABSlots<int>::Slot::B, 30) == 30);
}

void testPresetLibrary() {
    // Bibliothèque de presets personnels : un fichier .kbvoice par preset, dans un dossier d'essai effacé ensuite.
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "kbve-test-bibliotheque";
    std::error_code ec;
    fs::remove_all(dir, ec);
    const kbve::PresetLibrary lib(dir / "Presets");
    CHECK(lib.list(kbve::EngineParams{}).empty());  // dossier absent : liste vide

    kbve::EngineParams robot = kbve::presets::klubbotOriginal();
    robot.pitch.shiftSemitones = 3.25;
    std::string error;
    CHECK(lib.save("Mon robot", robot, &error));  // crée le dossier
    CHECK(fs::exists(dir / "Presets" / "Mon robot.kbvoice"));
    auto all = lib.list(kbve::EngineParams{});
    CHECK(all.size() == 1 && all[0].name == "Mon robot" && all[0].params.pitch.shiftSemitones == 3.25);
    CHECK(kbve::sameParameters(all[0].params, robot));  // valeurs exactes, relues du fichier

    // Même nom (majuscules confondues) : remplacé ; nom libre : « (2) ».
    robot.pitch.shiftSemitones = 5.0;
    CHECK(lib.save("mon robot", robot));
    all = lib.list(kbve::EngineParams{});
    CHECK(all.size() == 1 && all[0].params.pitch.shiftSemitones == 5.0 && all[0].name == "mon robot");
    CHECK(lib.uniqueName("Mon Robot") == "Mon Robot (2)" && lib.uniqueName("Autre") == "Autre");
    CHECK(lib.uniqueName("MON ROBOT", "mon robot") == "MON ROBOT");  // le preset renommé ne se gêne pas lui-même

    // Caractères interdits dans un nom de fichier : remplacés ; deux noms qui donnent le même fichier : tous deux gardés.
    CHECK(kbve::PresetLibrary::fileNameFor("a/b:c?") == "a_b_c_.kbvoice");
    CHECK(kbve::PresetLibrary::fileNameFor("con") == "_con.kbvoice" && kbve::PresetLibrary::fileNameFor("COM1.x") == "_COM1.x.kbvoice");
    CHECK(kbve::PresetLibrary::fileNameFor("  .  ") == "preset.kbvoice" && kbve::PresetLibrary::fileNameFor(".cache") == "_.cache.kbvoice");
    CHECK(kbve::PresetLibrary::fileNameFor("Voix d'Été") == "Voix d'Été.kbvoice");
    CHECK(lib.save("a/b", robot) && lib.save("a_b", robot));
    CHECK(lib.list(kbve::EngineParams{}).size() == 3);
    CHECK(lib.save("Voix d'Été", robot));
    CHECK(fs::exists(dir / "Presets" / fs::u8path("Voix d'Été.kbvoice")));

    // Renommer : le fichier suit ; nom pris : refusé ; seule la casse change : un seul fichier.
    CHECK(lib.rename("a/b", "Ancien a/b", &error));
    CHECK(!lib.rename("Ancien a/b", "a_b", &error) && !lib.rename("Inconnu", "X"));
    CHECK(lib.rename("mon robot", "Mon Robot"));
    all = lib.list(kbve::EngineParams{});
    CHECK(all.size() == 4);
    bool renamed = false;
    for (const auto& e : all) renamed = renamed || (e.name == "Mon Robot" && e.params.pitch.shiftSemitones == 5.0);
    CHECK(renamed);

    // Fichier abîmé : ignoré et compté ; supprimer.
    { std::ofstream(dir / "Presets" / "abime.kbvoice") << "{ pas du json"; }
    std::size_t skipped = 0;
    CHECK(lib.list(kbve::EngineParams{}, &skipped).size() == 4 && skipped == 1);
    CHECK(lib.remove("a_b") && !lib.remove("a_b"));
    CHECK(lib.list(kbve::EngineParams{}).size() == 3);
    CHECK(!lib.save("   ", robot, &error) && !error.empty());
    fs::remove_all(dir, ec);
}

void testPreferences() {
    // Préférences d'affichage : thème du panneau du module (clair par défaut), bulles d'aide (oui par défaut), dans
    // un fichier lisible, relu tel quel ; lecture tolérante d'un fichier retouché à la main ou plus récent.
    using kbve::DisplayPreferences;
    namespace prefs = kbve::preferences;
    const DisplayPreferences defaults;
    CHECK(defaults.moduleTheme == DisplayPreferences::Theme::Light && defaults.tooltips);
    for (auto theme : {DisplayPreferences::Theme::Light, DisplayPreferences::Theme::Dark})
        for (bool tips : {true, false}) {
            DisplayPreferences p;
            p.moduleTheme = theme;
            p.tooltips = tips;
            CHECK(prefs::read(prefs::write(p)) == p);
        }
    DisplayPreferences dark;
    dark.moduleTheme = DisplayPreferences::Theme::Dark;
    dark.tooltips = false;
    CHECK(prefs::write(dark).find("version=1\ntheme=dark\ntooltips=off\n") != std::string::npos);
    CHECK(prefs::read("") == defaults);
    // Marque d'ordre d'octets, fins de ligne Windows, espaces, majuscules, commentaires, clé inconnue, valeur illisible.
    DisplayPreferences darkWithTips;
    darkWithTips.moduleTheme = DisplayPreferences::Theme::Dark;
    CHECK(prefs::read("\xEF\xBB\xBF; essai\r\n  Theme = DARK \r\nzoom=2\r\ntooltips=peut-etre\r\n") == darkWithTips);
    CHECK(prefs::read("theme=sepia\ntooltips=no").moduleTheme == DisplayPreferences::Theme::Light);
    CHECK(!prefs::read("tooltips=0").tooltips && prefs::read("tooltips=yes").tooltips);

    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "kbve-test-preferences";
    std::error_code ec;
    fs::remove_all(dir, ec);
    const fs::path file = dir / "Configuration" / "preferences.ini";
    DisplayPreferences loaded = dark;
    CHECK(!prefs::load(file, loaded) && loaded == defaults);  // absent : valeurs par défaut
    std::string error;
    CHECK(prefs::save(file, dark, &error));  // crée le dossier
    CHECK(fs::exists(file) && !fs::exists(dir / "Configuration" / "preferences.ini.tmp"));
    CHECK(prefs::load(file, loaded) && loaded == dark);
    CHECK(prefs::save(file, defaults) && prefs::load(file, loaded) && loaded == defaults);  // remplacé
    fs::remove_all(dir, ec);
}

void testParameterValues() {
    // Positions normalisées (curseurs, automatisation) : bornes exactes, course croissante, aller-retour sans dérive
    // sur toutes les valeurs des presets d'usine, pas exacts pour les interrupteurs et les entiers.
    bool bounds = true, monotonic = true, roundTrip = true, keeping = true, steps = true;
    for (const auto& p : kbve::parameters()) {
        if (kbve::toNormalized(p, p.min) != 0.0 || kbve::toNormalized(p, p.max) != 1.0 ||
            kbve::fromNormalized(p, 0.0) != p.min || kbve::fromNormalized(p, 1.0) != p.max) {
            bounds = false;
            std::fprintf(stderr, "   (bornes de %s)\n", p.id);
        }
        double previous = -std::numeric_limits<double>::infinity();
        for (int k = 0; k <= 400; ++k) {
            const double v = kbve::fromNormalized(p, k / 400.0);
            if (v < previous) monotonic = false;
            previous = v;
        }
        const bool stepped = kbve::scaleOf(p) == kbve::Scale::Steps;
        for (const auto& preset : kbve::presets::factoryPresets()) {
            const double v = p.get(preset.make());
            const double n = kbve::toNormalized(p, v);
            const double back = kbve::fromNormalized(p, n);
            if (stepped ? back != v : std::fabs(back - v) > 1e-9 * std::max(1.0, std::fabs(v))) {
                roundTrip = false;
                std::fprintf(stderr, "   (aller-retour de %s : %.17g -> %.17g)\n", p.id, v, back);
            }
            if (kbve::fromNormalizedKeeping(p, n, v) != v) keeping = false;
        }
        if (stepped && kbve::stepCount(p) <= 4095)
            for (int k = 0; k <= kbve::stepCount(p); ++k) {
                const double v = p.min + k;
                if (kbve::fromNormalized(p, kbve::toNormalized(p, v)) != v) steps = false;
            }
    }
    CHECK(bounds);
    CHECK(monotonic);
    CHECK(roundTrip);
    CHECK(keeping);
    CHECK(steps);
    const kbve::Parameter& frequency = *kbve::findParameter("ringmod.frequency");
    CHECK(kbve::scaleOf(frequency) == kbve::Scale::Logarithmic);
    CHECK_NEAR(kbve::toNormalized(frequency, std::sqrt(frequency.min * frequency.max)), 0.5, 1e-12);
    CHECK(kbve::scaleOf(*kbve::findParameter("compressor.ratio")) == kbve::Scale::Logarithmic);
    CHECK(kbve::scaleOf(*kbve::findParameter("pitch.shift")) == kbve::Scale::Linear);
    CHECK(kbve::stepCount(*kbve::findParameter("pitch.enabled")) == 1);
    CHECK(kbve::fromNormalized(*kbve::findParameter("pitch.enabled"), 0.6) == 1.0);
    CHECK(kbve::fromNormalized(frequency, std::numeric_limits<double>::quiet_NaN()) == frequency.min);
    CHECK(!kbve::isAutomatable(*kbve::findParameter("correction.notes")));
    CHECK(kbve::isAutomatable(*kbve::findParameter("correction.monotone")));
    // Réglages avancés (cachés en mode simple) : les 31 de la maquette, tous de vrais réglages ; jamais l'interrupteur
    // d'un module ; chaque module garde au moins un réglage en mode simple.
    int advanced = 0;
    bool noToggle = true;
    for (const kbve::Parameter& p : kbve::parameters())
        if (kbve::isAdvanced(p)) {
            ++advanced;
            noToggle = noToggle && kbve::moduleNameOfToggle(p.id) == nullptr;
        }
    CHECK(advanced == 31 && noToggle);
    CHECK(kbve::isAdvanced(*kbve::findParameter("correction.notes")) && !kbve::isAdvanced(*kbve::findParameter("ringmod.frequency")));
    for (const kbve::ModuleInfo& m : kbve::kModules) {
        bool simple = false;
        for (const kbve::Parameter& p : kbve::parameters())
            simple = simple || (kbve::moduleInfoOf(p.id) == &m && kbve::moduleNameOfToggle(p.id) == nullptr && !kbve::isAdvanced(p));
        CHECK(simple);
    }
    CHECK(kbve::defaultValue(*kbve::findParameter("pitch.shift")) == kbve::presets::klubbotOriginal().pitch.shiftSemitones);

    // Texte d'une valeur, en français et en anglais (espace insécable avant l'unité, signe moins typographique).
#define NB "\xC2\xA0"
#define MINUS "\xE2\x88\x92"
    struct Case {
        const char* id;
        double value;
        const char* fr;
        const char* en;
    };
    const Case cases[] = {
        {"pitch.shift", 4.44, "+4,4" NB "dt", "+4.4" NB "st"},
        {"pitch.shift", -2.5, MINUS "2,5" NB "dt", MINUS "2.5" NB "st"},
        {"ringmod.frequency", 70.0, "70" NB "Hz", "70" NB "Hz"},
        {"resonator.frequency", 119.587, "120" NB "Hz", "120" NB "Hz"},
        {"filter.frequency", 54.35, "54,4" NB "Hz", "54.4" NB "Hz"},
        {"band.peakHz", 3301.8, "3,3" NB "kHz", "3.3" NB "kHz"},
        {"band.high", 15000.0, "15" NB "kHz", "15" NB "kHz"},
        {"band.outputDb", -0.6, MINUS "0,6" NB "dB", MINUS "0.6" NB "dB"},
        {"band.outputDb", 0.0, "0,0" NB "dB", "0.0" NB "dB"},
        {"pitch.outputDb", 2.4, "+2,4" NB "dB", "+2.4" NB "dB"},
        {"ringmod.mix", 1.0, "100" NB "%", "100" NB "%"},
        {"ringmod.spread", 0.3, "27\xC2\xB0", "27\xC2\xB0"},
        {"ringmod.rectify", -0.02, MINUS "2" NB "%", MINUS "2" NB "%"},
        {"compressor.ratio", 4.0, "4,0" NB ":" NB "1", "4.0:1"},
        {"correction.monotone", -1.0, "désactivé", "off"},
        {"correction.monotone", 57.0, "La3", "A3"},
        {"correction.notes", 2116.0, "3" NB "notes", "3" NB "notes"},
        {"pitch.enabled", 1.0, "oui", "on"},
        {"reverb.decay", 1.5, "1,50" NB "s", "1.50" NB "s"},
        {"delay.time", 350.0, "350" NB "ms", "350" NB "ms"},
        {"ringmod.track", 0.0, "fixe", "fixed"},
        {"ringmod.track", 1.5, "\xC3\x97" NB "1,50", "\xC3\x97" NB "1.50"},
        {"band.peakQ", 2.02, "Q" NB "2,02", "Q" NB "2.02"},
        {"bitcrusher.bits", 8.0, "8" NB "bits", "8" NB "bits"},
    };
    bool texts = true;
    for (const Case& c : cases) {
        const kbve::Parameter& p = *kbve::findParameter(c.id);
        const std::string fr = kbve::formatValue(p, c.value, kbve::Language::French);
        const std::string en = kbve::formatValue(p, c.value, kbve::Language::English);
        if (fr != c.fr || en != c.en) {
            texts = false;
            std::fprintf(stderr, "   (texte de %s = %g : « %s », « %s »)\n", c.id, c.value, fr.c_str(), en.c_str());
        }
    }
    CHECK(texts);

    // Saisie : virgule ou point, « k », unités, signe moins typographique, mots et noms de notes.
    auto parse = [](const char* id, const char* text) { return kbve::parseValue(*kbve::findParameter(id), text); };
    CHECK_NEAR(parse("ringmod.frequency", "1,2 kHz"), 1200.0, 1e-9);
    CHECK_NEAR(parse("ringmod.frequency", "70"), 70.0, 0.0);
    CHECK_NEAR(parse("band.outputDb", MINUS "3,5" NB "dB"), -3.5, 0.0);
    CHECK_NEAR(parse("pitch.shift", "+4,44 dt"), 4.44, 0.0);
    CHECK_NEAR(parse("ringmod.mix", "75 %"), 0.75, 0.0);
    CHECK_NEAR(parse("ringmod.spread", "27\xC2\xB0"), 0.3, 1e-12);
    CHECK_NEAR(parse("ringmod.rectify", "-2 %"), -0.02, 1e-15);
    CHECK_NEAR(parse("compressor.ratio", "4:1"), 4.0, 0.0);
    CHECK_NEAR(parse("band.peakQ", "Q 2,02"), 2.02, 0.0);
    CHECK_NEAR(parse("ringmod.track", "\xC3\x97 1,5"), 1.5, 0.0);
    CHECK(parse("ringmod.track", "Fixe") == 0.0);
    CHECK(parse("pitch.enabled", "Oui") == 1.0 && parse("pitch.enabled", "off") == 0.0);
    CHECK(parse("correction.monotone", "Désactivé") == -1.0);
    CHECK(parse("correction.monotone", "La3") == 57.0 && parse("correction.monotone", "A3") == 57.0);
    CHECK(parse("correction.monotone", "sol#2") == 44.0 && parse("correction.monotone", "57") == 57.0);
    CHECK(std::isnan(parse("pitch.shift", "abc")) && std::isnan(parse("pitch.enabled", "peut-être")));
    CHECK(std::isnan(parse("pitch.shift", "")));
    // Une valeur affichée puis saisie telle quelle revient à la valeur affichée.
    CHECK_NEAR(parse("band.peakHz", kbve::formatValue(*kbve::findParameter("band.peakHz"), 3301.8, kbve::Language::French).c_str()),
               3300.0, 1e-9);
    // Réglages rapides : texte et saisie.
    CHECK(kbve::formatQuickValue(kbve::kQuickIntensity, 75.0, kbve::Language::French) == "75" NB "%");
    CHECK(kbve::formatQuickValue(kbve::kQuickPitch, 1.5, kbve::Language::French) == "+1,5" NB "dt");
    CHECK(kbve::formatQuickValue(kbve::kQuickPitch, -2.0, kbve::Language::English) == MINUS "2" NB "st");
    CHECK(kbve::formatQuickValue(kbve::kQuickVolume, -3.0, kbve::Language::French) == MINUS "3" NB "dB");
    CHECK(kbve::formatQuickValue(kbve::kQuickVolume, 0.0, kbve::Language::French) == "0" NB "dB");
    CHECK(kbve::parseQuickValue(kbve::kQuickPitch, "+1,5 dt") == 1.5 && kbve::parseQuickValue(kbve::kQuickIntensity, "75 %") == 75.0);
    CHECK(kbve::parseQuickValue(kbve::kQuickVolume, MINUS "3,0" NB "dB") == -3.0);
    CHECK(std::isnan(kbve::parseQuickValue(kbve::kQuickIntensity, "beaucoup")));
    // Position normalisée des réglages rapides : chaque pas fait l'aller-retour exactement.
    bool quickRoundTrip = true;
    for (const kbve::QuickRange* r : {&kbve::kQuickIntensity, &kbve::kQuickPitch, &kbve::kQuickVolume})
        for (int k = 0; k <= kbve::quickStepCount(*r); ++k) {
            const double v = r->min + k * r->step;
            quickRoundTrip = quickRoundTrip && kbve::quickFromNormalized(*r, kbve::quickToNormalized(*r, v)) == v;
        }
    CHECK(quickRoundTrip && kbve::quickStepCount(kbve::kQuickIntensity) == 100 && kbve::quickStepCount(kbve::kQuickPitch) == 48);
    CHECK(kbve::quickFromNormalized(kbve::kQuickVolume, kbve::quickToNormalized(kbve::kQuickVolume, kbve::kQuickVolume.neutral)) == 0.0);
#undef NB
#undef MINUS
}

void testParameterNumbers() {
    // Numéros figés (tests/parameter_ids.inc) : un hôte VST3 enregistre l'automatisation par numéro. Chaque réglage
    // garde le sien, aucun n'est réutilisé, 1 à 99 restent aux réglages propres aux hôtes. Un réglage ajouté doit
    // recevoir le sien dans la liste : un choix conscient, pas un numéro tiré de sa place dans la table.
    struct Frozen {
        const char* id;
        std::uint32_t number;
    };
    static const Frozen frozen[] = {
#include "parameter_ids.inc"
    };
    const auto& table = kbve::parameters();
    CHECK(std::size(frozen) == table.size());
    bool frozenOk = true, unique = true, found = true;
    for (const auto& p : table) {
        const Frozen* f = nullptr;
        for (const Frozen& x : frozen)
            if (std::strcmp(x.id, p.id) == 0) f = &x;
        if (f == nullptr || f->number != p.number || p.number < 100) {
            frozenOk = false;
            std::fprintf(stderr, "   (numéro de %s : %u, figé : %u)\n", p.id, p.number, f ? f->number : 0u);
        }
        for (const auto& q : table)
            if (&q != &p && q.number == p.number) unique = false;
        if (kbve::findParameterByNumber(p.number) != &p) found = false;
    }
    CHECK(frozenOk);
    CHECK(unique);
    CHECK(found);
    CHECK(kbve::findParameterByNumber(0) == nullptr && kbve::findParameterByNumber(1) == nullptr);

    // Alias : chaque ancien identifiant mène à un réglage actuel, et n'est le nom d'aucun réglage actuel.
    const kbve::ParameterAlias* aliases = kbve::kParameterAliases.data();
    for (std::size_t k = 0; k != kbve::kParameterAliases.size(); ++k) {
        CHECK(kbve::findParameter(aliases[k].oldId) == nullptr);
        CHECK(kbve::findParameterOrAlias(aliases[k].oldId) != nullptr);
    }
    // Résolution, sur une table d'essai : renommages successifs suivis, identifiant actuel ou inconnu rendu tel quel.
    const kbve::ParameterAlias trial[] = {{"pitch.semitones", "pitch.transpose"}, {"pitch.transpose", "pitch.shift"}};
    CHECK(std::strcmp(kbve::currentParameterId("pitch.semitones", trial, 2), "pitch.shift") == 0);
    CHECK(std::strcmp(kbve::currentParameterId("pitch.transpose", trial, 2), "pitch.shift") == 0);
    CHECK(std::strcmp(kbve::currentParameterId("pitch.shift", trial, 2), "pitch.shift") == 0);
    CHECK(std::strcmp(kbve::currentParameterId("inconnu", trial, 2), "inconnu") == 0);
    CHECK(kbve::findParameterOrAlias("pitch.shift") == kbve::findParameter("pitch.shift"));
}

void testRegistry() {
    // Le registre des modules est la seule liste : la chaîne du moteur suit son ordre, module par module ; les étages en
    // dérivent ; chaque module a son réglage « .enabled » dans la table, dans le même ordre, et c'est bien le même
    // interrupteur que celui du registre.
    const kbve::Engine engine;
    static_assert(kbve::Engine::kStages == kbve::kModuleCount, "un étage par module du registre");
    for (int k = 0; k < kbve::kModuleCount; ++k) {
        CHECK(std::strcmp(engine.chainModule(k), kbve::kModules[k].id) == 0);
        CHECK(std::strcmp(kbve::Engine::stageModule(k), kbve::kModules[k].id) == 0);
        CHECK(kbve::stageOf(kbve::kModules[k].id) == k + 1);
        CHECK(kbve::findModule(kbve::kModules[k].id) == &kbve::kModules[k]);
    }
    CHECK(kbve::stageOf("correction") == 1 && kbve::stageOf("inconnu") == 0 && kbve::findModule("inconnu") == nullptr);
    std::vector<std::string> groups;
    for (const kbve::Parameter& p : kbve::parameters()) {
        const std::string id = p.id;
        if (id.size() < 8 || id.compare(id.size() - 8, 8, ".enabled") != 0 || id == "correction.enabled") continue;
        groups.push_back(kbve::moduleOf(p.id));
        const kbve::ModuleInfo* m = kbve::findModule(groups.back().c_str());
        CHECK(m != nullptr);
        if (m == nullptr) continue;
        kbve::EngineParams e;
        p.set(e, 1.0);
        const bool on = e.*(m->enabled);
        p.set(e, 0.0);
        CHECK(on && !(e.*(m->enabled)));  // le réglage de la table et l'interrupteur du registre sont le même champ
    }
    bool sameOrder = groups.size() == static_cast<std::size_t>(kbve::kModuleCount);
    for (std::size_t k = 0; sameOrder && k < groups.size(); ++k) sameOrder = groups[k] == kbve::kModules[k].id;
    CHECK(sameOrder);
    CHECK(kbve::moduleOf("correction.amount") == "correction" && kbve::moduleOf("pitch.shift") == "pitch");

    // Tables sans entrée nulle ; presets d'usine : identifiants uniques (sans « : », réservé aux presets personnels),
    // famille listée (sinon le preset disparaîtrait de la liste d'OBS), chaque famille utilisée.
    bool tableOk = true;
    for (const kbve::Parameter& p : kbve::parameters())
        tableOk = tableOk && p.id != nullptr && p.unit != nullptr && p.get != nullptr && p.set != nullptr;
    CHECK(tableOk);
    const auto& presets = kbve::presets::factoryPresets();
    const auto& categories = kbve::presets::presetCategories();
    bool presetsOk = true;
    for (std::size_t i = 0; i < presets.size(); ++i) {
        const auto& p = presets[i];
        presetsOk = presetsOk && p.id && p.name && p.make && p.category && std::strchr(p.id, ':') == nullptr;
        bool listed = false;
        for (const char* c : categories) listed = listed || (c && p.category && std::strcmp(c, p.category) == 0);
        presetsOk = presetsOk && listed;
        for (std::size_t j = i + 1; j < presets.size(); ++j) presetsOk = presetsOk && std::strcmp(p.id, presets[j].id) != 0;
    }
    CHECK(presetsOk);
    bool everyCategoryUsed = true;
    for (const char* c : categories) {
        bool used = false;
        for (const auto& p : presets) used = used || std::strcmp(c, p.category) == 0;
        everyCategoryUsed = everyCategoryUsed && used;
    }
    CHECK(everyCategoryUsed);

    // Comparaison des réglages : exacte par défaut, à une tolérance près si demandée.
    kbve::EngineParams a = kbve::presets::rogerRoger(), b = a;
    CHECK(kbve::sameParameters(a, b));
    b.pitch.shiftSemitones += 1e-12;
    CHECK(!kbve::sameParameters(a, b) && kbve::sameParameters(a, b, 1e-9));
}

// --- Fréquences d'échantillonnage et canaux des hôtes (OBS est à 48 kHz par défaut, parfois en 5.1 ou 7.1) ---

/// Les onze modules actifs à la fois (aucun n'est neutre).
kbve::EngineParams allModulesOn() {
    kbve::EngineParams e = kbve::presets::rogerRoger();
    e.saturatorEnabled = true;
    e.saturator.driveDb = 9.0;
    e.saturator.mix = 0.5;
    e.bitcrusherEnabled = true;
    e.bitcrusher.rateHz = 9000.0;
    e.bitcrusher.bits = 9.0;
    e.bitcrusher.mix = 0.5;
    e.bandFilterEnabled = true;
    e.bandFilter.lowHz = 150.0;
    e.bandFilter.highHz = 9000.0;
    e.deEsserEnabled = true;
    e.deEsser.thresholdDb = -40.0;
    e.delayEnabled = true;
    e.delay.timeMs = 180.0;
    e.delay.mix = 0.3;
    e.reverbEnabled = true;
    e.reverb.mix = 0.25;
    return e;
}

Signal renderAt(const kbve::EngineParams& params, Signal s, int block, double rate) {
    kbve::Engine engine;
    engine.setParams(params);
    const int channels = static_cast<int>(s.size()), frames = static_cast<int>(s[0].size());
    engine.prepare({rate, block, channels});
    std::vector<float*> p(s.size());
    for (int start = 0; start < frames; start += block) {
        for (std::size_t c = 0; c < s.size(); ++c) p[c] = s[c].data() + start;
        engine.process(p.data(), channels, std::min(block, frames - start));
    }
    return s;
}

double levelDb(const Signal& s) {
    double sum = 0.0;
    std::size_t n = 0;
    for (const auto& ch : s)
        for (float v : ch) {
            sum += static_cast<double>(v) * v;
            ++n;
        }
    return 10.0 * std::log10(sum / static_cast<double>(std::max<std::size_t>(n, 1)) + 1e-20);
}

void testSampleRates() {
    // Latence fixe en durée (deux périodes de 85 Hz pour l'analyse de hauteur, plus 8 échantillons du compresseur).
    for (const auto& [rate, samples] : {std::pair<double, int>{44100.0, 1049}, {48000.0, 1141}, {96000.0, 2270}}) {
        kbve::Engine engine;
        engine.prepare({rate, 1024, 2});
        CHECK(engine.latencySamples() == samples);
    }
    // À 48 kHz, les onze modules actifs : même sortie quel que soit le découpage de l'hôte.
    const Signal input = goldenSignal(48000.0, 12000);
    const Signal expected = renderAt(allModulesOn(), input, 12000, 48000.0);
    for (int block : {1, 7, 441, 480, 1024}) CHECK(identical(renderAt(allModulesOn(), input, block, 48000.0), expected));
    // À 48 kHz, la hauteur est juste : un son harmonique à 200 Hz monté de 4 demi-tons sort à 252 Hz.
    {
        kbve::EngineParams p = kbve::presets::cleanVoice();
        p.pitchEnabled = true;
        p.pitch.shiftSemitones = 4.0;
        p.pitch.formantFollow = 1.0;
        Signal tone(1, std::vector<float>(48000));
        for (std::size_t i = 0; i < tone[0].size(); ++i) {
            double v = 0.0;
            for (int k = 1; k <= 8; ++k) v += std::pow(0.7, k - 1) * std::sin(2.0 * kPi * k * 200.0 * static_cast<double>(i) / 48000.0);
            tone[0][i] = static_cast<float>(0.2 * v);
        }
        const Signal out = renderAt(p, tone, 480, 48000.0);
        double best = 0.0, bestAmp = -1.0;
        for (double f = 240.0; f <= 265.0; f += 0.05) {
            double re = 0.0, im = 0.0;
            for (int i = 24000; i < 48000; ++i) {
                const double ph = 2.0 * kPi * f * i / 48000.0;
                re += out[0][static_cast<std::size_t>(i)] * std::cos(ph);
                im += out[0][static_cast<std::size_t>(i)] * std::sin(ph);
            }
            const double a = re * re + im * im;
            if (a > bestAmp) {
                bestAmp = a;
                best = f;
            }
        }
        CHECK_NEAR(best, 200.0 * std::exp2(4.0 / 12.0), 1.5);
    }
    // Chaque preset sort au même niveau à 44,1 et à 48 kHz (les presets sont réglés à 44,1 kHz, OBS tourne à 48), à
    // 0,5 dB près. Exception : Mur-E, dont la porteuse suit la voix au multiple 1. Le modulateur multiplie alors la voix
    // par une porteuse de même fréquence, et le niveau dépend de leur phase relative : il varie de 0,7 dB selon
    // l'instant où la voix commence, à une même fréquence d'échantillonnage (mesuré, avant comme après le correctif des
    // marques de période). Sa tolérance couvre cette variation, et une aggravation se verrait quand même.
    bool sameLevels = true;
    for (const auto& p : kbve::presets::factoryPresets()) {
        const double a = levelDb(renderAt(p.make(), goldenSignal(44100.0, 66150), 441, 44100.0));
        const double b = levelDb(renderAt(p.make(), goldenSignal(48000.0, 72000), 480, 48000.0));
        const double tolerance = std::strcmp(p.id, "mur_e") == 0 ? 1.0 : 0.5;
        if (std::fabs(a - b) > tolerance) {
            sameLevels = false;
            std::fprintf(stderr, "   (niveau de %s : %.2f dB à 44,1 kHz, %.2f dB à 48 kHz)\n", p.id, a, b);
        }
    }
    CHECK(sameLevels);
}

void testPitchOnsetLevel() {
    // Formants descendus : un grain ne lit que 2 × (rapport des formants) périodes de la voix, et son niveau dépend de
    // l'endroit du cycle où tombent les marques. La première marque d'un son voisé tombe sur la crête de la voix
    // filtrée, toujours au même endroit du cycle : le niveau ne dépend plus de l'instant où la voix commence. Avant le
    // correctif, à −12 demi-tons, il variait de 13 dB selon cet instant (5 dB à −5, le réglage d'Alien).
    for (double formants : {-12.0, -5.0}) {
        double lo = 1e9, hi = -1e9;
        for (int ms = 0; ms <= 6; ++ms) {
            kbve::Pitch pitch;
            kbve::PitchParams p;
            p.formantFollow = 0.0;
            p.formantShiftSemitones = formants;
            pitch.setParams(p);
            Signal x = harmonicTone(1, static_cast<int>(1.5 * kRate), 150.0, 0.3);
            x[0].insert(x[0].begin(), static_cast<std::size_t>(kRate * ms / 1000.0), 0.0f);
            const double l = levelDb(render([&](kbve::Chain& c) { c.add(pitch); }, x, 512));
            lo = std::min(lo, l);
            hi = std::max(hi, l);
        }
        CHECK(hi - lo < 0.1);
        if (hi - lo >= 0.1) std::fprintf(stderr, "   (formants %+.0f dt : niveau de %.2f à %.2f dB selon l'instant du début)\n", formants, lo, hi);
    }
}

void testMultichannel() {
    // OBS en 5.1 ou 7.1 : un micro mono est recopié sur les canaux (en 5.1, sur tous), une source stéréo n'occupe que
    // la paire avant. Dans les deux cas, la paire avant sort exactement comme en stéréo (détection, envoi de la
    // réverbération : sur la paire avant), pour chaque preset.
    const Signal stereo = goldenSignal(kRate, 20000);
    Signal fromStereo(6, std::vector<float>(20000, 0.0f)), fromMono(6, std::vector<float>(20000));
    fromStereo[0] = stereo[0];
    fromStereo[1] = stereo[1];
    for (auto& ch : fromMono) ch = stereo[0];
    const Signal monoPair = {stereo[0], stereo[0]};
    bool same = true, finite = true;
    for (const auto& p : kbve::presets::factoryPresets()) {
        const Signal ref = renderEngine(p.make(), stereo, 441), refMono = renderEngine(p.make(), monoPair, 441);
        const Signal a = renderEngine(p.make(), fromStereo, 441), b = renderEngine(p.make(), fromMono, 441);
        const bool ok = identical(Signal{a[0], a[1]}, ref) && identical(Signal{b[0], b[1]}, refMono);
        same = same && ok;
        if (!ok) std::fprintf(stderr, "   (5.1 : paire avant différente pour %s)\n", p.id);
        for (const Signal* s : {&a, &b})
            for (const auto& ch : *s)
                for (float v : ch) finite = finite && std::isfinite(v);
    }
    CHECK(same && finite);
    // Six canaux, les onze modules actifs : même sortie quel que soit le découpage.
    const Signal six = renderEngine(allModulesOn(), fromMono, 20000);
    for (int block : {1, 441, 4096}) CHECK(identical(renderEngine(allModulesOn(), fromMono, block), six));
}

/// Rendu avec des changements de réglages en cours de route : schedule[k] = (échantillon, réglages), dans l'ordre ; les
/// positions doivent tomber sur des limites de bloc.
Signal renderSchedule(const std::vector<std::pair<int, kbve::EngineParams>>& schedule, Signal s, int block, double rate = kRate) {
    kbve::Engine engine;
    engine.setParams(schedule.front().second);
    engine.prepare({rate, block, static_cast<int>(s.size())});
    std::size_t next = 1;
    std::vector<float*> p(s.size());
    const int frames = static_cast<int>(s[0].size());
    for (int start = 0; start < frames; start += block) {
        while (next < schedule.size() && schedule[next].first <= start) engine.setParams(schedule[next++].second);
        for (std::size_t c = 0; c < s.size(); ++c) p[c] = s[c].data() + start;
        engine.process(p.data(), static_cast<int>(s.size()), std::min(block, frames - start));
    }
    return s;
}

/// Plus grand saut d'un échantillon au suivant sur [from, to), tous canaux.
double largestStep(const Signal& s, int from, int to) {
    double largest = 0.0;
    for (const auto& ch : s)
        for (int i = std::max(1, from); i < to; ++i)
            largest = std::max(largest, std::fabs(static_cast<double>(ch[static_cast<std::size_t>(i)]) - ch[static_cast<std::size_t>(i - 1)]));
    return largest;
}

void testRestingModules() {
    // Un module coupé, une fois son dosage posé à zéro, ne calcule plus ; rallumé, il repart de son état de départ sous
    // la montée du dosage. Tout se décide échantillon par échantillon : même sortie quel que soit le découpage, avec des
    // modules coupés puis rallumés en pleine voix.
    kbve::EngineParams off = allModulesOn();
    for (const kbve::ModuleInfo& m : kbve::kModules) off.*(m.enabled) = false;
    const int frames = 12 * 4096;
    const Signal input = goldenSignal(kRate, frames);
    const std::vector<std::pair<int, kbve::EngineParams>> schedule = {
        {0, allModulesOn()}, {2 * 4096, off}, {6 * 4096, allModulesOn()}, {7 * 4096, off}, {8 * 4096, kbve::presets::demon()},
        {10 * 4096, kbve::presets::cathedrale()}};
    const Signal expected = renderSchedule(schedule, input, 4096);
    for (int block : {1, 64, 512, 1024}) {
        const Signal out = renderSchedule(schedule, input, block);
        CHECK(identical(out, expected));
        if (!identical(out, expected)) std::fprintf(stderr, "   (modules coupés puis rallumés, blocs de %d)\n", block);
    }
    bool finite = true;
    for (const auto& ch : expected)
        for (float v : ch) finite = finite && std::isfinite(v);
    CHECK(finite);

    // Rallumés en pleine voix (après une demi-seconde coupés, donc au repos) : pas de clic. Le plus grand saut d'un
    // échantillon au suivant, dans les 100 ms qui suivent, ne dépasse pas celui du même réglage en continu.
    const int wake = 4 * 4096;  // en pleine syllabe
    const Signal steady = renderSchedule({{0, allModulesOn()}}, input, 512);
    const Signal woken = renderSchedule({{0, off}, {wake, allModulesOn()}}, input, 512);
    const int window = static_cast<int>(0.1 * kRate);
    CHECK(largestStep(woken, wake, wake + window) <= 1.05 * largestStep(steady, 0, frames));
    for (const kbve::ModuleInfo& m : kbve::kModules) {  // un module à la fois, les autres allumés
        kbve::EngineParams without = allModulesOn();
        without.*(m.enabled) = false;
        const Signal one = renderSchedule({{0, without}, {wake, allModulesOn()}}, input, 512);
        const bool smooth = largestStep(one, wake, wake + window) <= 1.05 * largestStep(steady, 0, frames);
        CHECK(smooth);
        if (!smooth) std::fprintf(stderr, "   (clic au réveil : %s)\n", m.id);
    }
    // Hauteur rallumée sur une voyelle tenue : la synthèse repart sur l'analyse qui n'a jamais cessé, et transpose
    // aussitôt comme si elle n'avait jamais été coupée (une octave au-dessus de 150 Hz).
    kbve::EngineParams octave;
    for (const kbve::ModuleInfo& m : kbve::kModules) octave.*(m.enabled) = false;
    octave.pitchEnabled = true;
    octave.pitch.shiftSemitones = 12.0;
    kbve::EngineParams pitchOff = octave;
    pitchOff.pitchEnabled = false;
    const Signal vowel = harmonicTone(1, static_cast<int>(1.5 * kRate), 150.0, 0.3);
    const int at = static_cast<int>(0.5 * kRate) / 512 * 512;
    const Signal resumed = renderSchedule({{0, pitchOff}, {at, octave}}, vowel, 512);
    const Signal always = renderSchedule({{0, octave}}, vowel, 512);
    const int from = at + static_cast<int>(0.15 * kRate), span = static_cast<int>(0.2 * kRate);
    CHECK_NEAR(dominantFrequency(resumed[0], from, span, 200.0, 400.0), 300.0, 2.0);
    CHECK_NEAR(dominantFrequency(resumed[0], from, span, 200.0, 400.0), dominantFrequency(always[0], from, span, 200.0, 400.0), 0.5);

    // Coupés depuis le début, les modules ne changent rien : chaque preset d'usine sonne comme avant (empreintes), et un
    // module coupé puis posé laisse la voix telle quelle, au bit près (résonateur : voix entière, résonance nulle).
    kbve::Resonator resonator;
    kbve::ResonatorParams r;
    r.dry = 1.0;
    r.wet = 0.0;
    resonator.setParams(r);
    resonator.prepare({kRate, 512, 2});
    Signal through = input;
    std::vector<float*> ptr = {through[0].data(), through[1].data()};
    resonator.process(ptr.data(), 2, 512);
    bool same = true;
    for (std::size_t c = 0; c < 2; ++c) same = same && std::memcmp(through[c].data(), input[c].data(), 512 * sizeof(float)) == 0;
    CHECK(same);
}

/// Rendu d'un module seul, ses réglages passant de `a` à `b` à l'échantillon `at` (une limite de bloc ; -1 : jamais).
template <typename M, typename P>
Signal renderSwitch(const P& a, const P& b, int at, Signal s, int block) {
    M module;
    module.setParams(a);
    module.prepare({kRate, block, static_cast<int>(s.size())});
    std::vector<float*> p(s.size());
    const int frames = static_cast<int>(s[0].size());
    for (int start = 0; start < frames; start += block) {
        if (start == at) module.setParams(b);
        for (std::size_t c = 0; c < s.size(); ++c) p[c] = s[c].data() + start;
        module.process(p.data(), static_cast<int>(s.size()), std::min(block, frames - start));
    }
    return s;
}

/// Plus forte courbure (différence seconde) sur [from, to), tous canaux : un clic y fait un pic.
double largestCurvature(const Signal& s, int from, int to) {
    double largest = 0.0;
    for (const auto& ch : s)
        for (int i = std::max(2, from); i < to; ++i) {
            const auto k = static_cast<std::size_t>(i);
            largest = std::max(largest, std::fabs(static_cast<double>(ch[k]) - 2.0 * ch[k - 1] + ch[k - 2]));
        }
    return largest;
}

/// Sinusoïde qui s'installe en douceur (montée en cosinus de 50 ms) : pas d'attaque franche dans les rendus.
Signal softSine(int channels, int frames, double freq, double amplitude) {
    Signal s = sine(channels, frames, freq, amplitude);
    const int ramp = static_cast<int>(0.05 * kRate);
    for (auto& ch : s)
        for (int i = 0; i < std::min(ramp, frames); ++i)
            ch[static_cast<std::size_t>(i)] *= static_cast<float>(0.5 - 0.5 * std::cos(kPi * i / ramp));
    return s;
}

/// Une bascule de réglage, dans les deux sens, en pleine voix : le rendu ne dépend pas du découpage, et la courbure
/// du signal dans les `window` échantillons qui suivent ne dépasse pas celle des deux réglages tenus sur la même durée.
template <typename M, typename P>
void checkSwitch(const char* what, const P& a, const P& b, const Signal& input, int window) {
    const int at = 2 * 4096;  // limite de bloc pour tous les découpages essayés
    const double steady = std::max(largestCurvature(renderSwitch<M>(a, a, -1, input, 512), at, at + window),
                                   largestCurvature(renderSwitch<M>(b, b, -1, input, 512), at, at + window));
    for (const auto& [from, to] : {std::pair<P, P>{a, b}, std::pair<P, P>{b, a}}) {
        const Signal switched = renderSwitch<M>(from, to, at, input, 4096);
        for (int block : {1, 64, 512}) CHECK(identical(renderSwitch<M>(from, to, at, input, block), switched));
        const double during = largestCurvature(switched, at, at + window);
        const bool smooth = during <= 1.1 * steady;
        CHECK(smooth);
        if (!smooth) std::fprintf(stderr, "   (clic à la bascule : %s, courbure %.4f, réglages tenus %.4f)\n", what, during, steady);
    }
}

void testSwitchesWithoutClick() {
    // Les bascules qui changent la structure du calcul passent d'un son à l'autre en fondu, sans clic : filtre de
    // bande raide ou non, écho ping-pong ou non, fréquence du de-esser (lissée). Réglages tenus : son inchangé (voir
    // les empreintes des presets).
    const int frames = 2 * 4096 + static_cast<int>(0.6 * kRate);
    kbve::BandFilterParams gentle;
    gentle.steep = false;
    kbve::BandFilterParams steep;
    steep.steep = true;
    checkSwitch<kbve::BandFilter>("filtre de bande raide", gentle, steep, softSine(2, frames, 1000.0, 0.3),
                                  static_cast<int>(0.1 * kRate));

    kbve::DelayParams stereo;
    stereo.timeMs = 100.0;
    stereo.feedback = 0.5;
    stereo.mix = 0.5;
    kbve::DelayParams pingPong = stereo;
    pingPong.pingPong = true;
    checkSwitch<kbve::Delay>("écho ping-pong", stereo, pingPong, softSine(2, frames, 220.0, 0.3),
                             static_cast<int>(0.5 * kRate));  // plusieurs répétitions après la bascule

    kbve::DeEsserParams low;
    low.frequencyHz = 2000.0;
    low.thresholdDb = -50.0;
    low.rangeDb = 12.0;  // réduction pleine dans les deux réglages : les étagères agissent sur la voix
    kbve::DeEsserParams high = low;
    high.frequencyHz = 6000.0;
    checkSwitch<kbve::DeEsser>("fréquence du de-esser", low, high, softSine(2, frames, 2500.0, 0.3),
                               static_cast<int>(0.1 * kRate));
}

void testModuleFormulas() {
    // Formules des modules, publiques pour les vues (qui les appellent au lieu de les recopier) : elles décrivent ce
    // que le module fait vraiment.
    const auto near = [](double a, double b, double tolerance) { return std::fabs(a - b) <= tolerance; };

    // Saturation : la courbe. Repères, puis le module sur une sinusoïde : même niveau que la courbe appliquée.
    kbve::SaturatorParams sat;
    sat.driveDb = 0.0;
    sat.asymmetry = 0.0;
    sat.outputDb = 0.0;
    sat.mix = 1.0;
    CHECK(near(kbve::Saturator::transfer(sat, 0.5), std::tanh(0.5), 1e-12));
    sat.asymmetry = 1.0;
    CHECK(kbve::Saturator::transfer(sat, 0.0) == 0.0);  // centrée : le silence reste un silence
    sat.mix = 0.0;
    CHECK(kbve::Saturator::transfer(sat, 0.3) == 0.3);
    CHECK(near(kbve::Saturator::driveGain(20.0), 10.0, 1e-12) && kbve::Saturator::driveGain(99.0) == kbve::Saturator::driveGain(36.0));
    sat.driveDb = 12.0;
    sat.asymmetry = 0.0;
    sat.mix = 1.0;
    {
        const int frames = 8192;
        const Signal in = sine(1, frames, 1000.0, 0.5);
        const Signal out = renderSwitch<kbve::Saturator>(sat, sat, -1, in, 512);
        double curve = 0.0, module = 0.0;
        for (int i = frames / 2; i < frames; ++i) {
            const double y = kbve::Saturator::transfer(sat, in[0][static_cast<std::size_t>(i)]);
            curve += y * y;
            module += static_cast<double>(out[0][static_cast<std::size_t>(i)]) * out[0][static_cast<std::size_t>(i)];
        }
        CHECK(near(10.0 * std::log10(module / curve), 0.0, 0.2));
    }

    // Modulateur en anneau : la porteuse, sinus pur, redressé ou décalé.
    CHECK(near(kbve::RingModulator::carrier(0.25, 0.0, 0.0), 1.0, 1e-12));
    CHECK(near(kbve::RingModulator::carrier(0.75, 0.0, 0.0), -1.0, 1e-12));
    CHECK(near(kbve::RingModulator::carrier(0.75, 0.0, 1.0), 1.0, 1e-12));   // redressé : toujours positif
    CHECK(near(kbve::RingModulator::carrier(0.25, 0.0, -1.0), -1.0, 1e-12)); // inversé : toujours négatif
    CHECK(near(kbve::RingModulator::carrier(0.0, 0.5, 0.0), 0.5, 1e-12));    // biais : décalage

    // Bitcrusher : sans maintien (cadence au moins égale à celle du son), chaque sortie tombe sur un niveau.
    CHECK(kbve::Bitcrusher::quantizationStep(1.0) == 1.0 && kbve::Bitcrusher::levelCount(3.0) == 8.0);
    {
        kbve::BitcrusherParams crush;
        crush.rateHz = 2.0 * kRate;
        crush.bits = 3.0;
        const double step = kbve::Bitcrusher::quantizationStep(crush.bits);
        const Signal out = renderSwitch<kbve::Bitcrusher>(crush, crush, -1, sine(1, 2048, 440.0, 0.8), 512);
        bool onLevels = true;
        for (std::size_t i = 1; i < out[0].size(); ++i) {
            const double k = out[0][i] / step;
            onLevels = onLevels && near(k, std::round(k), 1e-6);
        }
        CHECK(onLevels);
    }

    // Résonateur : une impulsion sonne aussi longtemps que la formule le dit (jusqu'à -60 dB), à un tour de boucle
    // près ; en harmoniques impaires, la boucle est deux fois plus courte. 441 Hz : une boucle d'un nombre entier
    // d'échantillons (100 ou 50), que l'interpolation du retard n'adoucit pas d'un tour à l'autre.
    for (bool odd : {false, true}) {
        kbve::ResonatorParams res;
        res.frequencyHz = 441.0;
        res.oddHarmonics = odd;
        res.feedback = 0.9;
        res.dry = 0.0;
        res.wet = 1.0;
        const double ring = kbve::Resonator::ringSeconds(res);
        const double loop = kbve::Resonator::loopSamples(res.frequencyHz, odd, 1.0);
        CHECK(near(loop * kRate, odd ? 50.0 : 100.0, 1e-9));
        Signal impulse(1, std::vector<float>(static_cast<std::size_t>(kRate), 0.0f));
        impulse[0][0] = 1.0f;
        const Signal out = renderSwitch<kbve::Resonator>(res, res, -1, impulse, 512);
        double peak = 0.0;
        for (float v : out[0]) peak = std::max(peak, static_cast<double>(std::fabs(v)));
        std::size_t last = 0;
        for (std::size_t i = 0; i < out[0].size(); ++i)
            if (std::fabs(out[0][i]) >= 1e-3 * peak) last = i;
        const bool rings = near(static_cast<double>(last) / kRate, ring, 1.5 * loop);
        CHECK(rings);
        if (!rings) std::fprintf(stderr, "   (résonance : %.4f s mesurées, %.4f s par la formule)\n", static_cast<double>(last) / kRate, ring);
    }
    kbve::ResonatorParams silent;
    silent.feedback = 0.0;
    CHECK(kbve::Resonator::ringSeconds(silent) == 0.0);

    // Écho : la première répétition arrive après le temps de la formule (ramené à 20..2000 ms).
    kbve::DelayParams echo;
    echo.timeMs = 5.0;
    CHECK(near(kbve::Delay::periodSeconds(echo), 0.02, 1e-15));
    echo.timeMs = 9000.0;
    CHECK(near(kbve::Delay::periodSeconds(echo), 2.0, 1e-15));
    echo.timeMs = 100.0;
    echo.feedback = 0.0;
    echo.mix = 1.0;
    {
        Signal impulse(1, std::vector<float>(static_cast<std::size_t>(0.2 * kRate), 0.0f));
        impulse[0][0] = 1.0f;
        const Signal out = renderSwitch<kbve::Delay>(echo, echo, -1, impulse, 512);
        const auto first = std::max_element(out[0].begin() + 1, out[0].end()) - out[0].begin();
        CHECK(first == std::lround(kbve::Delay::periodSeconds(echo) * kRate));
    }
}

struct Golden {
    const char* id;
    int rate;
    std::uint64_t hash;
};

const Golden kGolden[] = {
#include "golden_presets.inc"
    {nullptr, 0, 0},  // fin de table
};

void testGoldenPresets(bool print) {
    // Le son de chaque preset d'usine, à 44,1 et 48 kHz, est celui de la version qui a généré les empreintes. Avec
    // « kbve_tests --print-golden », le programme écrit les empreintes du code actuel (à ne faire qu'en connaissance de
    // cause : un changement de son voulu). Elles dépendent de la bibliothèque mathématique : vérifiées avec MSVC x64.
    if (print) {
        for (const auto& p : kbve::presets::factoryPresets())
            for (int rate : {44100, 48000})
                std::printf("    {\"%s\", %d, 0x%016llxull},\n", p.id, rate,
                            static_cast<unsigned long long>(presetFingerprint(p, rate)));
        return;
    }
    // Ailleurs, seule la table est vérifiée : une empreinte par preset et par fréquence.
    std::size_t checked = 0;
    for (const auto& p : kbve::presets::factoryPresets())
        for (int rate : {44100, 48000})
            for (const Golden& g : kGolden)
                if (g.id != nullptr && std::strcmp(g.id, p.id) == 0 && g.rate == rate) {
                    ++checked;
#if defined(_MSC_VER) && defined(_M_X64)
                    const std::uint64_t h = presetFingerprint(p, rate);
                    CHECK(h == g.hash);
                    if (h != g.hash) std::fprintf(stderr, "   (son changé : %s à %d Hz)\n", p.id, rate);
#endif
                }
    CHECK(checked == 2 * kbve::presets::factoryPresets().size());
}

}  // namespace

int main(int argc, char** argv) {
    const bool printGolden = argc > 1 && std::strcmp(argv[1], "--print-golden") == 0;
    testBlockSizeIndependence();
    testResetReproducible();
    testSilenceAndExtremes();
    testLatency();
    testPitchDetector();
    testPitchCorrector();
    testPitchShift();
    testFilterImpulse();
    testCompressorCurve();
    testResonatorImpulse();
    testRingModulatorSpectrum();
    testEngineAndPresets();
    testNewModules();
    testParameters();
    testEngineAllModules();
    testDelay();
    testReverb();
    testMaster();
    testCompressorClassic();
    testDeEsser();
    testCleanSpeech();
    testVoiceFamily();
    testLoadTelemetry();
    testLevelsPerSide();
    testPresetFile();
    testRobustness();
    testContinuity();
    testRegistry();
    testParameterNumbers();
    testParameterValues();
    testHostLogic();
    testLocaleFiles();
    testPresetLibrary();
    testPreferences();
    testSampleRates();
    testPitchOnsetLevel();
    testMultichannel();
    testRestingModules();
    testSwitchesWithoutClick();
    testModuleFormulas();
    testGoldenPresets(printGolden);
    if (g_failures == 0) std::printf("Tous les tests passent (%d vérifications).\n", g_checks);
    else std::fprintf(stderr, "%d échec(s) sur %d vérifications.\n", g_failures, g_checks);
    return g_failures == 0 ? 0 : 1;
}
