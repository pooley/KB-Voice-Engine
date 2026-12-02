#include "kbve/PresetFile.h"

#include <cmath>
#include <locale>
#include <sstream>
#include <utility>

#include "kbve/Parameters.h"

namespace kbve::presetfile {

namespace {

// --- JSON : juste ce qu'il faut pour ce format (objets, listes, textes, nombres, booléens, null) ---

struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string text;
    std::vector<Value> items;
    std::vector<std::pair<std::string, Value>> members;

    /// Membre `key` d'un objet (le dernier s'il est répété) ; nullptr s'il n'y est pas.
    const Value* get(std::string_view key) const {
        const Value* found = nullptr;
        if (type == Type::Object)
            for (const auto& m : members)
                if (m.first == key) found = &m.second;
        return found;
    }
};

constexpr int kMaxDepth = 32;

/// Nombre écrit sans dépendre de la langue du système (point décimal), au plus court qui se relit à l'identique.
std::string formatNumber(double v) {
    for (int precision : {15, 16, 17}) {
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out.precision(precision);
        out << v;
        std::istringstream back(out.str());
        back.imbue(std::locale::classic());
        double read = 0.0;
        back >> read;
        if (read == v || precision == 17) return out.str();
    }
    return "0";
}

class Parser {
public:
    explicit Parser(std::string_view text) : s_(text) {}

    bool parse(Value& out) {
        skip();
        if (!value(out, 0)) return false;
        skip();
        return i_ == s_.size();
    }

private:
    void skip() {
        while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\t' || s_[i_] == '\n' || s_[i_] == '\r')) ++i_;
    }
    bool literal(std::string_view word) {
        if (s_.substr(i_, word.size()) != word) return false;
        i_ += word.size();
        return true;
    }

    bool value(Value& v, int depth) {
        if (depth > kMaxDepth || i_ >= s_.size()) return false;
        const char c = s_[i_];
        if (c == '{') return object(v, depth);
        if (c == '[') return array(v, depth);
        if (c == '"') {
            v.type = Value::Type::String;
            return string(v.text);
        }
        if (c == 't' && literal("true")) {
            v.type = Value::Type::Bool;
            v.boolean = true;
            return true;
        }
        if (c == 'f' && literal("false")) {
            v.type = Value::Type::Bool;
            v.boolean = false;
            return true;
        }
        if (c == 'n' && literal("null")) {
            v.type = Value::Type::Null;
            return true;
        }
        return number(v);
    }

    bool object(Value& v, int depth) {
        v.type = Value::Type::Object;
        ++i_;  // {
        skip();
        if (i_ < s_.size() && s_[i_] == '}') {
            ++i_;
            return true;
        }
        for (;;) {
            skip();
            std::string key;
            if (i_ >= s_.size() || s_[i_] != '"' || !string(key)) return false;
            skip();
            if (i_ >= s_.size() || s_[i_] != ':') return false;
            ++i_;
            skip();
            Value member;
            if (!value(member, depth + 1)) return false;
            v.members.emplace_back(std::move(key), std::move(member));
            skip();
            if (i_ >= s_.size()) return false;
            if (s_[i_] == ',') {
                ++i_;
                continue;
            }
            if (s_[i_] != '}') return false;
            ++i_;
            return true;
        }
    }

    bool array(Value& v, int depth) {
        v.type = Value::Type::Array;
        ++i_;  // [
        skip();
        if (i_ < s_.size() && s_[i_] == ']') {
            ++i_;
            return true;
        }
        for (;;) {
            skip();
            Value item;
            if (!value(item, depth + 1)) return false;
            v.items.push_back(std::move(item));
            skip();
            if (i_ >= s_.size()) return false;
            if (s_[i_] == ',') {
                ++i_;
                continue;
            }
            if (s_[i_] != ']') return false;
            ++i_;
            return true;
        }
    }

