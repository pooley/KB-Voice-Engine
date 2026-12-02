#include "kbve/PresetLibrary.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <system_error>

#include "kbve/PresetFile.h"

namespace kbve {

namespace fs = std::filesystem;

namespace {

constexpr const char* kExtension = ".kbvoice";

// Chemins en UTF-8 : sous Windows, un std::string passé à std::filesystem serait lu dans la page de code locale.
fs::path pathOf(const std::string& utf8) { return fs::u8path(utf8); }
std::string utf8Of(const fs::path& p) { return p.u8string(); }

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

/// Même nom de preset, majuscules et minuscules confondues (comme les noms de fichiers sous Windows et macOS).
bool sameName(std::string_view a, std::string_view b) { return lower(a) == lower(b); }

void fail(std::string* error, std::string message) {
    if (error != nullptr) *error = std::move(message);
}

bool readText(const fs::path& file, std::string& text) {
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (ec || size > presetfile::kMaxBytes) return false;
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !in.bad();
}

/// Écrit `text` dans un fichier temporaire, puis le renomme en `file` (remplacé s'il existe).
bool writeAtomically(const fs::path& file, const std::string& text, std::string* error) {
    fs::path temporary = file;
    temporary += ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) {
            fail(error, "impossible de créer " + utf8Of(temporary));
            return false;
        }
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.flush();
        if (!out) {
            out.close();
            std::error_code ignored;
            fs::remove(temporary, ignored);
            fail(error, "écriture impossible : " + utf8Of(temporary));
            return false;
        }
    }
    std::error_code ec;
    fs::rename(temporary, file, ec);
    if (ec) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        fail(error, ec.message());
        return false;
    }
    return true;
}

}  // namespace

std::string PresetLibrary::fileNameFor(std::string_view name) {
    std::string s = presetfile::cleanName(name);
    for (char& c : s)
        if (std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos) c = '_';
    while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
    if (s.empty()) s = "preset";
    if (s.front() == '.') s.insert(0, "_");  // pas de fichier caché sous macOS et Linux
    // Noms réservés de Windows, même suivis d'une extension (« con », « com1.x ») : refusés par le système.
    const std::string stem = lower(s.substr(0, s.find('.')));
    static const char* const kReserved[] = {"con",  "prn",  "aux",  "nul",  "com1", "com2", "com3", "com4",
                                            "com5", "com6", "com7", "com8", "com9", "lpt1", "lpt2", "lpt3",
                                            "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9"};
    for (const char* r : kReserved)
        if (stem == r) {
            s.insert(0, "_");
            break;
        }
    return s + kExtension;
}

std::vector<PresetLibrary::Entry> PresetLibrary::list(const EngineParams& base, std::size_t* skipped) const {
    std::vector<Entry> out;
    std::size_t bad = 0;
    std::error_code ec;
    if (fs::is_directory(dir_, ec)) {
        for (fs::directory_iterator it(dir_, ec), end; !ec && it != end; it.increment(ec)) {
            const fs::path& file = it->path();
            if (lower(utf8Of(file.extension())) != kExtension) continue;
            std::error_code kind;
            if (!it->is_regular_file(kind)) continue;
            std::string text;
            if (!readText(file, text)) {
                ++bad;
                continue;
            }
            presetfile::ReadResult r = presetfile::read(text, base);
            if (!r.ok() || r.presets.empty()) {
                ++bad;
                continue;
            }
            out.push_back(Entry{std::move(r.presets.front().name), r.presets.front().params, file});
        }
    }
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) {
        const std::string la = lower(a.name), lb = lower(b.name);
        return la != lb ? la < lb : a.name < b.name;
    });
    if (skipped != nullptr) *skipped = bad;
    return out;
}

fs::path PresetLibrary::find(std::string_view name) const {
    for (const Entry& e : list(EngineParams{}))
        if (sameName(e.name, name)) return e.file;
    return {};
}

