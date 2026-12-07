#pragma once
#include <array>
#include <atomic>

#include "Measures.h"
#include "State.h"
#include "public.sdk/source/vst/utility/dataexchange.h"
#include "kbve/Engine.h"
#include "kbve/Parameters.h"
#include "public.sdk/source/vst/vstaudioeffect.h"

namespace kbve::vst3 {

/// Le traitement du son : le moteur de KB Voice Engine dans une enveloppe VST3. Mono ou stéréo (entrée et sortie du
/// même format), échantillons 32 bits ; la latence du moteur est déclarée à l'hôte, qui la compense.
///
/// - Réglages : ceux du moteur (valeurs exactes, retrouvées depuis la position normalisée sans dérive), les réglages
///   rapides et le contournement, appliqués à l'échantillon près : le bloc est découpé aux changements, le moteur
///   rendant le même son quel que soit le découpage.
/// - Contournement : par le dosage du moteur, fondu vers la voix d'origine retardée de la latence, sans clic.
/// - État (projet, preset de l'hôte) : State.h. L'hôte le lit et l'écrit depuis son fil à lui, pendant que le son
///   tourne : un état reçu est remis au fil audio au début d'un bloc, et l'état lu est une copie que le fil audio met
///   à jour quand il le peut. Le fil audio n'attend jamais : rien n'est alloué, verrouillé ni attendu dans process().
/// - Mesures pour l'interface (voix d'entrée, hauteur, niveaux, coût) : Measures.h, envoyées au contrôleur par
///   l'échange de données du SDK. Sans effet sur le son.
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
    Steinberg::tresult PLUGIN_API connect(Steinberg::Vst::IConnectionPoint* other) override;
    Steinberg::tresult PLUGIN_API disconnect(Steinberg::Vst::IConnectionPoint* other) override;
    Steinberg::tresult PLUGIN_API setProcessing(Steinberg::TBool state) override;
    Steinberg::uint32 PLUGIN_API getLatencySamples() override;
    Steinberg::uint32 PLUGIN_API getTailSamples() override;
    Steinberg::tresult PLUGIN_API process(Steinberg::Vst::ProcessData& data) override;
    Steinberg::tresult PLUGIN_API setState(Steinberg::IBStream* state) override;
    /// Message du contrôleur : les notes permises (Ids.h), prises par le fil audio au début de son prochain bloc.
    Steinberg::tresult PLUGIN_API notify(Steinberg::Vst::IMessage* message) override;
    Steinberg::tresult PLUGIN_API getState(Steinberg::IBStream* state) override;

    /// État tel que getState l'écrirait (fil de l'hôte).
    PluginState state();

private:
    struct Change {
        Steinberg::int32 offset;
        Steinberg::Vst::ParamID id;
        Steinberg::Vst::ParamValue value;
    };
    /// Points de changement d'un bloc. Au-delà de kMaxChanges - kLastPoints, les points intermédiaires d'une file sont
    /// sautés ; son dernier point, la valeur où elle arrive, est toujours gardé.
    static constexpr int kMaxChanges = 4096;
    static constexpr int kLastPoints = 256;
    static constexpr std::size_t kMaxNumber = 1200;  ///< numéros des réglages du moteur : moins de 1200

    int collectChanges(Steinberg::Vst::IParameterChanges* changes, Steinberg::int32 numSamples) noexcept;
    void applyChange(const Change& change) noexcept;
    kbve::EngineParams effective() const noexcept;
    void takePendingState() noexcept;
    void publishState() noexcept;

    kbve::Engine engine_;
    MeasurePacker measures_;
    Steinberg::Vst::DataExchangeHandler exchange_;
    PluginState current_;   ///< réglages en cours : fil audio (fil de l'hôte quand le traitement est arrêté)
    PluginState snapshot_;  ///< copie lue par getState, sous snapshotLock_
    PluginState pending_;   ///< état reçu par setState, pas encore pris par le fil audio, sous pendingLock_
    std::atomic<bool> snapshotLock_{false};
    std::atomic<bool> pendingLock_{false};
    std::atomic<bool> pendingReady_{false};
    std::atomic<int> pendingNotes_{-1};  ///< notes permises reçues du contrôleur, pas encore prises (-1 : aucune)
    bool snapshotStale_ = false;  ///< fil audio : la copie n'a pas encore les derniers changements
    int channels_ = 2;            ///< canaux du bus, fixés à l'activation
    std::array<const kbve::Parameter*, kMaxNumber> byNumber_{};
    std::array<Change, kMaxChanges> changes_{};
};

}  // namespace kbve::vst3
