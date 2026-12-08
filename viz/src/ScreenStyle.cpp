#include "ScreenStyle.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace kbve::viz::screen {

Color shade(Color c, float alpha, bool dimmed) {
    float r = c.r, g = c.g, b = c.b;
    if (dimmed) {
        constexpr float s = 0.25f;  // matrice de saturate() (Filter Effects)
        const float r2 = (0.213f + 0.787f * s) * r + (0.715f - 0.715f * s) * g + (0.072f - 0.072f * s) * b;
        const float g2 = (0.213f - 0.213f * s) * r + (0.715f + 0.285f * s) * g + (0.072f - 0.072f * s) * b;
        const float b2 = (0.213f - 0.213f * s) * r + (0.715f - 0.715f * s) * g + (0.072f + 0.928f * s) * b;
        r = r2;
        g = g2;
        b = b2;
        alpha *= 0.5f;
    }
    const auto byte = [](float x) { return static_cast<std::uint8_t>(std::lround(std::clamp(x, 0.0f, 255.0f))); };
    return {byte(r), byte(g), byte(b), byte(static_cast<float>(c.a) * std::clamp(alpha, 0.0f, 1.0f))};
}

float ease(double t) {
    const double rest = 1.0 - std::clamp(t, 0.0, 1.0);
    return static_cast<float>(1.0 - rest * rest * rest);
}

std::string dbLabel(int db, const std::string& unit, bool sign) {
    const std::string s = db < 0 ? "\xE2\x88\x92" : (sign && db > 0 ? "+" : "");
    return s + std::to_string(std::abs(db)) + "\xC2\xA0" + unit;
}

std::string hzLabel(double hz, char decimal) {
    if (hz < 1000.0) return std::to_string(static_cast<long>(std::lround(hz))) + "\xC2\xA0Hz";
    const long tenths = std::lround(hz / 100.0);
    std::string s = std::to_string(tenths / 10);
    if (tenths % 10 != 0 && hz < 10000.0) s += std::string(1, decimal) + std::to_string(tenths % 10);
    return s + "\xC2\xA0kHz";
}

void tickLabel(Canvas& c, float x, float y, const std::string& text, bool right, bool dimmed) {
    const float w = c.textWidth(text.c_str(), TextStyle::Tiny);
    const float left = right ? x - w - 10.0f : x;
    roundedRect(c, left, y - 7.0f, w + 10.0f, 14.0f, 3.0f, shade(kPill, 1.0f, dimmed));
    c.text(left + 5.0f, y, text.c_str(), shade(kInput, 0.8f, dimmed), Align::Left, TextStyle::Tiny);
}

void glowing(Canvas& c, const std::vector<Point>& points, Color color, float width, float blur, float alpha, bool dimmed) {
    if (points.size() < 2) return;
    for (const float k : {1.1f, 0.7f, 0.35f}) c.polyline(points.data(), points.size(), shade(color, 0.05f * alpha, dimmed), width + k * blur);
    c.polyline(points.data(), points.size(), shade(color, alpha, dimmed), width);
}

void roundedRect(Canvas& c, float x, float y, float w, float h, float r, Color color) {
    std::vector<Point> points;
    const float cx[4] = {x + w - r, x + w - r, x + r, x + r}, cy[4] = {y + r, y + h - r, y + h - r, y + r};
    for (int corner = 0; corner < 4; ++corner) {
        const float from = -1.5707963f + 1.5707963f * static_cast<float>(corner);
        for (int k = 0; k <= 4; ++k) {
            const float a = from + 1.5707963f * static_cast<float>(k) / 4.0f;
            points.push_back({cx[corner] + r * std::cos(a), cy[corner] + r * std::sin(a)});
        }
    }
    c.fillPolygon(points.data(), points.size(), color);
}

void laneLabel(Canvas& c, float x, float y, const std::vector<std::pair<const std::string*, Color>>& parts, bool dimmed) {
    const char* separator = "  \xC2\xB7  ";
    const float sepW = c.textWidth(separator, TextStyle::Tiny);
    float width = 0.0f;
    for (std::size_t k = 0; k < parts.size(); ++k) width += c.textWidth(parts[k].first->c_str(), TextStyle::Tiny) + (k > 0 ? sepW : 0.0f);
    roundedRect(c, x - 6.0f, y - 11.0f, width + 12.0f, 16.0f, 4.0f, shade(kPill, 1.0f, dimmed));
    const float cy = y - 3.0f;
    for (std::size_t k = 0; k < parts.size(); ++k) {
        if (k > 0) {
            c.text(x, cy, separator, shade(kSeparator, 1.0f, dimmed), Align::Left, TextStyle::Tiny);
            x += sepW;
        }
        c.text(x, cy, parts[k].first->c_str(), shade(parts[k].second, 1.0f, dimmed), Align::Left, TextStyle::Tiny);
        x += c.textWidth(parts[k].first->c_str(), TextStyle::Tiny);
    }
}

}  // namespace kbve::viz::screen
