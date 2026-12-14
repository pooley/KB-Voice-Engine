#include "VstguiCanvas.h"

#include <cmath>
#include <string>

#include "vstgui/lib/ccolor.h"
#include "vstgui/lib/cgraphicspath.h"
#include "vstgui/lib/clinestyle.h"
#include "vstgui/lib/cstring.h"
#include "vstgui/lib/platform/iplatformbitmap.h"
#if defined(_WIN32)
#include "vstgui/lib/platform/platformfactory.h"
#include "vstgui/lib/platform/win32/win32factory.h"
#endif

namespace kbve::vst3 {

using namespace VSTGUI;

namespace {

CColor toColor(kbve::viz::Color c) { return CColor(c.r, c.g, c.b, c.a); }

/// Police, taille et graisse des rôles, comme dans le panneau d'OBS : courant, libellé un peu plus petit, valeur en
/// gras, titre un peu plus grand et en gras ; puis ceux de la maquette : libellé d'une commande (11 px gras), petit
/// titre (10 px, graisse 800 rendue en gras), graduation (8,5 px), marque (9 px gras), nom du module (18 px gras), nom
/// d'une tuile (10,5 px gras), et l'afficheur : nom et retouches en points (Doto, graisse 900 rendue en gras), famille
/// (Oxanium), et ses nom et nombre plus petits d'une fenêtre étroite ; enfin un preset de la bibliothèque et le texte
/// d'un champ (13 px), le preset chargé en gras.
constexpr struct {
    const char* family;
    double size;
    int32_t style;
} kRoles[kbve::viz::kTextStyles] = {
    {"Manrope", 12.0, kNormalFace}, {"Manrope", 11.0, kNormalFace}, {"Manrope", 12.0, kBoldFace},
    {"Manrope", 14.5, kBoldFace},   {"Manrope", 11.0, kBoldFace},   {"Manrope", 10.0, kBoldFace},
    {"Manrope", 8.5, kNormalFace},  {"Manrope", 9.0, kBoldFace},    {"Manrope", 18.0, kBoldFace},
    {"Manrope", 10.5, kBoldFace},   {"Doto", 20.0, kBoldFace},      {"Doto", 22.0, kBoldFace},
    {"Oxanium", 10.0, kBoldFace},   {"Doto", 17.0, kBoldFace},      {"Doto", 16.0, kBoldFace},
    {"Manrope", 13.0, kNormalFace}, {"Manrope", 13.0, kBoldFace}};

}  // namespace

std::string bundleResources(const std::string& binaryPath) {
    std::string path = binaryPath;
    for (int k = 0; k < 2; ++k) {  // le binaire, puis le dossier de l'architecture
        const std::size_t slash = path.find_last_of("\\/");
        if (slash == std::string::npos || slash == 0) return {};
        path.erase(slash);
    }
    return path + "\\Resources\\";
}

void useBundleFonts(const std::string& binaryPath) {
#if defined(_WIN32)
    const std::string resources = bundleResources(binaryPath);
    if (resources.empty()) return;
    if (auto factory = getPlatformFactory().asWin32Factory()) factory->setResourceBasePath(UTF8String(resources));
#else
    (void)binaryPath;
#endif
}

CanvasResources::CanvasResources() {
    for (int k = 0; k < kbve::viz::kTextStyles; ++k)
        fonts_[k] = makeOwned<CFontDesc>(kRoles[k].family, kRoles[k].size, kRoles[k].style);
}

CFontRef CanvasResources::font(kbve::viz::TextStyle style) const {
    return fonts_[static_cast<int>(style)];
}

CBitmap* CanvasResources::bitmap(const kbve::viz::Image& image, double scale) {
    Entry& entry = bitmaps_[image.serial()];
    entry.used = true;
    if (entry.bitmap && entry.version == image.version() && entry.scale == scale) return entry.bitmap;
    // Copie en pixels physiques, prémultipliée, dans l'ordre des octets de la plateforme.
    entry.bitmap = makeOwned<CBitmap>(static_cast<CCoord>(image.width()), static_cast<CCoord>(image.height()));
    entry.version = image.version();
    entry.scale = scale;
    if (auto platform = entry.bitmap->getPlatformBitmap()) {
        platform->setScaleFactor(scale);
        if (auto access = platform->lockPixels(true)) {
            const std::vector<std::uint8_t> rgba = image.toRgba8(true);
            int order[4] = {0, 1, 2, 3};  // position de R, V, B, A dans un pixel de la plateforme
            switch (access->getPixelFormat()) {
                case IPlatformBitmapPixelAccess::kARGB: order[0] = 1, order[1] = 2, order[2] = 3, order[3] = 0; break;
                case IPlatformBitmapPixelAccess::kRGBA: break;
                case IPlatformBitmapPixelAccess::kABGR: order[0] = 3, order[1] = 2, order[2] = 1, order[3] = 0; break;
                case IPlatformBitmapPixelAccess::kBGRA: order[0] = 2, order[1] = 1, order[2] = 0, order[3] = 3; break;
            }
            for (int y = 0; y < image.height(); ++y) {
                std::uint8_t* row = access->getAddress() + static_cast<std::size_t>(y) * access->getBytesPerRow();
                for (int x = 0; x < image.width(); ++x) {
                    const std::uint8_t* src = rgba.data() + (static_cast<std::size_t>(y) * image.width() + x) * 4;
                    for (int c = 0; c < 4; ++c) row[x * 4 + order[c]] = src[c];
                }
            }
        }
    }
    return entry.bitmap;
}

void CanvasResources::forgetUnused() {
    for (auto it = bitmaps_.begin(); it != bitmaps_.end();) {
        if (!it->second.used) {
            it = bitmaps_.erase(it);
        } else {
            it->second.used = false;
            ++it;
        }
    }
}

VstguiCanvas::VstguiCanvas(CDrawContext& context, CanvasResources& resources, CPoint origin)
    : context_(context), resources_(resources), origin_(origin) {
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
    context_.setFont(resources_.font(style));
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
    context_.setFont(resources_.font(style));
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
    return static_cast<float>(std::ceil(resources_.font(style)->getSize() * 1.35));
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

void VstguiCanvas::image(float x, float y, float w, float h, const kbve::viz::Image& image) {
    if (image.empty() || w <= 0.0f || h <= 0.0f) return;
    // Calculée à la densité de l'écran (à un pixel près, l'arrondi de la taille) : posée pixel pour pixel, sans
    // rééchantillonnage ; sinon, étirée au rectangle.
    double scale = static_cast<double>(image.width()) / w;
    const double device = context_.getScaleFactor();
    if (std::fabs(image.width() - w * device) <= 1.0 && std::fabs(image.height() - h * device) <= 1.0) scale = device;
    CBitmap* bitmap = resources_.bitmap(image, scale);
    if (bitmap == nullptr) return;
    const CPoint p = at(x, y);
    context_.drawBitmap(bitmap, CRect(p.x, p.y, p.x + w, p.y + h));
}

}  // namespace kbve::vst3
