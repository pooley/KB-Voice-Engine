#include "Texts.h"

#include <cstdlib>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "EngineTexts.inc"

namespace kbve::vst3 {

namespace {

/// Langue de l'interface du système : français ou non.
bool systemIsFrench() {
#if defined(_WIN32)
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_FRENCH;
#else
    for (const char* name : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char* value = std::getenv(name);
        if (value != nullptr && *value != '\0') return std::string_view(value).substr(0, 2) == "fr";
    }
    return false;
#endif
}

template <std::size_t N>
std::string_view bytesOf(const unsigned char (&data)[N]) {
    return {reinterpret_cast<const char*>(data), N};
}

}  // namespace

const Texts& Texts::instance() {
    static const Texts texts(systemIsFrench());
    return texts;
}

Texts::Texts(bool french)
    : language_(french ? kbve::Language::French : kbve::Language::English),
      english_(kbve::TextTable::parse(bytesOf(kEnglishTexts))),
      chosen_(french ? kbve::TextTable::parse(bytesOf(kFrenchTexts)) : english_) {}

std::string Texts::get(std::string_view key, std::string_view fallback) const {
    if (const std::string* text = chosen_.find(key)) return *text;
    return english_.get(key, fallback);
}

}  // namespace kbve::vst3
