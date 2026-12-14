#pragma once
#include <string>
#include <string_view>

#include "kbve/Engine.h"
#include "kbve/Presets.h"
#include "kbve/QuickSettings.h"
#include "pluginterfaces/base/ibstream.h"

namespace kbve::vst3 {

/// Ce que le plugin enregistre dans un projet (et dans un preset de l'hôte) : les réglages du moteur, les réglages
/// rapides, le contournement, et le dernier preset d'usine choisi (affiché par l'hôte ; les réglages ont pu être
/// retouchés depuis, ils font foi).
struct PluginState {
    kbve::EngineParams values = kbve::presets::klubbotOriginal();
    kbve::QuickSettings quick;
    bool bypass = false;
    int program = 0;  ///< position dans kbve::presets::factoryPresets() ; enregistrée par l'identifiant du preset
};

/// Texte de l'état : des lignes « clé valeur » (format et version, contournement, réglages rapides, preset d'usine
/// choisi par son identifiant), une ligne vide,
/// puis un document .kbvoice d'un preset (kbve/PresetFile.h) : les valeurs exactes des réglages, pas leurs positions
/// normalisées. Indépendant des réglages de langue du processus.
std::string writeState(const PluginState& state);

/// Lit un état. false si le texte n'en est pas un (ou vient d'une version plus récente du format) : `state` est alors
/// inchangé. Une ligne inconnue est ignorée ; un réglage rapide absent ou illisible reste au neutre.
bool readState(std::string_view text, PluginState& state);

/// Ce que le contrôleur enregistre dans le projet, à côté de l'état du traitement : le preset personnel chargé, son nom
/// et ses valeurs (la référence des retouches). Sans preset personnel, la référence est le preset d'usine choisi.
struct ControllerState {
    std::string userPreset;  ///< vide : aucun preset personnel chargé
    kbve::EngineParams reference = kbve::presets::klubbotOriginal();
};

/// Texte de l'état du contrôleur : une ligne « format version », puis, s'il y a un preset personnel, une ligne vide et
/// un document .kbvoice de ce preset (son nom, ses valeurs exactes).
std::string writeControllerState(const ControllerState& state);
/// Lit l'état du contrôleur. false si le texte n'en est pas un (ou vient d'une version plus récente) : `state` est
/// alors inchangé.
bool readControllerState(std::string_view text, ControllerState& state);

/// Ce que la fenêtre rend en annulant un geste ou en passant de A à B : les réglages, les réglages rapides, le preset
/// d'usine choisi, le preset personnel chargé et sa référence. Pas le contournement, ni ce qui n'est qu'affichage.
struct EditSnapshot {
    kbve::EngineParams values = kbve::presets::klubbotOriginal();
    kbve::QuickSettings quick;
    int program = 0;
    std::string userPreset;  ///< vide : aucun preset personnel chargé
    kbve::EngineParams userReference = kbve::presets::klubbotOriginal();
};
/// Même état affiché : mêmes réglages, réglages rapides, preset (et même référence pour un preset personnel).
bool sameEdit(const EditSnapshot& a, const EditSnapshot& b);
struct SameEdit {
    bool operator()(const EditSnapshot& a, const EditSnapshot& b) const { return sameEdit(a, b); }
};

/// Lit tout un flux de l'hôte (au plus kbve::presetfile::kMaxBytes octets).
bool readStream(Steinberg::IBStream* stream, std::string& text);
/// Écrit tout le texte dans un flux de l'hôte.
bool writeStream(Steinberg::IBStream* stream, const std::string& text);

}  // namespace kbve::vst3
