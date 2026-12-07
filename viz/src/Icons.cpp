#include "kbve/viz/Icons.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <string_view>

namespace kbve::viz {

namespace {

constexpr double kPi = 3.14159265358979323846;

/// Lecteur des nombres et drapeaux d'un tracé SVG. Les nombres sont lus à la main (le séparateur décimal du C peut
/// dépendre des réglages de langue de l'hôte).
class Reader {
public:
    explicit Reader(std::string_view s) : s_(s) {}

    void skip() {
        while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == ',' || s_[i_] == '\n' || s_[i_] == '\r' || s_[i_] == '\t')) ++i_;
    }
    bool done() {
        skip();
        return i_ >= s_.size();
    }
    char peek() const { return s_[i_]; }
    void advance() { ++i_; }
    bool atNumber() {
        skip();
        if (i_ >= s_.size()) return false;
        const char c = s_[i_];
        return (c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.';
    }

    bool number(double& out) {
        skip();
        std::size_t j = i_;
        double sign = 1.0;
        if (j < s_.size() && (s_[j] == '-' || s_[j] == '+')) sign = s_[j++] == '-' ? -1.0 : 1.0;
        double value = 0.0;
        bool digits = false;
        while (j < s_.size() && s_[j] >= '0' && s_[j] <= '9') {
            value = value * 10.0 + (s_[j++] - '0');
            digits = true;
        }
        if (j < s_.size() && s_[j] == '.') {
            ++j;
            double unit = 0.1;
            while (j < s_.size() && s_[j] >= '0' && s_[j] <= '9') {
                value += (s_[j++] - '0') * unit;
                unit *= 0.1;
                digits = true;
            }
        }
        if (!digits) return false;
        if (j < s_.size() && (s_[j] == 'e' || s_[j] == 'E')) {
            std::size_t k = j + 1;
            int expSign = 1, exponent = 0;
            if (k < s_.size() && (s_[k] == '-' || s_[k] == '+')) expSign = s_[k++] == '-' ? -1 : 1;
            const std::size_t first = k;
            while (k < s_.size() && s_[k] >= '0' && s_[k] <= '9') exponent = exponent * 10 + (s_[k++] - '0');
            if (k > first) {
                value *= std::pow(10.0, expSign * exponent);
                j = k;
            }
        }
        out = sign * value;
        i_ = j;
        return true;
    }

    /// Drapeau d'un arc : un seul chiffre, collé ou non au suivant (« a5 5 0 010 7 »).
    bool flag(bool& out) {
        skip();
        if (i_ < s_.size() && (s_[i_] == '0' || s_[i_] == '1')) {
            out = s_[i_++] == '1';
            return true;
        }
        return false;
    }

private:
    std::string_view s_;
    std::size_t i_ = 0;
};

struct Pt {
    double x = 0.0, y = 0.0;
};

/// Construit les lignes brisées d'un tracé.
class Builder {
public:
    void moveTo(Pt p) {
        flush();
        at_ = start_ = p;
    }
    void lineTo(Pt p) {
        if (line_.empty()) line_.push_back(point(at_));
        line_.push_back(point(p));
        at_ = p;
    }
    void close() {
        if (!line_.empty()) {
            lineTo(start_);
            flush();
        }
        at_ = start_;
    }
    void cubic(Pt c1, Pt c2, Pt p) {
        const Pt a = at_;
        constexpr int kSteps = 24;
        for (int k = 1; k <= kSteps; ++k) {
            const double t = static_cast<double>(k) / kSteps, u = 1.0 - t;
            const double b0 = u * u * u, b1 = 3 * u * u * t, b2 = 3 * u * t * t, b3 = t * t * t;
            lineTo({b0 * a.x + b1 * c1.x + b2 * c2.x + b3 * p.x, b0 * a.y + b1 * c1.y + b2 * c2.y + b3 * p.y});
        }
    }
    void quadratic(Pt c, Pt p) {
        const Pt a = at_;
        constexpr int kSteps = 20;
        for (int k = 1; k <= kSteps; ++k) {
            const double t = static_cast<double>(k) / kSteps, u = 1.0 - t;
            lineTo({u * u * a.x + 2 * u * t * c.x + t * t * p.x, u * u * a.y + 2 * u * t * c.y + t * t * p.y});
        }
    }
    /// Arc elliptique de la spécification SVG (paramètres de l'extrémité ramenés au centre, annexe B.2.4).
    void arc(double rx, double ry, double rotation, bool large, bool sweep, Pt p) {
        const Pt a = at_;
        if ((a.x == p.x && a.y == p.y)) return;
        rx = std::fabs(rx);
        ry = std::fabs(ry);
        if (rx == 0.0 || ry == 0.0) {
            lineTo(p);
            return;
        }
        const double phi = rotation * kPi / 180.0, cs = std::cos(phi), sn = std::sin(phi);
        const double dx = 0.5 * (a.x - p.x), dy = 0.5 * (a.y - p.y);
        const double x1 = cs * dx + sn * dy, y1 = -sn * dx + cs * dy;
        const double lambda = x1 * x1 / (rx * rx) + y1 * y1 / (ry * ry);
        if (lambda > 1.0) {
            rx *= std::sqrt(lambda);
            ry *= std::sqrt(lambda);
        }
        const double num = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1;
        const double den = rx * rx * y1 * y1 + ry * ry * x1 * x1;
        double coef = den > 0.0 ? std::sqrt(std::max(0.0, num / den)) : 0.0;
        if (large == sweep) coef = -coef;
        const double cxp = coef * rx * y1 / ry, cyp = -coef * ry * x1 / rx;
        const double cx = cs * cxp - sn * cyp + 0.5 * (a.x + p.x), cy = sn * cxp + cs * cyp + 0.5 * (a.y + p.y);
        const auto angle = [](double ux, double uy, double vx, double vy) {
            return std::atan2(ux * vy - uy * vx, ux * vx + uy * vy);
        };
        const double t1 = angle(1.0, 0.0, (x1 - cxp) / rx, (y1 - cyp) / ry);
        double dt = angle((x1 - cxp) / rx, (y1 - cyp) / ry, (-x1 - cxp) / rx, (-y1 - cyp) / ry);
        if (!sweep && dt > 0.0) dt -= 2.0 * kPi;
        if (sweep && dt < 0.0) dt += 2.0 * kPi;
        const int steps = std::max(4, static_cast<int>(std::ceil(std::fabs(dt) / (kPi / 36.0))));
        for (int k = 1; k < steps; ++k) {
            const double t = t1 + dt * k / steps, ct = std::cos(t), st = std::sin(t);
            lineTo({cx + rx * cs * ct - ry * sn * st, cy + rx * sn * ct + ry * cs * st});
        }
        lineTo(p);  // l'extrémité exacte
    }

