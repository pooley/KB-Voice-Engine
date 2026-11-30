#include "WavFile.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>

namespace kbve::cli {

namespace {

std::uint16_t u16(const unsigned char* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
std::uint32_t u32(const unsigned char* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

constexpr std::uint16_t kFormatPcm = 1;
constexpr std::uint16_t kFormatFloat = 3;
constexpr std::uint16_t kFormatExtensible = 0xFFFE;

/// Échantillon pointé par `p` (format et taille donnés), converti en flottant dans [-1, 1).
float sampleAt(const unsigned char* p, std::uint16_t format, std::uint16_t bits) {
    if (format == kFormatFloat) {
        if (bits == 32) { float f; std::memcpy(&f, p, 4); return f; }
        double d; std::memcpy(&d, p, 8); return static_cast<float>(d);
    }
    switch (bits) {
        case 16: return static_cast<float>(static_cast<std::int16_t>(u16(p))) / 32768.0f;
        case 24: {
            std::int32_t v = static_cast<std::int32_t>(p[0] | (p[1] << 8) | (p[2] << 16));
            if (v & 0x800000) v -= 0x1000000;
            return static_cast<float>(v) / 8388608.0f;
        }
        default: return static_cast<float>(static_cast<double>(static_cast<std::int32_t>(u32(p))) / 2147483648.0);
    }
}

void put16(std::vector<unsigned char>& b, std::uint16_t v) { b.push_back(v & 0xFF); b.push_back(v >> 8); }
void put32(std::vector<unsigned char>& b, std::uint32_t v) { for (int k = 0; k < 4; ++k) b.push_back((v >> (8 * k)) & 0xFF); }

}  // namespace

bool readWav(const std::string& path, AudioFile& out, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) { error = "impossible d'ouvrir " + path; return false; }
    const std::vector<unsigned char> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (data.size() < 12 || std::memcmp(data.data(), "RIFF", 4) != 0 || std::memcmp(data.data() + 8, "WAVE", 4) != 0) {
        error = "pas un fichier WAV (RIFF/WAVE)"; return false;
    }
    std::uint16_t format = 0, channels = 0, bits = 0;
    std::uint32_t rate = 0;
    const unsigned char* samples = nullptr;
    std::size_t sampleBytes = 0;
    std::size_t pos = 12;
    while (pos + 8 <= data.size()) {
        const unsigned char* chunk = data.data() + pos;
        const std::size_t size = u32(chunk + 4);
        const std::size_t available = data.size() - (pos + 8);
        if (std::memcmp(chunk, "fmt ", 4) == 0 && size >= 16 && available >= 16) {
            format = u16(chunk + 8);
            channels = u16(chunk + 10);
            rate = u32(chunk + 12);
            bits = u16(chunk + 22);
            if (format == kFormatExtensible && size >= 40 && available >= 40) format = u16(chunk + 32);  // sous-format
        } else if (std::memcmp(chunk, "data", 4) == 0) {
            samples = chunk + 8;
            sampleBytes = size < available ? size : available;  // taille fausse (écriture interrompue) : bornée au fichier
            break;
        }
        pos += 8 + size + (size & 1);  // les blocs RIFF sont alignés sur 2 octets
    }
    const bool supported = (format == kFormatPcm && (bits == 16 || bits == 24 || bits == 32)) ||
                           (format == kFormatFloat && (bits == 32 || bits == 64));
    if (!supported || channels == 0 || rate == 0) { error = "format WAV non pris en charge"; return false; }
    if (samples == nullptr) { error = "aucun bloc de données audio"; return false; }
    const std::size_t bytesPerSample = bits / 8;
    const std::size_t frames = sampleBytes / (bytesPerSample * channels);
    out.sampleRate = rate;
    out.channels.assign(channels, std::vector<float>(frames));
    for (std::size_t f = 0; f < frames; ++f)
        for (std::size_t c = 0; c < channels; ++c)
            out.channels[c][f] = sampleAt(samples + (f * channels + c) * bytesPerSample, format, bits);
    return true;
}

bool writeWavFloat(const std::string& path, const AudioFile& in, std::string& error) {
    const auto channels = static_cast<std::uint16_t>(in.channels.size());
    const std::size_t frames = in.frames();
    const std::uint64_t dataBytes = static_cast<std::uint64_t>(frames) * channels * 4;
    if (channels == 0 || dataBytes > 0xFFFFFFFFull - 36) { error = "audio vide ou trop long pour un WAV"; return false; }
    std::vector<unsigned char> header;
    header.insert(header.end(), {'R', 'I', 'F', 'F'});
    put32(header, static_cast<std::uint32_t>(36 + dataBytes));
    header.insert(header.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    put32(header, 16);
    put16(header, kFormatFloat);
    put16(header, channels);
    put32(header, static_cast<std::uint32_t>(in.sampleRate));
    put32(header, static_cast<std::uint32_t>(in.sampleRate) * channels * 4);
    put16(header, static_cast<std::uint16_t>(channels * 4));
    put16(header, 32);
    header.insert(header.end(), {'d', 'a', 't', 'a'});
    put32(header, static_cast<std::uint32_t>(dataBytes));

    std::vector<float> interleaved(frames * channels);
    for (std::size_t f = 0; f < frames; ++f)
        for (std::size_t c = 0; c < channels; ++c) interleaved[f * channels + c] = in.channels[c][f];

    std::ofstream file(path, std::ios::binary);
    if (!file) { error = "impossible de créer " + path; return false; }
    file.write(reinterpret_cast<const char*>(header.data()), static_cast<std::streamsize>(header.size()));
    file.write(reinterpret_cast<const char*>(interleaved.data()), static_cast<std::streamsize>(dataBytes));
    if (!file) { error = "écriture incomplète de " + path; return false; }
    return true;
}

}  // namespace kbve::cli
