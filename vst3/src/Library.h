#pragma once
#include <filesystem>
#include <string>
#include <string_view>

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

}  // namespace kbve::vst3
