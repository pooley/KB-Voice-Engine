#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>

#include "kbve/viz/Canvas.h"
#include "kbve/viz/Raster.h"
#include "vstgui/lib/cbitmap.h"
#include "vstgui/lib/cdrawcontext.h"
#include "vstgui/lib/cfont.h"

namespace kbve::vst3 {

/// Le dossier des ressources du paquet, barre finale comprise, d'après le chemin du binaire du plugin
/// (…/KB Voice Engine.vst3/Contents/x86_64-win/KB Voice Engine.vst3 → …/Contents/Resources/) ; vide si le chemin est trop
/// court.
std::string bundleResources(const std::string& binaryPath);
/// Les polices du paquet (Contents/Resources/Fonts) pour VSTGUI, d'après le chemin du binaire du plugin. Le SDK donne
/// déjà ce dossier à VSTGUI à l'ouverture du module, mais sans la barre finale : VSTGUI y colle « Fonts » et cherche
/// alors « ResourcesFonts », puis se rabat sur les polices du système. Windows seulement (ailleurs, rien à faire).
void useBundleFonts(const std::string& binaryPath);

/// Ce que la surface de dessin garde d'une image à l'autre, tenu par la vue : les polices des rôles de texte
/// (Manrope, intégrée au paquet ; à défaut, la police du système) et les copies VSTGUI des images calculées
/// (refaites seulement quand l'image change).
class CanvasResources {
public:
    CanvasResources();
    VSTGUI::CFontRef font(kbve::viz::TextStyle style) const;
    /// La copie VSTGUI d'une image calculée, affichée à la densité `scale` (pixels physiques par pixel logique).
    VSTGUI::CBitmap* bitmap(const kbve::viz::Image& image, double scale);
    /// Oublie les copies dont aucune image ne s'est servie depuis l'appel précédent (après chaque dessin).
    void forgetUnused();

private:
    struct Entry {
        std::uint64_t version = 0;
        double scale = 1.0;
        VSTGUI::SharedPointer<VSTGUI::CBitmap> bitmap;
        bool used = false;
    };
    VSTGUI::SharedPointer<VSTGUI::CFontDesc> fonts_[kbve::viz::kTextStyles];
    std::unordered_map<std::uint64_t, Entry> bitmaps_;
};

/// La surface de dessin des vues (kbve/viz/Canvas.h) sur un contexte de dessin VSTGUI (Direct2D sous Windows) :
/// traits et formes lissés, texte des rôles, images calculées. Coordonnées en pixels logiques de la vue.
class VstguiCanvas final : public kbve::viz::Canvas {
public:
    VstguiCanvas(VSTGUI::CDrawContext& context, CanvasResources& resources, VSTGUI::CPoint origin);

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
    void image(float x, float y, float w, float h, const kbve::viz::Image& image) override;

private:
    VSTGUI::CPoint at(float x, float y) const { return {origin_.x + x, origin_.y + y}; }
    void stroke(kbve::viz::Color color, float width, bool dashed);

    VSTGUI::CDrawContext& context_;
    CanvasResources& resources_;
    VSTGUI::CPoint origin_;
    VSTGUI::CRect clipAtStart_;
};

}  // namespace kbve::vst3
