#include "Controller.h"

#include "Ids.h"
#include "Parameters.h"
#include "State.h"
#include "Texts.h"

namespace kbve::vst3 {

using namespace Steinberg;
using namespace Steinberg::Vst;

tresult PLUGIN_API Controller::initialize(FUnknown* context) {
    const tresult result = EditController::initialize(context);
    if (result != kResultOk) return result;
    const Texts& texts = Texts::instance();
    parameters.addParameter(STR16("Bypass"), nullptr, 1, 0.0, ParameterInfo::kCanAutomate | ParameterInfo::kIsBypass,
                            kBypassId);
    for (const kbve::QuickRange* range : {&kbve::kQuickIntensity, &kbve::kQuickPitch, &kbve::kQuickVolume})
        parameters.addParameter(new QuickParameter(*range, texts));
    for (const kbve::Parameter& p : kbve::parameters())
        if (kbve::isAutomatable(p)) parameters.addParameter(new EngineParameter(p, texts));
    return kResultOk;
}

tresult PLUGIN_API Controller::setComponentState(IBStream* stream) {
    // L'état du traitement (projet, preset de l'hôte) : les réglages vus par l'hôte prennent ses valeurs.
    std::string text;
    PluginState s;
    if (!readStream(stream, text) || !readState(text, s)) return kResultFalse;
    setParamNormalized(kBypassId, s.bypass ? 1.0 : 0.0);
    setParamNormalized(kbve::kQuickIntensity.number, kbve::quickToNormalized(kbve::kQuickIntensity, s.quick.intensity));
    setParamNormalized(kbve::kQuickPitch.number, kbve::quickToNormalized(kbve::kQuickPitch, s.quick.pitch));
    setParamNormalized(kbve::kQuickVolume.number, kbve::quickToNormalized(kbve::kQuickVolume, s.quick.volume));
    for (const kbve::Parameter& p : kbve::parameters())
        if (kbve::isAutomatable(p)) setParamNormalized(p.number, kbve::toNormalized(p, p.get(s.values)));
    return kResultOk;
}

}  // namespace kbve::vst3