    Pt at() const { return at_; }
    std::vector<std::vector<Point>> finish() {
        flush();
        return std::move(lines_);
    }

private:
    static Point point(Pt p) { return {static_cast<float>(p.x), static_cast<float>(p.y)}; }
    void flush() {
        if (line_.size() >= 2) lines_.push_back(std::move(line_));
        line_.clear();
    }

    std::vector<std::vector<Point>> lines_;
    std::vector<Point> line_;
    Pt at_, start_;
};

bool isCommand(char c) {
    switch (c) {
        case 'M': case 'm': case 'L': case 'l': case 'H': case 'h': case 'V': case 'v': case 'C': case 'c':
        case 'S': case 's': case 'Q': case 'q': case 'T': case 't': case 'A': case 'a': case 'Z': case 'z':
            return true;
        default:
            return false;
    }
}

Icon make(std::initializer_list<std::string_view> paths, float strokeWidth = 1.8f) {
    Icon icon;
    icon.strokeWidth = strokeWidth;
    for (std::string_view d : paths) icon.paths.push_back({parsePath(d), 1.0f});
    return icon;
}

}  // namespace

std::vector<std::vector<Point>> parsePath(std::string_view d) {
    Reader r(d);
    Builder b;
    char command = 0;
    Pt control;  // dernier point de contrôle (S, T)
    char previous = 0;
    while (!r.done()) {
        if (isCommand(r.peek())) {
            command = r.peek();
            r.advance();
        } else if (command == 0 || !r.atNumber()) {
            break;  // caractère inconnu, ou nombre sans commande
        }
        const bool rel = command >= 'a' && command <= 'z';
        const char upper = static_cast<char>(rel ? command - 'a' + 'A' : command);
        const Pt at = b.at();
        const auto absolute = [&](double x, double y) { return rel ? Pt{at.x + x, at.y + y} : Pt{x, y}; };
        double v[6];
        const auto read = [&](int n) {
            for (int k = 0; k < n; ++k)
                if (!r.number(v[k])) return false;
            return true;
        };
        bool ok = true;
        switch (upper) {
            case 'Z':
                b.close();
                command = 0;  // des nombres après Z ne répètent rien
                break;
            case 'M':
                if ((ok = read(2))) {
                    b.moveTo(absolute(v[0], v[1]));
                    command = rel ? 'l' : 'L';  // coordonnées suivantes : des lignes
                }
                break;
            case 'L':
                if ((ok = read(2))) b.lineTo(absolute(v[0], v[1]));
                break;
            case 'H':
                if ((ok = read(1))) b.lineTo({rel ? at.x + v[0] : v[0], at.y});
                break;
            case 'V':
                if ((ok = read(1))) b.lineTo({at.x, rel ? at.y + v[0] : v[0]});
                break;
            case 'C':
                if ((ok = read(6))) {
                    const Pt c1 = absolute(v[0], v[1]), c2 = absolute(v[2], v[3]), p = absolute(v[4], v[5]);
                    b.cubic(c1, c2, p);
                    control = c2;
                }
                break;
            case 'S':
                if ((ok = read(4))) {
                    const Pt c1 = (previous == 'C' || previous == 'S') ? Pt{2 * at.x - control.x, 2 * at.y - control.y} : at;
                    const Pt c2 = absolute(v[0], v[1]), p = absolute(v[2], v[3]);
                    b.cubic(c1, c2, p);
                    control = c2;
                }
                break;
            case 'Q':
                if ((ok = read(4))) {
                    const Pt c = absolute(v[0], v[1]), p = absolute(v[2], v[3]);
                    b.quadratic(c, p);
                    control = c;
                }
                break;
            case 'T':
                if ((ok = read(2))) {
                    const Pt c = (previous == 'Q' || previous == 'T') ? Pt{2 * at.x - control.x, 2 * at.y - control.y} : at;
                    const Pt p = absolute(v[0], v[1]);
                    b.quadratic(c, p);
                    control = c;
                }
                break;
            case 'A': {
                bool large = false, sweep = false;
                ok = r.number(v[0]) && r.number(v[1]) && r.number(v[2]) && r.flag(large) && r.flag(sweep) && r.number(v[3]) &&
                     r.number(v[4]);
                if (ok) b.arc(v[0], v[1], v[2], large, sweep, absolute(v[3], v[4]));
                break;
            }
            default:
                ok = false;
                break;
        }
        if (!ok) break;
        previous = upper;
    }
    return b.finish();
}

