// Tests du plugin VST3 de KB Voice Engine, sans hôte : le contrôleur et le traitement sont créés directement.
// - Réglages vus par l'hôte : numéros, titres, valeurs par défaut, texte et saisie (ceux du cœur).
// - Rendu : le plugin sonne exactement comme le moteur seul, au bit près, réglages changés à l'échantillon près
//   (automatisation au milieu d'un bloc), contournement compris ; mono et stéréo.
#include <chrono>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <memory>
#include <cstring>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "Controller.h"
#include "Editor.h"
#include "Ids.h"
#include "Library.h"
#include "Measures.h"
#include "PluginWindow.h"
#include "Parameters.h"
#include "Processor.h"
#include "Programs.h"
#include "Texts.h"
#include "VstguiCanvas.h"
#include "kbve/ParameterValues.h"
#include "kbve/Presets.h"
#include "State.h"
#include "kbve/PresetFile.h"
#include "kbve/PresetLibrary.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/utility/stringconvert.h"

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

/// Voix synthétique : fondamentale qui glisse, harmoniques, syllabes ; canaux légèrement différents.
Signal voice(int channels, int frames) {
    Signal s(static_cast<std::size_t>(channels), std::vector<float>(static_cast<std::size_t>(frames)));
    double phase = 0.0;
    for (int i = 0; i < frames; ++i) {
        const double t = i / kRate;
        phase += 2.0 * 3.14159265358979323846 * (130.0 + 60.0 * std::sin(2.0 * 3.14159265358979323846 * 0.7 * t)) / kRate;
        double v = 0.0;
        for (int k = 1; k <= 5; ++k) v += std::sin(k * phase) / k;
        v *= 0.25 * (0.6 + 0.4 * std::sin(2.0 * 3.14159265358979323846 * 3.0 * t));
        for (int c = 0; c < channels; ++c) s[static_cast<std::size_t>(c)][static_cast<std::size_t>(i)] = static_cast<float>(v * (1.0 - 0.1 * c));
    }
    return s;
}

/// Un changement de réglage, à un échantillon donné (position absolue), en valeur normalisée.
struct Point {
    int at;
    ParamID id;
    ParamValue value;
};

