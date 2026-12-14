#include "Editor.h"

#include <algorithm>
#include <cmath>

#include "Controller.h"
#include "kbve/Presets.h"
#include "kbve/viz/Materials.h"
#include "vstgui/lib/cdrawcontext.h"
#include "vstgui/lib/cfileselector.h"
#include "vstgui/lib/cframe.h"
#include "vstgui/lib/events.h"
#include "vstgui/lib/platform/iplatformframe.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace kbve::vst3 {

using namespace VSTGUI;
namespace v = kbve::viz;

namespace {

v::Modifiers modifiersOf(const Modifiers& m) {
    v::Modifiers out;
    out.shift = m.has(ModifierKey::Shift);
    out.control = m.has(ModifierKey::Control);
    out.alt = m.has(ModifierKey::Alt);
    return out;
}

CCursorType cursorOf(v::Cursor c) {
    switch (c) {
        case v::Cursor::Pointer:
        case v::Cursor::Grab: return kCursorHand;  // pas de main qui saisit parmi les curseurs du système
        case v::Cursor::Text: return kCursorIBeam;
        case v::Cursor::Default:
        default: return kCursorDefault;
    }
}

/// Premier caractère (UTF-32) d'un texte UTF-8 ; 0 s'il est vide ou mal formé.
char32_t firstCharacter(const std::string& s) {
    if (s.empty()) return 0;
    const auto byte = [&s](std::size_t i) { return static_cast<unsigned char>(s[i]); };
    const unsigned char b = byte(0);
    int length = 0;
    char32_t c = 0;
    if (b < 0x80) return b;
    if ((b & 0xE0) == 0xC0) {
        length = 2;
        c = b & 0x1F;
    } else if ((b & 0xF0) == 0xE0) {
        length = 3;
        c = b & 0x0F;
    } else if ((b & 0xF8) == 0xF0) {
        length = 4;
        c = b & 0x07;
    } else {
        return 0;
    }
    if (s.size() < static_cast<std::size_t>(length)) return 0;
    for (int i = 1; i < length; ++i) {
        if ((byte(static_cast<std::size_t>(i)) & 0xC0) != 0x80) return 0;
        c = (c << 6) | (byte(static_cast<std::size_t>(i)) & 0x3F);
    }
    return c;
}

/// Mouvements réduits, réglage du système (Windows : « Effets d'animation » coupés) : les commandes ne bougent plus.
bool systemReducedMotion() {
#ifdef _WIN32
    BOOL animations = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0) == 0) return false;
    return animations == FALSE;
#else
    return false;
#endif
}

}  // namespace

EngineView::EngineView(const CRect& size, Controller& controller) : CView(size), controller_(controller), window_(controller) {
    setWantsFocus(true);
    // Boîtes de dialogue de fichiers du système, pour exporter et importer des presets .kbvoice. La réponse peut venir
    // après la fermeture de la fenêtre (macOS) : elle est alors oubliée.
    const auto dialog = [this](CNewFileSelector::Style style) {
        return [this, style](const std::string& title, const std::string& name, std::function<void(const std::string&)> done) {
            CFrame* frame = getFrame();
            CNewFileSelector* selector = frame != nullptr ? CNewFileSelector::create(frame, style) : nullptr;
            if (selector == nullptr) return;
            selector->setTitle(title.c_str());
            if (!name.empty()) selector->setDefaultSaveName(name.c_str());
            const CFileExtension extension("KB Voice Engine", "kbvoice");
            selector->addFileExtension(extension);
            if (style == CNewFileSelector::kSelectSaveFile) selector->setDefaultExtension(extension);
            std::weak_ptr<bool> alive = alive_;
            selector->run([done = std::move(done), alive](CNewFileSelector* s) {
                if (alive.expired()) return;
                const UTF8StringPtr chosen = s->getNumSelectedFiles() > 0 ? s->getSelectedFile(0) : nullptr;
                done(chosen != nullptr ? std::string(chosen) : std::string());
            });
            selector->forget();
        };
    };
    window_.chooseSaveFile = dialog(CNewFileSelector::kSelectSaveFile);
    window_.chooseOpenFile = dialog(CNewFileSelector::kSelectFile);
    timer_ = makeOwned<CVSTGUITimer>([this](CVSTGUITimer*) { tick(); }, 33, true);
    tick();
}

EngineView::~EngineView() {
    if (timer_) timer_->stop();
}

