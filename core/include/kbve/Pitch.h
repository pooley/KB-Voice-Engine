#pragma once
#include <cstddef>
#include <vector>

#include "kbve/Module.h"
#include "kbve/PitchCorrector.h"
#include "kbve/Telemetry.h"
#include "kbve/util/Biquad.h"
#include "kbve/util/PitchDetector.h"
#include "kbve/util/SmoothedValue.h"

namespace kbve {

/// Réglages du module de hauteur.
struct PitchParams {
    double shiftSemitones = 0.0;         ///< transposition de base, en demi-tons (-24..24)
    double formantFollow = 1.0;          ///< 0..1 : 1 = formants qui suivent la hauteur (voix « plus petite »), 0 = conservés
    double formantShiftSemitones = 0.0;  ///< décalage supplémentaire des formants, en demi-tons (-24..24)
    bool correctionEnabled = false;      ///< correction de hauteur vers des notes permises
    CorrectionParams correction;
    double mix = 1.0;                    ///< 0..1 : dosage entre la voix d'origine (0) et la voix traitée (1)
    double outputDb = 0.0;               ///< gain de la voix traitée, en dB
};

/// Hauteur : détection, correction, transposition à formants réglables.
///
/// La transposition est pitch-synchrone (PSOLA). Des marques sont posées une fois par période de la voix : la
/// première d'un son voisé sur la crête de la voix filtrée (toujours au même endroit du cycle, quel que soit
/// l'instant où la voix commence), les suivantes là où la voix filtrée ressemble le plus à celle de la marque
/// précédente, pour que les grains successifs restent en phase. Chaque grain de deux périodes est un fondu des deux marques qui encadrent
/// son instant (la voix évolue sans marches, donc sans les raies parasites des grains répétés), privé de
/// sa moyenne (pas de grave parasite), et recopié au rythme de la nouvelle période. Lu plus vite ou plus lentement, le grain déplace en plus les
/// formants : formantFollow = 1 les fait suivre la hauteur (comme une lecture accélérée), 0 les garde en place.
/// Sur les sons non voisés, des grains courts à cadence fixe ne déplacent que les formants.
/// Les grains se recouvrent et la somme est divisée par la somme des fenêtres : niveau constant.
///
/// Latence fixe : deux fois la plus longue période suivie (kMinHz), soit 1041 échantillons à 44,1 kHz.
/// Tout est cadencé par une horloge interne : le résultat ne dépend pas du découpage de l'hôte.
class Pitch final : public Module {
public:
    const char* id() const noexcept override { return "pitch"; }
    static constexpr double kMinHz = 85.0;   ///< fondamentale la plus basse suivie : fixe la latence
    static constexpr double kMaxHz = 900.0;  ///< fondamentale la plus haute suivie
    static constexpr int kHop = 128;         ///< écart entre deux estimations de hauteur, en échantillons

    /// Nouveaux réglages (fil audio, entre deux process()).
    void setParams(const PitchParams& params) noexcept;

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(float* const* channels, int numChannels, int numFrames) noexcept override;
    int latencySamples() const noexcept override { return latency_; }

    /// Bus de hauteur : reçoit, pour chaque échantillon de sortie du bloc, la fondamentale de la voix
    /// traitée (Hz, 0 = non voisée). Lu par les modules suivants (porteuse suiveuse). Mis à jour tous les
    /// 16 échantillons sur l'horloge interne : indépendant du découpage. nullptr = pas de bus.
    void setPitchBus(float* bus) noexcept { pitchBus_ = bus; }

    /// Mesures pour l'affichage : chaque estimation de hauteur y est déposée, avec la correction rendue.
    /// Sans effet sur le son. nullptr = aucune.
    void setTelemetry(PitchTelemetry* telemetry) noexcept { telemetry_ = telemetry; }

private:
    struct TrackPoint {
        long long time = 0;   ///< centre de la fenêtre analysée
        double period = 0.0;  ///< période, en échantillons
        bool voiced = false;
        double offset = 0.0;  ///< correction à cet instant, en demi-tons
    };
    struct Mark {
        double time = 0.0;
        double period = 0.0;
        bool voiced = false;
    };

    /// Hauteur à un instant donné, interpolée entre les deux estimations qui l'encadrent.
    struct Pitchpoint {
        bool voiced = false;
        double period = 0.0;
        double offset = 0.0;
    };

    void placeMarks() noexcept;
    void synthesize(double outputTime) noexcept;
    /// Reprise de la synthèse après un passage coupé (dosage à zéro et posé : ni marques ni grains). L'analyse
    /// (détection, correction, bus de hauteur, mesures) ne s'arrête jamais.
    void restartSynthesis(long long outputTime) noexcept;
    Pitchpoint pitchAt(double time) const noexcept;
    /// Marques qui encadrent `time` (la dernière avant, la première après) ; nullptr si absente.
    void marksAround(double time, const Mark*& before, const Mark*& after) noexcept;
    float readInput(int channel, double position) const noexcept;

    PitchParams params_;
    double sampleRate_ = 44100.0;
    int channels_ = 1;
    int latency_ = 0;
    double maxPeriod_ = 0.0;
    double unvoicedPeriod_ = 0.0;
    PitchDetector detector_;
    PitchCorrector corrector_;
    Biquad markFilter1_, markFilter2_;
    SmoothedValue mix_, output_;

    std::size_t size_ = 0;
    std::size_t mask_ = 0;
    std::vector<float> input_;       ///< entrée, canal par canal (anneau)
    std::vector<float> markSignal_;  ///< voix mono filtrée, pour placer les marques (anneau)
    std::vector<float> wet_;         ///< somme des grains, canal par canal (anneau)
    std::vector<float> weight_;      ///< somme des fenêtres (anneau)
    std::vector<float> grain_;       ///< grain en cours de construction, canal par canal
    std::vector<float> grainWindow_; ///< fenêtre du grain en cours

    static constexpr std::size_t kTrackSize = 64;
    static constexpr std::size_t kMarkSize = 256;
    std::vector<TrackPoint> track_;
    std::size_t trackCount_ = 0;
    std::vector<Mark> marks_;
    std::size_t markCount_ = 0;
    std::size_t grainMark_ = 0;  ///< marque de départ de la recherche pour la synthèse

    long long time_ = 0;          ///< échantillons d'entrée reçus
    double nextPrediction_ = 0.0;  ///< instant prévu de la prochaine marque
    double nextGrain_ = 0.0;       ///< centre du prochain grain de synthèse
    bool lastGrainVoiced_ = false; ///< dernier grain émis voisé
    long long unvoicedEnd_ = -1;   ///< dernier échantillon couvert par un grain non voisé
    float* pitchBus_ = nullptr;
    float busHz_ = 0.0f;           ///< fondamentale de sortie publiée sur le bus
    PitchTelemetry* telemetry_ = nullptr;
};

}  // namespace kbve
