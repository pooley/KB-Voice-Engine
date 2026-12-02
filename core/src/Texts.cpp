#include "kbve/Texts.h"

namespace kbve {

TextTable TextTable::parse(std::string_view ini) {
    TextTable table;
    if (ini.substr(0, 3) == "\xEF\xBB\xBF") ini.remove_prefix(3);  // marque d'ordre d'octets UTF-8
    while (!ini.empty()) {
        const std::size_t end = ini.find('\n');
        std::string_view line = ini.substr(0, end);
        ini.remove_prefix(end == std::string_view::npos ? ini.size() : end + 1);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty() || line.front() == ';' || line.front() == '#') continue;
        const std::size_t eq = line.find('=');
        // clé="valeur" : clé non vide, valeur entre guillemets droits.
        if (eq == std::string_view::npos || eq == 0 || line.size() < eq + 3 || line[eq + 1] != '"' || line.back() != '"')
            continue;
        table.texts_[std::string(line.substr(0, eq))] = std::string(line.substr(eq + 2, line.size() - eq - 3));
    }
    return table;
}

const std::string* TextTable::find(std::string_view key) const {
    const auto it = texts_.find(key);
    return it == texts_.end() ? nullptr : &it->second;
}

std::string TextTable::get(std::string_view key, std::string_view fallback) const {
    const std::string* text = find(key);
    return text != nullptr ? *text : std::string(fallback);
}

}  // namespace kbve
