#include "Processor.h"

#include <algorithm>
#include <cstring>
#include <thread>
#include <type_traits>

#include "Ids.h"
#include "Programs.h"
#include "kbve/ParameterValues.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"

namespace kbve::vst3 {

using namespace Steinberg;
using namespace Steinberg::Vst;

static_assert(std::is_trivially_copyable_v<PluginState>, "copier l'état dans le fil audio ne doit rien allouer");

namespace {

/// Verrou sans attente pour le fil audio (tryLock), avec attente pour le fil de l'hôte (lock).
bool tryLock(std::atomic<bool>& lock) noexcept { return !lock.exchange(true, std::memory_order_acquire); }
void lock(std::atomic<bool>& lock) noexcept {
    while (!tryLock(lock)) std::this_thread::yield();
}
void unlock(std::atomic<bool>& lock) noexcept { lock.store(false, std::memory_order_release); }

}  // namespace

Processor::Processor()
    : exchange_(this, [](DataExchangeHandler::Config& config, const ProcessSetup&) {
          config.blockSize = sizeof(MeasureBlock);
          config.numBlocks = 32;  // plus de 0,7 s de voix à 44,1 kHz : l'interface a de la marge
          config.alignment = 32;
          config.userContextID = 0;
          return true;
      }) {
    setControllerClass(kControllerUID);
    (void)kbve::presets::factoryPresets();  // liste construite ici, jamais dans le fil audio
    measures_.attach(engine_);
    for (const kbve::Parameter& p : kbve::parameters())
        if (kbve::isAutomatable(p) && p.number < kMaxNumber) byNumber_[p.number] = &p;
    snapshot_ = current_;
    engine_.setParams(effective());
}

tresult PLUGIN_API Processor::initialize(FUnknown* context) {
    const tresult result = AudioEffect::initialize(context);
    if (result != kResultOk) return result;
    addAudioInput(STR16("Stereo In"), SpeakerArr::kStereo);
    addAudioOutput(STR16("Stereo Out"), SpeakerArr::kStereo);
    return kResultOk;
}

tresult PLUGIN_API Processor::setBusArrangements(SpeakerArrangement* inputs, int32 numIns, SpeakerArrangement* outputs,
                                                 int32 numOuts) {
    // Une entrée et une sortie de même format : mono ou stéréo. Autre demande : refusée, le format reste le même.
    if (numIns != 1 || numOuts != 1) return kResultFalse;
    const int32 channels = SpeakerArr::getChannelCount(inputs[0]);
    if ((channels != 1 && channels != 2) || SpeakerArr::getChannelCount(outputs[0]) != channels) return kResultFalse;
    getAudioInput(0)->setArrangement(inputs[0]);
    getAudioInput(0)->setName(channels == 1 ? STR16("Mono In") : STR16("Stereo In"));
    getAudioOutput(0)->setArrangement(outputs[0]);
    getAudioOutput(0)->setName(channels == 1 ? STR16("Mono Out") : STR16("Stereo Out"));
    return kResultTrue;
}

tresult PLUGIN_API Processor::canProcessSampleSize(int32 symbolicSampleSize) {
    return symbolicSampleSize == kSample32 ? kResultTrue : kResultFalse;
}

tresult PLUGIN_API Processor::setActive(TBool state) {
    if (state) {
        // Hors du fil audio : le moteur peut allouer ses tampons à la fréquence et au format choisis par l'hôte.
        takePendingState();
        SpeakerArrangement arrangement = SpeakerArr::kStereo;
        getBusArrangement(kOutput, 0, arrangement);
        channels_ = std::clamp(SpeakerArr::getChannelCount(arrangement), 1, 2);
        engine_.setParams(effective());
        engine_.prepare({processSetup.sampleRate, std::max(1, static_cast<int>(processSetup.maxSamplesPerBlock)), channels_});
        measures_.reset();
        exchange_.onActivate(processSetup);
    } else {
        exchange_.onDeactivate();
        measures_.reset();
        // Fil audio arrêté : la copie lue par l'hôte reçoit les derniers réglages, quitte à attendre une lecture.
        lock(snapshotLock_);
        snapshot_ = current_;
        snapshotStale_ = false;
        unlock(snapshotLock_);
    }
    return AudioEffect::setActive(state);
}

tresult PLUGIN_API Processor::connect(IConnectionPoint* other) {
    const tresult result = AudioEffect::connect(other);
    exchange_.onConnect(other, getHostContext());
    return result;
}

tresult PLUGIN_API Processor::disconnect(IConnectionPoint* other) {
    exchange_.onDisconnect(other);
    return AudioEffect::disconnect(other);
}

tresult PLUGIN_API Processor::setProcessing(TBool state) {
    // Peut être appelé depuis le fil audio : rien n'y attend.
    takePendingState();
    if (snapshotStale_) publishState();
    return AudioEffect::setProcessing(state);
}

uint32 PLUGIN_API Processor::getLatencySamples() {
    return static_cast<uint32>(std::max(0, engine_.latencySamples()));
}

uint32 PLUGIN_API Processor::getTailSamples() {
    // Écho et réverbération peuvent sonner longtemps après la voix : l'hôte continue d'appeler le traitement.
    return kInfiniteTail;
}

kbve::EngineParams Processor::effective() const noexcept {
    kbve::EngineParams e = kbve::withQuickSettings(current_.values, current_.quick);
    if (current_.bypass) {  // la voix d'origine seule, retardée de la latence ; le moteur fond le passage
        e.master.mix = 0.0;
        e.master.outputDb = 0.0;
    }
    return e;
}

void Processor::takePendingState() noexcept {
    if (!pendingReady_.load(std::memory_order_acquire) || !tryLock(pendingLock_)) return;
    if (pendingReady_.load(std::memory_order_relaxed)) {
        current_ = pending_;
        pendingReady_.store(false, std::memory_order_relaxed);
        engine_.setParams(effective());
        snapshotStale_ = true;
    }
    unlock(pendingLock_);
}

void Processor::publishState() noexcept {
    if (!tryLock(snapshotLock_)) return;  // l'hôte lit la copie : ce sera au prochain bloc
    snapshot_ = current_;
    snapshotStale_ = false;
    unlock(snapshotLock_);
}

void Processor::applyChange(const Change& change) noexcept {
    const ParamID id = change.id;
    const ParamValue v = change.value;
    if (id == kBypassId) {
        current_.bypass = v >= 0.5;
    } else if (id == kProgramId) {  // un preset d'usine : tous les réglages du moteur prennent ses valeurs
        current_.program = presetIndex(v);
        current_.values = kbve::presets::factoryPresets()[static_cast<std::size_t>(current_.program)].make();
    } else if (id == kbve::kQuickIntensity.number) {
        current_.quick.intensity = kbve::quickFromNormalized(kbve::kQuickIntensity, v);
    } else if (id == kbve::kQuickPitch.number) {
        current_.quick.pitch = kbve::quickFromNormalized(kbve::kQuickPitch, v);
    } else if (id == kbve::kQuickVolume.number) {
        current_.quick.volume = kbve::quickFromNormalized(kbve::kQuickVolume, v);
    } else if (id < kMaxNumber && byNumber_[id] != nullptr) {
        const kbve::Parameter& p = *byNumber_[id];
        kbve::setParameter(current_.values, p, kbve::fromNormalizedKeeping(p, v, p.get(current_.values)));
    }
}

int Processor::collectChanges(IParameterChanges* changes, int32 numSamples) noexcept {
    if (changes == nullptr) return 0;
    int count = 0;
    const int32 queues = changes->getParameterCount();
    for (int32 q = 0; q < queues; ++q) {
        IParamValueQueue* queue = changes->getParameterData(q);
        if (queue == nullptr) continue;
        const int32 points = queue->getPointCount();
        for (int32 k = 0; k < points && count < kMaxChanges; ++k) {
            if (k < points - 1 && count >= kMaxChanges - kLastPoints) continue;  // trop de points : l'arrivée seule
            int32 offset = 0;
            ParamValue value = 0.0;
            if (queue->getPoint(k, offset, value) != kResultTrue) continue;
            changes_[static_cast<std::size_t>(count++)] = {std::clamp(offset, int32{0}, numSamples), queue->getParameterId(),
                                                           value};
        }
    }
    // Tri par instant, stable (deux points d'un même réglage gardent leur ordre) et sans allocation : par insertion,
    // les points d'une file étant déjà dans l'ordre.
    for (int i = 1; i < count; ++i) {
        const Change c = changes_[static_cast<std::size_t>(i)];
        int j = i - 1;
        while (j >= 0 && changes_[static_cast<std::size_t>(j)].offset > c.offset) {
            changes_[static_cast<std::size_t>(j + 1)] = changes_[static_cast<std::size_t>(j)];
            --j;
        }
        changes_[static_cast<std::size_t>(j + 1)] = c;
    }
    return count;
}

tresult PLUGIN_API Processor::process(ProcessData& data) {
    takePendingState();
    const int notes = pendingNotes_.exchange(-1, std::memory_order_acquire);
    if (notes >= 0) {
        current_.values.pitch.correction.allowedNotes = static_cast<unsigned>(notes);
        engine_.setParams(effective());
        snapshotStale_ = true;
    }
    const int32 numSamples = std::max(int32{0}, data.numSamples);
    const int count = collectChanges(data.inputParameterChanges, numSamples);
    const bool audio = numSamples > 0 && data.numInputs > 0 && data.numOutputs > 0;
    if (audio && data.symbolicSampleSize != kSample32) return kResultFalse;

    int channels = 0;
    float* out[2] = {nullptr, nullptr};
    if (audio) {
        AudioBusBuffers& in = data.inputs[0];
        AudioBusBuffers& output = data.outputs[0];
        channels = std::min({static_cast<int>(in.numChannels), static_cast<int>(output.numChannels), channels_});
        const std::size_t bytes = static_cast<std::size_t>(numSamples) * sizeof(float);
        for (int c = 0; c < static_cast<int>(output.numChannels); ++c) {
            float* target = output.channelBuffers32[c];
            const bool silent = c >= channels || ((in.silenceFlags >> c) & 1) != 0;
            if (silent) std::memset(target, 0, bytes);
            else if (in.channelBuffers32[c] != target) std::memcpy(target, in.channelBuffers32[c], bytes);
            if (c < 2) out[c] = target;
        }
        output.silenceFlags = 0;
    }

    // Le bloc, découpé aux changements de réglage : chacun s'applique à son échantillon.
    int next = 0;
    int32 position = 0;
    while (true) {
        bool changed = false;
        while (next < count && changes_[static_cast<std::size_t>(next)].offset <= position) {
            applyChange(changes_[static_cast<std::size_t>(next++)]);
            changed = true;
        }
        if (changed) {
            engine_.setParams(effective());
            snapshotStale_ = true;
        }
        if (position >= numSamples) break;
        const int32 end = next < count ? std::min(changes_[static_cast<std::size_t>(next)].offset, numSamples) : numSamples;
        if (audio && end > position) {
            float* segment[2] = {out[0] != nullptr ? out[0] + position : nullptr, out[1] != nullptr ? out[1] + position : nullptr};
            engine_.process(segment, channels, end - position);
        }
        position = end;
    }
    if (snapshotStale_) publishState();
    // Mesures du bloc vers le contrôleur (l'interface) : sans bloc libre, elles sont jetées.
    measures_.flush(
        processSetup.sampleRate, engine_.faults(),
        [this](std::uint32_t& size) -> void* {
            const DataExchangeBlock block = exchange_.getCurrentOrNewBlock();
            if (block.blockID == InvalidDataExchangeBlockID) return nullptr;
            size = block.size;
            return block.data;
        },
        [this] { exchange_.sendCurrentBlock(); });
    return kResultOk;
}

PluginState Processor::state() {
    PluginState s;
    lock(pendingLock_);
    const bool pending = pendingReady_.load(std::memory_order_relaxed);
    if (pending) s = pending_;  // reçu, pas encore pris par le fil audio : c'est déjà l'état du plugin
    unlock(pendingLock_);
    if (!pending) {
        lock(snapshotLock_);
        s = snapshot_;
        unlock(snapshotLock_);
    }
    const int notes = pendingNotes_.load(std::memory_order_acquire);  // envoyées, pas encore prises : déjà l'état
    if (notes >= 0) s.values.pitch.correction.allowedNotes = static_cast<unsigned>(notes);
    return s;
}

tresult PLUGIN_API Processor::setState(IBStream* stream) {
    // Remis au fil audio, qui le prend au début de son prochain bloc (ou à l'activation).
    std::string text;
    PluginState s;
    if (!readStream(stream, text) || !readState(text, s)) return kResultFalse;
    lock(pendingLock_);
    pending_ = s;
    pendingReady_.store(true, std::memory_order_release);
    pendingNotes_.store(-1, std::memory_order_release);  // des notes envoyées avant cet état ne le remplacent pas
    unlock(pendingLock_);
    return kResultOk;
}

tresult PLUGIN_API Processor::notify(IMessage* message) {
    if (message != nullptr && FIDStringsEqual(message->getMessageID(), kNotesMessage)) {
        int64 mask = 0;
        IAttributeList* attributes = message->getAttributes();
        if (attributes == nullptr || attributes->getInt(kNotesAttribute, mask) != kResultOk) return kResultFalse;
        pendingNotes_.store(static_cast<int>(std::clamp<int64>(mask, 0, 4095)), std::memory_order_release);
        return kResultOk;
    }
    return AudioEffect::notify(message);
}

tresult PLUGIN_API Processor::getState(IBStream* stream) {
    return writeStream(stream, writeState(state())) ? kResultOk : kResultFalse;
}

}  // namespace kbve::vst3
