#include "PluginWindow.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

#include "Controller.h"
#include "Ids.h"
#include "Library.h"
#include "Programs.h"
#include "Texts.h"
#include "ViewTexts.h"
#include "kbve/Bitcrusher.h"
#include "kbve/PresetFile.h"
#include "kbve/Presets.h"
#include "kbve/Resonator.h"
#include "kbve/viz/Icons.h"
#include "kbve/viz/Materials.h"

namespace kbve::vst3 {

namespace v = kbve::viz;
namespace m = kbve::viz::material;

namespace {

v::Color ink(v::Rgba c, float alpha = 1.0f) {
    const auto byte = [](float x) { return static_cast<std::uint8_t>(std::lround(std::clamp(x, 0.0f, 1.0f) * 255.0f)); };
    return {byte(c.r), byte(c.g), byte(c.b), byte(c.a * alpha)};
}
v::Rgba hex(unsigned value, float a = 1.0f) {
    return v::rgb255(static_cast<int>((value >> 16) & 255u), static_cast<int>((value >> 8) & 255u), static_cast<int>(value & 255u), a);
}
v::Rgba mix(v::Rgba a, v::Rgba b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

/// Clé d'une matière : du texte formaté.
template <typename... Args>
std::string keyOf(const char* pattern, Args... args) {
    char buffer[192];
    std::snprintf(buffer, sizeof buffer, pattern, args...);
    return buffer;
}

/// Remplace les « %s » du modèle, dans l'ordre.
std::string fill(std::string pattern, const std::string& a, const std::string& b = {}, const std::string& c = {}) {
    std::size_t from = 0;
    for (const std::string* value : {&a, &b, &c}) {
        const std::size_t at = pattern.find("%s", from);
        if (at == std::string::npos) break;
        pattern.replace(at, 2, *value);
        from = at + value->size();
    }
    return pattern;
}

/// Nombre entier, le moins typographique (« −8 », « +3 » si `sign`).
std::string whole(double v, bool sign) {
    const long n = std::lround(v);
    return std::string(n < 0 ? "\xE2\x88\x92" : (sign && n > 0 ? "+" : "")) + std::to_string(std::labs(n));
}

/// « −8 dB » : dB entiers, une espace insécable avant l'unité.
std::string wholeDb(double v, bool sign) {
    return whole(v, sign) + "\xC2\xA0" "dB";
}

/// Texte proposé à la saisie : les espaces insécables deviennent des espaces ordinaires.
std::string plain(std::string text) {
    for (const char* nb : {"\xC2\xA0", "\xE2\x80\xAF"})
        for (std::size_t at = text.find(nb); at != std::string::npos; at = text.find(nb, at))
            text.replace(at, std::strlen(nb), " ");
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

std::size_t nextChar(const std::string& s, std::size_t i) {
    ++i;
    while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) ++i;
    return i;
}

/// Texte espacé (letter-spacing) : chaque caractère posé à la suite, `spacing` pixels entre deux.
float spacedWidth(v::Canvas& c, const std::string& text, v::TextStyle style, float spacing) {
    float w = 0.0f;
    int count = 0;
    for (std::size_t i = 0; i < text.size();) {
        const std::size_t j = nextChar(text, i);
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
        const std::size_t j = nextChar(text, i);
        const std::string one = text.substr(i, j - i);
        c.text(x, y, one.c_str(), color, v::Align::Left, style);
        x += c.textWidth(one.c_str(), style) + spacing;
        i = j;
    }
}

/// Le texte, raccourci (« … ») pour tenir dans `width`.
std::string fit(v::Canvas& c, std::string text, float width, v::TextStyle style) {
    if (c.textWidth(text.c_str(), style) <= width + 0.5f) return text;
    while (!text.empty()) {
        std::size_t cut = text.size() - 1;
        while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut;
        text.erase(cut);
        while (!text.empty() && text.back() == ' ') text.pop_back();
        if (c.textWidth((text + "\xE2\x80\xA6").c_str(), style) <= width) return text + "\xE2\x80\xA6";
    }
    return text;
}

/// Rectangle plein aux coins arrondis (rayon `r`), en polygone.
void pill(v::Canvas& c, float x, float y, float w, float h, float r, v::Color color) {
    std::vector<v::Point> points;
    const float cx[4] = {x + w - r, x + w - r, x + r, x + r}, cy[4] = {y + r, y + h - r, y + h - r, y + r};
    for (int corner = 0; corner < 4; ++corner) {
        const float from = -1.5707963f + 1.5707963f * static_cast<float>(corner);
        for (int k = 0; k <= 4; ++k) {
            const float a = from + 1.5707963f * static_cast<float>(k) / 4.0f;
            points.push_back({cx[corner] + r * std::cos(a), cy[corner] + r * std::sin(a)});
        }
    }
    c.fillPolygon(points.data(), points.size(), color);
}

/// Lignes d'au plus `width` pixels, coupées aux espaces ; au-delà de `maxLines`, la dernière finit par « … ».
std::vector<std::string> wrap(v::Canvas& c, const std::string& text, float width, v::TextStyle style, std::size_t maxLines) {
    std::vector<std::string> lines;
    std::string line;
    std::size_t i = 0;
    while (i < text.size()) {
        std::size_t j = text.find(' ', i);
        if (j == std::string::npos) j = text.size();
        const std::string word = text.substr(i, j - i);
        const std::string candidate = line.empty() ? word : line + " " + word;
        if (!line.empty() && c.textWidth(candidate.c_str(), style) > width) {
            lines.push_back(line);
            line = word;
        } else {
            line = candidate;
        }
        i = j + 1;
    }
    if (!line.empty()) lines.push_back(line);
    if (lines.size() > maxLines) {
        std::string last = lines[maxLines - 1];
        for (std::size_t k = maxLines; k < lines.size(); ++k) last += " " + lines[k];
        lines.resize(maxLines);
        lines.back() = fit(c, last, width, style);
    }
    return lines;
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

/// Nombre à `digits` décimales, au séparateur de la langue.
std::string decimal(double value, int digits, kbve::Language language) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%.*f", digits, value);
    std::string s = buffer;
    if (language == kbve::Language::French)
        for (char& ch : s)
            if (ch == '.') ch = ',';
    return s;
}

const char* quickKey(const kbve::QuickRange& r) {
    if (&r == &kbve::kQuickIntensity) return "Quick.Intensity";
    if (&r == &kbve::kQuickPitch) return "Quick.Pitch";
    return "Quick.Volume";
}

bool isToggleOf(const kbve::Parameter& p) { return kbve::moduleNameOfToggle(p.id) != nullptr; }

/// Losange (le signe des retouches) : un carré de côté `side` tourné de 45°, centré en (cx, cy).
void diamond(v::Canvas& c, float cx, float cy, float side, v::Color color) {
    const float r = side * 0.7071f;
    const v::Point points[] = {{cx, cy - r}, {cx + r, cy}, {cx, cy + r}, {cx - r, cy}};
    c.fillPolygon(points, 4, color);
}

/// Repère encadré (« ÉCHO · RÉPÉTITIONS », « CALCULÉ ») : un filet arrondi autour de capitales espacées.
v::Box tagBox(float x, float y, float w, float h, v::Rgba border) {
    v::Box b;
    b.x = x;
    b.y = y;
    b.w = w;
    b.h = h;
    b.radius = 3.0f;
    b.background = v::Gradient::solid({0, 0, 0, 0});
    b.shadows = {{0, 0, 0, 1, border, true}};
    return b;
}

/// Une zone de texte qui a sa bulle (les retouches de l'en-tête) : rien à dessiner, une bulle qu'on demande, montrée
/// même quand les bulles au survol sont coupées.
class Hint final : public v::Control {
public:
    bool focusable() const override { return false; }
    v::TipRequest tipAt(v::Point) const override { return {tip_, frame, true}; }
    void draw(v::Canvas&, float) override {}
};

/// Le fond du tiroir de la bibliothèque, posé sur la fenêtre : la matière du tiroir et le filet au-dessus de ses
/// actions. Tiroir ouvert, il prend tous les clics : à côté du tiroir, il le referme (onDismiss) ; dans le tiroir, entre
/// ses commandes, rien ne se passe.
class DrawerBack final : public v::Control {
public:
    v::Rect drawer;
    float actionsY = 0.0f;
    bool catching = false;  ///< tiroir ouvert : tous les clics
    std::function<void()> onDismiss;

    bool hit(v::Point p) const override { return catching || drawer.contains(p); }
    bool focusable() const override { return false; }
    v::TipRequest tipAt(v::Point) const override { return {}; }
    void pointer(const v::PointerEvent& e) override {
        if (e.action == v::PointerAction::Down && catching && !drawer.contains(e.at) && onDismiss) onDismiss();
    }
    void draw(v::Canvas& c, float scale) override {
        // Rayon de 12 px à droite seulement : la boîte part 12 px à gauche du tiroir, hors de la fenêtre. Son ombre
        // s'étend à droite. Elle ne se repeint pas quand le tiroir glisse (seule sa place change).
        const float x = drawer.x - 12.0f, y = drawer.y, w = drawer.w + 12.0f, h = drawer.h;
        if (art_.prepare({x - 4.0f, y - 4.0f, w + 84.0f, h + 8.0f}, scale, keyOf("%.2f %.2f", static_cast<double>(w), static_cast<double>(h)))) {
            const v::Point o = art_.origin();
            v::Painter(art_.image(), scale, &m::grain()).box(m::drawer(x - o.x, y - o.y, w, h));
        }
        art_.draw(c);
        c.fillRect(drawer.x, actionsY, drawer.w, 1.0f, {0, 0, 0, 128});  // filet : noir à 50 %, reflet clair dessous
        c.fillRect(drawer.x, actionsY + 1.0f, drawer.w, 1.0f, {255, 255, 255, 13});
    }

private:
    v::Art art_;
};

/// Même nom de preset, majuscules et minuscules confondues (comme la bibliothèque et les noms de fichiers).
bool sameName(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto low = [](char ch) { return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch; };
        if (low(a[i]) != low(b[i])) return false;
    }
    return true;
}

/// Courbe « emphasized » de Material Design 3 (0,2 0 0 1), celle de la maquette, au temps t (0 à 1).
double emphasized(double t) {
    t = std::clamp(t, 0.0, 1.0);
    double lo = 0.0, hi = 1.0, s = t;
    for (int i = 0; i < 40; ++i) {  // le paramètre s dont l'abscisse est t, par dichotomie
        s = 0.5 * (lo + hi);
        const double u = 1.0 - s, xs = 3 * u * u * s * 0.2 + 3 * u * s * s * 0.0 + s * s * s;
        (xs < t ? lo : hi) = s;
    }
    const double u = 1.0 - s;
    return 3 * u * s * s * 1.0 + s * s * s;
}

// Mesures de la maquette.
constexpr float kBarTop = 12.0f, kBarHeight = 42.0f, kRackTop = 62.0f;  ///< barre du haut : 12 + 42 + 8
constexpr float kFootHeight = 33.0f;
constexpr float kSwitchHeight = 24.0f;
constexpr float kToggleLabel = 25.3f;  ///< libellé d'un interrupteur : deux lignes de 11 px (2,3 em)
constexpr float kCellGap = 6.0f, kRowGap = 14.0f, kCardGap = 18.0f;
constexpr float kCardPadX = 14.0f, kCardPadTop = 8.0f, kCardPadBottom = 10.0f, kTitleGap = 12.0f;
constexpr double kNotchSeconds = 0.25;
constexpr float kDrawerWidth = 256.0f;
constexpr double kDrawerSeconds = 0.22;
constexpr double kToastSeconds = 2.4, kToastFade = 0.15;
constexpr int kUserIds = 10000;  ///< identifiants des presets personnels dans la liste (après ceux d'usine)

}  // namespace

// --- Réglages du module ouvert -----------------------------------------------------------------------------------------

struct PluginWindow::Item {
    const kbve::Parameter* parameter = nullptr;
    std::unique_ptr<v::Knob> knob;
    std::unique_ptr<v::Switch> toggle;
    std::unique_ptr<v::NotePicker> notes;
    std::string title, label, help, why, range;
    int card = 0;
    v::Knob::Size size = v::Knob::Size::M;
    bool sharesPrevious = false;  ///< même place que le réglage d'avant (porteuse fixe, porteuse suiveuse)
    bool tight = false;           ///< rangée serrée : libellé sur une ligne (modulateur en anneau)
    v::Rect box;                  ///< place de la cellule (défilement compris)

