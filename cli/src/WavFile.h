#pragma once
// Lecture et écriture de fichiers WAV, sans dépendance externe.
// Lecture : PCM entier 16, 24 et 32 bits, flottant 32 et 64 bits, en-têtes simple ou « extensible ».
// Écriture : flottant 32 bits, sans perte pour le moteur (qui calcule en flottant 32 bits).
// Suppose une machine petit-boutiste (x86, ARM), comme le format WAV.
#include <string>
#include <vector>

namespace klubbot::cli {

/// Audio en mémoire, un tableau par canal.
struct AudioFile {
    double sampleRate = 44100.0;
    std::vector<std::vector<float>> channels;

    std::size_t frames() const { return channels.empty() ? 0 : channels.front().size(); }
};

/// Lit un fichier WAV. En cas d'échec, renvoie false et décrit le problème dans `error`.
bool readWav(const std::string& path, AudioFile& out, std::string& error);

/// Écrit un fichier WAV en flottant 32 bits. En cas d'échec, renvoie false et décrit le problème.
bool writeWavFloat(const std::string& path, const AudioFile& in, std::string& error);

}  // namespace klubbot::cli
