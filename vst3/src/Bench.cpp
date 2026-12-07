#include "Bench.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

#include "Controller.h"
#include "Texts.h"
#include "kbve/viz/Materials.h"

namespace kbve::vst3 {

namespace v = kbve::viz;
namespace m = kbve::viz::material;

namespace {

v::Color ink(v::Rgba c) {
    const auto byte = [](float x) { return static_cast<std::uint8_t>(std::lround(std::clamp(x, 0.0f, 1.0f) * 255.0f)); };
    return {byte(c.r), byte(c.g), byte(c.b), byte(c.a)};
}

/// Remplace les « %s » du modèle, dans l'ordre.
std::string fill(std::string pattern, const std::string& a, const std::string& b = {}) {
    for (const std::string* value : {&a, &b}) {
        const std::size_t at = pattern.find("%s");
        if (at == std::string::npos) break;
        pattern.replace(at, 2, *value);
    }
    return pattern;
}

/// Texte proposé à la saisie : les espaces insécables deviennent des espaces ordinaires.
std::string plain(std::string text) {
    for (const char* nb : {"\xC2\xA0", "\xE2\x80\xAF"})
        for (std::size_t at = text.find(nb); at != std::string::npos; at = text.find(nb, at))
            text.replace(at, std::strlen(nb), " ");
    return text;
}

/// Le texte, raccourci (« … ») pour tenir dans `width`.
std::string fit(v::Canvas& c, std::string text, float width, v::TextStyle style) {
    if (c.textWidth(text.c_str(), style) <= width) return text;
    while (!text.empty()) {
        std::size_t cut = text.size() - 1;
        while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut;  // début du caractère UTF-8
        text.erase(cut);
        while (!text.empty() && text.back() == ' ') text.pop_back();
        if (c.textWidth((text + "\xE2\x80\xA6").c_str(), style) <= width) return text + "\xE2\x80\xA6";
    }
    return text;
}

/// En capitales (text-transform: uppercase), lettres accentuées du latin comprises (« é » : « É »).
std::string upper(std::string text) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(text[i]);
        if (ch >= 'a' && ch <= 'z') {
            text[i] = static_cast<char>(ch - 'a' + 'A');
        } else if (ch == 0xC3 && i + 1 < text.size()) {
            const unsigned char next = static_cast<unsigned char>(text[i + 1]);
            if (next >= 0xA0 && next <= 0xBE && next != 0xB7) text[i + 1] = static_cast<char>(next - 0x20);  // à…þ, sauf ÷
            ++i;
        }
    }
    return text;
}

/// Texte espacé (letter-spacing) : chaque caractère posé à la suite, `spacing` pixels entre deux.
float spacedWidth(v::Canvas& c, const std::string& text, v::TextStyle style, float spacing) {
    float w = 0.0f;
    int count = 0;
    for (std::size_t i = 0; i < text.size();) {
        std::size_t j = i + 1;
        while (j < text.size() && (static_cast<unsigned char>(text[j]) & 0xC0) == 0x80) ++j;
        w += c.textWidth(text.substr(i, j - i).c_str(), style);
        ++count;
        i = j;
    }
    return w + spacing * static_cast<float>(std::max(0, count - 1));
}
void spaced(v::Canvas& c, float x, float y, const std::string& text, v::Color color, v::Align align, v::TextStyle style, float spacing) {
    const float w = spacedWidth(c, text, style, spacing);
    if (align == v::Align::Right) x -= w;
    else if (align == v::Align::Center) x -= 0.5f * w;
    for (std::size_t i = 0; i < text.size();) {
        std::size_t j = i + 1;
        while (j < text.size() && (static_cast<unsigned char>(text[j]) & 0xC0) == 0x80) ++j;
        const std::string one = text.substr(i, j - i);
        c.text(x, y, one.c_str(), color, v::Align::Left, style);
        x += c.textWidth(one.c_str(), style) + spacing;
        i = j;
    }
}

/// Borne d'une graduation : « +12,0 dt » devient « +12 dt » ; sans son unité (`unit` faux) : « +12 ».
std::string scaleText(std::string text, bool unit) {
    for (const char* zero : {",0", ".0"}) {
        const std::size_t at = text.find(zero);
        if (at != std::string::npos && (at + 2 == text.size() || text[at + 2] == '\xC2')) text.erase(at, 2);
    }
    if (!unit) {
        const std::size_t nb = text.find("\xC2\xA0");
        if (nb != std::string::npos) text.erase(nb);
    }
    return text;
}

