#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

#include "kbve/viz/Canvas.h"
#include "kbve/viz/Raster.h"

/// Outils communs des commandes du kit (Controls.cpp, Chrome.cpp) : encres, clés des matières, texte UTF-8 et espacé,
/// courbes de mouvement. Interne à la bibliothèque des vues.
namespace kbve::viz::kit {

inline constexpr float kPi = 3.14159265f;

inline Color ink(Rgba c, float alpha = 1.0f) {
    const auto byte = [](float v) { return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
    return {byte(c.r), byte(c.g), byte(c.b), byte(c.a * alpha)};
}
inline Rgba withAlpha(Rgba c, float a) { return {c.r, c.g, c.b, a}; }
inline Rgba hexColor(unsigned v, float a = 1.0f) {
    return rgb255(static_cast<int>((v >> 16) & 255u), static_cast<int>((v >> 8) & 255u), static_cast<int>(v & 255u), a);
}

/// Hauteur de ligne « normale » de Manrope (ascendante + descendante : 1,366 em), celle d'un bouton de la maquette.
inline float normalLine(float px) { return 1.366f * px; }

/// Texte formaté (clés des matières).
template <typename... Args>
inline std::string keyOf(const char* pattern, Args... args) {
    char buffer[256];
    std::snprintf(buffer, sizeof buffer, pattern, args...);
    return buffer;
}

// --- UTF-8 ---------------------------------------------------------------------------------------------------------

inline std::size_t nextChar(const std::string& s, std::size_t i) {
    if (i >= s.size()) return s.size();
    ++i;
    while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) ++i;
    return i;
}
inline std::size_t previousChar(const std::string& s, std::size_t i) {
    if (i == 0) return 0;
    --i;
    while (i > 0 && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) --i;
    return i;
}
inline void appendUtf8(std::string& s, char32_t c) {
    if (c < 0x80) {
        s += static_cast<char>(c);
    } else if (c < 0x800) {
        s += static_cast<char>(0xC0 | (c >> 6));
        s += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        s += static_cast<char>(0xE0 | (c >> 12));
        s += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        s += static_cast<char>(0x80 | (c & 0x3F));
    } else {
        s += static_cast<char>(0xF0 | (c >> 18));
        s += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        s += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        s += static_cast<char>(0x80 | (c & 0x3F));
    }
}
/// Espaces insécables (fine ou non) remplacées par des espaces : le texte proposé à la saisie.
inline std::string plainSpaces(std::string s) {
    for (const char* nbsp : {"\xC2\xA0", "\xE2\x80\xAF"}) {
        for (std::size_t at = s.find(nbsp); at != std::string::npos; at = s.find(nbsp, at)) s.replace(at, std::char_traits<char>::length(nbsp), " ");
    }
    return s;
}

/// Texte espacé (letter-spacing de la maquette) : lettre par lettre, l'espacement après chacune.
inline float spacedWidth(Canvas& c, const std::string& text, TextStyle style, float spacing) {
    float w = 0.0f;
    for (std::size_t i = 0; i < text.size();) {
        const std::size_t j = nextChar(text, i);
        w += c.textWidth(text.substr(i, j - i).c_str(), style) + spacing;
        i = j;
    }
    return w;
}
inline void spacedText(Canvas& c, float x, float y, const std::string& text, Color color, TextStyle style, float spacing) {
    for (std::size_t i = 0; i < text.size();) {
        const std::size_t j = nextChar(text, i);
        const std::string letter = text.substr(i, j - i);
        c.text(x, y, letter.c_str(), color, Align::Left, style);
        x += c.textWidth(letter.c_str(), style) + spacing;
        i = j;
    }
}

// --- Mouvement -----------------------------------------------------------------------------------------------------

/// Courbe de Bézier cubique d'une transition CSS (0,0)-(x1,y1)-(x2,y2)-(1,1), au temps t (0 à 1).
inline double cubicBezier(double x1, double y1, double x2, double y2, double t) {
    if (t <= 0.0) return 0.0;
    if (t >= 1.0) return 1.0;
    const auto curve = [](double a, double b, double u) { return 3.0 * a * u * (1 - u) * (1 - u) + 3.0 * b * u * u * (1 - u) + u * u * u; };
    double lo = 0.0, hi = 1.0, u = t;
    for (int k = 0; k < 40; ++k) {  // le paramètre dont l'abscisse est t, par dichotomie
        u = 0.5 * (lo + hi);
        if (curve(x1, x2, u) < t) lo = u;
        else hi = u;
    }
    return curve(y1, y2, u);
}
/// --ease de la maquette (« stanley-cubic ») et la courbe CSS par défaut (ease).
inline double easeStandard(double t) { return cubicBezier(0.4, 0.0, 0.2, 1.0, t); }
inline double easeDefault(double t) { return cubicBezier(0.25, 0.1, 0.25, 1.0, t); }


}  // namespace kbve::viz::kit
