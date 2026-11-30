#pragma once
#include <cstddef>
#include <vector>

#include "kbve/util/Biquad.h"

namespace kbve {

/// Estimation de la hauteur d'une voix par la méthode YIN (de Cheveigné et Kawahara, 2002).
///
/// Le signal mono est filtré (passe-bas) puis décimé vers ~11 kHz : assez pour la fondamentale d'une
/// voix, quatre fois moins de calcul. Toutes les `hop` entrées, la dernière fenêtre est analysée et une
/// estimation datée est produite : instant du centre de la fenêtre, période en échantillons d'entrée,
/// voisé ou non. Aucune allocation après prepare().
class PitchDetector {
public:
    struct Estimate {
        bool voiced = false;
        double periodSamples = 0.0;  ///< période, en échantillons d'entrée (0 si non voisé)
        long long centerTime = 0;    ///< instant (échantillon d'entrée) au centre de la fenêtre analysée
    };

    /// minHz / maxHz : plage de fondamentales cherchées ; hopSamples : écart entre deux estimations.
    void prepare(double sampleRate, double minHz, double maxHz, int hopSamples);
    void reset() noexcept;

    /// Reçoit l'échantillon d'entrée de l'instant `time`. Renvoie true si une estimation vient d'être produite.
    bool push(float x, long long time, Estimate& out) noexcept;

private:
    void analyze(long long time, Estimate& out) noexcept;

    int decimation_ = 4;
    int hop_ = 128;
    int window_ = 132;  ///< longueur de la fenêtre d'analyse (échantillons décimés)
    int tauMin_ = 12;   ///< plus petite période cherchée (échantillons décimés)
    int tauMax_ = 130;  ///< plus grande période cherchée (échantillons décimés)
    Biquad lowPass1_, lowPass2_;
    std::vector<float> ring_;    ///< signal décimé
    std::vector<double> yin_;    ///< fonction YIN normalisée, par période
    std::vector<double> span_;   ///< plage analysée, recopiée d'un seul tenant (boucles sans index circulaire)
    std::size_t mask_ = 0;
    std::size_t written_ = 0;    ///< échantillons décimés écrits
    int phase_ = 0;              ///< position dans la décimation
    long long received_ = 0;     ///< échantillons d'entrée reçus
};

}  // namespace kbve
