#pragma once
// Dessins communs aux vues (usage interne de viz/) : cadre commun (en-tête, légende, mesures, description, état),
// trio de courbes lisible quand elles se chevauchent, bulle d'information, axes.
#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "Format.h"
#include "kbve/viz/Canvas.h"
#include "kbve/viz/Frame.h"
#include "kbve/viz/Theme.h"

namespace kbve::viz::draw {

// Épaisseurs, les mêmes dans toutes les vues.
inline constexpr float kTraceWidth = 4.0f;   ///< trace du preset enregistré
inline constexpr float kLineWidth = 1.75f;   ///< trait du réglage en cours
inline constexpr float kInputWidth = 1.25f;  ///< entrée (voix d'origine, ou voix qui entre dans le module)
inline constexpr double kSilhouetteAlpha = 0.3;  ///< opacité de la silhouette de la voix (couleur de l'entrée)
inline constexpr float kPad = 8.0f;          ///< marge intérieure de la vue
inline constexpr float kMinPlot = 100.0f;    ///< hauteur de tracé en deçà de laquelle on retire les à-côtés

/// `text` raccourci avec « … » pour tenir dans `width`. Un demi-pixel de tolérance : une largeur calculée par
/// additions et soustractions (pastille = marge + nom + valeur, puis l'inverse) ne coupe pas un texte qui tient.
inline std::string truncate(Canvas& c, const std::string& text, float width, TextStyle style) {
    width += 0.5f;
    if (c.textWidth(text.c_str(), style) <= width) return text;
    const std::string ellipsis = "\xE2\x80\xA6";
    std::string out = text;
    while (!out.empty()) {
        std::size_t cut = out.size() - 1;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) --cut;  // caractère UTF-8 entier
        out.erase(cut);
        while (!out.empty() && out.back() == ' ') out.pop_back();
        if (c.textWidth((out + ellipsis).c_str(), style) <= width) return out + ellipsis;
    }
    return ellipsis;
}

/// Lignes d'au plus `width` pixels, coupées aux espaces ; au-delà de `maxLines`, la dernière est raccourcie.
inline std::vector<std::string> wrap(Canvas& c, const std::string& text, float width, TextStyle style, std::size_t maxLines) {
    std::vector<std::string> lines;
    std::string line;
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t end = text.find(' ', start);
        if (end == std::string::npos) end = text.size();
        const std::string word = text.substr(start, end - start);
        const std::string candidate = line.empty() ? word : line + " " + word;
        if (!line.empty() && c.textWidth(candidate.c_str(), style) > width) {
            lines.push_back(line);
            line = word;
        } else {
            line = candidate;
        }
        start = end + 1;
    }
    if (!line.empty()) lines.push_back(line);
    if (lines.size() > maxLines) {
        std::string rest = lines[maxLines - 1];
        for (std::size_t k = maxLines; k < lines.size(); ++k) rest += " " + lines[k];
        lines.resize(maxLines);
        lines.back() = truncate(c, rest, width, style);
    }
    return lines;
}

/// Contenu du cadre commun d'une vue (voir Frame.h).
struct FrameContent {
    std::string title;
    bool selectable = false;  ///< le titre ouvre le choix de la vue (chevron)
    ViewState state = ViewState::NoSignal;
    std::vector<LegendEntry> legend;
    std::vector<Metric> metrics;
    std::string highlight;    ///< réglage du geste en cours : sa mesure est soulignée
    std::string description;
    std::string explanation;  ///< explication du geste, en fondu enchaîné avec la description
    double explanationAlpha = 0.0;
    float leftMargin = 40.0f;  ///< graduations à gauche du tracé
    float rightMargin = 0.0f;  ///< libellés à droite du tracé
    float topExtra = 0.0f;     ///< ligne au-dessus du tracé (noms de zones, repères)
};

/// Ce que le cadre laisse au tracé, et où est le titre (pour le rendre cliquable).
struct PlotArea {
    float left = 0, top = 0, right = 0, bottom = 0;
    bool visible = false;
    float titleRight = 0, headerBottom = 0;
};

