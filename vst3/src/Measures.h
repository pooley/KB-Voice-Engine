#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <new>
#include <type_traits>

#include "kbve/Engine.h"
#include "kbve/Telemetry.h"

namespace kbve::vst3 {

/// Mesures du traitement vers l'interface et ses vues, par blocs de taille fixe. L'échange de données du SDK (ou, chez
/// un hôte qui ne l'a pas, ses messages) les transporte tels quels. Un bloc rassemble ce que le moteur a mesuré depuis
/// le précédent : la voix d'entrée (canaux mélangés, pour la chaîne d'ombre des vues), les estimations de hauteur, les
/// niveaux et le coût du traitement (cumulés). Les mêmes files que celles du filtre OBS, de l'autre côté.
struct MeasureBlock {
    static constexpr std::uint32_t kMagic = 0x4B42564Du;  // « KBVM »
    static constexpr std::uint32_t kVersion = 1;
    static constexpr std::uint32_t kMaxVoice = 2048;  ///< échantillons de voix au plus par bloc
    static constexpr std::uint32_t kMaxPitch = 64;    ///< estimations de hauteur au plus par bloc
    static constexpr std::uint32_t kSendAt = 1024;    ///< envoyé dès qu'il a autant de voix (23 ms à 44,1 kHz)

    std::uint32_t magic = kMagic;
    std::uint32_t version = kVersion;
    double sampleRate = 0.0;
    std::uint32_t faults = 0;      ///< remises à zéro du moteur (Engine::faults)
    std::uint32_t voiceCount = 0;
    std::uint32_t pitchCount = 0;
    std::uint32_t levelCount = 0;  ///< mesures de niveaux cumulées dans `level` (0 : aucune)
    std::uint32_t loadCount = 0;   ///< mesures de coût cumulées dans `load` (0 : aucune)
    kbve::LevelFrame level;
    kbve::LoadFrame load;
    kbve::PitchFrame pitch[kMaxPitch];
    float voice[kMaxVoice];
};
static_assert(std::is_trivially_copyable_v<MeasureBlock>, "un bloc passe tel quel d'un fil à l'autre");

/// Ajoute une mesure de niveaux à un cumul : crêtes les plus hautes, sommes des carrés et nombres d'échantillons.
inline void mergeLevels(kbve::LevelFrame& into, const kbve::LevelFrame& f) noexcept {
    into.inputPeak = std::max(into.inputPeak, f.inputPeak);
    into.outputPeak = std::max(into.outputPeak, f.outputPeak);
    into.inputSquares += f.inputSquares;
    into.outputSquares += f.outputSquares;
    into.samples += f.samples;
    into.frames += f.frames;
    for (std::size_t s = 0; s < 2; ++s) {
        into.inputSidePeak[s] = std::max(into.inputSidePeak[s], f.inputSidePeak[s]);
        into.outputSidePeak[s] = std::max(into.outputSidePeak[s], f.outputSidePeak[s]);
        into.inputSideSquares[s] += f.inputSideSquares[s];
        into.outputSideSquares[s] += f.outputSideSquares[s];
    }
}

/// Côté traitement : les files où le moteur écrit ses mesures, vidées dans des blocs à la fin de chaque process()
/// (même fil). Ni allocation ni attente.
class MeasurePacker {
public:
    kbve::AudioTelemetry voice;
    kbve::PitchTelemetry pitch;
    kbve::LevelTelemetry levels;
    kbve::LoadTelemetry load;

    /// Le moteur écrit ses mesures dans ces files (sans effet sur le son).
    void attach(kbve::Engine& engine) noexcept {
        engine.setInputTelemetry(&voice);
        engine.setPitchTelemetry(&pitch);
        engine.setLevelTelemetry(&levels);
        engine.setLoadTelemetry(&load);
    }

    /// Plus de bloc en cours (activation, désactivation : l'échange repart de zéro).
    void reset() noexcept { open_ = nullptr; }

