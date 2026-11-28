#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <type_traits>

#include "klubbot/Engine.h"

namespace klubbot {

/// Réglage du moteur exposé à l'utilisateur (curseur, case à cocher) : identifiant stable, enregistré dans
/// les presets et par les hôtes ; plage ; unité ; accès à la valeur dans EngineParams. Toutes les valeurs
/// passent en double : un interrupteur vaut 0 ou 1, un entier est arrondi.
struct Parameter {
    enum class Kind { Toggle, Integer, Continuous };
    const char* id;
    Kind kind;
    double min;
    double max;
    const char* unit;  ///< "dB", "Hz", "ms", "st" (demi-tons) ou "" (rapport, 0..1)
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

#define KLUBBOT_PARAMETER(ID, KIND, MIN, MAX, UNIT, FIELD)                                                    \
    Parameter {                                                                                               \
        ID, Parameter::Kind::KIND, MIN, MAX, UNIT,                                                            \
            [](const EngineParams& e) { return static_cast<double>(e.FIELD); },                              \
            [](EngineParams& e, double v) { e.FIELD = detail::fromDouble<decltype(e.FIELD)>(v); }             \
    }

/// Tous les réglages exposés, module par module, dans l'ordre de la chaîne.
inline const std::array<Parameter, 52>& parameters() {
    static const std::array<Parameter, 52> table = {
        KLUBBOT_PARAMETER("pitch.enabled", Toggle, 0, 1, "", pitchEnabled),
        KLUBBOT_PARAMETER("pitch.shift", Continuous, -24, 24, "st", pitch.shiftSemitones),
        KLUBBOT_PARAMETER("pitch.formantFollow", Continuous, 0, 1, "", pitch.formantFollow),
        KLUBBOT_PARAMETER("pitch.formantShift", Continuous, -12, 12, "st", pitch.formantShiftSemitones),
        KLUBBOT_PARAMETER("pitch.mix", Continuous, 0, 1, "", pitch.mix),
        KLUBBOT_PARAMETER("pitch.outputDb", Continuous, -24, 12, "dB", pitch.outputDb),
        KLUBBOT_PARAMETER("correction.enabled", Toggle, 0, 1, "", pitch.correctionEnabled),
        KLUBBOT_PARAMETER("correction.amount", Continuous, 0, 1, "", pitch.correction.amount),
        KLUBBOT_PARAMETER("correction.notes", Integer, 0, 4095, "", pitch.correction.allowedNotes),
        KLUBBOT_PARAMETER("correction.snapMin", Continuous, 0, 1, "st", pitch.correction.snapMinSemitones),
        KLUBBOT_PARAMETER("correction.snapMax", Continuous, 0, 6, "st", pitch.correction.snapMaxSemitones),
        KLUBBOT_PARAMETER("correction.smoothing", Continuous, 0, 200, "ms", pitch.correction.smoothingMs),
        KLUBBOT_PARAMETER("correction.monotone", Integer, -1, 96, "", pitch.correction.monotoneMidi),
        KLUBBOT_PARAMETER("correction.intonation", Continuous, 0, 3, "", pitch.correction.intonation),
        KLUBBOT_PARAMETER("correction.syllableGap", Continuous, 0, 100, "ms", pitch.correction.syllableGapMs),
        KLUBBOT_PARAMETER("compressor.enabled", Toggle, 0, 1, "", compressorEnabled),
        KLUBBOT_PARAMETER("compressor.amount", Continuous, 0, 1, "", compressor.amount),
        KLUBBOT_PARAMETER("filter.enabled", Toggle, 0, 1, "", filterEnabled),
        KLUBBOT_PARAMETER("filter.frequency", Continuous, 20, 1000, "Hz", filter.frequencyHz),
        KLUBBOT_PARAMETER("ringmod.enabled", Toggle, 0, 1, "", ringModulatorEnabled),
        KLUBBOT_PARAMETER("ringmod.frequency", Continuous, 1, 2000, "Hz", ringModulator.frequencyHz),
        KLUBBOT_PARAMETER("ringmod.track", Continuous, 0, 4, "", ringModulator.trackRatio),
        KLUBBOT_PARAMETER("ringmod.bias", Continuous, 0, 1, "", ringModulator.bias),
        KLUBBOT_PARAMETER("ringmod.rectify", Continuous, -1, 1, "", ringModulator.rectify),
        KLUBBOT_PARAMETER("ringmod.spread", Continuous, 0, 1, "", ringModulator.spread),
        KLUBBOT_PARAMETER("ringmod.mix", Continuous, 0, 1, "", ringModulator.mix),
        KLUBBOT_PARAMETER("resonator.enabled", Toggle, 0, 1, "", resonatorEnabled),
        KLUBBOT_PARAMETER("resonator.frequency", Continuous, 20, 2000, "Hz", resonator.frequencyHz),
        KLUBBOT_PARAMETER("resonator.odd", Toggle, 0, 1, "", resonator.oddHarmonics),
        KLUBBOT_PARAMETER("resonator.feedback", Continuous, 0, 0.99, "", resonator.feedback),
        KLUBBOT_PARAMETER("resonator.dry", Continuous, 0, 1, "", resonator.dry),
        KLUBBOT_PARAMETER("resonator.wet", Continuous, 0, 1, "", resonator.wet),
        KLUBBOT_PARAMETER("saturator.enabled", Toggle, 0, 1, "", saturatorEnabled),
        KLUBBOT_PARAMETER("saturator.drive", Continuous, 0, 36, "dB", saturator.driveDb),
        KLUBBOT_PARAMETER("saturator.asymmetry", Continuous, 0, 1, "", saturator.asymmetry),
        KLUBBOT_PARAMETER("saturator.mix", Continuous, 0, 1, "", saturator.mix),
        KLUBBOT_PARAMETER("saturator.outputDb", Continuous, -24, 12, "dB", saturator.outputDb),
        KLUBBOT_PARAMETER("bitcrusher.enabled", Toggle, 0, 1, "", bitcrusherEnabled),
        KLUBBOT_PARAMETER("bitcrusher.rate", Continuous, 500, 48000, "Hz", bitcrusher.rateHz),
        KLUBBOT_PARAMETER("bitcrusher.bits", Continuous, 1, 24, "", bitcrusher.bits),
        KLUBBOT_PARAMETER("bitcrusher.mix", Continuous, 0, 1, "", bitcrusher.mix),
        KLUBBOT_PARAMETER("band.enabled", Toggle, 0, 1, "", bandFilterEnabled),
        KLUBBOT_PARAMETER("band.low", Continuous, 20, 2000, "Hz", bandFilter.lowHz),
        KLUBBOT_PARAMETER("band.high", Continuous, 500, 20000, "Hz", bandFilter.highHz),
        KLUBBOT_PARAMETER("band.steep", Toggle, 0, 1, "", bandFilter.steep),
        KLUBBOT_PARAMETER("band.peakHz", Continuous, 100, 8000, "Hz", bandFilter.peakHz),
        KLUBBOT_PARAMETER("band.peakDb", Continuous, -12, 18, "dB", bandFilter.peakDb),
        KLUBBOT_PARAMETER("band.peakQ", Continuous, 0.3, 8, "", bandFilter.peakQ),
        KLUBBOT_PARAMETER("band.shelfHz", Continuous, 1000, 12000, "Hz", bandFilter.shelfHz),
        KLUBBOT_PARAMETER("band.shelfDb", Continuous, -12, 18, "dB", bandFilter.shelfDb),
        KLUBBOT_PARAMETER("band.mix", Continuous, 0, 1, "", bandFilter.mix),
        KLUBBOT_PARAMETER("band.outputDb", Continuous, -24, 12, "dB", bandFilter.outputDb),
    };
    return table;
}

#undef KLUBBOT_PARAMETER

/// Réglage d'identifiant donné ; nullptr si inconnu.
inline const Parameter* findParameter(const char* id) {
    for (const Parameter& p : parameters())
        if (std::strcmp(p.id, id) == 0) return &p;
    return nullptr;
}

/// Écrit une valeur, ramenée dans la plage du réglage.
inline void setParameter(EngineParams& e, const Parameter& p, double value) {
    p.set(e, std::clamp(value, p.min, p.max));
}

}  // namespace klubbot
