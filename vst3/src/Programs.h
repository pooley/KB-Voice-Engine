#pragma once
// Les presets d'usine, liste de programmes de l'hôte : position dans la liste ↔ valeur normalisée du réglage de
// programme. Mêmes calculs dans le traitement et dans le contrôleur.
#include <cstring>

#include "kbve/Presets.h"
#include "pluginterfaces/base/futils.h"
#include "pluginterfaces/vst/vsttypes.h"

namespace kbve::vst3 {

inline int presetCount() { return static_cast<int>(kbve::presets::factoryPresets().size()); }

/// Preset d'usine d'une valeur normalisée du réglage de programme (0 : le premier, 1 : le dernier).
inline int presetIndex(Steinberg::Vst::ParamValue normalized) {
    const int index = Steinberg::FromNormalized<Steinberg::Vst::ParamValue>(normalized, presetCount() - 1);
    return index < 0 ? 0 : (index >= presetCount() ? presetCount() - 1 : index);
}

inline Steinberg::Vst::ParamValue presetNormalized(int index) {
    return Steinberg::ToNormalized<Steinberg::Vst::ParamValue>(index, presetCount() - 1);
}

/// Position d'un preset d'usine par son identifiant ; -1 s'il n'existe pas (ou plus).
inline int presetIndexOf(const char* id) {
    const auto& list = kbve::presets::factoryPresets();
    for (int k = 0; k < presetCount(); ++k)
        if (std::strcmp(list[static_cast<std::size_t>(k)].id, id) == 0) return k;
    return -1;
}

}  // namespace kbve::vst3