/// Rendu par le plugin, blocs de kBlock : entrée et sortie séparées, changements transmis comme par un hôte.
/// `saved` : l'état écrit par le plugin à la fin (getState), s'il est demandé.
Signal renderPlugin(const Signal& input, const std::vector<Point>& points, std::string* saved = nullptr) {
    const int channels = static_cast<int>(input.size());
    const int frames = static_cast<int>(input[0].size());
    IPtr<kbve::vst3::Processor> processor = owned(new kbve::vst3::Processor);
    processor->initialize(nullptr);
    SpeakerArrangement arrangement = channels == 1 ? SpeakerArr::kMono : SpeakerArr::kStereo;
    processor->setBusArrangements(&arrangement, 1, &arrangement, 1);
    ProcessSetup setup{kRealtime, kSample32, kBlock, kRate};
    processor->setupProcessing(setup);
    processor->setActive(true);
    processor->setProcessing(true);
    Signal output(input.size(), std::vector<float>(input[0].size()));
    for (int start = 0; start < frames; start += kBlock) {
        const int n = std::min(kBlock, frames - start);
        std::vector<float*> in(input.size()), out(input.size());
        for (std::size_t c = 0; c < input.size(); ++c) {
            in[c] = const_cast<float*>(input[c].data()) + start;
            out[c] = output[c].data() + start;
        }
        AudioBusBuffers inBus{}, outBus{};
        inBus.numChannels = channels;
        inBus.channelBuffers32 = in.data();
        outBus.numChannels = channels;
        outBus.channelBuffers32 = out.data();
        ParameterChanges changes;
        for (const Point& p : points)
            if (p.at >= start && p.at < start + n) {
                int32 index = 0;
                IParamValueQueue* queue = changes.addParameterData(p.id, index);
                queue->addPoint(p.at - start, p.value, index);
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
        processor->process(data);
    }
    processor->setProcessing(false);
    processor->setActive(false);
    if (saved != nullptr) {
        MemoryStream stream;
        processor->getState(&stream);
        saved->assign(stream.getData(), static_cast<std::size_t>(stream.getSize()));
    }
    processor->terminate();
    return output;
}

/// Le même rendu par le moteur seul : réglages changés aux mêmes échantillons, découpage différent (le moteur rend le
/// même son quel que soit le découpage).
Signal renderEngine(const Signal& input, const std::vector<Point>& points) {
    const int channels = static_cast<int>(input.size());
    const int frames = static_cast<int>(input[0].size());
    kbve::EngineParams values = kbve::presets::klubbotOriginal();
    kbve::QuickSettings quick;
    bool bypass = false;
    const auto effective = [&]() {
        kbve::EngineParams e = kbve::withQuickSettings(values, quick);
        if (bypass) {
            e.master.mix = 0.0;
            e.master.outputDb = 0.0;
        }
        return e;
    };
    kbve::Engine engine;
    engine.setParams(effective());
    engine.prepare({kRate, kBlock, channels});
    Signal s = input;
    int position = 0;
    std::size_t next = 0;
    while (position < frames) {
        while (next < points.size() && points[next].at <= position) {
            const Point& p = points[next++];
            if (p.id == kbve::vst3::kBypassId) bypass = p.value >= 0.5;
            else if (p.id == kbve::vst3::kProgramId)
                values = kbve::presets::factoryPresets()[static_cast<std::size_t>(kbve::vst3::presetIndex(p.value))].make();
            else if (p.id == kbve::kQuickPitch.number) quick.pitch = kbve::quickFromNormalized(kbve::kQuickPitch, p.value);
            else if (p.id == kbve::kQuickIntensity.number) quick.intensity = kbve::quickFromNormalized(kbve::kQuickIntensity, p.value);
            else if (p.id == kbve::kQuickVolume.number) quick.volume = kbve::quickFromNormalized(kbve::kQuickVolume, p.value);
            else if (const kbve::Parameter* q = kbve::findParameterByNumber(p.id))
                kbve::setParameter(values, *q, kbve::fromNormalizedKeeping(*q, p.value, q->get(values)));
            engine.setParams(effective());
        }
        const int end = next < points.size() ? std::min(points[next].at, frames) : frames;
        std::vector<float*> ptr(s.size());
        for (std::size_t c = 0; c < s.size(); ++c) ptr[c] = s[c].data() + position;
        engine.process(ptr.data(), channels, end - position);
        position = end;
    }
    return s;
}

bool identical(const Signal& a, const Signal& b) {
    for (std::size_t c = 0; c < a.size(); ++c)
        if (std::memcmp(a[c].data(), b[c].data(), a[c].size() * sizeof(float)) != 0) return false;
    return true;
}

ParamValue normalizedOf(const char* id, double value) {
    return kbve::toNormalized(*kbve::findParameter(id), value);
}

void testParameters() {
    // Réglages vus par l'hôte : le contournement, les trois réglages rapides, les réglages du moteur sauf le masque
    // des notes permises ; numéros fixes et uniques, titres « Module · Réglage », valeurs par défaut de KlubBot
    // Original, texte et saisie du cœur.
    IPtr<kbve::vst3::Controller> controller = owned(new kbve::vst3::Controller);
    CHECK(controller->initialize(nullptr) == kResultOk);
    const int32 count = controller->getParameterCount();
    CHECK(count == 1 + 3 + static_cast<int32>(kbve::parameters().size()) - 1 + 1);
    std::set<ParamID> ids;
    bool titled = true;
    for (int32 k = 0; k < count; ++k) {
        ParameterInfo info{};
        controller->getParameterInfo(k, info);
        ids.insert(info.id);
        const bool automatable = (info.flags & ParameterInfo::kCanAutomate) != 0;
        titled = titled && info.title[0] != 0 && automatable == (info.id != kbve::vst3::kProgramId);
    }
    CHECK(static_cast<int32>(ids.size()) == count && titled);
    CHECK(ids.count(kbve::vst3::kBypassId) == 1 && ids.count(1) == 1 && ids.count(2) == 1 && ids.count(3) == 1);
    CHECK(ids.count(kbve::vst3::kProgramId) == 1);
    CHECK(ids.count(kbve::findParameter("correction.notes")->number) == 0);

    const kbve::vst3::Texts& texts = kbve::vst3::Texts::instance();
    const kbve::Parameter& mix = *kbve::findParameter("ringmod.mix");
    ParameterInfo info{};
    for (int32 k = 0; k < count; ++k) {
        controller->getParameterInfo(k, info);
        if (info.id == mix.number) break;
    }
    CHECK(StringConvert::convert(info.title) == "Ring Mod \xC2\xB7 " + texts.get("ringmod.mix", ""));
    CHECK(info.defaultNormalizedValue == kbve::toNormalized(mix, kbve::defaultValue(mix)));
    for (int32 k = 0; k < count; ++k) {
        controller->getParameterInfo(k, info);
        if (info.id == kbve::findParameter("ringmod.enabled")->number) break;
    }
    CHECK(StringConvert::convert(info.title) == "Ring Modulator" && info.stepCount == 1);
    for (int32 k = 0; k < count; ++k) {
        controller->getParameterInfo(k, info);
        if (info.id == kbve::vst3::kBypassId) break;
    }
    CHECK((info.flags & ParameterInfo::kIsBypass) != 0 && info.stepCount == 1);

    // Texte d'une valeur, puis saisie de ce texte : la même position.
    const kbve::Parameter& carrier = *kbve::findParameter("ringmod.frequency");
    const ParamValue position = kbve::toNormalized(carrier, 440.0);
    String128 text{};
    CHECK(controller->getParamStringByValue(carrier.number, position, text) == kResultOk);
    CHECK(StringConvert::convert(text) == kbve::formatValue(carrier, 440.0, texts.language()));
    ParamValue back = -1.0;
    CHECK(controller->getParamValueByString(carrier.number, text, back) == kResultOk && std::fabs(back - position) < 1e-12);
    CHECK(controller->getParamValueByString(carrier.number, const_cast<TChar*>(STR16("n'importe quoi")), back) != kResultOk);
    CHECK(controller->getParamStringByValue(kbve::kQuickPitch.number, kbve::quickToNormalized(kbve::kQuickPitch, 1.5), text) ==
          kResultOk);
    CHECK(StringConvert::convert(text) == kbve::formatQuickValue(kbve::kQuickPitch, 1.5, texts.language()));
    CHECK(std::fabs(controller->normalizedParamToPlain(kbve::kQuickVolume.number,
                                                       kbve::quickToNormalized(kbve::kQuickVolume, -6.0)) + 6.0) < 1e-12);
    controller->terminate();
}

void testRendering() {
    // Le plugin sonne exactement comme le moteur seul, réglages changés au milieu des blocs : un réglage du moteur, les
    // réglages rapides, le contournement (fondu, puis la voix d'origine retardée de la latence, au bit près).
    const int frames = static_cast<int>(1.2 * kRate);
    const std::vector<Point> points = {
        {3 * kBlock + 100, kbve::findParameter("ringmod.mix")->number, normalizedOf("ringmod.mix", 0.3)},
        {3 * kBlock + 300, kbve::kQuickPitch.number, kbve::quickToNormalized(kbve::kQuickPitch, 2.0)},
        {5 * kBlock + 7, kbve::findParameter("pitch.shift")->number, normalizedOf("pitch.shift", -3.5)},
        {9 * kBlock + 1, kbve::kQuickVolume.number, kbve::quickToNormalized(kbve::kQuickVolume, -4.5)},
        {static_cast<int>(0.3 * kRate), kbve::vst3::kBypassId, 1.0},
        {static_cast<int>(0.9 * kRate), kbve::vst3::kBypassId, 0.0},
        {static_cast<int>(0.9 * kRate) + 33, kbve::kQuickIntensity.number, kbve::quickToNormalized(kbve::kQuickIntensity, 60.0)},
        {static_cast<int>(1.0 * kRate) + 5, kbve::vst3::kProgramId, kbve::vst3::presetNormalized(kbve::vst3::presetIndexOf("geant"))},
        {static_cast<int>(1.1 * kRate) + 250, kbve::findParameter("ringmod.mix")->number, normalizedOf("ringmod.mix", 0.5)},
    };
    for (int channels : {2, 1}) {
        const Signal input = voice(channels, frames);
        const Signal plugin = renderPlugin(input, points);
        const Signal engine = renderEngine(input, points);
        CHECK(identical(plugin, engine));
        if (!identical(plugin, engine)) std::fprintf(stderr, "   (rendu différent du moteur, %d canal(aux))\n", channels);
        // Contournement établi : la voix d'origine, retardée de la latence, telle quelle.
        kbve::Engine probe;
        probe.prepare({kRate, kBlock, channels});
        const int latency = probe.latencySamples();
        bool dry = latency > 0;
        for (int i = static_cast<int>(0.65 * kRate); i < static_cast<int>(0.85 * kRate); ++i)
            for (int c = 0; c < channels; ++c)
                dry = dry && plugin[static_cast<std::size_t>(c)][static_cast<std::size_t>(i)] ==
                                 input[static_cast<std::size_t>(c)][static_cast<std::size_t>(i - latency)];
        CHECK(dry);
    }
    // Sans changement : le rendu du moteur avec KlubBot Original.
    const Signal input = voice(2, 20000);
    CHECK(identical(renderPlugin(input, {}), renderEngine(input, {})));
}

bool sameState(const kbve::vst3::PluginState& a, const kbve::vst3::PluginState& b) {
    return a.bypass == b.bypass && a.quick.intensity == b.quick.intensity && a.quick.pitch == b.quick.pitch &&
           a.quick.volume == b.quick.volume && kbve::sameParameters(a.values, b.values);
}

void testState() {
    // État enregistré dans un projet : valeurs exactes, relues telles quelles, quels que soient les réglages de langue
    // du processus ; un texte qui n'est pas un état est refusé sans rien changer.
    kbve::vst3::PluginState s;
    s.bypass = true;
    s.quick.intensity = 60.0;
    s.quick.pitch = -2.5;
    s.quick.volume = 3.0;
    s.values.pitch.shiftSemitones = 4.44;
    kbve::setParameter(s.values, *kbve::findParameter("correction.notes"), 0b101010110101);
    kbve::vst3::PluginState r;
    CHECK(kbve::vst3::readState(kbve::vst3::writeState(s), r) && sameState(r, s));
    if (std::setlocale(LC_ALL, "French") != nullptr || std::setlocale(LC_ALL, "fr_FR.UTF-8") != nullptr) {
        kbve::vst3::PluginState t;
        CHECK(kbve::vst3::readState(kbve::vst3::writeState(s), t) && sameState(t, s));
        std::setlocale(LC_ALL, "C");
    }
    kbve::vst3::PluginState unchanged = s;
    CHECK(!kbve::vst3::readState("", unchanged) && sameState(unchanged, s));
    CHECK(!kbve::vst3::readState("autre-chose 1\n\n" + kbve::presetfile::write({}), unchanged));
    CHECK(!kbve::vst3::readState("kb-voice-engine.vst3-state 2\n\n" + kbve::presetfile::write({kbve::NamedPreset{"x", s.values}}),
                                 unchanged));
    CHECK(!kbve::vst3::readState("kb-voice-engine.vst3-state 1\nbypass 1\n", unchanged) && sameState(unchanged, s));

    // Le plugin écrit son état après une automatisation ; un autre plugin le relit et sonne pareil ; le contrôleur en
    // reprend les valeurs (contournement compris).
    const int geant = kbve::vst3::presetIndexOf("geant");
    const std::vector<Point> points = {
        {300, kbve::vst3::kProgramId, kbve::vst3::presetNormalized(geant)},
        {700, kbve::findParameter("pitch.shift")->number, normalizedOf("pitch.shift", -3.5)},  // retouché après le preset
        {900, kbve::kQuickVolume.number, kbve::quickToNormalized(kbve::kQuickVolume, -4.5)},
        {1500, kbve::vst3::kBypassId, 1.0},
    };
    std::string saved;
    renderPlugin(voice(2, 4096), points, &saved);
    kbve::vst3::PluginState written;
    CHECK(kbve::vst3::readState(saved, written));
    CHECK(written.bypass && written.quick.volume == -4.5 && written.values.pitch.shiftSemitones == -3.5);
    CHECK(written.program == geant && saved.find("program geant\n") != std::string::npos);
    kbve::EngineParams retouched = kbve::presets::geant();
    retouched.pitch.shiftSemitones = -3.5;
    CHECK(kbve::sameParameters(written.values, retouched));  // le preset, puis la retouche

    IPtr<kbve::vst3::Processor> reloaded = owned(new kbve::vst3::Processor);
    reloaded->initialize(nullptr);
    MemoryStream in(const_cast<char*>(saved.data()), static_cast<TSize>(saved.size()));
    CHECK(reloaded->setState(&in) == kResultOk && sameState(reloaded->state(), written));
    reloaded->terminate();

    IPtr<kbve::vst3::Controller> controller = owned(new kbve::vst3::Controller);
    controller->initialize(nullptr);
    MemoryStream forController(const_cast<char*>(saved.data()), static_cast<TSize>(saved.size()));
    CHECK(controller->setComponentState(&forController) == kResultOk);
    CHECK(controller->getParamNormalized(kbve::vst3::kBypassId) == 1.0);
    CHECK(controller->getParamNormalized(kbve::findParameter("pitch.shift")->number) == normalizedOf("pitch.shift", -3.5));
    CHECK(controller->getParamNormalized(kbve::kQuickVolume.number) == kbve::quickToNormalized(kbve::kQuickVolume, -4.5));
    CHECK(controller->getParamNormalized(kbve::vst3::kProgramId) == kbve::vst3::presetNormalized(geant));
    controller->terminate();
    // Un état dont le preset n'existe plus : relu, preset affiché le premier, réglages intacts.
    std::string gone = saved;
    gone.replace(gone.find("program geant"), std::strlen("program geant"), "program disparu");
    kbve::vst3::PluginState g;
    CHECK(kbve::vst3::readState(gone, g) && g.program == 0 && kbve::sameParameters(g.values, retouched));
}

void testPrograms() {
    // Presets d'usine en liste de programmes : les trente, noms traduits ; en choisir un donne ses valeurs aux réglages
    // vus par l'hôte (réglages rapides et contournement intacts).
    IPtr<kbve::vst3::Controller> controller = owned(new kbve::vst3::Controller);
    controller->initialize(nullptr);
    CHECK(controller->getProgramListCount() == 1);
    ProgramListInfo list{};
    CHECK(controller->getProgramListInfo(0, list) == kResultOk && list.id == kbve::vst3::kProgramListId);
    CHECK(list.programCount == static_cast<int32>(kbve::presets::factoryPresets().size()) && list.programCount == 30);
    const int geant = kbve::vst3::presetIndexOf("geant");
    String128 name{};
    CHECK(controller->getProgramName(kbve::vst3::kProgramListId, geant, name) == kResultOk);
    CHECK(StringConvert::convert(name) == kbve::vst3::Texts::instance().get("Preset.Name.geant", ""));
    UnitInfo unit{};
    CHECK(controller->getUnitCount() == 1 && controller->getUnitInfo(0, unit) == kResultOk && unit.programListId == kbve::vst3::kProgramListId);

    controller->setParamNormalized(kbve::kQuickVolume.number, kbve::quickToNormalized(kbve::kQuickVolume, -6.0));
    CHECK(controller->setParamNormalized(kbve::vst3::kProgramId, kbve::vst3::presetNormalized(geant)) == kResultOk);
    const kbve::EngineParams g = kbve::presets::geant();
    bool all = true;
    for (const kbve::Parameter& p : kbve::parameters())
        if (kbve::isAutomatable(p)) all = all && controller->getParamNormalized(p.number) == kbve::toNormalized(p, p.get(g));
    CHECK(all);
    CHECK(controller->getParamNormalized(kbve::kQuickVolume.number) == kbve::quickToNormalized(kbve::kQuickVolume, -6.0));
    // Position ↔ preset : chacun fait l'aller-retour.
    bool roundTrip = true;
    for (int k = 0; k < kbve::vst3::presetCount(); ++k) roundTrip = roundTrip && kbve::vst3::presetIndex(kbve::vst3::presetNormalized(k)) == k;
    CHECK(roundTrip);
    controller->terminate();
}

void testMeasures() {
    // Mesures vers l'interface : la voix d'entrée, la hauteur, les niveaux et le coût arrivent de l'autre côté tels que
    // le moteur les a mesurés, bloc après bloc (échange simulé : des blocs de mémoire, transmis dans l'ordre). Sans
    // échange, rien ne s'accumule. Un bloc qui n'en est pas un est refusé.
    const int frames = 44100;
    const Signal input = voice(2, frames);
    // Files de 300 Ko chacune : sur le tas (la pile d'un programme Windows fait 1 Mo).
    kbve::Engine reference;
    const auto refQueues = std::make_unique<kbve::vst3::MeasurePacker>();  // ses files, lues directement
    kbve::AudioTelemetry& refVoice = refQueues->voice;
    kbve::PitchTelemetry& refPitch = refQueues->pitch;
    kbve::LevelTelemetry& refLevels = refQueues->levels;
    refQueues->attach(reference);
    kbve::Engine engine;
    const auto packerPtr = std::make_unique<kbve::vst3::MeasurePacker>();
    kbve::vst3::MeasurePacker& packer = *packerPtr;
    packer.attach(engine);
    const auto receiverPtr = std::make_unique<kbve::vst3::MeasureReceiver>();
    kbve::vst3::MeasureReceiver& receiver = *receiverPtr;
    std::vector<kbve::vst3::MeasureBlock> pool(4);
    std::size_t sent = 0;
    const auto acquire = [&](std::uint32_t& size) -> void* {
        size = sizeof(kbve::vst3::MeasureBlock);
        return &pool[sent % pool.size()];
    };
    const auto send = [&] { CHECK(receiver.receive(&pool[sent++ % pool.size()], sizeof(kbve::vst3::MeasureBlock))); };
    for (kbve::Engine* e : {&reference, &engine}) {
        e->setParams(kbve::presets::klubbotOriginal());
        e->prepare({kRate, kBlock, 2});
    }
    Signal a = input, b = input;
    for (int start = 0; start < frames; start += kBlock) {
        const int n = std::min(kBlock, frames - start);
        float* pa[2] = {a[0].data() + start, a[1].data() + start};
        float* pb[2] = {b[0].data() + start, b[1].data() + start};
        reference.process(pa, 2, n);
        engine.process(pb, 2, n);
        packer.flush(kRate, engine.faults(), acquire, send);
    }
    CHECK(identical(a, b));  // mesurer ne change pas le son
    CHECK(sent > 10 && receiver.sampleRate.load() == kRate && receiver.faults.load() == 0);
    // Voix : la même suite d'échantillons (le dernier bloc, pas encore plein, n'est pas envoyé).
    std::vector<float> expected(70000), got(70000);
    const std::size_t ne = refVoice.pop(expected.data(), expected.size()), ng = receiver.voice.pop(got.data(), got.size());
    CHECK(ne == static_cast<std::size_t>(frames) && ng > ne - kbve::vst3::MeasureBlock::kSendAt && ng <= ne);
    CHECK(std::memcmp(expected.data(), got.data(), ng * sizeof(float)) == 0);
    // Hauteur : les mêmes estimations, dans l'ordre.
    std::vector<kbve::PitchFrame> refFrames;
    kbve::PitchFrame p;
    while (refPitch.pop(p)) refFrames.push_back(p);
    std::size_t k = 0;
    bool samePitch = !refFrames.empty();
    while (receiver.pitch.pop(p)) {
        samePitch = samePitch && k < refFrames.size() && p.time == refFrames[k].time && p.voiced == refFrames[k].voiced &&
                    p.midi == refFrames[k].midi && p.offset == refFrames[k].offset;
        ++k;
    }
    CHECK(samePitch && k > 0);
    // Niveaux et coût : cumuls des mesures du moteur (crêtes exactes, sommes à l'arrondi près).
    kbve::LevelFrame refTotal, total, f;
    while (refLevels.pop(f)) kbve::vst3::mergeLevels(refTotal, f);
    while (receiver.levels.pop(f)) kbve::vst3::mergeLevels(total, f);
    CHECK(total.outputPeak == refTotal.outputPeak && total.inputSidePeak == refTotal.inputSidePeak);
    CHECK(total.frames > 0 && total.frames <= refTotal.frames && total.samples == 2 * total.frames);
    kbve::LoadFrame load;
    int loadFrames = 0;
    while (receiver.load.pop(load)) loadFrames += load.frames;
    CHECK(loadFrames == total.frames && load.seconds >= 0.0f);

    // Sans échange (hôte sans connexion, interface fermée) : les files sont vidées à chaque bloc, rien ne déborde.
    kbve::Engine lone;
    const auto alonePtr = std::make_unique<kbve::vst3::MeasurePacker>();
    kbve::vst3::MeasurePacker& alone = *alonePtr;
    alone.attach(lone);
    lone.setParams(kbve::presets::klubbotOriginal());
    lone.prepare({kRate, kBlock, 2});
    bool drained = true;
    Signal c = voice(2, 3 * frames);  // plus que la capacité des files
    for (int start = 0; start + kBlock <= 3 * frames; start += kBlock) {
        float* pc[2] = {c[0].data() + start, c[1].data() + start};
        lone.process(pc, 2, kBlock);
        alone.flush(kRate, 0, [](std::uint32_t&) -> void* { return nullptr; }, [] {});
        float probe = 0.0f;
        drained = drained && alone.voice.pop(&probe, 1) == 0;
    }
    CHECK(drained);

    kbve::vst3::MeasureBlock bad;
    bad.version = 99;
    CHECK(!receiver.receive(&bad, sizeof bad) && !receiver.receive(&bad, 16) && !receiver.receive(nullptr, sizeof bad));
}

void testEditorAndModel() {
    // La fenêtre : créée à la demande de l'hôte, à sa taille d'ouverture, redimensionnable mais pas en deçà du minimum.
    // Le modèle qu'elle lit suit l'hôte : un réglage, un preset choisi, l'état d'un projet (notes permises comprises).
    IPtr<kbve::vst3::Controller> controller = owned(new kbve::vst3::Controller);
    controller->initialize(nullptr);
    IPtr<IPlugView> view = owned(controller->createView(ViewType::kEditor));
    CHECK(view != nullptr && controller->createView("autre chose") == nullptr);
    if (view) {
        ViewRect size;
        CHECK(view->getSize(&size) == kResultOk && size.getWidth() == kbve::vst3::Editor::kWidth &&
              size.getHeight() == kbve::vst3::Editor::kHeight);
        CHECK(view->canResize() == kResultTrue);
        ViewRect tiny(0, 0, 100, 80);
        CHECK(view->checkSizeConstraint(&tiny) == kResultTrue && tiny.getWidth() == kbve::vst3::Editor::kMinWidth &&
              tiny.getHeight() == kbve::vst3::Editor::kMinHeight);
    }

    const kbve::Parameter& shift = *kbve::findParameter("pitch.shift");
    controller->setParamNormalized(shift.number, normalizedOf("pitch.shift", 2.0));
    CHECK(controller->model().values.pitch.shiftSemitones == 2.0);
    controller->setParamNormalized(kbve::kQuickPitch.number, kbve::quickToNormalized(kbve::kQuickPitch, -1.5));
    controller->setParamNormalized(kbve::vst3::kBypassId, 1.0);
    CHECK(controller->model().quick.pitch == -1.5 && controller->model().bypass);
    const int geant = kbve::vst3::presetIndexOf("geant");
    controller->setParamNormalized(kbve::vst3::kProgramId, kbve::vst3::presetNormalized(geant));
    CHECK(controller->model().program == geant && kbve::sameParameters(controller->model().values, kbve::presets::geant()));

    kbve::vst3::PluginState s;
    kbve::setParameter(s.values, *kbve::findParameter("correction.notes"), 0b000010000101);  // pas un réglage de l'hôte
    std::string text = kbve::vst3::writeState(s);
    MemoryStream stream(const_cast<char*>(text.data()), static_cast<TSize>(text.size()));
    CHECK(controller->setComponentState(&stream) == kResultOk);
    CHECK(kbve::sameParameters(controller->model().values, s.values) && !controller->model().bypass);
    controller->terminate();
}

void testAllowedNotes() {
    // Notes permises (pas un réglage de l'hôte) : la fenêtre les envoie au traitement par un message. Envoyées, elles
    // sont déjà dans l'état écrit ; le bloc suivant les prend ; un masque hors plage est ramené à 12 notes ; un message
    // sans masque est refusé ; un état relu remplace des notes envoyées avant lui.
    IPtr<kbve::vst3::Processor> processor = owned(new kbve::vst3::Processor);
    processor->initialize(nullptr);
    const auto send = [&processor](bool withMask, int64 mask) {
        IPtr<HostMessage> message = owned(new HostMessage);
        message->setMessageID(kbve::vst3::kNotesMessage);
        if (withMask) message->getAttributes()->setInt(kbve::vst3::kNotesAttribute, mask);
        return processor->notify(message);
    };
    const unsigned mask = 0b000010000101u;
    CHECK(send(true, mask) == kResultOk && processor->state().values.pitch.correction.allowedNotes == mask);
    SpeakerArrangement stereo = SpeakerArr::kStereo;
    processor->setBusArrangements(&stereo, 1, &stereo, 1);
    ProcessSetup setup{kRealtime, kSample32, kBlock, kRate};
    processor->setupProcessing(setup);
    processor->setActive(true);
    processor->setProcessing(true);
    Signal io = voice(2, kBlock);
    float* channels[2] = {io[0].data(), io[1].data()};
    AudioBusBuffers in{}, out{};
    in.numChannels = out.numChannels = 2;
    in.channelBuffers32 = out.channelBuffers32 = channels;
    ProcessData data;
    data.processMode = kRealtime;
    data.symbolicSampleSize = kSample32;
    data.numSamples = kBlock;
    data.numInputs = data.numOutputs = 1;
    data.inputs = &in;
    data.outputs = &out;
    processor->process(data);  // le bloc prend les notes
    CHECK(processor->state().values.pitch.correction.allowedNotes == mask);
    CHECK(send(true, 99999) == kResultOk && processor->state().values.pitch.correction.allowedNotes == 4095u);
    CHECK(send(false, 0) == kResultFalse && processor->state().values.pitch.correction.allowedNotes == 4095u);
    processor->setProcessing(false);
    processor->setActive(false);
    kbve::vst3::PluginState s;
    kbve::setParameter(s.values, *kbve::findParameter("correction.notes"), 0b100000000001);
    std::string text = kbve::vst3::writeState(s);
    CHECK(send(true, mask) == kResultOk);
    MemoryStream stream(const_cast<char*>(text.data()), static_cast<TSize>(text.size()));
    CHECK(processor->setState(&stream) == kResultOk && processor->state().values.pitch.correction.allowedNotes == 0b100000000001u);
    processor->terminate();
}

bool pressKey(kbve::vst3::PluginWindow& window, kbve::viz::Key key) {
    kbve::viz::KeyEvent e;
    e.key = key;
    return window.key(e);
}

void typeText(kbve::vst3::PluginWindow& window, const std::string& ascii) {
    for (char ch : ascii) {
        kbve::viz::KeyEvent e;
        e.key = kbve::viz::Key::Character;
        e.character = static_cast<char32_t>(ch);
        window.key(e);
    }
}

void testLibrary() {
    namespace fs = std::filesystem;
    using kbve::viz::Key;
    // L'état propre au contrôleur (le projet l'enregistre après celui du traitement) : le preset personnel chargé et
    // ses valeurs d'origine ; rien pour un preset d'usine ; un texte qui n'en est pas un est refusé sans rien changer.
    kbve::vst3::ControllerState mine;
    mine.userPreset = "Mon robot";
    mine.reference = kbve::presets::geant();
    mine.reference.pitch.shiftSemitones = -3.5;
    kbve::vst3::ControllerState back;
    back.userPreset = "autre";
    CHECK(kbve::vst3::readControllerState(kbve::vst3::writeControllerState({}), back) && back.userPreset.empty());
    CHECK(kbve::vst3::readControllerState(kbve::vst3::writeControllerState(mine), back) && back.userPreset == mine.userPreset &&
          kbve::sameParameters(back.reference, mine.reference));
    CHECK(!kbve::vst3::readControllerState("autre-chose 1\n", back) && back.userPreset == mine.userPreset);
    CHECK(!kbve::vst3::readControllerState("kb-voice-engine.vst3-controller 2\n", back));
    CHECK(!kbve::vst3::readControllerState("kb-voice-engine.vst3-controller 1\n\npas un preset", back) && back.userPreset == mine.userPreset);

    // La bibliothèque, dans un dossier temporaire : enregistrer, dupliquer, renommer, supprimer, exporter, importer.
    const fs::path root = fs::temp_directory_path() / ("kbve-vst3-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const fs::path folder = root / "Presets", files = root / "Fichiers";
    fs::create_directories(files);
    IPtr<kbve::vst3::Controller> controller = owned(new kbve::vst3::Controller);
    controller->setPresetsFolder(folder);
    controller->initialize(nullptr);
    CHECK(controller->presetsFolder() == folder);
    const kbve::Parameter& shift = *kbve::findParameter("pitch.shift");
    const int geant = kbve::vst3::presetIndexOf("geant");
    const auto users = [&folder] { return kbve::PresetLibrary(folder).list(kbve::presets::klubbotOriginal()); };
    const auto has = [&users](const std::string& name) {
        for (const kbve::PresetLibrary::Entry& e : users())
            if (e.name == name) return true;
        return false;
    };
    {
        kbve::vst3::PluginWindow window(*controller);
        const auto refresh = [&] { window.sync(controller->model(), controller->reference()); };
        window.loadFactoryPreset(geant);
        controller->setParamNormalized(shift.number, normalizedOf("pitch.shift", -3.5));
        refresh();

        // Enregistrer un preset d'usine retouché : le tiroir s'ouvre sur un nom proposé (« Géant (perso) ») ; Entrée le
        // garde ; le preset personnel devient le preset chargé, sa référence les valeurs enregistrées.
        window.quickSave();
        CHECK(window.libraryOpen() && window.surface().editing());
        CHECK(pressKey(window, Key::Enter) && !window.surface().editing());
        refresh();
        std::vector<kbve::PresetLibrary::Entry> list = users();
        CHECK(list.size() == 1 && controller->userPreset() == list[0].name && list[0].params.pitch.shiftSemitones == -3.5);
        CHECK(list[0].name.rfind(kbve::vst3::Texts::instance().get("Preset.Name.geant", ""), 0) == 0);
        CHECK(window.toastText().find(list[0].name) != std::string::npos);
        CHECK(kbve::sameParameters(controller->reference(), controller->model().values));

        // À jour : rien à écrire. Retouché : remplacé sur place, la référence suit.
        window.quickSave();
        CHECK(users().size() == 1 && !window.surface().editing());
        controller->setParamNormalized(shift.number, normalizedOf("pitch.shift", -2.0));
        refresh();
        window.quickSave();
        list = users();
        CHECK(list.size() == 1 && list[0].params.pitch.shiftSemitones == -2.0 && controller->reference().pitch.shiftSemitones == -2.0);

        // Dupliquer sous un nom tapé, puis sous le même nom : le second reçoit un numéro.
        window.pressDuplicate();
        typeText(window, "Robot B");
        pressKey(window, Key::Enter);
        refresh();
        CHECK(controller->userPreset() == "Robot B" && users().size() == 2);
        window.pressDuplicate();
        typeText(window, "Robot B");
        pressKey(window, Key::Enter);
        refresh();
        CHECK(controller->userPreset() == "Robot B (2)" && users().size() == 3);

        // Renommer : le même nom à la casse près se renomme sur place ; un nom pris reçoit un numéro ; Échap renonce,
        // puis referme le tiroir.
        window.pressRename();
        typeText(window, "ROBOT B (2)");
        pressKey(window, Key::Enter);
        refresh();
        CHECK(controller->userPreset() == "ROBOT B (2)" && has("ROBOT B (2)") && users().size() == 3);
        window.pressRename();
        typeText(window, "Robot B");
        pressKey(window, Key::Enter);
        refresh();
        CHECK(controller->userPreset() == "Robot B (2)" && users().size() == 3);
        window.pressRename();
        typeText(window, "zzz");
        CHECK(pressKey(window, Key::Escape) && window.libraryOpen() && controller->userPreset() == "Robot B (2)");
        CHECK(pressKey(window, Key::Escape) && !window.libraryOpen());

        // Supprimer : armé au premier appui, fait au second ; le preset des filtres neufs est chargé.
        window.pressDelete();
        CHECK(users().size() == 3 && controller->userPreset() == "Robot B (2)");
        window.pressDelete();
        refresh();
        CHECK(users().size() == 2 && controller->userPreset().empty() &&
              controller->model().program == kbve::vst3::presetIndexOf("klubbot_original"));

        // Charger un preset personnel (nom à la casse près), l'exporter, le réimporter : il revient numéroté, chargé.
        CHECK(window.loadUserPreset("robot b") && controller->userPreset() == "Robot B" && controller->model().values.pitch.shiftSemitones == -2.0);
        refresh();
        CHECK(window.exportFile((files / "export").u8string()) && fs::exists(files / "export.kbvoice"));
        CHECK(window.importFile((files / "export.kbvoice").u8string()) && controller->userPreset() == "Robot B (2)" && users().size() == 3);
        {
            std::FILE* f = std::fopen((files / "faux.kbvoice").string().c_str(), "wb");
            if (f != nullptr) {
                std::fputs("pas un preset", f);
                std::fclose(f);
            }
        }
        CHECK(!window.importFile((files / "faux.kbvoice").u8string()) && users().size() == 3);
        CHECK(!window.loadUserPreset("absent"));
    }

    // Le projet garde le preset personnel (état du contrôleur) ; l'état du traitement relu ensuite ne l'efface pas ;
    // un preset d'usine choisi par l'hôte, si.
    MemoryStream saved;
    CHECK(controller->getState(&saved) == kResultOk);
    saved.seek(0, IBStream::kIBSeekSet, nullptr);
    IPtr<kbve::vst3::Controller> other = owned(new kbve::vst3::Controller);
    other->initialize(nullptr);
    CHECK(other->setState(&saved) == kResultOk && other->userPreset() == "Robot B (2)" &&
          kbve::sameParameters(other->reference(), controller->reference()));
    std::string component = kbve::vst3::writeState(controller->model());
    MemoryStream forOther(const_cast<char*>(component.data()), static_cast<TSize>(component.size()));
    CHECK(other->setComponentState(&forOther) == kResultOk && other->userPreset() == "Robot B (2)");
    other->setParamNormalized(kbve::vst3::kProgramId, kbve::vst3::presetNormalized(geant));
    CHECK(other->userPreset().empty() && kbve::sameParameters(other->reference(), kbve::presets::geant()));
    other->terminate();
    controller->terminate();
    std::error_code ignored;
    fs::remove_all(root, ignored);
}

void testHistory() {
    namespace fs = std::filesystem;
    using kbve::viz::Key;
    // L'historique, l'A/B, la fiche des paramètres et les préférences, dans un dossier temporaire (presets personnels,
    // fichier des préférences).
    const fs::path root = fs::temp_directory_path() / ("kbve-vst3-historique-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);
    IPtr<kbve::vst3::Controller> controller = owned(new kbve::vst3::Controller);
    controller->setPresetsFolder(root / "Presets");
    controller->initialize(nullptr);
    const kbve::Parameter& mix = *kbve::findParameter("ringmod.mix");
    const int original = kbve::vst3::presetIndexOf("klubbot_original"), geant = kbve::vst3::presetIndexOf("geant");
    auto& history = controller->window.history;
    const auto mixNow = [&] { return mix.get(controller->model().values); };
    const auto ctrl = [](char32_t ch, bool shift = false) {
        kbve::viz::KeyEvent e;
        e.key = Key::Character;
        e.character = ch;
        e.modifiers.control = true;
        e.modifiers.shift = shift;
        return e;
    };
    {
        kbve::vst3::PluginWindow window(*controller);
        const auto refresh = [&] { window.sync(controller->model(), controller->reference()); };
        refresh();
        CHECK(!history.canUndo() && !history.canRedo());

        // Un réglage changé dans la fenêtre : gardé, avec son libellé (« Dosage 50 % → 40 % »). Une valeur venue de
        // l'hôte (automation) ne l'est pas.
        const double before = mixNow();
        window.edit(mix.number, kbve::toNormalized(mix, 0.4));
        refresh();
        const std::string arrow = "\xE2\x86\x92";
        CHECK(mixNow() == 0.4 && history.canUndo() && history.undoLabel().find(arrow) != std::string::npos);
        CHECK(history.undoLabel().find(kbve::formatValue(mix, 0.4, kbve::vst3::Texts::instance().language())) != std::string::npos);
        const std::string mixLabel = history.undoLabel();
        controller->setParamNormalized(mix.number, kbve::toNormalized(mix, 0.45));
        controller->setParamNormalized(mix.number, kbve::toNormalized(mix, 0.4));
        refresh();
        CHECK(history.undoLabel() == mixLabel);

        // Un preset d'usine : « Preset : ancien → nouveau ».
        window.loadFactoryPreset(geant);
        refresh();
        CHECK(controller->model().program == geant &&
              history.undoLabel().find(kbve::vst3::Texts::instance().get("Preset.Name.geant", "")) != std::string::npos);

        // Annuler : le preset d'avant revient, avec sa retouche ; puis la valeur d'origine. Rétablir refait les deux.
        window.undo();
        refresh();
        CHECK(controller->model().program == original && mixNow() == 0.4 && history.canRedo() && history.undoLabel() == mixLabel);
        window.undo();
        refresh();
        CHECK(mixNow() == before && !history.canUndo() && history.canRedo());
        window.undo();  // rien à annuler : rien ne bouge
        CHECK(mixNow() == before);
        window.redo();
        window.redo();
        refresh();
        CHECK(controller->model().program == geant && kbve::sameParameters(controller->model().values, kbve::presets::geant()) &&
              !history.canRedo());

        // Les raccourcis : Ctrl+Z, Ctrl+Y, Ctrl+Maj+Z, aussi rendus en caractères de contrôle ; une lettre seule reste à
        // l'hôte.
        CHECK(window.key(ctrl(U'z')) && controller->model().program == original);
        CHECK(window.key(ctrl(U'y')) && controller->model().program == geant);
        CHECK(window.key(ctrl(0x1A)) && controller->model().program == original);
        CHECK(window.key(ctrl(U'Z', true)) && controller->model().program == geant);
        kbve::viz::KeyEvent plain;
        plain.key = Key::Character;
        plain.character = U'z';
        CHECK(!window.key(plain) && !window.key(ctrl(U's')) && controller->model().program == geant);

        // Un geste sans effet n'est pas gardé (Rétablir reste possible).
        window.undo();
        refresh();
        const double geantMix = mixNow();
        window.edit(mix.number, kbve::toNormalized(mix, geantMix));
        CHECK(history.canRedo());
        window.redo();
        refresh();

        // Un réglage rapide : son libellé le dit ; annulé, il revient.
        window.edit(kbve::kQuickPitch.number, kbve::quickToNormalized(kbve::kQuickPitch, 2.0));
        refresh();
        CHECK(controller->model().quick.pitch == 2.0 && history.canUndo());
        window.undo();
        refresh();
        CHECK(controller->model().quick.pitch == 0.0);
        window.redo();
        window.undo();
        refresh();

        // Un preset personnel enregistré : annuler revient au preset d'usine, rétablir au preset personnel et à sa
        // référence (le fichier, lui, reste).
        window.edit(mix.number, kbve::toNormalized(mix, 0.3));
        refresh();
        window.quickSave();
        CHECK(window.surface().editing() && pressKey(window, Key::Enter));
        refresh();
        const std::string saved = controller->userPreset();
        CHECK(!saved.empty() && history.undoLabel().find(saved) != std::string::npos);
        window.openLibrary(false, true);
        window.undo();
        refresh();
        CHECK(controller->userPreset().empty() && controller->model().program == geant && mixNow() == 0.3);
        window.redo();
        refresh();
        CHECK(controller->userPreset() == saved && controller->reference().ringModulator.mix == 0.3);

        // A/B : B reçoit d'abord une copie de A ; chaque emplacement garde son état ; « A → B » copie celui qui est
        // affiché. Changer d'emplacement n'entre pas dans l'historique.
        const std::string lastLabel = history.undoLabel();
        CHECK(window.slot() == 0);
        window.showSlot(1);
        refresh();
        CHECK(window.slot() == 1 && mixNow() == 0.3 && controller->userPreset() == saved);
        window.loadFactoryPreset(original);
        window.edit(mix.number, kbve::toNormalized(mix, 0.7));
        refresh();
        window.showSlot(0);
        refresh();
        CHECK(window.slot() == 0 && mixNow() == 0.3 && controller->userPreset() == saved && controller->model().program == geant);
        window.showSlot(1);
        refresh();
        CHECK(mixNow() == 0.7 && controller->model().program == original && controller->userPreset().empty());
        window.copyToOtherSlot();
        window.showSlot(0);
        refresh();
        CHECK(window.slot() == 0 && mixNow() == 0.7 && controller->model().program == original);
        CHECK(history.undoLabel() != lastLabel);  // les gestes faits sur B, eux, y sont

        // La fiche des paramètres : « ? » l'ouvre, Échap la referme ; posée sur le tiroir, Échap la referme d'abord.
        kbve::viz::KeyEvent question;
        question.key = Key::Character;
        question.character = U'?';
        question.modifiers.shift = true;
        CHECK(window.key(question) && window.settingsOpen());
        CHECK(pressKey(window, Key::Escape) && !window.settingsOpen());
        window.openLibrary(true, true);
        window.openSettings(true);
        CHECK(pressKey(window, Key::Escape) && !window.settingsOpen() && window.libraryOpen());
        CHECK(pressKey(window, Key::Escape) && !window.libraryOpen());

        // Préférences : écrites dans leur fichier, reprises par une autre fenêtre ; sans fichier, rien d'écrit.
        auto& shared = kbve::vst3::SharedPreferences::instance();
        const fs::path file = root / "preferences.ini";
        shared.setFile(file);
        CHECK(shared.get() == kbve::DisplayPreferences{});
        const unsigned generation = shared.generation();
        const kbve::DisplayPreferences dark{kbve::DisplayPreferences::Theme::Dark, false};
        window.setPreferences(dark);
        kbve::DisplayPreferences read;
        CHECK(kbve::preferences::load(file, read) && read == dark && shared.generation() > generation);
        shared.setFile(file);  // relu
        CHECK(shared.get() == dark);
        kbve::vst3::PluginWindow other(*controller);
        other.setPreferences(dark);  // les mêmes : rien ne change
        CHECK(shared.generation() == generation + 2);
        shared.setFile({});
        window.setPreferences({});
        CHECK(shared.get() == kbve::DisplayPreferences{} && kbve::preferences::load(file, read) && read == dark);
    }

    // L'hôte relit un état (projet ouvert) : l'historique et les emplacements repartent de zéro.
    CHECK(history.canUndo() || history.canRedo());
    std::string component = kbve::vst3::writeState(controller->model());
    MemoryStream stream(const_cast<char*>(component.data()), static_cast<TSize>(component.size()));
    CHECK(controller->setComponentState(&stream) == kResultOk && !history.canUndo() && !history.canRedo() &&
          controller->window.slots.current() == kbve::ABSlots<kbve::vst3::EditSnapshot>::Slot::A);
    controller->terminate();
    std::error_code ignored;
    fs::remove_all(root, ignored);
}

void testLatency() {
    // Latence déclarée à l'hôte : celle du moteur, à la fréquence choisie.
    for (double rate : {44100.0, 48000.0}) {
        IPtr<kbve::vst3::Processor> processor = owned(new kbve::vst3::Processor);
        processor->initialize(nullptr);
        ProcessSetup setup{kRealtime, kSample32, kBlock, rate};
        processor->setupProcessing(setup);
        processor->setActive(true);
        kbve::Engine engine;
        engine.prepare({rate, kBlock, 2});
        CHECK(processor->getLatencySamples() == static_cast<uint32>(engine.latencySamples()) && engine.latencySamples() > 0);
        processor->setActive(false);
        processor->terminate();
    }
}

void testBundleFonts() {
    // Le dossier des polices du paquet, d'après le chemin du binaire, barre finale comprise (VSTGUI y colle « Fonts »).
    CHECK(kbve::vst3::bundleResources("C:\\Program Files\\Common Files\\VST3\\KB Voice Engine.vst3\\Contents\\x86_64-win\\KB Voice Engine.vst3") ==
          "C:\\Program Files\\Common Files\\VST3\\KB Voice Engine.vst3\\Contents\\Resources\\");
    CHECK(kbve::vst3::bundleResources("D:/x/KB Voice Engine.vst3/Contents/x86_64-win/KB Voice Engine.vst3") ==
          "D:/x/KB Voice Engine.vst3/Contents\\Resources\\");
    CHECK(kbve::vst3::bundleResources("KB Voice Engine.vst3").empty());
}

}  // namespace

int main() {
    // Les préférences de l'ordinateur ne sont ni lues ni écrites : celles par défaut, sauf dans testHistory.
    kbve::vst3::SharedPreferences::instance().setFile({});
    testParameters();
    testRendering();
    testState();
    testPrograms();
    testMeasures();
    testEditorAndModel();
    testAllowedNotes();
    testLibrary();
    testHistory();
    testLatency();
    testBundleFonts();
    if (g_failures == 0) std::printf("Tous les tests du plugin passent (%d vérifications).\n", g_checks);
    else std::fprintf(stderr, "%d échec(s) sur %d vérifications.\n", g_failures, g_checks);
    return g_failures == 0 ? 0 : 1;
}
