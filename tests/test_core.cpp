// Tests du cœur DSP KlubBot.
// - Règles communes : sortie indépendante du découpage en blocs, remise à zéro reproductible,
//   silence en entrée = silence en sortie, aucune valeur non finie même sur une entrée extrême.
// - Valeurs de référence du preset KlubBot Original : réponse impulsionnelle du filtre et du
//   résonateur, gains du compresseur, composition spectrale du modulateur en anneau. Ce sont des
//   tests de non-régression du son.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <tuple>
#include <vector>

#include "klubbot/BandFilter.h"
#include "klubbot/Bitcrusher.h"
#include "klubbot/Chain.h"
#include "klubbot/Compressor.h"
#include "klubbot/Engine.h"
#include "klubbot/Saturator.h"
#include "klubbot/Filter.h"
#include "klubbot/Pitch.h"
#include "klubbot/PitchCorrector.h"
#include "klubbot/Parameters.h"
#include "klubbot/Presets.h"
#include "klubbot/Resonator.h"
#include "klubbot/RingModulator.h"
#include "klubbot/util/PitchDetector.h"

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
Signal render(const std::function<void(klubbot::Chain&)>& build, Signal s, int block) {
    klubbot::Chain chain;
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
    klubbot::Filter filter;
    klubbot::Compressor compressor;
    klubbot::Pitch pitch;
    klubbot::RingModulator ringModulator;
    klubbot::Resonator resonator;
    KlubBotModules() {
        filter.setParams(klubbot::presets::klubbot_original::filter());
        compressor.setParams(klubbot::presets::klubbot_original::compressor());
        pitch.setParams(klubbot::presets::klubbot_original::pitch());
        ringModulator.setParams(klubbot::presets::klubbot_original::ringModulator());
        resonator.setParams(klubbot::presets::klubbot_original::resonator());
    }
    void addTo(klubbot::Chain& c) {  // ordre du preset KlubBot Original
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
    const Signal expected = render([&](klubbot::Chain& c) { ref.addTo(c); }, input, 20000);
    for (int block : {1, 7, 64, 441, 480, 512, 1024, 4096}) {
        KlubBotModules m;
        const Signal out = render([&](klubbot::Chain& c) { m.addTo(c); }, input, block);
        CHECK(identical(out, expected));
        if (!identical(out, expected)) std::fprintf(stderr, "   (blocs de %d)\n", block);
    }
}

void testResetReproducible() {
    KlubBotModules m;
    klubbot::Chain chain;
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
    const Signal outSilence = render([&](klubbot::Chain& c) { m.addTo(c); }, silence, 512);
    bool allZero = true;
    for (const auto& ch : outSilence)
        for (float v : ch) allZero = allZero && v == 0.0f;
    CHECK(allZero);

    KlubBotModules m2;
    Signal loud(2, std::vector<float>(20000));
    for (std::size_t i = 0; i < loud[0].size(); ++i) loud[0][i] = loud[1][i] = (i % 2 ? 1.0e6f : -1.0e6f);
    const Signal outLoud = render([&](klubbot::Chain& c) { m2.addTo(c); }, loud, 512);
    bool finite = true;
    for (const auto& ch : outLoud)
        for (float v : ch) finite = finite && std::isfinite(v);
    CHECK(finite);
}

void testLatency() {
    KlubBotModules m;
    klubbot::Chain chain;
    m.addTo(chain);
    chain.prepare({kRate, 512, 2});
    CHECK(m.pitch.latencySamples() == 1041);  // deux périodes à 85 Hz (44,1 kHz), sous les 24,4 ms visés
    CHECK(chain.latencySamples() == klubbot::Compressor::kBlock + m.pitch.latencySamples());
}

void testPitchDetector() {
    // Sons harmoniques tenus : hauteur retrouvée à 3 cents près ; bruit et silence : non voisés.
    for (double f0 : {95.0, 150.0, 220.0, 330.0, 500.0}) {
        klubbot::PitchDetector detector;
        detector.prepare(kRate, klubbot::Pitch::kMinHz, klubbot::Pitch::kMaxHz, klubbot::Pitch::kHop);
        const Signal tone = harmonicTone(1, static_cast<int>(kRate), f0, 0.3);
        std::vector<double> cents;
        for (int i = 0; i < static_cast<int>(kRate); ++i) {
            klubbot::PitchDetector::Estimate e;
            if (detector.push(tone[0][static_cast<std::size_t>(i)], i, e) && e.voiced)
                cents.push_back(1200.0 * std::log2(kRate / e.periodSamples / f0));
        }
        CHECK(cents.size() > 300);
        std::sort(cents.begin(), cents.end());
        const double median = cents.empty() ? 1e9 : cents[cents.size() / 2];
        CHECK_NEAR(median, 0.0, 3.0);
    }
    klubbot::PitchDetector detector;
    detector.prepare(kRate, klubbot::Pitch::kMinHz, klubbot::Pitch::kMaxHz, klubbot::Pitch::kHop);
    std::uint32_t state = 7;
    int estimates = 0, voiced = 0;
    for (int i = 0; i < static_cast<int>(kRate); ++i) {
        state = state * 1664525u + 1013904223u;
        klubbot::PitchDetector::Estimate e;
        if (detector.push(0.2f * (static_cast<float>(state >> 8) / 16777216.0f - 0.5f), i, e)) {
            ++estimates;
            voiced += e.voiced ? 1 : 0;
        }
    }
    CHECK(voiced < estimates / 5);
}

void testPitchCorrector() {
    // Règle KlubBot autour de ré3 (MIDI 50) : libre à moins de 0,25 demi-ton, collée au-delà.
    const auto settle = [](klubbot::PitchCorrector& c, double midi) {
        double offset = 0.0;
        for (int k = 0; k < 2000; ++k) offset = c.update(true, midi);
        return offset;
    };
    klubbot::PitchCorrector corrector;
    corrector.prepare(kRate / klubbot::Pitch::kHop);
    corrector.setParams(klubbot::presets::klubbot_original::pitch().correction);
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
    klubbot::CorrectionParams expressive;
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
    klubbot::CorrectionParams syllables;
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
    klubbot::CorrectionParams onlyD;
    onlyD.allowedNotes = 1u << 2;  // ré
    onlyD.snapMinSemitones = 0.0;
    onlyD.snapMaxSemitones = 6.0;
    onlyD.smoothingMs = 0.0;
    corrector.setParams(onlyD);
    corrector.reset();
    CHECK_NEAR(corrector.update(true, 51.0), -1.0, 1e-9);  // ré 3 (50)
    klubbot::CorrectionParams onlyE = onlyD;
    onlyE.allowedNotes = 1u << 4;  // mi
    corrector.setParams(onlyE);
    CHECK_NEAR(corrector.update(true, 51.0), 1.0, 1e-9);  // mi 3 (52), sans attendre la syllabe suivante
}

void testPitchShift() {
    // Transposition seule de +4,44 demi-tons sur un son harmonique à 220 Hz : fondamentale à 284,3 Hz.
    for (double formantFollow : {1.0, 0.0}) {
        klubbot::Pitch pitch;
        klubbot::PitchParams p;
        p.shiftSemitones = 4.44;
        p.formantFollow = formantFollow;
        pitch.setParams(p);
        const Signal y = render([&](klubbot::Chain& c) { c.add(pitch); },
                                harmonicTone(1, 2 * static_cast<int>(kRate), 220.0, 0.3), 512);
        const double expected = 220.0 * std::exp2(4.44 / 12.0);
        CHECK_NEAR(dominantFrequency(y[0], static_cast<int>(kRate) / 2, static_cast<int>(kRate), expected - 4.0, expected + 4.0),
                   expected, 0.3);
    }
    // Descente de 7 et 17 demi-tons : plus rien de la fondamentale d'origine (220 Hz, qui ne tombe sur aucune
    // harmonique de la nouvelle), signe que tous les grains voisés sont bien transposés.
    for (double shift : {-7.0, -17.0}) {
        klubbot::Pitch pitch;
        klubbot::PitchParams p;
        p.shiftSemitones = shift;
        p.formantFollow = 0.5;
        pitch.setParams(p);
        const Signal y = render([&](klubbot::Chain& c) { c.add(pitch); },
                                harmonicTone(1, 2 * static_cast<int>(kRate), 220.0, 0.3), 512);
        const double expected = 220.0 * std::exp2(shift / 12.0);
        const int start = static_cast<int>(kRate) / 2, length = static_cast<int>(kRate);
        const double leak = 20.0 * std::log10(amplitudeAt(y[0], 220.0, start, length) / amplitudeAt(y[0], expected, start, length));
        CHECK(leak < -30.0);
    }
}

void testFilterImpulse() {
    // Réponse de référence du coupe-bas KlubBot à 44,1 kHz : 0,66060 / -0,02134 / -0,02097.
    klubbot::Filter filter;
    filter.setParams(klubbot::presets::klubbot_original::filter());
    Signal impulse(1, std::vector<float>(64, 0.0f));
    impulse[0][0] = 1.0f;
    const Signal h = render([&](klubbot::Chain& c) { c.add(filter); }, impulse, 512);
    CHECK_NEAR(h[0][0], 0.66060, 3e-4);
    CHECK_NEAR(h[0][1], -0.02134, 3e-4);
    CHECK_NEAR(h[0][2], -0.02097, 3e-4);
}

void testCompressorCurve() {
    // Sinus de 1 kHz : à -40 dBFS de crête, gain de référence +7,22 dB ; à -20 dBFS, -1,36 dB.
    for (const auto& [level, expected] : {std::pair<double, double>{-40.0, 7.22}, {-20.0, -1.36}}) {
        klubbot::Compressor compressor;
        compressor.setParams(klubbot::presets::klubbot_original::compressor());
        const double amplitude = std::pow(10.0, level / 20.0);
        const Signal y = render([&](klubbot::Chain& c) { c.add(compressor); },
                                sine(1, 2 * static_cast<int>(kRate), 1000.0, amplitude), 512);
        const double gainDb = 20.0 * std::log10(amplitudeAt(y[0], 1000.0, static_cast<int>(kRate), static_cast<int>(kRate)) / amplitude);
        CHECK_NEAR(gainDb, expected, 0.4);
    }
}

void testResonatorImpulse() {
    // Réponse impulsionnelle de référence (preset KlubBot Original, 44,1 kHz) : 0,3074 au départ, rien
    // avant le premier écho, puis -0,0556 / +0,5467 / +0,3076 / -0,0348 autour de 184,38 échantillons.
    klubbot::Resonator resonator;
    resonator.setParams(klubbot::presets::klubbot_original::resonator());
    Signal impulse(1, std::vector<float>(1000, 0.0f));
    impulse[0][0] = 1.0f;
    const Signal h = render([&](klubbot::Chain& c) { c.add(resonator); }, impulse, 512);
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
    klubbot::RingModulator ringModulator;
    ringModulator.setParams(klubbot::presets::klubbot_original::ringModulator());
    const Signal y = render([&](klubbot::Chain& c) { c.add(ringModulator); },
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
    const Signal expected = render([&](klubbot::Chain& c) { m.addTo(c); }, input, 512);
    klubbot::Engine engine;
    engine.setParams(klubbot::presets::klubbotOriginal());
    engine.prepare({kRate, 512, 2});
    Signal out = input;
    std::vector<float*> p = {out[0].data(), out[1].data()};
    for (int start = 0; start < 20000; start += 512) {
        float* blockPtrs[2] = {p[0] + start, p[1] + start};
        engine.process(blockPtrs, 2, std::min(512, 20000 - start));
    }
    CHECK(identical(out, expected));
    CHECK(engine.latencySamples() == klubbot::Compressor::kBlock + m.pitch.latencySamples());

    // Chaque preset d'usine : silence en entrée = silence en sortie, rien de non fini sur un signal fort.
    for (const auto& preset : klubbot::presets::factoryPresets()) {
        klubbot::Engine e;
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
Signal renderEngine(const klubbot::EngineParams& params, Signal s, int block) {
    klubbot::Engine engine;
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
        klubbot::Bitcrusher crusher;
        klubbot::BitcrusherParams p;
        p.bits = 3.0;
        p.rateHz = kRate;
        crusher.setParams(p);
        const Signal y = render([&](klubbot::Chain& c) { c.add(crusher); }, sine(1, 4000, 440.0, 0.7), 512);
        bool quantized = true;
        for (float v : y[0]) quantized = quantized && std::fabs(v / 0.25f - std::round(v / 0.25f)) < 1e-5f;
        CHECK(quantized);
        klubbot::Bitcrusher held;
        p.bits = 24.0;
        p.rateHz = 8000.0;
        held.setParams(p);
        const Signal z = render([&](klubbot::Chain& c) { c.add(held); }, testSignal(1, 4000), 512);
        int changes = 0;
        for (std::size_t i = 1; i < z[0].size(); ++i) changes += z[0][i] != z[0][i - 1] ? 1 : 0;
        CHECK(changes <= static_cast<int>(4000 * 8000.0 / kRate) + 2);
    }
    // Saturation : transparente à faible niveau sans gain d'entrée, bornée à fort niveau.
    {
        klubbot::Saturator light;
        klubbot::SaturatorParams p;
        p.driveDb = 0.0;
        light.setParams(p);
        const Signal y = render([&](klubbot::Chain& c) { c.add(light); }, sine(1, static_cast<int>(kRate), 1000.0, 0.01), 512);
        CHECK_NEAR(amplitudeAt(y[0], 1000.0, static_cast<int>(kRate) / 2, static_cast<int>(kRate) / 2) / 0.01, 1.0, 0.01);
        klubbot::Saturator hard;
        p.driveDb = 36.0;
        p.asymmetry = 0.5;
        hard.setParams(p);
        const Signal z = render([&](klubbot::Chain& c) { c.add(hard); }, sine(1, static_cast<int>(kRate), 200.0, 0.9), 512);
        float peak = 0.0f;
        for (float v : z[0]) peak = std::max(peak, std::fabs(v));
        CHECK(peak <= 1.5f);  // bornée : la courbe décalée peut atteindre 1 + tanh(0,25) avant le recentrage
    }
    // Filtre de bande 300–3400 Hz à 24 dB par octave : 30 dB ou plus d'atténuation à 100 Hz et à 10 kHz,
    // à peine 1 dB au milieu de la bande.
    for (const auto& [freq, lo, hi] : {std::tuple<double, double, double>{100.0, -200.0, -30.0}, {1000.0, -1.0, 1.0}, {10000.0, -200.0, -30.0}}) {
        klubbot::BandFilter band;
        band.setParams(klubbot::BandFilterParams{});
        const Signal y = render([&](klubbot::Chain& c) { c.add(band); }, sine(1, static_cast<int>(kRate), freq, 0.5), 512);
        const double gainDb = 20.0 * std::log10(amplitudeAt(y[0], freq, static_cast<int>(kRate) / 2, static_cast<int>(kRate) / 2) / 0.5);
        CHECK(gainDb >= lo && gainDb <= hi);
        if (!(gainDb >= lo && gainDb <= hi)) std::fprintf(stderr, "   (filtre de bande à %.0f Hz : %.2f dB)\n", freq, gainDb);
    }
    // Brillance +9 dB au-dessus de 3 kHz (bande ouverte 20 Hz–20 kHz) : rien à 200 Hz, +4,5 dB à 3 kHz, +9 dB à 12 kHz.
    for (const auto& [freq, expected] : {std::pair<double, double>{200.0, 0.0}, {3000.0, 4.5}, {12000.0, 9.0}}) {
        klubbot::BandFilterParams p;
        p.lowHz = 20.0;
        p.highHz = 20000.0;
        p.steep = false;
        p.shelfHz = 3000.0;
        p.shelfDb = 9.0;
        klubbot::BandFilter band;
        band.setParams(p);
        const Signal y = render([&](klubbot::Chain& c) { c.add(band); }, sine(1, static_cast<int>(kRate), freq, 0.1), 512);
        CHECK_NEAR(20.0 * std::log10(amplitudeAt(y[0], freq, static_cast<int>(kRate) / 2, static_cast<int>(kRate) / 2) / 0.1), expected, 0.6);
    }
}

void testParameters() {
    // Table des réglages : identifiants uniques, et chaque réglage relu tel qu'écrit à ses deux bornes.
    const auto& table = klubbot::parameters();
    for (std::size_t i = 0; i < table.size(); ++i) {
        for (std::size_t j = i + 1; j < table.size(); ++j) CHECK(std::strcmp(table[i].id, table[j].id) != 0);
        CHECK(klubbot::findParameter(table[i].id) == &table[i]);
        for (double v : {table[i].min, table[i].max}) {
            klubbot::EngineParams e;
            klubbot::setParameter(e, table[i], v);
            CHECK_NEAR(table[i].get(e), v, 1e-9);
        }
    }
    CHECK(klubbot::findParameter("inconnu") == nullptr);
}

void testEngineAllModules() {
    // Tous les modules actifs, porteuse suiveuse comprise : résultat indépendant du découpage, au bit près.
    const klubbot::EngineParams params = klubbot::presets::rogerRoger();
    const Signal input = testSignal(2, 20000);
    const Signal expected = renderEngine(params, input, 20000);
    for (int block : {1, 7, 441, 4096}) {
        const Signal out = renderEngine(params, input, block);
        CHECK(identical(out, expected));
        if (!identical(out, expected)) std::fprintf(stderr, "   (moteur complet, blocs de %d)\n", block);
    }
}

}  // namespace

int main() {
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
    if (g_failures == 0) std::printf("Tous les tests passent (%d vérifications).\n", g_checks);
    else std::fprintf(stderr, "%d échec(s) sur %d vérifications.\n", g_failures, g_checks);
    return g_failures == 0 ? 0 : 1;
}
