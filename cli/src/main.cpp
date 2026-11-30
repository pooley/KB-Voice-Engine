// kbve-render : traite un fichier WAV avec le moteur KB Voice Engine, comme le ferait un hôte temps réel
// (blocs successifs de taille fixe). Sert aux tests et aux écoutes comparatives.
//
// Usage : kbve-render <entrée.wav> <sortie.wav> [options]
//   --preset=klubbot_original     preset d'usine (--preset=liste pour les voir)
//   --modules=pitch,compressor    chaîne partielle, dans l'ordre donné, chaque module réglé par le preset (un
//                                 module listé est actif : ses réglages « .enabled » ne comptent pas) ; sans cette
//                                 option : moteur complet. Modules : pitch, compressor, filter, ringmod,
//                                 resonator, saturator, bitcrusher, band (ou bandfilter), deesser, delay, reverb
//   --block=512                   taille des blocs passés au moteur (le résultat n'en dépend pas)
//   --pitch-shift=4.44            transposition, en demi-tons
//   --formant-follow=1            0..1 : les formants suivent la hauteur (1) ou restent en place (0)
//   --no-correction               transposition seule, sans correction de hauteur
//   --correction-smoothing=50     lissage de la correction, en ms
//   --ringmod-phase=0             phase de départ de la porteuse, en cycles (chaîne partielle seulement)
//   --resonator-freq=119.587      fondamentale du résonateur, en Hz
//   --ringmod-freq=70             porteuse fixe du modulateur en anneau, en Hz
//   --ringmod-track=0.5           porteuse suiveuse : multiple de la fondamentale de la voix (0 = fixe)
//   --snap-min=0.25               zone libre de la correction, en demi-tons
//   --snap-max=2.65               accroche de la correction, en demi-tons
//   --intonation=1                écarts à la hauteur moyenne multipliés (2 = voix chantée)
//   --syllable-gap=0              > 0 : nouvelle note après une coupure non voisée de cette durée, en ms
//   --set=band.shelfDb=8,...      n'importe quel réglage exposé (kbve/Parameters.h), appliqué en dernier
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include "WavFile.h"
#include "kbve/Chain.h"
#include "kbve/Engine.h"
#include "kbve/Parameters.h"
#include "kbve/Presets.h"

namespace {

void usage() {
    std::fprintf(stderr,
                 "Usage : kbve-render <entree.wav> <sortie.wav> [options]\n"
                 "  --preset=klubbot_original   preset d'usine (--preset=liste pour les voir)\n"
                 "  --modules=pitch,compressor  chaine partielle, dans l'ordre donne (modules : pitch, compressor, filter,\n"
                 "                              ringmod, resonator, saturator, bitcrusher, band, deesser, delay, reverb)\n"
                 "  --block=512                 taille des blocs (le resultat n'en depend pas)\n"
                 "  --pitch-shift=4.44  --formant-follow=1  --no-correction  --correction-smoothing=50\n"
                 "  --snap-min=0.25  --snap-max=2.65  --intonation=1  --syllable-gap=0\n"
                 "  --resonator-freq=119.587  --ringmod-freq=70  --ringmod-track=0.5  --ringmod-phase=0\n"
                 "  --set=band.shelfDb=8,...    n'importe quel reglage de la table, applique en dernier\n");
}

void listPresets() {
    std::fprintf(stderr, "Presets d'usine :\n");
    for (const auto& p : kbve::presets::factoryPresets()) std::fprintf(stderr, "  %-20s %s\n", p.id, p.name);
}

/// Valeur d'une option « --nom=valeur », ou nullptr si absente.
const char* option(int argc, char** argv, const std::string& name) {
    const std::string prefix = "--" + name + "=";
    for (int i = 3; i < argc; ++i)
        if (std::string(argv[i]).rfind(prefix, 0) == 0) return argv[i] + prefix.size();
    return nullptr;
}

/// Présence d'une option sans valeur « --nom ».
bool flag(int argc, char** argv, const std::string& name) {
    for (int i = 3; i < argc; ++i)
        if (std::string(argv[i]) == "--" + name) return true;
    return false;
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> parts;
    std::stringstream stream(s);
    for (std::string item; std::getline(stream, item, sep);)
        if (!item.empty()) parts.push_back(item);
    return parts;
}

}  // namespace