const char* quickKey(const kbve::QuickRange& r) {
    if (&r == &kbve::kQuickIntensity) return "Quick.Intensity";
    if (&r == &kbve::kQuickPitch) return "Quick.Pitch";
    return "Quick.Volume";
}

constexpr float kMargin = 16.0f;   ///< marge de la fenêtre
constexpr float kInset = 18.0f;    ///< marge intérieure du panneau
constexpr float kKnobGap = 10.0f;  ///< entre deux potards
constexpr float kGroupGap = 32.0f; ///< entre la porteuse et sa forme

}  // namespace

Bench::Quick::Quick(const kbve::QuickRange& r)
    : range(&r), slider(r.min, r.max, r.step, std::clamp(0.0, r.min, r.max), r.neutral) {}

Bench::Bench(Controller& controller)
    : controller_(controller),
      language_(Texts::instance().language()),
      carrier_({Texts::instance().get("RingMod.Carrier.Fixed", "Fixed"), Texts::instance().get("RingMod.Carrier.Track", "Follows voice")}),
      in_("IN", false),
      out_("OUT", true) {
    const Texts& texts = Texts::instance();
    title_ = "Ring Modulator";  // les noms des modules restent en anglais dans toutes les langues
    description_ = texts.get("Module.Desc.ringmod", "");
    carrierLabel_ = upper(texts.get("RingMod.Carrier", "Carrier"));
    modifiedPattern_ = texts.get("Tip.Modified", "Modified: %s \xE2\x86\x92 %s");
    presetNote_ = texts.get("Tip.Preset", "Preset value");

    // Ordre d'ajout = ordre de tabulation : bouton marche, porteuse, potards, réglages rapides.
    surface_.add(power_);
    power_.onToggle = [this](bool on) { edit(kbve::findParameter("ringmod.enabled")->number, on ? 1.0 : 0.0); };
    surface_.add(carrier_);
    carrier_.onSelect = [this](int index) {
        const kbve::Parameter& track = *kbve::findParameter("ringmod.track");
        double value = 0.0;
        if (index == 1) {
            const double preset = reference_.ringModulator.trackRatio;
            value = lastTrack_ > 0.0 ? lastTrack_ : preset > 0.0 ? preset : 1.0;
        }
        edit(track.number, kbve::toNormalized(track, value));
    };
    bind("ringmod.frequency", v::Knob::Size::L);
    bind("ringmod.track", v::Knob::Size::L);
    bind("ringmod.mix", v::Knob::Size::L);
    bind("ringmod.bias", v::Knob::Size::S);
    bind("ringmod.spread", v::Knob::Size::S);
    bind("ringmod.rectify", v::Knob::Size::S);

    surface_.add(in_);
    for (const kbve::QuickRange* r : {&kbve::kQuickIntensity, &kbve::kQuickPitch, &kbve::kQuickVolume}) {
        quick_.push_back(std::make_unique<Quick>(*r));
        Quick& q = *quick_.back();
        q.title = texts.get(quickKey(*r), r->id);
        q.label = upper(texts.get(std::string(quickKey(*r)) + ".Short", q.title));
        q.help = texts.get(std::string(quickKey(*r)) + ".Help", "");
        q.rangeText = fill(texts.get("Tip.Range", "Range: %s to %s"), kbve::formatQuickValue(*r, r->min, language_),
                           kbve::formatQuickValue(*r, r->max, language_));
        q.first = scaleText(kbve::formatQuickValue(*r, r->min, language_), false);
        q.last = scaleText(kbve::formatQuickValue(*r, r->max, language_), true);
        if (r->min < 0.0 && r->max > 0.0) q.zero = "0";
        const unsigned id = r->number;
        q.slider.onBegin = [this, id] { begin(id); };
        q.slider.onEnd = [this, id] { end(id); };
        q.slider.onChange = [this, r](double value) { perform(r->number, kbve::quickToNormalized(*r, value)); };
        q.slider.setTip({q.title, q.help, {q.rangeText}});
        surface_.add(q.slider);
    }
    surface_.add(out_);

    in_.clipOffTip = {"IN", texts.get("Meter.Clip.In", "No clipping at the input"), {}};
    in_.clipOnTip = {"IN", texts.get("Meter.Clip.In.On", "Clipping at the input: click to clear"), {}};
    out_.clipOffTip = {"OUT", texts.get("Meter.Clip.Out", "No clipping at the output"), {}};
    out_.clipOnTip = {"OUT", texts.get("Meter.Clip.Out.On", "Clipping at the output: click to clear"), {}};
    if (language_ == kbve::Language::English)
        for (v::Meter* meter : {&in_, &out_}) meter->formatDb = [](double db) { return v::Meter::defaultFormat(db, '.'); };

    setLight(true);
}