    /// Vide les files dans des blocs. `acquire(size)` : un nouveau bloc (sa taille dans `size`), ou nullptr si
    /// l'échange n'en a pas ; `send()` : envoie le bloc en cours. Sans bloc, les mesures sont jetées : elles ne
    /// s'accumulent pas dans les files.
    template <typename Acquire, typename Send>
    void flush(double sampleRate, std::uint32_t faults, Acquire&& acquire, Send&& send) noexcept {
        while (true) {
            if (open_ == nullptr) {
                std::uint32_t size = 0;
                void* data = acquire(size);
                if (data == nullptr || size < sizeof(MeasureBlock)) {
                    discard();
                    return;
                }
                open_ = new (data) MeasureBlock();
            }
            MeasureBlock& b = *open_;
            b.sampleRate = sampleRate;
            b.faults = faults;
            kbve::LevelFrame l;
            while (levels.pop(l)) {
                mergeLevels(b.level, l);
                ++b.levelCount;
            }
            kbve::LoadFrame f;
            while (load.pop(f)) {
                b.load.seconds += f.seconds;
                b.load.frames += f.frames;
                ++b.loadCount;
            }
            kbve::PitchFrame p;
            while (b.pitchCount < MeasureBlock::kMaxPitch && pitch.pop(p)) b.pitch[b.pitchCount++] = p;
            b.voiceCount += static_cast<std::uint32_t>(voice.pop(b.voice + b.voiceCount, MeasureBlock::kMaxVoice - b.voiceCount));
            const bool full = b.voiceCount == MeasureBlock::kMaxVoice || b.pitchCount == MeasureBlock::kMaxPitch;
            if (!full && b.voiceCount < MeasureBlock::kSendAt) return;  // gardé pour la suite
            send();
            open_ = nullptr;
            if (!full) return;  // plein : la suite des files va dans un nouveau bloc
        }
    }

private:
    void discard() noexcept {
        float scrap[256];
        while (voice.pop(scrap, 256) > 0) {
        }
        kbve::PitchFrame p;
        while (pitch.pop(p)) {
        }
        kbve::LevelFrame l;
        while (levels.pop(l)) {
        }
        kbve::LoadFrame f;
        while (load.pop(f)) {
        }
    }

    MeasureBlock* open_ = nullptr;  ///< bloc en cours de remplissage (dans la mémoire de l'échange)
};

/// Côté contrôleur : les blocs reçus, remis dans les mêmes files que celles du filtre OBS, pour l'interface. Un seul
/// fil reçoit (celui de l'échange), un seul lit (celui de l'interface).
class MeasureReceiver {
public:
    kbve::AudioTelemetry voice;
    kbve::PitchTelemetry pitch;
    kbve::LevelTelemetry levels;
    kbve::LoadTelemetry load;
    std::atomic<double> sampleRate{0.0};
    std::atomic<std::uint32_t> faults{0};

    /// Un bloc reçu. false s'il n'est pas un bloc de mesures valide (ignoré).
    bool receive(const void* data, std::uint32_t size) noexcept {
        if (data == nullptr || size < sizeof(MeasureBlock)) return false;
        const auto& b = *static_cast<const MeasureBlock*>(data);
        if (b.magic != MeasureBlock::kMagic || b.version != MeasureBlock::kVersion || b.voiceCount > MeasureBlock::kMaxVoice ||
            b.pitchCount > MeasureBlock::kMaxPitch)
            return false;
        sampleRate.store(b.sampleRate, std::memory_order_relaxed);
        faults.store(b.faults, std::memory_order_relaxed);
        voice.push(b.voice, b.voiceCount);
        for (std::uint32_t k = 0; k < b.pitchCount; ++k) pitch.push(b.pitch[k]);
        if (b.levelCount > 0) levels.push(b.level);
        if (b.loadCount > 0) load.push(b.load);
        return true;
    }
};

}  // namespace kbve::vst3
