#include "Library.h"

#include <cstdlib>
#include <fstream>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>
#endif

namespace kbve::vst3 {

namespace fs = std::filesystem;

fs::path defaultPresetsFolder() {
    fs::path documents;
#ifdef _WIN32
    PWSTR path = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, &path)) && path != nullptr) documents = fs::path(path);
    CoTaskMemFree(path);
#else
    if (const char* home = std::getenv("HOME"); home != nullptr && *home != '\0') documents = fs::path(home) / "Documents";
#endif
    if (documents.empty()) return {};
    return documents / "KB Voice Engine" / "Presets";
}

fs::path defaultPreferencesFile() {
    fs::path config;
#ifdef _WIN32
    PWSTR path = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_DEFAULT, nullptr, &path)) && path != nullptr) config = fs::path(path);
    CoTaskMemFree(path);
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg != nullptr && *xdg != '\0') config = fs::path(xdg);
    else if (const char* home = std::getenv("HOME"); home != nullptr && *home != '\0') config = fs::path(home) / ".config";
#endif
    if (config.empty()) return {};
    return config / "KB Voice Engine" / "preferences.ini";
}

SharedPreferences& SharedPreferences::instance() {
    static SharedPreferences shared;
    return shared;
}

const kbve::DisplayPreferences& SharedPreferences::get() {
    if (!loaded_) {
        if (!fileChosen_) {
            file_ = defaultPreferencesFile();
            fileChosen_ = true;
        }
        prefs_ = kbve::DisplayPreferences{};
        if (!file_.empty()) kbve::preferences::load(file_, prefs_);  // absent ou illisible : les valeurs par défaut
        loaded_ = true;
    }
    return prefs_;
}

void SharedPreferences::set(const kbve::DisplayPreferences& prefs) {
    get();
    if (prefs == prefs_) return;
    prefs_ = prefs;
    ++generation_;
    if (!file_.empty()) kbve::preferences::save(file_, prefs_);
}

void SharedPreferences::setFile(fs::path file) {
    file_ = std::move(file);
    fileChosen_ = true;
    loaded_ = false;
    ++generation_;
}

fs::path pathOf(const std::string& utf8) { return fs::u8path(utf8); }
std::string utf8Of(const fs::path& path) { return path.u8string(); }

std::string folded(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c < 0x80) {
            out += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c);
            continue;
        }
        if (i + 1 < text.size() && (c == 0xC3 || c == 0xC5)) {
            // Lettres accentuées du latin (U+00C0 à U+00FF), œ et Œ : la lettre de base, en minuscule.
            const unsigned char d = static_cast<unsigned char>(text[i + 1]);
            const char* base = nullptr;
            if (c == 0xC3) {
                const unsigned char k = d >= 0xA0 ? static_cast<unsigned char>(d - 0x20) : d;  // minuscule : majuscule
                if (k >= 0x80 && k <= 0x85) base = "a";
                else if (k == 0x86) base = "ae";
                else if (k == 0x87) base = "c";
                else if (k >= 0x88 && k <= 0x8B) base = "e";
                else if (k >= 0x8C && k <= 0x8F) base = "i";
                else if (k == 0x91) base = "n";
                else if ((k >= 0x92 && k <= 0x96) || k == 0x98) base = "o";
                else if (k >= 0x99 && k <= 0x9C) base = "u";
                else if (k == 0x9D || d == 0xBF) base = "y";
            } else if (d == 0x92 || d == 0x93) {
                base = "oe";
            }
            if (base != nullptr) {
                out += base;
                ++i;
                continue;
            }
        }
        out += static_cast<char>(c);  // le reste, tel quel
    }
    return out;
}

bool readFile(const fs::path& file, std::size_t maxBytes, std::string& text) {
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (ec || size > maxBytes) return false;
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    text.assign(static_cast<std::size_t>(size), '\0');
    in.read(text.data(), static_cast<std::streamsize>(size));
    return static_cast<std::size_t>(in.gcount()) == text.size();
}

bool writeFile(const fs::path& file, const std::string& text) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.close();
    return static_cast<bool>(out);
}

}  // namespace kbve::vst3