void EngineView::tick() {
    const PluginState& m = controller_.model();
    MeasureReceiver& measures = controller_.measures();

    // Mesures reçues du traitement : niveaux pour les vu-mètres, coût des blocs pour la charge, voix d'entrée pour la
    // chaîne d'ombre (l'écran du modulateur en anneau) ; les estimations de hauteur sont vidées.
    const double rate = measures.sampleRate.load(std::memory_order_relaxed);
    if (rate > 0.0 && rate != sampleRate_) {
        sampleRate_ = rate;
        window_.prepare(rate);
    }
    kbve::LevelFrame level;
    while (measures.levels.pop(level))
        if (sampleRate_ > 0.0) window_.push(level);
    float voice[1024];
    for (std::size_t n; (n = measures.voice.pop(voice, 1024)) > 0;)
        if (sampleRate_ > 0.0) window_.pushVoice(voice, n);
    kbve::PitchFrame pitch;  // la chaîne d'ombre mesure la hauteur de ses copies du moteur
    while (measures.pitch.pop(pitch)) {
    }
    kbve::LoadFrame load;
    while (measures.load.pop(load)) window_.pushLoad(load);

    // Les réglages en cours, comparés à ceux du preset chargé (retouches) : le preset personnel, sinon celui d'usine.
    window_.sync(m, controller_.reference());

    if (ticks_++ % 60 == 0) window_.surface().setReducedMotion(systemReducedMotion());  // relu toutes les 2 s
    const auto now = std::chrono::steady_clock::now();
    window_.animate(std::min(0.1, std::chrono::duration<double>(now - last_).count()));
    last_ = now;
    if (window_.revision() != drawnRevision_) invalid();
}

void EngineView::draw(CDrawContext* context) {
    const CRect r = getViewSize();
    const float w = static_cast<float>(r.getWidth()), h = static_cast<float>(r.getHeight());
    const double scale = context->getScaleFactor();
    // Le boîtier (matière du cadre : dégradé, grain, liseré) en pixels de l'écran, recalculé si la taille ou la
    // densité de l'écran change.
    const int pw = static_cast<int>(std::lround(w * scale)), ph = static_cast<int>(std::lround(h * scale));
    if (frame_.width() != pw || frame_.height() != ph) {
        frame_ = v::Image(pw, ph);
        v::Painter painter(frame_, static_cast<float>(scale), &v::material::grain());
        painter.box(v::material::frame(w, h));
    }
    VstguiCanvas canvas(*context, resources_, r.getTopLeft());
    canvas.image(0.0f, 0.0f, w, h, frame_);
    window_.draw(canvas, w, h, static_cast<float>(scale));
    resources_.forgetUnused();
    drawnRevision_ = window_.revision();
    setDirty(false);
}

// --- Événements ------------------------------------------------------------------------------------------------------

v::PointerEvent EngineView::pointerEvent(const MouseDownUpMoveEvent& event, v::PointerAction action) const {
    v::PointerEvent e;
    e.action = action;
    const CPoint at = event.mousePosition - getViewSize().getTopLeft();
    e.at = {static_cast<float>(at.x), static_cast<float>(at.y)};
    e.modifiers = modifiersOf(event.modifiers);
    e.clicks = std::max(1, static_cast<int>(event.clickCount));
    e.primary = event.buttonState.empty() || event.buttonState.isLeft();
    return e;
}

void EngineView::afterEvent() {
    const v::Cursor c = window_.surface().cursor();
    if (c != cursor_) {
        cursor_ = c;
        if (CFrame* frame = getFrame()) frame->setCursor(cursorOf(c));
    }
    if (window_.revision() != drawnRevision_) invalid();
}

void EngineView::onMouseDownEvent(MouseDownEvent& event) {
    if (CFrame* frame = getFrame()) frame->setFocusView(this);  // le clavier vient aux commandes (VSTGUI ne le donne qu'à ses CControl)
    window_.surface().pointer(pointerEvent(event, v::PointerAction::Down));
    event.consumed = true;  // les déplacements et le relâchement suivront, même hors de la fenêtre
    afterEvent();
}

void EngineView::onMouseMoveEvent(MouseMoveEvent& event) {
    window_.surface().pointer(pointerEvent(event, v::PointerAction::Move));
    event.consumed = true;
    afterEvent();
}

void EngineView::onMouseUpEvent(MouseUpEvent& event) {
    window_.surface().pointer(pointerEvent(event, v::PointerAction::Up));
    event.consumed = true;
    afterEvent();
}

void EngineView::onMouseCancelEvent(MouseCancelEvent& event) {
    v::PointerEvent e;
    e.action = v::PointerAction::Cancel;
    e.at = {-1e9f, -1e9f};
    window_.surface().pointer(e);
    event.consumed = true;
    afterEvent();
}

void EngineView::onMouseExitEvent(MouseExitEvent& event) {
    window_.surface().leave();
    event.consumed = true;
    afterEvent();
}

void EngineView::onMouseWheelEvent(MouseWheelEvent& event) {
    if (event.deltaY == 0.0) return;
    v::WheelEvent e;
    const CPoint at = event.mousePosition - getViewSize().getTopLeft();
    e.at = {static_cast<float>(at.x), static_cast<float>(at.y)};
    e.steps = static_cast<float>(event.deltaY);  // en crans, positifs vers le haut (Windows : 1 par cran)
    e.modifiers = modifiersOf(event.modifiers);
    if (window_.wheel(e)) event.consumed = true;  // sinon l'hôte peut faire défiler
    afterEvent();
}

