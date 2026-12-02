// Banc d'hôte du plugin VST3 : charge le vrai paquet compilé (KB Voice Engine.vst3), comme un logiciel audio, et le fait
// tourner. Usage : kbve_vst3_host_tests "<chemin du paquet .vst3>"
// - Fabrique : fabricant, adresse, classes (identifiants fixés, nom, catégorie Fx / Vocals).
// - Branchement comme chez un hôte : traitement et contrôleur créés par la fabrique, initialisés avec le contexte de
//   l'hôte, connectés l'un à l'autre, état du traitement donné au contrôleur.
// - Son : rendu par le plugin chargé identique au moteur seul, au bit près, réglage changé au milieu d'un bloc ;
//   latence déclarée.
// - Mesures : transportées par l'échange de données de l'hôte (celui du SDK) jusqu'au contrôleur ; la voix reçue est
//   celle que le moteur a mesurée.
// - État : écrit par une instance, relu par une autre et par son contrôleur.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "Measures.h"
#include "kbve/Engine.h"
#include "kbve/ParameterValues.h"
#include "kbve/Presets.h"
#include "pluginterfaces/base/funknownimpl.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivstdataexchange.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/hostdataexchangehandler.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"

namespace {

using namespace Steinberg;
using namespace Steinberg::Vst;

int g_failures = 0;
int g_checks = 0;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        ++g_checks;                                                                    \
        if (!(cond)) {                                                                 \
            ++g_failures;                                                              \
            std::fprintf(stderr, "ÉCHEC %s:%d : %s\n", __FILE__, __LINE__, #cond);     \
        }                                                                              \
    } while (0)

constexpr double kRate = 44100.0;
constexpr int kBlock = 512;
using Signal = std::vector<std::vector<float>>;

/// Hôte d'essai : l'application (messages, listes d'attributs) et l'échange de données du SDK, en un seul fil.
class TestHost final : public HostApplication, public IDataExchangeHandlerHost {
public:
    TestHost() : exchange(*this) {}
    HostDataExchangeHandler exchange;
    IPtr<IDataExchangeReceiver> receiver;
    int queuesOpened = 0;

    tresult PLUGIN_API queryInterface(const TUID wanted, void** obj) override {
        if (FUnknownPrivate::iidEqual(wanted, IDataExchangeHandler::iid)) {
            exchange.getInterface()->addRef();
            *obj = exchange.getInterface();
            return kResultOk;
        }
        return HostApplication::queryInterface(wanted, obj);
    }
    bool isProcessorInactive(IAudioProcessor*) override { return true; }  // les files s'ouvrent pendant setActive(true)
    IPtr<IDataExchangeReceiver> findDataExchangeReceiver(IAudioProcessor*) override { return receiver; }
    bool allowAllocateSize(uint32, uint32, uint32) override { return true; }
    bool isMainThread() override { return true; }
    bool allowQueueListResize(uint32) override { return true; }
    void numberOfQueuesChanged(uint32, uint32) override {}
    void onQueueOpened(IAudioProcessor*, DataExchangeQueueID, bool) override { ++queuesOpened; }
    void onQueueClosed(IAudioProcessor*, DataExchangeQueueID, bool) override {}
    void newBlockReadyToBeSend(DataExchangeQueueID) override {}
};

/// Entre l'hôte et le contrôleur : relaie les blocs de mesures, et les lit au passage pour les vérifier.
class Tap final : public U::Implements<U::Directly<IDataExchangeReceiver>> {
public:
    IPtr<IDataExchangeReceiver> controller;
    std::unique_ptr<kbve::vst3::MeasureReceiver> seen = std::make_unique<kbve::vst3::MeasureReceiver>();
    uint32 blocks = 0;
    uint32 blockSize = 0;

    void PLUGIN_API queueOpened(DataExchangeUserContextID id, uint32 size, TBool& background) override {
        blockSize = size;
        if (controller) controller->queueOpened(id, size, background);
    }
    void PLUGIN_API queueClosed(DataExchangeUserContextID id) override {
        if (controller) controller->queueClosed(id);
    }
    void PLUGIN_API onDataExchangeBlocksReceived(DataExchangeUserContextID id, uint32 count, DataExchangeBlock* block,
                                                 TBool background) override {
        for (uint32 k = 0; k < count; ++k) seen->receive(block[k].data, block[k].size);
        blocks += count;
        if (controller) controller->onDataExchangeBlocksReceived(id, count, block, background);
    }
};

/// Une instance du plugin, branchée comme chez un hôte.
struct Instance {
    IPtr<IComponent> component;
    IPtr<IEditController> controller;
    IPtr<IAudioProcessor> processor;
    IPtr<IConnectionPoint> componentPoint, controllerPoint;

