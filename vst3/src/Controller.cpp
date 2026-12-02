#include "Controller.h"

namespace kbve::vst3 {

Steinberg::tresult PLUGIN_API Controller::setComponentState(Steinberg::IBStream* /*state*/) {
    return Steinberg::kResultOk;  // pas encore d'état (jalon 3, lot 3)
}

}  // namespace kbve::vst3
