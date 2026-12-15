#pragma once
#include <string>
#include <string_view>

#include "kbve/ParameterValues.h"
#include "kbve/Texts.h"

namespace kbve::vst3 {

/// Textes du plugin : ceux du dossier locale/, intégrés au binaire à la compilation. Français si la langue de
/// l'interface du système est le français, anglais sinon ; une clé absente de la langue choisie est prise en anglais.
/// Hors du fil audio.
class Texts {
public:
    static const Texts& instance();
    /// Impose la langue au lieu de celle du système, pour les outils (des captures en anglais sur un Windows en
    /// français). Sans effet après le premier instance() ; le plugin ne l'appelle jamais.
    static void chooseLanguage(bool french);

    kbve::Language language() const noexcept { return language_; }
    /// Texte de la clé, ou `fallback` si elle manque dans les deux langues.
    std::string get(std::string_view key, std::string_view fallback) const;

private:
    explicit Texts(bool french);
    kbve::Language language_;
    kbve::TextTable english_;
    kbve::TextTable chosen_;
};

}  // namespace kbve::vst3
