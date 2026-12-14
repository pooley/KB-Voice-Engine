#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "kbve/Engine.h"

namespace kbve {

/// Bibliothèque des presets personnels d'un hôte : un fichier .kbvoice par preset (format kbve/PresetFile.h), dans un
/// dossier que l'hôte choisit (pour le plugin VST3 : Documents\KB Voice Engine\Presets). Un fichier se copie, se
/// partage et s'importe tel quel ; son nom vient de celui du preset, le nom exact reste dans le fichier. Le filtre OBS
/// garde ses presets dans presets.json ; l'export et l'import .kbvoice font le pont entre les deux.
///
/// Hors du fil audio : lit et écrit des fichiers. Chaque écriture passe par un fichier temporaire renommé ensuite :
/// une coupure en pleine écriture ne laisse jamais un preset à moitié écrit.
class PresetLibrary {
public:
    explicit PresetLibrary(std::filesystem::path directory) : dir_(std::move(directory)) {}

    const std::filesystem::path& directory() const noexcept { return dir_; }

    struct Entry {
        std::string name;  ///< nom du preset (celui du fichier, pas le nom du fichier)
        EngineParams params;
        std::filesystem::path file;
    };

    /// Presets du dossier, par ordre alphabétique (majuscules et minuscules confondues). Un fichier illisible ou
    /// sans preset est ignoré ; `skipped` en reçoit le nombre. Dossier absent : liste vide. `base` : valeurs des
    /// réglages absents d'un fichier (presetfile::read).
    std::vector<Entry> list(const EngineParams& base, std::size_t* skipped = nullptr) const;

    /// Nom libre : `name` (nettoyé, presetfile::cleanName) s'il n'est pas pris, sinon « name (2) », « name (3) »…
    /// `except` : le preset qu'on renomme, dont le nom ne compte pas comme pris.
    std::string uniqueName(std::string_view name, std::string_view except = {}) const;

    /// Enregistre le preset `name` (nettoyé), ou remplace celui qui porte déjà ce nom. Crée le dossier au besoin.
    /// false et `error` en cas d'échec (nom vide, dossier impossible à créer, disque plein…).
    bool save(std::string_view name, const EngineParams& params, std::string* error = nullptr) const;

    /// Renomme un preset. Refusé si `to` est déjà pris par un autre preset, ou si `from` n'existe pas.
    bool rename(std::string_view from, std::string_view to, std::string* error = nullptr) const;

    /// Supprime un preset. false s'il n'existe pas ou si le fichier ne peut pas être supprimé.
    bool remove(std::string_view name, std::string* error = nullptr) const;

    /// Nom de fichier (sans dossier, avec « .kbvoice ») d'un preset : caractères interdits par Windows, macOS ou
    /// Linux remplacés par « _ », espaces et points de fin retirés, noms réservés de Windows évités (« CON »…).
    static std::string fileNameFor(std::string_view name);

private:
    /// Fichier du preset `name` s'il existe ; vide sinon.
    std::filesystem::path find(std::string_view name) const;

    std::filesystem::path dir_;
};

}  // namespace kbve