void EngineView::onKeyboardEvent(KeyboardEvent& event) {
    if (event.type != EventType::KeyDown) return;
    v::KeyEvent e;
    e.modifiers = modifiersOf(event.modifiers);
    switch (event.virt) {
        case VirtualKey::Back: e.key = v::Key::Backspace; break;
        case VirtualKey::Tab: e.key = v::Key::Tab; break;
        case VirtualKey::Return:
        case VirtualKey::Enter: e.key = v::Key::Enter; break;
        case VirtualKey::Escape: e.key = v::Key::Escape; break;
        case VirtualKey::Space:
            e.key = v::Key::Space;
            e.character = U' ';
            break;
        case VirtualKey::End: e.key = v::Key::End; break;
        case VirtualKey::Home: e.key = v::Key::Home; break;
        case VirtualKey::Left: e.key = v::Key::Left; break;
        case VirtualKey::Up: e.key = v::Key::Up; break;
        case VirtualKey::Right: e.key = v::Key::Right; break;
        case VirtualKey::Down: e.key = v::Key::Down; break;
        case VirtualKey::PageUp: e.key = v::Key::PageUp; break;
        case VirtualKey::PageDown: e.key = v::Key::PageDown; break;
        case VirtualKey::Delete: e.key = v::Key::Delete; break;
        case VirtualKey::NumPad0:
        case VirtualKey::NumPad1:
        case VirtualKey::NumPad2:
        case VirtualKey::NumPad3:
        case VirtualKey::NumPad4:
        case VirtualKey::NumPad5:
        case VirtualKey::NumPad6:
        case VirtualKey::NumPad7:
        case VirtualKey::NumPad8:
        case VirtualKey::NumPad9:
        case VirtualKey::Multiply:
        case VirtualKey::Add:
        case VirtualKey::Subtract:
        case VirtualKey::Decimal:
        case VirtualKey::Divide:
        case VirtualKey::Separator:
        case VirtualKey::Equals:
        case VirtualKey::None: e.key = v::Key::Character; break;
        default: return;
    }
    if (e.key == v::Key::Character) {
        // Un caractère sert à une saisie ouverte. Sinon, seuls passent ceux qui peuvent être un raccourci de la fenêtre :
        // avec Ctrl (Ctrl+Z, Ctrl+Y) ou avec Maj (« ? ») ; la fenêtre rend à l'hôte ceux qu'elle ne prend pas.
        if (event.character == 0) return;
        if (!window_.surface().editing() && !e.modifiers.control && !e.modifiers.shift) return;
        char32_t c = event.character;
        // Sous Windows, VSTGUI donne le caractère de la touche sans Maj (« & » pour le 1 d'un clavier AZERTY) : le
        // caractère réellement tapé vient du message de saisie du système. Pas avec Ctrl (Ctrl+A : tout sélectionner).
        if (!e.modifiers.control)
            if (CFrame* frame = getFrame())
                if (IPlatformFrame* platform = frame->getPlatformFrame())
                    if (auto typed = platform->convertCurrentKeyEventToText()) {
                        const char32_t t = firstCharacter(typed->getString());
                        if (t != 0) c = t;
                    }
        e.character = c;
    }
    if (window_.key(e)) event.consumed = true;  // Échap referme aussi le tiroir de la bibliothèque
    afterEvent();
}

void EngineView::looseFocus() {
    window_.surface().lostFocus();  // une saisie ouverte est validée, le focus n'est plus montré
    CView::looseFocus();
    afterEvent();
}

// --- Fenêtre ---------------------------------------------------------------------------------------------------------

namespace {
Steinberg::ViewRect initialSize() { return Steinberg::ViewRect(0, 0, Editor::kWidth, Editor::kHeight); }
}  // namespace

Editor::Editor(Controller& controller) : VSTGUIEditor(&controller, nullptr), controller_(controller) {
    Steinberg::ViewRect size = initialSize();
    setRect(size);
}

bool PLUGIN_API Editor::open(void* parent, const PlatformType& platformType) {
    if (frame != nullptr) return false;
    const CRect size(0, 0, getRect().getWidth(), getRect().getHeight());
    frame = new CFrame(size, this);
    view_ = new EngineView(size, controller_);
    frame->addView(view_);
    return frame->open(parent, platformType);
}

void PLUGIN_API Editor::close() {
    if (frame != nullptr) {
        frame->forget();
        frame = nullptr;
        view_ = nullptr;
    }
}

Steinberg::tresult PLUGIN_API Editor::checkSizeConstraint(Steinberg::ViewRect* wanted) {
    if (wanted == nullptr) return Steinberg::kInvalidArgument;
    wanted->right = wanted->left + std::max(wanted->getWidth(), static_cast<Steinberg::int32>(kMinWidth));
    wanted->bottom = wanted->top + std::max(wanted->getHeight(), static_cast<Steinberg::int32>(kMinHeight));
    return Steinberg::kResultTrue;
}

Steinberg::tresult PLUGIN_API Editor::onSize(Steinberg::ViewRect* newSize) {
    const Steinberg::tresult result = VSTGUIEditor::onSize(newSize);
    if (view_ != nullptr && newSize != nullptr) {
        const CRect r(0, 0, newSize->getWidth(), newSize->getHeight());
        view_->setViewSize(r);
        view_->setMouseableArea(r);
    }
    return result;
}

}  // namespace kbve::vst3