/// Voyant d'état : point vert (en direct), pause (deux barres), anneau (pas de signal), tiret (inactif).
inline void stateGlyph(Canvas& c, const Theme& t, ViewState s, float x, float y) {
    switch (s) {
    case ViewState::Live: c.dot({x, y}, 3.5f, t.live); break;
    case ViewState::Paused:
        c.fillRect(x - 3.0f, y - 3.5f, 2.0f, 7.0f, t.inkSecondary);
        c.fillRect(x + 1.0f, y - 3.5f, 2.0f, 7.0f, t.inkSecondary);
        break;
    case ViewState::NoSignal:
        c.dot({x, y}, 3.5f, t.inkSecondary);
        c.dot({x, y}, 2.0f, t.surface);
        break;
    case ViewState::Inactive: c.fillRect(x - 3.5f, y - 1.0f, 7.0f, 2.0f, t.inkSecondary); break;
    }
}

inline const char* stateText(const FrameLabels& l, ViewState s) {
    switch (s) {
    case ViewState::Live: return l.live;
    case ViewState::Paused: return l.paused;
    case ViewState::NoSignal: return l.noSignal;
    case ViewState::Inactive: return l.inactive;
    }
    return "";
}

/// Cadre commun : fond, en-tête (titre, état), légende, mesures, description ; renvoie la place du tracé.
inline PlotArea frame(Canvas& c, const Theme& t, const FrameLabels& l, float width, float height, const FrameContent& f) {
    PlotArea area;
    c.fillRect(0.0f, 0.0f, width, height, t.surface);
    const float lhTitle = c.lineHeight(TextStyle::Title), lhLabel = c.lineHeight(TextStyle::Label);
    const float lhValue = c.lineHeight(TextStyle::Value), lhBody = c.lineHeight(TextStyle::Body);
    float y = kPad;

    // 1. En-tête : nom du module (et chevron s'il ouvre le choix de la vue), état toujours en haut à droite.
    const char* state = stateText(l, f.state);
    const float stateW = c.textWidth(state, TextStyle::Label) + 14.0f;
    const float chevron = f.selectable ? 16.0f : 0.0f;
    const std::string title =
        truncate(c, f.title, std::max(20.0f, width - 2.0f * kPad - stateW - 16.0f - chevron), TextStyle::Title);
    const float mid = y + 0.5f * lhTitle;
    c.text(kPad, mid, title.c_str(), t.ink, Align::Left, TextStyle::Title);
    area.titleRight = kPad + c.textWidth(title.c_str(), TextStyle::Title);
    if (f.selectable) {
        const float cx = area.titleRight + 9.0f;
        const Point v[3] = {{cx - 3.5f, mid - 1.5f}, {cx, mid + 2.0f}, {cx + 3.5f, mid - 1.5f}};
        c.polyline(v, 3, t.inkSecondary, 1.5f);
        area.titleRight += chevron;
    }
    c.text(width - kPad, mid, state, f.state == ViewState::Live ? t.ink : t.inkSecondary, Align::Right, TextStyle::Label);
    stateGlyph(c, t, f.state, width - kPad - stateW + 5.0f, mid);
    y += lhTitle + 5.0f;
    c.line({kPad, y}, {width - kPad, y}, t.border, 1.0f);
    y += 6.0f;
    area.headerBottom = y;

    // Place : le tracé garde au moins kMinPlot ; l'explication d'un geste passe avant les mesures, qui passent
    // avant la description (masquée aussi sous 400 px de large).
    const float axisH = lhBody + 8.0f;
    const float bottom = height - kPad - axisH;
    const float legendH = lhLabel + 6.0f, metricsH = lhValue + 6.0f, descH = lhBody + 6.0f;
    float room = bottom - y - legendH - f.topExtra - 4.0f - kMinPlot;
    const bool gesture = f.explanationAlpha > 0.0 && !f.explanation.empty();
    bool showDesc = false, showMetrics = false;
    if (gesture && room >= descH) {
        showDesc = true;
        room -= descH;
    }
    if (!f.metrics.empty() && room >= metricsH) {
        showMetrics = true;
        room -= metricsH;
    }
    if (!showDesc && !f.description.empty() && width >= 400.0f && room >= descH) showDesc = true;

    // 2. Légende : échantillons de trait courts ; ce qui ne tient pas sur la ligne est omis.
    {
        float x = kPad;
        const float ly = y + 0.5f * lhLabel;
        for (const LegendEntry& e : f.legend) {
            const float w = 20.0f + c.textWidth(e.text.c_str(), TextStyle::Label);
            if (x + w > width - kPad) break;
            c.line({x, ly}, {x + 14.0f, ly}, e.color, std::min(e.width, 4.0f), e.dashed);
            c.text(x + 20.0f, ly, e.text.c_str(), t.inkSecondary, Align::Left, TextStyle::Label);
            x += w + 14.0f;
        }
        y += legendH;
    }

    // 3. Mesures : « Libellé valeur », séparées d'un filet ; la valeur du preset rappelée si elle diffère ; celle du
    //    geste en cours soulignée du bleu actuel.
    if (showMetrics) {
        float x = kPad;
        const float my = y + 0.5f * lhValue;
        for (const Metric& m : f.metrics) {
            const std::string label = m.label + " ";
            const std::string before = m.previous.empty() ? std::string() : m.previous + " \xE2\x86\x92 ";
            const float wl = c.textWidth(label.c_str(), TextStyle::Label), wb = c.textWidth(before.c_str(), TextStyle::Label);
            const float wv = c.textWidth(m.value.c_str(), TextStyle::Value);
            if (x + wl + wb + wv > width - kPad) break;
            if (x > kPad) c.line({x - 8.0f, my - 0.5f * lhValue + 3.0f}, {x - 8.0f, my + 0.5f * lhValue - 3.0f}, t.border, 1.0f);
            c.text(x, my, label.c_str(), t.inkSecondary, Align::Left, TextStyle::Label);
            if (!before.empty()) c.text(x + wl, my, before.c_str(), t.inkSecondary, Align::Left, TextStyle::Label);
            c.text(x + wl + wb, my, m.value.c_str(), t.ink, Align::Left, TextStyle::Value);
            if (!m.param.empty() && m.param == f.highlight && gesture)
                c.line({x + wl + wb, my + 0.5f * lhValue}, {x + wl + wb + wv, my + 0.5f * lhValue},
                       format::scaleAlpha(t.current, f.explanationAlpha), 2.0f);
            x += wl + wb + wv + 16.0f;
        }
        y += metricsH;
    }

    // 4. Description, ou explication du geste en fondu enchaîné.
    if (showDesc) {
        const float dy = y + 0.5f * lhBody, w = width - 2.0f * kPad;
        const double a = gesture ? f.explanationAlpha : 0.0;
        // Description un peu plus contrastée que les libellés (elle se lit), moins que les valeurs.
        if (a < 1.0 && !f.description.empty())
            c.text(kPad, dy, truncate(c, f.description, w, TextStyle::Body).c_str(),
                   format::scaleAlpha(format::mix(t.inkSecondary, t.ink, 0.35), 1.0 - a), Align::Left);
        if (a > 0.0) c.text(kPad, dy, truncate(c, f.explanation, w, TextStyle::Body).c_str(), format::scaleAlpha(t.ink, a), Align::Left);
        y += descH;
    }

    area.left = kPad + f.leftMargin;
    area.right = width - kPad - f.rightMargin;
    area.top = y + f.topExtra + 4.0f;
    area.bottom = bottom;
    area.visible = area.right - area.left >= 60.0f && area.bottom - area.top >= 40.0f;
    return area;
}

