#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "kbve/Engine.h"

namespace kbve {

/// Réglages rapides : trois réglages d'ensemble posés par-dessus le preset, sans le retoucher (ils ne comptent pas
/// dans « modifié » et ne sont pas enregistrés dans le preset). Communs à tous les hôtes : la fenêtre d'OBS, le
/// plugin VST3.
struct QuickSettings {
    double intensity = 100.0;  ///< part de l'effet, en % : 0 = voix d'origine, 100 = preset
    double pitch = 0.0;        ///< décalage de hauteur, en demi-tons, ajouté à la transposition du preset
    double volume = 0.0;       ///< volume de sortie, en dB
};

/// Plage d'un réglage rapide : identifiant texte (réglages d'OBS, état d'un hôte), numéro (parmi les numéros 1 à 99
/// réservés aux hôtes, voir Parameters.h), bornes, pas, valeur neutre.
struct QuickRange {
    const char* id;
    std::uint32_t number;
    double min;
    double max;
    double step;
    double neutral;
};

inline constexpr QuickRange kQuickIntensity{"quick.intensity", 1, 0.0, 100.0, 1.0, 100.0};
inline constexpr QuickRange kQuickPitch{"quick.pitch", 2, -12.0, 12.0, 0.5, 0.0};
inline constexpr QuickRange kQuickVolume{"quick.volume", 3, -24.0, 12.0, 0.5, 0.0};

/// Réglages envoyés au moteur : ceux du preset (éventuellement retouchés), plus les réglages rapides. Un décalage de
/// hauteur sur un preset sans module de hauteur l'allume en simple transposition (formants gardés, sans correction).
/// Nombre de pas d'un réglage rapide (100 pour l'intensité, de 1 en 1).
inline int quickStepCount(const QuickRange& r) { return static_cast<int>(std::lround((r.max - r.min) / r.step)); }

/// Position normalisée (0 à 1) d'un réglage rapide, linéaire.
inline double quickToNormalized(const QuickRange& r, double value) {
    return (std::clamp(value, r.min, r.max) - r.min) / (r.max - r.min);
}

/// Valeur d'une position normalisée, arrondie au pas du réglage.
inline double quickFromNormalized(const QuickRange& r, double normalized) {
    const double steps = static_cast<double>(quickStepCount(r));
    return std::clamp(r.min + std::round(std::clamp(normalized, 0.0, 1.0) * steps) * r.step, r.min, r.max);
}

inline EngineParams withQuickSettings(EngineParams e, const QuickSettings& q) {
    // Valeur non finie (NaN, infini) : la valeur neutre.
    const auto finite = [](double v, const QuickRange& r) { return std::isfinite(v) ? std::clamp(v, r.min, r.max) : r.neutral; };
    const double shift = finite(q.pitch, kQuickPitch);
    if (std::fabs(shift) > 1e-9) {
        if (!e.pitchEnabled) {
            e.pitchEnabled = true;
            e.pitch.correctionEnabled = false;
            e.pitch.mix = 1.0;
            e.pitch.shiftSemitones = 0.0;
            e.pitch.formantFollow = 0.0;
            e.pitch.formantShiftSemitones = 0.0;
        }
        e.pitch.shiftSemitones = std::clamp(e.pitch.shiftSemitones + shift, -24.0, 24.0);
    }
    e.master.mix = finite(q.intensity, kQuickIntensity) / 100.0;
    e.master.outputDb = finite(q.volume, kQuickVolume);
    return e;
}

}  // namespace kbve
