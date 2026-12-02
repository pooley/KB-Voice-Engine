// Fabrique du module VST3 : les deux classes du plugin (traitement et contrôleur), telles que l'hôte les découvre.
#include "Controller.h"
#include "Ids.h"
#include "Processor.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/vsttypes.h"
#include "public.sdk/source/main/pluginfactory.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

BEGIN_FACTORY_DEF(KBVE_VST3_VENDOR, KBVE_VST3_URL, "")

DEF_CLASS2(INLINE_UID_FROM_FUID(kbve::vst3::kProcessorUID), PClassInfo::kManyInstances, kVstAudioEffectClass,
           KBVE_VST3_NAME, Vst::kDistributable, Vst::PlugType::kFxVocals, KBVE_VST3_VERSION, kVstVersionString,
           kbve::vst3::Processor::createInstance)

DEF_CLASS2(INLINE_UID_FROM_FUID(kbve::vst3::kControllerUID), PClassInfo::kManyInstances, kVstComponentControllerClass,
           KBVE_VST3_NAME " Controller", 0, "", KBVE_VST3_VERSION, kVstVersionString,
           kbve::vst3::Controller::createInstance)

END_FACTORY
