#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>

#include "kbve/Engine.h"

namespace kbve {

/// Réglage du moteur exposé à l'utilisateur (curseur, case à cocher) : identifiant stable, enregistré dans
/// les presets et par les hôtes ; plage ; unité ; accès à la valeur dans EngineParams. Toutes les valeurs
/// passent en double : un interrupteur vaut 0 ou 1, un entier est arrondi.
///
/// Deux identifiants, stables tous les deux : le texte (« pitch.shift »), dans les fichiers de presets et les réglages
/// d'OBS ; le numéro, pour les hôtes qui enregistrent l'automatisation par numéro (VST3). Numéros : une centaine par
/// module, dans l'ordre de la chaîne (hauteur 100, correction 110, compresseur 200… réverbération 1100) ; 1 à 99
/// réservés aux réglages propres à un hôte (réglages rapides, contournement). Un numéro ne change jamais et n'est
/// jamais réutilisé : la liste est figée par un test (tests/parameter_ids.inc). Un identifiant texte renommé garde
/// son ancien nom dans la table d'alias (plus bas), lu mais jamais écrit.
struct Parameter {
    enum class Kind { Toggle, Integer, Continuous };
    const char* id;
    std::uint32_t number;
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

#define KBVE_PARAMETER(NUMBER, ID, KIND, MIN, MAX, UNIT, FIELD)                                            \
    Parameter {                                                                                               \
        ID, NUMBER, Parameter::Kind::KIND, MIN, MAX, UNIT,                                                    \
            [](const EngineParams& e) { return static_cast<double>(e.FIELD); },                              \
            [](EngineParams& e, double v) { e.FIELD = detail::fromDouble<decltype(e.FIELD)>(v); }             \
    }

/// Tous les réglages exposés, module par module, dans l'ordre de la chaîne (celui du registre, Modules.h). La taille
/// de la table vient de la liste elle-même : rien à tenir à jour à la main.
inline const auto& parameters() {
    static const std::array table{
        KBVE_PARAMETER(100, "pitch.enabled", Toggle, 0, 1, "", pitchEnabled),
        KBVE_PARAMETER(101, "pitch.shift", Continuous, -24, 24, "st", pitch.shiftSemitones),
        KBVE_PARAMETER(102, "pitch.formantFollow", Continuous, 0, 1, "", pitch.formantFollow),
        KBVE_PARAMETER(103, "pitch.formantShift", Continuous, -12, 12, "st", pitch.formantShiftSemitones),
        KBVE_PARAMETER(104, "pitch.mix", Continuous, 0, 1, "", pitch.mix),
        KBVE_PARAMETER(105, "pitch.outputDb", Continuous, -24, 12, "dB", pitch.outputDb),
        KBVE_PARAMETER(110, "correction.enabled", Toggle, 0, 1, "", pitch.correctionEnabled),
        KBVE_PARAMETER(111, "correction.amount", Continuous, 0, 1, "", pitch.correction.amount),
        KBVE_PARAMETER(112, "correction.notes", Integer, 0, 4095, "", pitch.correction.allowedNotes),
        KBVE_PARAMETER(113, "correction.snapMin", Continuous, 0, 1, "st", pitch.correction.snapMinSemitones),
        KBVE_PARAMETER(114, "correction.snapMax", Continuous, 0, 6, "st", pitch.correction.snapMaxSemitones),
        KBVE_PARAMETER(115, "correction.smoothing", Continuous, 0, 200, "ms", pitch.correction.smoothingMs),
        KBVE_PARAMETER(116, "correction.monotone", Integer, -1, 96, "", pitch.correction.monotoneMidi),
        KBVE_PARAMETER(117, "correction.intonation", Continuous, 0, 3, "", pitch.correction.intonation),
        KBVE_PARAMETER(118, "correction.syllableGap", Continuous, 0, 100, "ms", pitch.correction.syllableGapMs),
        KBVE_PARAMETER(200, "compressor.enabled", Toggle, 0, 1, "", compressorEnabled),
        KBVE_PARAMETER(201, "compressor.amount", Continuous, 0, 1, "", compressor.amount),
        KBVE_PARAMETER(202, "compressor.threshold", Continuous, -60, 0, "dB", compressor.thresholdDb),
        KBVE_PARAMETER(203, "compressor.ratio", Continuous, 1, 20, "", compressor.ratio),
        KBVE_PARAMETER(204, "compressor.attack", Continuous, 1, 100, "ms", compressor.classicAttackMs),
        KBVE_PARAMETER(205, "compressor.release", Continuous, 10, 1000, "ms", compressor.classicReleaseMs),
        KBVE_PARAMETER(206, "compressor.makeup", Continuous, 0, 24, "dB", compressor.makeupDb),
        KBVE_PARAMETER(300, "filter.enabled", Toggle, 0, 1, "", filterEnabled),
        KBVE_PARAMETER(301, "filter.frequency", Continuous, 20, 1000, "Hz", filter.frequencyHz),
        KBVE_PARAMETER(400, "ringmod.enabled", Toggle, 0, 1, "", ringModulatorEnabled),
        KBVE_PARAMETER(401, "ringmod.frequency", Continuous, 1, 2000, "Hz", ringModulator.frequencyHz),
        KBVE_PARAMETER(402, "ringmod.track", Continuous, 0, 4, "", ringModulator.trackRatio),
        KBVE_PARAMETER(403, "ringmod.bias", Continuous, 0, 1, "", ringModulator.bias),
        KBVE_PARAMETER(404, "ringmod.rectify", Continuous, -1, 1, "", ringModulator.rectify),
        KBVE_PARAMETER(405, "ringmod.spread", Continuous, 0, 1, "", ringModulator.spread),
        KBVE_PARAMETER(406, "ringmod.mix", Continuous, 0, 1, "", ringModulator.mix),
        KBVE_PARAMETER(500, "resonator.enabled", Toggle, 0, 1, "", resonatorEnabled),
        KBVE_PARAMETER(501, "resonator.frequency", Continuous, 20, 2000, "Hz", resonator.frequencyHz),
        KBVE_PARAMETER(502, "resonator.odd", Toggle, 0, 1, "", resonator.oddHarmonics),
        KBVE_PARAMETER(503, "resonator.feedback", Continuous, 0, 0.99, "", resonator.feedback),
        KBVE_PARAMETER(504, "resonator.dry", Continuous, 0, 1, "", resonator.dry),
        KBVE_PARAMETER(505, "resonator.wet", Continuous, 0, 1, "", resonator.wet),
        KBVE_PARAMETER(600, "saturator.enabled", Toggle, 0, 1, "", saturatorEnabled),
        KBVE_PARAMETER(601, "saturator.drive", Continuous, 0, 36, "dB", saturator.driveDb),
        KBVE_PARAMETER(602, "saturator.asymmetry", Continuous, 0, 1, "", saturator.asymmetry),
        KBVE_PARAMETER(603, "saturator.mix", Continuous, 0, 1, "", saturator.mix),
        KBVE_PARAMETER(604, "saturator.outputDb", Continuous, -24, 12, "dB", saturator.outputDb),
        KBVE_PARAMETER(700, "bitcrusher.enabled", Toggle, 0, 1, "", bitcrusherEnabled),
        KBVE_PARAMETER(701, "bitcrusher.rate", Continuous, 500, 48000, "Hz", bitcrusher.rateHz),
        KBVE_PARAMETER(702, "bitcrusher.bits", Continuous, 1, 24, "", bitcrusher.bits),
        KBVE_PARAMETER(703, "bitcrusher.mix", Continuous, 0, 1, "", bitcrusher.mix),
        KBVE_PARAMETER(800, "band.enabled", Toggle, 0, 1, "", bandFilterEnabled),
        KBVE_PARAMETER(801, "band.low", Continuous, 20, 2000, "Hz", bandFilter.lowHz),
        KBVE_PARAMETER(802, "band.high", Continuous, 500, 20000, "Hz", bandFilter.highHz),
        KBVE_PARAMETER(803, "band.steep", Toggle, 0, 1, "", bandFilter.steep),
        KBVE_PARAMETER(804, "band.peakHz", Continuous, 100, 8000, "Hz", bandFilter.peakHz),
        KBVE_PARAMETER(805, "band.peakDb", Continuous, -12, 18, "dB", bandFilter.peakDb),
        KBVE_PARAMETER(806, "band.peakQ", Continuous, 0.3, 8, "", bandFilter.peakQ),
        KBVE_PARAMETER(807, "band.shelfHz", Continuous, 1000, 12000, "Hz", bandFilter.shelfHz),
        KBVE_PARAMETER(808, "band.shelfDb", Continuous, -12, 18, "dB", bandFilter.shelfDb),
        KBVE_PARAMETER(809, "band.mix", Continuous, 0, 1, "", bandFilter.mix),
        KBVE_PARAMETER(810, "band.outputDb", Continuous, -24, 12, "dB", bandFilter.outputDb),
        KBVE_PARAMETER(900, "deesser.enabled", Toggle, 0, 1, "", deEsserEnabled),
        KBVE_PARAMETER(901, "deesser.frequency", Continuous, 2000, 12000, "Hz", deEsser.frequencyHz),
        KBVE_PARAMETER(902, "deesser.threshold", Continuous, -60, 0, "dB", deEsser.thresholdDb),
        KBVE_PARAMETER(903, "deesser.range", Continuous, 0, 24, "dB", deEsser.rangeDb),
        KBVE_PARAMETER(1000, "delay.enabled", Toggle, 0, 1, "", delayEnabled),
        KBVE_PARAMETER(1001, "delay.time", Continuous, 20, 2000, "ms", delay.timeMs),
        KBVE_PARAMETER(1002, "delay.feedback", Continuous, 0, 0.95, "", delay.feedback),
        KBVE_PARAMETER(1003, "delay.tone", Continuous, 500, 20000, "Hz", delay.toneHz),
        KBVE_PARAMETER(1004, "delay.pingPong", Toggle, 0, 1, "", delay.pingPong),
        KBVE_PARAMETER(1005, "delay.mix", Continuous, 0, 1, "", delay.mix),
        KBVE_PARAMETER(1100, "reverb.enabled", Toggle, 0, 1, "", reverbEnabled),
        KBVE_PARAMETER(1101, "reverb.size", Continuous, 0, 1, "", reverb.size),
        KBVE_PARAMETER(1102, "reverb.decay", Continuous, 0.2, 10, "s", reverb.decaySeconds),
        KBVE_PARAMETER(1103, "reverb.tone", Continuous, 1000, 20000, "Hz", reverb.toneHz),
        KBVE_PARAMETER(1104, "reverb.predelay", Continuous, 0, 200, "ms", reverb.preDelayMs),
        KBVE_PARAMETER(1105, "reverb.mix", Continuous, 0, 1, "", reverb.mix),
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

/// Réglage de numéro donné ; nullptr si inconnu.
inline const Parameter* findParameterByNumber(std::uint32_t number) {
    for (const Parameter& p : parameters())
        if (p.number == number) return &p;
    return nullptr;
}

/// Identifiant texte renommé : l'ancien nom reste lu (fichiers de presets, réglages enregistrés par un hôte), mais
/// n'est jamais écrit. Le numéro du réglage, lui, ne change pas.
struct ParameterAlias {
    const char* oldId;
    const char* id;
};

/// Anciens identifiants des réglages renommés, dans l'ordre des renommages. Vide tant qu'aucun ne l'a été.
inline constexpr std::array<ParameterAlias, 0> kParameterAliases{};

/// Identifiant actuel d'un identifiant peut-être ancien (renommages successifs suivis, au plus un par alias) ;
/// l'identifiant lui-même s'il n'a pas d'alias.
inline const char* currentParameterId(const char* id, const ParameterAlias* aliases, std::size_t count) {
    for (std::size_t hop = 0; hop < count; ++hop) {
        const ParameterAlias* found = nullptr;
        for (std::size_t k = 0; k < count && found == nullptr; ++k)
            if (std::strcmp(aliases[k].oldId, id) == 0) found = &aliases[k];
        if (found == nullptr) break;
        id = found->id;
    }
    return id;
}

/// Réglage d'identifiant donné, ancien identifiant compris (kParameterAliases) ; nullptr si inconnu.
inline const Parameter* findParameterOrAlias(const char* id) {
    return findParameter(currentParameterId(id, kParameterAliases.data(), kParameterAliases.size()));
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