Bench::Bound& Bench::bind(const char* id, v::Knob::Size size) {
    const Texts& texts = Texts::instance();
    knobs_.push_back(std::make_unique<Bound>(size));
    Bound& b = *knobs_.back();
    const kbve::Parameter& p = *kbve::findParameter(id);
    b.parameter = &p;
    const std::string key = p.id;
    b.title = texts.get(key, key);
    b.help = texts.get(key + ".Help", "");
    b.why = texts.get(key + ".Why", "");
    b.range = fill(texts.get("Tip.Range", "Range: %s to %s"), kbve::formatValue(p, p.min, language_), kbve::formatValue(p, p.max, language_));
    b.knob.setLabel(texts.get(key + ".Short", b.title));
    b.knob.setSteps(kbve::stepCount(p));
    b.knob.setBipolar(p.min < 0.0 && p.max > 0.0);
    const unsigned number = p.number;
    b.knob.onBegin = [this, number] { begin(number); };
    b.knob.onEnd = [this, number] { end(number); };
    b.knob.onChange = [this, number](double n) { perform(number, n); };
    b.knob.parse = [&p](const std::string& text) {
        const double value = kbve::parseValue(p, text);
        return std::isfinite(value) ? kbve::toNormalized(p, value) : std::numeric_limits<double>::quiet_NaN();
    };
    surface_.add(b.knob);
    return b;
}

void Bench::begin(unsigned id) { controller_.beginEdit(id); }
void Bench::perform(unsigned id, double normalized) {
    // Le modèle du contrôleur d'abord (l'interface le relit), puis l'hôte, qui l'envoie au traitement et l'enregistre.
    controller_.setParamNormalized(id, normalized);
    controller_.performEdit(id, normalized);
}
void Bench::end(unsigned id) { controller_.endEdit(id); }
void Bench::edit(unsigned id, double normalized) {
    begin(id);
    perform(id, normalized);
    end(id);
}

void Bench::setLight(bool light) {
    light_ = light;
    power_.setLight(light);
    carrier_.setLight(light);
    for (auto& b : knobs_) b->knob.setLight(light);
    surface_.changed();
}

void Bench::prepare(double sampleRate) {
    in_.prepare(sampleRate);
    out_.prepare(sampleRate);
}

void Bench::push(const kbve::LevelFrame& frame) {
    in_.push(frame);
    out_.push(frame);
}

void Bench::syncKnob(Bound& b, bool bypassed) {
    const kbve::Parameter& p = *b.parameter;
    const double value = p.get(values_), preset = p.get(reference_);
    const bool active = kbve::parameterActive(p, values_), modified = value != preset;
    const std::string text = kbve::formatValue(p, value, language_);
    v::Knob& k = b.knob;
    k.setValue(kbve::toNormalized(p, value));
    k.setPreset(kbve::toNormalized(p, preset));
    k.setModified(modified);
    k.setValueText(text);
    k.setEditText(plain(text));
    k.setDisabled(!active, b.why);
    k.setBypassed(bypassed);
    v::Tip tip{b.title, b.help, {b.range}};
    tip.notes.push_back(modified ? fill(modifiedPattern_, kbve::formatValue(p, preset, language_), text) : presetNote_);
    if (!active && !b.why.empty()) tip.notes.push_back(b.why);
    k.setTip(std::move(tip));
}

void Bench::sync(const PluginState& model, const kbve::EngineParams& reference) {
    values_ = model.values;
    reference_ = reference;
    const bool on = values_.ringModulatorEnabled, presetOn = reference_.ringModulatorEnabled;
    power_.setOn(on);
    power_.setOrigin(on != presetOn, presetOn);

    const bool tracking = values_.ringModulator.trackRatio > 0.0, presetTracking = reference_.ringModulator.trackRatio > 0.0;
    if (tracking) lastTrack_ = values_.ringModulator.trackRatio;
    carrier_.setSelected(tracking ? 1 : 0);
    carrier_.setOrigin(tracking != presetTracking ? (presetTracking ? 1 : 0) : -1);
    for (auto& b : knobs_) syncKnob(*b, !on);
    knobs_[0]->knob.setVisible(!tracking);  // porteuse fixe
    knobs_[1]->knob.setVisible(tracking);   // porteuse suiveuse

    const double quick[3] = {model.quick.intensity, model.quick.pitch, model.quick.volume};
    for (std::size_t k = 0; k < quick_.size(); ++k) {
        Quick& q = *quick_[k];
        q.slider.setValue(quick[k]);
        q.value = kbve::formatQuickValue(*q.range, quick[k], language_);
    }
}

