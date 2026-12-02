#pragma once
#include <array>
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
///
/// Les deux pentes (12 et 24 dB par octave) ont chacune leurs filtres, qui tournent en permanence : passer de l'une
/// à l'autre est un fondu de 20 ms entre deux signaux déjà établis, sans clic. Pente tenue, la sortie est celle de
/// cette pente seule, au bit près.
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
    std::array<Filter*, 8> filters() noexcept {
        return {&highPass1_, &highPass2_, &lowPass1_, &lowPass2_, &gentleHighPass_, &gentleLowPass_, &peak_, &shelf_};
    }
    BandFilterParams params_;
    Filter highPass1_, highPass2_, lowPass1_, lowPass2_;  ///< pente de 24 dB par octave (deux étages)
    Filter gentleHighPass_, gentleLowPass_;               ///< pente de 12 dB par octave
    Filter peak_, shelf_;
    SmoothedValue mix_, output_;
    SmoothedValue steep_;  ///< 1 : pente de 24 dB ; 0 : de 12 dB ; entre les deux, le fondu d'une bascule
    int channels_ = 1;
    int maxBlock_ = 512;
    std::vector<float> dry_;         ///< copie du bloc d'entrée, canal par canal
    std::vector<float*> dryPointers_;
    std::vector<float> gentle_;      ///< le bloc filtré par la pente de 12 dB, canal par canal
    std::vector<float*> gentlePointers_;
};

}  // namespace kbve
