#pragma once
#include <limits>
#include <vector>

#include "kbve/Module.h"
#include "kbve/util/Biquad.h"
#include "kbve/util/SmoothedValue.h"

namespace kbve {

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
    const char* id() const noexcept override { return "saturator"; }
    void setParams(const SaturatorParams& params) noexcept;

    /// Gain d'entrée de la courbe pour une intensité en dB (ramenée à 0..36 dB).
    static double driveGain(double driveDb) noexcept;
    /// Décalage de la courbe pour une asymétrie (0..1) : de 0 à 0,5.
    static double biasFor(double asymmetry) noexcept;
    /// Courbe de la saturation, réglages tenus : la sortie pour une entrée x, intensité, asymétrie, gain de sortie et
    /// dosage compris. Le module suit cette courbe ; l'anti-repliement et le retrait du continu (passe-haut à 15 Hz)
    /// n'en changent pas la forme. Pour les vues.
    static double transfer(const SaturatorParams& params, double x) noexcept;

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(float* const* channels, int numChannels, int numFrames) noexcept override;

private:
    /// Coupé (dosage à zéro, lissage terminé), le module laisse passer la voix sans calculer. Il repart de
    /// son état de départ quand on le rallume, sous la montée du dosage (restart : tout sauf le dosage).
    void restart() noexcept;
    SaturatorParams params_;
    double sampleRate_ = 44100.0;
    SmoothedValue drive_, bias_, mix_, output_;
    std::vector<double> previous_;     ///< entrée de la courbe à l'échantillon précédent, par canal
    std::vector<Biquad> highPasses_;   ///< retrait du continu, par canal
    double centerBias_ = std::numeric_limits<double>::quiet_NaN();  ///< asymétrie du dernier calcul de center_
    double center_ = 0.0;              ///< tanh(asymétrie) : sortie de la courbe pour une entrée nulle
};

}  // namespace kbve