std::string PresetLibrary::uniqueName(std::string_view name) const {
    std::string base = presetfile::cleanName(name);
    if (base.empty()) base = "Preset";
    const std::vector<Entry> all = list(EngineParams{});
    const auto taken = [&all](const std::string& candidate) {
        return std::any_of(all.begin(), all.end(), [&](const Entry& e) { return sameName(e.name, candidate); });
    };
    if (!taken(base)) return base;
    for (int k = 2;; ++k) {
        const std::string candidate = base + " (" + std::to_string(k) + ")";
        if (!taken(candidate)) return candidate;
    }
}

bool PresetLibrary::save(std::string_view name, const EngineParams& params, std::string* error) const {
    const std::string cleaned = presetfile::cleanName(name);
    if (cleaned.empty()) {
        fail(error, "nom de preset vide");
        return false;
    }
    std::error_code ec;
    fs::create_directories(dir_, ec);
    if (ec) {
        fail(error, ec.message());
        return false;
    }
    fs::path file = find(cleaned);
    if (file.empty()) {
        // Nouveau preset : son nom de fichier, ou « nom (2).kbvoice »… si un autre preset l'occupe déjà (deux noms
        // qui ne diffèrent que par des caractères interdits dans un nom de fichier).
        const std::string fileName = fileNameFor(cleaned);
        const std::string stem = fileName.substr(0, fileName.size() - std::string_view(kExtension).size());
        file = dir_ / pathOf(fileName);
        for (int k = 2; fs::exists(file, ec); ++k) file = dir_ / pathOf(stem + " (" + std::to_string(k) + ")" + kExtension);
    }
    return writeAtomically(file, presetfile::write({NamedPreset{cleaned, params}}), error);
}

bool PresetLibrary::rename(std::string_view from, std::string_view to, std::string* error) const {
    const std::string cleaned = presetfile::cleanName(to);
    if (cleaned.empty()) {
        fail(error, "nom de preset vide");
        return false;
    }
    const std::vector<Entry> all = list(EngineParams{});
    const Entry* source = nullptr;
    for (const Entry& e : all)
        if (sameName(e.name, from)) source = &e;
    if (source == nullptr) {
        fail(error, "preset introuvable");
        return false;
    }
    for (const Entry& e : all)
        if (&e != source && sameName(e.name, cleaned)) {
            fail(error, "nom déjà pris");
            return false;
        }
    // Relu en entier depuis son fichier (valeurs exactes), réécrit sous le nouveau nom, puis l'ancien fichier retiré.
    std::string text;
    if (!readText(source->file, text)) {
        fail(error, "preset illisible");
        return false;
    }
    presetfile::ReadResult r = presetfile::read(text, EngineParams{});
    if (!r.ok() || r.presets.empty()) {
        fail(error, "preset illisible");
        return false;
    }
    // Le fichier visé peut être celui du preset lui-même (seule la casse change, sur un disque qui la confond) : le
    // système le dit (equivalent), pas une comparaison de noms.
    const auto sameFile = [&source](const fs::path& p) {
        std::error_code e;
        return fs::exists(p, e) && fs::equivalent(p, source->file, e);
    };
    const std::string fileName = fileNameFor(cleaned);
    const std::string stem = fileName.substr(0, fileName.size() - std::string_view(kExtension).size());
    fs::path target = dir_ / pathOf(fileName);
    std::error_code ec;
    for (int k = 2; fs::exists(target, ec) && !sameFile(target); ++k)
        target = dir_ / pathOf(stem + " (" + std::to_string(k) + ")" + kExtension);
    const bool inPlace = sameFile(target);
    if (!writeAtomically(target, presetfile::write({NamedPreset{cleaned, r.presets.front().params}}), error)) return false;
    if (!inPlace) fs::remove(source->file, ec);
    return true;
}

bool PresetLibrary::remove(std::string_view name, std::string* error) const {
    const fs::path file = find(name);
    if (file.empty()) {
        fail(error, "preset introuvable");
        return false;
    }
    std::error_code ec;
    if (!fs::remove(file, ec) || ec) {
        fail(error, ec ? ec.message() : "suppression impossible");
        return false;
    }
    return true;
}

}  // namespace kbve
