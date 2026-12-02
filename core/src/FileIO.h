#pragma once
// Lecture et écriture de petits fichiers texte, communes à la bibliothèque de presets et aux préférences (interne au
// cœur, hors du fil audio).
#include <cstdint>
#include <filesystem>
#include <string>

namespace kbve::fileio {

/// Chemin d'un nom de fichier en UTF-8 (sous Windows, un std::string passé à std::filesystem serait lu dans la page
/// de code locale), et l'inverse.
inline std::filesystem::path pathOf(const std::string& utf8) { return std::filesystem::u8path(utf8); }
inline std::string utf8Of(const std::filesystem::path& p) { return p.u8string(); }

/// Lit tout le fichier ; false s'il manque, est illisible ou dépasse `maxBytes`.
bool readText(const std::filesystem::path& file, std::uintmax_t maxBytes, std::string& text);

/// Écrit `text` dans un fichier temporaire (« <file>.tmp »), puis le renomme en `file` (remplacé s'il existe) : une
/// coupure en pleine écriture ne laisse jamais un fichier à moitié écrit. false et `error` en cas d'échec.
bool writeAtomically(const std::filesystem::path& file, const std::string& text, std::string* error);

}  // namespace kbve::fileio
