#pragma once
#include <chrono>
#include <cstdint>

#include "Bench.h"
#include "VstguiCanvas.h"
#include "kbve/viz/Events.h"
#include "kbve/viz/Raster.h"
#include "public.sdk/source/vst/vstguieditor.h"
#include "vstgui/lib/cview.h"
#include "vstgui/lib/cvstguitimer.h"

namespace kbve::vst3 {

class Controller;

/// La vue du plugin : une seule vue VSTGUI qui dessine les vues de kbve/viz sur la surface VstguiCanvas et transmet
/// aux commandes (kbve/viz/Controls.h) la souris, la molette et le clavier. Une minuterie (30 images par seconde) lit
/// le modèle du contrôleur et ses mesures et avance les mouvements ; rien n'est redessiné au repos.
///
/// Jalon 4 : le boîtier en matière du kit (lot 2) ; dessus, le banc des commandes (lot 3, Bench.h), en attendant la
/// mise en page de l'interface (lot 4).
class EngineView final : public VSTGUI::CView {
public:
    EngineView(const VSTGUI::CRect& size, Controller& controller);
    ~EngineView() override;

    void draw(VSTGUI::CDrawContext* context) override;

    void onMouseDownEvent(VSTGUI::MouseDownEvent& event) override;
    void onMouseMoveEvent(VSTGUI::MouseMoveEvent& event) override;
    void onMouseUpEvent(VSTGUI::MouseUpEvent& event) override;
    void onMouseCancelEvent(VSTGUI::MouseCancelEvent& event) override;
    void onMouseExitEvent(VSTGUI::MouseExitEvent& event) override;
    void onMouseWheelEvent(VSTGUI::MouseWheelEvent& event) override;
    void onKeyboardEvent(VSTGUI::KeyboardEvent& event) override;
    void looseFocus() override;

    Bench& bench() { return bench_; }

private:
    void tick();
    kbve::viz::PointerEvent pointerEvent(const VSTGUI::MouseDownUpMoveEvent& event, kbve::viz::PointerAction action) const;
    /// Après un événement : le curseur demandé par la commande survolée, et un dessin si quelque chose a changé.
    void afterEvent();

    Controller& controller_;
    Bench bench_;
    CanvasResources resources_;
    kbve::viz::Image frame_;  ///< le boîtier, à la taille et à la densité du dernier dessin
    VSTGUI::SharedPointer<VSTGUI::CVSTGUITimer> timer_;
    std::uint64_t drawnRevision_ = ~std::uint64_t{0};
    double sampleRate_ = 0.0;
    int ticks_ = 0;
    kbve::viz::Cursor cursor_ = kbve::viz::Cursor::Default;
    std::chrono::steady_clock::time_point last_ = std::chrono::steady_clock::now();
};

/// La fenêtre du plugin, que l'hôte ouvre et dimensionne : elle porte EngineView, à sa taille.
class Editor final : public Steinberg::Vst::VSTGUIEditor {
public:
    static constexpr int kWidth = 760, kHeight = 440;     ///< taille à l'ouverture
    static constexpr int kMinWidth = 640, kMinHeight = 400;  ///< largeur la plus étroite de la maquette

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
