#include "Processor.h"

#include <algorithm>
#include <cstring>

#include "Ids.h"
#include "kbve/Presets.h"

namespace kbve::vst3 {

using namespace Steinberg;
using namespace Steinberg::Vst;

Processor::Processor() {
    setControllerClass(kControllerUID);
    engine_.setParams(presets::klubbotOriginal());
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
        SpeakerArrangement arrangement = SpeakerArr::kStereo;
        getBusArrangement(kOutput, 0, arrangement);
        channels_ = std::max(1, SpeakerArr::getChannelCount(arrangement));
        engine_.prepare({processSetup.sampleRate, std::max(1, static_cast<int>(processSetup.maxSamplesPerBlock)), channels_});
    }
    return AudioEffect::setActive(state);
}

uint32 PLUGIN_API Processor::getLatencySamples() {
    return static_cast<uint32>(std::max(0, engine_.latencySamples()));
}

uint32 PLUGIN_API Processor::getTailSamples() {
    // Écho et réverbération peuvent sonner longtemps après la voix : l'hôte continue d'appeler le traitement.
    return kInfiniteTail;
}

tresult PLUGIN_API Processor::process(ProcessData& data) {
    if (data.numSamples <= 0 || data.numInputs == 0 || data.numOutputs == 0) return kResultOk;  // sans audio
    if (data.symbolicSampleSize != kSample32) return kResultFalse;
    AudioBusBuffers& in = data.inputs[0];
    AudioBusBuffers& out = data.outputs[0];
    const int channels = std::min({static_cast<int>(in.numChannels), static_cast<int>(out.numChannels), channels_});
    const std::size_t bytes = static_cast<std::size_t>(data.numSamples) * sizeof(float);
    for (int c = 0; c < static_cast<int>(out.numChannels); ++c) {
        float* target = out.channelBuffers32[c];
        const bool silent = c >= channels || ((in.silenceFlags >> c) & 1) != 0;
        if (silent) std::memset(target, 0, bytes);
        else if (in.channelBuffers32[c] != target) std::memcpy(target, in.channelBuffers32[c], bytes);
    }
    engine_.process(out.channelBuffers32, channels, data.numSamples);  // en place, sur la sortie
    out.silenceFlags = 0;
    return kResultOk;
}

tresult PLUGIN_API Processor::setState(IBStream* /*state*/) {
    return kResultOk;  // pas encore d'état (jalon 3, lot 3)
}

tresult PLUGIN_API Processor::getState(IBStream* /*state*/) {
    return kResultOk;
}

}  // namespace kbve::vst3
