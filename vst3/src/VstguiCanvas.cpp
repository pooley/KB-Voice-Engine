#include "VstguiCanvas.h"

#include <cmath>
#include <string>

#include "vstgui/lib/ccolor.h"
#include "vstgui/lib/cgraphicspath.h"
#include "vstgui/lib/clinestyle.h"
#include "vstgui/lib/cstring.h"

namespace kbve::vst3 {

using namespace VSTGUI;

namespace {

CColor toColor(kbve::viz::Color c) { return CColor(c.r, c.g, c.b, c.a); }

/// Tailles et graisses des rôles, comme dans le panneau d'OBS : courant, libellé un peu plus petit, valeur en gras,
/// titre un peu plus grand et en gras.
constexpr struct {
    double size;
    int32_t style;
} kRoles[4] = {{12.0, kNormalFace}, {11.0, kNormalFace}, {12.0, kBoldFace}, {14.5, kBoldFace}};

}  // namespace

CanvasFonts::CanvasFonts() {
    for (int k = 0; k < 4; ++k) fonts_[k] = makeOwned<CFontDesc>("Manrope", kRoles[k].size, kRoles[k].style);
}

CFontRef CanvasFonts::font(kbve::viz::TextStyle style) const {
    return fonts_[static_cast<int>(style)];
}

VstguiCanvas::VstguiCanvas(CDrawContext& context, const CanvasFonts& fonts, CPoint origin)
    : context_(context), fonts_(fonts), origin_(origin) {
    context_.getClipRect(clipAtStart_);
    context_.setDrawMode(kAntiAliasing | kNonIntegralMode);
}

void VstguiCanvas::stroke(kbve::viz::Color color, float width, bool dashed) {
    context_.setFrameColor(toColor(color));
    context_.setLineWidth(width);
    if (dashed) {
        const CLineStyle::CoordVector lengths = {3.0 / width, 3.0 / width};  // en largeurs de trait : 3 px, 3 px
        context_.setLineStyle(CLineStyle(CLineStyle::kLineCapButt, CLineStyle::kLineJoinMiter, 0.0, lengths));
    } else {
        context_.setLineStyle(kLineSolid);
    }
}

void VstguiCanvas::fillRect(float x, float y, float w, float h, kbve::viz::Color color) {
    context_.setFillColor(toColor(color));
    const CPoint p = at(x, y);
    context_.drawRect(CRect(p.x, p.y, p.x + w, p.y + h), kDrawFilled);
}

void VstguiCanvas::strokeRect(float x, float y, float w, float h, kbve::viz::Color color, float width) {
    stroke(color, width, false);
    const CPoint p = at(x, y);
    context_.drawRect(CRect(p.x, p.y, p.x + w, p.y + h), kDrawStroked);
}

void VstguiCanvas::line(kbve::viz::Point a, kbve::viz::Point b, kbve::viz::Color color, float width, bool dashed) {
    stroke(color, width, dashed);
    context_.drawLine(at(a.x, a.y), at(b.x, b.y));
}

void VstguiCanvas::polyline(const kbve::viz::Point* points, std::size_t count, kbve::viz::Color color, float width,
                            bool dashed) {
    if (count < 2) return;
    SharedPointer<CGraphicsPath> path = owned(context_.createGraphicsPath());
    if (!path) return;
    path->beginSubpath(at(points[0].x, points[0].y));
    for (std::size_t k = 1; k < count; ++k) path->addLine(at(points[k].x, points[k].y));
    stroke(color, width, dashed);
    context_.drawGraphicsPath(path, CDrawContext::kPathStroked);
}

void VstguiCanvas::fillPolygon(const kbve::viz::Point* points, std::size_t count, kbve::viz::Color color) {
    if (count < 3) return;
    SharedPointer<CGraphicsPath> path = owned(context_.createGraphicsPath());
    if (!path) return;
    path->beginSubpath(at(points[0].x, points[0].y));
    for (std::size_t k = 1; k < count; ++k) path->addLine(at(points[k].x, points[k].y));
    path->closeSubpath();
    context_.setFillColor(toColor(color));
    context_.drawGraphicsPath(path, CDrawContext::kPathFilled);
}

void VstguiCanvas::dot(kbve::viz::Point center, float radius, kbve::viz::Color color) {
    context_.setFillColor(toColor(color));
    const CPoint c = at(center.x, center.y);
    context_.drawEllipse(CRect(c.x - radius, c.y - radius, c.x + radius, c.y + radius), kDrawFilled);
}

void VstguiCanvas::text(float x, float y, const char* utf8, kbve::viz::Color color, kbve::viz::Align align,
                        kbve::viz::TextStyle style) {
    if (utf8 == nullptr || *utf8 == '\0') return;
    context_.setFont(fonts_.font(style));
    context_.setFontColor(toColor(color));
    const UTF8String s(utf8);
    const double w = context_.getStringWidth(s.getPlatformString());
    const double h = lineHeight(style);
    double left = x;
    if (align == kbve::viz::Align::Center) left -= 0.5 * w;
    else if (align == kbve::viz::Align::Right) left -= w;
    const CPoint p = at(static_cast<float>(left), y);
    // Une ligne de la hauteur du rôle, centrée sur y : le texte y est centré verticalement par VSTGUI.
    context_.drawString(s.getPlatformString(), CRect(p.x, p.y - 0.5 * h, p.x + w + 2.0, p.y + 0.5 * h), kLeftText, true);
}

float VstguiCanvas::textWidth(const char* utf8, kbve::viz::TextStyle style) {
    if (utf8 == nullptr || *utf8 == '\0') return 0.0f;
    context_.setFont(fonts_.font(style));
    // DirectWrite ne compte pas les espaces de fin : ajoutées ici (les vues mesurent « nom + espace »).
    std::string text(utf8);
    std::size_t trailing = 0;
    while (!text.empty() && text.back() == ' ') {
        text.pop_back();
        ++trailing;
    }
    double width = text.empty() ? 0.0 : context_.getStringWidth(UTF8String(text).getPlatformString());
    if (trailing > 0) {
        const double space = context_.getStringWidth(UTF8String("x x").getPlatformString()) -
                             context_.getStringWidth(UTF8String("xx").getPlatformString());
        width += static_cast<double>(trailing) * space;
    }
    return static_cast<float>(width);
}

float VstguiCanvas::lineHeight(kbve::viz::TextStyle style) {
    return static_cast<float>(std::ceil(fonts_.font(style)->getSize() * 1.35));
}

void VstguiCanvas::clip(float x, float y, float w, float h) {
    const CPoint p = at(x, y);
    CRect r(p.x, p.y, p.x + w, p.y + h);
    r.bound(clipAtStart_);
    context_.setClipRect(r);
}

void VstguiCanvas::resetClip() {
    context_.setClipRect(clipAtStart_);
}

}  // namespace kbve::vst3