    bool open(const VST3::Hosting::PluginFactory& factory, const VST3::UID& cid, FUnknown* hostContext) {
        component = factory.createInstance<IComponent>(cid);
        if (!component || component->initialize(hostContext) != kResultOk) return false;
        TUID controllerId;
        if (component->getControllerClassId(controllerId) != kResultOk) return false;
        controller = factory.createInstance<IEditController>(VST3::UID::fromTUID(controllerId));
        if (!controller || controller->initialize(hostContext) != kResultOk) return false;
        processor = U::cast<IAudioProcessor>(component);
        componentPoint = U::cast<IConnectionPoint>(component);
        controllerPoint = U::cast<IConnectionPoint>(controller);
        if (!processor || !componentPoint || !controllerPoint) return false;
        componentPoint->connect(controllerPoint);
        controllerPoint->connect(componentPoint);
        MemoryStream state;  // le contrôleur part de l'état du traitement
        component->getState(&state);
        state.seek(0, IBStream::kIBSeekSet, nullptr);
        controller->setComponentState(&state);
        return true;
    }
    void activate() {
        SpeakerArrangement stereo = SpeakerArr::kStereo;
        processor->setBusArrangements(&stereo, 1, &stereo, 1);
        ProcessSetup setup{kRealtime, kSample32, kBlock, kRate};
        processor->setupProcessing(setup);
        component->setActive(true);
        processor->setProcessing(true);
    }
    void close() {
        if (processor) processor->setProcessing(false);
        if (component) component->setActive(false);
        if (componentPoint && controllerPoint) {
            componentPoint->disconnect(controllerPoint);
            controllerPoint->disconnect(componentPoint);
        }
        if (controller) controller->terminate();
        if (component) component->terminate();
    }
};

/// Vide une file de voix à la suite d'un tableau.
void drain(kbve::AudioTelemetry& queue, std::vector<float>& into) {
    float chunk[1024];
    for (std::size_t n; (n = queue.pop(chunk, 1024)) > 0;) into.insert(into.end(), chunk, chunk + n);
}

Signal voice(int frames) {
    Signal s(2, std::vector<float>(static_cast<std::size_t>(frames)));
    double phase = 0.0;
    for (int i = 0; i < frames; ++i) {
        const double t = i / kRate;
        phase += 2.0 * 3.14159265358979323846 * (130.0 + 60.0 * std::sin(2.0 * 3.14159265358979323846 * 0.7 * t)) / kRate;
        double v = 0.0;
        for (int k = 1; k <= 5; ++k) v += std::sin(k * phase) / k;
        v *= 0.25 * (0.6 + 0.4 * std::sin(2.0 * 3.14159265358979323846 * 3.0 * t));
        s[0][static_cast<std::size_t>(i)] = static_cast<float>(v);
        s[1][static_cast<std::size_t>(i)] = static_cast<float>(0.9 * v);
    }
    return s;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "Usage : kbve_vst3_host_tests <chemin du paquet .vst3>\n");
        return 2;
    }
    std::string error;
    auto module = VST3::Hosting::Module::create(argv[1], error);
    CHECK(module != nullptr);
    if (!module) {
        std::fprintf(stderr, "   (plugin introuvable ou illisible : %s)\n", error.c_str());
        return 1;
    }
    const VST3::Hosting::PluginFactory& factory = module->getFactory();

    // Fabrique : ce que l'hôte affiche.
    const auto info = factory.info();
    CHECK(info.vendor() == "KB Voice Engine" && info.url() == "https://github.com/pooley/KB-Voice-Engine" && info.email().empty());
    VST3::UID processorId;
    int effects = 0, controllers = 0;
    for (const auto& c : factory.classInfos()) {
        if (c.category() == kVstAudioEffectClass) {
            ++effects;
            processorId = c.ID();
            CHECK(c.name() == "KB Voice Engine" && c.subCategoriesString() == "Fx|Vocals" && c.vendor() == "KB Voice Engine");
            CHECK(c.ID().toString(true) == "EA0B86ED20794C119AC3C1C5C066A7F5");  // tel qu'écrit dans Ids.h
        } else if (c.category() == kVstComponentControllerClass) {
            ++controllers;
            CHECK(c.ID().toString(true) == "19FDF218C38449348E6D3733B871155D");
        }
    }
    CHECK(effects == 1 && controllers == 1);

    // Branchement comme chez un hôte, échange de données compris.
    IPtr<TestHost> host = owned(new TestHost);
    FUnknown* hostContext = static_cast<IHostApplication*>(host.get());
    Instance plugin;
    CHECK(plugin.open(factory, processorId, hostContext));
    IPtr<Tap> tap = owned(new Tap);
    tap->controller = U::cast<IDataExchangeReceiver>(plugin.controller);
    CHECK(tap->controller != nullptr);
    host->receiver = tap;
    plugin.activate();
    CHECK(host->queuesOpened == 1 && tap->blockSize >= sizeof(kbve::vst3::MeasureBlock));

    // Son : le plugin chargé contre le moteur seul, un réglage changé au milieu d'un bloc.
    const int frames = static_cast<int>(2.0 * kRate);
    const Signal input = voice(frames);
    Signal output(2, std::vector<float>(static_cast<std::size_t>(frames)));
    const kbve::Parameter& shift = *kbve::findParameter("pitch.shift");
    const int changeAt = 20 * kBlock + 123;
    const ParamValue shiftValue = kbve::toNormalized(shift, -2.5);
    std::vector<float> got;  // voix reçue par l'échange de l'hôte
    for (int start = 0; start < frames; start += kBlock) {
        const int n = std::min(kBlock, frames - start);
        float* in[2] = {const_cast<float*>(input[0].data()) + start, const_cast<float*>(input[1].data()) + start};
        float* out[2] = {output[0].data() + start, output[1].data() + start};
        AudioBusBuffers inBus{}, outBus{};
        inBus.numChannels = 2;
        inBus.channelBuffers32 = in;
        outBus.numChannels = 2;
        outBus.channelBuffers32 = out;
        ParameterChanges changes;
        if (changeAt >= start && changeAt < start + n) {
            int32 index = 0;
            changes.addParameterData(shift.number, index)->addPoint(changeAt - start, shiftValue, index);
        }
        ProcessData data;
        data.processMode = kRealtime;
        data.symbolicSampleSize = kSample32;
        data.numSamples = n;
        data.numInputs = 1;
        data.numOutputs = 1;
        data.inputs = &inBus;
        data.outputs = &outBus;
        data.inputParameterChanges = &changes;
        CHECK(plugin.processor->process(data) == kResultOk);
        host->exchange.sendBackgroundBlocks();  // le fil d'envoi de l'hôte
        drain(tap->seen->voice, got);           // ce que fera l'interface
    }
    // Référence : le moteur seul, le même changement au même échantillon, ses mesures lues au fur et à mesure.
    kbve::Engine reference;
    const auto refQueues = std::make_unique<kbve::vst3::MeasurePacker>();
    refQueues->attach(reference);
    reference.setParams(kbve::presets::klubbotOriginal());
    reference.prepare({kRate, kBlock, 2});
    kbve::EngineParams changed = kbve::presets::klubbotOriginal();
    kbve::setParameter(changed, shift, kbve::fromNormalizedKeeping(shift, shiftValue, shift.get(changed)));
    Signal expected = input;
    std::vector<float> measured;
    for (int pos = 0; pos < frames;) {
        if (pos == changeAt) reference.setParams(changed);
        const int end = std::min(pos + kBlock, pos < changeAt ? changeAt : frames);
        float* e[2] = {expected[0].data() + pos, expected[1].data() + pos};
        reference.process(e, 2, end - pos);
        drain(refQueues->voice, measured);
        pos = end;
    }
    bool same = true;
    for (std::size_t c = 0; c < 2; ++c) same = same && std::memcmp(expected[c].data(), output[c].data(), output[c].size() * sizeof(float)) == 0;
    CHECK(same);
    CHECK(plugin.processor->getLatencySamples() == static_cast<uint32>(reference.latencySamples()));

    // Mesures : passées par l'échange de l'hôte, la voix d'entrée telle que le moteur l'a mesurée.
    CHECK(tap->blocks > 10);
    // Toute la voix est arrivée, sauf le dernier bloc, pas encore plein ; la même que celle de la référence.
    CHECK(measured.size() == static_cast<std::size_t>(frames));
    CHECK(got.size() + kbve::vst3::MeasureBlock::kSendAt > measured.size() && got.size() <= measured.size());
    CHECK(std::memcmp(measured.data(), got.data(), got.size() * sizeof(float)) == 0);
    CHECK(tap->seen->sampleRate.load() == kRate);

    // État : écrit par cette instance, relu par une autre (traitement et contrôleur).
    MemoryStream saved;
    CHECK(plugin.component->getState(&saved) == kResultOk);
    plugin.close();
    Instance other;
    CHECK(other.open(factory, processorId, hostContext));
    saved.seek(0, IBStream::kIBSeekSet, nullptr);
    CHECK(other.component->setState(&saved) == kResultOk);
    saved.seek(0, IBStream::kIBSeekSet, nullptr);
    CHECK(other.controller->setComponentState(&saved) == kResultOk);
    CHECK(other.controller->getParamNormalized(shift.number) == shiftValue);
    other.close();

    if (g_failures == 0) std::printf("Tous les tests d'hôte passent (%d vérifications).\n", g_checks);
    else std::fprintf(stderr, "%d échec(s) sur %d vérifications.\n", g_failures, g_checks);
    return g_failures == 0 ? 0 : 1;
}
