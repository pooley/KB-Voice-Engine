#pragma once
#include <vector>

#include "klubbot/Module.h"
#include "klubbot/util/Biquad.h"
#include "klubbot/util/SmoothedValue.h"

namespace klubbot {

/// Réglages de la saturation.
struct SaturatorParams {
    double driveDb = 12.0;   ///< 0..36 dB : gain avant la courbe ; plus il est haut, plus la voix sature
    double asymmetry = 0.0;  ///< 0..1 : décalage avant la courbe, qui ajoute des harmoniques paires (son plus sale)
    double mix = 1.0;        ///< 0..1 : dosage entre le signal d'origine et le signal saturé
    double outputDb = 0.0;   ///< gain après la saturation, en dB (compense le niveau)
};

/// Saturation douce : courbe en tangente hyperbolique, qui arrondit les crêtes et ajoute des harmoniques.
///
/// L'anti-repliement se fait par antidérivée (ADAA d'ordre 1) : la sortie est la pente moyenne de la courbe
/// entre deux échantillons, (F(u[n]) - F(u[n-1])) / (u[n] - u[n-1]) avec F = ln cosh. Les harmoniques qui
/// dépasseraient la moitié de la fréquence d'échantillonnage reviennent beaucoup moins en fréquences
/// parasites, sans suréchantillonnage (retard d'un demi-échantillon seulement). Le continu créé par
/// l'asymétrie est retiré : la courbe est recentrée, puis un passe-haut à 15 Hz suit.
class Saturator final : public Module {
public:
    void setParams(const SaturatorParams& params) noexcept;
    const SaturatorParams& params() const noexcept { return params_; }

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(float* const* channels, int numChannels, int numFrames) noexcept override;

private:
    SaturatorParams params_;
    double sampleRate_ = 44100.0;
    SmoothedValue drive_, bias_, mix_, output_;
    std::vector<double> previous_;     ///< entrée de la courbe à l'échantillon précédent, par canal
    std::vector<Biquad> highPasses_;   ///< retrait du continu, par canal
};

}  // namespace klubbot
