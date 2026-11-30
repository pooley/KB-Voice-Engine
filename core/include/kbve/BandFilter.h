#pragma once
#include <vector>

#include "kbve/Filter.h"
#include "kbve/Module.h"
#include "kbve/util/SmoothedValue.h"

namespace kbve {

/// Réglages du filtre de bande.
struct BandFilterParams {
    double lowHz = 300.0;    ///< coupe le grave sous cette fréquence (passe-haut)
    double highHz = 3400.0;  ///< coupe l'aigu au-dessus (passe-bas)
    bool steep = true;       ///< true : 24 dB par octave (deux étages) ; false : 12 dB par octave
    double peakHz = 1500.0;  ///< résonance en cloche dans la bande
    double peakDb = 0.0;     ///< gain de la résonance, en dB (0 = aucune)
    double peakQ = 1.0;      ///< largeur de la résonance (plus haut = plus étroite)
    double shelfHz = 4000.0; ///< brillance : étagère d'aigus au-dessus de cette fréquence
    double shelfDb = 0.0;    ///< gain de la brillance, en dB (0 = aucune)
    double mix = 1.0;        ///< 0..1 : dosage entre le signal d'origine et le signal filtré
    double outputDb = 0.0;   ///< gain de sortie, en dB
};

/// Filtre de bande : la voix réduite à une bande de fréquences, comme dans un haut-parleur, une radio ou un
/// talkie-walkie, avec une résonance possible au milieu (son nasillard) et une brillance (étagère d'aigus, pour
/// une voix d'origine sombre). Passe-haut, passe-bas (Butterworth, un ou deux étages chacun), cloche et
/// étagère : ce sont des modules Filtre, donc lissés et sans clic. Linéaire, sans
/// latence ; à dosage nul, la sortie est exactement l'entrée.
class BandFilter final : public Module {
public:
    const char* id() const noexcept override { return "band"; }
    void setParams(const BandFilterParams& params) noexcept;

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(float* const* channels, int numChannels, int numFrames) noexcept override;

private:
    /// Coupé (dosage à zéro, lissage terminé), le module laisse passer la voix sans calculer. Il repart de
    /// son état de départ quand on le rallume, sous la montée du dosage (restart : tout sauf le dosage).
    void restart() noexcept;
    BandFilterParams params_;
    Filter highPass1_, highPass2_, lowPass1_, lowPass2_, peak_, shelf_;
    SmoothedValue mix_, output_;
    int channels_ = 1;
    int maxBlock_ = 512;
    std::vector<float> dry_;         ///< copie du bloc d'entrée, canal par canal
    std::vector<float*> dryPointers_;
};

}  // namespace kbve
