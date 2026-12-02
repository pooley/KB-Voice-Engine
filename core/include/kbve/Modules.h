#pragma once
#include <iterator>
#include <string>

#include "kbve/EngineParams.h"

namespace kbve {

/// Un module de la chaîne : son identifiant (le préfixe de ses réglages dans la table, « pitch », « deesser »…), son
/// interrupteur dans les réglages complets, et son nom affiché. Les noms sont en anglais dans toutes les langues (des
/// noms d'effets que tout le monde connaît) : ce ne sont pas des textes traduits ; la phrase qui explique un module,
/// elle, l'est. Le nom court sert là où la place manque (touches de la chaîne).
struct ModuleInfo {
    const char* id;
    bool EngineParams::*enabled;
    const char* name;
    const char* shortName;
};

/// Les modules, dans l'ordre de la chaîne : la seule liste. Le moteur (ordre de traitement, étages), les vues (étage
/// lu par chacune, pastilles de la vue Preset), les hôtes (liste des vues) et la CLI en dérivent ; un test vérifie que
/// la chaîne du moteur suit cet ordre. Les réglages « correction. » appartiennent au module de hauteur.
inline constexpr ModuleInfo kModules[] = {
    {"pitch", &EngineParams::pitchEnabled, "Pitch & Correction", "Pitch"},
    {"compressor", &EngineParams::compressorEnabled, "Compressor", "Comp"},
    {"filter", &EngineParams::filterEnabled, "Low Cut", "Low Cut"},
    {"ringmod", &EngineParams::ringModulatorEnabled, "Ring Modulator", "Ring Mod"},
    {"resonator", &EngineParams::resonatorEnabled, "Resonator", "Resonator"},
    {"saturator", &EngineParams::saturatorEnabled, "Saturator", "Saturator"},
    {"bitcrusher", &EngineParams::bitcrusherEnabled, "Bitcrusher", "Bitcrusher"},
    {"band", &EngineParams::bandFilterEnabled, "Band Filter", "Band"},
    {"deesser", &EngineParams::deEsserEnabled, "De-esser", "De-esser"},
    {"delay", &EngineParams::delayEnabled, "Delay", "Delay"},
    {"reverb", &EngineParams::reverbEnabled, "Reverb", "Reverb"},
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

/// Nom affiché du module dont `toggleId` est l'interrupteur (« ringmod.enabled » → « Ring Modulator ») ; nullptr si
/// ce n'est pas l'interrupteur d'un module (« correction.enabled » est un réglage du module de hauteur).
inline const char* moduleNameOfToggle(const char* toggleId) {
    for (const ModuleInfo& m : kModules) {
        const char* a = m.id;
        const char* b = toggleId;
        while (*a != '\0' && *a == *b) {
            ++a;
            ++b;
        }
        if (*a == '\0' && detail::sameText(b, ".enabled")) return m.name;
    }
    return nullptr;
}

/// Module d'un réglage : « pitch » pour « pitch.shift », « correction » pour « correction.amount ».
inline std::string moduleOf(const char* parameterId) {
    const std::string s = parameterId;
    return s.substr(0, s.find('.'));
}

/// Module de la chaîne auquel appartient un réglage : celui de son préfixe ; la correction de hauteur fait partie du
/// module Pitch & Correction. nullptr pour un identifiant inconnu.
inline const ModuleInfo* moduleInfoOf(const char* parameterId) {
    std::string prefix = moduleOf(parameterId);
    if (prefix == "correction") prefix = "pitch";
    for (const ModuleInfo& m : kModules)
        if (prefix == m.id) return &m;
    return nullptr;
}

}  // namespace kbve
