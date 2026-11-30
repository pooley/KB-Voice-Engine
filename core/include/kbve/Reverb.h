#pragma once
#include <array>
#include <vector>

#include "kbve/Module.h"
#include "kbve/util/FractionalDelay.h"
#include "kbve/util/SmoothedValue.h"

namespace kbve {

/// Réglages de la réverbération.
struct ReverbParams {
    double size = 0.5;          ///< 0..1 : taille de la pièce (petite salle → grand hall)
    double decaySeconds = 1.5;  ///< 0,2..10 s : durée de la réverbération (extinction de 60 dB, dans le grave)
    double toneHz = 6000.0;     ///< 1000..20000 Hz : au-dessus, les aigus s'éteignent plus vite (pièce plus sourde)
    double preDelayMs = 20.0;   ///< 0..200 ms : silence avant les premières réflexions (pièce plus vaste)
    double mix = 0.25;          ///< 0..1 : niveau de la réverbération, ajoutée à la voix (qui reste entière)
};

/// Réverbération : la voix prolongée par les réflexions d'une pièce, de plus en plus denses, qui s'éteignent peu à
/// peu (les aigus d'abord).
///
/// - Canaux mélangés, passe-haut à 120 Hz (le grave ne s'accumule pas), pré-délai, puis quatre filtres passe-tout
///   en série qui épaississent les premières réflexions.
/// - Réseau de huit lignes à retard qui se renvoient le son par une matrice de Householder (sans perte) : chaque
///   ligne a son gain d'extinction, calculé pour la durée réglée, et un passe-bas (les aigus s'éteignent plus vite).
/// - Sortie stéréo : deux combinaisons différentes des lignes, décorrélées. La voix reste entière, la réverbération
///   s'y ajoute à son niveau ; niveau nul : la voix passe telle quelle, au bit près.
/// - Taille et pré-délai glissent (lignes lues à retard fractionnaire) : les changer ne fait pas de clic.
/// - Sans latence ; un silence reste un silence.
class Reverb final : public Module {
public:
    const char* id() const noexcept override { return "reverb"; }
    static constexpr int kLines = 8;
    static constexpr double kMaxPreDelayMs = 200.0;

    void setParams(const ReverbParams& params) noexcept;

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(float* const* channels, int numChannels, int numFrames) noexcept override;

private:
    /// Coupé (niveau à zéro, lissage terminé), le module laisse passer la voix sans calculer. Il repart de
    /// son état de départ quand on le rallume, sous la montée du dosage (restart : tout sauf le dosage).
    void restart() noexcept;
    /// Filtre passe-tout de Schroeder (retard entier), pour la diffusion d'entrée.
    struct Allpass {
        std::vector<float> buffer;
        std::size_t position = 0;
        float process(float x, float g) noexcept;
    };
    void updateLines() noexcept;  ///< longueurs et gains des lignes, d'après la taille et la durée lissées

    ReverbParams params_;
    double sampleRate_ = 44100.0;
    SmoothedValue size_, decay_, tone_, preDelay_, mix_;
    FractionalDelay preDelayLine_;
    std::array<Allpass, 4> diffusers_;
    std::array<FractionalDelay, kLines> lines_;
    std::array<double, kLines> length_{};  ///< longueur de chaque ligne, en échantillons
    std::array<float, kLines> gain_{};     ///< gain d'extinction de chaque ligne par passage
    std::array<float, kLines> damp_{};     ///< état du passe-bas de chaque ligne
    float inputHigh_ = 0.0f;               ///< état du passe-haut d'entrée
    float highCoeff_ = 0.0f;
    int countdown_ = 0;                    ///< échantillons avant la prochaine mise à jour des lignes
    double linesSize_ = 0.0, linesDecay_ = 0.0;  ///< taille et durée du dernier calcul des lignes
};

}  // namespace kbve
