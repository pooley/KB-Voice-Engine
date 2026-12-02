#pragma once
#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>

namespace kbve {

/// Textes d'une langue, lus d'un fichier du dossier locale/ (lignes clé="valeur", UTF-8). Pour un hôte qui intègre ces
/// fichiers à son binaire (le plugin VST3) ; OBS les lit avec ses propres outils. Hors du fil audio.
class TextTable {
public:
    /// Lignes vides, commentaires (« ; », « # ») et lignes mal formées ignorés ; fins de ligne Windows et marque
    /// d'ordre d'octets acceptées. Une clé répétée : la dernière valeur l'emporte.
    static TextTable parse(std::string_view ini);

    /// Texte de la clé, ou nullptr si elle manque.
    const std::string* find(std::string_view key) const;
    /// Texte de la clé, ou `fallback` si elle manque.
    std::string get(std::string_view key, std::string_view fallback) const;
    std::size_t size() const noexcept { return texts_.size(); }

private:
    std::map<std::string, std::string, std::less<>> texts_;
};

}  // namespace kbve
