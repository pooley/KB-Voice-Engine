// Images du plugin, sans hôte ni fenêtre : dessinées hors écran par VSTGUI (Direct2D), avec les polices du paquet,
// puis écrites en PNG. Servent à regarder le rendu et, dans ctest, à vérifier qu'il se dessine.
// Usage :
//   kbve_vst3_snapshot "<paquet .vst3>" "<image.png>" [largeur hauteur échelle preset]   la fenêtre du plugin
//   kbve_vst3_snapshot "<paquet .vst3>" "<image.png>" planche [échelle] [sans-grain]      la planche des matières
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "Controller.h"
#include "Editor.h"
#include "Ids.h"
#include "Programs.h"
#include "VstguiCanvas.h"
#include "kbve/Telemetry.h"
#include "kbve/viz/Materials.h"
#include "kbve/viz/Raster.h"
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

namespace {

namespace m = kbve::viz::material;

/// Écrit en PNG ce que `paint` dessine sur un contexte hors écran de `width` × `height` pixels logiques.
template <typename Paint>
bool writePng(const char* path, int width, int height, double scale, Paint&& paint) {
    auto context = COffscreenContext::create(CPoint(width, height), scale);
    if (!context) return false;
    context->beginDraw();
    paint(*context);
    context->endDraw();
    CBitmap* bitmap = context->getBitmap();
    if (bitmap == nullptr) return false;
    const auto png = getPlatformFactory().createBitmapMemoryPNGRepresentation(bitmap->getPlatformBitmap());
    if (png.empty()) return false;
    FILE* out = std::fopen(path, "wb");
    if (out == nullptr) return false;
    const bool written = std::fwrite(png.data(), 1, png.size(), out) == png.size();
    std::fclose(out);
    return written;
}

/// La fenêtre du plugin, avec un preset et une voix qui passe (niveaux d'entrée et de sortie).
bool windowSnapshot(const char* path, int width, int height, double scale, const char* preset) {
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
    const bool written = writePng(path, width, height, scale, [view](CDrawContext& context) { view->draw(&context); });
    view->forget();
    controller->terminate();
    return written;
}

/// Planche des matières (760 × 540) : les pièces du kit à la taille de la maquette, sur le boîtier (touches,
/// afficheur, sélecteur, modules de la chaîne et leurs voyants, vu-mètre), puis dans le panneau du module en thème
/// sombre (à gauche) et clair (à droite) : carte, écran et petite forme sur leurs socles, interrupteur, bouton
/// marche, touches, sélecteur. La même planche, faite avec la feuille de styles de la maquette et rendue par un
/// navigateur, sert de référence.
constexpr int kBoardWidth = 760, kBoardHeight = 540;

std::vector<kbve::viz::Box> boardBoxes() {
    const m::Tokens dark = m::Tokens::dark(), light = m::Tokens::light();
    std::vector<kbve::viz::Box> boxes;
    boxes.push_back(m::frame(kBoardWidth, kBoardHeight));
    boxes.push_back(m::key(16, 16, 34, 32, dark, m::KeyFace::Normal, false));
    boxes.push_back(m::key(58, 16, 40, 32, dark, m::KeyFace::Latched, false));
    boxes.push_back(m::key(106, 17, 80, 30, dark, m::KeyFace::Primary, false));
    boxes.push_back(m::lcd(204, 11, 240, 42));
    boxes.push_back(m::groove(460, 16, 128, 32));
    boxes.push_back(m::segment(463, 19, 60, 26, dark));
    const struct {
        float x;
        m::TileState state;
        bool lit;
    } tiles[3] = {{16, m::TileState::Normal, true}, {100, m::TileState::Selected, true}, {184, m::TileState::Bypassed, false}};
    for (const auto& t : tiles) {
        const kbve::viz::Box tile = m::tile(t.x, 84, 68, 68, t.state);
        boxes.push_back(tile);
        boxes.push_back(m::led(tile.x + 55, tile.y + 13, 7, t.lit));  // voyant de 7 px au centre d'une zone de 22 px, au coin
    }
    boxes.push_back(m::plate(280, 96, 230, 44, dark, false));
    boxes.push_back(m::meterWell(283, 99, 224, 38));
    for (int k = 0; k < 2; ++k) {
        const m::Tokens& t = k == 0 ? dark : light;
        const float x = k == 0 ? 16.0f : 388.0f, y = 180.0f;
        boxes.push_back(m::modulePanel(x, y, 356, 340, t));
        boxes.push_back(m::card(x + 14, y + 14, 150, 96, t));
        boxes.push_back(m::plate(x + 178, y + 14, 164, 120, t, true));
        boxes.push_back(m::screen(x + 184, y + 20, 152, 108, true));
        boxes.push_back(m::screenGlass(x + 184, y + 20, 152, 108));
        boxes.push_back(m::plate(x + 14, y + 124, 150, 96, t, false));
        boxes.push_back(m::screen(x + 18, y + 128, 142, 88, false));
        // Interrupteur (hauteur 24) : corps, rail, poignée.
        const float h = 24.0f, su = h / 66.0f, sx = x + 30, sy = y + 250;
        boxes.push_back(m::relief(sx, sy, 2.24f * h, h, 0.5f * h, t, su));
        boxes.push_back(m::controlWell(sx + 0.15f * h, sy + 0.15f * h, 2.24f * h - 0.3f * h, 0.7f * h, 0.35f * h, su));
        boxes.push_back(m::cap(sx + 0.076f * h, sy + 0.076f * h, 0.848f * h, t, su));
        // Bouton marche (diamètre 43) : corps, anneau, face.
        const float p = 43.0f, pu = p / 112.0f, px = x + 110, py = y + 240;
        boxes.push_back(m::relief(px, py, p, p, 0.5f * p, t, pu));
        boxes.push_back(m::controlWell(px + 0.1f * p, py + 0.1f * p, 0.8f * p, 0.8f * p, 0.4f * p, pu));
        boxes.push_back(m::cap(px + 0.2f * p, py + 0.2f * p, 0.6f * p, t, pu));
        boxes.push_back(m::key(x + 180, y + 250, 80, 30, t, m::KeyFace::Normal, false));
        boxes.push_back(m::key(x + 270, y + 250, 72, 30, t, m::KeyFace::Primary, false));
        boxes.push_back(m::groove(x + 180, y + 296, 128, 32));
        boxes.push_back(m::segment(x + 183, y + 299, 60, 26, t));
    }
    return boxes;
}

/// La planche, calculée à la densité de l'écran et posée par la surface du plugin (copie VSTGUI de l'image).
bool boardSnapshot(const char* path, double scale, bool grain) {
    kbve::viz::Image image(static_cast<int>(std::lround(kBoardWidth * scale)), static_cast<int>(std::lround(kBoardHeight * scale)));
    kbve::viz::Painter painter(image, static_cast<float>(scale), grain ? &m::grain() : nullptr);
    for (const kbve::viz::Box& box : boardBoxes()) painter.box(box);
    kbve::vst3::CanvasResources resources;
    return writePng(path, kBoardWidth, kBoardHeight, scale, [&](CDrawContext& context) {
        kbve::vst3::VstguiCanvas canvas(context, resources, CPoint(0, 0));
        canvas.image(0.0f, 0.0f, static_cast<float>(kBoardWidth), static_cast<float>(kBoardHeight), image);
    });
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr,
                     "Usage : kbve_vst3_snapshot <paquet .vst3> <image.png> [largeur hauteur échelle preset]\n"
                     "        kbve_vst3_snapshot <paquet .vst3> <image.png> planche [échelle] [sans-grain]\n");
        return 2;
    }
    const bool board = argc > 3 && std::strcmp(argv[3], "planche") == 0;

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);  // comme chez un hôte : les images de Windows (WIC) en ont besoin
    VSTGUI::init(GetModuleHandleW(nullptr));
    // Les polices du paquet, comme dans le plugin (Resources\Fonts).
    getPlatformFactory().asWin32Factory()->setResourceBasePath(std::string(argv[1]) + "\\Contents\\Resources\\");
    bool written;
    if (board) {
        const double scale = argc > 4 ? std::atof(argv[4]) : 2.0;
        const bool grain = !(argc > 5 && std::strcmp(argv[5], "sans-grain") == 0);
        written = boardSnapshot(argv[2], scale, grain);
    } else {
        const int width = argc > 4 ? std::atoi(argv[3]) : kbve::vst3::Editor::kWidth;
        const int height = argc > 4 ? std::atoi(argv[4]) : kbve::vst3::Editor::kHeight;
        const double scale = argc > 5 ? std::atof(argv[5]) : 2.0;
        written = windowSnapshot(argv[2], width, height, scale, argc > 6 ? argv[6] : "klubbot_original");
    }
    VSTGUI::exit();
    CoUninitialize();
    if (written) std::printf("Image écrite : %s\n", argv[2]);
    else std::fprintf(stderr, "Image non écrite.\n");
    return written ? 0 : 1;
}
