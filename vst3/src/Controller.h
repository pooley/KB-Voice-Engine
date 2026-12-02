#pragma once
#include "public.sdk/source/vst/vsteditcontroller.h"

namespace kbve::vst3 {

/// Le contrôleur : ce que l'hôte voit des réglages (et, plus tard, l'interface). Jalon 3, lot 1 : aucun réglage.
class Controller final : public Steinberg::Vst::EditController {
public:
    static Steinberg::FUnknown* createInstance(void*) {
        return static_cast<Steinberg::Vst::IEditController*>(new Controller);
    }

    Steinberg::tresult PLUGIN_API setComponentState(Steinberg::IBStream* state) override;
};

}  // namespace kbve::vst3
