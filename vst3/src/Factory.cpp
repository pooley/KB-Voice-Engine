// Fabrique du module VST3 : les deux classes du plugin (traitement et contrôleur), telles que l'hôte les découvre.
#include "Controller.h"
#include "Ids.h"
#include "Processor.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/vsttypes.h"
#include "public.sdk/source/main/pluginfactory.h"

#if SMTG_OS_WINDOWS
#include <string>

#include "VstguiCanvas.h"
#include "public.sdk/source/main/moduleinit.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace {

/// Les polices du paquet (voir useBundleFonts), après l'initialisation de VSTGUI par le SDK (priorité par défaut).
Steinberg::ModuleInitializer bundleFonts(
    [] {
        wchar_t path[MAX_PATH] = {};
        const DWORD length = GetModuleFileNameW(static_cast<HMODULE>(Steinberg::getPlatformModuleHandle()), path, MAX_PATH);
        if (length == 0 || length >= MAX_PATH) return;
        const int bytes = WideCharToMultiByte(CP_UTF8, 0, path, static_cast<int>(length), nullptr, 0, nullptr, nullptr);
        if (bytes <= 0) return;
        std::string utf8(static_cast<std::size_t>(bytes), '\0');
        WideCharToMultiByte(CP_UTF8, 0, path, static_cast<int>(length), utf8.data(), bytes, nullptr, nullptr);
        kbve::vst3::useBundleFonts(utf8);
    },
    Steinberg::DefaultModulePriority + 1);

}  // namespace
#endif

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