/// Pas de signal : un cadre vide et une phrase qui dit quoi faire (pas un graphique vide qui ferait croire à une
/// panne).
inline void noSignal(Canvas& c, const Theme& t, const FrameLabels& l, const PlotArea& a) {
    c.line({a.left, a.bottom}, {a.right, a.bottom}, t.axis, 1.0f);
    c.line({a.left, a.top}, {a.left, a.bottom}, t.grid, 1.0f);
    // La phrase passe à la ligne aux espaces (trois lignes au plus, la dernière raccourcie si besoin).
    const float width = a.right - a.left - 16.0f, lh = c.lineHeight();
    std::vector<std::string> lines;
    std::string line;
    const std::string text = l.noSignalHint;
    for (std::size_t start = 0; start <= text.size();) {
        std::size_t end = text.find(' ', start);
        if (end == std::string::npos) end = text.size();
        const std::string word = text.substr(start, end - start);
        const std::string candidate = line.empty() ? word : line + " " + word;
        if (!line.empty() && c.textWidth(candidate.c_str()) > width) {
            lines.push_back(line);
            line = word;
        } else {
            line = candidate;
        }
        start = end + 1;
    }
    if (!line.empty()) lines.push_back(line);
    if (lines.size() > 3) {
        lines[2] += " " + lines[3];
        lines.resize(3);
    }
    float y = 0.5f * (a.top + a.bottom) - 0.5f * lh * static_cast<float>(lines.size() - 1);
    for (const std::string& s : lines) {
        c.text(0.5f * (a.left + a.right), y, truncate(c, s, width, TextStyle::Body).c_str(), t.inkSecondary, Align::Center);
        y += lh;
    }
}

