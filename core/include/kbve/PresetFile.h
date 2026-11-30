#pragma once
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "kbve/Engine.h"

namespace kbve {

/// Un preset tel qu'un fichier le transporte : un nom et ses réglages.
struct NamedPreset {
    std::string name;
    EngineParams params;
};

/// Fichiers de presets : export, import, transfert d'une machine à l'autre, partage. Format commun à tous les hôtes
/// (filtre OBS, futurs plugins) : du JSON, en UTF-8.
///
///     {
///       "format": "kb-voice-engine.presets",
///       "version": 1,
///       "presets": [
///         { "name": "Ma voix", "params": { "pitch.enabled": true, "pitch.shift": 4.44, … } }
///       ]
///     }
///
/// Seuls les réglages de la table (Parameters.h) sont écrits, par leur identifiant : ce sont eux qui font le son
/// d'un preset (les autres viennent de KlubBot Original, comme partout). La lecture vérifie tout et ne fait jamais
/// confiance au fichier : format et version reconnus, réglages connus, valeurs numériques ramenées dans leur plage,
/// réglages absents pris dans les valeurs de base. Elle lit aussi le fichier des presets personnels du filtre OBS
/// (`presets.json`, même liste sans « format »), pour transférer tous ses presets d'un coup.
///
/// Rien ici ne touche aux presets d'usine : un fichier ne contient que des presets à ajouter ; c'est à l'hôte de
/// les ranger parmi les presets personnels, sans en remplacer aucun.
namespace presetfile {

inline constexpr const char* kFormat = "kb-voice-engine.presets";
inline constexpr int kVersion = 1;                         ///< version écrite ; les versions plus récentes sont refusées
inline constexpr std::size_t kMaxBytes = 4u * 1024u * 1024u;
inline constexpr std::size_t kMaxPresets = 1000;
inline constexpr std::size_t kMaxNameBytes = 120;          ///< nom plus long : coupé (sans couper un caractère)

/// Fichier refusé en entier.
enum class Error {
    None,
    TooLarge,       ///< plus de kMaxBytes
    NotJson,        ///< texte illisible (JSON invalide, ou trop imbriqué)
    NotPresetFile,  ///< JSON valide, mais ni un fichier de presets ni un presets.json
    NewerVersion,   ///< écrit par une version plus récente du format
    BadVersion,     ///< version absente ou invalide
    NoPreset,       ///< aucun preset lisible
    TooManyPresets, ///< plus de kMaxPresets
};

/// Remarque sur un preset lu (le preset est gardé, sauf InvalidPreset et UnnamedPreset).
enum class Warning {
    UnknownParameter,   ///< réglage inconnu de cette version : ignoré (detail : son identifiant)
    NotANumber,         ///< valeur qui n'est ni un nombre ni un booléen : ignorée (detail : l'identifiant)
    OutOfRange,         ///< valeur hors de la plage du réglage : ramenée dans la plage (detail : l'identifiant)
    MissingParameters,  ///< réglages absents : valeurs de base (detail : leur nombre)
    NameShortened,      ///< nom trop long ou avec des caractères de contrôle : nettoyé (detail : le nom gardé)
    UnnamedPreset,      ///< preset sans nom : ignoré
    InvalidPreset,      ///< entrée qui n'est pas un preset : ignorée
    Count,              ///< nombre de sortes de remarques (pas une remarque)
};

struct Issue {
    Warning kind;
    std::size_t preset;  ///< position du preset dans le fichier (à partir de 0)
    std::string detail;
};

struct ReadResult {
    Error error = Error::None;
    int version = 0;  ///< version du fichier ; 0 : fichier presets.json du filtre OBS
    std::vector<NamedPreset> presets;
    std::vector<Issue> issues;
    bool ok() const noexcept { return error == Error::None; }
};

/// Fichier contenant ces presets (version kVersion).
std::string write(const std::vector<NamedPreset>& presets);

/// Lit un fichier de presets. `base` : valeurs des réglages absents du fichier.
ReadResult read(std::string_view text, const EngineParams& base);

/// Nom propre à l'usage : espaces de début et de fin retirés, caractères de contrôle remplacés par des espaces,
/// au plus kMaxNameBytes octets (UTF-8 jamais coupé au milieu d'un caractère).
std::string cleanName(std::string_view name);

}  // namespace presetfile
}  // namespace kbve
