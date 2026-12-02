#pragma once
#include "kbve/ParameterValues.h"
#include "kbve/QuickSettings.h"
#include "public.sdk/source/vst/vstparameters.h"

namespace kbve::vst3 {

class Texts;

/// Réglage du moteur tel que l'hôte le voit : son numéro fixe, un titre « Module · Réglage » (le nom du module en
/// anglais, le réglage dans la langue du système ; un interrupteur de module porte le nom du module), la course
/// normalisée, le texte et la saisie du cœur (ParameterValues.h).
class EngineParameter final : public Steinberg::Vst::Parameter {
public:
    EngineParameter(const kbve::Parameter& parameter, const Texts& texts);

    void toString(Steinberg::Vst::ParamValue normalized, Steinberg::Vst::String128 string) const override;
    bool fromString(const Steinberg::Vst::TChar* string, Steinberg::Vst::ParamValue& normalized) const override;
    Steinberg::Vst::ParamValue toPlain(Steinberg::Vst::ParamValue normalized) const override;
    Steinberg::Vst::ParamValue toNormalized(Steinberg::Vst::ParamValue plain) const override;

private:
    const kbve::Parameter& parameter_;
    kbve::Language language_;
};

/// Réglage rapide (intensité, décalage de hauteur, volume), par-dessus le preset (QuickSettings.h).
class QuickParameter final : public Steinberg::Vst::Parameter {
public:
    QuickParameter(const kbve::QuickRange& range, const Texts& texts);

    void toString(Steinberg::Vst::ParamValue normalized, Steinberg::Vst::String128 string) const override;
    bool fromString(const Steinberg::Vst::TChar* string, Steinberg::Vst::ParamValue& normalized) const override;
    Steinberg::Vst::ParamValue toPlain(Steinberg::Vst::ParamValue normalized) const override;
    Steinberg::Vst::ParamValue toNormalized(Steinberg::Vst::ParamValue plain) const override;

private:
    const kbve::QuickRange& range_;
    kbve::Language language_;
};

/// Titre d'un réglage du moteur dans l'hôte (voir EngineParameter), en UTF-8.
std::string parameterTitle(const kbve::Parameter& parameter, const Texts& texts);

}  // namespace kbve::vst3
