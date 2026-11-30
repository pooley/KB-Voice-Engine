#pragma once
#include <cmath>
#include <cstdint>
#include <deque>
#include <string>

#include "kbve/Telemetry.h"
#include "kbve/viz/Canvas.h"
#include "kbve/viz/Frame.h"
#include "kbve/viz/Theme.h"

namespace kbve::viz {

/// Textes de la vue Latence et CPU, traduits par l'hôte. « %s » : valeurs insérées dans l'ordre.
struct PerformanceLabels {
    FrameLabels frame;
    const char* latency = "Latency";
    const char* processing = "This filter's processing";
    const char* exact = "exact, fixed by the engine";
    const char* samplesAt = "%s samples at %s";
    const char* host = "Host";
    const char* blocks = "Audio blocks received";
    const char* measured = "measured";
    const char* setting = "setting";
    const char* syncOffset = "Source sync offset";
    const char* buffering = "Audio buffering";
    const char* bufferingFixed = "%s, fixed";
    const char* bufferingDynamic = "up to %s, variable";
    const char* notPublished = "current value not published by the host";
    /// Conseil de compensation : « %s » = latence à retirer, puis décalage actuel de la source.
    const char* compensate = "The host does not compensate a filter's latency. If the voice lags behind the picture, lower the source's sync offset by %s (now %s).";
    const char* cpu = "CPU";
    const char* thisFilter = "This filter";
    const char* average = "average over 1 s";
    const char* peak = "peak %s over 3 s";
    const char* perBlock = "%s per block of %s";
    const char* cpuNote = "Share of one core's real time, measured as elapsed time: the system can add peaks.";
    const char* waiting = "Waiting for audio";
    const char* colon = ": ";
    char decimal = '.';
};

/// Ce que l'hôte sait de sa propre latence. Chaque valeur est un réglage (pas une mesure) et n'est montrée que si
/// l'hôte la connaît : rien n'est estimé.
struct HostLatency {
    bool hasSyncOffset = false;
    double syncOffsetMs = 0.0;   ///< décalage de synchronisation de la source (réglage)
    bool hasBuffering = false;
    double bufferingMs = 0.0;    ///< tampon audio de l'hôte : sa valeur fixe, ou son plafond s'il varie (réglage)
    bool bufferingFixed = false; ///< tampon fixe ; sinon variable, valeur du moment inconnue
};

/// Vue Latence et CPU d'une instance du moteur.
/// - Latence : celle du traitement (exacte : fixée par le moteur, en échantillons et en ms), puis celle de l'hôte,
///   séparée : taille des blocs reçus (mesurée), décalage de synchronisation et tampon audio (réglages). Aucune valeur
///   n'est additionnée ni estimée ; un conseil dit comment compenser la latence du traitement.
/// - CPU : part du temps réel d'un cœur prise par cette instance, moyenne sur 1 s et pointe sur 3 s (mesurées dans le
///   fil audio, voir LoadFrame), et le temps de calcul d'un bloc.
/// Fil d'affichage uniquement.
class PerformanceView {
public:
    void prepare(double sampleRate);
    void setTitle(std::string title, bool selectable) {
        title_ = std::move(title);
        selectable_ = selectable;
    }
    /// Latence du traitement, en échantillons (Engine::latencySamples()).
    void setLatency(int samples);
    void setHost(const HostLatency& host);
    void pushLoad(const LoadFrame& frame);
    void animate(double seconds) noexcept;
    void draw(Canvas& canvas, float width, float height, const Theme& theme, const PerformanceLabels& labels);

    bool titleHit(float x, float y) const noexcept { return x >= 0.0f && x <= titleRight_ && y >= 0.0f && y <= headerBottom_; }
    std::uint64_t revision() const noexcept { return revision_; }
    bool animating() const noexcept { return false; }
    ViewState state() const noexcept;
    /// Toute la vue en mots (lecteurs d'écran).
    std::string summary(const PerformanceLabels& labels) const;

    double processingMs() const noexcept { return 1000.0 * latency_ / sampleRate_; }
    int latencySamples() const noexcept { return latency_; }
    /// Part du temps réel d'un cœur (0..1 et plus) : moyenne sur 1 s, pointe sur 3 s ; -1 sans mesure.
    double averageLoad() const noexcept;
    double peakLoad() const noexcept;
    /// Dernier bloc mesuré : images, durée (ms), temps de calcul (ms) ; 0 sans mesure.
    int blockFrames() const noexcept { return lastFrames_; }
    double blockMs() const noexcept { return 1000.0 * lastFrames_ / sampleRate_; }
    double blockComputeMs() const noexcept { return 1000.0 * lastSeconds_; }
    /// Décalage de synchronisation conseillé pour compenser le traitement (ms, négatif, arrondi à la ms).
    /// Durée dont baisser le décalage de synchronisation de la source pour compenser le traitement (ms, arrondie).
    double compensationMs() const noexcept { return std::floor(processingMs() + 0.5); }

    static constexpr double kAverageSeconds = 1.0;
    static constexpr double kPeakSeconds = 3.0;
    static constexpr double kStaleSeconds = 1.0;  ///< sans bloc depuis : en pause

private:
    struct Sample {
        double at;       ///< fin du bloc, en secondes d'audio traité
        double seconds;  ///< temps de calcul
        double audio;    ///< durée du bloc
    };

    std::string title_;
    bool selectable_ = false;
    float titleRight_ = 0.0f, headerBottom_ = 0.0f;
    std::uint64_t revision_ = 0;
    double sampleRate_ = 48000.0;
    int latency_ = 0;
    HostLatency host_;
    std::deque<Sample> samples_;
    double audioTime_ = 0.0;  ///< secondes d'audio traité depuis prepare()
    int lastFrames_ = 0;
    double lastSeconds_ = 0.0;
    bool hadLoad_ = false;
    double sinceLoad_ = 0.0;  ///< secondes (temps réel) depuis le dernier bloc reçu
};

}  // namespace kbve::viz
