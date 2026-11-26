// klubbot-render : traite un fichier WAV avec le moteur KlubBot, comme le ferait un hôte temps réel
// (blocs successifs de taille fixe). Sert aux tests et aux écoutes comparatives.
//
// Usage : klubbot-render <entrée.wav> <sortie.wav> [options]
//   --modules=ringmod,resonator   modules de la chaîne, dans l'ordre (défaut : ringmod,resonator) ;
//                                 disponibles : filter, compressor, pitch, ringmod, resonator
//   --pitch-shift=4.44            transposition, en demi-tons
//   --formant-follow=1            0..1 : les formants suivent la hauteur (1) ou restent en place (0)
//   --no-correction               transposition seule, sans correction de hauteur
//   --correction-smoothing=50     lissage de la correction, en ms
//   --block=512                   taille des blocs passés au moteur (le résultat n'en dépend pas)
//   --ringmod-phase=0             phase de départ de la porteuse, en cycles (comparaisons)
//   --resonator-freq=119.587      fondamentale du résonateur, en Hz (ajustement sur le corpus)
// Réglages : preset d'usine « KlubBot Original », sauf les options ci-dessus.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include "WavFile.h"
#include "klubbot/Chain.h"
#include "klubbot/Compressor.h"
#include "klubbot/Filter.h"
#include "klubbot/Pitch.h"
#include "klubbot/Presets.h"
#include "klubbot/Resonator.h"
#include "klubbot/RingModulator.h"

namespace {

void usage() {
    std::fprintf(stderr,
                 "Usage : klubbot-render <entree.wav> <sortie.wav> [--modules=filter,compressor,pitch,ringmod,resonator]"
                 " [--block=512] [--pitch-shift=4.44] [--formant-follow=1] [--no-correction] [--ringmod-phase=0]"
                 " [--resonator-freq=119.587]\n");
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
    using namespace klubbot;
    if (argc < 3) { usage(); return 2; }
    const std::string inputPath = argv[1], outputPath = argv[2];
    const char* modulesOpt = option(argc, argv, "modules");
    const char* blockOpt = option(argc, argv, "block");
    const char* phaseOpt = option(argc, argv, "ringmod-phase");
    const char* resonatorFreqOpt = option(argc, argv, "resonator-freq");
    const int block = blockOpt ? std::atoi(blockOpt) : 512;
    if (block < 1) { std::fprintf(stderr, "--block doit être un entier positif\n"); return 2; }

    cli::AudioFile audio;
    std::string error;
    if (!cli::readWav(inputPath, audio, error)) { std::fprintf(stderr, "Lecture : %s\n", error.c_str()); return 1; }

    // Modules du preset « KlubBot Original », dans l'ordre demandé.
    Filter filter;
    filter.setParams(presets::klubbot_original::filter());
    Compressor compressor;
    compressor.setParams(presets::klubbot_original::compressor());
    Pitch pitch;
    PitchParams pitchParams = presets::klubbot_original::pitch();
    if (const char* v = option(argc, argv, "pitch-shift")) pitchParams.shiftSemitones = std::atof(v);
    if (const char* v = option(argc, argv, "formant-follow")) pitchParams.formantFollow = std::atof(v);
    if (flag(argc, argv, "no-correction")) pitchParams.correctionEnabled = false;
    if (const char* v = option(argc, argv, "correction-smoothing")) pitchParams.correction.smoothingMs = std::atof(v);
    pitch.setParams(pitchParams);
    RingModulator ringModulator;
    ringModulator.setParams(presets::klubbot_original::ringModulator());
    if (phaseOpt) ringModulator.setStartPhase(std::atof(phaseOpt));
    Resonator resonator;
    ResonatorParams resonatorParams = presets::klubbot_original::resonator();
    if (resonatorFreqOpt) resonatorParams.frequencyHz = std::atof(resonatorFreqOpt);
    resonator.setParams(resonatorParams);

    Chain chain;
    const auto names = split(modulesOpt ? modulesOpt : "ringmod,resonator", ',');
    for (const std::string& name : names) {
        if (name == "filter") chain.add(filter);
        else if (name == "compressor") chain.add(compressor);
        else if (name == "pitch") chain.add(pitch);
        else if (name == "ringmod") chain.add(ringModulator);
        else if (name == "resonator") chain.add(resonator);
        else {
            std::fprintf(stderr, "Module inconnu : %s (filter, compressor, pitch, ringmod, resonator)\n", name.c_str());
            return 2;
        }
    }

    const int numChannels = static_cast<int>(audio.channels.size());
    chain.prepare({audio.sampleRate, block, numChannels});

    std::vector<float*> pointers(audio.channels.size());
    const std::size_t frames = audio.frames();
    const auto started = std::chrono::steady_clock::now();
    for (std::size_t start = 0; start < frames; start += static_cast<std::size_t>(block)) {
        const std::size_t n = std::min<std::size_t>(static_cast<std::size_t>(block), frames - start);
        for (std::size_t c = 0; c < audio.channels.size(); ++c) pointers[c] = audio.channels[c].data() + start;
        chain.process(pointers.data(), numChannels, static_cast<int>(n));
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();

    if (!cli::writeWavFloat(outputPath, audio, error)) { std::fprintf(stderr, "Écriture : %s\n", error.c_str()); return 1; }
    const double duration = static_cast<double>(frames) / audio.sampleRate;
    std::printf("%s : %.2f s, %d canaux, %.0f Hz | modules %s | blocs de %d | latence %d éch. | calcul %.3f s (%.0f× le temps réel)\n",
                outputPath.c_str(), duration, numChannels, audio.sampleRate, modulesOpt ? modulesOpt : "ringmod,resonator",
                block, chain.latencySamples(), seconds, seconds > 0 ? duration / seconds : 0.0);
    return 0;
}
