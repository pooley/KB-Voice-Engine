#include "kbve/Preferences.h"

#include <system_error>

#include "FileIO.h"

namespace kbve::preferences {

namespace fs = std::filesystem;

namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

/// on / off (et leurs synonymes courants) ; autre chose : `fallback`.
bool toggle(std::string_view value, bool fallback) {
    const std::string v = lower(value);
    if (v == "on" || v == "true" || v == "yes" || v == "1") return true;
    if (v == "off" || v == "false" || v == "no" || v == "0") return false;
    return fallback;
}

}  // namespace

std::string write(const DisplayPreferences& prefs) {
    std::string out = "# KB Voice Engine - préférences d'affichage\n";
    out += "version=" + std::to_string(kVersion) + "\n";
    out += std::string("theme=") + (prefs.moduleTheme == DisplayPreferences::Theme::Dark ? "dark" : "light") + "\n";
    out += std::string("tooltips=") + (prefs.tooltips ? "on" : "off") + "\n";
    return out;
}

DisplayPreferences read(std::string_view text) {
    const DisplayPreferences defaults;
    DisplayPreferences prefs;
    if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);  // marque d'ordre d'octets UTF-8
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        const std::string_view line = trim(text.substr(0, end));
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        if (line.empty() || line.front() == '#' || line.front() == ';') continue;
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        const std::string key = lower(trim(line.substr(0, eq)));
        const std::string_view value = trim(line.substr(eq + 1));
        if (key == "theme") {
            const std::string v = lower(value);
            prefs.moduleTheme = v == "dark" ? DisplayPreferences::Theme::Dark
                                            : (v == "light" ? DisplayPreferences::Theme::Light : defaults.moduleTheme);
        } else if (key == "tooltips") {
            prefs.tooltips = toggle(value, defaults.tooltips);
        }
    }
    return prefs;
}

bool load(const fs::path& file, DisplayPreferences& prefs) {
    std::string text;
    if (!fileio::readText(file, kMaxBytes, text)) {
        prefs = DisplayPreferences{};
        return false;
    }
    prefs = read(text);
    return true;
}

bool save(const fs::path& file, const DisplayPreferences& prefs, std::string* error) {
    std::error_code ec;
    if (file.has_parent_path()) fs::create_directories(file.parent_path(), ec);
    if (ec) {
        if (error != nullptr) *error = ec.message();
        return false;
    }
    return fileio::writeAtomically(file, write(prefs), error);
}

}  // namespace kbve::preferences
