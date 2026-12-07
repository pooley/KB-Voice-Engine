#include "kbve/ParameterValues.h"

#include <cstdint>
#include <limits>

namespace kbve {

namespace {

constexpr const char* kNbsp = "\xC2\xA0";       // espace insécable, entre une valeur et son unité
constexpr const char* kMinus = "\xE2\x88\x92";  // signe moins typographique
constexpr const char* kTimes = "\xC3\x97";      // signe de multiplication

bool is(const Parameter& p, const char* id) { return std::strcmp(p.id, id) == 0; }

/// Réglage sans unité entre 0 et 1 : affiché en pourcentage.
bool isPercent(const Parameter& p) {
    return p.kind == Parameter::Kind::Continuous && p.unit[0] == '\0' && p.min >= 0.0 && p.max <= 1.0;
}

/// « 4,44 », « −1,5 », « +3 » : `decimals` décimales (au plus 6), zéros finaux retirés si `trim`, séparateur de la
/// langue. Écrit sans printf, dont le séparateur décimal suit les réglages de langue du processus (qu'un hôte peut
/// changer) : arrondi entier, puis chiffres.
std::string number(double v, int decimals, Language language, bool sign = false, bool trim = false) {
    std::int64_t scale = 1;
    for (int k = 0; k < decimals; ++k) scale *= 10;
    const double scaled = std::fabs(v) * static_cast<double>(scale);
    const auto units = static_cast<std::int64_t>(std::llround(std::min(scaled, 9.0e15)));
    std::string digits = std::to_string(units);
    if (decimals > 0) {
        if (digits.size() <= static_cast<std::size_t>(decimals))
            digits.insert(0, static_cast<std::size_t>(decimals) + 1 - digits.size(), '0');
        digits.insert(digits.size() - static_cast<std::size_t>(decimals), 1, language == Language::French ? ',' : '.');
        if (trim) {
            while (digits.back() == '0') digits.pop_back();
            if (digits.back() == ',' || digits.back() == '.') digits.pop_back();
        }
    }
    if (units == 0) return digits;  // « 0 », « 0,0 » : ni signe ni moins
    if (v < 0.0) return kMinus + digits;
    return sign ? "+" + digits : digits;
}

std::string withUnit(const std::string& value, const char* unit) { return value + kNbsp + unit; }

const char* const kNotesFr[] = {"Do", "Do#", "Ré", "Ré#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si"};
const char* const kNotesEn[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

/// « La3 », « A3 » : note MIDI (69 = La3 à 440 Hz, 60 = Do4).
std::string noteName(int midi, Language language) {
    const int pc = ((midi % 12) + 12) % 12;
    const int octave = (midi - pc) / 12 - 1;
    return std::string(language == Language::French ? kNotesFr[pc] : kNotesEn[pc]) + std::to_string(octave);
}

std::string frequency(double v, Language language) {
    if (v >= 1000.0) return withUnit(number(v / 1000.0, v >= 10000.0 ? 1 : 2, language, false, true), "kHz");
    return withUnit(number(v, v < 100.0 ? 1 : 0, language, false, true), "Hz");
}

}  // namespace

std::string formatValue(const Parameter& p, double value, Language language) {
    const bool fr = language == Language::French;
    const double v = value;
    if (is(p, "ringmod.track"))
        return v <= 0.0 ? (fr ? "fixe" : "fixed") : std::string(kTimes) + kNbsp + number(v, 2, language);
    if (is(p, "correction.intonation")) return std::string(kTimes) + kNbsp + number(v, 2, language);
    if (is(p, "compressor.ratio"))
        return number(v, v < 10.0 ? 1 : 0, language) + (fr ? std::string(kNbsp) + ":" + kNbsp + "1" : std::string(":1"));
    if (is(p, "bitcrusher.bits")) return withUnit(number(v, 1, language, false, true), "bits");
    if (is(p, "band.peakQ")) return std::string("Q") + kNbsp + number(v, 2, language);
    if (is(p, "correction.monotone"))
        return v < 0.0 ? (fr ? "désactivé" : "off") : noteName(static_cast<int>(std::lround(v)), language);
    if (is(p, "correction.notes")) {
        int count = 0;
        for (auto mask = static_cast<unsigned>(std::lround(std::max(0.0, v))); mask != 0; mask >>= 1)
            count += static_cast<int>(mask & 1u);
        return std::to_string(count) + kNbsp + (count > 1 ? "notes" : "note");
    }
    if (is(p, "ringmod.rectify")) return withUnit(number(std::round(v * 100.0), 0, language, true), "%");
    if (is(p, "ringmod.spread")) return number(v * 90.0, 0, language) + "\xC2\xB0";  // degrés
    if (p.kind == Parameter::Kind::Toggle) return v >= 0.5 ? (fr ? "oui" : "on") : (fr ? "non" : "off");
    if (isPercent(p)) return withUnit(number(v * 100.0, 0, language), "%");
    const std::string unit = p.unit;
    if (unit == "Hz") return frequency(v, language);
    if (unit == "dB") return withUnit(number(v, 1, language, true), "dB");
    if (unit == "st") return withUnit(number(v, p.min < 0.0 ? 1 : 2, language, p.min < 0.0), fr ? "dt" : "st");
    if (unit == "ms") return withUnit(number(v, v < 10.0 ? 1 : 0, language), "ms");
    if (unit == "s") return withUnit(number(v, v < 10.0 ? 2 : 1, language), "s");
    return number(v, 2, language);
}

std::string formatQuickValue(const QuickRange& r, double value, Language language) {
    if (std::strcmp(r.id, kQuickIntensity.id) == 0) return withUnit(number(value, 0, language), "%");
    if (std::strcmp(r.id, kQuickPitch.id) == 0)
        return withUnit(number(value, 1, language, true, true), language == Language::French ? "dt" : "st");
    return withUnit(number(value, 1, language, true, true), "dB");
}

namespace {

/// Saisie mise à plat : minuscules, sans espaces (insécables comprises), virgule changée en point, signe moins
/// typographique changé en « - », « é » changé en « e », signes « × » et « ° » retirés.
std::string flatten(std::string_view text) {
    std::string s;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        auto next = [&](std::size_t k) { return i + k < text.size() ? static_cast<unsigned char>(text[i + k]) : 0u; };
        if (c == 0xE2 && next(1) == 0x88 && next(2) == 0x92) { s += '-'; i += 2; continue; }  // −
        if (c == 0xE2 && next(1) == 0x80 && next(2) == 0xAF) { i += 2; continue; }            // espace fine insécable
        if (c == 0xC2 && (next(1) == 0xA0 || next(1) == 0xB0)) { i += 1; continue; }          // insécable, °
        if (c == 0xC3 && next(1) == 0x97) { i += 1; continue; }                               // ×
        if (c == 0xC3 && (next(1) == 0xA9 || next(1) == 0x89)) { s += 'e'; i += 1; continue; } // é, É
        if (c == ' ' || c == '\t') continue;
        if (c == ',') { s += '.'; continue; }
        s += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    }
    return s;
}

/// Nombre décimal au début de `s` (signe, chiffres, point, chiffres), sans strtod (sensible aux réglages de langue) :
/// mantisse entière et puissance de dix, une seule division, donc l'arrondi exact pour une saisie de moins de 16
/// chiffres. `used` : caractères lus ; 0 si aucun nombre.
double leadingNumber(const std::string& s, std::size_t& used) {
    std::size_t i = 0;
    bool negative = false;
    if (i < s.size() && (s[i] == '-' || s[i] == '+')) negative = s[i++] == '-';
    std::uint64_t mantissa = 0;
    int digits = 0, fraction = 0, dropped = 0;
    bool point = false;
    for (; i < s.size(); ++i) {
        if (s[i] == '.' && !point) { point = true; continue; }
        if (s[i] < '0' || s[i] > '9') break;
        ++digits;
        if (mantissa < 100000000000000000ull) {
            mantissa = mantissa * 10 + static_cast<std::uint64_t>(s[i] - '0');
            if (point) ++fraction;
        } else if (!point) {
            ++dropped;  // chiffres entiers au-delà de 17 : comptés comme puissances de dix
        }
    }
    used = digits > 0 ? i : 0;
    if (digits == 0) return std::numeric_limits<double>::quiet_NaN();
    double v = static_cast<double>(mantissa);
    for (int k = 0; k < dropped; ++k) v *= 10.0;
    double scale = 1.0;
    for (int k = 0; k < fraction; ++k) scale *= 10.0;
    v /= scale;
    return negative ? -v : v;
}

/// Note saisie (« la3 », « a3 », « sol#2 », « bb3 ») ; −1000 si ce n'est pas une note.
int parseNote(const std::string& s) {
    static const char* const kFr[] = {"do", "re", "mi", "fa", "sol", "la", "si"};
    static const char kEn[] = {'c', 'd', 'e', 'f', 'g', 'a', 'b'};
    static const int kPitch[] = {0, 2, 4, 5, 7, 9, 11};
    int pc = -1;
    std::size_t i = 0;
    for (int k = 0; k < 7 && pc < 0; ++k) {
        const std::size_t n = std::strlen(kFr[k]);
        if (s.compare(0, n, kFr[k]) == 0) {
            pc = kPitch[k];
            i = n;
        }
    }
    for (int k = 0; k < 7 && pc < 0; ++k)
        if (!s.empty() && s[0] == kEn[k]) {
            pc = kPitch[k];
            i = 1;
        }
    if (pc < 0 || i >= s.size()) return -1000;
    const bool flat = s[i] == 'b' && i + 1 < s.size() && (s[i + 1] == '-' || (s[i + 1] >= '0' && s[i + 1] <= '9'));
    if (s[i] == '#' || flat) {
        pc += flat ? -1 : 1;
        ++i;
    }
    std::size_t used = 0;
    const double octave = leadingNumber(s.substr(i), used);
    if (used == 0 || i + used != s.size() || octave != std::floor(octave)) return -1000;
    return (static_cast<int>(octave) + 1) * 12 + pc;
}

bool startsWith(const std::string& s, const char* prefix) { return s.compare(0, std::strlen(prefix), prefix) == 0; }

}  // namespace

double parseValue(const Parameter& p, std::string_view text) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    std::string s = flatten(text);
    if (s.empty()) return nan;
    if (p.kind == Parameter::Kind::Toggle) {
        if (s == "oui" || s == "on" || s == "1" || s == "true" || s == "yes") return 1.0;
        if (s == "non" || s == "off" || s == "0" || s == "false" || s == "no") return 0.0;
        return nan;
    }
    if (is(p, "correction.monotone")) {
        if (startsWith(s, "desactiv") || s == "off" || s == "aucune" || s == "none") return -1.0;
        const int midi = parseNote(s);
        if (midi != -1000) return midi;
    }
    if (is(p, "ringmod.track") && (startsWith(s, "fixe") || startsWith(s, "fixed"))) return 0.0;
    if (s[0] == 'q' || s[0] == 'x') s.erase(0, 1);  // « Q 2,02 », « x 1,5 »
    std::size_t used = 0;
    double v = leadingNumber(s, used);
    if (used == 0) return nan;
    const std::string rest = s.substr(used);
    if (std::strcmp(p.unit, "Hz") == 0 && startsWith(rest, "k")) v *= 1000.0;
    if (is(p, "ringmod.spread")) v /= 90.0;  // affiché en degrés
    else if (isPercent(p) || is(p, "ringmod.rectify")) v /= 100.0;
    return v;
}

double parseQuickValue(const QuickRange& /*r*/, std::string_view text) {
    // Intensité en %, décalage en demi-tons, volume en dB : le nombre tel qu'affiché, unité ignorée.
    const std::string s = flatten(text);
    std::size_t used = 0;
    const double v = s.empty() ? 0.0 : leadingNumber(s, used);
    return used == 0 ? std::numeric_limits<double>::quiet_NaN() : v;
}

}  // namespace kbve
