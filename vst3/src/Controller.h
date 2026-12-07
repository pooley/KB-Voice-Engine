#pragma once
#include <memory>

#include "Measures.h"
#include "State.h"
#include "pluginterfaces/vst/ivstdataexchange.h"
#include "public.sdk/source/vst/utility/dataexchange.h"
#include "public.sdk/source/vst/vsteditcontroller.h"

namespace kbve::vst3 {

/// Le contrôleur : ce que l'hôte voit des réglages (et, plus tard, l'interface). Les réglages du moteur, sauf le
/// masque des notes permises (édité par l'interface) ; les trois réglages rapides ; le contournement ; les presets
/// d'usine en liste de programmes (choisir un preset donne à tous les réglages ses valeurs). Il reçoit les mesures
/// du traitement (Measures.h) par l'échange de données du SDK, pour l'interface.
class Controller final : public Steinberg::Vst::EditControllerEx1, public Steinberg::Vst::IDataExchangeReceiver {
public:
    static Steinberg::FUnknown* createInstance(void*) {
        return static_cast<Steinberg::Vst::IEditController*>(new Controller);
    }

    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown* context) override;
    Steinberg::tresult PLUGIN_API setComponentState(Steinberg::IBStream* state) override;
    Steinberg::tresult PLUGIN_API setParamNormalized(Steinberg::Vst::ParamID tag, Steinberg::Vst::ParamValue value) override;
    Steinberg::tresult PLUGIN_API notify(Steinberg::Vst::IMessage* message) override;
    /// La fenêtre du plugin (Editor.h).
    Steinberg::IPlugView* PLUGIN_API createView(Steinberg::FIDString name) override;

    // Échange de données : les blocs de mesures, reçus sur un fil à part.
    void PLUGIN_API queueOpened(Steinberg::Vst::DataExchangeUserContextID userContextID, Steinberg::uint32 blockSize,
                                Steinberg::TBool& dispatchOnBackgroundThread) override;
    void PLUGIN_API queueClosed(Steinberg::Vst::DataExchangeUserContextID userContextID) override;
    void PLUGIN_API onDataExchangeBlocksReceived(Steinberg::Vst::DataExchangeUserContextID userContextID,
                                                 Steinberg::uint32 numBlocks, Steinberg::Vst::DataExchangeBlock* blocks,
                                                 Steinberg::TBool onBackgroundThread) override;

    /// Mesures reçues du traitement : les files que lira l'interface.
    MeasureReceiver& measures() noexcept { return *measures_; }
    /// Le modèle de l'interface : réglages en cours (valeurs exactes, notes permises comprises), preset d'usine choisi,
    /// réglages rapides, contournement. Tenu à jour par l'hôte (setParamNormalized, setComponentState). Fil de
    /// l'interface.
    const PluginState& model() const noexcept { return model_; }
    /// Notes permises choisies dans la fenêtre : le modèle, le traitement (par un message, Ids.h) et l'hôte, prévenu
    /// que le projet a changé.
    void setAllowedNotes(int mask);

    /// Ce que la fenêtre retrouve quand on la rouvre (le temps de vie du plugin) : module ouvert, mode avancé.
    struct WindowState {
        int module = 3;  ///< Ring Modulator, le module étalon
        bool advanced = false;
    } window;

    DEFINE_INTERFACES
        DEF_INTERFACE(Steinberg::Vst::IDataExchangeReceiver)
    END_DEFINE_INTERFACES(EditControllerEx1)
    REFCOUNT_METHODS(EditControllerEx1)

private:
    std::unique_ptr<MeasureReceiver> measures_ = std::make_unique<MeasureReceiver>();  // files de 300 Ko : sur le tas
    PluginState model_;
    Steinberg::Vst::DataExchangeReceiverHandler exchange_{this};
};

}  // namespace kbve::vst3
