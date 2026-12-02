#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace kbve {

/// Préférences d'affichage d'un hôte, mémorisées sur l'ordinateur : ni dans les presets, ni dans le projet du
/// logiciel audio. L'hôte choisit le fichier (pour le plugin VST3 : dans le dossier de configuration de
/// l'utilisateur). Le mode simple ou avancé n'en fait pas partie : le plugin s'ouvre toujours en mode simple.
struct DisplayPreferences {
    enum class Theme { Light, Dark };
    Theme moduleTheme = Theme::Light;  ///< thème du panneau du module ouvert (clair par défaut)
    bool tooltips = true;  ///< bulles d'aide au survol des réglages (celles qu'ouvre une icône « ? » restent toujours)

    friend bool operator==(const DisplayPreferences& a, const DisplayPreferences& b) noexcept {
        return a.moduleTheme == b.moduleTheme && a.tooltips == b.tooltips;
    }
    friend bool operator!=(const DisplayPreferences& a, const DisplayPreferences& b) noexcept { return !(a == b); }
};

namespace preferences {

inline constexpr int kVersion = 1;
inline constexpr std::uintmax_t kMaxBytes = 64 * 1024;  ///< au-delà, le fichier n'est pas lu

/// Texte du fichier (UTF-8, lisible et modifiable à la main) : un commentaire, puis une ligne « clé=valeur » par
/// préférence : version=1, theme=light|dark, tooltips=on|off.
std::string write(const DisplayPreferences& prefs);

/// Lecture tolérante : lignes vides et commentaires (« # », « ; ») ignorés, clé inconnue ignorée (fichier d'une
/// version plus récente), valeur illisible remplacée par la valeur par défaut. Fins de ligne Windows et marque
/// d'ordre d'octets UTF-8 acceptées.
DisplayPreferences read(std::string_view text);

/// Lit le fichier. Absent, trop gros ou illisible : préférences par défaut, et false. Hors du fil audio.
bool load(const std::filesystem::path& file, DisplayPreferences& prefs);

/// Écrit le fichier (dossier créé au besoin) par un fichier temporaire renommé ensuite : une coupure en pleine
/// écriture ne laisse jamais un fichier à moitié écrit. false et `error` en cas d'échec. Hors du fil audio.
bool save(const std::filesystem::path& file, const DisplayPreferences& prefs, std::string* error = nullptr);

}  // namespace preferences
}  // namespace kbve
