#pragma once
#include "kbve/Engine.h"
#include "public.sdk/source/vst/vstaudioeffect.h"

namespace kbve::vst3 {

/// Le traitement du son : le moteur de KB Voice Engine dans une enveloppe VST3. Mono ou stéréo (entrée et sortie du
/// même format), échantillons 32 bits ; la latence du moteur est déclarée à l'hôte, qui la compense.
///
/// Jalon 3, lot 1 : le preset KlubBot Original, sans réglages ni état enregistré (lots suivants).
class Processor final : public Steinberg::Vst::AudioEffect {
public:
    Processor();
    static Steinberg::FUnknown* createInstance(void*) {
        return static_cast<Steinberg::Vst::IAudioProcessor*>(new Processor);
    }

    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown* context) override;
    Steinberg::tresult PLUGIN_API setBusArrangements(Steinberg::Vst::SpeakerArrangement* inputs, Steinberg::int32 numIns,
                                                     Steinberg::Vst::SpeakerArrangement* outputs,
                                                     Steinberg::int32 numOuts) override;
    Steinberg::tresult PLUGIN_API canProcessSampleSize(Steinberg::int32 symbolicSampleSize) override;
    Steinberg::tresult PLUGIN_API setActive(Steinberg::TBool state) override;
    Steinberg::uint32 PLUGIN_API getLatencySamples() override;
    Steinberg::uint32 PLUGIN_API getTailSamples() override;
    Steinberg::tresult PLUGIN_API process(Steinberg::Vst::ProcessData& data) override;
    Steinberg::tresult PLUGIN_API setState(Steinberg::IBStream* state) override;
    Steinberg::tresult PLUGIN_API getState(Steinberg::IBStream* state) override;

private:
    kbve::Engine engine_;
    int channels_ = 2;  ///< canaux du bus, fixés à l'activation
};

}  // namespace kbve::vst3