const Icon& moduleIcon(std::string_view id) {
    static const Icon pitch = make({"M7 19V5M3.5 8.5L7 5l3.5 3.5", "M17 5v14M13.5 15.5L17 19l3.5-3.5"});
    static const Icon compressor = make({"M4 20V4M4 20h16", "M4 20l8-8c2-2 4-2.6 8-3.6"});
    static const Icon filter = [] {
        Icon i = make({"M3 20h18", "M3 19c4 0 5-11 9-11h9"});
        i.paths[0].opacity = 0.35f;
        return i;
    }();
    static const Icon ringmod = [] {
        Icon i = make({"M6.5 12c1.5-3.4 3.5-3.4 5.5 0s4 3.4 5.5 0"});
        i.circles.push_back({{12.0f, 12.0f}, 8.5f, false});
        return i;
    }();
    static const Icon resonator = make({"M3 20h18", "M6 20v-7M10 20V5M14 20V9M18 20v-5"});
    static const Icon saturator = make({"M3 12c1.5-4.5 3-6 5-6h2c2 0 2.2 12 4 12h2c2 0 3.5-1.5 5-6"});
    static const Icon bitcrusher = make({"M3 19h4v-4h4v-4h4V7h4V5"});
    static const Icon band = [] {
        Icon i = make({"M3 20h18", "M3 19c4.5 0 5-12 9-12s4.5 12 9 12"});
        i.paths[0].opacity = 0.35f;
        return i;
    }();
    static const Icon deesser =
        make({"M14.5 6.5C13.2 4.6 7.5 4.3 7.5 8c0 4 7.5 3 7.5 7.2 0 3.6-6.2 3.7-8 1.6", "M19.5 9v9M17 15.5l2.5 2.5 2.5-2.5"});
    static const Icon delay = make({"M4 19V6M9.5 19V9.5M15 19v-6M20.5 19v-3"});
    static const Icon reverb = [] {
        Icon i = make({"M9 8.5a5 5 0 010 7M12.5 5.5a9.5 9.5 0 010 13M16 3a13.5 13.5 0 010 18"});
        i.circles.push_back({{5.0f, 12.0f}, 1.6f, true});
        return i;
    }();
    static const Icon none;
    if (id == "pitch") return pitch;
    if (id == "compressor") return compressor;
    if (id == "filter") return filter;
    if (id == "ringmod") return ringmod;
    if (id == "resonator") return resonator;
    if (id == "saturator") return saturator;
    if (id == "bitcrusher") return bitcrusher;
    if (id == "band") return band;
    if (id == "deesser") return deesser;
    if (id == "delay") return delay;
    if (id == "reverb") return reverb;
    return none;
}