int main(int argc, char** argv) {
    using namespace kbve;
    for (int i = 1; i < argc; ++i)
        if (std::string(argv[i]) == "--preset=liste") { listPresets(); return 0; }
    if (argc < 3) { usage(); return 2; }
    const std::string inputPath = argv[1], outputPath = argv[2];
    const char* presetOpt = option(argc, argv, "preset");
    const char* modulesOpt = option(argc, argv, "modules");
    const char* blockOpt = option(argc, argv, "block");
    const int block = blockOpt ? std::atoi(blockOpt) : 512;
    if (block < 1) { std::fprintf(stderr, "--block doit être un entier positif\n"); return 2; }

    const presets::FactoryPreset* preset = presets::findPreset(presetOpt ? presetOpt : "klubbot_original");
    if (preset == nullptr) {
        std::fprintf(stderr, "Preset inconnu : %s\n", presetOpt);
        listPresets();
        return 2;
    }
    EngineParams params = preset->make();
    if (const char* v = option(argc, argv, "pitch-shift")) params.pitch.shiftSemitones = std::atof(v);
    if (const char* v = option(argc, argv, "formant-follow")) params.pitch.formantFollow = std::atof(v);
    if (flag(argc, argv, "no-correction")) params.pitch.correctionEnabled = false;
    if (const char* v = option(argc, argv, "correction-smoothing")) params.pitch.correction.smoothingMs = std::atof(v);
    if (const char* v = option(argc, argv, "resonator-freq")) params.resonator.frequencyHz = std::atof(v);
    if (const char* v = option(argc, argv, "ringmod-freq")) params.ringModulator.frequencyHz = std::atof(v);
    if (const char* v = option(argc, argv, "ringmod-track")) params.ringModulator.trackRatio = std::atof(v);
    if (const char* v = option(argc, argv, "snap-min")) params.pitch.correction.snapMinSemitones = std::atof(v);
    if (const char* v = option(argc, argv, "snap-max")) params.pitch.correction.snapMaxSemitones = std::atof(v);
    if (const char* v = option(argc, argv, "intonation")) params.pitch.correction.intonation = std::atof(v);
    if (const char* v = option(argc, argv, "syllable-gap")) params.pitch.correction.syllableGapMs = std::atof(v);
    if (const char* v = option(argc, argv, "set")) {
        for (const std::string& assignment : split(v, ',')) {
            const std::size_t eq = assignment.find('=');
            const Parameter* p = eq == std::string::npos ? nullptr : findParameter(assignment.substr(0, eq).c_str());
            if (p == nullptr) {
                std::fprintf(stderr, "Réglage inconnu : %s\n", assignment.c_str());
                return 1;
            }
            setParameter(params, *p, std::atof(assignment.c_str() + eq + 1));
        }
    }

    cli::AudioFile audio;
    std::string error;
    if (!cli::readWav(inputPath, audio, error)) { std::fprintf(stderr, "Lecture : %s\n", error.c_str()); return 1; }
    const int numChannels = static_cast<int>(audio.channels.size());
    const ProcessSpec spec{audio.sampleRate, block, numChannels};

    // Moteur complet, ou chaîne partielle de modules réglés par le preset (banc de mesure).
    Engine engine;
    Pitch pitch;
    Compressor compressor;
    Filter filter;
    RingModulator ringModulator;
    Resonator resonator;
    Saturator saturator;
    Bitcrusher bitcrusher;
    BandFilter bandFilter;
    DeEsser deEsser;
    Delay delay;
    Reverb reverb;
    Chain chain;
    int latency = 0;
    if (modulesOpt == nullptr) {
        engine.setParams(params);
        engine.prepare(spec);
        latency = engine.latencySamples();
    } else {
        pitch.setParams(params.pitch);
        compressor.setParams(params.compressor);
        filter.setParams(params.filter);
        ringModulator.setParams(params.ringModulator);
        if (const char* v = option(argc, argv, "ringmod-phase")) ringModulator.setStartPhase(std::atof(v));
        resonator.setParams(params.resonator);
        saturator.setParams(params.saturator);
        bitcrusher.setParams(params.bitcrusher);
        bandFilter.setParams(params.bandFilter);
        deEsser.setParams(params.deEsser);
        delay.setParams(params.delay);
        reverb.setParams(params.reverb);
        const struct {
            const char* name;
            Module* module;
        } known[] = {{"pitch", &pitch},         {"compressor", &compressor}, {"filter", &filter},
                     {"ringmod", &ringModulator}, {"resonator", &resonator},   {"saturator", &saturator},
                     {"bitcrusher", &bitcrusher}, {"band", &bandFilter},       {"bandfilter", &bandFilter},
                     {"deesser", &deEsser},       {"delay", &delay},           {"reverb", &reverb}};
        // Un objet par module du registre (plus l'alias « bandfilter ») : un module ajouté au moteur doit l'être ici.
        static_assert(kModuleCount == 11, "kbve-render : ajouter le nouveau module à la liste ci-dessus");
        for (const std::string& name : split(modulesOpt, ',')) {
            Module* module = nullptr;
            for (const auto& k : known)
                if (name == k.name) module = k.module;
            if (module == nullptr) {
                std::string names;
                for (const ModuleInfo& m : kModules) names += (names.empty() ? "" : ", ") + std::string(m.id);
                std::fprintf(stderr, "Module inconnu : %s (%s)\n", name.c_str(), names.c_str());
                return 2;
            }
            chain.add(*module);
        }
        chain.prepare(spec);
        latency = chain.latencySamples();
    }

    std::vector<float*> pointers(audio.channels.size());
    const std::size_t frames = audio.frames();
    const auto started = std::chrono::steady_clock::now();
    for (std::size_t start = 0; start < frames; start += static_cast<std::size_t>(block)) {
        const std::size_t n = std::min<std::size_t>(static_cast<std::size_t>(block), frames - start);
        for (std::size_t c = 0; c < audio.channels.size(); ++c) pointers[c] = audio.channels[c].data() + start;
        if (modulesOpt == nullptr) engine.process(pointers.data(), numChannels, static_cast<int>(n));
        else chain.process(pointers.data(), numChannels, static_cast<int>(n));
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();

    if (!cli::writeWavFloat(outputPath, audio, error)) { std::fprintf(stderr, "Écriture : %s\n", error.c_str()); return 1; }
    const double duration = static_cast<double>(frames) / audio.sampleRate;
    std::printf("%s : %.2f s, %d canaux, %.0f Hz | preset %s | %s | blocs de %d | latence %d éch. | calcul %.3f s (%.0f× le temps réel)\n",
                outputPath.c_str(), duration, numChannels, audio.sampleRate, preset->id,
                modulesOpt ? modulesOpt : "moteur complet", block, latency, seconds, seconds > 0 ? duration / seconds : 0.0);
    return 0;
}