void Bench::layout(v::Canvas& c, float width, float height) {
    // Barre du bas : entrée, réglages rapides, sortie, avec les règles de largeur de la baie de la maquette :
    // vu-mètres de 180 à 230 px ; sous 1000 px, colonnes resserrées et réglages rapides sans graduation ; sous 840 px,
    // les réglages rapides passent sur une seconde rangée, sous les vu-mètres qui se partagent la largeur.
    const float inner = width - 2 * kMargin, meterH = v::Meter::kHeight;
    const bool narrow = width < 840.0f, compact = width < 1000.0f;
    const float columnGap = compact ? 18.0f : 28.0f, quickGap = compact ? 14.0f : 22.0f;
    constexpr float kQuickHead = 16.4f, kQuickRowGap = 5.0f, kSliderH = 30.0f, kRowGap = 8.0f;
    quickScale_ = !compact;
    float barY, meterW, quickX, quickW, sliderY;
    if (narrow) {
        const float quickH = kQuickHead + kQuickRowGap + kSliderH;  // sans graduation
        barY = height - kMargin - quickH - kRowGap - meterH;
        meterW = std::max(v::Meter::kMinWidth, 0.5f * (inner - columnGap));
        quickX = kMargin + 24.0f;
        quickW = inner - 48.0f;
        quickHeadY_ = barY + meterH + kRowGap + 0.5f * kQuickHead;
        sliderY = barY + meterH + kRowGap + kQuickHead + kQuickRowGap;
    } else {
        barY = height - kMargin - meterH;
        const float pad = compact ? 0.0f : 8.0f;
        meterW = std::clamp(0.5f * (inner - 2 * columnGap - 2 * pad - 3 * 120.0f - 2 * quickGap), 180.0f, 230.0f);
        quickX = kMargin + meterW + columnGap + pad;
        quickW = inner - 2 * (meterW + columnGap + pad);
        quickHeadY_ = barY + 8.2f;  // sur la ligne des en-têtes des vu-mètres
        sliderY = barY + 23.4f;     // centrés sur leur bloc
    }
    in_.frame = {kMargin, barY, meterW, meterH};
    out_.frame = {width - kMargin - meterW, barY, meterW, meterH};
    const float sliderW = (quickW - 2 * quickGap) / 3;
    for (std::size_t k = 0; k < quick_.size(); ++k)
        quick_[k]->slider.frame = {quickX + static_cast<float>(k) * (sliderW + quickGap), sliderY, sliderW, kSliderH};

    // Panneau du module : tout le haut.
    panel_ = {kMargin, kMargin, inner, std::max(120.0f, barY - 14.0f - kMargin)};
    const float px = panel_.x, py = panel_.y, pw = panel_.w;
    power_.frame = {px + kInset, py + 16.0f, power_.diameter(), power_.diameter()};
    titleX_ = px + kInset + power_.diameter() + 14.0f;
    const float selectorW = carrier_.preferredWidth(c);
    carrier_.frame = {px + pw - kInset - selectorW, py + 21.0f, selectorW, v::Selector::kHeight};
    captionRight_ = carrier_.frame.x - 10.0f;
    const float captionW = spacedWidth(c, carrierLabel_, v::TextStyle::Caps, 1.2f);
    descriptionWidth_ = std::max(40.0f, captionRight_ - captionW - 20.0f - titleX_);

    // Potards : la plus grande taille qui tient (porteuse et dosage ; la forme de la porteuse reste petite).
    const float top = py + 72.0f, room = panel_.y + panel_.h - 10.0f - top, roomW = pw - 2 * kInset;
    const auto rowWidth = [](v::Knob::Size big) {
        return 2 * v::Knob::columnWidth(big) + kKnobGap + kGroupGap + 3 * v::Knob::columnWidth(v::Knob::Size::S) + 2 * kKnobGap;
    };
    v::Knob::Size big = v::Knob::Size::S;
    for (v::Knob::Size s : {v::Knob::Size::L, v::Knob::Size::M})
        if (v::Knob::columnHeight(s) <= room && rowWidth(s) <= roomW) {
            big = s;
            break;
        }
    // Cadrans alignés sur une même ligne : le haut d'une colonne dépend du diamètre.
    const auto columnTop = [top, big](v::Knob::Size s) { return top + 0.5f * (v::Knob::diameter(big) - v::Knob::diameter(s)); };
    float x = px + kInset;
    for (std::size_t k = 0; k < knobs_.size(); ++k) {
        v::Knob& knob = knobs_[k]->knob;
        const v::Knob::Size s = k < 3 ? big : v::Knob::Size::S;
        knob.setSize(s);
        knob.frame = {x, columnTop(s), v::Knob::columnWidth(s), v::Knob::columnHeight(s)};
        if (k == 0) continue;  // porteuse fixe et porteuse suiveuse : la même place
        x += v::Knob::columnWidth(s) + (k == 2 ? kGroupGap : kKnobGap);
    }
}

