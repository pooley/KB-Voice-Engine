#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "kbve/viz/ChainView.h"
#include "kbve/viz/Spectrum.h"

namespace kbve::viz {

/// Vue du timbre : le spectre moyen de la dernière phrase, avant le moteur et après, avec tous ses modules.
///
/// - L'entrée (voix d'origine, gris), et la voix produite avec le preset enregistré et avec le réglage en cours,
///   lues sur la chaîne d'ombre : un réglage qui bouge recalcule le timbre de la même phrase, même passée.
/// - Spectre moyen des passages où la voix parle, en bandes d'un sixième d'octave ; niveaux égalisés (même
///   énergie totale), pour comparer le timbre et pas le volume ; zones nommées (graves… aigus).
/// - Mesures : la brillance (centre de gravité du spectre, en Hz ; plus haut, voix plus claire), comparée à la
///   référence, puis les deux zones qui changent le plus. Référence : le preset s'il est retouché, sinon la voix
///   d'origine.
/// - Un geste donne son effet sur la brillance (« Coupe-bas · Fréquence 900 Hz : brillance 1027 → 1369 Hz »).
class SpectrumView final : public ChainView {
public:
    enum class Curve { Input = 0, Initial = 1, Current = 2 };

    void prepare(double sampleRate) override;
    std::vector<Metric> metrics(const ViewLabels& labels) const override;
    std::string description(const ViewLabels& labels) const override;

    std::size_t bands() const noexcept { return spectrum_.bands(); }
    double bandCenter(std::size_t band) const noexcept { return spectrum_.center(band); }
    /// Brillance (Hz) et niveau de bande (dB, niveaux égalisés), valeurs d'arrivée.
    double brightness(Curve curve) const noexcept { return brightness_[static_cast<int>(curve)]; }
    double levelDb(Curve curve, std::size_t band) const noexcept { return target_[static_cast<int>(curve)][band]; }
    /// Niveau tel qu'il est dessiné en ce moment (en cours de glissade).
    double shownDb(Curve curve, std::size_t band) const noexcept {
        return glided(from_[static_cast<int>(curve)][band], target_[static_cast<int>(curve)][band]);
    }
    /// Niveau d'une zone du spectre (0 graves, 1 médiums, 2 présence, 3 aigus), en dB, niveaux égalisés.
    double regionDb(Curve curve, std::size_t region) const noexcept;

private:
    struct Frame {
        long long end = 0;
        bool voiced = false;
        std::vector<float> power[3];
    };

    const char* module() const noexcept override { return nullptr; }  // tous les réglages changent le timbre
    std::string effect(const ViewLabels& labels) const override;
    void gestureStarted() override { brightnessBefore_ = brightness_[2]; }
    void refresh(const ShadowChain& chain) override;
    float topExtra(Canvas& canvas) const override { return canvas.lineHeight(TextStyle::Label); }
    void drawPlot(Canvas& c, float left, float top, float right, float bottom, const Theme& theme,
                  const ViewLabels& labels) override;

    void analyze(const ShadowChain& chain, Frame& frame, int curve);
    void average();

    double sampleRate_ = 48000.0;
    std::size_t size_ = 2048;  ///< taille de la transformée
    std::size_t hop_ = 1024;
    Spectrum spectrum_;
    std::vector<Frame> frames_;
    std::size_t frameStart_ = 0, frameCount_ = 0;
    std::vector<float> window_;
    long long analyzed_ = 0;  ///< fin de la dernière trame analysée
    std::uint64_t generation_[2] = {~std::uint64_t{0}, ~std::uint64_t{0}};

    std::vector<double> target_[3], from_[3];
    double brightness_[3] = {0.0, 0.0, 0.0};
    double brightnessBefore_ = 0.0;
};

}  // namespace kbve::viz
