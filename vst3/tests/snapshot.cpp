// Images du plugin, sans hôte ni fenêtre : dessinées hors écran par VSTGUI (Direct2D), avec les polices du paquet,
// puis écrites en PNG. Servent à regarder le rendu et, dans ctest, à vérifier qu'il se dessine.
// Usage :
//   kbve_vst3_snapshot "<paquet .vst3>" "<image.png>" [largeur hauteur échelle preset [options]]   la fenêtre du plugin
//     options : module=<identifiant> (module ouvert), avance (mode avancé), sombre (thème du panneau),
//               <réglage>=<valeur> (une retouche, dans l'unité du réglage : ringmod.mix=40), muet (sans voix : l'écran
//               du modulateur en anneau attend la voix ; sinon il montre la voix de démonstration de la maquette),
//               voix=<fichier.wav> (une vraie voix : son début, canaux mélangés, à sa fréquence d'échantillonnage),
//               ralenti=<secondes> (l'écran a défilé autant de secondes) ; la bibliothèque : dossier=<dossier> (ses
//               presets personnels), bibliotheque (tiroir ouvert), onglet=usine|perso, perso=<nom> (preset personnel
//               chargé), nommer (Enregistrer depuis un preset d'usine), dupliquer, renommer, armer (Supprimer appuyé une
//               fois), toast=<texte> (message bref) ; geste=<réglage>=<valeur> (une retouche faite dans la fenêtre :
//               elle s'annule), parametres (la fiche des paramètres ouverte), b (l'emplacement B affiché), copie (« A → B »
//               vient d'être appuyé), dans l'ordre donné ; anglais (les textes en anglais, quelle que soit la langue
//               du système). Les préférences de l'ordinateur ne sont ni lues ni écrites : thème clair et bulles au
//               survol, sauf sombre.
//   kbve_vst3_snapshot "<paquet .vst3>" "<image.png>" planche [échelle] [sans-grain]      la planche des matières
//   kbve_vst3_snapshot "<paquet .vst3>" "<image.png>" commandes [échelle] [sans-grain]    la planche des commandes
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Controller.h"
#include "Editor.h"
#include "Ids.h"
#include "Library.h"
#include "Programs.h"
#include "Texts.h"
#include "VstguiCanvas.h"
#include "WavFile.h"
#include "kbve/ParameterValues.h"
#include "kbve/Telemetry.h"
#include "kbve/viz/Controls.h"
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
#include <shellapi.h>

using namespace VSTGUI;

namespace {

namespace m = kbve::viz::material;

/// La voix de démonstration de la maquette (fondamentale qui glisse autour de 150 Hz, huit harmoniques, syllabes à
/// 4,2 par seconde), à l'instant `t` (secondes).
float demoVoice(double t) {
    constexpr double tau = 6.283185307179586;
    const double phase = 150.0 * t - (45.0 / (tau * 0.23)) * std::cos(tau * 0.23 * t) - (18.0 / (tau * 1.3)) * std::cos(tau * 1.3 * t);
    constexpr double harmonics[] = {1.0, 0.55, 0.42, 0.5, 0.33, 0.16, 0.12, 0.07};
    constexpr double offsets[] = {0.0, 0.3, 0.55, 0.15, 0.7, 0.4, 0.85, 0.2};
    const double syllable = 0.5 - 0.5 * std::cos(tau * 4.2 * t);
    const double envelope = 0.3 + 0.7 * std::pow(syllable, 0.6);
    double sum = 0.0;
    for (int k = 0; k < 8; ++k) sum += harmonics[k] * std::sin(tau * ((k + 1) * phase + offsets[k]));
    return static_cast<float>(0.2 * envelope * sum);
}

/// Les arguments en UTF-8 : ceux de main sont dans la page de code de Windows, où « é » arrive abîmé.
std::vector<std::string> utf8Arguments() {
    std::vector<std::string> out;
    int count = 0;
    LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (wide == nullptr) return out;
    for (int i = 0; i < count; ++i) {
        const int size = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, nullptr, 0, nullptr, nullptr);
        std::string text(static_cast<std::size_t>(std::max(0, size - 1)), '\0');
        if (size > 1) WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, text.data(), size, nullptr, nullptr);
        out.push_back(std::move(text));
    }
    LocalFree(wide);
    return out;
}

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