    v::Control& control() {
        if (knob) return *knob;
        if (toggle) return *toggle;
        return *notes;
    }
    float width(v::Canvas& c) const {
        if (knob)  // la colonne s'élargit pour son libellé, jusqu'à 120 px (au-delà, il passe à la ligne)
            return std::max(v::Knob::columnWidth(size), std::min(120.0f, std::ceil(c.textWidth(label.c_str(), v::TextStyle::Strong))));
        if (toggle) return std::max(64.0f, std::ceil(c.textWidth(label.c_str(), v::TextStyle::Strong)));
        return 0.0f;  // notes : toute la largeur
    }
    float height() const {
        if (knob) return v::Knob::columnHeight(size, tight);
        if (toggle) return kToggleLabel + 10.0f + kSwitchHeight + 6.0f;
        return 26.0f + kTitleGap + v::NotePicker::kHeight;
    }
};

PluginWindow::Quick::Quick(const kbve::QuickRange& r)
    : range(&r), slider(r.min, r.max, r.step, std::clamp(0.0, r.min, r.max), r.neutral) {}

PluginWindow::PluginWindow(Controller& controller)
    : controller_(controller),
      language_(Texts::instance().language()),
      slotA_(v::Keycap::Kind::Letter),
      slotB_(v::Keycap::Kind::Letter),
      copy_(v::Keycap::Kind::Letter),
      in_("IN", false),
      out_("OUT", true),
      power_(43.0f),
      revertModule_(v::Keycap::Kind::Button),
      advanced_(kSwitchHeight),
      retouchHint_(std::make_unique<Hint>()),
      hiddenHint_(std::make_unique<Hint>()) {
    const Texts& texts = Texts::instance();
    const auto get = [&texts](const char* key, const char* fallback) { return texts.get(key, fallback); };

    // Barre du haut.
    library_.setIcon(&v::glyph(v::Glyph::Library));
    previous_.setIcon(&v::glyph(v::Glyph::Previous));
    next_.setIcon(&v::glyph(v::Glyph::Next));
    save_.setIcon(&v::glyph(v::Glyph::Save));
    revert_.setIcon(&v::glyph(v::Glyph::Revert));
    undo_.setIcon(&v::glyph(v::Glyph::Undo));
    redo_.setIcon(&v::glyph(v::Glyph::Redo));
    settings_.setIcon(&v::glyph(v::Glyph::Settings));
    slotA_.setText("A");
    slotB_.setText("B");
    copyLabel_ = "A \xE2\x86\x92 B";
    copyBack_ = "B \xE2\x86\x92 A";
    copy_.setText(copyLabel_);
    // Historique et A/B : l'état des touches et leurs bulles suivent l'historique (syncHistory).
    undoTitle_ = get("Ui.Undo", "Undo");
    redoTitle_ = get("Ui.Redo", "Redo");
    undoNone_ = get("Ui.Undo.None", "Nothing to undo");
    redoNone_ = get("Ui.Redo.None", "Nothing to redo");
    undo_.onPress = [this] { undo(); };
    redo_.onPress = [this] { redo(); };
    slotA_.setTip({get("Ui.SlotA", "Setting A"), "", {}});
    slotB_.setTip({get("Ui.SlotB", "Setting B"), get("Ui.SlotB.Help", "The first time, a copy of A"), {}});
    slotA_.onPress = [this] { showSlot(0); };
    slotB_.onPress = [this] { showSlot(1); };
    copyDone_ = get("Ui.CopyAB.Done", "Copied");
    copy_.setTip({get("Ui.CopyAB", "Copies the shown setting to the other slot"), "", {}});
    copy_.onPress = [this] { copyToOtherSlot(); };
    settings_.setTip({get("Ui.Settings", "Settings and keyboard shortcuts"), "", {"?"}});
    settings_.onPress = [this] { openSettings(!sheetOpen_); };
    historyPreset_ = get("Ui.History.Preset", "Preset: %s \xE2\x86\x92 %s");
    historyRevert_ = get("Ui.History.Revert", "Preset values restored");
    historyRevertModule_ = get("Ui.History.RevertModule", "%s: preset values");
    historyOn_ = get("Ui.History.On", "%s on");
    historyOff_ = get("Ui.History.Off", "%s off");
    historyChange_ = get("Ui.History.Change", "%s %s \xE2\x86\x92 %s");
    historySet_ = get("Ui.History.Set", "%s: %s");
    historyNotes_ = get("Ui.History.Notes", "Allowed notes: %s");
    historyMany_ = get("Ui.History.Many", "%s settings");
    historyQuick_ = get("Ui.History.Quick", "%s (quick setting)");
    savedPattern_ = get("Ui.Toast.Saved", "Saved: %s");
    previous_.setTip({get("Ui.PreviousPreset", "Previous preset"), "", {}});
    next_.setTip({get("Ui.NextPreset", "Next preset"), "", {}});
    previous_.onPress = [this] { stepPreset(-1); };
    next_.onPress = [this] { stepPreset(1); };
    revert_.onPress = [this] { restore(nullptr); };
    library_.setTip({get("Ui.Library", "Preset library"), "", {}});
    library_.onPress = [this] { openLibrary(!lib_.open); };
    save_.onPress = [this] { quickSave(); };

    // Tiroir de la bibliothèque.
    libSave_ = get("Ui.Library.Save", "Save");
    libSaveAs_ = get("Ui.Library.SaveAs", "Save to My presets");
    libSaveUserHelp_ = get("Ui.Library.Save.Help", "Replaces the values of this preset");
    libSaveFactoryHelp_ = get("Ui.Library.SaveAs.Help", "A factory preset is never overwritten: the edited version becomes one of your presets");
    libRenameHelp_ = get("Ui.Library.Rename.Help", "Rename this preset");
    libRenameFactory_ = get("Ui.Library.Rename.Factory", "Factory presets keep their name");
    libDelete_ = get("Ui.Library.Delete", "Delete");
    libDeleteConfirm_ = get("Ui.Library.Delete.Confirm", "Confirm deletion");
    libDeleteHelp_ = get("Ui.Library.Delete.Help", "Deletes this preset (two clicks)");
    libDeleteFactory_ = get("Ui.Library.Delete.Factory", "Factory presets cannot be deleted");
    libNoMatch_ = get("Ui.Library.NoMatch", "No preset matches.");
    libNoUser_ = get("Ui.Library.NoUser", "No presets of your own yet. Edit a preset, then \u201CSave to My presets\u201D.");
    libPerso_ = get("Ui.Library.Perso", "%s (mine)");
    libCopy_ = get("Ui.Library.Copy", "%s (copy)");
    libUntitled_ = get("Ui.Library.Untitled", "Untitled");
    libUserFamily_ = get("Preset.Category.user", "My presets");
    libExportTitle_ = get("Ui.Library.Export.Title", "Export the preset");
    libImportTitle_ = get("Ui.Library.Import.Title", "Import presets");
    libExportHelp_ = get("Ui.Library.Export.Help", ".kbvoice file, the same format as the OBS filter");
    libImportHelp_ = get("Ui.Library.Import.Help", "Adds the presets of a .kbvoice file to My presets");
    libNoDialog_ = get("Ui.Library.NoDialog", "Not available in this window.");
    auto back = std::make_unique<DrawerBack>();
    back->onDismiss = [this] { openLibrary(false); };
    drawerBack_ = std::move(back);
    search_.setPlaceholder(get("Ui.Library.Search", "Search presets"));
    search_.setTip({get("Ui.Library.Search", "Search presets"), "", {}});
    search_.onChange = [this](const std::string&) {
        lib_.reveal = true;
        ++revision_;
    };
    tabs_ = std::make_unique<v::Selector>(std::vector<std::string>{get("Ui.Library.Factory", "Factory"), get("Ui.Library.User", "My presets")});
    tabs_->setTabs(true);
    tabs_->onSelect = [this](int tab) { showTab(tab); };
    list_.onPick = [this](int id) {
        if (id >= kUserIds) {
            const std::size_t j = static_cast<std::size_t>(id - kUserIds);
            if (j < lib_.users.size()) loadUserPreset(lib_.users[j].name);
        } else {
            loadFactoryPreset(id);
        }
    };
    list_.onScroll = [this](float) { ++revision_; };
    listScroll_.onScroll = [this](float offset) { list_.setOffset(offset); };
    saveAs_.setFace(v::Keycap::Face::Primary);
    saveAs_.onPress = [this] {
        if (!controller_.userPreset().empty()) saveCurrent();
        else startNaming(Naming::Save, fill(libPerso_, currentName()));
    };
    name_.setTip({get("Ui.Library.Name", "Preset name"), "", {}});
    name_.onEnter = [this](const std::string&) { confirmName(); };
    name_.onCancel = [this] { closeNaming(); };
    nameOk_.setText(get("Ui.Library.Ok", "OK"));
    nameOk_.setFace(v::Keycap::Face::Primary);
    nameOk_.onPress = [this] { confirmName(); };
    duplicate_.setText(get("Ui.Library.Duplicate", "Duplicate"));
    duplicate_.setTip({duplicate_.text(), get("Ui.Library.Duplicate.Help", "Copies the current settings to My presets"), {}});
    duplicate_.onPress = [this] { pressDuplicate(); };
    rename_.setText(get("Ui.Library.Rename", "Rename"));
    rename_.onPress = [this] { pressRename(); };
    export_.setText(get("Ui.Library.Export", "Export"));
    export_.onPress = [this] { exportCurrent(); };
    import_.setText(get("Ui.Library.Import", "Import"));
    import_.onPress = [this] { importChosen(); };
    delete_.setFace(v::Keycap::Face::Danger);
    delete_.onPress = [this] { pressDelete(); };
    setDrawerVisible(false);

    // Fiche des paramètres : thème du module, bulles au survol, raccourcis clavier.
    {
        auto sheet = std::make_unique<v::SettingsSheet>();
        sheet->onDismiss = [this] { openSettings(false); };
        v::SettingsSheet::Content content;
        content.title = get("Ui.Settings.Title", "Settings");
        content.theme = get("Ui.Settings.Theme", "Module theme");
        content.themeNote = get("Ui.Settings.Theme.Note", "Only the module panel changes.");
        content.tips = get("Ui.Settings.Tips", "Tooltips on hover");
        content.tipsNote = get("Ui.Settings.Tips.Note", "");
        content.shortcutsTitle = upper(get("Ui.Settings.Shortcuts", "Keyboard shortcuts"));
        content.shortcutsNote = get("Ui.Settings.Shortcuts.Note", "");
        for (const char* key : {"Undo", "Redo", "Close", "Sheet", "Focus", "Fine", "Steps"}) {
            const std::string base = std::string("Ui.Shortcut.") + key;
            content.shortcuts.push_back({texts.get(base, key), texts.get(base + ".Keys", "")});
        }
        sheet->setContent(std::move(content));
        sheet_ = std::move(sheet);
    }
    sheetClose_.setIcon(&v::glyph(v::Glyph::Close));
    sheetClose_.setTip({get("Ui.Settings.Close", "Close"), "", {}});
    sheetClose_.onPress = [this] { openSettings(false); };
    theme_ = std::make_unique<v::Selector>(std::vector<std::string>{get("Ui.Settings.Light", "Light"), get("Ui.Settings.Dark", "Dark")});
    theme_->onSelect = [this](int index) {
        kbve::DisplayPreferences p = prefs_;
        p.moduleTheme = index == 1 ? kbve::DisplayPreferences::Theme::Dark : kbve::DisplayPreferences::Theme::Light;
        setPreferences(p);
    };
    tips_.onToggle = [this](bool on) {
        kbve::DisplayPreferences p = prefs_;
        p.tooltips = on;
        setPreferences(p);
    };
    for (v::Control* c : std::initializer_list<v::Control*>{sheet_.get(), &sheetClose_, theme_.get(), &tips_}) c->setVisible(false);

    // Baie : vu-mètres, réglages rapides, chaîne.
    in_.clipOffTip = {"IN", get("Meter.Clip.In", "No clipping at the input"), {}};
    in_.clipOnTip = {"IN", get("Meter.Clip.In.On", "Clipping at the input: click to clear"), {}};
    out_.clipOffTip = {"OUT", get("Meter.Clip.Out", "No clipping at the output"), {}};
    out_.clipOnTip = {"OUT", get("Meter.Clip.Out.On", "Clipping at the output: click to clear"), {}};
    if (language_ == kbve::Language::English)
        for (v::Meter* meter : {&in_, &out_}) meter->formatDb = [](double db) { return v::Meter::defaultFormat(db, '.'); };
    for (const kbve::QuickRange* r : {&kbve::kQuickIntensity, &kbve::kQuickPitch, &kbve::kQuickVolume}) {
        quick_.push_back(std::make_unique<Quick>(*r));
        Quick& q = *quick_.back();
        q.title = texts.get(quickKey(*r), r->id);
        q.label = upper(texts.get(std::string(quickKey(*r)) + ".Short", q.title));
        q.help = texts.get(std::string(quickKey(*r)) + ".Help", "");
        q.rangeText = fill(get("Tip.Range", "Range: %s to %s"), kbve::formatQuickValue(*r, r->min, language_),
                           kbve::formatQuickValue(*r, r->max, language_));
        q.first = scaleText(kbve::formatQuickValue(*r, r->min, language_), false);
        q.last = scaleText(kbve::formatQuickValue(*r, r->max, language_), true);
        if (r->min < 0.0 && r->max > 0.0) q.zero = "0";
        const unsigned id = r->number;
        q.slider.onBegin = [this, id] { begin(id); };
        q.slider.onEnd = [this, id] { end(id); };
        q.slider.onChange = [this, r](double value) { perform(r->number, kbve::quickToNormalized(*r, value)); };
        q.slider.setTip({q.title, q.help, {q.rangeText}});
    }
    for (int k = 0; k < kbve::kModuleCount; ++k) {
        v::Tile& tile = tiles_[static_cast<std::size_t>(k)];
        tile.setIcon(&v::moduleIcon(kbve::kModules[k].id));
        tile.setName(kbve::kModules[k].shortName);
        tile.powerOnTip = {get("Ui.PowerOff", "Turn the module off"), "", {}};
        tile.powerOffTip = {get("Ui.PowerOn", "Turn the module back on"), "", {}};
        tile.onSelect = [this, k] { select(k); };
        tile.onPower = [this, k] { setModuleOn(k, !(values_.*kbve::kModules[k].enabled)); };
        tile.onStep = [this, k](int direction) {
            const int n = k + direction;
            if (n >= 0 && n < kbve::kModuleCount) surface_.focus(tiles_[static_cast<std::size_t>(n)]);
        };
    }

    // Panneau du module : en-tête.
    power_.onToggle = [this](bool on) { setModuleOn(controller_.window.module, on); };
    revertModule_.setText(get("Ui.RevertModule", "Revert module"));
    revertModule_.setTip({get("Ui.RevertModule", "Revert module"), get("Ui.RevertModule.Help", ""), {}});
    revertModule_.onPress = [this] { restore(&selected()); };
    advanced_.onToggle = [this](bool on) {
        controller_.window.advanced = on;
        ++revision_;
    };
    scroll_.onScroll = [this](float offset) {
        scrollOffset_ = offset;
        ++revision_;
    };

    word_ = "VOICE ENGINE";
    retouchOne_ = get("Ui.Retouch.One", "%s change");
    retouchMany_ = get("Ui.Retouch.Many", "%s changes");
    hiddenOne_ = get("Ui.Hidden.One", "%s hidden");
    hiddenMany_ = get("Ui.Hidden.Many", "%s hidden");
    advancedLabel_ = upper(get("Ui.Advanced", "Advanced"));
    mainTitle_ = upper(get("Ui.Main", "Main settings"));
    advancedTitle_ = upper(get("Ui.AdvancedPanel", "Advanced settings"));
    carrierTitle_ = upper(get("RingMod.Carrier", "Carrier"));
    shapeTitle_ = upper(get("RingMod.Shape", "Carrier shape"));
    shapeKind_ = upper(get("RingMod.Shape.Kind", "computed"));
    shapePeriod_ = upper(get("RingMod.Shape.Period", "one period"));
    notesTitle_ = upper(get("correction.notes.Short", "Allowed notes"));
    latencyLabel_ = get("Perf.Latency", "Latency");
    cpuLabel_ = get("Perf.Cpu", "CPU");
    modifiedPattern_ = get("Tip.Modified", "Modified: %s \xE2\x86\x92 %s");
    presetNote_ = get("Tip.Preset", "Preset value");
    latencyText_ = "\xE2\x80\x94";
    cpuText_ = "\xE2\x80\x94";

    // Écran du modulateur en anneau.
    ringKind_ = upper(get("RingMod.Screen.Kind", "Signal \xC2\xB7 last phrase"));
    ringSlow_ = upper(fill(get("RingMod.Screen.Slow", "Slowed down \xC3\x97" "1/%s"), std::to_string(static_cast<int>(v::RingScope::kSlowdown))));
    ringFixed_ = get("RingMod.Screen.Fixed", "Carrier %s");
    ringTrack_ = get("RingMod.Screen.Track", "Carrier %s voice \xE2\x89\x88 %s");
    ringWaiting_ = get("RingMod.Screen.Waiting", "Waiting for the voice");
    ringWaitingBody_ = get("RingMod.Screen.Waiting.Body", "The last phrase will play here, slowed down: the voice and the carrier, then the result.");
    ringLabels_.voice = upper(get("RingMod.Screen.Voice", "Voice"));
    ringLabels_.carrier = upper(get("RingMod.Screen.Carrier", "Carrier"));
    ringLabels_.right = upper(get("RingMod.Screen.Right", "Right dashed"));
    ringLabels_.result = upper(get("RingMod.Screen.Result", "Result"));
    liveLabel_ = upper(get("Ui.Screen.Live", "Input \xC2\xB7 live"));
    frozenTag_ = upper(get("Ui.Screen.Frozen", "Frozen"));

    // Écran de la hauteur.
    pitchKind_ = upper(get("Pitch.Screen.Kind", "Pitch \xC2\xB7 live"));
    pitchWaiting_ = get("Pitch.Screen.Waiting", "Waiting for the voice");
    pitchWaitingBody_ = get("Pitch.Screen.Waiting.Body",
                            "The pitch of the voice will be written here as it plays: the voice that comes in, and the voice the module produces.");
    pitchLabels_.input = upper(get("Viz.Legend.Input", "Input"));
    pitchLabels_.current = upper(get("Viz.Legend.Current", "Current settings"));
    pitchLabels_.preset = upper(get("Viz.Legend.Preset", "Preset"));
    pitchLabels_.notes = upper(get("Viz.Allowed", "Allowed notes"));
    pitchLabels_.monotone = get("Viz.Metric.Monotone", "Monotone");
    pitchLabels_.mean = get("Viz.Mean", "Average pitch");

    // Écrans du compresseur et du de-esser.
    waiting_ = get("Ui.Screen.Waiting", "Waiting for the voice");
    compressorKind_ = upper(get("Compressor.Screen.Kind", "Compressor \xC2\xB7 live"));
    compressorWaitingBody_ = get("Compressor.Screen.Waiting.Body",
                                 "The level of the voice will be written here as it plays: before the compressor, after it, and the gain it applies.");
    deEsserKind_ = upper(get("DeEsser.Screen.Kind", "Sibilants \xC2\xB7 live"));
    deEsserWaitingBody_ = get("DeEsser.Screen.Waiting.Body",
                              "The sibilants of the voice will be written here as they play: before the de-esser, after it, and how much they are lowered.");
    deEsserFrom_ = get("DeEsser.Screen.From", "Sibilants from %s");
    gapLabel_ = get("Chain.Metric.Gap", "Gap");
    meanGainLabel_ = get("Chain.Metric.Gain", "Average gain");
    maxReductionLabel_ = get("Chain.Metric.MaxReduction", "Max reduction");
    reducedLabel_ = get("Chain.Metric.Sibilance", "Voice reduced");
    dynamicsLabels_.input = pitchLabels_.input;
    dynamicsLabels_.current = pitchLabels_.current;
    dynamicsLabels_.preset = pitchLabels_.preset;
    dynamicsLabels_.threshold = upper(get("Chain.Metric.Threshold", "Threshold"));
    dynamicsLabels_.gain = upper(get("Chain.GainLane", "Gain applied"));

    // Écrans du coupe-bas et du filtre de bande.
    lowCutKind_ = upper(get("LowCut.Screen.Kind", "Low cut \xC2\xB7 frequencies"));
    bandKind_ = upper(get("Band.Screen.Kind", "Band \xC2\xB7 frequencies"));
    cutoffLabel_ = get("Chain.Metric.Cutoff", "Cutoff");
    bandLabel_ = get("Chain.Metric.Band", "Band");
    static const char* const kRegionFallback[4] = {"Lows", "Mids", "Presence", "Highs"};
    for (std::size_t r = 0; r < regionNames_.size(); ++r) {
        regionNames_[r] = get(("Spectrum.Region." + std::to_string(r)).c_str(), kRegionFallback[r]);
        responseLabels_.regions[r] = upper(regionNames_[r]);
    }
    responseLabels_.input = pitchLabels_.input;
    responseLabels_.current = pitchLabels_.current;
    responseLabels_.preset = pitchLabels_.preset;
    responseLabels_.decimal = language_ == kbve::Language::French ? ',' : '.';

    // Écran du résonateur (celui des filtres), écrans de la saturation et du bitcrusher.
    resonatorKind_ = upper(get("Resonator.Screen.Kind", "Resonator \xC2\xB7 frequencies"));
    frequencyLabel_ = get("Chain.Metric.Frequency", "Frequency");
    harmonicsLabel_ = get("Chain.Metric.Harmonics", "Harmonics");
    oddLabel_ = get("Chain.Metric.Odd", "odd");
    allLabel_ = get("Chain.Metric.All", "all");
    ringingLabel_ = get("Chain.Metric.Ringing", "Ringing");
    saturatorKind_ = upper(get("Saturator.Screen.Kind", "Saturation \xC2\xB7 shape"));
    bitcrusherKind_ = upper(get("Bitcrusher.Screen.Kind", "Bitcrusher \xC2\xB7 steps"));
    driveLabel_ = get("Chain.Metric.Drive", "Drive");
    inCurveLabel_ = get("Chain.Metric.InCurve", "In the curve");
    resolutionLabel_ = get("Chain.Metric.Resolution", "Resolution");
    rateLabel_ = get("Chain.Metric.Rate", "Sample rate");
    levelsPattern_ = get("Bitcrusher.Screen.Levels", "Voice over %s levels");
    shapeLabels_.input = pitchLabels_.input;
    shapeLabels_.current = pitchLabels_.current;
    shapeLabels_.preset = pitchLabels_.preset;
    shapeLabels_.noEffect = upper(get("Chain.NoEffect", "no effect"));
    shapeLabels_.inputAxis = upper(get("Chain.InputAxis", "Input"));
    shapeLabels_.outputAxis = upper(get("Chain.OutputAxis", "Output"));
    shapeLabels_.waiting = waiting_;
    shapeLabels_.decimal = responseLabels_.decimal;

    // Écrans de l'écho et de la réverbération.
    delayKind_ = upper(get("Delay.Screen.Kind", "Echo \xC2\xB7 repeats"));
    reverbKind_ = upper(get("Reverb.Screen.Kind", "Reverb \xC2\xB7 decay"));
    timeLabel_ = get("Chain.Metric.Time", "Time");
    repeatsLabel_ = get("Chain.Metric.Repeats", "Repeats");
    levelLabel_ = get("Chain.Metric.Level", "Level");
    sizeLabel_ = get("Chain.Metric.Size", "Size");
    decayLabel_ = get("Chain.Metric.Decay", "Decay");
    tailLabels_.input = pitchLabels_.input;
    tailLabels_.current = pitchLabels_.current;
    tailLabels_.preset = pitchLabels_.preset;
    tailLabels_.impulse = upper(get("Tail.Screen.Impulse", "A short sound"));
    tailLabels_.phrase = upper(get("Tail.Screen.Phrase", "End of the last phrase"));
    tailLabels_.waiting = waiting_;
    tailLabels_.decimal = responseLabels_.decimal;
    shadow_.setBackground(true);  // les recalculs ne bloquent jamais l'interface

    values_ = controller_.model().values;
    reference_ = values_;
    rebuild();
    // Préférences d'affichage de l'ordinateur : thème du module, bulles au survol.
    prefs_ = SharedPreferences::instance().get();
    prefsGeneration_ = SharedPreferences::instance().generation();
    applyPreferences();
    syncHistory();
}

PluginWindow::~PluginWindow() { surface_.clear(); }

const kbve::ModuleInfo& PluginWindow::selected() const {
    return kbve::kModules[std::clamp(controller_.window.module, 0, kbve::kModuleCount - 1)];
}

bool PluginWindow::ringShown() const { return std::strcmp(selected().id, "ringmod") == 0; }
bool PluginWindow::pitchShown() const { return std::strcmp(selected().id, "pitch") == 0; }
bool PluginWindow::dynamicsShown() const {
    return std::strcmp(selected().id, "compressor") == 0 || std::strcmp(selected().id, "deesser") == 0;
}

bool PluginWindow::responseShown() const {
    const char* id = selected().id;
    return std::strcmp(id, "filter") == 0 || std::strcmp(id, "band") == 0 || std::strcmp(id, "resonator") == 0;
}

bool PluginWindow::shapeShown() const {
    return std::strcmp(selected().id, "saturator") == 0 || std::strcmp(selected().id, "bitcrusher") == 0;
}

bool PluginWindow::tailShown() const {
    return std::strcmp(selected().id, "delay") == 0 || std::strcmp(selected().id, "reverb") == 0;
}

bool PluginWindow::shadowShown() const {
    return ringShown() || dynamicsShown() || responseShown() || shapeShown() || tailShown();
}

std::string PluginWindow::explanation(const std::string& id) const {
    // Le réglage qui vient de bouger, et sa valeur : une phrase par réglage ; un interrupteur, une phrase allumé et une
    // éteint. Certains réglages n'agissent qu'avec un autre : seuil, attaque et retour du compresseur avec un taux
    // au-dessus de 1 : 1 ; résonance et brillance du filtre de bande avec un gain. Sans lui, la phrase le dit.
    if (id.empty()) return {};
    const kbve::Parameter* p = kbve::findParameter(id.c_str());
    if (p == nullptr) return {};
    const double value = p->get(values_);
    using Idle = bool (*)(const kbve::EngineParams&);
    struct Phrase {
        const char* param;
        const char* key;      ///< la phrase, la valeur à la place de %s ; interrupteur : allumé
        const char* idleKey;  ///< le réglage sans effet (%s : son nom et sa valeur) ; interrupteur : éteint
        Idle idle;
    };
    const Idle noRatio = [](const kbve::EngineParams& e) { return e.compressor.ratio <= 1.0; };
    const Idle noPeak = [](const kbve::EngineParams& e) { return e.bandFilter.peakDb == 0.0; };
    const Idle noShelf = [](const kbve::EngineParams& e) { return e.bandFilter.shelfDb == 0.0; };
    const Phrase phrases[] = {
        {"compressor.enabled", "Viz.Explain.Comp.On", "Viz.Explain.Comp.Off", nullptr},
        {"compressor.amount", "Viz.Explain.Comp.Amount", nullptr, nullptr},
        {"compressor.threshold", "Viz.Explain.Comp.Threshold", "Viz.Explain.Comp.Idle", noRatio},
        {"compressor.ratio", "Viz.Explain.Comp.Ratio", "Viz.Explain.Comp.RatioOff", noRatio},
        {"compressor.attack", "Viz.Explain.Comp.Attack", "Viz.Explain.Comp.Idle", noRatio},
        {"compressor.release", "Viz.Explain.Comp.Release", "Viz.Explain.Comp.Idle", noRatio},
        {"compressor.makeup", "Viz.Explain.Comp.Makeup", nullptr, nullptr},
        {"deesser.enabled", "Viz.Explain.DeEsser.On", "Viz.Explain.DeEsser.Off", nullptr},
        {"deesser.frequency", "Viz.Explain.DeEsser.Frequency", nullptr, nullptr},
        {"deesser.threshold", "Viz.Explain.DeEsser.Threshold", nullptr, nullptr},
        {"deesser.range", "Viz.Explain.DeEsser.Range", nullptr, nullptr},
        {"filter.enabled", "Viz.Explain.LowCut.On", "Viz.Explain.LowCut.Off", nullptr},
        {"filter.frequency", "Viz.Explain.LowCut.Frequency", nullptr, nullptr},
        {"band.enabled", "Viz.Explain.Band.On", "Viz.Explain.Band.Off", nullptr},
        {"band.low", "Viz.Explain.Band.Low", nullptr, nullptr},
        {"band.high", "Viz.Explain.Band.High", nullptr, nullptr},
        {"band.steep", "Viz.Explain.Band.Steep", "Viz.Explain.Band.SteepOff", nullptr},
        {"band.peakHz", "Viz.Explain.Band.PeakHz", "Viz.Explain.Band.PeakIdle", noPeak},
        {"band.peakDb", "Viz.Explain.Band.PeakDb", "Viz.Explain.Band.PeakIdle", noPeak},
        {"band.peakQ", "Viz.Explain.Band.PeakQ", "Viz.Explain.Band.PeakIdle", noPeak},
        {"band.shelfHz", "Viz.Explain.Band.ShelfHz", "Viz.Explain.Band.ShelfIdle", noShelf},
        {"band.shelfDb", "Viz.Explain.Band.ShelfDb", "Viz.Explain.Band.ShelfIdle", noShelf},
        {"band.mix", "Viz.Explain.Band.Mix", nullptr, nullptr},
        {"band.outputDb", "Viz.Explain.Band.Output", nullptr, nullptr},
        {"resonator.enabled", "Viz.Explain.Res.On", "Viz.Explain.Res.Off", nullptr},
        {"resonator.frequency", "Viz.Explain.Res.Frequency", nullptr, nullptr},
        {"resonator.odd", "Viz.Explain.Res.OddOn", "Viz.Explain.Res.OddOff", nullptr},
        {"resonator.feedback", "Viz.Explain.Res.Feedback", nullptr, nullptr},
        {"resonator.dry", "Viz.Explain.Res.Dry", nullptr, nullptr},
        {"resonator.wet", "Viz.Explain.Res.Wet", nullptr, nullptr},
        {"saturator.enabled", "Viz.Explain.Sat.On", "Viz.Explain.Sat.Off", nullptr},
        {"saturator.drive", "Viz.Explain.Sat.Drive", nullptr, nullptr},
        {"saturator.asymmetry", "Viz.Explain.Sat.Asymmetry", nullptr, nullptr},
        {"saturator.mix", "Viz.Explain.Sat.Mix", nullptr, nullptr},
        {"saturator.outputDb", "Viz.Explain.Sat.Output", nullptr, nullptr},
        {"bitcrusher.enabled", "Viz.Explain.Crush.On", "Viz.Explain.Crush.Off", nullptr},
        {"bitcrusher.rate", "Viz.Explain.Crush.Rate", nullptr, nullptr},
        {"bitcrusher.bits", "Viz.Explain.Crush.Bits", nullptr, nullptr},
        {"bitcrusher.mix", "Viz.Explain.Crush.Mix", nullptr, nullptr},
        {"delay.enabled", "Viz.Explain.Delay.On", "Viz.Explain.Delay.Off", nullptr},
        {"delay.time", "Viz.Explain.Delay.Time", nullptr, nullptr},
        {"delay.feedback", "Viz.Explain.Delay.Feedback", nullptr, nullptr},
        {"delay.tone", "Viz.Explain.Delay.Tone", nullptr, nullptr},
        {"delay.pingPong", "Viz.Explain.Delay.PingPongOn", "Viz.Explain.Delay.PingPongOff", nullptr},
        {"delay.mix", "Viz.Explain.Delay.Mix", nullptr, nullptr},
        {"reverb.enabled", "Viz.Explain.Reverb.On", "Viz.Explain.Reverb.Off", nullptr},
        {"reverb.size", "Viz.Explain.Reverb.Size", nullptr, nullptr},
        {"reverb.decay", "Viz.Explain.Reverb.Decay", nullptr, nullptr},
        {"reverb.tone", "Viz.Explain.Reverb.Tone", nullptr, nullptr},
        {"reverb.predelay", "Viz.Explain.Reverb.PreDelay", nullptr, nullptr},
        {"reverb.mix", "Viz.Explain.Reverb.Mix", nullptr, nullptr},
    };
    const Texts& texts = Texts::instance();
    for (const Phrase& phrase : phrases) {
        if (id != phrase.param) continue;
        if (p->kind == kbve::Parameter::Kind::Toggle) return texts.get(value >= 0.5 ? phrase.key : phrase.idleKey, "");
        if (phrase.idle != nullptr && phrase.idle(values_)) return fill(texts.get(phrase.idleKey, ""), shortLabel(*p) + " " + format(*p, value));
        return fill(texts.get(phrase.key, ""), format(*p, value));
    }
    return {};
}

std::vector<std::string> PluginWindow::responseMetrics() const {
    std::vector<std::string> out;
    if (response_.kind() == v::ResponseScreen::Kind::Resonator) {
        // Fréquence, harmoniques (impaires ou toutes), et combien de temps il résonne après la voix.
        const kbve::ResonatorParams& r = values_.resonator;
        if (const kbve::Parameter* f = kbve::findParameter("resonator.frequency")) out.push_back(frequencyLabel_ + " " + format(*f, r.frequencyHz));
        out.push_back(harmonicsLabel_ + " " + (r.oddHarmonics ? oddLabel_ : allLabel_));
        const double ring = kbve::Resonator::ringSeconds(r);
        if (values_.resonatorEnabled && ring > 0.0)
            out.push_back(ringingLabel_ + " " + (ring < 1.0 ? whole(1000.0 * ring, false) + "\xC2\xA0ms" : decimal(ring, 1, language_) + "\xC2\xA0s"));
        return out;
    }
    if (response_.kind() == v::ResponseScreen::Kind::LowCut) {
        if (const kbve::Parameter* f = kbve::findParameter("filter.frequency")) out.push_back(cutoffLabel_ + " " + format(*f, values_.filter.frequencyHz));
    } else {
        const kbve::Parameter* low = kbve::findParameter("band.low");
        const kbve::Parameter* high = kbve::findParameter("band.high");
        if (low != nullptr && high != nullptr)
            out.push_back(bandLabel_ + " " + format(*low, values_.bandFilter.lowHz) + " \xE2\x80\x93 " + format(*high, values_.bandFilter.highHz));
    }
    for (const auto& [region, db] : response_.strongestRegions()) out.push_back(regionNames_[region] + " " + wholeDb(db, true));
    return out;
}

std::vector<std::string> PluginWindow::shapeMetrics() const {
    // Saturation : intensité, part de la voix au-delà du seuil d'arrondi. Bitcrusher : résolution, échantillonnage,
    // niveaux que la voix parcourt.
    std::vector<std::string> out;
    if (shape_.kind() == v::ShapeScreen::Kind::Saturator) {
        if (const kbve::Parameter* drive = kbve::findParameter("saturator.drive")) out.push_back(driveLabel_ + " " + format(*drive, values_.saturator.driveDb));
        if (shape_.hasVoice() && values_.saturatorEnabled)
            out.push_back(inCurveLabel_ + " " + fill(ViewTexts::instance().pitch().percent, whole(100.0 * shape_.share(), false)));
        return out;
    }
    if (const kbve::Parameter* bits = kbve::findParameter("bitcrusher.bits")) out.push_back(resolutionLabel_ + " " + format(*bits, values_.bitcrusher.bits));
    if (const kbve::Parameter* rate = kbve::findParameter("bitcrusher.rate")) out.push_back(rateLabel_ + " " + format(*rate, values_.bitcrusher.rateHz));
    if (shape_.hasVoice() && shape_.voiceLevels() > 0.0 && shape_.voiceLevels() < 10000.0) out.push_back(fill(levelsPattern_, whole(shape_.voiceLevels(), false)));
    return out;
}

std::vector<std::string> PluginWindow::tailMetrics() const {
    // Écho : temps, répétitions audibles, niveau. Réverbération : durée mesurée (extinction de 60 dB), taille, niveau.
    std::vector<std::string> out;
    const auto add = [&](const std::string& label, const char* id, double value) {
        if (const kbve::Parameter* p = kbve::findParameter(id)) out.push_back(label + " " + format(*p, value));
    };
    if (tail_.kind() == v::TailScreen::Kind::Delay) {
        add(timeLabel_, "delay.time", values_.delay.timeMs);
        if (values_.delayEnabled) out.push_back(repeatsLabel_ + " " + std::to_string(tail_.repeats(1)));
        add(levelLabel_, "delay.mix", values_.delay.mix);
        return out;
    }
    const double seconds = tail_.decaySeconds(1);
    if (values_.reverbEnabled && seconds > 0.0) out.push_back(decayLabel_ + " " + decimal(seconds, 1, language_) + "\xC2\xA0s");
    add(sizeLabel_, "reverb.size", values_.reverb.size);
    add(levelLabel_, "reverb.mix", values_.reverb.mix);
    return out;
}

std::vector<std::string> PluginWindow::dynamicsMetrics() const {
    // Écart entre passages forts et faibles avant → après, gain moyen, plus forte baisse (compresseur) ; bande
    // surveillée, part de la voix réduite, plus forte baisse (de-esser). Nombres entiers.
    const auto number = whole;
    const auto db = wholeDb;
    if (!dynamics_.hasVoice()) return {};
    if (dynamics_.kind() == v::DynamicsScreen::Kind::Compressor) {
        return {gapLabel_ + " " + number(dynamics_.gap(0), false) + " \xE2\x86\x92 " + db(dynamics_.gap(2), false),
                meanGainLabel_ + " " + db(dynamics_.meanGain(), true), maxReductionLabel_ + " " + db(dynamics_.maxReduction(), true)};
    }
    const kbve::Parameter* frequency = kbve::findParameter("deesser.frequency");
    const std::string percent = fill(ViewTexts::instance().pitch().percent, number(100.0 * dynamics_.reducedShare(1), false));
    std::vector<std::string> out;
    if (frequency != nullptr) out.push_back(fill(deEsserFrom_, format(*frequency, values_.deEsser.frequencyHz)));
    out.push_back(reducedLabel_ + " " + percent);
    out.push_back(maxReductionLabel_ + " " + db(dynamics_.maxReduction(), true));
    return out;
}

// --- Gestes ------------------------------------------------------------------------------------------------------------

void PluginWindow::begin(unsigned id) {
    beginGesture();
    controller_.beginEdit(id);
}
void PluginWindow::perform(unsigned id, double normalized) {
    // Le modèle du contrôleur d'abord (l'interface le relit), puis l'hôte, qui l'envoie au traitement et l'enregistre.
    controller_.setParamNormalized(id, normalized);
    controller_.performEdit(id, normalized);
}
void PluginWindow::end(unsigned id) {
    controller_.endEdit(id);
    endGesture();
}
void PluginWindow::edit(unsigned id, double normalized) {
    begin(id);
    perform(id, normalized);
    end(id);
}

void PluginWindow::stepPreset(int direction) {
    if (!controller_.userPreset().empty()) {  // depuis un preset personnel : le premier preset d'usine
        loadFactoryPreset(0);
        return;
    }
    const int n = presetCount();
    loadFactoryPreset(((program_ + direction) % n + n) % n);
}

void PluginWindow::select(int module) {
    if (module == controller_.window.module) return;
    controller_.window.module = module;
    notchGlide_ = true;
    scrollOffset_ = 0.0f;
    ++revision_;
}

void PluginWindow::setModuleOn(int module, bool on) {
    const kbve::Parameter* p = nullptr;
    const std::string id = std::string(kbve::kModules[module].id) + ".enabled";
    p = kbve::findParameter(id.c_str());
    if (p == nullptr) return;
    beginGesture(fill(on ? historyOn_ : historyOff_, kbve::kModules[module].name));
    edit(p->number, on ? 1.0 : 0.0);
    endGesture();
}

void PluginWindow::restore(const kbve::ModuleInfo* module) {
    beginGesture(module != nullptr ? fill(historyRevertModule_, module->name) : historyRevert_);
    applyValues(reference_, module);
    endGesture();
}

void PluginWindow::applyValues(const kbve::EngineParams& target, const kbve::ModuleInfo* module) {
    // Un seul geste pour l'hôte : toutes les éditions commencent, prennent leur valeur, puis finissent.
    const kbve::EngineParams now = controller_.model().values;
    std::vector<const kbve::Parameter*> changed;
    for (const kbve::Parameter& p : kbve::parameters())
        if ((module == nullptr || kbve::moduleInfoOf(p.id) == module) && p.get(now) != p.get(target)) changed.push_back(&p);
    beginGesture();  // les notes permises aussi, qui ne sont pas un réglage de l'hôte
    for (const kbve::Parameter* p : changed)
        if (kbve::isAutomatable(*p)) begin(p->number);
    for (const kbve::Parameter* p : changed) {
        if (kbve::isAutomatable(*p)) perform(p->number, kbve::toNormalized(*p, p->get(target)));
        else controller_.setAllowedNotes(static_cast<int>(p->get(target)));
    }
    for (const kbve::Parameter* p : changed)
        if (kbve::isAutomatable(*p)) end(p->number);
    endGesture();
}

// --- Contenu -----------------------------------------------------------------------------------------------------------

std::string PluginWindow::format(const kbve::Parameter& p, double value) const {
    if (isToggleOf(p)) return Texts::instance().get(value >= 0.5 ? "Ui.On" : "Ui.Off", value >= 0.5 ? "on" : "off");
    return kbve::formatValue(p, value, language_);
}

std::string PluginWindow::shortLabel(const kbve::Parameter& p) const {
    if (const char* name = kbve::moduleNameOfToggle(p.id)) return name;
    const Texts& texts = Texts::instance();
    return texts.get(std::string(p.id) + ".Short", texts.get(p.id, p.id));
}

int PluginWindow::retouchesOf(const kbve::ModuleInfo* module, bool advancedOnly) const {
    int n = 0;
    for (const kbve::Parameter& p : kbve::parameters())
        if ((module == nullptr || kbve::moduleInfoOf(p.id) == module) && (!advancedOnly || kbve::isAdvanced(p)) &&
            p.get(values_) != p.get(reference_))
            ++n;
    return n;
}

std::vector<std::string> PluginWindow::retouchLines(const kbve::ModuleInfo* module) const {
    const Texts& texts = Texts::instance();
    const std::string pattern = texts.get("Ui.RetouchLine", "%s: %s \xE2\x86\x92 %s");
    std::vector<std::string> lines;
    int more = 0;
    for (const kbve::Parameter& p : kbve::parameters()) {
        if ((module != nullptr && kbve::moduleInfoOf(p.id) != module) || p.get(values_) == p.get(reference_)) continue;
        if (lines.size() >= 8) {
            ++more;
            continue;
        }
        lines.push_back(fill(pattern, shortLabel(p), format(p, p.get(reference_)), format(p, p.get(values_))));
    }
    if (more > 0) lines.push_back(fill(texts.get("Ui.More", "and %s more"), std::to_string(more)));
    return lines;
}

std::string PluginWindow::keyValue(int module) const {
    const Texts& texts = Texts::instance();
    const auto value = [this](const char* id) {
        const kbve::Parameter& p = *kbve::findParameter(id);
        return kbve::formatValue(p, p.get(values_), language_);
    };
    const kbve::EngineParams& e = values_;
    const std::string id = kbve::kModules[module].id;
    if (id == "pitch") {
        if (e.pitch.correctionEnabled && e.pitch.correction.monotoneMidi >= 0)
            return fill(texts.get("Ui.Key.Monotone", "monotone %s"), value("correction.monotone"));
        if (e.pitch.shiftSemitones != 0.0) return value("pitch.shift");
        return fill(texts.get("Ui.Key.Formants", "formants %s"), value("pitch.formantShift"));
    }
    if (id == "compressor")
        return e.compressor.ratio > 1.0 ? value("compressor.ratio") : fill(texts.get("Ui.Key.Leveling", "leveling %s"), value("compressor.amount"));
    if (id == "filter") return value("filter.frequency");
    if (id == "ringmod")
        return e.ringModulator.trackRatio > 0.0 ? fill(texts.get("Ui.Key.Follows", "follows the voice %s"), value("ringmod.track"))
                                                : value("ringmod.frequency");
    if (id == "resonator") return value("resonator.frequency");
    if (id == "saturator") return value("saturator.drive");
    if (id == "bitcrusher") return value("bitcrusher.bits");
    if (id == "band") return value("band.low") + " \xE2\x80\x93 " + value("band.high");
    if (id == "deesser") return value("deesser.frequency");
    if (id == "delay") return value("delay.time");
    if (id == "reverb") return value("reverb.decay");
    return {};
}

void PluginWindow::rebuild() {
    // Le focus d'une commande qui reste (touche, module de la chaîne, en-tête) lui revient, tel qu'il était montré.
    v::Control* keep = nullptr;
    std::vector<v::Control*> lasting = {&library_, &previous_, &next_, &save_, &revert_, &undo_, &redo_, &slotA_, &slotB_, &copy_,
                                        &settings_, &power_, &revertModule_, &advanced_};
    for (auto& q : quick_) lasting.push_back(&q->slider);
    for (v::Tile& tile : tiles_) lasting.push_back(&tile);
    for (v::Control* c : std::initializer_list<v::Control*>{&search_, tabs_.get(), &list_, &saveAs_, &name_, &nameOk_, &duplicate_, &rename_, &export_,
                                                            &import_, &delete_, &sheetClose_, theme_.get(), &tips_})
        lasting.push_back(c);
    for (v::Control* c : lasting)
        if (surface_.hasFocus(*c)) keep = c;
    const bool shown = surface_.showsFocus();

    surface_.clear();
    buildItems();
    // Ordre d'ajout = ordre de tabulation : barre du haut, baie, en-tête du module, ses réglages.
    for (v::Control* c : std::initializer_list<v::Control*>{&library_, &previous_, &display_, &next_, &save_, &revert_, &undo_, &redo_,
                                                            &slotA_, &slotB_, &copy_, &settings_})
        surface_.add(*c);
    surface_.add(in_);
    for (auto& q : quick_) surface_.add(q->slider);
    surface_.add(out_);
    for (v::Tile& tile : tiles_) surface_.add(tile);
    surface_.add(power_);
    surface_.add(*retouchHint_);
    surface_.add(revertModule_);
    surface_.add(*hiddenHint_);
    surface_.add(advanced_);
    if (carrier_) surface_.add(*carrier_);
    for (auto& item : items_) surface_.add(item->control());
    surface_.add(scroll_);
    // Le tiroir de la bibliothèque, posé sur tout le reste : dessiné après, touché avant ; ouvert, lui seul se touche.
    for (v::Control* c : std::initializer_list<v::Control*>{drawerBack_.get(), &search_, tabs_.get(), &list_, &listScroll_, &saveAs_, &name_,
                                                            &nameOk_, &duplicate_, &rename_, &export_, &import_, &delete_})
        surface_.add(*c);
    // La fiche des paramètres, sur le tiroir.
    for (v::Control* c : std::initializer_list<v::Control*>{sheet_.get(), &sheetClose_, theme_.get(), &tips_}) surface_.add(*c);
    if (sheetOpen_) surface_.setModal(sheet_.get());
    else if (lib_.open) surface_.setModal(drawerBack_.get());
    if (keep != nullptr) surface_.focus(*keep, shown);

    if (builtModule_ != controller_.window.module) scope_.prepare(shadow_.sampleRate());  // un écran ouvert repart en fondu
    builtModule_ = controller_.window.module;
    builtAdvanced_ = controller_.window.advanced;
    setLight(light_);
    ++revision_;
}

void PluginWindow::buildItems() {
    items_.clear();
    carrier_.reset();
    cards_.clear();
    const kbve::ModuleInfo& module = selected();
    const bool advanced = controller_.window.advanced;
    const Texts& texts = Texts::instance();

    if (std::strcmp(module.id, "ringmod") == 0) {
        // La composition de la maquette : la porteuse (fixe ou qui suit la voix) et le dosage ; en avancé, la forme de
        // la porteuse.
        carrier_ = std::make_unique<v::Selector>(
            std::vector<std::string>{texts.get("RingMod.Carrier.Fixed", "Fixed"), texts.get("RingMod.Carrier.Track", "Follows voice")});
        carrier_->onSelect = [this](int index) {
            const kbve::Parameter& track = *kbve::findParameter("ringmod.track");
            double value = 0.0;
            if (index == 1) {
                const double preset = reference_.ringModulator.trackRatio;
                value = lastTrack_ > 0.0 ? lastTrack_ : preset > 0.0 ? preset : 1.0;
            }
            edit(track.number, kbve::toNormalized(track, value));
        };
        cards_.push_back({carrierTitle_, "", {}, 26.0f, 0.0f});
        addItem(*kbve::findParameter("ringmod.frequency"), 0, v::Knob::Size::L);
        addItem(*kbve::findParameter("ringmod.track"), 0, v::Knob::Size::L).sharesPrevious = true;
        addItem(*kbve::findParameter("ringmod.mix"), 0, v::Knob::Size::L);
        if (advanced) {
            cards_.push_back({shapeTitle_, shapeKind_, {}, 26.0f, 0.0f});
            for (const char* id : {"ringmod.bias", "ringmod.spread", "ringmod.rectify"}) addItem(*kbve::findParameter(id), 1, v::Knob::Size::S);
        }
        for (auto& item : items_) item->tight = true;  // libellés courts : rangées serrées
        return;
    }

    // Composition générique : les réglages principaux (potards moyens), puis les avancés (petits), les notes permises
    // au bout, sur toute la largeur.
    cards_.push_back({mainTitle_, "", {}, 26.0f, 0.0f});
    const kbve::Parameter* notes = nullptr;
    bool anyAdvanced = false;
    for (const kbve::Parameter& p : kbve::parameters()) {
        if (kbve::moduleInfoOf(p.id) != &module || isToggleOf(p)) continue;
        if (!kbve::isAdvanced(p)) {
            addItem(p, 0, v::Knob::Size::M);
        } else if (advanced) {
            anyAdvanced = true;
            if (!kbve::isAutomatable(p)) notes = &p;
            else addItem(p, 1, v::Knob::Size::S);
        }
    }
    if (notes != nullptr) addItem(*notes, 1, v::Knob::Size::S);
    if (anyAdvanced) cards_.push_back({advancedTitle_, "", {}, 26.0f, 0.0f});
}

PluginWindow::Item& PluginWindow::addItem(const kbve::Parameter& p, int card, v::Knob::Size size) {
    const Texts& texts = Texts::instance();
    auto item = std::make_unique<Item>();
    item->parameter = &p;
    item->card = card;
    item->size = size;
    const std::string key = p.id;
    item->title = texts.get(key, key);
    item->help = texts.get(key + ".Help", "");
    item->why = texts.get(key + ".Why", "");
    item->label = shortLabel(p);
    item->range = fill(texts.get("Tip.Range", "Range: %s to %s"), format(p, p.min), format(p, p.max));
    const unsigned number = p.number;
    if (!kbve::isAutomatable(p)) {
        std::array<std::string, 12> names;
        for (int n = 0; n < 12; ++n) names[static_cast<std::size_t>(n)] = texts.get("Note." + std::to_string(n), std::to_string(n).c_str());
        item->notes = std::make_unique<v::NotePicker>(names);
        item->notes->onToggle = [this](int note) {
            beginGesture();
            controller_.setAllowedNotes(static_cast<int>(values_.pitch.correction.allowedNotes ^ (1u << note)));
            endGesture();
        };
    } else if (p.kind == kbve::Parameter::Kind::Toggle) {
        item->toggle = std::make_unique<v::Switch>(kSwitchHeight);
        item->toggle->onToggle = [this, number](bool on) { edit(number, on ? 1.0 : 0.0); };
    } else {
        item->knob = std::make_unique<v::Knob>(size);
        v::Knob& k = *item->knob;
        k.setLabel(item->label);
        k.setSteps(kbve::stepCount(p));
        k.setBipolar(p.min < 0.0 && p.max > 0.0);
        k.onBegin = [this, number] { begin(number); };
        k.onEnd = [this, number] { end(number); };
        k.onChange = [this, number](double n) { perform(number, n); };
        k.parse = [&p](const std::string& text) {
            const double value = kbve::parseValue(p, text);
            return std::isfinite(value) ? kbve::toNormalized(p, value) : std::numeric_limits<double>::quiet_NaN();
        };
    }
    items_.push_back(std::move(item));
    return *items_.back();
}

void PluginWindow::syncItem(Item& item, bool bypassed) {
    const kbve::Parameter& p = *item.parameter;
    const double value = p.get(values_), preset = p.get(reference_);
    const bool active = kbve::parameterActive(p, values_), modified = value != preset;
    const std::string text = format(p, value);
    v::Tip tip{item.title, item.help, {item.range}};
    tip.notes.push_back(modified ? fill(modifiedPattern_, format(p, preset), text) : presetNote_);
    if (!active && !item.why.empty()) tip.notes.push_back(item.why);
    if (item.knob) {
        v::Knob& k = *item.knob;
        k.setValue(kbve::toNormalized(p, value));
        k.setPreset(kbve::toNormalized(p, preset));
        k.setModified(modified);
        k.setValueText(text);
        k.setEditText(plain(text));
        k.setDisabled(!active, item.why);
        k.setBypassed(bypassed);
    } else if (item.toggle) {
        item.toggle->setOn(value >= 0.5);
        item.toggle->setOrigin(modified, preset >= 0.5);
        item.toggle->setBypassed(bypassed);
    } else {
        tip.notes.erase(tip.notes.begin());  // pas de plage pour un masque de notes
        if (modified) tip.notes.front() = presetNote_;
        item.notes->setMask(static_cast<int>(value));
        item.notes->setPresetMask(static_cast<int>(preset));
        item.notes->setDisabled(!active);
    }
    item.control().setTip(std::move(tip));
}

void PluginWindow::sync(const PluginState& model, const kbve::EngineParams& reference) {
    values_ = model.values;
    reference_ = reference;
    program_ = model.program;
    if (builtModule_ != controller_.window.module || builtAdvanced_ != controller_.window.advanced) rebuild();
    // La chaîne d'ombre ne calcule que si un écran qui s'en sert est ouvert, et ne garde que ce qu'il lit.
    if (dynamicsShown()) {
        dynamics_.setKind(std::strcmp(selected().id, "deesser") == 0 ? v::DynamicsScreen::Kind::DeEsser : v::DynamicsScreen::Kind::Compressor);
        shadow_.setStages(dynamics_.stages());
    } else if (responseShown()) {
        const char* id = selected().id;
        response_.setKind(std::strcmp(id, "band") == 0        ? v::ResponseScreen::Kind::Band
                          : std::strcmp(id, "resonator") == 0 ? v::ResponseScreen::Kind::Resonator
                                                              : v::ResponseScreen::Kind::LowCut);
        shadow_.setStages(response_.stages());
    } else if (shapeShown()) {
        shape_.setKind(std::strcmp(selected().id, "bitcrusher") == 0 ? v::ShapeScreen::Kind::Bitcrusher : v::ShapeScreen::Kind::Saturator);
        shadow_.setStages(shape_.stages());
    } else if (tailShown()) {
        tail_.setKind(std::strcmp(selected().id, "reverb") == 0 ? v::TailScreen::Kind::Reverb : v::TailScreen::Kind::Delay);
        shadow_.setStages(tail_.stages());
    } else if (ringShown()) {
        const int ring = kbve::stageOf("ringmod");  // la voix qui entre, et la phase de sa porteuse
        shadow_.setStages(v::ShadowChain::stageBit(ring - 1) | v::ShadowChain::stageBit(ring));
    }
    shadow_.setSettings(values_, reference_);
    shadow_.setActive(shadowShown() && sampleRate_ > 0.0);
    pitch_.setSettings({values_.pitchEnabled, values_.pitch}, {reference_.pitchEnabled, reference_.pitch});
    dynamics_.setSettings(values_, reference_);
    response_.setSettings(values_, reference_);
    shape_.setSettings(values_, reference_);
    tail_.setSettings(values_, reference_);
    const Texts& texts = Texts::instance();

    // Afficheur : famille, nom, retouches ; sa bulle donne la description du preset et la liste des retouches.
    // Un preset personnel : la famille « Mes presets », son nom, sans description.
    const auto& list = kbve::presets::factoryPresets();
    const kbve::presets::FactoryPreset& factory = list[static_cast<std::size_t>(std::clamp(program_, 0, static_cast<int>(list.size()) - 1))];
    const std::string& user = controller_.userPreset();
    const std::string name = user.empty() ? texts.get(std::string("Preset.Name.") + factory.id, factory.name) : user;
    display_.setFamily(upper(user.empty() ? texts.get(std::string("Preset.Category.") + factory.category, factory.category) : libUserFamily_));
    display_.setName(name);
    const int total = retouchesOf(nullptr, false);
    const auto plural = [](int n, const std::string& one, const std::string& many) { return fill(n > 1 ? many : one, std::to_string(n)); };
    display_.setRetouches(total);
    v::Tip displayTip{name, user.empty() ? texts.get(std::string("Preset.Desc.") + factory.id, "") : std::string(), {}};
    if (total > 0) {
        displayTip.notes.push_back("\xE2\x97\x86 " + fill(texts.get("Ui.Retouches.Help", "%s compared with the preset"),
                                                         plural(total, retouchOne_, retouchMany_)));
        for (std::string& line : retouchLines(nullptr)) displayTip.notes.push_back(std::move(line));
    } else {
        displayTip.notes.push_back(texts.get("Ui.PresetValues", "Preset values"));
    }
    display_.setTip(std::move(displayTip));
    revert_.setEnabled(total > 0);
    revert_.setTip({total > 0 ? texts.get("Ui.Revert", "Revert: all the preset's values") : texts.get("Ui.RevertNothing", "Nothing to revert"), "", {}});
    syncLibrary(total);
    syncHistory();
    if (SharedPreferences::instance().generation() != prefsGeneration_) {  // changées dans une autre fenêtre du plugin
        prefs_ = SharedPreferences::instance().get();
        prefsGeneration_ = SharedPreferences::instance().generation();
        applyPreferences();
    }

    // Chaîne : état, choix, retouches de chaque module ; la bulle dit ce qu'il fait et ce qui a changé.
    for (int k = 0; k < kbve::kModuleCount; ++k) {
        const kbve::ModuleInfo& info = kbve::kModules[k];
        v::Tile& tile = tiles_[static_cast<std::size_t>(k)];
        const bool on = values_.*info.enabled;
        tile.setOn(on);
        tile.setSelected(k == controller_.window.module);
        tile.setRetouches(retouchesOf(&info, false));
        const std::string state = on ? texts.get("Ui.On", "on") + " \xC2\xB7 " + keyValue(k) : texts.get("Ui.Off", "off");
        tile.setTip({std::string(info.name) + " \xE2\x80\x94 " + state, texts.get(std::string("Module.Desc.") + info.id, ""), retouchLines(&info)});
    }

    // En-tête du module ouvert.
    const kbve::ModuleInfo& module = selected();
    const bool on = values_.*module.enabled, presetOn = reference_.*module.enabled;
    power_.setOn(on);
    power_.setOrigin(on != presetOn, presetOn);
    power_.setTip({on ? texts.get("Ui.PowerOff", "Turn the module off") : texts.get("Ui.PowerOn", "Turn the module back on"), "", {}});
    description_ = texts.get(std::string("Module.Desc.") + module.id, "");
    const int retouches = retouchesOf(&module, false);
    retouchText_ = plural(retouches, retouchOne_, retouchMany_);
    retouchHint_->setVisible(retouches > 0);
    revertModule_.setVisible(retouches > 0);
    retouchHint_->setTip({retouchText_, "", retouchLines(&module)});
    const int hidden = controller_.window.advanced ? 0 : retouchesOf(&module, true);
    hiddenText_ = plural(hidden, hiddenOne_, hiddenMany_);
    if (hidden != hiddenCount_) {  // la mise en page dit s'il se montre (s'il a la place)
        hiddenCount_ = hidden;
        ++revision_;
    }
    if (hidden > 0) {
        std::vector<std::string> lines;
        const std::string pattern = texts.get("Ui.RetouchLine", "%s: %s \xE2\x86\x92 %s");
        for (const kbve::Parameter& p : kbve::parameters())
            if (kbve::moduleInfoOf(p.id) == &module && kbve::isAdvanced(p) && p.get(values_) != p.get(reference_))
                lines.push_back(fill(pattern, shortLabel(p), format(p, p.get(reference_)), format(p, p.get(values_))));
        hiddenHint_->setTip({texts.get("Ui.Hidden.Help", "Changes to advanced settings, hidden in simple mode"), "", lines});
    }
    bool hasAdvanced = false;
    for (const kbve::Parameter& p : kbve::parameters()) hasAdvanced = hasAdvanced || (kbve::moduleInfoOf(p.id) == &module && kbve::isAdvanced(p));
    advanced_.setOn(controller_.window.advanced);
    advanced_.setDisabled(!hasAdvanced);
    advanced_.setTip(hasAdvanced ? v::Tip{texts.get("Ui.Advanced", "Advanced"), texts.get("Ui.Advanced.Help", ""), {}}
                                 : v::Tip{texts.get("Ui.Advanced", "Advanced"), fill(texts.get("Ui.Advanced.None", "%s has no advanced setting."), module.name), {}});

    // Réglages.
    for (auto& item : items_) syncItem(*item, !on);
    if (carrier_) {
        const bool tracking = values_.ringModulator.trackRatio > 0.0, presetTracking = reference_.ringModulator.trackRatio > 0.0;
        if (tracking) lastTrack_ = values_.ringModulator.trackRatio;
        carrier_->setSelected(tracking ? 1 : 0);
        carrier_->setOrigin(tracking != presetTracking ? (presetTracking ? 1 : 0) : -1);
        for (auto& item : items_) {
            if (std::strcmp(item->parameter->id, "ringmod.frequency") == 0) item->control().setVisible(!tracking);
            if (std::strcmp(item->parameter->id, "ringmod.track") == 0) item->control().setVisible(tracking);
        }
    }

    // Réglages rapides.
    const double quick[3] = {model.quick.intensity, model.quick.pitch, model.quick.volume};
    for (std::size_t k = 0; k < quick_.size(); ++k) {
        Quick& q = *quick_[k];
        q.slider.setValue(quick[k]);
        q.value = kbve::formatQuickValue(*q.range, quick[k], language_);
    }
}

void PluginWindow::setLight(bool light) {
    light_ = light;
    power_.setLight(light);
    revertModule_.setLight(light);
    advanced_.setLight(light);
    scroll_.setLight(light);
    if (carrier_) carrier_->setLight(light);
    for (auto& item : items_) item->control().setLight(light);
    ++revision_;
}

// --- Mesures -----------------------------------------------------------------------------------------------------------

void PluginWindow::prepare(double sampleRate) {
    sampleRate_ = sampleRate;
    in_.prepare(sampleRate);
    out_.prepare(sampleRate);
    loads_.clear();
    loadSeconds_ = loadFrames_ = 0.0;
    // Latence exacte du moteur à cette fréquence (celle que le traitement déclare à l'hôte).
    kbve::Engine engine;
    engine.prepare({sampleRate, 512, 2});
    const double ms = 1000.0 * engine.latencySamples() / sampleRate;
    latencyText_ = decimal(ms, 1, language_) + "\xC2\xA0ms";
    // Deux traversées de la bande, et un peu plus : figée, elle montre la précédente, que les écrans recalculent aussi.
    shadow_.prepare(sampleRate, 2.0 * v::LiveBand::kSweepSeconds + 1.0);
    scope_.prepare(sampleRate);
    band_.prepare(sampleRate);
    pitch_.prepare(sampleRate);
    dynamics_.prepare(sampleRate);
    response_.prepare(sampleRate);
    shape_.prepare(sampleRate);
    tail_.prepare(sampleRate);
    ++revision_;
}

void PluginWindow::pushVoice(const float* samples, std::size_t count) {
    if (sampleRate_ <= 0.0) return;
    shadow_.push(samples, count);  // gardée même écran fermé : il s'ouvre sur la dernière phrase
    band_.push(samples, count, shadow_.pushed());
    pitch_.push(samples, count, shadow_.pushed());  // mesurée même écran fermé : il s'ouvre sur la voix déjà écrite
}

void PluginWindow::settle() {
    if (sampleRate_ <= 0.0) return;
    band_.update(0.0, surface_.reducedMotion());
    if (shadowShown()) {
        // Recalculs lancés sans le délai entre deux recalculs, finis et repris ; deux tours : un recalcul repris en
        // retard de plus que la voix gardée (voix arrivée pendant qu'il tournait) en demande un autre.
        for (int round = 0; round < 2; ++round) {
            shadow_.update(1.0);
            shadow_.finishPending();
        }
    }
    if (ringShown()) scope_.update(shadow_, values_, 0.0, true);  // l'extrait montré tout de suite, sans fondu
    if (dynamicsShown()) dynamics_.update(shadow_, band_, 0.0, true);
    if (responseShown()) response_.update(shadow_, band_, 0.0, true);
    if (shapeShown()) shape_.update(shadow_, band_, 0.0, true);
    if (tailShown()) tail_.update(shadow_, band_, 0.0, true);
    pitch_.update(band_, 0.0, true);  // courbes et échelle à leur place, sans glissade
    ++revision_;
}

void PluginWindow::push(const kbve::LevelFrame& frame) {
    in_.push(frame);
    out_.push(frame);
}

void PluginWindow::pushLoad(const kbve::LoadFrame& frame) {
    if (sampleRate_ <= 0.0 || frame.frames <= 0) return;
    loads_.push_back(frame);
    loadSeconds_ += frame.seconds;
    loadFrames_ += frame.frames;
    while (loads_.size() > 1 && loadFrames_ - loads_.front().frames >= sampleRate_) {  // une seconde de son
        loadSeconds_ -= loads_.front().seconds;
        loadFrames_ -= loads_.front().frames;
        loads_.pop_front();
    }
}

bool PluginWindow::animate(double seconds) {
    clock_ += seconds;
    bool moved = surface_.animate(seconds);
    // Charge : moyenne sur une seconde, affichée deux fois par seconde (un chiffre qui ne papillote pas).
    if (clock_ - cpuShownAt_ >= 0.5 && loadFrames_ > 0.0 && sampleRate_ > 0.0) {
        cpuShownAt_ = clock_;
        const std::string text = decimal(100.0 * loadSeconds_ / (loadFrames_ / sampleRate_), 1, language_) + "\xC2\xA0%";
        if (text != cpuText_) {
            cpuText_ = text;
            moved = true;
        }
    }
    // Les écrans : la bande en direct (sur chacun) ; celui du modulateur en anneau, recalculs de la chaîne d'ombre
    // repris et l'extrait qui défile au ralenti ; les autres, leurs courbes qui glissent après un réglage, et pour la
    // saturation, le bitcrusher, l'écho et la réverbération l'extrait qui s'efface et revient.
    if (sampleRate_ > 0.0) {
        const bool frozen = surface_.reducedMotion();
        if (band_.update(seconds, frozen)) moved = true;
        if (shadowShown()) shadow_.update(seconds);
        if (ringShown() && scope_.update(shadow_, values_, seconds, frozen)) moved = true;
        if (dynamicsShown() && dynamics_.update(shadow_, band_, seconds, frozen)) moved = true;
        if (responseShown() && response_.update(shadow_, band_, seconds, frozen)) moved = true;
        if (shapeShown() && shape_.update(shadow_, band_, seconds, frozen)) moved = true;
        if (tailShown() && tail_.update(shadow_, band_, seconds, frozen)) moved = true;
        if (pitchShown() && pitch_.update(band_, seconds, frozen)) moved = true;
    }
    // L'encoche glisse vers le module choisi (courbe « emphasized »), ou saute si les mouvements sont réduits.
    if (notchTime_ >= 0.0) {
        notchTime_ += seconds;
        if (notchTime_ >= kNotchSeconds || surface_.reducedMotion()) notchTime_ = -1.0;
        moved = true;
    }
    // Le tiroir glisse de même ; rentré, ses commandes se cachent.
    if (lib_.time >= 0.0) {
        lib_.time += seconds;
        if (lib_.time >= kDrawerSeconds || surface_.reducedMotion()) {
            lib_.time = -1.0;
            if (!lib_.open) setDrawerVisible(false);
        }
        moved = true;
    }
    // « Copié » sur la touche A → B, 0,9 s.
    if (copiedAge_ >= 0.0) {
        copiedAge_ += seconds;
        if (copiedAge_ >= 0.9) {
            copiedAge_ = -1.0;
            syncHistory();
            moved = true;
        }
    }
    // Le message bref : il apparaît, reste 2,4 s, s'efface ; rien n'est redessiné entre deux.
    if (toastAge_ >= 0.0) {
        toastAge_ += seconds;
        if (toastAge_ >= kToastSeconds + kToastFade) toastAge_ = -1.0;
        if (toastOpacity() != toastShown_) moved = true;
    }
    if (moved) ++revision_;
    return moved;
}

bool PluginWindow::wheel(const v::WheelEvent& e) {
    if (surface_.wheel(e)) return true;
    if (lib_.open || sheetOpen_) return true;  // tiroir ou fiche ouverts : rien ne défile dessous
    if (!lay_.viewport.contains(e.at) || scroll_.maxOffset() <= 0.0f) return false;
    const float offset = std::clamp(scrollOffset_ - 48.0f * e.steps, 0.0f, scroll_.maxOffset());
    if (offset == scrollOffset_) return true;
    scrollOffset_ = offset;
    ++revision_;
    return true;
}

// --- Mise en page ------------------------------------------------------------------------------------------------------

void PluginWindow::layout(v::Canvas& c, float width, float height) {
    lay_.width = width;
    lay_.height = height;
    lay_.compact = width < 1000.0f;
    lay_.narrow = width < 840.0f;
    layoutTopBar(c, width);
    const float rackBottom = layoutRack(c, width);
    lay_.footY = height - kFootHeight;
    layoutEditor(c, width, rackBottom, lay_.footY);
    layoutLibrary(c, height);
    layoutSheet(c, width, height);
}

void PluginWindow::layoutTopBar(v::Canvas& c, float width) {
    // Trois colonnes : la marque (bibliothèque, monogramme, nom), le preset au milieu, les outils à droite ; 16 px
    // entre elles. L'afficheur prend 36 % de la largeur (220 à 420 px ; étroit : 40 %, 180 à 320 px). Plus étroit que
    // la maquette (moins de 760 px), les séparateurs et la touche de copie A → B s'effacent avant que l'afficheur ne
    // descende sous 150 px.
    const float cy = kBarTop + 0.5f * kBarHeight, keyY = cy - 16.0f;
    lay_.barCenter = cy;
    library_.frame = {14.0f, keyY, 34.0f, 32.0f};
    lay_.monogramX = 14.0f + 34.0f + 12.0f;
    const float monogramRight = lay_.monogramX + 26.0f * v::kMonogramWidth / v::kMonogramHeight;
    lay_.word = !lay_.narrow;
    lay_.wordX = monogramRight + 12.0f;
    const float brandRight = lay_.word ? lay_.wordX + spacedWidth(c, word_, v::TextStyle::Body, 3.12f) : monogramRight;

    // La touche de copie garde la largeur de son plus long texte (« A → B », « B → A », « Copié ») : rien ne bouge
    // quand il change.
    float copyText = 0.0f;
    for (const std::string* t : {&copyLabel_, &copyBack_, &copyDone_}) copyText = std::max(copyText, c.textWidth(t->c_str(), v::TextStyle::Value));
    const float copyW = copy_.preferredWidth(c) + std::ceil(copyText) - std::ceil(c.textWidth(copy_.text().c_str(), v::TextStyle::Value));
    const float slotW[3] = {slotA_.preferredWidth(c), slotB_.preferredWidth(c), copyW};
    const auto toolsWidth = [&slotW](bool separators, bool copy) {
        float w = 34.0f + 6.0f + 34.0f + 6.0f + slotW[0] + 4.0f + slotW[1] + 6.0f + 34.0f;
        if (copy) w += 4.0f + slotW[2];
        if (separators) w += 2.0f * (9.0f + 6.0f);
        return w;
    };
    const float lcdWanted = lay_.narrow ? std::clamp(0.40f * width, 180.0f, 320.0f) : std::clamp(0.36f * width, 220.0f, 420.0f);
    // Le preset au milieu se resserre comme une ligne flex : chaque pièce cède en proportion de sa largeur, les touches
    // jusqu'à 28 px (leur contenu : icône de 16 px, marges de 6 px), l'afficheur prend le reste.
    constexpr float kKey = 34.0f, kKeyMin = 28.0f, kCoreGaps = 4 * 8.0f, kCoreMin = 4 * kKeyMin + kCoreGaps;
    bool separators = true, copy = true;
    float gap = 16.0f, toolsW = toolsWidth(true, true);
    float room = width - 14.0f - toolsW - gap - (brandRight + gap);
    if (room - kCoreMin < 150.0f) {
        separators = copy = false;
        gap = 10.0f;
        toolsW = toolsWidth(false, false);
        room = width - 14.0f - toolsW - gap - (brandRight + gap);
    }
    lay_.separators = separators;
    copy_.setVisible(copy);
    const float over = 4 * kKey + lcdWanted + kCoreGaps - room;
    const float key = over > 0.0f ? std::max(kKeyMin, std::round(kKey - over * kKey / (4 * kKey + lcdWanted))) : kKey;
    const float lcd = over > 0.0f ? std::max(60.0f, room - kCoreGaps - 4 * key) : lcdWanted;

    float tx = width - 14.0f - toolsW;
    undo_.frame = {tx, keyY, 34.0f, 32.0f};
    tx += 34.0f + 6.0f;
    redo_.frame = {tx, keyY, 34.0f, 32.0f};
    tx += 34.0f + 6.0f;
    if (separators) {
        lay_.separator[0] = tx + 4.0f;
        tx += 9.0f + 6.0f;
    }
    slotA_.frame = {tx, keyY, slotW[0], 32.0f};
    tx += slotW[0] + 4.0f;
    slotB_.frame = {tx, keyY, slotW[1], 32.0f};
    tx += slotW[1];
    if (copy) {
        tx += 4.0f;
        copy_.frame = {tx, keyY, slotW[2], 32.0f};
        tx += slotW[2];
    }
    tx += 6.0f;
    if (separators) {
        lay_.separator[1] = tx + 4.0f;
        tx += 9.0f + 6.0f;
    }
    settings_.frame = {tx, keyY, 34.0f, 32.0f};

    const float coreW = 4 * key + kCoreGaps + std::round(lcd), middleX = brandRight + gap;
    float x = std::round(middleX + std::max(0.0f, 0.5f * (room - coreW)));
    previous_.frame = {x, keyY, key, 32.0f};
    x += key + 8.0f;
    display_.frame = {x, cy - 0.5f * v::Display::kHeight, std::round(lcd), v::Display::kHeight};
    display_.setNarrow(lay_.narrow);
    x += std::round(lcd) + 8.0f;
    next_.frame = {x, keyY, key, 32.0f};
    x += key + 8.0f;
    save_.frame = {x, keyY, key, 32.0f};
    x += key + 8.0f;
    revert_.frame = {x, keyY, key, 32.0f};
}

float PluginWindow::layoutRack(v::Canvas& c, float width) {
    // Vu-mètres de 180 à 230 px de part et d'autre, réglages rapides au milieu ; sous 1000 px, colonnes resserrées et
    // réglages rapides sans graduation ; sous 840 px, les vu-mètres se partagent la largeur et les réglages rapides
    // passent dessous, écartés des montées du fil. Puis la chaîne, répartie sur toute la largeur.
    const float top = kRackTop + 6.0f, inner = width - 32.0f, meterH = v::Meter::kHeight;
    const float gap = lay_.compact ? 18.0f : 28.0f, quickGap = lay_.compact ? 14.0f : 22.0f;
    lay_.quickScale = !lay_.compact;
    float quickX = 0.0f, quickW = 0.0f, sliderY = 0.0f, chainTop = 0.0f;
    if (lay_.narrow) {
        const float meterW = 0.5f * (inner - gap);
        in_.frame = {16.0f, top, meterW, meterH};
        out_.frame = {width - 16.0f - meterW, top, meterW, meterH};
        const float row = top + meterH + 8.0f;
        quickX = 16.0f + 24.0f;
        quickW = inner - 48.0f;
        lay_.quickHeadY = row + 8.2f;
        sliderY = row + 21.4f;
        chainTop = row + 51.4f + 8.0f;
    } else {
        const float meterW = 180.0f + std::clamp(0.5f * (inner - 2 * gap - 360.0f), 0.0f, 50.0f);
        in_.frame = {16.0f, top, meterW, meterH};
        out_.frame = {width - 16.0f - meterW, top, meterW, meterH};
        const float pad = lay_.compact ? 0.0f : 8.0f;
        quickX = 16.0f + meterW + gap + pad;
        quickW = inner - 2 * (meterW + gap + pad);
        lay_.quickHeadY = top + 8.2f;
        sliderY = top + 21.4f;
        chainTop = top + meterH;
    }
    const float sliderW = (quickW - 2 * quickGap) / 3;
    for (std::size_t k = 0; k < quick_.size(); ++k)
        quick_[k]->slider.frame = {quickX + static_cast<float>(k) * (sliderW + quickGap), sliderY, sliderW, 30.0f};

    // La chaîne : les modules de part et d'autre (space-between), au moins 10 px entre deux (6 sous 1000 px).
    const float padTop = lay_.narrow ? 14.0f : 18.0f, padBottom = lay_.narrow ? 14.0f : 16.0f, padX = lay_.narrow ? 10.0f : 40.0f;
    const int chosen = controller_.window.module;
    float sum = 0.0f, rowH = 0.0f;
    std::array<float, kbve::kModuleCount> widths{}, heights{};
    for (int k = 0; k < kbve::kModuleCount; ++k) {
        v::Tile& tile = tiles_[static_cast<std::size_t>(k)];
        tile.setSize(lay_.narrow && k != chosen ? v::Tile::Size::IconOnly : lay_.compact ? v::Tile::Size::Compact : v::Tile::Size::Normal);
        widths[static_cast<std::size_t>(k)] = tile.preferredWidth(c);
        heights[static_cast<std::size_t>(k)] = tile.preferredHeight();
        sum += widths[static_cast<std::size_t>(k)];
        rowH = std::max(rowH, heights[static_cast<std::size_t>(k)]);
    }
    const float avail = inner - 2 * padX;
    const float between = std::max(2.0f, (avail - sum) / static_cast<float>(kbve::kModuleCount - 1));
    const float used = sum + between * static_cast<float>(kbve::kModuleCount - 1);
    float x = used <= avail ? 16.0f + padX : std::max(4.0f, 0.5f * (width - used));
    const float centerY = chainTop + padTop + 0.5f * rowH;
    for (int k = 0; k < kbve::kModuleCount; ++k) {
        const float w = widths[static_cast<std::size_t>(k)], h = heights[static_cast<std::size_t>(k)];
        tiles_[static_cast<std::size_t>(k)].frame = {std::round(x), std::round(centerY - 0.5f * h), w, h};
        x += w + between;
    }

    // Le fil : de la prise d'entrée, il descend à la hauteur de la chaîne, la traverse et remonte à la prise de sortie ;
    // coudes de 12 px.
    const v::Point in = in_.jack(), out = out_.jack();
    constexpr float kRadius = 12.0f;
    const auto bend = [](std::vector<v::Point>& points, v::Point a, v::Point control, v::Point b) {
        for (int i = 1; i <= 8; ++i) {
            const float t = static_cast<float>(i) / 8.0f, u = 1.0f - t;
            points.push_back({u * u * a.x + 2 * u * t * control.x + t * t * b.x, u * u * a.y + 2 * u * t * control.y + t * t * b.y});
        }
    };
    lay_.wire.clear();
    lay_.wire.push_back(in);
    lay_.wire.push_back({in.x, centerY - kRadius});
    bend(lay_.wire, {in.x, centerY - kRadius}, {in.x, centerY}, {in.x + kRadius, centerY});
    lay_.wire.push_back({out.x - kRadius, centerY});
    bend(lay_.wire, {out.x - kRadius, centerY}, {out.x, centerY}, {out.x, centerY - kRadius});
    lay_.wire.push_back(out);

    return chainTop + padTop + rowH + padBottom;
}

void PluginWindow::layoutEditor(v::Canvas& c, float width, float top, float bottom) {
    lay_.panel = {12.0f, top + 2.0f, width - 24.0f, std::max(80.0f, bottom - top - 2.0f)};
    const v::Rect& panel = lay_.panel;
    const float ix = panel.x + 14.0f, iy = panel.y + 14.0f, iw = panel.w - 28.0f, ib = panel.y + panel.h - 14.0f;

    // Encoche sous le module ouvert ; pas d'encoche plutôt qu'une encoche sous le mauvais module.
    const v::Rect& tile = tiles_[static_cast<std::size_t>(controller_.window.module)].frame;
    const float target = tile.x + 0.5f * tile.w;
    lay_.notch = target >= panel.x + 26.0f && target <= panel.x + panel.w - 26.0f;
    if (notchX_ < 0.0f || target != lay_.notchTarget) {
        if (notchGlide_ && notchX_ >= 0.0f && !surface_.reducedMotion()) {
            notchFrom_ = notchShown();  // une glissade en cours repart d'où elle en est
            notchTime_ = 0.0;
        } else {
            notchTime_ = -1.0;
        }
        lay_.notchTarget = target;
        notchX_ = target;
    }
    notchGlide_ = false;

    // En-tête sur les colonnes du corps (1 : 1,2, 16 px entre elles) : à gauche l'icône, le nom et sa phrase ; à droite le
    // bouton marche, les retouches et « Rétablir le module », le mode avancé tout à droite. Étroit : deux rangées.
    const bool narrow = lay_.narrow;
    const float leftW = narrow ? iw : (iw - 16.0f) / 2.2f;
    const float rightX = narrow ? ix : ix + leftW + 16.0f, rightW = narrow ? iw : iw - leftW - 16.0f;
    lay_.description = wrap(c, description_, leftW - 40.0f, v::TextStyle::Body, 2);
    const float titlesH = 20.7f + 16.2f * static_cast<float>(lay_.description.size());
    float headH = 0.0f;
    lay_.iconX = ix;
    lay_.titleX = ix + 40.0f;
    lay_.titleY = iy + 10.35f;
    lay_.descriptionY = iy + 20.7f + 8.1f;
    if (!narrow) {
        headH = 54.0f;
        lay_.iconY = iy + 27.0f - 14.0f;
        lay_.headCenter = iy + 27.0f;
    } else {
        lay_.iconY = iy + 0.5f * titlesH - 14.0f;
        lay_.headCenter = iy + titlesH + 6.0f + 21.5f;
        headH = titlesH + 6.0f + 43.0f;
    }
    const float hc = lay_.headCenter;
    power_.frame = {rightX, hc - 21.5f, 43.0f, 43.0f};
    // Mode avancé, à droite : retouches cachées, « AVANCÉ », l'interrupteur.
    const float switchW = advanced_.width(), labelW = spacedWidth(c, advancedLabel_, v::TextStyle::Strong, 0.88f);
    const bool hidden = hiddenCount_ > 0;
    float hiddenW = hidden ? 6.0f + 3.0f + c.textWidth(hiddenText_.c_str(), v::TextStyle::Label) : 0.0f;
    const float switchX = rightX + rightW - switchW;
    lay_.modeLabelX = switchX - 8.0f - labelW;
    advanced_.frame = {switchX, hc - 0.5f * kSwitchHeight, switchW, kSwitchHeight};
    // Retouches du module, entre les deux (space-between) ; à l'étroit, leur texte se réduit au losange et au nombre.
    const bool retouched = retouchHint_->visible();
    const float buttonW = revertModule_.preferredWidth(c);
    float retTextW = retouched ? c.textWidth(retouchText_.c_str(), v::TextStyle::Strong) : 0.0f;
    const float powerRight = rightX + 43.0f;
    const auto modeLeft = [&] { return lay_.modeLabelX - (hiddenW > 0.0f ? 8.0f + hiddenW : 0.0f); };
    if (retouched && 12.0f + retTextW + 8.0f + buttonW + 20.0f > modeLeft() - powerRight) {
        hiddenW = 0.0f;  // d'abord le compte des retouches cachées (la bulle des retouches les liste aussi)
    }
    hiddenHint_->setVisible(hidden && hiddenW > 0.0f);
    lay_.hiddenX = modeLeft();
    hiddenHint_->frame = {lay_.hiddenX, hc - 9.0f, hiddenW, 18.0f};
    if (retouched) {
        const float retW = 12.0f + retTextW + 8.0f + buttonW;
        const float free = modeLeft() - powerRight;
        const float x = free >= retW + 20.0f ? powerRight + 0.5f * (free - retW) : powerRight + 10.0f;
        lay_.retouchX = std::round(x);
        retouchHint_->frame = {lay_.retouchX, hc - 9.0f, 12.0f + retTextW, 18.0f};
        revertModule_.frame = {lay_.retouchX + 12.0f + retTextW + 8.0f, hc - 15.0f, buttonW, 30.0f};
    }

    // Corps : l'écran à gauche, les réglages à droite, chacun dans sa colonne ; étroit, l'écran au-dessus des réglages,
    // et tout le corps défile.
    const float bodyTop = iy + headH + 10.0f, bodyH = std::max(40.0f, ib - bodyTop);
    lay_.viewport = narrow ? v::Rect{ix, bodyTop, iw, bodyH} : v::Rect{rightX, bodyTop, rightW, bodyH};
    const v::Rect& vp = lay_.viewport;
    const auto place = [&](float offset, float scrollbar) {
        // Retourne la hauteur du contenu.
        const float contentW = vp.w - scrollbar;
        if (!narrow) {
            lay_.screen = {ix, bodyTop, leftW, bodyH};
            return layoutCards(c, vp.x + 3.0f, vp.y - offset, contentW - 6.0f);
        }
        const float cardsH = layoutCards(c, vp.x + 3.0f, -10000.0f, contentW - 6.0f);  // mesure
        const float screenH = std::max(220.0f, vp.h - cardsH - 16.0f);
        lay_.screen = {vp.x, vp.y - offset, contentW, screenH};
        layoutCards(c, vp.x + 3.0f, vp.y - offset + screenH + 16.0f, contentW - 6.0f);
        return screenH + 16.0f + cardsH;
    };
    float contentH = place(0.0f, 0.0f);
    float bar = 0.0f;
    if (contentH > vp.h + 0.5f) {
        bar = v::ScrollBar::kWidth;
        contentH = place(0.0f, bar);
    }
    const float maxOffset = std::max(0.0f, contentH - vp.h);
    scrollOffset_ = std::clamp(scrollOffset_, 0.0f, maxOffset);
    if (scrollOffset_ > 0.0f) place(scrollOffset_, bar);
    lay_.contentHeight = contentH;
    scroll_.frame = {vp.x + vp.w - v::ScrollBar::kWidth, vp.y, v::ScrollBar::kWidth, vp.h};
    scroll_.setRange(contentH, vp.h, scrollOffset_);
    scroll_.setVisible(maxOffset > 0.0f);
    for (auto& item : items_) item->control().clip = vp;
    if (carrier_) carrier_->clip = vp;
}

float PluginWindow::layoutCards(v::Canvas& c, float x, float y, float width) {
    // Cartes empilées (18 px entre elles) ; dans une carte, le titre, puis les réglages en rangées qui se replient
    // (flex-wrap : 6 px entre deux cellules, 14 px entre deux rangées, l'espace restant réparti autour de chacune).
    const auto flow = [&c](std::vector<Item*>& cells, float fx, float fy, float fw) {
        std::vector<std::vector<Item*>> rows(1);
        float rowW = 0.0f;
        for (Item* cell : cells) {
            const float w = cell->notes ? fw : cell->width(c);
            if (!rows.back().empty() && rowW + kCellGap + w > fw) {
                rows.emplace_back();
                rowW = 0.0f;
            }
            rowW += (rows.back().empty() ? 0.0f : kCellGap) + w;
            rows.back().push_back(cell);
        }
        float ry = fy;
        for (const auto& row : rows) {
            if (row.empty()) continue;
            float sum = 0.0f, rowH = 0.0f;
            for (Item* cell : row) {
                sum += cell->notes ? fw : cell->width(c);
                rowH = std::max(rowH, cell->height());
            }
            const float space = std::max(0.0f, fw - sum - kCellGap * static_cast<float>(row.size() - 1)) / static_cast<float>(row.size());
            float px = fx + 0.5f * space;
            for (Item* cell : row) {
                const float w = cell->notes ? fw : cell->width(c);
                cell->box = {std::round(px), std::round(ry), w, cell->height()};
                px += w + kCellGap + space;
            }
            ry += rowH + kRowGap;
        }
        return cells.empty() ? 0.0f : ry - kRowGap - fy;
    };

    const bool ring = carrier_ != nullptr;
    float cursor = y;
    for (std::size_t k = 0; k < cards_.size(); ++k) {
        Card& card = cards_[k];
        const float inner = width - 2 * kCardPadX, cx = x + kCardPadX;
        card.titleHeight = 26.0f;
        card.titleRight = cx + spacedWidth(c, card.title, v::TextStyle::Caps, 1.05f);
        if (ring && k == 0) {
            const float selectorW = carrier_->preferredWidth(c);
            card.titleHeight = v::Selector::kHeight;
            carrier_->frame = {x + width - kCardPadX - selectorW, cursor + kCardPadTop, selectorW, v::Selector::kHeight};
        }
        const float rowY = cursor + kCardPadTop + card.titleHeight + kTitleGap;
        std::vector<Item*> cells;
        for (auto& item : items_)
            if (item->card == static_cast<int>(k) && !item->sharesPrevious) cells.push_back(item.get());
        float contentH = 0.0f;
        if (ring && k == 1) {
            // La forme de la porteuse : son écran (104 à 132 px) à gauche, ses trois petits potards à droite.
            const float shapeW = inner >= 132.0f + 10.0f + 3 * 64.0f + 12.0f ? 132.0f : 104.0f;
            const float knobsH = v::Knob::columnHeight(v::Knob::Size::S, true), rowH = std::max(92.0f, knobsH);
            lay_.shape = {cx, rowY + 0.5f * (rowH - 92.0f), shapeW, 92.0f};
            flow(cells, cx + shapeW + 10.0f, rowY + 0.5f * (rowH - knobsH), inner - shapeW - 10.0f);
            contentH = rowH;
        } else {
            contentH = flow(cells, cx, rowY, inner);
        }
        card.box = {x, cursor, width, kCardPadTop + card.titleHeight + kTitleGap + contentH + kCardPadBottom};
        cursor += card.box.h + kCardGap;
    }
    for (std::size_t i = 1; i < items_.size(); ++i)
        if (items_[i]->sharesPrevious) items_[i]->box = items_[i - 1]->box;

    // Les commandes dans leurs cellules.
    for (auto& item : items_) {
        const v::Rect& b = item->box;
        if (item->knob) {
            item->knob->setSize(item->size);
            item->knob->setTight(item->tight);
            item->knob->frame = b;
        } else if (item->toggle) {
            const float w = item->toggle->width();
            item->toggle->frame = {b.x + std::round(0.5f * (b.w - w)), b.y + kToggleLabel + 10.0f, w, kSwitchHeight};
        } else {
            item->notes->frame = {b.x, b.y + 26.0f + kTitleGap, b.w, v::NotePicker::kHeight};
        }
    }
    return cards_.empty() ? 0.0f : cursor - kCardGap - y;
}

float PluginWindow::notchShown() const {
    if (notchTime_ < 0.0) return lay_.notchTarget;
    const double eased = emphasized(notchTime_ / kNotchSeconds);
    return static_cast<float>(notchFrom_ + (lay_.notchTarget - notchFrom_) * eased);
}

// --- Dessin ------------------------------------------------------------------------------------------------------------

void PluginWindow::draw(v::Canvas& c, float width, float height, float scale) {
    layout(c, width, height);

    // Marque : le monogramme (26 px de haut) et le nom en capitales espacées.
    const float cy = lay_.barCenter;
    if (brandArt_.prepare({lay_.monogramX - 2.0f, cy - 15.0f, 26.0f, 30.0f}, scale, "kb")) {
        const v::Point o = brandArt_.origin();
        v::Painter p(brandArt_.image(), scale);
        v::paintMonogram(p, lay_.monogramX - o.x, cy - 13.0f - o.y, 26.0f, {1, 1, 1, 1});
    }
    brandArt_.draw(c);
    if (lay_.word) spaced(c, lay_.wordX, cy, word_, ink(m::kChromeText), v::Align::Left, v::TextStyle::Body, 3.12f);
    if (lay_.separators)
        for (const float x : lay_.separator) {
            c.fillRect(x, cy - 11.0f, 1.0f, 22.0f, {0, 0, 0, 115});
            c.fillRect(x + 1.0f, cy - 11.0f, 1.0f, 22.0f, {255, 255, 255, 15});
        }

    drawWire(c, scale);
    drawEditor(c, scale);

    // Réglages rapides, sur le boîtier (encres du cadre) : nom en capitales espacées et valeur au-dessus du curseur,
    // graduation dessous (bornes, et le zéro à sa place sur la course de la calotte). Ce qui n'a pas la place de
    // s'écrire sans toucher son voisin est omis : le nom, puis le zéro de la graduation.
    for (auto& q : quick_) {
        const v::Rect f = q->slider.frame;
        const float valueW = c.textWidth(q->value.c_str(), v::TextStyle::Value);
        if (spacedWidth(c, q->label, v::TextStyle::Caps, 1.2f) <= f.w - valueW - 10.0f)
            spaced(c, f.x, lay_.quickHeadY, q->label, ink(m::kChromeText2), v::Align::Left, v::TextStyle::Caps, 1.2f);
        c.text(f.x + f.w, lay_.quickHeadY, q->value.c_str(), ink(m::kChromeText), v::Align::Right, v::TextStyle::Value);
        if (!lay_.quickScale) continue;
        const float sy = f.y + f.h + 10.0f;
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

    // Pied : la latence exacte et la charge, à droite.
    const float fy = lay_.footY + 16.0f;
    float fx = width - 16.0f;
    for (const auto& [label, value] : {std::pair<const std::string*, const std::string*>{&cpuLabel_, &cpuText_}, {&latencyLabel_, &latencyText_}}) {
        c.text(fx, fy, value->c_str(), ink(m::kChromeText2), v::Align::Right, v::TextStyle::Strong);
        fx -= c.textWidth(value->c_str(), v::TextStyle::Strong) + 4.0f;
        c.text(fx, fy, label->c_str(), ink(m::kChromeText3), v::Align::Right, v::TextStyle::Label);
        fx -= c.textWidth(label->c_str(), v::TextStyle::Label) + 14.0f;
    }

    surface_.drawControls(c, scale, nullptr, drawerBack_.get());
    drawFades(c, scale);
    surface_.drawControls(c, scale, drawerBack_.get(), sheet_.get());  // le tiroir, sur tout le reste
    drawToast(c, width, height, scale);
    surface_.drawControls(c, scale, sheet_.get(), nullptr);  // la fiche des paramètres, sur le tiroir
    surface_.drawOverlays(c, width, height, scale);
}

void PluginWindow::drawWire(v::Canvas& c, float scale) {
    const std::vector<v::Point>& points = lay_.wire;
    if (points.size() < 2) return;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (const v::Point& p : points) {
        x0 = std::min(x0, p.x);
        y0 = std::min(y0, p.y);
        x1 = std::max(x1, p.x);
        y1 = std::max(y1, p.y);
    }
    // Le câble, fixe : un liseré clair dessous, la gorge sombre.
    const std::string key = keyOf("%.2f %.2f %.2f %.2f %.2f %.2f", static_cast<double>(points.front().x), static_cast<double>(points.front().y),
                                  static_cast<double>(points.back().x), static_cast<double>(points.back().y), static_cast<double>(y1),
                                  static_cast<double>(x1 - x0));
    if (wireArt_.prepare({x0 - 8.0f, y0 - 8.0f, x1 - x0 + 16.0f, y1 - y0 + 18.0f}, scale, key)) {
        const v::Point o = wireArt_.origin();
        std::vector<v::Point> edge, groove;
        for (const v::Point& p : points) {
            edge.push_back({p.x - o.x, p.y - o.y + 1.0f});
            groove.push_back({p.x - o.x, p.y - o.y});
        }
        v::Painter painter(wireArt_.image(), scale);
        painter.stroke(edge, 7.0f, {1, 1, 1, 0.07f});
        painter.stroke(groove, 5.0f, hex(0x07080A));
    }
    wireArt_.draw(c);
    // Son âme s'éclaire avec le niveau d'entrée (comme le voyant de la prise), avec un halo.
    const float signal = in_.signal() * 0.8f;
    c.polyline(points.data(), points.size(), ink(m::kLedStop, 0.35f * signal), 4.0f);
    c.polyline(points.data(), points.size(), ink(m::kLedStart, signal), 1.4f);
}

void PluginWindow::drawEditor(v::Canvas& c, float scale) {
    const m::Tokens t = light_ ? m::Tokens::light() : m::Tokens::dark();
    const v::Rect& pn = lay_.panel;

    // Le panneau (matière, grain), repeint seulement si sa taille, la densité ou le thème changent.
    if (panelArt_.prepare({pn.x - 40.0f, pn.y - 20.0f, pn.w + 80.0f, pn.h + 70.0f}, scale,
                          keyOf("%.2f %.2f %d", static_cast<double>(pn.w), static_cast<double>(pn.h), light_ ? 1 : 0))) {
        const v::Point o = panelArt_.origin();
        v::Painter(panelArt_.image(), scale, &m::grain()).box(m::modulePanel(pn.x - o.x, pn.y - o.y, pn.w, pn.h, t));
    }
    panelArt_.draw(c);

    // L'encoche : un triangle de la couleur du haut du panneau (un rien plus clair), liseré clair au-dessus.
    if (lay_.notch) {
        const float nx = notchShown();
        if (notchArt_.prepare({nx - 14.0f, pn.y - 12.0f, 28.0f, 18.0f}, scale, keyOf("%.3f %d", static_cast<double>(nx), light_ ? 1 : 0))) {
            const v::Point o = notchArt_.origin();
            const float ax = nx - o.x, by = pn.y - o.y;
            const v::Rgba top{std::min(1.0f, t.panelTop.r * 1.125f), std::min(1.0f, t.panelTop.g * 1.125f), std::min(1.0f, t.panelTop.b * 1.125f), 1.0f};
            v::Painter p(notchArt_.image(), scale);
            p.polygon({{ax - 10.0f, by + 1.0f}, {ax + 10.0f, by + 1.0f}, {ax, by - 9.0f}}, {1, 1, 1, 0.2f});
            p.polygon({{ax - 10.0f, by + 2.0f}, {ax + 10.0f, by + 2.0f}, {ax, by - 8.0f}}, top);
        }
        notchArt_.draw(c);
    }

    // En-tête : icône, nom, phrase ; retouches ; mode avancé.
    const kbve::ModuleInfo& module = selected();
    const v::Color text = ink(t.text), text2 = ink(t.text2), text3 = ink(t.text3);
    if (iconArt_.prepare({lay_.iconX - 2.0f, lay_.iconY - 2.0f, 32.0f, 32.0f}, scale, keyOf("%s %d", module.id, light_ ? 1 : 0))) {
        const v::Point o = iconArt_.origin();
        v::Painter p(iconArt_.image(), scale);
        v::paintIcon(p, v::moduleIcon(module.id), lay_.iconX - o.x, lay_.iconY - o.y, 28.0f, t.text);
    }
    iconArt_.draw(c);
    c.text(lay_.titleX, lay_.titleY, module.name, text, v::Align::Left, v::TextStyle::Heading);
    for (std::size_t i = 0; i < lay_.description.size(); ++i)
        c.text(lay_.titleX, lay_.descriptionY + 16.2f * static_cast<float>(i), lay_.description[i].c_str(), text2, v::Align::Left, v::TextStyle::Body);
    const float hc = lay_.headCenter;
    if (retouchHint_->visible()) {
        diamond(c, lay_.retouchX + 3.0f, hc, 6.0f, text2);
        c.text(lay_.retouchX + 12.0f, hc, retouchText_.c_str(), text2, v::Align::Left, v::TextStyle::Strong);
    }
    if (hiddenHint_->visible()) {
        diamond(c, lay_.hiddenX + 3.0f, hc, 6.0f, text2);
        c.text(lay_.hiddenX + 9.0f, hc, hiddenText_.c_str(), text2, v::Align::Left, v::TextStyle::Label);
    }
    spaced(c, lay_.modeLabelX, hc, advancedLabel_, controller_.window.advanced ? text : text3, v::Align::Left, v::TextStyle::Strong, 0.88f);

    drawScreen(c, scale);
    drawCards(c, scale);
}

void PluginWindow::drawScreen(v::Canvas& c, float scale) {
    // L'écran du module, posé dans sa lunette, sous son verre : en haut, la voix qui entre, en direct ; dessous, ce que
    // montre le module. Celui du modulateur en anneau : un extrait au ralenti, la voix et sa porteuse, puis le
    // résultat. Celui de la hauteur : la hauteur de la voix qui entre et celle qu'il produit, au temps de la bande.
    // Ceux du compresseur et du de-esser : ce qu'ils reçoivent et ce qu'ils rendent, et leur gain, au temps de la bande.
    // Ceux du coupe-bas, du filtre de bande et du résonateur : leur courbe en fréquence, sur la voix qui entre et ce
    // qu'ils en font. Ceux de la saturation et du bitcrusher : leur courbe de transfert et un extrait de la voix. Ceux
    // de l'écho et de la réverbération : ce que devient un son bref, et la fin de la dernière phrase.
    const m::Tokens t = light_ ? m::Tokens::light() : m::Tokens::dark();
    const v::Rect s = lay_.screen;
    const v::Rect& vp = lay_.viewport;
    if (lay_.narrow) {
        if (s.y > vp.y + vp.h || s.y + s.h < vp.y) return;
        c.clip(vp.x, vp.y, vp.w, vp.h);
    }
    const bool ring = ringShown(), pitch = pitchShown(), dynamics = dynamicsShown(), response = responseShown(), shaped = shapeShown();
    const bool tail = tailShown();
    const bool deEsser = dynamics && dynamics_.kind() == v::DynamicsScreen::Kind::DeEsser;
    const v::ResponseScreen::Kind responseKind = response_.kind();
    const std::string& responseTag = responseKind == v::ResponseScreen::Kind::LowCut ? lowCutKind_
                                     : responseKind == v::ResponseScreen::Kind::Band ? bandKind_
                                                                                     : resonatorKind_;
    const std::string& kind = ring       ? ringKind_
                              : pitch    ? pitchKind_
                              : dynamics ? (deEsser ? deEsserKind_ : compressorKind_)
                              : response ? responseTag
                              : shaped   ? (shape_.kind() == v::ShapeScreen::Kind::Bitcrusher ? bitcrusherKind_ : saturatorKind_)
                              : tail_.kind() == v::TailScreen::Kind::Reverb ? reverbKind_
                                                                            : delayKind_;
    // Étiquette de droite : le ralenti du modulateur en anneau ; « figé » quand l'écran ne bouge plus.
    const std::string* motion = surface_.reducedMotion() ? &frozenTag_ : ring ? &ringSlow_ : nullptr;
    const float tagW = spacedWidth(c, kind, v::TextStyle::Tiny, 1.14f) + 12.0f;
    const float tagX = s.x + 6.0f + 12.0f, tagY = s.y + 6.0f + 8.0f;
    const float motionW = motion != nullptr ? spacedWidth(c, *motion, v::TextStyle::Tiny, 1.14f) + 12.0f : 0.0f;
    const float motionX = s.x + s.w - 6.0f - 12.0f - motionW;
    if (screenArt_.prepare({s.x - 20.0f, s.y - 20.0f, s.w + 40.0f, s.h + 40.0f}, scale,
                           keyOf("%.2f %.2f %d %.2f %.2f", static_cast<double>(s.w), static_cast<double>(s.h), light_ ? 1 : 0, static_cast<double>(tagW),
                                 static_cast<double>(motionW)))) {
        const v::Point o = screenArt_.origin();
        v::Painter p(screenArt_.image(), scale, &m::grain());
        p.box(m::plate(s.x - o.x, s.y - o.y, s.w, s.h, t, true));
        p.box(m::screen(s.x + 6.0f - o.x, s.y + 6.0f - o.y, s.w - 12.0f, s.h - 12.0f, true));
        p.box(tagBox(tagX - o.x, tagY - o.y, tagW, 16.0f, hex(0x3A404A)));
        if (motionW > 0.0f) p.box(tagBox(motionX - o.x, tagY - o.y, motionW, 16.0f, hex(0x3A404A)));
    }
    screenArt_.draw(c);
    const v::Color kindInk = ink(hex(0x8C929B));
    spaced(c, tagX + 6.0f, tagY + 8.0f, kind, kindInk, v::Align::Left, v::TextStyle::Tiny, 1.14f);

    // Message centré sous l'en-tête : un titre, quelques lignes.
    const auto message = [&](const std::string& title, const std::string& body, float top, float bottom) {
        const float maxW = std::min(340.0f, s.w - 12.0f - 36.0f);
        const std::vector<std::string> lines = wrap(c, body, maxW, v::TextStyle::Body, 4);
        const float blockH = 17.0f + 4.0f + 17.0f * static_cast<float>(lines.size());
        const float ty = std::round(0.5f * (top + bottom) - 0.5f * blockH), cx = s.x + 0.5f * s.w;
        c.text(cx, ty + 8.5f, title.c_str(), ink(hex(0xC9CED6)), v::Align::Center, v::TextStyle::Value);
        for (std::size_t i = 0; i < lines.size(); ++i)
            c.text(cx, ty + 21.0f + 8.5f + 17.0f * static_cast<float>(i), lines[i].c_str(), kindInk, v::Align::Center, v::TextStyle::Body);
    };

    if (motion != nullptr) spaced(c, motionX + 6.0f, tagY + 8.0f, *motion, kindInk, v::Align::Left, v::TextStyle::Tiny, 1.14f);

    // En-tête, entre les étiquettes. Anneau : la porteuse (fixe, ou multiple de la voix et sa fréquence du moment).
    // Hauteur : ses réglages en quelques mots ; compresseur et de-esser : leurs mesures. Autant de mesures qu'il en
    // tient, jamais coupées.
    std::string readout;
    std::vector<std::string> items;
    if (ring) {
        const kbve::RingModulatorParams& r = values_.ringModulator;
        const kbve::Parameter* frequency = kbve::findParameter("ringmod.frequency");
        const kbve::Parameter* track = kbve::findParameter("ringmod.track");
        if (r.trackRatio > 0.0) {
            const double hz = scope_.carrierHz();
            readout = fill(ringTrack_, format(*track, r.trackRatio), hz > 0.0 ? format(*frequency, hz) : std::string("\xE2\x80\x94"));
        } else {
            readout = fill(ringFixed_, format(*frequency, r.frequencyHz));
        }
    } else if (pitch) {
        for (const v::Metric& metric : pitch_.model().metrics(ViewTexts::instance().pitch())) items.push_back(metric.label + " " + metric.value);
    } else if (dynamics) {
        items = dynamicsMetrics();
    } else if (response) {
        items = responseMetrics();
    } else if (shaped) {
        items = shapeMetrics();
    } else if (tail) {
        items = tailMetrics();
    }
    const float readoutRight = motionW > 0.0f ? motionX - 10.0f : s.x + s.w - 6.0f - 12.0f, readoutLeft = tagX + tagW + 10.0f;
    for (const std::string& item : items) {
        std::string next = readout.empty() ? item : readout + "  \xC2\xB7  " + item;
        if (c.textWidth(next.c_str(), v::TextStyle::Strong) > readoutRight - readoutLeft) break;
        readout = std::move(next);
    }
    if (!readout.empty() && readoutRight - readoutLeft > 24.0f)
        c.text(readoutRight, tagY + 8.0f, fit(c, readout, readoutRight - readoutLeft, v::TextStyle::Strong).c_str(), ink(hex(0xE4E9EE)),
               v::Align::Right, v::TextStyle::Strong);

    // Après un geste (sur un module qui a son écran), la phrase qui l'explique, posée sur
    // la bande en direct, que les réglages ne changent jamais ; elle s'efface ensuite.
    std::string said;
    float explained = 0.0f;
    if (pitch && pitch_.model().emphasis() > 0.0) {
        said = pitch_.model().explanation(ViewTexts::instance().pitch());
        explained = static_cast<float>(pitch_.model().emphasis());
    } else if (dynamics && dynamics_.emphasis() > 0.0) {
        said = explanation(dynamics_.focus());
        explained = static_cast<float>(dynamics_.emphasis());
    } else if (response && response_.emphasis() > 0.0) {
        said = explanation(response_.focus());
        explained = static_cast<float>(response_.emphasis());
    } else if (shaped && shape_.emphasis() > 0.0) {
        said = explanation(shape_.focus());
        explained = static_cast<float>(shape_.emphasis());
    } else if (tail && tail_.emphasis() > 0.0) {
        said = explanation(tail_.focus());
        explained = static_cast<float>(tail_.emphasis());
    }

    // La bande en direct, puis le plan du module, découpés à l'écran (et à la zone qui défile). Anneau : le zoom et
    // ses deux plans, et sur la bande le repère de l'extrait montré en grand. Hauteur : son plan, au temps de la bande.
    const float top = tagY + 16.0f + 8.0f, bottom = s.y + s.h - 6.0f;
    const v::Rect plot{s.x + 6.0f, top, s.w - 12.0f, bottom - top};
    const float bandH = std::round(std::clamp(0.2f * plot.h, 44.0f, 64.0f));
    const v::Rect live{plot.x, plot.y, plot.w, bandH};
    const v::Rect below{plot.x, plot.y + bandH + 4.0f, plot.w, plot.h - bandH - 4.0f};
    float clipTop = plot.y, clipBottom = plot.y + plot.h;
    if (lay_.narrow) {
        clipTop = std::max(clipTop, vp.y);
        clipBottom = std::min(clipBottom, vp.y + vp.h);
    }
    if (clipBottom > clipTop) {
        c.clip(plot.x, clipTop, plot.w, clipBottom - clipTop);
        band_.draw(c, live, liveLabel_);
        c.line({plot.x, below.y + 0.5f}, {plot.x + plot.w, below.y + 0.5f}, ink(hex(0x20242A)), 1.0f);
        if (ring) {
            scope_.draw(c, below, ringLabels_, !values_.ringModulatorEnabled);
            if (scope_.hasVoice()) {
                const long long shown = scope_.shownIndex();
                band_.drawMarker(c, live, shadow_.streamIndex(shown), shadow_.streamIndex(shown + static_cast<long long>(scope_.windowSamples())),
                                 static_cast<float>(scope_.opacity()));
            }
        } else if (pitch) {
            pitch_.draw(c, below, band_, pitchLabels_, ViewTexts::instance().pitch());
        } else if (dynamics) {
            dynamics_.draw(c, below, band_, dynamicsLabels_);
        } else if (response) {
            response_.draw(c, below, responseLabels_);
        } else if (shaped) {
            // L'extrait montré en grand a son repère sur la bande.
            shape_.draw(c, below, shapeLabels_);
            long long from = 0, to = 0;
            if (shape_.extractSpan(shadow_, from, to)) band_.drawMarker(c, live, from, to, static_cast<float>(shape_.opacity()));
        } else if (tail) {
            tail_.draw(c, below, tailLabels_);
            long long from = 0, to = 0;
            if (tail_.extractSpan(shadow_, from, to)) band_.drawMarker(c, live, from, to, static_cast<float>(tail_.opacity()));
        }
        if (!said.empty()) {
            const float maxW = std::min(live.w - 24.0f, 480.0f);
            const std::vector<std::string> lines = wrap(c, said, maxW - 20.0f, v::TextStyle::Body, 2);
            float widest = 0.0f;
            for (const std::string& line : lines) widest = std::max(widest, c.textWidth(line.c_str(), v::TextStyle::Body));
            const float lineH = 16.0f, boxW = std::round(widest + 20.0f), boxH = lineH * static_cast<float>(lines.size()) + 10.0f;
            const float boxX = std::round(live.x + 0.5f * (live.w - boxW)), boxY = std::round(live.y + 0.5f * (live.h - boxH));
            pill(c, boxX, boxY, boxW, boxH, 5.0f, v::Color{13, 15, 18, static_cast<std::uint8_t>(std::lround(225.0f * explained))});
            for (std::size_t i = 0; i < lines.size(); ++i)
                c.text(live.x + 0.5f * live.w, boxY + 5.0f + lineH * (static_cast<float>(i) + 0.5f), lines[i].c_str(), ink(hex(0xE4E9EE), explained),
                       v::Align::Center, v::TextStyle::Body);
        }
        if (lay_.narrow) c.clip(vp.x, vp.y, vp.w, vp.h);
        else c.resetClip();
    }
    if (ring) {
        if (!scope_.hasVoice()) message(ringWaiting_, ringWaitingBody_, below.y, below.y + below.h);
    } else if (pitch) {
        if (!pitch_.hasVoice()) message(pitchWaiting_, pitchWaitingBody_, below.y, below.y + below.h);
    } else if (dynamics) {
        if (!dynamics_.hasVoice()) message(waiting_, deEsser ? deEsserWaitingBody_ : compressorWaitingBody_, below.y, below.y + below.h);
    }
    // Les autres courbes se lisent sans voix : pas de message d'attente (leurs extraits ont le leur).

    // Le verre, par-dessus tout ce qui s'affiche (::before de la maquette).
    if (glassArt_.prepare({s.x, s.y, s.w, s.h}, scale, keyOf("%.2f %.2f", static_cast<double>(s.w), static_cast<double>(s.h)))) {
        const v::Point o = glassArt_.origin();
        v::Painter(glassArt_.image(), scale).box(m::screenGlass(s.x + 6.0f - o.x, s.y + 6.0f - o.y, s.w - 12.0f, s.h - 12.0f));
    }
    glassArt_.draw(c);
    if (lay_.narrow) c.resetClip();
}

void PluginWindow::drawCards(v::Canvas& c, float scale) {
    const m::Tokens t = light_ ? m::Tokens::light() : m::Tokens::dark();
    const v::Rect& vp = lay_.viewport;
    const v::Rect& pn = lay_.panel;
    const v::Color text = ink(t.text), text3 = ink(t.text3);
    c.clip(vp.x, vp.y, vp.w, vp.h);
    cardArts_.resize(cards_.size());
    for (std::size_t k = 0; k < cards_.size(); ++k) {
        const Card& card = cards_[k];
        const v::Rect& b = card.box;
        if (b.y > vp.y + vp.h || b.y + b.h < vp.y) continue;
        const float titleY = b.y + kCardPadTop + 0.5f * card.titleHeight;
        const float kindW = card.kind.empty() ? 0.0f : spacedWidth(c, card.kind, v::TextStyle::Tiny, 0.9f) + 10.0f;
        // Sa couleur dépend de sa place sur le panneau : celle du repos (sans défilement), pour ne pas la repeindre à
        // chaque cran ; elle défile donc avec sa couleur, comme une carte opaque.
        const float rest = b.y + scrollOffset_ - pn.y;
        v::Art& art = cardArts_[k];
        if (art.prepare({b.x - 10.0f, b.y - 10.0f, b.w + 20.0f, b.h + 22.0f}, scale,
                        keyOf("%.2f %.2f %d %.2f %.2f %.2f %.2f", static_cast<double>(b.w), static_cast<double>(b.h), light_ ? 1 : 0,
                              static_cast<double>(kindW), static_cast<double>(card.titleRight - b.x), static_cast<double>(rest),
                              static_cast<double>(pn.h)))) {
            const v::Point o = art.origin();
            v::Painter p(art.image(), scale, &m::grain());
            p.box(m::card(b.x - o.x, b.y - o.y, b.w, b.h, t, b.y - o.y - rest, pn.h));
            if (kindW > 0.0f) p.box(tagBox(card.titleRight + 8.0f - o.x, titleY - 7.5f - o.y, kindW, 15.0f, t.border));
        }
        art.draw(c);
        spaced(c, b.x + kCardPadX, titleY, card.title, text3, v::Align::Left, v::TextStyle::Caps, 1.05f);
        if (kindW > 0.0f) spaced(c, card.titleRight + 8.0f + 5.0f, titleY, card.kind, text3, v::Align::Left, v::TextStyle::Tiny, 0.9f);
    }

    // Libellés des interrupteurs (losange s'ils sont retouchés) et titre des notes permises.
    for (auto& item : items_) {
        const v::Rect& b = item->box;
        if (b.y > vp.y + vp.h || b.y + b.h < vp.y) continue;
        const kbve::Parameter& p = *item->parameter;
        const bool modified = p.get(values_) != p.get(reference_);
        if (item->toggle) {
            const float y = b.y + kToggleLabel - 6.3f, cx = b.x + 0.5f * b.w;
            const float half = 0.5f * c.textWidth(item->label.c_str(), v::TextStyle::Strong);
            c.text(cx, y, item->label.c_str(), ink(t.text2), v::Align::Center, v::TextStyle::Strong);
            if (modified) diamond(c, cx + half + 8.0f, y - 2.0f, 6.0f, text);
        } else if (item->notes) {
            spaced(c, b.x, b.y + 13.0f, notesTitle_, text3, v::Align::Left, v::TextStyle::Caps, 1.05f);
        }
    }

    // La forme de la porteuse : une période, sur son petit écran.
    if (carrier_ && cards_.size() > 1) {
        const v::Rect& s = lay_.shape;
        if (shapeArt_.prepare({s.x - 12.0f, s.y - 12.0f, s.w + 24.0f, s.h + 26.0f}, scale,
                              keyOf("%.2f %.2f %d", static_cast<double>(s.w), static_cast<double>(s.h), light_ ? 1 : 0))) {
            const v::Point o = shapeArt_.origin();
            v::Painter p(shapeArt_.image(), scale, &m::grain());
            p.box(m::plate(s.x - o.x, s.y - o.y, s.w, s.h, t, false));
            p.box(m::screen(s.x + 4.0f - o.x, s.y + 4.0f - o.y, s.w - 8.0f, s.h - 8.0f, false));
        }
        shapeArt_.draw(c);
        const v::Rect plot{s.x + 4.0f, s.y + 4.0f, s.w - 8.0f, s.h - 8.0f};
        const float top = std::max(plot.y, vp.y), bottom = std::min(plot.y + plot.h, vp.y + vp.h);
        if (bottom > top) {
            c.clip(plot.x, top, plot.w, bottom - top);
            v::RingScope::drawShape(c, plot, values_.ringModulator, !values_.ringModulatorEnabled);
            c.clip(vp.x, vp.y, vp.w, vp.h);
        }
        spaced(c, s.x + 4.0f + 6.0f, s.y + 4.0f + 4.0f + 6.0f, shapePeriod_, ink(hex(0x7F868F)), v::Align::Left, v::TextStyle::Tiny, 0.85f);
    }
    c.resetClip();
}

void PluginWindow::drawFades(v::Canvas& c, float scale) {
    // La zone qui défile s'efface vers le haut (un début caché, 24 px) et vers le bas (une suite, 36 px), dans la
    // couleur du panneau à cette hauteur ; la bande de la barre de défilement reste entière.
    const float maxOffset = scroll_.maxOffset();
    if (maxOffset <= 0.0f) return;
    const m::Tokens t = light_ ? m::Tokens::light() : m::Tokens::dark();
    const v::Rect& vp = lay_.viewport;
    const v::Rect& pn = lay_.panel;
    const auto panelAt = [&](float y) { return mix(t.panelTop, t.panelBottom, std::clamp((y - pn.y) / (0.75f * pn.h), 0.0f, 1.0f)); };
    const float w = vp.w - v::ScrollBar::kWidth;
    const auto fade = [&](v::Art& art, float y, float h, bool fromTop) {
        const v::Rgba a = panelAt(y), b = panelAt(y + h);
        v::Rgba clearA = a, clearB = b;
        clearA.a = 0.0f;
        clearB.a = 0.0f;
        if (art.prepare({vp.x, y, w, h}, scale, keyOf("%d %.3f %.3f %d", fromTop ? 1 : 0, static_cast<double>(a.r), static_cast<double>(b.r), light_ ? 1 : 0))) {
            const v::Point o = art.origin();
            v::Box box;
            box.x = vp.x - o.x;
            box.y = y - o.y;
            box.w = w;
            box.h = h;
            box.background = fromTop ? v::Gradient::linear(180.0f, {{a, 0.0f}, {clearB, 1.0f}}) : v::Gradient::linear(180.0f, {{clearA, 0.0f}, {b, 1.0f}});
            v::Painter(art.image(), scale).box(box);
        }
        art.draw(c);
    };
    if (scrollOffset_ > 0.5f) fade(fadeTopArt_, vp.y, 24.0f, true);
    if (scrollOffset_ < maxOffset - 0.5f) fade(fadeBottomArt_, vp.y + vp.h - 36.0f, 36.0f, false);
}


// --- Bibliothèque ------------------------------------------------------------------------------------------------------

namespace {
std::string say(const char* key, const char* fallback) { return Texts::instance().get(key, fallback); }
}  // namespace

bool PluginWindow::key(const v::KeyEvent& e) {
    if (surface_.editing()) return surface_.key(e);  // une saisie ouverte prend tout, Échap compris
    if (e.key == v::Key::Character) {
        // Les raccourcis de la fenêtre, les seuls (les autres restent au logiciel audio) : Ctrl+Z, Ctrl+Y, Ctrl+Maj+Z, ?.
        char32_t ch = e.character;
        if (ch >= U'A' && ch <= U'Z') ch = ch - U'A' + U'a';
        if (ch == 0x1A) ch = U'z';  // Ctrl+Z, Ctrl+Y rendus en caractères de contrôle
        if (ch == 0x19) ch = U'y';
        if (e.modifiers.control && !e.modifiers.alt) {
            if (ch == U'z' && !e.modifiers.shift) {
                undo();
                return true;
            }
            if (ch == U'y' || (ch == U'z' && e.modifiers.shift)) {
                redo();
                return true;
            }
            return false;
        }
        if (ch == U'?') {
            openSettings(true);
            return true;
        }
        return false;  // hors saisie, les autres caractères restent au logiciel audio
    }
    if (surface_.key(e)) return true;
    if (e.key == v::Key::Escape) {  // la fiche d'abord, puis le tiroir
        if (sheetOpen_) {
            openSettings(false);
            return true;
        }
        if (lib_.open) {
            openLibrary(false);
            return true;
        }
    }
    return false;
}

float PluginWindow::drawerShown() const {
    const float to = lib_.open ? 1.0f : 0.0f;
    if (lib_.time < 0.0) return to;
    return static_cast<float>(lib_.from + (to - lib_.from) * emphasized(lib_.time / kDrawerSeconds));
}

void PluginWindow::setDrawerVisible(bool visible) {
    for (v::Control* c : std::initializer_list<v::Control*>{drawerBack_.get(), &search_, tabs_.get(), &list_, &listScroll_, &saveAs_, &duplicate_,
                                                            &rename_, &export_, &import_, &delete_})
        c->setVisible(visible);
    const bool naming = visible && lib_.naming != Naming::None;
    name_.setVisible(naming);
    nameOk_.setVisible(naming);
}

void PluginWindow::openLibrary(bool open, bool instant) {
    if (open == lib_.open) return;
    const bool keyboard = surface_.showsFocus();
    lib_.from = drawerShown();
    lib_.open = open;
    lib_.time = instant || surface_.reducedMotion() ? -1.0 : 0.0;
    lib_.armed = false;
    static_cast<DrawerBack&>(*drawerBack_).catching = open;
    if (open) {
        // Il s'ouvre sur l'onglet du preset chargé, la liste montrant ce preset.
        readUsers();
        showTab(controller_.userPreset().empty() ? 0 : 1);
        setDrawerVisible(true);
        surface_.setModal(drawerBack_.get());
        if (keyboard) surface_.focus(search_, true);
    } else {
        closeNaming();
        surface_.setModal(nullptr);
        if (lib_.time < 0.0) setDrawerVisible(false);
        if (keyboard) surface_.focus(library_, true);
    }
    ++revision_;
}

void PluginWindow::showTab(int tab) {
    lib_.tab = std::clamp(tab, 0, 1);
    tabs_->setSelected(lib_.tab);
    lib_.reveal = true;
    ++revision_;
}

void PluginWindow::readUsers() {
    lib_.users.clear();
    if (!controller_.presetsFolder().empty()) lib_.users = kbve::PresetLibrary(controller_.presetsFolder()).list(kbve::presets::klubbotOriginal());
    ++lib_.usersVersion;
}

std::string PluginWindow::currentName() const {
    if (!controller_.userPreset().empty()) return controller_.userPreset();
    const auto& list = kbve::presets::factoryPresets();
    const kbve::presets::FactoryPreset& f = list[static_cast<std::size_t>(std::clamp(program_, 0, static_cast<int>(list.size()) - 1))];
    return Texts::instance().get(std::string("Preset.Name.") + f.id, f.name);
}

void PluginWindow::syncLibrary(int retouches) {
    const Texts& texts = Texts::instance();
    const std::string& user = controller_.userPreset();
    const bool mine = !user.empty();
    if (user != lib_.lastUser) {  // un autre preset chargé : la suppression armée retombe
        lib_.lastUser = user;
        lib_.armed = false;
    }

    // Touche Enregistrer de la barre du haut.
    save_.setTip({mine ? (retouches > 0 ? say("Ui.Save.User", "Save this preset") : say("Ui.Save.UpToDate", "Nothing to save: the preset is up to date"))
                       : say("Ui.Save.Factory", "Save to My presets (a factory preset is never overwritten)"),
                  "", {}});

    // Actions du tiroir, selon le preset chargé.
    saveAs_.setText(mine ? libSave_ : libSaveAs_);
    saveAs_.setEnabled(!mine || retouches > 0);
    saveAs_.setTip({saveAs_.text(), mine ? libSaveUserHelp_ : libSaveFactoryHelp_, {}});
    rename_.setEnabled(mine);
    rename_.setTip({rename_.text(), mine ? libRenameHelp_ : libRenameFactory_, {}});
    const bool armed = mine && lib_.armed;
    delete_.setEnabled(mine);
    delete_.setArmed(armed);
    delete_.setText(armed ? libDeleteConfirm_ : libDelete_);
    delete_.setTip({libDelete_, mine ? libDeleteHelp_ : libDeleteFactory_, {}});
    export_.setEnabled(static_cast<bool>(chooseSaveFile));
    export_.setTip({export_.text(), chooseSaveFile ? libExportHelp_ : libNoDialog_, {}});
    import_.setEnabled(static_cast<bool>(chooseOpenFile));
    import_.setTip({import_.text(), chooseOpenFile ? libImportHelp_ : libNoDialog_, {}});

    // La liste, refaite quand ce qu'elle montre change : onglet, recherche, preset chargé, presets personnels.
    const std::string query = folded(search_.text());
    const std::string key = std::to_string(lib_.tab) + "|" + query + "|" + user + "|" + std::to_string(program_) + "|" + std::to_string(lib_.usersVersion);
    if (key == lib_.rowsKey) return;
    lib_.rowsKey = key;
    std::vector<v::PresetList::Row> rows;
    const auto matches = [&query](const std::string& name) { return query.empty() || folded(name).find(query) != std::string::npos; };
    if (lib_.tab == 0) {
        // Les presets d'usine par famille, dans l'ordre des familles ; une famille sans preset trouvé n'a pas de titre.
        const auto& list = kbve::presets::factoryPresets();
        for (const char* family : kbve::presets::presetCategories()) {
            bool titled = false;
            for (std::size_t k = 0; k < list.size(); ++k) {
                if (std::strcmp(list[k].category, family) != 0) continue;
                const std::string name = texts.get(std::string("Preset.Name.") + list[k].id, list[k].name);
                if (!matches(name)) continue;
                if (!titled) {
                    rows.push_back({true, upper(texts.get(std::string("Preset.Category.") + family, family)), {}, false, -1});
                    titled = true;
                }
                rows.push_back({false, name, {name, texts.get(std::string("Preset.Desc.") + list[k].id, ""), {}}, !mine && static_cast<int>(k) == program_,
                                static_cast<int>(k)});
            }
        }
    } else {
        for (std::size_t j = 0; j < lib_.users.size(); ++j) {
            const std::string& name = lib_.users[j].name;
            if (matches(name)) rows.push_back({false, name, {}, mine && sameName(name, user), kUserIds + static_cast<int>(j)});
        }
    }
    list_.setEmptyText(query.empty() && lib_.tab == 1 ? libNoUser_ : libNoMatch_);
    list_.setRows(std::move(rows));
}

void PluginWindow::loadFactoryPreset(int index) {
    index = std::clamp(index, 0, presetCount() - 1);
    lib_.armed = false;
    const kbve::presets::FactoryPreset& f = kbve::presets::factoryPresets()[static_cast<std::size_t>(index)];
    beginGesture(fill(historyPreset_, currentName(), Texts::instance().get(std::string("Preset.Name.") + f.id, f.name)));
    if (index != controller_.model().program) {
        edit(kProgramId, presetNormalized(index));  // le contrôleur oublie le preset personnel
    } else {
        // Le même programme (un preset d'usine retouché, ou quitté pour un preset personnel) : l'hôte pourrait taire un
        // programme qui ne change pas ; ses valeurs passent réglage par réglage.
        controller_.clearUserPreset();
        applyValues(f.make(), nullptr);
    }
    endGesture();
    ++revision_;
}

bool PluginWindow::loadUserPreset(const std::string& name) {
    readUsers();
    for (const kbve::PresetLibrary::Entry& e : lib_.users) {
        if (!sameName(e.name, name)) continue;
        beginGesture(fill(historyPreset_, currentName(), e.name));
        applyValues(e.params, nullptr);
        // La référence : les valeurs telles que l'hôte les a prises (une valeur hors des pas d'un réglage y est ramenée).
        controller_.setUserPreset(e.name, controller_.model().values);
        endGesture();
        lib_.armed = false;
        ++revision_;
        return true;
    }
    return false;
}

void PluginWindow::saveCurrent() {
    const std::string name = controller_.userPreset();
    if (name.empty()) return;
    const kbve::EngineParams values = controller_.model().values;
    if (controller_.presetsFolder().empty() || !kbve::PresetLibrary(controller_.presetsFolder()).save(name, values)) {
        toast(fill(say("Ui.Toast.SaveFailed", "Could not save %s"), name));
        return;
    }
    beginGesture(fill(savedPattern_, name));
    controller_.setUserPreset(name, values);
    endGesture();
    readUsers();
    toast(fill(say("Ui.Toast.Saved", "Saved: %s"), name));
}

void PluginWindow::quickSave() {
    const std::string name = controller_.userPreset();
    if (!name.empty()) {
        if (retouchesOf(nullptr, false) == 0) toast(fill(say("Ui.Toast.UpToDate", "Nothing to save: %s is up to date"), name));
        else saveCurrent();
        return;
    }
    openLibrary(true);
    startNaming(Naming::Save, fill(libPerso_, currentName()));
}

void PluginWindow::startNaming(Naming mode, std::string initial) {
    lib_.naming = mode;
    lib_.armed = false;
    name_.setText(std::move(initial));
    name_.setVisible(true);
    nameOk_.setVisible(true);
    ++revision_;
    name_.open();  // le nom proposé, tout sélectionné : on tape le sien par-dessus
}

void PluginWindow::pressDuplicate() {
    openLibrary(true);
    startNaming(Naming::Duplicate, fill(libCopy_, currentName()));
}

void PluginWindow::pressRename() {
    if (controller_.userPreset().empty()) return;  // un preset d'usine ne se renomme pas
    openLibrary(true);
    startNaming(Naming::Rename, controller_.userPreset());
}

void PluginWindow::closeNaming() {
    if (lib_.naming == Naming::None && !name_.visible()) return;
    const bool focused = surface_.hasFocus(name_) || surface_.hasFocus(nameOk_);
    lib_.naming = Naming::None;
    name_.setVisible(false);
    nameOk_.setVisible(false);
    if (focused && lib_.open) surface_.focus(saveAs_, surface_.showsFocus());
    ++revision_;
}

void PluginWindow::confirmName() {
    const std::string name = kbve::presetfile::cleanName(name_.text());
    if (name.empty() || lib_.naming == Naming::None) return;
    if (controller_.presetsFolder().empty()) {
        toast(fill(say("Ui.Toast.SaveFailed", "Could not save %s"), name));
        return;
    }
    kbve::PresetLibrary library(controller_.presetsFolder());
    if (lib_.naming == Naming::Rename) {
        // Le même nom (à la casse près) se renomme sur place ; un nom pris par un autre preset reçoit un numéro.
        const std::string from = controller_.userPreset();
        const std::string to = library.uniqueName(name, from);
        if (to != from) {
            if (!library.rename(from, to)) {
                toast(fill(say("Ui.Toast.RenameFailed", "Could not rename %s"), from));
                return;
            }
            controller_.setUserPreset(to, controller_.reference());
            // L'historique et les emplacements A et B parlaient de l'ancien nom.
            controller_.window.history.clear();
            controller_.window.slots.reset();
            toast(fill(say("Ui.Toast.Renamed", "Renamed: %s"), to));
        }
    } else {
        // Enregistrer un preset d'usine, ou dupliquer : un nouveau preset personnel, qui devient le preset chargé.
        const std::string to = library.uniqueName(name);
        const kbve::EngineParams values = controller_.model().values;
        if (!library.save(to, values)) {
            toast(fill(say("Ui.Toast.SaveFailed", "Could not save %s"), to));
            return;
        }
        beginGesture(fill(savedPattern_, to));
        controller_.setUserPreset(to, values);
        endGesture();
        showTab(1);
        toast(fill(say("Ui.Toast.Saved", "Saved: %s"), to));
    }
    closeNaming();
    readUsers();
}

void PluginWindow::pressDelete() {
    const std::string name = controller_.userPreset();
    if (name.empty()) return;
    if (!lib_.armed) {  // premier appui : le bouton s'arme (« Confirmer la suppression »)
        lib_.armed = true;
        ++revision_;
        return;
    }
    lib_.armed = false;
    if (!kbve::PresetLibrary(controller_.presetsFolder()).remove(name)) {
        toast(fill(say("Ui.Toast.DeleteFailed", "Could not delete %s"), name));
        return;
    }
    readUsers();
    loadFactoryPreset(std::max(0, presetIndexOf("klubbot_original")));  // le preset des filtres neufs
    controller_.window.history.clear();  // comme la maquette : l'historique parlait du preset supprimé
    controller_.window.slots.reset();
    toast(fill(say("Ui.Toast.Deleted", "Deleted: %s"), name));
}

void PluginWindow::exportCurrent() {
    if (!chooseSaveFile) return;
    chooseSaveFile(libExportTitle_, kbve::PresetLibrary::fileNameFor(currentName()), [this](const std::string& path) {
        if (!path.empty()) exportFile(path);
    });
}

bool PluginWindow::exportFile(const std::string& path) {
    std::filesystem::path file = pathOf(path);
    if (file.extension().empty()) file += ".kbvoice";
    const std::string text = kbve::presetfile::write({kbve::NamedPreset{currentName(), controller_.model().values}});
    if (!writeFile(file, text)) {
        toast(say("Ui.Toast.ExportFailed", "Could not write the file"));
        return false;
    }
    toast(fill(say("Ui.Toast.Exported", "Exported: %s"), utf8Of(file.filename())));
    return true;
}

void PluginWindow::importChosen() {
    if (!chooseOpenFile) return;
    chooseOpenFile(libImportTitle_, {}, [this](const std::string& path) {
        if (!path.empty()) importFile(path);
    });
}

bool PluginWindow::importFile(const std::string& path) {
    // Les presets du fichier rejoignent Mes presets (un nom déjà pris reçoit un numéro) ; le premier est chargé.
    std::string text;
    kbve::presetfile::ReadResult r;
    const bool read = readFile(pathOf(path), kbve::presetfile::kMaxBytes, text);
    if (read) r = kbve::presetfile::read(text, kbve::presets::klubbotOriginal());
    if (!read || !r.ok() || r.presets.empty()) {
        toast(say("Ui.Toast.ImportFailed", "This file is not a KB Voice Engine preset file"));
        return false;
    }
    std::vector<std::string> added;
    if (!controller_.presetsFolder().empty()) {
        kbve::PresetLibrary library(controller_.presetsFolder());
        for (const kbve::NamedPreset& p : r.presets) {
            const std::string name = library.uniqueName(p.name.empty() ? libUntitled_ : p.name);
            if (library.save(name, p.params)) added.push_back(name);
        }
    }
    readUsers();
    showTab(1);
    if (added.empty()) {
        toast(fill(say("Ui.Toast.SaveFailed", "Could not save %s"), r.presets.front().name));
        return false;
    }
    loadUserPreset(added.front());
    const std::string count = std::to_string(added.size());
    toast(fill(added.size() > 1 ? say("Ui.Toast.Imported.Many", "%s presets imported") : say("Ui.Toast.Imported.One", "%s preset imported"), count));
    return true;
}

void PluginWindow::toast(std::string text) {
    toastText_ = std::move(text);
    toastAge_ = 0.0;
    ++revision_;
}

float PluginWindow::toastOpacity() const {
    if (toastAge_ < 0.0) return 0.0f;
    if (surface_.reducedMotion()) return toastAge_ < kToastSeconds ? 1.0f : 0.0f;
    if (toastAge_ < kToastFade) return static_cast<float>(toastAge_ / kToastFade);
    if (toastAge_ > kToastSeconds) return static_cast<float>(std::max(0.0, 1.0 - (toastAge_ - kToastSeconds) / kToastFade));
    return 1.0f;
}

void PluginWindow::layoutLibrary(v::Canvas& c, float height) {
    // Le tiroir de la maquette : 256 px, toute la hauteur, rentré à −104 %. Recherche (12 px autour, 8 dessous),
    // onglets, liste, puis les actions sur deux colonnes (10 px au-dessus, 12 autour, 7 entre elles).
    const float x = std::round(-1.04f * kDrawerWidth * (1.0f - drawerShown()));
    auto& back = static_cast<DrawerBack&>(*drawerBack_);
    back.frame = {0.0f, 0.0f, lay_.width, height};
    back.drawer = {x, 0.0f, kDrawerWidth, height};
    const float inner = kDrawerWidth - 24.0f, half = std::floor(0.5f * (inner - 7.0f));
    search_.frame = {x + 12.0f, 12.0f, inner, v::InputField::kHeight};
    tabs_->frame = {x + 12.0f, 50.0f, inner, v::Selector::kHeight};
    const bool naming = lib_.naming != Naming::None;
    const float rows = naming ? 5.0f : 4.0f;
    const float top = height - (10.0f + rows * 30.0f + (rows - 1.0f) * 7.0f + 12.0f);
    lib_.actionsY = back.actionsY = top;
    float y = top + 10.0f;
    saveAs_.frame = {x + 12.0f, y, inner, 30.0f};
    y += 37.0f;
    if (naming) {
        const float ok = std::max(44.0f, nameOk_.preferredWidth(c));
        name_.frame = {x + 12.0f, y, inner - 6.0f - ok, v::InputField::kHeight};
        nameOk_.frame = {x + 12.0f + inner - ok, y, ok, 30.0f};
        y += 37.0f;
    }
    duplicate_.frame = {x + 12.0f, y, half, 30.0f};
    rename_.frame = {x + 12.0f + inner - half, y, half, 30.0f};
    y += 37.0f;
    export_.frame = {x + 12.0f, y, half, 30.0f};
    import_.frame = {x + 12.0f + inner - half, y, half, 30.0f};
    y += 37.0f;
    delete_.frame = {x + 12.0f, y, inner, 30.0f};
    // La liste entre les onglets et les actions ; sa barre de défilement contre le bord droit du tiroir.
    constexpr float kListTop = 90.0f;
    list_.frame = {x, kListTop, kDrawerWidth, std::max(0.0f, top - kListTop)};
    list_.setGutter(list_.contentHeight() > list_.frame.h ? v::ScrollBar::kWidth : 0.0f);
    if (lib_.reveal) {
        lib_.reveal = false;
        list_.setOffset(0.0f);
        list_.reveal();
    }
    list_.setOffset(list_.offset());  // reste dans ses bornes si la fenêtre a grandi
    listScroll_.frame = {x + kDrawerWidth - v::ScrollBar::kWidth, kListTop, v::ScrollBar::kWidth, list_.frame.h};
    listScroll_.setRange(list_.contentHeight(), list_.frame.h, list_.offset());
}

void PluginWindow::drawToast(v::Canvas& c, float width, float height, float scale) {
    const float a = toastOpacity();
    toastShown_ = a;
    if (a <= 0.0f || toastText_.empty()) return;
    // La maquette : centré, 52 px au-dessus du bas de la fenêtre, marges de 8 × 14 px, voyant de 6 px et 8 px d'écart,
    // texte de 12 px en gras ; il monte de 8 px en apparaissant (sans mouvement si les mouvements sont réduits).
    const std::string text = fit(c, toastText_, width - 120.0f, v::TextStyle::Value);
    const float w = std::ceil(c.textWidth(text.c_str(), v::TextStyle::Value)) + 28.0f + 14.0f, h = 33.0f;
    const float x = std::round(0.5f * (width - w));
    const float y = std::round(height - 52.0f - h + (surface_.reducedMotion() ? 0.0f : 8.0f * (1.0f - a)));
    if (toastArt_.prepare({x - 24.0f, y - 16.0f, w + 48.0f, h + 48.0f}, scale, keyOf("%.1f %.3f", static_cast<double>(w), static_cast<double>(a)))) {
        const v::Point o = toastArt_.origin();
        v::Painter p(toastArt_.image(), scale);
        v::Box pill = m::toast(x - o.x, y - o.y, w, h);
        pill.opacity = a;
        p.box(pill);
        v::Box led = m::lamp(x - o.x + 14.0f + 3.0f, y - o.y + 0.5f * h, 6.0f, true);
        led.opacity = a;
        p.box(led);
    }
    toastArt_.draw(c);
    c.text(x + 28.0f, y + 0.5f * h, text.c_str(), ink(m::kChromeText, a), v::Align::Left, v::TextStyle::Value);
}


// --- Historique et A/B -------------------------------------------------------------------------------------------------

namespace {
double quickOf(const kbve::QuickSettings& q, const kbve::QuickRange& r) {
    return r.number == kbve::kQuickIntensity.number ? q.intensity : r.number == kbve::kQuickPitch.number ? q.pitch : q.volume;
}
constexpr const kbve::QuickRange* kQuickRanges[] = {&kbve::kQuickIntensity, &kbve::kQuickPitch, &kbve::kQuickVolume};
}  // namespace

EditSnapshot PluginWindow::snapshot() const {
    const PluginState& m = controller_.model();
    EditSnapshot s;
    s.values = m.values;
    s.quick = m.quick;
    s.program = m.program;
    s.userPreset = controller_.userPreset();
    if (!s.userPreset.empty()) s.userReference = controller_.reference();
    return s;
}

void PluginWindow::beginGesture(std::string label) {
    if (replaying_) return;
    if (gestureDepth_++ == 0) {
        gestureBefore_ = snapshot();
        gestureLabel_ = std::move(label);
    } else if (gestureLabel_.empty()) {
        gestureLabel_ = std::move(label);
    }
}

void PluginWindow::endGesture() {
    if (replaying_ || gestureDepth_ == 0 || --gestureDepth_ > 0) return;
    EditSnapshot after = snapshot();
    std::string label = gestureLabel_.empty() ? describe(*gestureBefore_, after) : gestureLabel_;
    controller_.window.history.commit(std::move(label), std::move(*gestureBefore_), std::move(after));  // sans effet : oublié
    gestureBefore_.reset();
    gestureLabel_.clear();
    syncHistory();
}

std::string PluginWindow::presetNameOf(const EditSnapshot& s) const {
    if (!s.userPreset.empty()) return s.userPreset;
    const auto& list = kbve::presets::factoryPresets();
    const kbve::presets::FactoryPreset& f = list[static_cast<std::size_t>(std::clamp(s.program, 0, static_cast<int>(list.size()) - 1))];
    return Texts::instance().get(std::string("Preset.Name.") + f.id, f.name);
}

std::string PluginWindow::describe(const EditSnapshot& before, const EditSnapshot& after) const {
    // Un autre preset ; sinon le seul réglage qui a changé (« Porteuse 70 Hz → 120 Hz ») ; sinon combien ont changé.
    if (before.program != after.program || before.userPreset != after.userPreset)
        return fill(historyPreset_, presetNameOf(before), presetNameOf(after));
    std::vector<const kbve::Parameter*> changed;
    for (const kbve::Parameter& p : kbve::parameters())
        if (p.get(before.values) != p.get(after.values)) changed.push_back(&p);
    const kbve::QuickRange* quick = nullptr;
    int quickChanged = 0;
    for (const kbve::QuickRange* r : kQuickRanges)
        if (quickOf(before.quick, *r) != quickOf(after.quick, *r)) {
            quick = r;
            ++quickChanged;
        }
    const std::size_t total = changed.size() + static_cast<std::size_t>(quickChanged);
    if (total == 0) return fill(savedPattern_, presetNameOf(after));  // seule la référence a changé : un enregistrement
    if (total > 1) return fill(historyMany_, std::to_string(total));
    if (quick != nullptr)
        return fill(historyQuick_, fill(historyChange_, Texts::instance().get(quickKey(*quick), quick->id),
                                        kbve::formatQuickValue(*quick, quickOf(before.quick, *quick), language_),
                                        kbve::formatQuickValue(*quick, quickOf(after.quick, *quick), language_)));
    const kbve::Parameter& p = *changed.front();
    const double from = p.get(before.values), to = p.get(after.values);
    if (const char* module = kbve::moduleNameOfToggle(p.id)) return fill(to >= 0.5 ? historyOn_ : historyOff_, module);
    if (std::strcmp(p.id, "correction.notes") == 0) {
        int notes = 0;
        for (unsigned mask = static_cast<unsigned>(to); mask != 0; mask &= mask - 1) ++notes;
        return fill(historyNotes_, std::to_string(notes));
    }
    if (p.kind == kbve::Parameter::Kind::Toggle) return fill(historySet_, shortLabel(p), format(p, to));
    return fill(historyChange_, shortLabel(p), format(p, from), format(p, to));
}

void PluginWindow::applySnapshot(const EditSnapshot& s) {
    // Le preset d'usine d'abord (il donne ses valeurs à tous les réglages), puis les réglages, les réglages rapides et
    // le preset personnel : l'état d'avant, rendu à l'hôte, sans rien ajouter à l'historique.
    replaying_ = true;
    const int program = std::clamp(s.program, 0, presetCount() - 1);
    if (program != controller_.model().program) edit(kProgramId, presetNormalized(program));
    applyValues(s.values, nullptr);
    for (const kbve::QuickRange* r : kQuickRanges) {
        const double target = quickOf(s.quick, *r);
        if (quickOf(controller_.model().quick, *r) != target) edit(r->number, kbve::quickToNormalized(*r, target));
    }
    if (s.userPreset.empty()) controller_.clearUserPreset();
    else controller_.setUserPreset(s.userPreset, s.userReference);
    replaying_ = false;
    lib_.armed = false;
    syncHistory();
    ++revision_;
}

void PluginWindow::undo() {
    if (gestureDepth_ > 0) return;  // pas au milieu d'un geste
    if (const std::optional<EditSnapshot> s = controller_.window.history.undo()) applySnapshot(*s);
}

void PluginWindow::redo() {
    if (gestureDepth_ > 0) return;
    if (const std::optional<EditSnapshot> s = controller_.window.history.redo()) applySnapshot(*s);
}

int PluginWindow::slot() const { return controller_.window.slots.current() == kbve::ABSlots<EditSnapshot>::Slot::B ? 1 : 0; }

void PluginWindow::showSlot(int slot) {
    using Slot = kbve::ABSlots<EditSnapshot>::Slot;
    const Slot to = slot == 1 ? Slot::B : Slot::A;
    auto& slots = controller_.window.slots;
    if (gestureDepth_ > 0 || slots.current() == to) return;
    copiedAge_ = -1.0;
    applySnapshot(slots.switchTo(to, snapshot()));
}

void PluginWindow::copyToOtherSlot() {
    controller_.window.slots.copyToOther(snapshot());
    copiedAge_ = 0.0;  // la touche dit « Copié », 0,9 s
    syncHistory();
    ++revision_;
}

void PluginWindow::syncHistory() {
    const auto& history = controller_.window.history;
    undo_.setEnabled(history.canUndo());
    redo_.setEnabled(history.canRedo());
    undo_.setTip({undoTitle_, history.canUndo() ? history.undoLabel() : undoNone_, {"Ctrl+Z"}});
    redo_.setTip({redoTitle_, history.canRedo() ? history.redoLabel() : redoNone_, {"Ctrl+Y"}});
    const bool b = slot() == 1;
    slotA_.setLatched(!b);
    slotB_.setLatched(b);
    copy_.setText(copiedAge_ >= 0.0 ? copyDone_ : (b ? copyBack_ : copyLabel_));
}

// --- Fiche des paramètres ----------------------------------------------------------------------------------------------

void PluginWindow::openSettings(bool open) {
    if (open == sheetOpen_) return;
    const bool keyboard = surface_.showsFocus();
    sheetOpen_ = open;
    sheet_->catching = open;
    for (v::Control* c : std::initializer_list<v::Control*>{sheet_.get(), &sheetClose_, theme_.get(), &tips_}) c->setVisible(open);
    if (open) {
        surface_.setModal(sheet_.get());
        surface_.focus(sheetClose_, keyboard);  // comme la maquette : le focus sur « Fermer »
    } else {
        surface_.setModal(lib_.open ? drawerBack_.get() : nullptr);
        if (keyboard) surface_.focus(settings_, true);
    }
    ++revision_;
}

void PluginWindow::setPreferences(const kbve::DisplayPreferences& prefs) {
    SharedPreferences::instance().set(prefs);
    prefs_ = SharedPreferences::instance().get();
    prefsGeneration_ = SharedPreferences::instance().generation();
    applyPreferences();
}

void PluginWindow::applyPreferences() {
    const bool light = prefs_.moduleTheme == kbve::DisplayPreferences::Theme::Light;
    setLight(light);  // toutes les commandes du panneau, même au premier appel
    surface_.setHoverTips(prefs_.tooltips);
    theme_->setSelected(light ? 0 : 1);
    tips_.setOn(prefs_.tooltips);
    ++revision_;
}

void PluginWindow::layoutSheet(v::Canvas& c, float width, float height) {
    if (!sheetOpen_) return;
    const v::SettingsSheet::Places places = sheet_->layout(c, width, height, theme_->preferredWidth(c));
    sheetClose_.frame = places.close;
    theme_->frame = places.theme;
    tips_.frame = places.tips;
}

}  // namespace kbve::vst3