/// Module coupé : le tracé reste visible, estompé.
inline void dim(Canvas& c, const Theme& t, const PlotArea& a) {
    c.fillRect(a.left - 2.0f, a.top - 2.0f, a.right - a.left + 4.0f, a.bottom - a.top + 4.0f, format::scaleAlpha(t.surface, 160.0 / 255.0));
}

/// Entrée, preset enregistré, réglage en cours, dans l'ordre qui les garde lisibles : l'entrée et le trait actuel
/// ont un liseré de la couleur du fond (il coupe ce qu'ils croisent) ; le liseré du trait actuel passe sous la trace
/// du preset, qui reste visible autour ; dans sa trace, le trait actuel garde un liseré étroit. Une courbe vide
/// n'est pas dessinée.
inline void trio(Canvas& c, const Theme& t, const std::vector<Point>& input, const std::vector<Point>& initial,
                 const std::vector<Point>& current, Color inputColor, Color currentColor) {
    const auto line = [&](const std::vector<Point>& p, Color color, float width) {
        if (p.size() >= 2) c.polyline(p.data(), p.size(), color, width, false);
    };
    line(input, t.surface, kInputWidth + Theme::kHalo);
    line(input, inputColor, kInputWidth);
    line(current, t.surface, kLineWidth + Theme::kHalo);
    line(initial, t.initial, kTraceWidth);
    line(current, t.surface, kLineWidth + 1.5f);
    line(current, currentColor, kLineWidth);
}

/// Silhouette translucide sous une courbe, jusqu'à `baseY` : allure de la voix, sans texture.
inline void silhouette(Canvas& c, const std::vector<Point>& curve, float baseY, Color color) {
    if (curve.size() < 2) return;
    std::vector<Point> shape(curve);
    shape.push_back({curve.back().x, baseY});
    shape.push_back({curve.front().x, baseY});
    c.fillPolygon(shape.data(), shape.size(), color);
}

struct TipRow {
    std::string text;
    Color color;
    float width;
};

/// Bulle d'information près du pointeur, dans les limites du tracé.
inline void tooltip(Canvas& c, const Theme& t, float px, float py, float width, float top, float bottom,
                    const std::string& header, const std::vector<TipRow>& rows) {
    const float lh = c.lineHeight();
    float boxW = c.textWidth(header.c_str());
    for (const TipRow& r : rows) boxW = std::max(boxW, 24.0f + c.textWidth(r.text.c_str()));
    boxW += 16.0f;
    const float boxH = static_cast<float>(rows.size() + 1) * lh + 12.0f;
    float bx = px + 14.0f;
    if (bx + boxW > width - 8.0f) bx = px - 14.0f - boxW;
    bx = std::max(8.0f, bx);
    const float by = std::clamp(py - 0.5f * boxH, top, std::max(top, bottom - boxH));
    c.fillRect(bx, by, boxW, boxH, t.surface);
    c.strokeRect(bx, by, boxW, boxH, t.axis, 1.0f);
    float ry = by + 6.0f + 0.5f * lh;
    c.text(bx + 8.0f, ry, header.c_str(), t.ink, Align::Left);
    for (const TipRow& r : rows) {
        ry += lh;
        c.line({bx + 8.0f, ry}, {bx + 26.0f, ry}, r.color, std::min(r.width, 4.0f));
        c.text(bx + 32.0f, ry, r.text.c_str(), t.ink, Align::Left);
    }
}

