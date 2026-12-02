#pragma once
#include "public.sdk/source/vst/vsteditcontroller.h"

namespace kbve::vst3 {

/// Le contrôleur : ce que l'hôte voit des réglages (et, plus tard, l'interface). Les réglages du moteur, sauf le
/// masque des notes permises (édité par l'interface) ; les trois réglages rapides ; le contournement ; les presets
/// d'usine en liste de programmes (choisir un preset donne à tous les réglages ses valeurs).
class Controller final : public Steinberg::Vst::EditControllerEx1 {
public:
    static Steinberg::FUnknown* createInstance(void*) {
        return static_cast<Steinberg::Vst::IEditController*>(new Controller);
    }

    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown* context) override;
    Steinberg::tresult PLUGIN_API setComponentState(Steinberg::IBStream* state) override;
    Steinberg::tresult PLUGIN_API setParamNormalized(Steinberg::Vst::ParamID tag, Steinberg::Vst::ParamValue value) override;
};

}  // namespace kbve::vst3
