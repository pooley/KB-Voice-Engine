#include "Parameters.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "Texts.h"
#include "kbve/Modules.h"
#include "public.sdk/source/vst/utility/stringconvert.h"

namespace kbve::vst3 {

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

constexpr const char* kSeparator = " \xC2\xB7 ";  // « · », entre le module et le réglage

/// Clé du nom d'un réglage rapide dans les textes (« Quick.Intensity »).
const char* quickKey(const kbve::QuickRange& r) {
    if (std::strcmp(r.id, kbve::kQuickIntensity.id) == 0) return "Quick.Intensity";
    if (std::strcmp(r.id, kbve::kQuickPitch.id) == 0) return "Quick.Pitch";
    return "Quick.Volume";
}

void fillInfo(ParameterInfo& info, ParamID id, const std::string& title, const std::string& shortTitle, int32 steps,
              ParamValue defaultNormalized) {
    info.id = id;
    StringConvert::convert(title, info.title);
    StringConvert::convert(shortTitle, info.shortTitle);
    info.units[0] = 0;  // l'unité est dans le texte de la valeur
    info.stepCount = steps;
    info.defaultNormalizedValue = defaultNormalized;
    info.unitId = kRootUnitId;
    info.flags = ParameterInfo::kCanAutomate;
}

}  // namespace

std::string parameterTitle(const kbve::Parameter& p, const Texts& texts) {
    if (const char* module = kbve::moduleNameOfToggle(p.id)) return module;
    const kbve::ModuleInfo* module = kbve::moduleInfoOf(p.id);
    const std::string label = texts.get(p.id, p.id);
    return module != nullptr ? std::string(module->shortName) + kSeparator + label : label;
}

EngineParameter::EngineParameter(const kbve::Parameter& parameter, const Texts& texts)
    : parameter_(parameter), language_(texts.language()) {
    const char* module = kbve::moduleNameOfToggle(parameter.id);
    fillInfo(info, parameter.number, parameterTitle(parameter, texts),
             module != nullptr ? std::string(module) : texts.get(parameter.id, parameter.id), kbve::stepCount(parameter),
             kbve::toNormalized(parameter, kbve::defaultValue(parameter)));
    valueNormalized = info.defaultNormalizedValue;
}

void EngineParameter::toString(ParamValue normalized, String128 string) const {
    StringConvert::convert(kbve::formatValue(parameter_, kbve::fromNormalized(parameter_, normalized), language_), string);
}

bool EngineParameter::fromString(const TChar* string, ParamValue& normalized) const {
    const double value = kbve::parseValue(parameter_, StringConvert::convert(string));
    if (!std::isfinite(value)) return false;
    normalized = kbve::toNormalized(parameter_, std::clamp(value, parameter_.min, parameter_.max));
    return true;
}

ParamValue EngineParameter::toPlain(ParamValue normalized) const {
    return kbve::fromNormalized(parameter_, normalized);
}

ParamValue EngineParameter::toNormalized(ParamValue plain) const {
    return kbve::toNormalized(parameter_, plain);
}

QuickParameter::QuickParameter(const kbve::QuickRange& range, const Texts& texts)
    : range_(range), language_(texts.language()) {
    const std::string title = texts.get(quickKey(range), range.id);
    fillInfo(info, range.number, title, title, kbve::quickStepCount(range), kbve::quickToNormalized(range, range.neutral));
    valueNormalized = info.defaultNormalizedValue;
}

void QuickParameter::toString(ParamValue normalized, String128 string) const {
    StringConvert::convert(kbve::formatQuickValue(range_, kbve::quickFromNormalized(range_, normalized), language_), string);
}

bool QuickParameter::fromString(const TChar* string, ParamValue& normalized) const {
    const double value = kbve::parseQuickValue(range_, StringConvert::convert(string));
    if (!std::isfinite(value)) return false;
    normalized = kbve::quickToNormalized(range_, value);
    return true;
}

ParamValue QuickParameter::toPlain(ParamValue normalized) const {
    return kbve::quickFromNormalized(range_, normalized);
}

ParamValue QuickParameter::toNormalized(ParamValue plain) const {
    return kbve::quickToNormalized(range_, plain);
}

}  // namespace kbve::vst3