/// « 1,5 k », « 500 » : fréquence courte pour un axe.
inline std::string hz(double value, char decimal) {
    return value >= 1000.0 ? format::number(value / 1000.0, value >= 10000.0 ? 0 : 1, false, decimal) + " k"
                           : format::number(value, 0, false, decimal);
}

/// Zones du spectre, en mots : graves, médiums, présence (netteté de la voix), aigus (brillance, souffle).
inline constexpr std::size_t kRegions = 4;
inline constexpr double kRegionEdges[kRegions + 1] = {0.0, 250.0, 2000.0, 5000.0, 1e9};

/// Axe des fréquences en échelle logarithmique : zones nommées dans la ligne au-dessus du tracé ; graduations
/// principales chiffrées (100 Hz, 1 k, 10 k), secondaires en simples traits (50, 200, 500, 2 k, 5 k).
inline void frequencyAxis(Canvas& c, const Theme& t, const char* const regionNames[4], const char* unit, char decimal,
                          const std::function<float(double)>& X, double fLow, double fHigh, float left, float top,
                          float right, float bottom) {
    const float lh = c.lineHeight(), lhLabel = c.lineHeight(TextStyle::Label);
    for (std::size_t r = 0; r < kRegions; ++r) {
        const double lo = std::max(fLow, kRegionEdges[r]), hi = std::min(fHigh, kRegionEdges[r + 1]);
        if (hi <= lo) continue;
        const float x0 = X(lo), x1 = X(hi);
        if (r > 0) c.line({x0, top - lhLabel}, {x0, bottom}, format::scaleAlpha(t.grid, 0.6), 1.0f);
        if (c.textWidth(regionNames[r], TextStyle::Label) < x1 - x0 - 6.0f)
            c.text(0.5f * (x0 + x1), top - 0.5f * lhLabel - 2.0f, regionNames[r], t.inkSecondary, Align::Center, TextStyle::Label);
    }
    for (double f : {50.0, 200.0, 500.0, 2000.0, 5000.0, 20000.0})
        if (f > fLow + 1e-6 && f < fHigh - 1e-6) c.line({X(f), bottom}, {X(f), bottom + 3.0f}, t.axis, 1.0f);
    const float ty = bottom + 6.0f + 0.5f * lh;
    bool first = true;
    for (double f : {100.0, 1000.0, 10000.0}) {
        if (f < fLow - 1e-6 || f > fHigh + 1e-6) continue;
        const float x = X(f);
        const std::string label = hz(f, decimal) + (first ? std::string(" ") + unit : "");
        c.line({x, bottom}, {x, bottom + 5.0f}, t.axis, 1.0f);
        if (x + 0.5f * c.textWidth(label.c_str()) <= right + 6.0f) c.text(x, ty, label.c_str(), t.inkSecondary, Align::Center);
        first = false;
    }
    c.line({left, bottom}, {right, bottom}, t.axis, 1.0f);
}

/// Graduations de niveau à gauche : principales chiffrées tous les `major` dB (l'unité sur la plus haute),
/// secondaires en lignes estompées tous les `minor` dB ; la ligne `reference` (0 dB…) marquée.
inline void levelAxis(Canvas& c, const Theme& t, const char* unit, char decimal, const std::function<float(double)>& Y,
                      float topDb, float floorDb, float major, float minor, float left, float right,
                      double reference = 1e9) {
    if (minor > 0.0f)
        for (float db = std::floor(topDb / minor) * minor; db >= floorDb - 0.5f; db -= minor)
            if (std::fmod(std::fabs(db), major) > 0.5f) c.line({left, Y(db)}, {right, Y(db)}, format::scaleAlpha(t.grid, 0.45), 1.0f);
    bool first = true;
    for (float db = std::floor(topDb / major) * major; db >= floorDb - 0.5f; db -= major) {
        const float y = Y(db);
        c.line({left, y}, {right, y}, std::fabs(db - reference) < 0.01 ? t.axis : t.grid, 1.0f);
        const std::string label = format::number(db, 0, db > 0.0f, decimal) + (first ? std::string(" ") + unit : "");
        c.text(left - 6.0f, y, label.c_str(), t.inkSecondary, Align::Right);
        first = false;
    }
}

}  // namespace kbve::viz::draw
