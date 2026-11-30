#pragma once
#include <iterator>
#include <string>

#include "kbve/EngineParams.h"

namespace kbve {

/// Un module de la chaîne : son identifiant (le préfixe de ses réglages dans la table, « pitch », « deesser »…) et
/// son interrupteur dans les réglages complets.
struct ModuleInfo {
    const char* id;
    bool EngineParams::*enabled;
};

/// Les modules, dans l'ordre de la chaîne : la seule liste. Le moteur (ordre de traitement, étages), les vues (étage
/// lu par chacune, pastilles de la vue Preset), les hôtes (liste des vues) et la CLI en dérivent ; un test vérifie que
/// la chaîne du moteur suit cet ordre. Les réglages « correction. » appartiennent au module de hauteur.
inline constexpr ModuleInfo kModules[] = {
    {"pitch", &EngineParams::pitchEnabled},
    {"compressor", &EngineParams::compressorEnabled},
    {"filter", &EngineParams::filterEnabled},
    {"ringmod", &EngineParams::ringModulatorEnabled},
    {"resonator", &EngineParams::resonatorEnabled},
    {"saturator", &EngineParams::saturatorEnabled},
    {"bitcrusher", &EngineParams::bitcrusherEnabled},
    {"band", &EngineParams::bandFilterEnabled},
    {"deesser", &EngineParams::deEsserEnabled},
    {"delay", &EngineParams::delayEnabled},
    {"reverb", &EngineParams::reverbEnabled},
};
inline constexpr int kModuleCount = static_cast<int>(std::size(kModules));

namespace detail {
constexpr bool sameText(const char* a, const char* b) {
    while (*a != '\0' && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}
}  // namespace detail

/// Étage d'un module dans Engine::processStages : sa sortie est l'étage stageOf(id) (1..kModuleCount), son entrée
/// l'étage précédent (0 : l'entrée du moteur). « correction » donne l'étage de la hauteur ; 0 pour un module inconnu.
constexpr int stageOf(const char* id) {
    if (detail::sameText(id, "correction")) return 1;
    for (int k = 0; k < kModuleCount; ++k)
        if (detail::sameText(kModules[k].id, id)) return k + 1;
    return 0;
}

/// Module d'identifiant donné ; nullptr s'il n'existe pas.
inline const ModuleInfo* findModule(const char* id) {
    for (const ModuleInfo& m : kModules)
        if (detail::sameText(m.id, id)) return &m;
    return nullptr;
}

/// Module d'un réglage : « pitch » pour « pitch.shift », « correction » pour « correction.amount ».
inline std::string moduleOf(const char* parameterId) {
    const std::string s = parameterId;
    return s.substr(0, s.find('.'));
}

}  // namespace kbve
