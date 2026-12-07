#pragma once
#include <chrono>
#include <cstdint>

#include "VstguiCanvas.h"
#include "kbve/viz/PresetView.h"
#include "kbve/viz/Raster.h"
#include "public.sdk/source/vst/vstguieditor.h"
#include "vstgui/lib/cview.h"
#include "vstgui/lib/cvstguitimer.h"

namespace kbve::vst3 {

class Controller;

/// La vue du plugin : une seule vue VSTGUI qui dessine les vues de kbve/viz sur la surface VstguiCanvas. Une
/// minuterie (30 images par seconde) lit le modèle du contrôleur et ses mesures ; rien n'est redessiné au repos.
///
/// Jalon 4 : le boîtier en matière du kit (lot 2) ; dessus, la vue Preset (lot 1 : identité du preset, ce qu'on
/// entend, modules actifs, réglages rapides, niveaux d'entrée et de sortie en direct).
class EngineView final : public VSTGUI::CView {
public:
    EngineView(const VSTGUI::CRect& size, Controller& controller);
    ~EngineView() override;

    void draw(VSTGUI::CDrawContext* context) override;

private:
    void tick();

    Controller& controller_;
    kbve::viz::PresetView preset_;
    CanvasResources resources_;
    kbve::viz::Image frame_;  ///< le boîtier, à la taille et à la densité du dernier dessin
    VSTGUI::SharedPointer<VSTGUI::CVSTGUITimer> timer_;
    std::uint64_t drawnRevision_ = ~std::uint64_t{0};
    double sampleRate_ = 0.0;
    int channels_ = 0;
    std::chrono::steady_clock::time_point last_ = std::chrono::steady_clock::now();
};

/// La fenêtre du plugin, que l'hôte ouvre et dimensionne : elle porte EngineView, à sa taille.
class Editor final : public Steinberg::Vst::VSTGUIEditor {
public:
    static constexpr int kWidth = 760, kHeight = 440;     ///< taille à l'ouverture
    static constexpr int kMinWidth = 520, kMinHeight = 300;

    explicit Editor(Controller& controller);

    bool PLUGIN_API open(void* parent, const VSTGUI::PlatformType& platformType) override;
    void PLUGIN_API close() override;
    Steinberg::tresult PLUGIN_API canResize() override { return Steinberg::kResultTrue; }
    Steinberg::tresult PLUGIN_API checkSizeConstraint(Steinberg::ViewRect* wanted) override;
    Steinberg::tresult PLUGIN_API onSize(Steinberg::ViewRect* newSize) override;

private:
    Controller& controller_;
    EngineView* view_ = nullptr;  ///< tenue par le cadre VSTGUI
};

}  // namespace kbve::vst3
