#include "Controller.h"

#include <algorithm>

#include "Editor.h"
#include "Ids.h"
#include "Library.h"
#include "Parameters.h"
#include "Programs.h"
#include "State.h"
#include "Texts.h"
#include "public.sdk/source/vst/utility/stringconvert.h"

namespace kbve::vst3 {

using namespace Steinberg;
using namespace Steinberg::Vst;

tresult PLUGIN_API Controller::initialize(FUnknown* context) {
    const tresult result = EditControllerEx1::initialize(context);
    if (result != kResultOk) return result;
    if (presetsFolder_.empty()) presetsFolder_ = defaultPresetsFolder();
    const Texts& texts = Texts::instance();
    parameters.addParameter(STR16("Bypass"), nullptr, 1, 0.0, ParameterInfo::kCanAutomate | ParameterInfo::kIsBypass,
                            kBypassId);
    for (const kbve::QuickRange* range : {&kbve::kQuickIntensity, &kbve::kQuickPitch, &kbve::kQuickVolume})
        parameters.addParameter(new QuickParameter(*range, texts));
    for (const kbve::Parameter& p : kbve::parameters())
        if (kbve::isAutomatable(p)) parameters.addParameter(new EngineParameter(p, texts));

    // Presets d'usine : la liste de programmes de l'unité racine, noms traduits ; son réglage n'est pas automatisable.
    addUnit(new Unit(STR16("Root"), kRootUnitId, kNoParentUnitId, kProgramListId));
    auto* list = new ProgramList(STR16("Preset"), kProgramListId, kRootUnitId);
    for (const kbve::presets::FactoryPreset& p : kbve::presets::factoryPresets()) {
        std::u16string name = StringConvert::convert(texts.get(std::string("Preset.Name.") + p.id, p.name));
        list->addProgram(name.data());
    }
    addProgramList(list);
    Steinberg::Vst::Parameter* program = list->getParameter();
    program->getInfo().flags &= ~ParameterInfo::kCanAutomate;
    parameters.addParameter(program);
    return kResultOk;
}

tresult PLUGIN_API Controller::setParamNormalized(ParamID tag, ParamValue value) {
    const tresult result = EditControllerEx1::setParamNormalized(tag, value);
    if (result != kResultOk) return result;
    if (tag == kProgramId) {
        // Un preset d'usine choisi : tous les réglages du moteur prennent ses valeurs (le traitement fait de même, à
        // l'échantillon où le changement lui arrive) ; réglages rapides et contournement ne bougent pas. Le preset
        // personnel chargé n'est plus la référence.
        clearUserPreset();
        model_.program = presetIndex(value);
        model_.values = kbve::presets::factoryPresets()[static_cast<std::size_t>(model_.program)].make();
        for (const kbve::Parameter& p : kbve::parameters())
            if (kbve::isAutomatable(p))
                EditControllerEx1::setParamNormalized(p.number, kbve::toNormalized(p, p.get(model_.values)));
        if (componentHandler != nullptr) componentHandler->restartComponent(kParamValuesChanged);
    } else if (tag == kBypassId) {
        model_.bypass = value >= 0.5;
    } else if (tag == kbve::kQuickIntensity.number) {
        model_.quick.intensity = kbve::quickFromNormalized(kbve::kQuickIntensity, value);
    } else if (tag == kbve::kQuickPitch.number) {
        model_.quick.pitch = kbve::quickFromNormalized(kbve::kQuickPitch, value);
    } else if (tag == kbve::kQuickVolume.number) {
        model_.quick.volume = kbve::quickFromNormalized(kbve::kQuickVolume, value);
    } else if (const kbve::Parameter* p = kbve::findParameterByNumber(tag); p != nullptr && kbve::isAutomatable(*p)) {
        kbve::setParameter(model_.values, *p, kbve::fromNormalizedKeeping(*p, value, p->get(model_.values)));
    }
    return result;
}

kbve::EngineParams Controller::reference() const {
    if (!user_.userPreset.empty()) return user_.reference;
    const auto& list = kbve::presets::factoryPresets();
    return list[static_cast<std::size_t>(std::clamp(model_.program, 0, static_cast<int>(list.size()) - 1))].make();
}

void Controller::setUserPreset(std::string name, const kbve::EngineParams& reference) {
    user_.userPreset = std::move(name);
    user_.reference = reference;
    if (FUnknownPtr<IComponentHandler2> handler(componentHandler); handler) handler->setDirty(true);
}

void Controller::clearUserPreset() {
    if (user_.userPreset.empty()) return;
    user_ = ControllerState{};
    if (FUnknownPtr<IComponentHandler2> handler(componentHandler); handler) handler->setDirty(true);
}

tresult PLUGIN_API Controller::getState(IBStream* stream) {
    return writeStream(stream, writeControllerState(user_)) ? kResultOk : kResultFalse;
}

tresult PLUGIN_API Controller::setState(IBStream* stream) {
    // Lu après l'état du traitement (setComponentState) : le preset personnel qu'avait le projet.
    std::string text;
    ControllerState s;
    if (!readStream(stream, text) || !readControllerState(text, s)) return kResultFalse;
    user_ = s;
    window.history.clear();
    window.slots.reset();
    return kResultOk;
}

void Controller::setAllowedNotes(int mask) {
    mask = std::clamp(mask, 0, 4095);
    if (model_.values.pitch.correction.allowedNotes == static_cast<unsigned>(mask)) return;
    model_.values.pitch.correction.allowedNotes = static_cast<unsigned>(mask);
    if (IPtr<IMessage> message = owned(allocateMessage())) {
        message->setMessageID(kNotesMessage);
        message->getAttributes()->setInt(kNotesAttribute, mask);
        sendMessage(message);
    }
    if (FUnknownPtr<IComponentHandler2> handler(componentHandler); handler) handler->setDirty(true);
}

IPlugView* PLUGIN_API Controller::createView(FIDString name) {
    if (FIDStringsEqual(name, ViewType::kEditor)) return new Editor(*this);
    return nullptr;
}

tresult PLUGIN_API Controller::notify(IMessage* message) {
    // Chez un hôte sans échange de données, les blocs de mesures arrivent en messages.
    if (exchange_.onMessage(message)) return kResultTrue;
    return EditControllerEx1::notify(message);
}

void PLUGIN_API Controller::queueOpened(DataExchangeUserContextID /*userContextID*/, uint32 /*blockSize*/,
                                        TBool& dispatchOnBackgroundThread) {
    dispatchOnBackgroundThread = true;  // les mesures ne passent pas par le fil de l'interface
}

void PLUGIN_API Controller::queueClosed(DataExchangeUserContextID /*userContextID*/) {}

void PLUGIN_API Controller::onDataExchangeBlocksReceived(DataExchangeUserContextID /*userContextID*/, uint32 numBlocks,
                                                         DataExchangeBlock* blocks, TBool /*onBackgroundThread*/) {
    for (uint32 k = 0; k < numBlocks; ++k) measures_->receive(blocks[k].data, blocks[k].size);
}

tresult PLUGIN_API Controller::setComponentState(IBStream* stream) {
    // L'état du traitement (projet, preset de l'hôte) : les réglages vus par l'hôte prennent ses valeurs. Le preset
    // d'usine affiché est posé sans recopier ses valeurs : celles de l'état font foi.
    std::string text;
    PluginState s;
    if (!readStream(stream, text) || !readState(text, s)) return kResultFalse;
    model_ = s;  // notes permises comprises (elles ne sont pas un réglage de l'hôte)
    window.history.clear();  // un autre état : l'historique et les emplacements A et B n'y correspondent plus
    window.slots.reset();
    EditControllerEx1::setParamNormalized(kProgramId, presetNormalized(s.program));
    EditControllerEx1::setParamNormalized(kBypassId, s.bypass ? 1.0 : 0.0);
    EditControllerEx1::setParamNormalized(kbve::kQuickIntensity.number,
                                          kbve::quickToNormalized(kbve::kQuickIntensity, s.quick.intensity));
    EditControllerEx1::setParamNormalized(kbve::kQuickPitch.number, kbve::quickToNormalized(kbve::kQuickPitch, s.quick.pitch));
    EditControllerEx1::setParamNormalized(kbve::kQuickVolume.number, kbve::quickToNormalized(kbve::kQuickVolume, s.quick.volume));
    for (const kbve::Parameter& p : kbve::parameters())
        if (kbve::isAutomatable(p)) EditControllerEx1::setParamNormalized(p.number, kbve::toNormalized(p, p.get(s.values)));
    return kResultOk;
}

}  // namespace kbve::vst3
