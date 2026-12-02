// Image de la fenêtre du plugin, sans hôte ni fenêtre : la vue est dessinée hors écran par VSTGUI (Direct2D), avec
// les polices du paquet, puis écrite en PNG. Sert à regarder le rendu et, dans ctest, à vérifier qu'il se dessine.
// Usage : kbve_vst3_snapshot "<paquet .vst3>" "<image.png>" [largeur hauteur échelle preset]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "Controller.h"
#include "Editor.h"
#include "Ids.h"
#include "Programs.h"
#include "kbve/Telemetry.h"
#include "vstgui/lib/cbitmap.h"
#include "vstgui/lib/coffscreencontext.h"
#include "vstgui/lib/platform/platformfactory.h"
#include "vstgui/lib/platform/win32/win32factory.h"
#include "vstgui/lib/vstguiinit.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>

using namespace VSTGUI;

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "Usage : kbve_vst3_snapshot <paquet .vst3> <image.png> [largeur hauteur échelle preset]\n");
        return 2;
    }
    const int width = argc > 4 ? std::atoi(argv[3]) : kbve::vst3::Editor::kWidth;
    const int height = argc > 4 ? std::atoi(argv[4]) : kbve::vst3::Editor::kHeight;
    const double scale = argc > 5 ? std::atof(argv[5]) : 2.0;
    const char* preset = argc > 6 ? argv[6] : "klubbot_original";

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);  // comme chez un hôte : les images de Windows (WIC) en ont besoin
    VSTGUI::init(GetModuleHandleW(nullptr));
    // Les polices du paquet, comme dans le plugin (Resources\Fonts).
    getPlatformFactory().asWin32Factory()->setResourceBasePath(std::string(argv[1]) + "\\Contents\\Resources\\");
    int status = 1;
    {
        Steinberg::IPtr<kbve::vst3::Controller> controller = Steinberg::owned(new kbve::vst3::Controller);
        controller->initialize(nullptr);
        const int index = kbve::vst3::presetIndexOf(preset);
        if (index > 0) controller->setParamNormalized(kbve::vst3::kProgramId, kbve::vst3::presetNormalized(index));
        // Une voix qui passe : niveaux d'entrée et de sortie, comme les enverrait le traitement.
        kbve::vst3::MeasureReceiver& measures = controller->measures();
        measures.sampleRate.store(44100.0);
        for (int k = 0; k < 40; ++k) {
            kbve::LevelFrame f;
            f.frames = 512;
            f.samples = 1024;
            f.inputPeak = 0.35f;
            f.outputPeak = 0.6f;
            f.inputSquares = 0.02f * 1024.0f;
            f.outputSquares = 0.05f * 1024.0f;
            measures.levels.push(f);
        }
        auto* view = new kbve::vst3::EngineView(CRect(0, 0, width, height), *controller);
        auto context = COffscreenContext::create(CPoint(width, height), scale);
        if (context) {
            context->beginDraw();
            view->draw(context);
            context->endDraw();
            if (CBitmap* bitmap = context->getBitmap()) {
                const auto png = getPlatformFactory().createBitmapMemoryPNGRepresentation(bitmap->getPlatformBitmap());
                if (FILE* out = std::fopen(argv[2], "wb")) {
                    status = std::fwrite(png.data(), 1, png.size(), out) == png.size() && !png.empty() ? 0 : 1;
                    std::fclose(out);
                }
            }
        }
        view->forget();
        controller->terminate();
    }
    VSTGUI::exit();
    CoUninitialize();
    if (status == 0) std::printf("Image écrite : %s\n", argv[2]);
    else std::fprintf(stderr, "Image non écrite.\n");
    return status;
}
