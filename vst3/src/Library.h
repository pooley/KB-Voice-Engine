#pragma once
#include <filesystem>
#include <string>
#include <string_view>

#include "kbve/Preferences.h"

namespace kbve::vst3 {

/// Ce qui entoure la bibliothèque de presets du plugin (kbve/PresetLibrary.h) : son dossier, les chemins, la recherche.

/// Dossier des presets personnels : Documents\KB Voice Engine\Presets (Windows), ~/Documents/KB Voice Engine/Presets
/// ailleurs. Vide si le dossier Documents est introuvable.
std::filesystem::path defaultPresetsFolder();

/// Chemin d'un nom de fichier en UTF-8 (celui que rend une boîte de dialogue), et l'inverse.
std::filesystem::path pathOf(const std::string& utf8);
std::string utf8Of(const std::filesystem::path& path);

/// Texte replié pour la recherche : minuscules, sans accents (« Été » et « ete » se trouvent l'un l'autre).
std::string folded(std::string_view text);

/// Lit un fichier entier (au plus `maxBytes` octets). false s'il manque, est illisible ou trop gros.
bool readFile(const std::filesystem::path& file, std::size_t maxBytes, std::string& text);
/// Écrit un fichier entier (remplacé s'il existe).
bool writeFile(const std::filesystem::path& file, const std::string& text);

/// Fichier des préférences d'affichage : %APPDATA%\KB Voice Engine\preferences.ini (Windows),
/// ~/.config/KB Voice Engine/preferences.ini ailleurs. Vide si le dossier est introuvable.
std::filesystem::path defaultPreferencesFile();

/// Préférences d'affichage (kbve/Preferences.h : thème du module, bulles au survol), communes à toutes les fenêtres
/// du plugin ouvertes dans le logiciel audio : lues dans leur fichier à la première demande, écrites à chaque
/// changement. Une fenêtre suit generation() pour reprendre un changement fait dans une autre. Fil de l'interface.
class SharedPreferences {
public:
    static SharedPreferences& instance();

    const kbve::DisplayPreferences& get();
    unsigned generation() const noexcept { return generation_; }
    /// Change les préférences et les écrit (rien d'écrit sans fichier).
    void set(const kbve::DisplayPreferences& prefs);
    /// Un autre fichier (tests, outil d'images ; vide : aucun), relu à la prochaine demande.
    void setFile(std::filesystem::path file);

private:
    std::filesystem::path file_;
    kbve::DisplayPreferences prefs_;
    bool loaded_ = false, fileChosen_ = false;
    unsigned generation_ = 1;
};

}  // namespace kbve::vst3
