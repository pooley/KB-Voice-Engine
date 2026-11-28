#pragma once
// Mise en forme commune aux vues (usage interne de viz/) : nombres dans la langue de l'hôte, couleurs, texte.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "kbve/viz/Canvas.h"

namespace kbve::viz::format {

inline const char* const kMinus = "\xE2\x88\x92";  // signe moins typographique
inline const char* const kNbsp = "\xC2\xA0";       // espace insécable, entre une valeur et son unité

/// « 4,44 », « −1,5 », « +3 » : au plus `decimals` décimales, sans zéros inutiles, séparateur `decimal`.
inline std::string number(double v, int decimals, bool sign, char decimal) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, std::fabs(v));
    std::string s(buf);
    if (s.find('.') != std::string::npos) {
        while (s.back() == '0') s.pop_back();
        if (s.back() == '.') s.pop_back();
    }
    for (char& ch : s)
        if (ch == '.') ch = decimal;
    const bool zero = s.find_first_not_of("0") == std::string::npos;
    if (v < 0.0 && !zero) return kMinus + s;
    return (sign && !zero ? "+" : "") + s;
}

/// « 9 dB » : la valeur et son unité, liées par une espace insécable.
inline std::string withUnit(const std::string& value, const char* unit) {
    return value + kNbsp + unit;
}

/// Texte traduit dont les « %s » sont remplacés, dans l'ordre, par `values`.
inline std::string fill(const char* text, const std::vector<std::string>& values) {
    std::string s(text);
    std::size_t at = 0;
    for (const std::string& v : values) {
        at = s.find("%s", at);
        if (at == std::string::npos) break;
        s.replace(at, 2, v);
        at += v.size();
    }
    return s;
}

inline std::string fill(const char* text, const std::string& value) {
    return fill(text, std::vector<std::string>{value});
}

inline Color mix(Color a, Color b, double k) {
    const auto m = [k](std::uint8_t x, std::uint8_t y) {
        return static_cast<std::uint8_t>(std::lround(x + (y - x) * std::clamp(k, 0.0, 1.0)));
    };
    return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), m(a.a, b.a)};
}

inline Color scaleAlpha(Color c, double k) {
    c.a = static_cast<std::uint8_t>(std::clamp(std::lround(c.a * k), 0L, 255L));
    return c;
}

}  // namespace kbve::viz::format
