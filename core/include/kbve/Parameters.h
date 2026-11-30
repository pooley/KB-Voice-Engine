#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <type_traits>

#include "kbve/Engine.h"

namespace kbve {

/// Réglage du moteur exposé à l'utilisateur (curseur, case à cocher) : identifiant stable, enregistré dans
/// les presets et par les hôtes ; plage ; unité ; accès à la valeur dans EngineParams. Toutes les valeurs
/// passent en double : un interrupteur vaut 0 ou 1, un entier est arrondi.
struct Parameter {
    enum class Kind { Toggle, Integer, Continuous };
    const char* id;
    Kind kind;
    double min;
    double max;
    const char* unit;  ///< "dB", "Hz", "ms", "s", "st" (demi-tons) ou "" (rapport, 0..1)
    double (*get)(const EngineParams&);
    void (*set)(EngineParams&, double);
};

namespace detail {
template <typename T>
T fromDouble(double v) {
    if constexpr (std::is_same_v<T, bool>) return v >= 0.5;
    else if constexpr (std::is_integral_v<T>) return static_cast<T>(std::lround(v));
    else return static_cast<T>(v);
}
}  // namespace detail

#define KBVE_PARAMETER(ID, KIND, MIN, MAX, UNIT, FIELD)                                                    \
    Parameter {                                                                                               \
        ID, Parameter::Kind::KIND, MIN, MAX, UNIT,                                                            \
            [](const EngineParams& e) { return static_cast<double>(e.FIELD); },                              \
            [](EngineParams& e, double v) { e.FIELD = detail::fromDouble<decltype(e.FIELD)>(v); }             \
    }

/// Tous les réglages exposés, module par module, dans l'ordre de la chaîne (celui du registre, Modules.h). La taille
/// de la table vient de la liste elle-même : rien à tenir à jour à la main.
inline const auto& parameters() {
    static const std::array table{
        KBVE_PARAMETER("pitch.enabled", Toggle, 0, 1, "", pitchEnabled),
        KBVE_PARAMETER("pitch.shift", Continuous, -24, 24, "st", pitch.shiftSemitones),
        KBVE_PARAMETER("pitch.formantFollow", Continuous, 0, 1, "", pitch.formantFollow),
        KBVE_PARAMETER("pitch.formantShift", Continuous, -12, 12, "st", pitch.formantShiftSemitones),
        KBVE_PARAMETER("pitch.mix", Continuous, 0, 1, "", pitch.mix),
        KBVE_PARAMETER("pitch.outputDb", Continuous, -24, 12, "dB", pitch.outputDb),
        KBVE_PARAMETER("correction.enabled", Toggle, 0, 1, "", pitch.correctionEnabled),
        KBVE_PARAMETER("correction.amount", Continuous, 0, 1, "", pitch.correction.amount),
        KBVE_PARAMETER("correction.notes", Integer, 0, 4095, "", pitch.correction.allowedNotes),
        KBVE_PARAMETER("correction.snapMin", Continuous, 0, 1, "st", pitch.correction.snapMinSemitones),
        KBVE_PARAMETER("correction.snapMax", Continuous, 0, 6, "st", pitch.correction.snapMaxSemitones),
        KBVE_PARAMETER("correction.smoothing", Continuous, 0, 200, "ms", pitch.correction.smoothingMs),
        KBVE_PARAMETER("correction.monotone", Integer, -1, 96, "", pitch.correction.monotoneMidi),
        KBVE_PARAMETER("correction.intonation", Continuous, 0, 3, "", pitch.correction.intonation),
        KBVE_PARAMETER("correction.syllableGap", Continuous, 0, 100, "ms", pitch.correction.syllableGapMs),
        KBVE_PARAMETER("compressor.enabled", Toggle, 0, 1, "", compressorEnabled),
        KBVE_PARAMETER("compressor.amount", Continuous, 0, 1, "", compressor.amount),
        KBVE_PARAMETER("compressor.threshold", Continuous, -60, 0, "dB", compressor.thresholdDb),
        KBVE_PARAMETER("compressor.ratio", Continuous, 1, 20, "", compressor.ratio),
        KBVE_PARAMETER("compressor.attack", Continuous, 1, 100, "ms", compressor.classicAttackMs),
        KBVE_PARAMETER("compressor.release", Continuous, 10, 1000, "ms", compressor.classicReleaseMs),
        KBVE_PARAMETER("compressor.makeup", Continuous, 0, 24, "dB", compressor.makeupDb),
        KBVE_PARAMETER("filter.enabled", Toggle, 0, 1, "", filterEnabled),
        KBVE_PARAMETER("filter.frequency", Continuous, 20, 1000, "Hz", filter.frequencyHz),
        KBVE_PARAMETER("ringmod.enabled", Toggle, 0, 1, "", ringModulatorEnabled),
        KBVE_PARAMETER("ringmod.frequency", Continuous, 1, 2000, "Hz", ringModulator.frequencyHz),
        KBVE_PARAMETER("ringmod.track", Continuous, 0, 4, "", ringModulator.trackRatio),
        KBVE_PARAMETER("ringmod.bias", Continuous, 0, 1, "", ringModulator.bias),
        KBVE_PARAMETER("ringmod.rectify", Continuous, -1, 1, "", ringModulator.rectify),
        KBVE_PARAMETER("ringmod.spread", Continuous, 0, 1, "", ringModulator.spread),
        KBVE_PARAMETER("ringmod.mix", Continuous, 0, 1, "", ringModulator.mix),
        KBVE_PARAMETER("resonator.enabled", Toggle, 0, 1, "", resonatorEnabled),
        KBVE_PARAMETER("resonator.frequency", Continuous, 20, 2000, "Hz", resonator.frequencyHz),
        KBVE_PARAMETER("resonator.odd", Toggle, 0, 1, "", resonator.oddHarmonics),
        KBVE_PARAMETER("resonator.feedback", Continuous, 0, 0.99, "", resonator.feedback),
        KBVE_PARAMETER("resonator.dry", Continuous, 0, 1, "", resonator.dry),
        KBVE_PARAMETER("resonator.wet", Continuous, 0, 1, "", resonator.wet),
        KBVE_PARAMETER("saturator.enabled", Toggle, 0, 1, "", saturatorEnabled),
        KBVE_PARAMETER("saturator.drive", Continuous, 0, 36, "dB", saturator.driveDb),
        KBVE_PARAMETER("saturator.asymmetry", Continuous, 0, 1, "", saturator.asymmetry),
        KBVE_PARAMETER("saturator.mix", Continuous, 0, 1, "", saturator.mix),
        KBVE_PARAMETER("saturator.outputDb", Continuous, -24, 12, "dB", saturator.outputDb),
        KBVE_PARAMETER("bitcrusher.enabled", Toggle, 0, 1, "", bitcrusherEnabled),
        KBVE_PARAMETER("bitcrusher.rate", Continuous, 500, 48000, "Hz", bitcrusher.rateHz),
        KBVE_PARAMETER("bitcrusher.bits", Continuous, 1, 24, "", bitcrusher.bits),
        KBVE_PARAMETER("bitcrusher.mix", Continuous, 0, 1, "", bitcrusher.mix),
        KBVE_PARAMETER("band.enabled", Toggle, 0, 1, "", bandFilterEnabled),
        KBVE_PARAMETER("band.low", Continuous, 20, 2000, "Hz", bandFilter.lowHz),
        KBVE_PARAMETER("band.high", Continuous, 500, 20000, "Hz", bandFilter.highHz),
        KBVE_PARAMETER("band.steep", Toggle, 0, 1, "", bandFilter.steep),
        KBVE_PARAMETER("band.peakHz", Continuous, 100, 8000, "Hz", bandFilter.peakHz),
        KBVE_PARAMETER("band.peakDb", Continuous, -12, 18, "dB", bandFilter.peakDb),
        KBVE_PARAMETER("band.peakQ", Continuous, 0.3, 8, "", bandFilter.peakQ),
        KBVE_PARAMETER("band.shelfHz", Continuous, 1000, 12000, "Hz", bandFilter.shelfHz),
        KBVE_PARAMETER("band.shelfDb", Continuous, -12, 18, "dB", bandFilter.shelfDb),
        KBVE_PARAMETER("band.mix", Continuous, 0, 1, "", bandFilter.mix),
        KBVE_PARAMETER("band.outputDb", Continuous, -24, 12, "dB", bandFilter.outputDb),
        KBVE_PARAMETER("deesser.enabled", Toggle, 0, 1, "", deEsserEnabled),
        KBVE_PARAMETER("deesser.frequency", Continuous, 2000, 12000, "Hz", deEsser.frequencyHz),
        KBVE_PARAMETER("deesser.threshold", Continuous, -60, 0, "dB", deEsser.thresholdDb),
        KBVE_PARAMETER("deesser.range", Continuous, 0, 24, "dB", deEsser.rangeDb),
        KBVE_PARAMETER("delay.enabled", Toggle, 0, 1, "", delayEnabled),
        KBVE_PARAMETER("delay.time", Continuous, 20, 2000, "ms", delay.timeMs),
        KBVE_PARAMETER("delay.feedback", Continuous, 0, 0.95, "", delay.feedback),
        KBVE_PARAMETER("delay.tone", Continuous, 500, 20000, "Hz", delay.toneHz),
        KBVE_PARAMETER("delay.pingPong", Toggle, 0, 1, "", delay.pingPong),
        KBVE_PARAMETER("delay.mix", Continuous, 0, 1, "", delay.mix),
        KBVE_PARAMETER("reverb.enabled", Toggle, 0, 1, "", reverbEnabled),
        KBVE_PARAMETER("reverb.size", Continuous, 0, 1, "", reverb.size),
        KBVE_PARAMETER("reverb.decay", Continuous, 0.2, 10, "s", reverb.decaySeconds),
        KBVE_PARAMETER("reverb.tone", Continuous, 1000, 20000, "Hz", reverb.toneHz),
        KBVE_PARAMETER("reverb.predelay", Continuous, 0, 200, "ms", reverb.preDelayMs),
        KBVE_PARAMETER("reverb.mix", Continuous, 0, 1, "", reverb.mix),
    };
    return table;
}

#undef KBVE_PARAMETER

/// Les deux jeux de réglages ont-ils les mêmes valeurs dans la table (à `tolerance` près) ? C'est ce que les hôtes
/// appellent « modifié », et ce sur quoi les vues décident de recalculer.
inline bool sameParameters(const EngineParams& a, const EngineParams& b, double tolerance = 0.0) {
    for (const Parameter& p : parameters())
        if (!(std::fabs(p.get(a) - p.get(b)) <= tolerance)) return false;
    return true;
}

/// Réglage d'identifiant donné ; nullptr si inconnu.
inline const Parameter* findParameter(const char* id) {
    for (const Parameter& p : parameters())
        if (std::strcmp(p.id, id) == 0) return &p;
    return nullptr;
}

/// Réglages pour entendre ou mesurer un seul module : tous les autres coupés par leur réglage « <module>.enabled » (la
/// table fait foi : un module ajouté plus tard est coupé lui aussi), réglages d'ensemble (intensité, volume) au neutre.
/// Le module gardé reste tel qu'il est réglé (coupé s'il l'était).
inline EngineParams soloModule(const EngineParams& e, const char* module) {
    EngineParams out = e;
    const std::size_t n = std::strlen(module);
    for (const Parameter& p : parameters()) {
        const char* dot = std::strchr(p.id, '.');
        if (dot == nullptr || std::strcmp(dot, ".enabled") != 0) continue;
        const bool mine = static_cast<std::size_t>(dot - p.id) == n && std::strncmp(p.id, module, n) == 0;
        if (!mine) p.set(out, 0.0);
    }
    out.master = MasterParams{};
    return out;
}

/// Écrit une valeur, ramenée dans la plage du réglage. Une valeur non finie (NaN, infini) est ignorée : le réglage
/// garde sa valeur.
inline void setParameter(EngineParams& e, const Parameter& p, double value) {
    if (!std::isfinite(value)) return;
    p.set(e, std::clamp(value, p.min, p.max));
}

}  // namespace kbve
