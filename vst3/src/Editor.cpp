#include "Editor.h"

#include <algorithm>

#include "Controller.h"
#include "Texts.h"
#include "ViewTexts.h"
#include "kbve/Presets.h"
#include "kbve/viz/Theme.h"
#include "vstgui/lib/cdrawcontext.h"
#include "vstgui/lib/cframe.h"

namespace kbve::vst3 {

using namespace VSTGUI;

EngineView::EngineView(const CRect& size, Controller& controller) : CView(size), controller_(controller) {
    preset_.setTitle("Preset", false);
    timer_ = makeOwned<CVSTGUITimer>([this](CVSTGUITimer*) { tick(); }, 33, true);
    tick();
}

EngineView::~EngineView() {
    if (timer_) timer_->stop();
}

void EngineView::tick() {
    const PluginState& m = controller_.model();
    MeasureReceiver& measures = controller_.measures();

    // Mesures reçues du traitement : niveaux pour la vue ; le reste, gardé pour les vues des modules, est vidé.
    const double rate = measures.sampleRate.load(std::memory_order_relaxed);
    kbve::LevelFrame level;
    while (measures.levels.pop(level)) {
        const int channels = level.frames > 0 ? std::max(1, level.samples / level.frames) : 2;
        if (rate > 0.0 && (rate != sampleRate_ || channels != channels_)) {
            sampleRate_ = rate;
            channels_ = channels;
            preset_.prepare(rate, channels);
        }
        if (sampleRate_ > 0.0) preset_.pushLevels(level);
    }
    float scrap[1024];
    while (measures.voice.pop(scrap, 1024) > 0) {
    }
    kbve::PitchFrame pitch;
    while (measures.pitch.pop(pitch)) {
    }
    kbve::LoadFrame load;
    while (measures.load.pop(load)) {
    }

    // Le preset choisi, les réglages en cours, les réglages rapides, le contournement.
    const Texts& texts = Texts::instance();
    const auto& list = kbve::presets::factoryPresets();
    const kbve::presets::FactoryPreset& factory = list[static_cast<std::size_t>(std::clamp(m.program, 0, static_cast<int>(list.size()) - 1))];
    const kbve::EngineParams reference = factory.make();
    kbve::viz::PresetInfo info;
    info.name = texts.get(std::string("Preset.Name.") + factory.id, factory.name);
    info.family = texts.get(std::string("Preset.Category.") + factory.category, factory.category);
    info.description = texts.get(std::string("Preset.Desc.") + factory.id, "");
    info.modified = !kbve::sameParameters(m.values, reference);
    preset_.setPreset(info);
    preset_.setQuick({m.quick.intensity, m.quick.pitch, m.quick.volume});
    preset_.setSettings(m.values, reference);
    preset_.setFilterEnabled(!m.bypass);

    const auto now = std::chrono::steady_clock::now();
    preset_.animate(std::chrono::duration<double>(now - last_).count());
    last_ = now;
    if (preset_.revision() != drawnRevision_) invalid();
}

void EngineView::draw(CDrawContext* context) {
    const CRect r = getViewSize();
    const kbve::viz::Theme theme = kbve::viz::Theme::dark();
    context->setFillColor(CColor(theme.surface.r, theme.surface.g, theme.surface.b, theme.surface.a));
    context->drawRect(r, kDrawFilled);
    VstguiCanvas canvas(*context, fonts_, r.getTopLeft());
    preset_.draw(canvas, static_cast<float>(r.getWidth()), static_cast<float>(r.getHeight()), theme, ViewTexts::instance().preset());
    drawnRevision_ = preset_.revision();
    setDirty(false);
}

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
