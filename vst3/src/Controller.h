#pragma once
#include <filesystem>
#include <memory>
#include <string>

#include "Measures.h"
#include "State.h"
#include "kbve/EditHistory.h"
#include "kbve/Parameters.h"
#include "pluginterfaces/vst/ivstdataexchange.h"
#include "public.sdk/source/vst/utility/dataexchange.h"
#include "public.sdk/source/vst/vsteditcontroller.h"

namespace kbve::vst3 {

/// Le contrôleur : ce que l'hôte voit des réglages (et, plus tard, l'interface). Les réglages du moteur, sauf le
/// masque des notes permises (édité par l'interface) ; les trois réglages rapides ; le contournement ; les presets
/// d'usine en liste de programmes (choisir un preset donne à tous les réglages ses valeurs). Il reçoit les mesures
/// du traitement (Measures.h) par l'échange de données du SDK, pour l'interface. Il tient aussi le preset personnel
/// chargé par la bibliothèque de la fenêtre (son nom et ses valeurs, la référence des retouches), enregistré dans le
/// projet par son propre état (getState, setState).
class Controller final : public Steinberg::Vst::EditControllerEx1, public Steinberg::Vst::IDataExchangeReceiver {
public:
    static Steinberg::FUnknown* createInstance(void*) {
        return static_cast<Steinberg::Vst::IEditController*>(new Controller);
    }

    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown* context) override;
    Steinberg::tresult PLUGIN_API setComponentState(Steinberg::IBStream* state) override;
    /// État du contrôleur : le preset personnel chargé (State.h, ControllerState).
    Steinberg::tresult PLUGIN_API getState(Steinberg::IBStream* state) override;
    Steinberg::tresult PLUGIN_API setState(Steinberg::IBStream* state) override;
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

    /// Preset personnel chargé (vide : aucun, le preset d'usine du programme fait référence).
    const std::string& userPreset() const noexcept { return user_.userPreset; }
    /// Valeurs de référence des retouches : celles du preset personnel chargé, sinon celles du preset d'usine choisi.
    kbve::EngineParams reference() const;
    /// Un preset personnel devient le preset chargé (chargé, enregistré, renommé) : son nom et ses valeurs de
    /// référence. Le projet est marqué modifié. Choisir un preset d'usine (le programme de l'hôte) l'oublie.
    void setUserPreset(std::string name, const kbve::EngineParams& reference);
    void clearUserPreset();
    /// Dossier des presets personnels (par défaut : Documents\KB Voice Engine\Presets ; un autre pour les essais).
    const std::filesystem::path& presetsFolder() const noexcept { return presetsFolder_; }
    void setPresetsFolder(std::filesystem::path folder) { presetsFolder_ = std::move(folder); }

    /// Ce que la fenêtre retrouve quand on la rouvre (le temps de vie du plugin) : module ouvert, mode avancé, historique
    /// annuler / rétablir et emplacements A et B. Un état relu par l'hôte (projet ouvert) oublie l'historique et les
    /// emplacements.
    struct WindowState {
        int module = 3;  ///< Ring Modulator, le module étalon
        bool advanced = false;
        kbve::EditHistory<EditSnapshot, SameEdit> history;
        kbve::ABSlots<EditSnapshot> slots;
    } window;

    DEFINE_INTERFACES
        DEF_INTERFACE(Steinberg::Vst::IDataExchangeReceiver)
    END_DEFINE_INTERFACES(EditControllerEx1)
    REFCOUNT_METHODS(EditControllerEx1)

private:
    std::unique_ptr<MeasureReceiver> measures_ = std::make_unique<MeasureReceiver>();  // files de 300 Ko : sur le tas
    PluginState model_;
    ControllerState user_;
    std::filesystem::path presetsFolder_;
    Steinberg::Vst::DataExchangeReceiverHandler exchange_{this};
};

}  // namespace kbve::vst3