const Icon& glyph(Glyph g) {
    static const Icon library = make({"M4 6h16M4 12h16M4 18h10"}, 2.0f);
    static const Icon previous = make({"M15 6l-6 6 6 6"}, 2.2f);
    static const Icon next = make({"M9 6l6 6-6 6"}, 2.2f);
    static const Icon save =
        make({"M5 3h11l4 4v13a1 1 0 01-1 1H5a1 1 0 01-1-1V4a1 1 0 011-1z", "M8 3v5h7V3M8 21v-7h8v7"}, 2.0f);
    static const Icon revert = make({"M3 12a9 9 0 109-9 9.5 9.5 0 00-6.7 2.8L3 8", "M3 3v5h5"}, 2.0f);
    static const Icon undo = make({"M9 14L4 9l5-5", "M4 9h10a6 6 0 010 12h-3"}, 2.0f);
    static const Icon redo = make({"M15 14l5-5-5-5", "M20 9H10a6 6 0 000 12h3"}, 2.0f);
    static const Icon settings = [] {
        Icon i = make({"M9.98 4.98L10.06 2.39L13.94 2.39L14.02 4.98L17.07 6.74L19.35 5.52L21.29 8.87L19.08 10.24L19.08 13.76"
                       "L21.29 15.13L19.35 18.48L17.07 17.26L14.02 19.02L13.94 21.61L10.06 21.61L9.98 19.02L6.93 17.26"
                       "L4.65 18.48L2.71 15.13L4.92 13.76L4.92 10.24L2.71 8.87L4.65 5.52L6.93 6.74Z"},
                      1.8f);
        i.circles.push_back({{12.0f, 12.0f}, 3.2f, false});
        return i;
    }();
    static const Icon close = make({"M6 6l12 12M18 6L6 18"}, 2.2f);
    switch (g) {
        case Glyph::Library: return library;
        case Glyph::Previous: return previous;
        case Glyph::Next: return next;
        case Glyph::Save: return save;
        case Glyph::Revert: return revert;
        case Glyph::Undo: return undo;
        case Glyph::Redo: return redo;
        case Glyph::Settings: return settings;
        case Glyph::Close:
        default: return close;
    }
}

const std::vector<std::vector<Point>>& monogram() {
    static const std::vector<std::vector<Point>> shapes =
        parsePath("M125 51.9863L92.9346 83L124.913 115L79.9453 159.998V129.998L94.9336 115L62.9551 83L94.8457 51.9863L42.9697 0"
                  "H72.9492L125 51.9863ZM64.9551 115L42.9697 137V93L64.9551 115ZM20.9863 115L0 94V21L20.9854 0L20.9863 115Z"
                  "M64.9551 52L42.9697 74V30L64.9551 52Z");
    return shapes;
}

void paintIcon(Painter& painter, const Icon& icon, float x, float y, float size, Rgba color) {
    const float k = size / icon.viewBox, width = icon.strokeWidth * k;
    const auto place = [&](Point p) { return Point{x + p.x * k, y + p.y * k}; };
    for (const Icon::Path& path : icon.paths) {
        Rgba c = color;
        c.a *= path.opacity;
        for (const auto& line : path.lines) {
            std::vector<Point> points;
            points.reserve(line.size());
            for (Point p : line) points.push_back(place(p));
            painter.stroke(points, width, c);
        }
    }
    for (const Icon::Circle& circle : icon.circles) {
        std::vector<Point> points;
        constexpr int kSteps = 72;
        for (int i = 0; i <= kSteps; ++i) {
            const double a = 2.0 * kPi * i / kSteps;
            points.push_back(place({circle.center.x + circle.radius * static_cast<float>(std::cos(a)),
                                    circle.center.y + circle.radius * static_cast<float>(std::sin(a))}));
        }
        if (circle.filled) painter.polygon(points, color);
        else painter.stroke(points, width, color);
    }
}

void paintMonogram(Painter& painter, float x, float y, float height, Rgba color) {
    const float k = height / kMonogramHeight;
    for (const auto& shape : monogram()) {
        std::vector<Point> points;
        points.reserve(shape.size());
        for (Point p : shape) points.push_back({x + p.x * k, y + p.y * k});
        painter.polygon(points, color);
    }
}

}  // namespace kbve::viz