void Bench::draw(v::Canvas& c, float width, float height, float scale) {
    layout(c, width, height);
    const m::Tokens t = light_ ? m::Tokens::light() : m::Tokens::dark();

    // Le panneau (matière, grain), repeint seulement si sa taille, la densité ou le thème changent.
    char key[64];
    std::snprintf(key, sizeof key, "%.2f %.2f %d", static_cast<double>(panel_.w), static_cast<double>(panel_.h), light_ ? 1 : 0);
    if (panelArt_.prepare({panel_.x - 50, panel_.y - 40, panel_.w + 100, panel_.h + 110}, scale, key)) {
        const v::Point o = panelArt_.origin();
        v::Painter(panelArt_.image(), scale, &m::grain()).box(m::modulePanel(panel_.x - o.x, panel_.y - o.y, panel_.w, panel_.h, t));
    }
    panelArt_.draw(c);

    // En-tête : nom du module, sa phrase ; légende du sélecteur de porteuse.
    c.text(titleX_, panel_.y + 29.0f, title_.c_str(), ink(t.text), v::Align::Left, v::TextStyle::Title);
    const std::string description = fit(c, description_, descriptionWidth_, v::TextStyle::Body);
    c.text(titleX_, panel_.y + 49.0f, description.c_str(), ink(t.text2), v::Align::Left, v::TextStyle::Body);
    spaced(c, captionRight_, carrier_.frame.y + 0.5f * v::Selector::kHeight, carrierLabel_, ink(t.text3), v::Align::Right,
           v::TextStyle::Caps, 1.2f);

    // Réglages rapides, sur le boîtier (encres du cadre) : nom en capitales espacées et valeur au-dessus du curseur,
    // graduation dessous (bornes, et le zéro à sa place sur la course de la calotte). Ce qui n'a pas la place de
    // s'écrire sans toucher son voisin est omis : le nom, puis le zéro de la graduation.
    for (auto& q : quick_) {
        const v::Rect f = q->slider.frame;
        const float valueW = c.textWidth(q->value.c_str(), v::TextStyle::Value);
        const float spacing = 1.2f;  // 0,12 em
        if (spacedWidth(c, q->label, v::TextStyle::Caps, spacing) <= f.w - valueW - 10.0f)
            spaced(c, f.x, quickHeadY_, q->label, ink(m::kChromeText2), v::Align::Left, v::TextStyle::Caps, spacing);
        c.text(f.x + f.w, quickHeadY_, q->value.c_str(), ink(m::kChromeText), v::Align::Right, v::TextStyle::Value);
        if (!quickScale_) continue;
        const float sy = f.y + f.h + 6.5f;
        const v::Color scaleInk = ink(m::kChromeText3);
        const float firstRight = f.x + c.textWidth(q->first.c_str(), v::TextStyle::Small);
        const float lastLeft = f.x + f.w - c.textWidth(q->last.c_str(), v::TextStyle::Small);
        c.text(f.x, sy, q->first.c_str(), scaleInk, v::Align::Left, v::TextStyle::Small);
        c.text(f.x + f.w, sy, q->last.c_str(), scaleInk, v::Align::Right, v::TextStyle::Small);
        if (!q->zero.empty()) {
            // Centre de la calotte à la valeur 0 : sa course va d'une marge (10 % de l'épaisseur) à l'autre.
            const float thumb = 0.77f * f.h, margin = 0.1f * f.h;
            const double n = (0.0 - q->range->min) / (q->range->max - q->range->min);
            const float zx = f.x + margin + 0.5f * thumb + static_cast<float>(n) * (f.w - 2 * margin - thumb);
            const float half = 0.5f * c.textWidth(q->zero.c_str(), v::TextStyle::Small);
            if (zx - half >= firstRight + 4.0f && zx + half <= lastLeft - 4.0f)
                c.text(zx, sy, q->zero.c_str(), scaleInk, v::Align::Center, v::TextStyle::Small);
        }
    }

    surface_.draw(c, width, height, scale);
}

}  // namespace kbve::vst3