/// La fenêtre du plugin, avec un preset et une voix qui passe (niveaux d'entrée et de sortie, charge).
bool windowSnapshot(const char* path, int width, int height, double scale, const char* preset, const std::vector<std::string>& options) {
    Steinberg::IPtr<kbve::vst3::Controller> controller = Steinberg::owned(new kbve::vst3::Controller);
    controller->initialize(nullptr);
    const int index = kbve::vst3::presetIndexOf(preset);
    if (index > 0) controller->setParamNormalized(kbve::vst3::kProgramId, kbve::vst3::presetNormalized(index));
    kbve::vst3::SharedPreferences::instance().setFile({});  // les préférences par défaut, rien d'écrit
    bool dark = false, voice = true;
    double slowSeconds = 0.0;
    std::string voiceFile;
    std::vector<std::string> library;  // gestes de la bibliothèque, faits la fenêtre ouverte
    std::vector<std::string> gestures;  // fiche des paramètres et A/B, faits après
    for (const std::string& option : options) {
        const std::size_t equal = option.find('=');
        if (option == "parametres" || option == "b" || option == "copie" || option.rfind("geste=", 0) == 0) {
            gestures.push_back(option);
        } else if (option == "bibliotheque" || option == "nommer" || option == "dupliquer" || option == "renommer" || option == "armer" ||
            option.rfind("onglet=", 0) == 0 || option.rfind("perso=", 0) == 0 || option.rfind("toast=", 0) == 0) {
            library.push_back(option);
        } else if (option.rfind("dossier=", 0) == 0) {
            controller->setPresetsFolder(std::filesystem::u8path(option.substr(8)));
        } else if (option == "avance") {
            controller->window.advanced = true;
        } else if (option == "sombre") {
            dark = true;
        } else if (option == "anglais") {
            // déjà appliquée par main, avant le premier texte lu
        } else if (option == "muet") {
            voice = false;
        } else if (option.rfind("voix=", 0) == 0) {
            voiceFile = option.substr(5);
        } else if (option.rfind("ralenti=", 0) == 0) {
            slowSeconds = std::atof(option.c_str() + 8);
        } else if (option.rfind("module=", 0) == 0) {
            for (int k = 0; k < kbve::kModuleCount; ++k)
                if (option.substr(7) == kbve::kModules[k].id) controller->window.module = k;
        } else if (equal != std::string::npos) {
            const kbve::Parameter* p = kbve::findParameter(option.substr(0, equal).c_str());
            if (p == nullptr) {
                std::fprintf(stderr, "Réglage inconnu : %s\n", option.c_str());
                continue;
            }
            if (kbve::isAutomatable(*p))
                controller->setParamNormalized(p->number, kbve::toNormalized(*p, std::atof(option.c_str() + equal + 1)));
            else
                controller->setAllowedNotes(std::atoi(option.c_str() + equal + 1));
        }
    }
    // Une voix qui passe : niveaux d'entrée et de sortie, comme les enverrait le traitement.
    kbve::vst3::MeasureReceiver& measures = controller->measures();
    // La voix d'entrée, pour la bande en direct et la chaîne d'ombre des écrans : celle d'un fichier (6 s au plus, une
    // traversée de la bande), ou 1,4 s de la voix de démonstration de la maquette.
    std::vector<float> samples;
    double rate = 44100.0;
    if (voice && !voiceFile.empty()) {
        kbve::cli::AudioFile file;
        std::string error;
        if (!kbve::cli::readWav(voiceFile, file, error) || file.frames() == 0) {
            std::fprintf(stderr, "Voix illisible : %s\n", error.c_str());
            return false;
        }
        rate = file.sampleRate;
        samples.assign(std::min<std::size_t>(file.frames(), static_cast<std::size_t>(kbve::viz::LiveBand::kSweepSeconds * rate)), 0.0f);
        for (const auto& channel : file.channels)
            for (std::size_t i = 0; i < samples.size(); ++i) samples[i] += channel[i] / static_cast<float>(file.channels.size());
    } else if (voice) {
        samples.resize(static_cast<std::size_t>(1.4 * rate));
        for (std::size_t i = 0; i < samples.size(); ++i) samples[i] = demoVoice(static_cast<double>(i) / rate);
    }
    measures.sampleRate.store(rate);
    for (int k = 0; k < 40; ++k) {
        kbve::LevelFrame f;
        f.frames = 512;
        f.samples = 1024;
        f.inputPeak = 0.35f;
        f.outputPeak = 0.6f;
        f.inputSquares = 0.02f * 1024.0f;
        f.outputSquares = 0.05f * 1024.0f;
        // Par canal (ce que lisent les vu-mètres) : la droite un peu plus basse que la gauche.
        f.inputSidePeak = {0.35f, 0.3f};
        f.inputSideSquares = {0.022f * 512.0f, 0.018f * 512.0f};
        f.outputSidePeak = {0.6f, 0.55f};
        f.outputSideSquares = {0.055f * 512.0f, 0.045f * 512.0f};
        measures.levels.push(f);
        measures.load.push({0.0004f, 512});  // 3,4 % d'un bloc de 11,6 ms
    }
    auto* view = new kbve::vst3::EngineView(CRect(0, 0, width, height), *controller);
    // La voix, par paquets comme le tic de la vue les reçoit (la file du traitement n'en tiendrait pas 6 s).
    for (std::size_t at = 0; at < samples.size(); at += 1024)
        view->window().pushVoice(samples.data() + at, std::min<std::size_t>(1024, samples.size() - at));
    if (dark) view->window().setPreferences({kbve::DisplayPreferences::Theme::Dark, true});
    if (!library.empty()) {
        kbve::vst3::PluginWindow& w = view->window();
        const auto refresh = [&] { w.sync(controller->model(), controller->reference()); };
        // Le preset personnel d'abord, le tiroir ouvert sans glisser, puis les gestes dans l'ordre.
        for (const std::string& option : library)
            if (option.rfind("perso=", 0) == 0 && !w.loadUserPreset(option.substr(6))) std::fprintf(stderr, "Preset personnel absent : %s\n", option.c_str() + 6);
        refresh();
        w.openLibrary(true, true);
        bool toasted = false;
        for (const std::string& option : library) {
            if (option == "nommer") w.quickSave();
            else if (option == "dupliquer") w.pressDuplicate();
            else if (option == "renommer") w.pressRename();
            else if (option == "armer") w.pressDelete();
            else if (option == "onglet=usine" || option == "onglet=perso") w.showTab(option == "onglet=perso" ? 1 : 0);
            else if (option.rfind("toast=", 0) == 0) {
                w.toast(option.substr(6));
                toasted = true;
            }
            refresh();
        }
        if (toasted) w.animate(0.3);  // le message a fini d'apparaître
    }
    for (const std::string& option : gestures) {
        kbve::vst3::PluginWindow& w = view->window();
        if (option == "parametres") w.openSettings(true);
        else if (option == "b") w.showSlot(1);
        else if (option == "copie") w.copyToOtherSlot();
        else {
            const std::string change = option.substr(6);
            const std::size_t at = change.find('=');
            const kbve::Parameter* p = at == std::string::npos ? nullptr : kbve::findParameter(change.substr(0, at).c_str());
            if (p == nullptr || !kbve::isAutomatable(*p)) std::fprintf(stderr, "Geste inconnu : %s\n", option.c_str());
            else w.edit(p->number, kbve::toNormalized(*p, std::atof(change.c_str() + at + 1)));
        }
        w.sync(controller->model(), controller->reference());
    }
    view->window().settle();  // les calculs de la chaîne d'ombre, finis avant l'image
    for (double t = 0.0; t < slowSeconds - 1e-9; t += 1.0 / 30.0) view->window().animate(std::min(1.0 / 30.0, slowSeconds - t));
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
        boxes.push_back(m::card(x + 14, y + 14, 150, 96, t, y, 340));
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

/// Planche des commandes (988 × 1392), celle de la page du design system de la maquette : sur le panneau clair puis
/// sombre, les potards L, M et S dans six états (normal, survol, tenu avec le focus clavier, retouché depuis 70 Hz,
/// sans effet, bipolaire), puis interrupteurs (coupé, actif, retouché, indisponible, petit), boutons marche (actif,
/// coupé), sélecteur et notes permises (Ré retouchée) ; dessous, sur le boîtier, vu-mètres (sortie écrêtée) et curseurs
/// rapides. Les éléments de la maquette posés aux mêmes coordonnées, rendus par Chrome, servent de référence.
namespace commandes {

namespace v = kbve::viz;

constexpr int kWidth = 988, kHeight = 1392;
constexpr float kPanelX = 16.0f, kPanelW = 956.0f, kPanelH = 628.0f, kCellW = 140.0f, kRowLab = 84.0f;
constexpr float kRowTop[3] = {40.0f, 224.0f, 380.0f};  ///< haut de chaque rangée de potards, depuis le haut du panneau
constexpr float kKitY = 520.0f, kNotesY = 572.0f, kBandY = 1304.0f;
const char* const kHeads[6] = {"Normal", "Survol", "Tenu, focus clavier", "Retouch\xC3\xA9", "Sans effet", "Bipolaire"};

float panelY(int k) { return 16.0f + static_cast<float>(k) * (kPanelH + 16.0f); }
float columnCenter(int c) { return kPanelX + 16.0f + kRowLab + static_cast<float>(c) * kCellW + 0.5f * kCellW; }

struct Board {
    v::Surface surface;
    std::vector<std::unique_ptr<v::Control>> controls;
    std::vector<v::Selector*> selectors;

    template <typename T, typename... Args>
    T& make(bool light, Args&&... args) {
        controls.push_back(std::make_unique<T>(std::forward<Args>(args)...));
        T& c = static_cast<T&>(*controls.back());
        c.setLight(light);
        surface.add(c);
        return c;
    }
};

void build(Board& b) {
    const kbve::Parameter& carrier = *kbve::findParameter("ringmod.frequency");
    const kbve::Parameter& rectify = *kbve::findParameter("ringmod.rectify");
    const auto fr = kbve::Language::French;
    const std::string why = kbve::vst3::Texts::instance().get("ringmod.frequency.Why", "");
    for (int k = 0; k < 2; ++k) {
        const bool light = k == 0;
        const float py = panelY(k);
        for (int r = 0; r < 3; ++r) {
            const v::Knob::Size size = r == 0 ? v::Knob::Size::L : r == 1 ? v::Knob::Size::M : v::Knob::Size::S;
            for (int c = 0; c < 6; ++c) {
                v::Knob& knob = b.make<v::Knob>(light, size);
                const bool bipolar = c == 5;
                const kbve::Parameter& p = bipolar ? rectify : carrier;
                const double value = bipolar ? -0.4 : 240.0;
                knob.setLabel(bipolar ? "Redressement" : "Porteuse");
                knob.setBipolar(bipolar);
                knob.setValue(kbve::toNormalized(p, value));
                knob.setPreset(kbve::toNormalized(p, c == 3 ? 70.0 : value));
                knob.setValueText(kbve::formatValue(p, value, fr));
                knob.forced.hover = c == 1;
                knob.forced.active = knob.forced.focus = c == 2;
                knob.setModified(c == 3);
                knob.setDisabled(c == 4, why);
                const float w = v::Knob::columnWidth(size);
                knob.frame = {columnCenter(c) - 0.5f * w, py + kRowTop[r], w, v::Knob::columnHeight(size)};
            }
        }
        // Rangée du kit, centrée sur y + 12 (milieu d'un interrupteur).
        const float x0 = kPanelX + 24.0f, y = py + kKitY, mid = y + 12.0f;
        const auto place = [](v::Switch& s, float x, float centerY) { s.frame = {x, centerY - 0.5f * s.height(), s.width(), s.height()}; };
        v::Switch& off = b.make<v::Switch>(light);
        off.setOn(false);
        place(off, x0, mid);
        v::Switch& on = b.make<v::Switch>(light);
        on.setOn(true);
        place(on, x0 + 76.0f, mid);
        v::Switch& changed = b.make<v::Switch>(light);
        changed.setOn(true);
        changed.setOrigin(true, false);
        place(changed, x0 + 152.0f, mid);
        v::Switch& unavailable = b.make<v::Switch>(light);
        unavailable.setOn(false);
        unavailable.setDisabled(true);
        place(unavailable, x0 + 228.0f, mid);
        v::Switch& little = b.make<v::Switch>(light, 20.0f);  // (« small » est une macro des en-têtes de Windows)
        little.setOn(true);
        place(little, x0 + 304.0f, mid);
        for (int i = 0; i < 2; ++i) {
            v::PowerButton& power = b.make<v::PowerButton>(light);
            power.setOn(i == 0);
            power.frame = {x0 + 376.0f + 60.0f * static_cast<float>(i), mid - 21.5f, power.diameter(), power.diameter()};
        }
        v::Selector& selector = b.make<v::Selector>(light, std::vector<std::string>{"Fixe", "Suit la voix"});
        selector.setSelected(0);
        selector.frame = {x0 + 500.0f, mid - 16.0f, 0.0f, v::Selector::kHeight};  // largeur posée au dessin (textes)
        b.selectors.push_back(&selector);
        // Notes permises : la gamme de do, Ré retouchée (permise par le preset, plus maintenant).
        v::NotePicker& notes = b.make<v::NotePicker>(
            light, std::array<std::string, 12>{"Do", "Do#", "R\xC3\xA9", "R\xC3\xA9#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si"});
        const int major = (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11);
        notes.setPresetMask(major);
        notes.setMask(major & ~(1 << 2));
        notes.frame = {x0, py + kNotesY, 420.0f, v::NotePicker::kHeight};
    }
    // Sur le boîtier : vu-mètres (la sortie a écrêté : voyant allumé, cellules revenues), curseurs rapides.
    v::Meter& in = b.make<v::Meter>(false, "IN", false);
    in.frame = {16.0f, kBandY, 260.0f, v::Meter::kHeight};
    in.setLevels(-18.0, -9.0, -22.0, -12.0);
    v::Meter& out = b.make<v::Meter>(false, "OUT", true);
    out.frame = {static_cast<float>(kWidth) - 16.0f - 260.0f, kBandY, 260.0f, v::Meter::kHeight};
    out.setLevels(-8.0, -0.1, -10.0, -3.0);
    out.setLevels(-8.0, -2.0, -10.0, -3.0);
    out.animate(1.4, false);
    out.animate(0.1, false);
    const struct {
        double min, max, step, from, neutral, value;
    } quick[3] = {{0.0, 100.0, 1.0, 0.0, 100.0, 75.0}, {-12.0, 12.0, 0.5, 0.0, 0.0, 3.5}, {-24.0, 12.0, 0.5, 0.0, 0.0, -6.0}};
    for (int i = 0; i < 3; ++i) {
        v::Slider& s = b.make<v::Slider>(false, quick[i].min, quick[i].max, quick[i].step, quick[i].from, quick[i].neutral);
        s.setValue(quick[i].value);
        s.frame = {304.0f + 134.0f * static_cast<float>(i), kBandY + 23.4f, 112.0f, 30.0f};
    }
}

bool snapshot(const char* path, double scale, bool grain) {
    namespace m = kbve::viz::material;
    Board board;
    build(board);
    v::Image image(static_cast<int>(std::lround(kWidth * scale)), static_cast<int>(std::lround(kHeight * scale)));
    v::Painter painter(image, static_cast<float>(scale), grain ? &m::grain() : nullptr);
    painter.box(m::frame(static_cast<float>(kWidth), static_cast<float>(kHeight)));
    for (int k = 0; k < 2; ++k) painter.box(m::modulePanel(kPanelX, panelY(k), kPanelW, kPanelH, k == 0 ? m::Tokens::light() : m::Tokens::dark()));
    kbve::vst3::CanvasResources resources;
    return writePng(path, kWidth, kHeight, scale, [&](CDrawContext& context) {
        kbve::vst3::VstguiCanvas canvas(context, resources, CPoint(0, 0));
        canvas.image(0.0f, 0.0f, static_cast<float>(kWidth), static_cast<float>(kHeight), image);
        for (int k = 0; k < 2; ++k) {
            const m::Tokens t = k == 0 ? m::Tokens::light() : m::Tokens::dark();
            const auto ink = [](v::Rgba c) {
                return v::Color{static_cast<std::uint8_t>(std::lround(c.r * 255)), static_cast<std::uint8_t>(std::lround(c.g * 255)),
                                static_cast<std::uint8_t>(std::lround(c.b * 255)), static_cast<std::uint8_t>(std::lround(c.a * 255))};
            };
            const float py = panelY(k);
            for (int c = 0; c < 6; ++c) canvas.text(columnCenter(c), py + 22.0f, kHeads[c], ink(t.text3), v::Align::Center, v::TextStyle::Label);
            const char* const rows[3] = {"L \xC2\xB7 112 px", "M \xC2\xB7 84 px", "S \xC2\xB7 60 px"};
            for (int r = 0; r < 3; ++r) {
                const float s = r == 0 ? 112.0f : r == 1 ? 84.0f : 60.0f;
                canvas.text(kPanelX + 16.0f, py + kRowTop[r] + 25.3f + 2.0f + 7.0f + 0.5f * s, rows[r], ink(t.text2), v::Align::Left,
                            v::TextStyle::Label);
            }
        }
        for (v::Selector* s : board.selectors) s->frame.w = s->preferredWidth(canvas);
        board.surface.draw(canvas, static_cast<float>(kWidth), static_cast<float>(kHeight), static_cast<float>(scale));
    });
}

}  // namespace commandes

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr,
                     "Usage : kbve_vst3_snapshot <paquet .vst3> <image.png> [largeur hauteur échelle preset [options]]\n"
                     "        options : module=<identifiant> avance sombre <réglage>=<valeur> muet voix=<fichier.wav> ralenti=<secondes>\n"
                     "                  dossier=<dossier> bibliotheque onglet=usine|perso perso=<nom> nommer dupliquer renommer armer\n"
                     "                  toast=<texte> geste=<réglage>=<valeur> parametres b copie anglais\n"
                     "        kbve_vst3_snapshot <paquet .vst3> <image.png> planche [échelle] [sans-grain]\n"
                     "        kbve_vst3_snapshot <paquet .vst3> <image.png> commandes [échelle] [sans-grain]\n");
        return 2;
    }
    const bool board = argc > 3 && std::strcmp(argv[3], "planche") == 0;
    const bool controls = argc > 3 && std::strcmp(argv[3], "commandes") == 0;
    // La langue, avant tout texte lu (elle ne se change plus ensuite).
    for (int i = 7; i < argc; ++i)
        if (std::strcmp(argv[i], "anglais") == 0) kbve::vst3::Texts::chooseLanguage(false);

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);  // comme chez un hôte : les images de Windows (WIC) en ont besoin
    VSTGUI::init(GetModuleHandleW(nullptr));
    // Les polices du paquet, par la fonction même du plugin, depuis le chemin de son binaire.
    kbve::vst3::useBundleFonts(std::string(argv[1]) + "\\Contents\\x86_64-win\\KB Voice Engine.vst3");
    bool written;
    if (board || controls) {
        const double scale = argc > 4 ? std::atof(argv[4]) : 2.0;
        const bool grain = !(argc > 5 && std::strcmp(argv[5], "sans-grain") == 0);
        written = board ? boardSnapshot(argv[2], scale, grain) : commandes::snapshot(argv[2], scale, grain);
    } else {
        const int width = argc > 4 ? std::atoi(argv[3]) : kbve::vst3::Editor::kWidth;
        const int height = argc > 4 ? std::atoi(argv[4]) : kbve::vst3::Editor::kHeight;
        const double scale = argc > 5 ? std::atof(argv[5]) : 2.0;
        const std::vector<std::string> utf8 = utf8Arguments();
        std::vector<std::string> options;
        for (int i = 7; i < argc; ++i) options.emplace_back(i < static_cast<int>(utf8.size()) ? utf8[static_cast<std::size_t>(i)] : argv[i]);
        written = windowSnapshot(argv[2], width, height, scale, argc > 6 ? argv[6] : "klubbot_original", options);
    }
    VSTGUI::exit();
    CoUninitialize();
    if (written) std::printf("Image écrite : %s\n", argv[2]);
    else std::fprintf(stderr, "Image non écrite.\n");
    return written ? 0 : 1;
}