    static void appendUtf8(std::string& out, unsigned cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    bool hex4(unsigned& out) {
        if (i_ + 4 > s_.size()) return false;
        out = 0;
        for (int k = 0; k < 4; ++k) {
            const char h = s_[i_++];
            out <<= 4;
            if (h >= '0' && h <= '9') out |= static_cast<unsigned>(h - '0');
            else if (h >= 'a' && h <= 'f') out |= static_cast<unsigned>(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') out |= static_cast<unsigned>(h - 'A' + 10);
            else return false;
        }
        return true;
    }

    bool string(std::string& out) {
        ++i_;  // "
        out.clear();
        while (i_ < s_.size()) {
            const char c = s_[i_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;  // caractère de contrôle non échappé
            if (c != '\\') {
                out += c;
                continue;
            }
            if (i_ >= s_.size()) return false;
            const char e = s_[i_++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    unsigned cp = 0;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {  // paire de substitution : deux échappements
                        unsigned low = 0;
                        if (i_ + 2 > s_.size() || s_[i_] != '\\' || s_[i_ + 1] != 'u') return false;
                        i_ += 2;
                        if (!hex4(low) || low < 0xDC00 || low > 0xDFFF) return false;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        return false;
                    }
                    appendUtf8(out, cp);
                    break;
                }
                default: return false;
            }
        }
        return false;
    }

    bool number(Value& v) {
        const std::size_t start = i_;
        if (i_ < s_.size() && s_[i_] == '-') ++i_;
        const auto digits = [&]() {
            const std::size_t from = i_;
            while (i_ < s_.size() && s_[i_] >= '0' && s_[i_] <= '9') ++i_;
            return i_ > from;
        };
        if (i_ < s_.size() && s_[i_] == '0') ++i_;
        else if (!digits()) return false;
        if (i_ < s_.size() && s_[i_] == '.') {
            ++i_;
            if (!digits()) return false;
        }
        if (i_ < s_.size() && (s_[i_] == 'e' || s_[i_] == 'E')) {
            ++i_;
            if (i_ < s_.size() && (s_[i_] == '+' || s_[i_] == '-')) ++i_;
            if (!digits()) return false;
        }
        std::istringstream in(std::string(s_.substr(start, i_ - start)));
        in.imbue(std::locale::classic());
        double d = 0.0;
        in >> d;
        if (in.fail() || !std::isfinite(d)) return false;
        v.type = Value::Type::Number;
        v.number = d;
        return true;
    }

    std::string_view s_;
    std::size_t i_ = 0;
};

void writeString(std::string& out, std::string_view s) {
    static const char* const kHex = "0123456789abcdef";
    out += '"';
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (u < 0x20) {
            out += "\\u00";
            out += kHex[u >> 4];
            out += kHex[u & 0xF];
        } else out += c;
    }
    out += '"';
}

/// Longueur de la séquence UTF-8 valide qui commence à `s[i]` ; 0 si elle est invalide.
std::size_t utf8Length(std::string_view s, std::size_t i) {
    const auto b = static_cast<unsigned char>(s[i]);
    std::size_t n = 0;
    unsigned cp = 0;
    if (b < 0x80) return 1;
    if ((b & 0xE0) == 0xC0) {
        n = 2;
        cp = b & 0x1Fu;
    } else if ((b & 0xF0) == 0xE0) {
        n = 3;
        cp = b & 0x0Fu;
    } else if ((b & 0xF8) == 0xF0) {
        n = 4;
        cp = b & 0x07u;
    } else {
        return 0;
    }
    if (i + n > s.size()) return 0;
    for (std::size_t k = 1; k < n; ++k) {
        const auto c = static_cast<unsigned char>(s[i + k]);
        if ((c & 0xC0) != 0x80) return 0;
        cp = (cp << 6) | (c & 0x3Fu);
    }
    const unsigned minimum[5] = {0, 0, 0x80, 0x800, 0x10000};
    if (cp < minimum[n] || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 0;
    return n;
}

}  // namespace

std::string cleanName(std::string_view name) {
    std::string out;
    for (std::size_t i = 0; i < name.size();) {
        const std::size_t n = utf8Length(name, i);
        if (n == 0) {  // octet invalide : remplacé
            out += '?';
            ++i;
            continue;
        }
        const auto b = static_cast<unsigned char>(name[i]);
        if (n == 1 && (b < 0x20 || b == 0x7F)) out += ' ';
        else out.append(name.substr(i, n));
        i += n;
    }
    const std::size_t first = out.find_first_not_of(' ');
    if (first == std::string::npos) return std::string();
    out = out.substr(first, out.find_last_not_of(' ') - first + 1);
    if (out.size() > kMaxNameBytes) {
        std::size_t cut = kMaxNameBytes;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) --cut;  // pas au milieu d'un caractère
        out.resize(cut);
        out.erase(out.find_last_not_of(' ') + 1);
    }
    return out;
}

std::string write(const std::vector<NamedPreset>& presets) {
    std::string out = "{\n  \"format\": ";
    writeString(out, kFormat);
    out += ",\n  \"version\": " + std::to_string(kVersion) + ",\n  \"presets\": [";
    for (std::size_t k = 0; k < presets.size(); ++k) {
        out += k == 0 ? "\n    {\n      \"name\": " : ",\n    {\n      \"name\": ";
        writeString(out, cleanName(presets[k].name));
        out += ",\n      \"params\": {";
        bool first = true;
        for (const Parameter& p : parameters()) {
            out += first ? "\n        " : ",\n        ";
            first = false;
            writeString(out, p.id);
            out += ": ";
            const double v = p.get(presets[k].params);
            if (p.kind == Parameter::Kind::Toggle) out += v >= 0.5 ? "true" : "false";
            else if (p.kind == Parameter::Kind::Integer) out += std::to_string(std::llround(v));
            else out += formatNumber(v);
        }
        out += "\n      }\n    }";
    }
    out += presets.empty() ? "]\n}\n" : "\n  ]\n}\n";
    return out;
}

ReadResult read(std::string_view text, const EngineParams& base) {
    ReadResult r;
    if (text.size() > kMaxBytes) {
        r.error = Error::TooLarge;
        return r;
    }
    if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);  // marque d'ordre UTF-8
    Value root;
    if (!Parser(text).parse(root)) {
        r.error = Error::NotJson;
        return r;
    }
    if (root.type != Value::Type::Object) {
        r.error = Error::NotPresetFile;
        return r;
    }
    const Value* list = root.get("presets");
    if (const Value* format = root.get("format")) {
        if (format->type != Value::Type::String || format->text != kFormat) {
            r.error = Error::NotPresetFile;
            return r;
        }
        const Value* version = root.get("version");
        if (!version || version->type != Value::Type::Number || version->number < 1.0 ||
            version->number != std::floor(version->number)) {
            r.error = Error::BadVersion;
            return r;
        }
        if (version->number > kVersion) {
            r.error = Error::NewerVersion;
            return r;
        }
        r.version = static_cast<int>(version->number);
    } else {
        r.version = 0;  // presets.json du filtre OBS : la liste seule
    }
    if (!list || list->type != Value::Type::Array) {
        r.error = Error::NotPresetFile;
        return r;
    }
    if (list->items.size() > kMaxPresets) {
        r.error = Error::TooManyPresets;
        return r;
    }
    const auto& table = parameters();
    for (std::size_t k = 0; k < list->items.size(); ++k) {
        const Value& item = list->items[k];
        const Value* name = item.get("name");
        const Value* params = item.get("params");
        if (item.type != Value::Type::Object || !params || params->type != Value::Type::Object) {
            r.issues.push_back({Warning::InvalidPreset, k, std::string()});
            continue;
        }
        const std::string cleaned = name && name->type == Value::Type::String ? cleanName(name->text) : std::string();
        if (cleaned.empty()) {
            r.issues.push_back({Warning::UnnamedPreset, k, std::string()});
            continue;
        }
        if (cleaned != name->text) r.issues.push_back({Warning::NameShortened, k, cleaned});
        NamedPreset preset{cleaned, base};
        std::vector<bool> seen(table.size(), false);
        for (const auto& member : params->members) {
            const Parameter* p = findParameterOrAlias(member.first.c_str());  // ancien identifiant compris
            if (!p) {
                r.issues.push_back({Warning::UnknownParameter, k, member.first});
                continue;
            }
            double v = 0.0;
            if (member.second.type == Value::Type::Number) v = member.second.number;
            else if (member.second.type == Value::Type::Bool) v = member.second.boolean ? 1.0 : 0.0;
            else {
                r.issues.push_back({Warning::NotANumber, k, member.first});
                continue;
            }
            if (v < p->min || v > p->max) r.issues.push_back({Warning::OutOfRange, k, member.first});
            setParameter(preset.params, *p, v);
            seen[static_cast<std::size_t>(p - table.data())] = true;
        }
        std::size_t missing = 0;
        for (bool s : seen) missing += s ? 0 : 1;
        if (missing > 0) r.issues.push_back({Warning::MissingParameters, k, std::to_string(missing)});
        r.presets.push_back(std::move(preset));
    }
    if (r.presets.empty()) r.error = Error::NoPreset;
    return r;
}

}  // namespace kbve::presetfile
