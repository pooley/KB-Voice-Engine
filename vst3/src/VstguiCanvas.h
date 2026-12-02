#pragma once
#include "kbve/viz/Canvas.h"
#include "vstgui/lib/cdrawcontext.h"
#include "vstgui/lib/cfont.h"

namespace kbve::vst3 {

/// Polices des rôles de texte (TextStyle), dans la famille du plugin (Manrope, intégrée au paquet ; à défaut, la
/// police du système). Créées une fois, gardées par la vue.
class CanvasFonts {
public:
    CanvasFonts();
    VSTGUI::CFontRef font(kbve::viz::TextStyle style) const;

private:
    VSTGUI::SharedPointer<VSTGUI::CFontDesc> fonts_[4];
};

/// La surface de dessin des vues (kbve/viz/Canvas.h) sur un contexte de dessin VSTGUI (Direct2D sous Windows) :
/// traits et formes lissés, texte des rôles avec CanvasFonts. Coordonnées en pixels logiques de la vue.
class VstguiCanvas final : public kbve::viz::Canvas {
public:
    VstguiCanvas(VSTGUI::CDrawContext& context, const CanvasFonts& fonts, VSTGUI::CPoint origin);

    void fillRect(float x, float y, float w, float h, kbve::viz::Color color) override;
    void strokeRect(float x, float y, float w, float h, kbve::viz::Color color, float width) override;
    void line(kbve::viz::Point a, kbve::viz::Point b, kbve::viz::Color color, float width, bool dashed) override;
    void polyline(const kbve::viz::Point* points, std::size_t count, kbve::viz::Color color, float width,
                  bool dashed) override;
    void fillPolygon(const kbve::viz::Point* points, std::size_t count, kbve::viz::Color color) override;
    void dot(kbve::viz::Point center, float radius, kbve::viz::Color color) override;
    void text(float x, float y, const char* utf8, kbve::viz::Color color, kbve::viz::Align align,
              kbve::viz::TextStyle style) override;
    float textWidth(const char* utf8, kbve::viz::TextStyle style) override;
    float lineHeight(kbve::viz::TextStyle style) override;
    void clip(float x, float y, float w, float h) override;
    void resetClip() override;

private:
    VSTGUI::CPoint at(float x, float y) const { return {origin_.x + x, origin_.y + y}; }
    void stroke(kbve::viz::Color color, float width, bool dashed);

    VSTGUI::CDrawContext& context_;
    const CanvasFonts& fonts_;
    VSTGUI::CPoint origin_;
    VSTGUI::CRect clipAtStart_;
};

}  // namespace kbve::vst3
