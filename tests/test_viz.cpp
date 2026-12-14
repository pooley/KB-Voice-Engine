// Tests des vues : ce qu'elles montrent est ce que fait le moteur.
// - La file de mesures du fil audio : ordre, file pleine, file vide.
// - Les mesures ne changent rien au son.
// - La vue de hauteur recalcule exactement la correction rendue par le moteur, et suit un changement de réglage.
// - Un changement de réglage fait glisser les courbes, sans saut, même quand il se répète en pleine glissade.
// - Le réglage qui vient de bouger, et lui seul, est expliqué avec sa valeur, puis l'explication s'efface.
// - L'arrêt sur la dernière phrase la garde, même après un long silence.
// - La vue du timbre : même voix produite à réglages égaux, effet d'un réglage mesuré et expliqué,
//   dernière phrase gardée, recalcul au retour de la vue.
// - Le dessin passe à toutes les tailles, sans valeur non finie.
// - Version 0.2 : vue du de-esser (la baisse des sifflantes), pastilles des nouveaux réglages, vue Latence et CPU.
// - Version 0.3 : le moteur des matières (formes, ombres, dégradés, grain conforme à la maquette ; anneaux coniques,
//   rotation, flou, ombre d'un calque, découpe, filtres de couleur), les matières du kit d'interface, et ses
//   commandes menées par des événements simulés (glisser, réglage fin, double-clic, molette, clavier, saisie,
//   tabulation, interrupteurs, sélecteur, curseur, notes, vu-mètre, bulles, commandes cachées) ; l'écran du
//   modulateur en anneau (phase de la porteuse notée par le moteur sans changer le son, résultat égal au module,
//   ralenti, arrêt sur image, fondu entre deux extraits, recalcul qui garde la phase) ; sa bande en direct (tranches
//   de la voix reçue, curseur qui suit le son sans à-coups et s'arrête avec lui, figée page par page, repère d'un
//   passage) et la place, dans le flux de la voix, des échantillons que la chaîne d'ombre garde ; l'écran de la
//   hauteur (même mesure que le module du moteur, aux mêmes instants, sur le temps de la bande ; échelle qui couvre la
//   voix montrée ; glissade après un réglage, trace du preset, module coupé, voix sortie du passage montré) ; la chaîne
//   d'ombre réduite aux étages qu'un écran lit (au bit près, les autres nuls ; retard de chaque étage) ; les écrans du
//   compresseur et du de-esser (entrée recalée sur la bande, tranche par tranche ; écart réduit par le nivellement ;
//   compression classique, seuil et trace du preset ; geste expliqué qui s'efface ; sifflantes baissées ; rien de
//   redessiné au repos) ; ceux du coupe-bas et du filtre de bande (courbe du moteur, égale à celle d'un moteur neuf
//   après d'autres réglages ; voix qui entre et ce que la courbe en fait par zone ; geste expliqué, glissade, trace du
//   preset ; module coupé ou sans dosage : courbe plate ; étages remplis seulement après le recalcul) ; celui du
//   résonateur (pics sur les harmoniques, impaires seules, axe linéaire) ; ceux de la saturation et du bitcrusher
//   (courbe du module ; seuil d'arrondi et part de la voix au-delà ; extrait lu dans la chaîne au même moment de la
//   voix, calé sur un passage par zéro, relu après un recalcul, remplacé en fondu seulement par de la voix nouvelle ;
//   marches sur les niveaux ; rien de redessiné au repos ; figé) ; ceux de l'écho et de la réverbération (son bref
//   mesuré comme les vues d'OBS ; fin de la dernière phrase trouvée dans la chaîne, niveaux par tranches de 10 ms, la
//   queue du module après la voix ; geste expliqué, glissade, trace du preset ; rien de redessiné au repos ; figé ;
//   silence seul : pas d'extrait).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "kbve/Bitcrusher.h"
#include "kbve/Engine.h"
#include "kbve/Modules.h"
#include "kbve/Parameters.h"
#include "kbve/Presets.h"
#include "kbve/RingModulator.h"
#include "kbve/Saturator.h"
#include "kbve/Telemetry.h"
#include "kbve/viz/Chrome.h"
#include "kbve/viz/Controls.h"
#include "kbve/viz/DynamicsScreen.h"
#include "kbve/viz/Events.h"
#include "kbve/viz/Icons.h"
#include "kbve/viz/Library.h"
#include "kbve/viz/LiveBand.h"
#include "kbve/viz/Materials.h"
#include "kbve/viz/ModuleViews.h"
#include "kbve/viz/PitchScreen.h"
#include "kbve/viz/PerformanceView.h"
#include "kbve/viz/PitchView.h"
#include "kbve/viz/PresetView.h"
#include "kbve/viz/Raster.h"
#include "kbve/viz/Sheet.h"
#include "kbve/viz/ResponseScreen.h"
#include "kbve/viz/RingScope.h"
#include "kbve/viz/ShadowChain.h"
#include "kbve/viz/ShapeScreen.h"
#include "kbve/viz/Spectrum.h"
#include "kbve/viz/SpectrumView.h"
#include "kbve/viz/TailScreen.h"

namespace {

int g_failures = 0;
int g_checks = 0;

#define CHECK(cond)                                                                \
    do {                                                                           \
        ++g_checks;                                                                \
        if (!(cond)) {                                                             \
            ++g_failures;                                                          \
            std::fprintf(stderr, "ÉCHEC %s:%d : %s\n", __FILE__, __LINE__, #cond); \
        }                                                                          \
    } while (0)

constexpr double kRate = 44100.0;
constexpr double kPi = 3.14159265358979323846;

/// Voix synthétique : harmoniques sur une fondamentale qui glisse de 140 à 260 Hz, coupée de silences.
std::vector<float> voice(int frames) {
    std::vector<float> x(static_cast<std::size_t>(frames), 0.0f);
    double phase = 0.0;
    for (int i = 0; i < frames; ++i) {
        const double t = i / kRate;
        const double f = 140.0 + 120.0 * (0.5 - 0.5 * std::cos(2.0 * kPi * 0.4 * t));
        phase += 2.0 * kPi * f / kRate;
        const bool silent = std::fmod(t, 1.0) > 0.8;  // 200 ms de silence par seconde
        double v = 0.0;
        for (int k = 1; k <= 6; ++k) v += std::sin(k * phase) / k;
        x[static_cast<std::size_t>(i)] = silent ? 0.0f : static_cast<float>(0.25 * v);
    }
    return x;
}

/// Passe `input` (stéréo identique) dans un moteur réglé sur `params`, en blocs de 480 ; mesures dans `frames`.
std::vector<float> renderEngine(const kbve::EngineParams& params, const std::vector<float>& input,
                                std::vector<kbve::PitchFrame>* frames) {
    kbve::Engine engine;
    auto telemetry = std::make_unique<kbve::PitchTelemetry>();
    engine.setParams(params);
    engine.prepare({kRate, 480, 2});
    if (frames) engine.setPitchTelemetry(telemetry.get());
    std::vector<float> l = input, r = input;
    for (std::size_t start = 0; start < input.size(); start += 480) {
        const int n = static_cast<int>(std::min<std::size_t>(480, input.size() - start));
        float* p[2] = {l.data() + start, r.data() + start};
        engine.process(p, 2, n);
        kbve::PitchFrame f;
        while (frames && telemetry->pop(f)) frames->push_back(f);
    }
    return l;
}

kbve::viz::PitchSettings pitchSettings(const kbve::EngineParams& e) {
    return {e.pitchEnabled, e.pitch};
}

void testQueue() {
    kbve::TelemetryQueue<int, 4> q;
    int v = 0;
    CHECK(!q.pop(v));
    for (int i = 0; i < 4; ++i) CHECK(q.push(i));
    CHECK(!q.push(99));  // pleine : mesure perdue, jamais d'attente
    for (int i = 0; i < 4; ++i) CHECK(q.pop(v) && v == i);
    CHECK(!q.pop(v));
    CHECK(q.push(7) && q.pop(v) && v == 7);
}

void testTelemetryLeavesSoundUnchanged() {
    const kbve::EngineParams params = kbve::presets::klubbotOriginal();
    const std::vector<float> input = voice(static_cast<int>(2.5 * kRate));
    std::vector<kbve::PitchFrame> frames;
    const std::vector<float> with = renderEngine(params, input, &frames);
    const std::vector<float> without = renderEngine(params, input, nullptr);
    CHECK(std::memcmp(with.data(), without.data(), with.size() * sizeof(float)) == 0);
    // Une mesure par saut d'analyse, une fois la fenêtre du détecteur remplie (une dizaine de sauts), voisées
    // pendant la voix. Chacune est datée au centre de la zone comparée : l'écart entre deux mesures varie
    // autour du saut, de moins de deux sauts.
    const auto hops = static_cast<long long>(input.size()) / kbve::Pitch::kHop;
    CHECK(static_cast<long long>(frames.size()) <= hops && static_cast<long long>(frames.size()) >= hops - 12);
    bool ordered = true;
    int voiced = 0;
    for (std::size_t i = 1; i < frames.size(); ++i)
        ordered = ordered && std::llabs(frames[i].time - frames[i - 1].time - kbve::Pitch::kHop) < 2 * kbve::Pitch::kHop;
    for (const auto& f : frames) voiced += f.voiced ? 1 : 0;
    CHECK(ordered);
    CHECK(voiced > static_cast<int>(frames.size() / 2));

    // Niveaux : sans effet sur le son ; crêtes et énergies publiées égales à celles de l'entrée et de la sortie.
    {
        auto levels = std::make_unique<kbve::LevelTelemetry>();
        kbve::Engine engine;
        engine.setParams(params);
        engine.prepare({kRate, 512, 1});
        engine.setLevelTelemetry(levels.get());
        std::vector<float> x = input;
        bool exact = true;
        for (std::size_t start = 0; start < x.size(); start += 512) {
            const std::size_t n = std::min<std::size_t>(512, x.size() - start);
            float inPeak = 0.0f;
            for (std::size_t i = start; i < start + n; ++i) inPeak = std::max(inPeak, std::fabs(x[i]));
            float* p[1] = {x.data() + start};
            engine.process(p, 1, static_cast<int>(n));
            float outPeak = 0.0f;
            for (std::size_t i = start; i < start + n; ++i) outPeak = std::max(outPeak, std::fabs(x[i]));
            kbve::LevelFrame level;
            exact = exact && levels->pop(level) && level.inputPeak == inPeak && level.outputPeak == outPeak &&
                    level.samples == static_cast<int>(n);
        }
        CHECK(exact);
        kbve::Engine plain;  // même rendu (mono, blocs de 512), sans les niveaux
        plain.setParams(params);
        plain.prepare({kRate, 512, 1});
        std::vector<float> y = input;
        for (std::size_t start = 0; start < y.size(); start += 512) {
            float* p[1] = {y.data() + start};
            plain.process(p, 1, static_cast<int>(std::min<std::size_t>(512, y.size() - start)));
        }
        CHECK(std::memcmp(x.data(), y.data(), x.size() * sizeof(float)) == 0);
    }
}

void testPitchViewMatchesEngine() {
    const kbve::EngineParams params = kbve::presets::klubbotOriginal();
    std::vector<kbve::PitchFrame> frames;
    renderEngine(params, voice(static_cast<int>(4.0 * kRate)), &frames);

    kbve::viz::PitchView view;
    view.prepare(kRate);
    view.setSettings(pitchSettings(params), pitchSettings(params));
    for (const auto& f : frames) view.push(f);
    CHECK(view.size() == frames.size());
    CHECK(!view.settingsDiffer());

    // Même code, mêmes mesures : la courbe de la vue est la voix produite par le moteur, au bit près.
    bool exact = true, same = true;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const auto& s = view.sample(i);
        if (!s.voiced) continue;
        const double engine = frames[i].midi + params.pitch.shiftSemitones + frames[i].offset;
        exact = exact && s.current == engine;
        same = same && s.initial == s.current;
    }
    CHECK(exact);
    CHECK(same);

    // Un réglage retouché recalcule toute la courbe en cours ; celle du preset ne bouge pas.
    kbve::EngineParams tuned = params;
    tuned.pitch.shiftSemitones += 2.0;
    view.setSettings(pitchSettings(tuned), pitchSettings(params));
    CHECK(view.settingsDiffer());
    bool shifted = true, kept = true;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const auto& s = view.sample(i);
        if (!s.voiced) continue;
        const double engine = frames[i].midi + params.pitch.shiftSemitones + frames[i].offset;
        shifted = shifted && std::fabs(s.current - (engine + 2.0)) < 1e-9;
        kept = kept && s.initial == engine;
    }
    CHECK(shifted);
    CHECK(kept);

    // Monocorde : la voix produite tient une seule note (transposée), une fois la transition passée.
    kbve::EngineParams flat = params;
    flat.pitch.correction.monotoneMidi = 50;
    flat.pitch.correction.smoothingMs = 0.0;
    view.setSettings(pitchSettings(flat), pitchSettings(params));
    int onNote = 0, voicedCount = 0;
    for (std::size_t i = 0; i < view.size(); ++i) {
        const auto& s = view.sample(i);
        if (!s.voiced) continue;
        ++voicedCount;
        onNote += std::fabs(s.current - (50.0 + flat.pitch.shiftSemitones)) < 1e-6 ? 1 : 0;
    }
    CHECK(voicedCount > 0 && onNote == voicedCount);
}

void testGlide() {
    const kbve::EngineParams params = kbve::presets::klubbotOriginal();
    std::vector<kbve::PitchFrame> frames;
    renderEngine(params, voice(static_cast<int>(2.0 * kRate)), &frames);
    kbve::viz::PitchView view;
    view.prepare(kRate);
    view.setSettings(pitchSettings(params), pitchSettings(params));
    for (const auto& f : frames) view.push(f);
    CHECK(!view.animating());
    std::size_t k = 0;
    while (k < view.size() && !view.sample(k).voiced) ++k;
    CHECK(k < view.size());
    const double before = view.shownCurrent(view.sample(k));

    // Transposition +3 : la courbe part d'où elle était, sans saut…
    kbve::EngineParams up = params;
    up.pitch.shiftSemitones += 3.0;
    view.setSettings(pitchSettings(up), pitchSettings(params));
    CHECK(view.animating());
    CHECK(view.shownCurrent(view.sample(k)) == before);
    // …et se met en route.
    view.animate(0.05);
    const double mid = view.shownCurrent(view.sample(k));
    CHECK(mid > before + 0.5 && mid < before + 3.0);
    // Curseur encore tiré en pleine glissade : la courbe repart de là où elle est.
    kbve::EngineParams further = up;
    further.pitch.shiftSemitones += 1.0;
    view.setSettings(pitchSettings(further), pitchSettings(params));
    CHECK(std::fabs(view.shownCurrent(view.sample(k)) - mid) < 1e-9);
    // Arrivée exacte, une fois la glissade finie ; le preset enregistré n'a pas bougé.
    view.animate(1.0);
    CHECK(!view.animating());
    CHECK(view.shownCurrent(view.sample(k)) == view.sample(k).current);
    CHECK(std::fabs(view.sample(k).current - (before + 4.0)) < 1e-9);
    CHECK(view.shownInitial(view.sample(k)) == view.sample(k).initial);
}

void testPauseKeepsLastPhrase() {
    kbve::viz::PitchView view;
    view.prepare(kRate, 6.0);
    long long t = 0;
    for (int i = 0; i < 300; ++i, t += kbve::Pitch::kHop) view.push({t, true, 55.0 + 0.01 * i, 0.0});
    const std::size_t phrase = view.size();
    // 60 s de silence : bien plus que l'historique, la phrase reste.
    for (int i = 0; i < static_cast<int>(60.0 * kRate / kbve::Pitch::kHop); ++i, t += kbve::Pitch::kHop)
        view.push({t, false, 0.0, 0.0});
    std::size_t voiced = 0;
    for (std::size_t i = 0; i < view.size(); ++i) voiced += view.sample(i).voiced ? 1 : 0;
    CHECK(voiced == phrase);
    CHECK(view.size() < phrase + 400);
    // La voix revient : la vue repart en direct.
    view.push({t, true, 60.0, 0.0});
    CHECK(view.sample(view.size() - 1).voiced);
}

/// Surface de dessin de test : compte les tracés, garde les textes et vérifie que tout est fini et que chaque
/// texte tient dans la vue (largeur approchée : 6 px par caractère, selon le rôle).
class RecordingCanvas final : public kbve::viz::Canvas {
public:
    using Style = kbve::viz::TextStyle;
    int polylines = 0, polygons = 0, texts = 0, lines = 0;
    bool finite = true;
    float width = 1e9f, height = 1e9f;  ///< taille de la vue : un texte qui en sort est compté
    int overflows = 0;
    std::vector<std::string> strings;

    RecordingCanvas() = default;
    RecordingCanvas(float w, float h) : width(w), height(h) {}

    void fillRect(float x, float y, float w, float h, kbve::viz::Color) override { check(x, y, w, h); }
    void strokeRect(float x, float y, float w, float h, kbve::viz::Color, float) override { check(x, y, w, h); }
    void line(kbve::viz::Point a, kbve::viz::Point b, kbve::viz::Color, float, bool) override {
        ++lines;
        check(a.x, a.y, b.x, b.y);
    }
    void polyline(const kbve::viz::Point* p, std::size_t n, kbve::viz::Color, float, bool) override {
        ++polylines;
        for (std::size_t i = 0; i < n; ++i) check(p[i].x, p[i].y, 0, 0);
    }
    void fillPolygon(const kbve::viz::Point* p, std::size_t n, kbve::viz::Color) override {
        ++polygons;
        for (std::size_t i = 0; i < n; ++i) check(p[i].x, p[i].y, 0, 0);
    }
    void dot(kbve::viz::Point c, float r, kbve::viz::Color) override { check(c.x, c.y, r, 0); }
    void text(float x, float y, const char* s, kbve::viz::Color, kbve::viz::Align align, Style style) override {
        ++texts;
        check(x, y, 0, 0);
        finite = finite && s != nullptr;
        if (s == nullptr) return;
        strings.emplace_back(s);
        const float w = textWidth(s, style);
        const float x0 = align == kbve::viz::Align::Left ? x : (align == kbve::viz::Align::Right ? x - w : x - 0.5f * w);
        boxes.push_back({x0, x0 + w, y, s});
        const float half = 0.5f * lineHeight(style);
        if (x0 < -0.5f || x0 + w > width + 0.5f || y - half < -0.5f || y + half > height + 0.5f) ++overflows;
    }
    float textWidth(const char* s, Style style) override {
        std::size_t chars = 0;
        for (const char* p = s; *p; ++p) chars += (static_cast<unsigned char>(*p) & 0xC0) != 0x80 ? 1u : 0u;  // UTF-8
        return scale(style) * 6.0f * static_cast<float>(chars);
    }
    float lineHeight(Style style) override { return scale(style) * 14.0f; }
    void clip(float, float, float, float) override {}
    void resetClip() override {}
    void image(float x, float y, float w, float h, const kbve::viz::Image&) override { check(x, y, w, h); }

    /// Étendue de chaque texte sur sa ligne (de gauche à droite, hauteur du milieu de la ligne).
    struct TextBox {
        float left, right, y;
        std::string text;
    };
    std::vector<TextBox> boxes;

    /// Deux textes d'une même ligne se chevauchent.
    bool overlapping() const {
        for (std::size_t i = 0; i < boxes.size(); ++i)
            for (std::size_t j = i + 1; j < boxes.size(); ++j) {
                const TextBox &a = boxes[i], &b = boxes[j];
                if (std::fabs(a.y - b.y) < 0.5f && a.left < b.right - 0.01f && b.left < a.right - 0.01f) return true;
            }
        return false;
    }

    /// Un texte dessiné contient `part`.
    bool drew(const std::string& part) const {
        for (const std::string& s : strings)
            if (s.find(part) != std::string::npos) return true;
        return false;
    }

private:
    static float scale(Style style) {
        return style == Style::Label ? 0.9f : (style == Style::Title ? 1.2f : (style == Style::Value ? 1.05f : 1.0f));
    }
    void check(float a, float b, float c, float d) { finite = finite && std::isfinite(a) && std::isfinite(b) && std::isfinite(c) && std::isfinite(d); }
};

void testDraw() {
    const kbve::EngineParams params = kbve::presets::klubbotOriginal();
    std::vector<kbve::PitchFrame> frames;
    renderEngine(params, voice(static_cast<int>(3.0 * kRate)), &frames);
    kbve::viz::PitchView view;
    view.prepare(kRate);
    view.setSettings(pitchSettings(params), pitchSettings(params));

    // Pas encore de voix : état « pas de signal », et une phrase qui dit quoi faire, pas un graphique vide.
    const kbve::viz::PitchLabels labels;
    CHECK(view.state() == kbve::viz::ViewState::NoSignal);
    RecordingCanvas empty;
    view.draw(empty, 600.0f, 300.0f, kbve::viz::Theme::dark(), labels);
    CHECK(empty.finite && empty.polylines == 0 && empty.drew(labels.frame.noSignal) && empty.drew(labels.frame.noSignalHint));

    const std::uint64_t before = view.revision();
    for (const auto& f : frames) view.push(f);
    CHECK(view.revision() != before && view.state() == kbve::viz::ViewState::Live);
    for (float w : {40.0f, 200.0f, 320.0f, 420.0f, 560.0f, 1600.0f})
        for (float h : {30.0f, 160.0f, 400.0f}) {
            RecordingCanvas c(w, h);
            view.setPointer(true, 0.5f * w, 0.5f * h);
            view.draw(c, w, h, kbve::viz::Theme::light(), labels);
            CHECK(c.finite);
            if (w >= 320.0f && h >= 160.0f) {
                CHECK(c.polylines >= 3);  // voix d'origine, preset, réglage en cours
                CHECK(c.overflows == 0);
            }
        }

    // Mesures : la transposition d'abord, puis les notes permises.
    const std::vector<kbve::viz::Metric> m = view.metrics(labels);
    CHECK(m.size() >= 2 && m[0].label == labels.shift && m[0].param == "pitch.shift" && m[1].label == labels.notes);
    CHECK(m[0].value.find(labels.semitones) != std::string::npos && m[0].previous.empty());

    // Module coupé : état « inactif », le tracé reste (estompé), la phrase le dit.
    kbve::EngineParams off = params;
    off.pitchEnabled = false;
    view.setSettings(pitchSettings(off), pitchSettings(params));
    CHECK(view.state() == kbve::viz::ViewState::Inactive);
    RecordingCanvas c;
    view.draw(c, 600.0f, 300.0f, kbve::viz::Theme::dark(), labels);
    CHECK(c.drew(labels.frame.inactive) && c.polylines >= 3);
}

void testExplain() {
    using Focus = kbve::viz::PitchView::Focus;
    const kbve::EngineParams params = kbve::presets::klubbotOriginal();
    std::vector<kbve::PitchFrame> frames;
    renderEngine(params, voice(static_cast<int>(1.5 * kRate)), &frames);
    kbve::viz::PitchView view;
    view.prepare(kRate);
    view.setSettings(pitchSettings(params), pitchSettings(params));
    for (const auto& f : frames) view.push(f);
    CHECK(view.focus() == Focus::None);
    const kbve::viz::PitchLabels labels;

    // Un seul réglage bouge : il est expliqué, avec sa valeur…
    kbve::EngineParams tuned = params;
    tuned.pitch.correction.intonation = 1.6;
    view.setSettings(pitchSettings(tuned), pitchSettings(params));
    CHECK(view.focus() == Focus::Intonation);
    CHECK(view.explanation(labels).find("1.6") != std::string::npos);
    CHECK(view.animating());  // glissade des courbes
    {
        // La mesure du geste montre la valeur du preset, puis la nouvelle.
        bool found = false;
        for (const kbve::viz::Metric& m : view.metrics(labels))
            found = found || (m.param == "correction.intonation" && m.value.find("1.6") != std::string::npos && !m.previous.empty());
        CHECK(found);
    }
    // …pendant le geste et un peu après, puis l'explication s'efface.
    view.animate(kbve::viz::PitchView::kExplainSeconds);
    CHECK(view.emphasis() == 1.0 && !view.animating());  // explication posée : rien ne bouge, rien à redessiner
    view.animate(0.5 * kbve::viz::PitchView::kFadeSeconds);
    CHECK(view.emphasis() > 0.0 && view.emphasis() < 1.0 && view.animating());
    view.animate(kbve::viz::PitchView::kFadeSeconds);
    CHECK(view.focus() == Focus::None && view.explanation(labels).empty());

    // Force en pourcentage ; notes permises nommées.
    tuned.pitch.correction.amount = 0.5;
    view.setSettings(pitchSettings(tuned), pitchSettings(params));
    CHECK(view.focus() == Focus::Amount && view.explanation(labels).find("50%") != std::string::npos);
    tuned.pitch.correction.allowedNotes = (1u << 2) | (1u << 9);
    view.setSettings(pitchSettings(tuned), pitchSettings(params));
    CHECK(view.focus() == Focus::Notes && view.explanation(labels).find("D, A") != std::string::npos);

    // Plusieurs réglages à la fois (modifications annulées) ou autre preset : rien à expliquer.
    view.setSettings(pitchSettings(params), pitchSettings(params));
    CHECK(view.focus() == Focus::None);
    view.setSettings(pitchSettings(kbve::presets::rogerRoger()), pitchSettings(kbve::presets::rogerRoger()));
    CHECK(view.focus() == Focus::None);

    // Dessin pendant l'explication : la phrase s'affiche, rien de non fini.
    kbve::EngineParams roger = kbve::presets::rogerRoger();
    roger.pitch.shiftSemitones -= 1.0;
    view.setSettings(pitchSettings(roger), pitchSettings(kbve::presets::rogerRoger()));
    CHECK(view.focus() == Focus::Shift);
    RecordingCanvas c;
    view.draw(c, 600.0f, 300.0f, kbve::viz::Theme::dark(), labels);
    CHECK(c.finite);
}

/// Chaîne d'ombre et vue alimentées comme le fait le panneau : voix par paquets, puis une image.
struct ChainBench {
    kbve::viz::ShadowChain chain;
    void feed(const std::vector<float>& x) {
        for (std::size_t start = 0; start < x.size(); start += 1470)
            chain.push(x.data() + start, std::min<std::size_t>(1470, x.size() - start));
    }
    void settings(kbve::viz::ChainView& view, const kbve::EngineParams& current, const kbve::EngineParams& initial) {
        chain.setSettings(current, initial);
        view.setSettings(current, initial);
    }
    void step(kbve::viz::ChainView& view, double seconds) {
        chain.update(seconds);
        view.update(chain, seconds);
    }
};

void testStages() {
    // Le signal après chaque module ne change rien au son, et la chaîne d'ombre rend exactement le moteur.
    const kbve::EngineParams params = kbve::presets::rogerRoger();
    const std::vector<float> input = voice(static_cast<int>(1.5 * kRate));
    kbve::Engine engine;
    engine.setParams(params);
    engine.prepare({kRate, 480, 1});
    std::vector<float> plain = input, staged = input;
    std::vector<std::vector<float>> stages(kbve::Engine::kStages, std::vector<float>(input.size()));
    {
        float* p[1] = {plain.data()};
        engine.process(p, 1, static_cast<int>(plain.size()));
    }
    kbve::Engine twin;
    twin.setParams(params);
    twin.prepare({kRate, 480, 1});
    {
        float* p[1] = {staged.data()};
        float* s[kbve::Engine::kStages];
        for (int k = 0; k < kbve::Engine::kStages; ++k) s[k] = stages[static_cast<std::size_t>(k)].data();
        twin.processStages(p, 1, static_cast<int>(staged.size()), s);
    }
    CHECK(std::memcmp(plain.data(), staged.data(), plain.size() * sizeof(float)) == 0);
    CHECK(std::memcmp(stages.back().data(), staged.data(), plain.size() * sizeof(float)) == 0);
    CHECK(std::string(kbve::Engine::stageModule(3)) == "ringmod");

    kbve::viz::ShadowChain chain;
    chain.prepare(kRate);
    chain.setActive(true);
    chain.setSettings(params, params);
    for (std::size_t start = 0; start < input.size(); start += 1470)
        chain.push(input.data() + start, std::min<std::size_t>(1470, input.size() - start));
    chain.update(1.0);
    CHECK(chain.processed() == static_cast<long long>(input.size()));
    bool exact = true;
    for (std::size_t i = 0; i < input.size(); ++i)
        exact = exact && chain.at(kbve::viz::ShadowChain::Current, kbve::viz::ShadowChain::kStages, static_cast<long long>(i)) == plain[i];
    CHECK(exact);
    CHECK(chain.pitchHz(kbve::viz::ShadowChain::Current, static_cast<long long>(input.size()) - 1) > 100.0f);
}

void testShadowChainBackground() {
    // En fond : update() ne fait que lancer et reprendre les recalculs ; une fois repris, le résultat est celui du
    // calcul sur place, au bit près, même avec de la voix et un réglage arrivés pendant le calcul.
    using kbve::viz::ShadowChain;
    const kbve::EngineParams params = kbve::presets::rogerRoger();
    kbve::EngineParams retouched = params;
    retouched.filter.frequencyHz = 800.0;
    const std::vector<float> input = voice(static_cast<int>(2.5 * kRate));
    const std::size_t half = input.size() / 2;
    ShadowChain inPlace, background;
    for (ShadowChain* c : {&inPlace, &background}) {
        c->prepare(kRate);
        c->setActive(true);
        c->setSettings(params, params);
    }
    background.setBackground(true);
    const auto feed = [&](ShadowChain& c, std::size_t from, std::size_t to) {
        for (std::size_t start = from; start < to; start += 1470) c.push(input.data() + start, std::min<std::size_t>(1470, to - start));
    };
    double launchMs = 0.0;
    for (ShadowChain* c : {&inPlace, &background}) {
        feed(*c, 0, half);
        const auto t0 = std::chrono::steady_clock::now();
        c->update(1.0);
        if (c == &background) launchMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        c->setSettings(retouched, params);
        feed(*c, half, input.size());
        c->update(1.0);
        c->finishPending();
        c->update(1.0);  // réglage arrivé pendant un recalcul : relancé
        c->finishPending();
    }
    std::printf("   (chaîne d'ombre en fond : %.2f ms d'interface pour lancer un recalcul)\n", launchMs);
    CHECK(background.processed() == inPlace.processed() && inPlace.processed() == static_cast<long long>(input.size()));
    bool same = true;
    for (auto which : {ShadowChain::Initial, ShadowChain::Current})
        for (int stage = 0; stage <= ShadowChain::kStages; ++stage)
            for (long long i = inPlace.oldest(); i < inPlace.processed(); ++i)
                same = same && background.at(which, stage, i) == inPlace.at(which, stage, i);
    CHECK(same);
    CHECK(background.pitchHz(ShadowChain::Current, background.processed() - 1) ==
          inPlace.pitchHz(ShadowChain::Current, inPlace.processed() - 1));
    // Le réglage retouché a bien été pris : la voix produite n'est plus celle du preset.
    bool differs = false;
    for (long long i = inPlace.oldest(); i < inPlace.processed() && !differs; ++i)
        differs = background.at(ShadowChain::Current, ShadowChain::kStages, i) != background.at(ShadowChain::Initial, ShadowChain::kStages, i);
    CHECK(differs);
    background.setBackground(false);  // fil de travail arrêté proprement ; le calcul repasse sur place
    background.setSettings(params, params);
    background.update(1.0);
    CHECK(background.processed() == inPlace.processed());
}

void testSpectrum() {
    using Curve = kbve::viz::SpectrumView::Curve;
    const kbve::EngineParams params = kbve::presets::klubbotOriginal();
    ChainBench bench;
    bench.chain.prepare(kRate);
    bench.chain.setActive(true);
    kbve::viz::SpectrumView view;
    view.prepare(kRate);
    bench.settings(view, params, params);
    CHECK(!view.hasData());
    bench.feed(voice(static_cast<int>(2.5 * kRate)));
    const auto t0 = std::chrono::steady_clock::now();
    bench.step(view, 1.0);  // recalcul en attente : copies du moteur sur toute la voix gardée
    std::printf("   (timbre : %.1f ms pour recalculer 2,5 s de voix)\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
    CHECK(view.hasData());
    // Mêmes réglages : même voix produite, au bit près.
    CHECK(view.brightness(Curve::Initial) == view.brightness(Curve::Current));
    CHECK(view.brightness(Curve::Input) > 100.0 && view.brightness(Curve::Input) < 5000.0);

    // Coupe-bas remonté : la voix s'éclaircit, l'effet est expliqué avec la brillance avant et après.
    kbve::EngineParams brighter = params;
    brighter.filter.frequencyHz = 800.0;
    bench.settings(view, brighter, params);
    CHECK(view.explained() == "filter.frequency");
    const double before = view.shownDb(Curve::Current, 2);
    const auto t1 = std::chrono::steady_clock::now();
    bench.step(view, 0.3);  // après le délai entre deux recalculs : seule la voix du réglage en cours est retraitée
    std::printf("   (timbre : %.1f ms pour un réglage retouché)\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count());
    CHECK(view.brightness(Curve::Current) > view.brightness(Curve::Initial) + 50.0);
    CHECK(view.shownDb(Curve::Current, 2) == before);  // départ de la glissade : rien n'a sauté
    const std::string text = view.explanation(kbve::viz::ViewLabels{});
    CHECK(text.find("800\xC2\xA0Hz") != std::string::npos && text.find("\xE2\x86\x92") != std::string::npos);
    // Mesures : la brillance d'abord, comparée au preset (retouché).
    const std::vector<kbve::viz::Metric> m = view.metrics(kbve::viz::ViewLabels{});
    CHECK(!m.empty() && m[0].label == kbve::viz::ViewLabels{}.brightness && !m[0].previous.empty());
    bench.step(view, 1.0);
    CHECK(view.shownDb(Curve::Current, 2) == view.levelDb(Curve::Current, 2));
    CHECK(view.levelDb(Curve::Current, 2) < view.levelDb(Curve::Initial, 2));  // graves coupés

    CHECK(view.state() == kbve::viz::ViewState::Live);

    // Voix tue longtemps : la vue s'arrête sur la dernière phrase, puis plus rien ne change (ni à redessiner).
    const std::vector<float> silence(static_cast<std::size_t>(5.0 * kRate), 0.0f);
    bench.feed(silence);
    bench.step(view, 1.0);
    const double kept = view.brightness(Curve::Current);
    const std::uint64_t revision = view.revision();
    bench.feed(silence);
    bench.step(view, 1.0);
    CHECK(view.hasData() && view.brightness(Curve::Current) == kept);
    CHECK(view.state() == kbve::viz::ViewState::Paused && view.revision() == revision && !view.animating());

    // Chaîne inactive : la voix est gardée sans traitement, puis tout est recalculé au retour.
    bench.chain.setActive(false);
    bench.settings(view, params, params);
    bench.step(view, 1.0);
    CHECK(view.brightness(Curve::Current) == kept);
    bench.chain.setActive(true);
    bench.step(view, 1.0);
    CHECK(view.brightness(Curve::Current) == view.brightness(Curve::Initial));

    RecordingCanvas c;
    view.setPointer(true, 300.0f, 150.0f);
    view.draw(c, 600.0f, 300.0f, kbve::viz::Theme::dark(), kbve::viz::ViewLabels{});
    CHECK(c.finite && c.polylines >= 3);
    RecordingCanvas tiny;
    view.draw(tiny, 60.0f, 40.0f, kbve::viz::Theme::light(), kbve::viz::ViewLabels{});
    CHECK(tiny.finite);
}

/// Roger Roger avec tous les modules actifs : chaque vue a quelque chose à montrer.
kbve::EngineParams allModules() {
    kbve::EngineParams e = kbve::presets::rogerRoger();
    e.bitcrusherEnabled = true;
    e.bitcrusher.rateHz = 6000.0;
    e.bitcrusher.bits = 5.0;
    e.compressor.amount = 1.0;
    return e;
}

/// Une vue de module, sa chaîne d'ombre et la voix de test : réglages, puis quelques images.
struct ModuleBench : ChainBench {
    explicit ModuleBench(kbve::viz::ChainView& view, const kbve::EngineParams& params, double dynamics = 0.0) {
        chain.prepare(kRate);
        chain.setActive(true);
        view.prepare(kRate);
        settings(view, params, params);
        // Voix de test ; avec `dynamics`, son volume varie lentement (passages forts et faibles).
        std::vector<float> x = voice(static_cast<int>(2.5 * kRate));
        for (std::size_t i = 0; i < x.size(); ++i)
            x[i] *= static_cast<float>(1.0 - dynamics * (0.5 + 0.5 * std::sin(2.0 * kPi * 1.3 * static_cast<double>(i) / kRate)));
        feed(x);
        for (int k = 0; k < 4; ++k) step(view, 0.3);
    }
    /// Un seul réglage retouché, puis le temps du recalcul.
    void retouch(kbve::viz::ChainView& view, const kbve::EngineParams& tuned, const kbve::EngineParams& saved) {
        settings(view, tuned, saved);
        step(view, 0.3);
        step(view, 0.3);
    }
};

/// Dessin à plusieurs tailles (dont les largeurs d'un panneau OBS : 320, 420, 560 px), pointeur au milieu puis
/// près du bord droit : rien de non fini, des courbes quand il y a la place, aucun texte hors de la vue.
void drawsEverywhere(kbve::viz::ChainView& view, bool stems = false) {
    for (float w : {50.0f, 320.0f, 420.0f, 560.0f, 640.0f})
        for (float h : {40.0f, 220.0f, 360.0f})
            for (float px : {0.5f, 0.92f}) {
                RecordingCanvas c(w, h);
                view.setPointer(true, px * w, 0.6f * h);
                view.draw(c, w, h, kbve::viz::Theme::dark(), kbve::viz::ViewLabels{});
                CHECK(c.finite);
                if (w >= 320.0f && h >= 220.0f) {
                    CHECK(stems ? c.lines >= 12 : c.polylines >= 2);  // courbes, ou barres (écho)
                    CHECK(c.overflows == 0);
                    if (c.overflows != 0)
                        for (const std::string& s : c.strings) std::fprintf(stderr, "      [%.0fx%.0f] %s\n", w, h, s.c_str());
                }
            }
}

void testModuleViews() {
    const kbve::EngineParams params = allModules();
    const kbve::viz::ViewLabels labels;

    {  // Compresseur : l'écart entre passages forts et faibles se resserre ; force à 0, il revient.
        kbve::viz::EnvelopeView view;
        ModuleBench bench(view, params, 0.95);
        CHECK(view.hasData());
        CHECK(view.gap(0) > 6.0 && view.gap(2) < view.gap(0) - 1.0);
        CHECK(view.gap(1) == view.gap(2));
        kbve::EngineParams soft = params;
        soft.compressor.amount = 0.0;
        bench.retouch(view, soft, params);
        CHECK(view.explained() == "compressor.amount");
        CHECK(std::fabs(view.gap(2) - view.gap(0)) < 0.5);
        CHECK(view.explanation(labels).find("\xE2\x86\x92") != std::string::npos);
        // Mesures : écart avant → après (la valeur d'entrée rappelée), réduction max, gain moyen, dosage souligné
        // pendant son geste.
        const std::vector<kbve::viz::Metric> m = view.metrics(labels);
        CHECK(m.size() == 4 && m[0].label == labels.gap && !m[0].previous.empty() && m[1].label == labels.maxReduction &&
              m[3].param == "compressor.amount");
        CHECK(!m[3].previous.empty());  // dosage retouché : celui du preset est rappelé
        CHECK(std::isfinite(view.meanGain()) && view.maxReduction() <= 0.0 && view.maxReduction() <= view.meanGain());
        drawsEverywhere(view);
    }
    {  // Coupe-bas : les graves sous la fréquence sont atténués ; la fréquence monte, l'atténuation la suit.
        kbve::viz::ResponseView view(kbve::viz::ResponseView::Kind::LowCut);
        ModuleBench bench(view, params);
        CHECK(view.hasData());
        CHECK(view.responseDb(1, 4000.0) - view.responseDb(1, 100.0) > 20.0);
        kbve::EngineParams higher = params;
        higher.filter.frequencyHz = 1200.0;
        bench.retouch(view, higher, params);
        CHECK(view.responseDb(1, 600.0) < view.responseDb(0, 600.0) - 3.0);
        const std::vector<kbve::viz::Metric> m = view.metrics(labels);
        CHECK(!m.empty() && m[0].value == "1200\xC2\xA0Hz" && !m[0].previous.empty() && m[0].param == "filter.frequency");
        CHECK(view.explanation(labels).find(labels.regionWords[0]) != std::string::npos);  // « graves −… dB »
        drawsEverywhere(view);
    }
    {  // Filtre de bande : bande passante au milieu, coupée aux deux bouts.
        kbve::viz::ResponseView view(kbve::viz::ResponseView::Kind::Band);
        ModuleBench bench(view, params);
        CHECK(view.responseDb(1, 50.0) < -6.0 && view.responseDb(1, 15000.0) < -6.0);
        CHECK(view.responseDb(1, 1500.0) > 2.0);  // résonance de +4 dB
        drawsEverywhere(view);
    }
    {  // Résonateur de KlubBot Original : pics aux harmoniques impaires (120, 359 Hz), creux entre elles ; il sonne.
        kbve::viz::ResponseView view(kbve::viz::ResponseView::Kind::Resonator);
        ModuleBench bench(view, kbve::presets::klubbotOriginal());
        const double f = kbve::presets::klubbotOriginal().resonator.frequencyHz;
        CHECK(view.responseDb(1, f) > view.responseDb(1, 2.0 * f) + 6.0);
        CHECK(view.responseDb(1, 3.0 * f) > view.responseDb(1, 2.0 * f) + 6.0);
        CHECK(view.ringMs() > 5.0 && view.ringMs() < 500.0);
        const std::vector<kbve::viz::Metric> m = view.metrics(labels);
        CHECK(m.size() == 3 && m[0].value.find("120") == 0 && m[1].value == std::string(labels.odd));
        drawsEverywhere(view);
    }
    {  // Modulateur en anneau : porteuse suiveuse, au tiers de la voix produite.
        kbve::viz::ScopeView view(kbve::viz::ScopeView::Kind::RingModulator);
        ModuleBench bench(view, params);
        CHECK(view.hasData());
        CHECK(view.carrierHz(1) > 30.0 && view.carrierHz(1) < 200.0);
        kbve::EngineParams fixed = params;
        fixed.ringModulator.trackRatio = 0.0;
        bench.retouch(view, fixed, params);
        CHECK(std::fabs(view.carrierHz(1) - 700.0) < 1e-6);
        const std::vector<kbve::viz::Metric> m = view.metrics(labels);
        CHECK(!m.empty() && m[0].value == "700\xC2\xA0Hz" && m[0].param == "ringmod.frequency");
        CHECK(view.description(labels) == labels.ringFixedText);
        drawsEverywhere(view);
    }
    {  // Bitcrusher : paliers et niveaux dans la phrase.
        kbve::viz::ScopeView view(kbve::viz::ScopeView::Kind::Bitcrusher);
        ModuleBench bench(view, params);
        CHECK(view.hasData());
        const std::vector<kbve::viz::Metric> m = view.metrics(labels);
        CHECK(!m.empty() && m[0].value == "6000\xC2\xA0Hz" && view.description(labels).find("32") != std::string::npos);
        drawsEverywhere(view);
    }
    {  // Saturation : seuil d'arrondi, part de la voix qui l'atteint ; plus de drive, seuil plus bas, part plus grande.
        kbve::viz::CurveView view;
        ModuleBench bench(view, params);
        CHECK(view.hasData());
        CHECK(view.knee() > 0.0 && view.share() >= 0.0 && view.share() <= 1.0);
        const double knee = view.knee(), share = view.share();
        kbve::EngineParams hot = params;
        hot.saturator.driveDb = 24.0;
        bench.retouch(view, hot, params);
        CHECK(view.knee() < knee && view.share() > share);
        CHECK(view.explained() == "saturator.drive");
        kbve::EngineParams even = hot;
        even.saturator.asymmetry = 0.0;
        bench.retouch(view, even, params);
        CHECK(std::fabs(view.knee(1) - view.knee(-1)) < 1e-3);  // sans asymétrie : un seul seuil
        // Asymétrie : les crêtes positives s'arrondissent plus tôt que les négatives ; deux seuils, deux pointillés.
        kbve::EngineParams bent = even;
        bent.saturator.asymmetry = 0.6;
        bench.retouch(view, bent, params);
        CHECK(view.knee(1) < view.knee(-1) - 0.005);
        CHECK(view.metrics(labels)[2].value.find(" / ") != std::string::npos);
        drawsEverywhere(view);
    }
    {  // Écho : répétitions au temps réglé, de plus en plus faibles ; plus renvoyées, plus nombreuses à s'entendre.
        kbve::viz::EchoView view;
        kbve::EngineParams echo = params;
        echo.delayEnabled = true;
        echo.delay.timeMs = 300.0;
        echo.delay.feedback = 0.4;
        echo.delay.mix = 0.5;
        ModuleBench bench(view, echo);
        CHECK(view.hasData());
        const auto& taps = view.taps(1);
        CHECK(taps.size() >= 3 && std::fabs(taps[0].seconds - 0.3) < 1e-9 && taps[1].db < taps[0].db - 3.0);
        CHECK(taps[0].db > -7.5 && taps[0].db < -5.5);                  // niveau 50 % : environ -6 dB à 1 kHz
        CHECK(std::fabs((taps[1].db - taps[0].db) - 20.0 * std::log10(0.4)) < 1.0);  // chaque passage : 40 %
        const int before = view.repeats(1);
        kbve::EngineParams longer = echo;
        longer.delay.feedback = 0.8;
        bench.retouch(view, longer, echo);
        CHECK(view.explained() == "delay.feedback" && view.repeats(1) > before && view.repeats(0) == before);
        const std::vector<kbve::viz::Metric> m = view.metrics(labels);
        CHECK(m.size() == 3 && m[0].value == "300\xC2\xA0ms" && !m[1].previous.empty() && m[1].param == "delay.feedback");
        CHECK(view.explanation(labels).find(std::to_string(view.repeats(1))) != std::string::npos);
        drawsEverywhere(view, true);
    }
    {  // Réverbération : durée mesurée proche du réglage ; plus longue, la courbe s'étire.
        kbve::viz::ReverbView view;
        kbve::EngineParams room = params;
        room.reverbEnabled = true;
        room.reverb.decaySeconds = 1.5;
        room.reverb.mix = 0.4;
        ModuleBench bench(view, room);
        CHECK(view.hasData());
        CHECK(view.decaySeconds(1) > 1.1 && view.decaySeconds(1) < 1.9);
        CHECK(view.levelDb(1, 0.01) < -100.0);  // pré-délai de 20 ms : rien tout de suite
        kbve::EngineParams hall = room;
        hall.reverb.decaySeconds = 3.0;
        bench.retouch(view, hall, room);
        CHECK(view.explained() == "reverb.decay" && view.decaySeconds(1) > view.decaySeconds(0) + 0.8);
        CHECK(view.levelDb(1, 1.5) > view.levelDb(0, 1.5) + 6.0);
        const std::vector<kbve::viz::Metric> m = view.metrics(labels);
        CHECK(m.size() == 3 && m[0].param == "reverb.decay" && !m[0].previous.empty() && m[0].value.find("\xC2\xA0s") != std::string::npos);
        drawsEverywhere(view);
    }
    {  // Module coupé : état « inactif », la phrase le dit, le tracé reste (estompé).
        kbve::viz::CurveView view;
        kbve::EngineParams off = params;
        off.saturatorEnabled = false;
        ModuleBench bench(view, off);
        CHECK(view.state() == kbve::viz::ViewState::Inactive);
        RecordingCanvas c(640.0f, 360.0f);
        view.draw(c, 640.0f, 360.0f, kbve::viz::Theme::dark(), labels);
        CHECK(c.drew(labels.frame.inactive) && c.drew("Module off") && c.polylines >= 2);
    }
    {  // États : pas de signal avant la voix ; en direct ; en pause après un long silence, sans rien à redessiner.
        kbve::viz::ResponseView view(kbve::viz::ResponseView::Kind::LowCut);
        ChainBench bench;
        bench.chain.prepare(kRate);
        bench.chain.setActive(true);
        view.prepare(kRate);
        bench.settings(view, params, params);
        bench.step(view, 0.1);
        CHECK(view.state() == kbve::viz::ViewState::NoSignal);
        RecordingCanvas empty(420.0f, 260.0f);
        view.draw(empty, 420.0f, 260.0f, kbve::viz::Theme::dark(), labels);
        // La courbe d'un filtre ne dépend pas de la voix : elle est montrée, l'état dit qu'aucune voix n'arrive.
        CHECK(empty.drew(labels.frame.noSignal) && empty.polylines >= 2 && empty.overflows == 0);
        bench.feed(voice(static_cast<int>(1.5 * kRate)));
        bench.step(view, 0.3);
        CHECK(view.state() == kbve::viz::ViewState::Live);
        bench.feed(std::vector<float>(static_cast<std::size_t>(3.0 * kRate), 0.0f));
        for (int k = 0; k < 4; ++k) bench.step(view, 0.5);
        CHECK(view.state() == kbve::viz::ViewState::Paused && !view.animating());
        const std::uint64_t revision = view.revision();
        bench.step(view, 0.5);
        CHECK(view.revision() == revision);
        // Le titre ouvre le choix de la vue.
        view.setTitle("Low cut", true);
        RecordingCanvas c(420.0f, 260.0f);
        view.draw(c, 420.0f, 260.0f, kbve::viz::Theme::dark(), labels);
        CHECK(c.drew("Low cut") && c.drew(labels.frame.paused) && view.titleHit(12.0f, 10.0f) && !view.titleHit(400.0f, 100.0f));
    }
}

void testPresetView() {
    using kbve::viz::ViewState;
    const kbve::viz::PresetLabels labels;
    const kbve::EngineParams demon = kbve::presets::demon();
    kbve::viz::PresetView view;
    view.prepare(kRate, 2);
    view.setTitle("Preset", true);
    view.setPreset({"Demon", "Creatures", "An abyssal voice, deep and rough.", false});
    view.setSettings(demon, demon);

    // Pastilles : les modules actifs, dans l'ordre du traitement, avec leur valeur.
    const auto chips = view.chips(labels);
    std::string order;
    for (const auto& chip : chips) order += chip.module + " ";
    CHECK(order == "pitch compressor ringmod saturator band reverb ");
    CHECK(chips[0].value == "\xE2\x88\x92" "12\xC2\xA0st" && chips.back().value == "3.5\xC2\xA0s");
    bool clean = true;
    for (const auto& chip : chips) clean = clean && !chip.retouched;
    CHECK(clean);

    // Pas encore de son : « pas de signal », niveaux vides, la phrase d'aide.
    CHECK(view.state() == ViewState::NoSignal);
    {
        RecordingCanvas c(420.0f, 280.0f);
        view.draw(c, 420.0f, 280.0f, kbve::viz::Theme::dark(), labels);
        CHECK(c.drew("Demon") && c.drew("An abyssal voice") && c.drew(labels.frame.noSignal) && !c.drew(labels.quick));
        CHECK(c.overflows == 0);
    }

    // Niveaux : moyenne lissée et crête maintenue, en dBFS.
    for (int k = 0; k < 100; ++k) {  // 100 blocs de 10 ms : entrée moyenne -20 dB, crête -6 dB ; sortie -14 / -3 dB
        kbve::LevelFrame f;
        f.samples = 2 * 441;
        f.inputPeak = 0.5f;
        f.inputSquares = 0.01f * static_cast<float>(f.samples);
        f.outputPeak = 0.7f;
        f.outputSquares = 0.04f * static_cast<float>(f.samples);
        view.pushLevels(f);
    }
    CHECK(view.state() == ViewState::Live);
    CHECK(std::fabs(view.inputAverageDb() + 20.0) < 0.5 && std::fabs(view.inputPeakDb() + 6.02) < 0.05);
    CHECK(std::fabs(view.outputAverageDb() + 14.0) < 0.5);

    // Un réglage retouché : sa pastille porte le point (et le dit en mots), le geste la souligne ; « modifié ».
    kbve::EngineParams longer = demon;
    longer.reverb.decaySeconds = 5.0;
    view.setSettings(longer, demon);
    view.setPreset({"Demon", "Creatures", "An abyssal voice, deep and rough.", true});
    view.setQuick({80.0, 2.0, 0.0});
    const auto after = view.chips(labels);
    CHECK(after.back().retouched && !after.front().retouched);
    for (float w : {320.0f, 420.0f, 560.0f}) {
        RecordingCanvas c(w, 280.0f);
        view.draw(c, w, 280.0f, kbve::viz::Theme::dark(), labels);
        CHECK(c.finite && c.overflows == 0);
        CHECK(c.drew(labels.modified) && c.drew(labels.revert) && c.drew(labels.input) && c.drew(labels.output));
        if (w >= 420.0f) CHECK(c.drew(labels.quick));
        if (c.overflows != 0)
            for (const std::string& s : c.strings) std::fprintf(stderr, "      [%.0f] %s\n", w, s.c_str());
    }
    CHECK(view.summary(labels).find(labels.retouched) != std::string::npos && view.summary(labels).find("Demon") == 0);

    // Clic et clavier : la pastille sous le point, le focus qui parcourt la chaîne.
    std::string first;
    for (float y = 0.0f; y < 280.0f && first.empty(); y += 1.0f) first = view.moduleAt(14.0f, y);
    CHECK(first == "pitch");
    view.moveFocus(1);
    CHECK(view.focusedModule() == "pitch");
    view.moveFocus(-1);
    CHECK(view.focusedModule() == "reverb");
    bool revert = false;
    for (float x = 0.0f; x < 560.0f && !revert; x += 2.0f)
        for (float y = 0.0f; y < 120.0f && !revert; y += 2.0f) revert = view.revertHit(x, y);
    CHECK(revert);

    // Sortie près de 0 dB : alerte écrite, pas seulement une couleur.
    kbve::LevelFrame hot;
    hot.samples = 882;
    hot.inputPeak = 0.5f;
    hot.inputSquares = 0.01f * 882.0f;
    hot.outputPeak = 0.95f;
    hot.outputSquares = 0.1f * 882.0f;
    view.pushLevels(hot);
    {
        RecordingCanvas c(420.0f, 280.0f);
        view.draw(c, 420.0f, 280.0f, kbve::viz::Theme::dark(), labels);
        CHECK(c.drew(labels.nearClip));
    }

    // Silence plus d'une seconde : « en pause » ; filtre désactivé dans OBS : « inactif », la phrase le dit.
    kbve::LevelFrame quiet;
    quiet.samples = 882;
    for (int k = 0; k < 150; ++k) view.pushLevels(quiet);
    CHECK(view.state() == ViewState::Paused);
    view.setFilterEnabled(false);
    CHECK(view.state() == ViewState::Inactive);
    RecordingCanvas c(420.0f, 280.0f);
    view.draw(c, 420.0f, 280.0f, kbve::viz::Theme::dark(), labels);
    CHECK(c.drew(labels.frame.inactive) && c.drew("Filter off"));
}

// --- Version 0.2 : vue du de-esser, pastilles des nouveaux réglages, vue Latence et CPU ---

void testDeEsserView() {
    // Voix de test et sifflantes (7 kHz, 80 ms toutes les 400 ms) : la vue voit la bande baisser là où elles passent ;
    // réduction maximale à zéro, plus rien n'est réduit, et le preset (enregistré) garde sa réduction.
    kbve::EngineParams e = kbve::presets::cleanSpeech();
    e.deEsser.thresholdDb = -40.0;
    e.deEsser.rangeDb = 8.0;
    kbve::viz::DeEsserView view;
    ChainBench bench;
    bench.chain.prepare(kRate);
    bench.chain.setActive(true);
    view.prepare(kRate);
    bench.settings(view, e, e);
    std::vector<float> x = voice(static_cast<int>(2.5 * kRate));
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double t = static_cast<double>(i) / kRate;
        if (std::fmod(t, 0.4) < 0.08) x[i] += static_cast<float>(0.2 * std::sin(2.0 * kPi * 7000.0 * t));
    }
    bench.feed(x);
    for (int k = 0; k < 4; ++k) bench.step(view, 0.3);
    CHECK(view.hasData());
    CHECK(view.reducedShare(1) > 0.05 && view.reducedShare(1) < 0.6);
    CHECK(view.maxReduction() < -2.0);
    CHECK(view.reducedShare(0) == view.reducedShare(1));
    kbve::EngineParams none = e;
    none.deEsser.rangeDb = 0.0;
    bench.settings(view, none, e);
    bench.step(view, 0.3);
    bench.step(view, 0.3);
    CHECK(view.explained() == "deesser.range");
    CHECK(view.reducedShare(1) == 0.0 && view.reducedShare(0) > 0.05 && view.maxReduction() == 0.0);
    const kbve::viz::ViewLabels labels;
    const std::vector<kbve::viz::Metric> m = view.metrics(labels);
    CHECK(m.size() == 4 && m[0].label == labels.sibilance && !m[0].previous.empty() && m[2].param == "deesser.threshold");
    CHECK(view.description(labels) == labels.deesserText);
    drawsEverywhere(view);
}

void testNewChips() {
    // Clean Speech : compression classique (taux), coupe-bas, de-esser (fréquence et réduction maximale).
    const kbve::viz::PresetLabels labels;
    const kbve::EngineParams clean = kbve::presets::cleanSpeech();
    kbve::viz::PresetView view;
    view.prepare(kRate, 2);
    view.setSettings(clean, clean);
    const auto chips = view.chips(labels);
    std::string order;
    for (const auto& chip : chips) order += chip.module + " ";
    CHECK(order == "compressor filter deesser ");
    CHECK(chips.size() == 3 && chips[0].value == "2.5:1" && chips[2].value == "6\xC2\xA0kHz \xC2\xB7 \xE2\x88\x92" "6\xC2\xA0" "dB");
    // Courbe KlubBot et compression classique ensemble : les deux.
    kbve::EngineParams both = kbve::presets::klubbotOriginal();
    both.compressor.ratio = 3.0;
    view.setSettings(both, both);
    bool found = false;
    for (const auto& chip : view.chips(labels))
        if (chip.module == "compressor") found = chip.value == "100%" " \xC2\xB7 " "3:1";
    CHECK(found);
}

void testPerformanceView() {
    using kbve::viz::ViewState;
    const kbve::viz::PerformanceLabels labels;
    kbve::viz::PerformanceView view;
    view.prepare(48000.0);
    view.setTitle("Latency and CPU", true);
    view.setLatency(1144);
    // Latence du traitement : exacte, en ms ; le décalage conseillé la compense, arrondi à la ms.
    CHECK(std::fabs(view.processingMs() - 1144.0 / 48.0) < 1e-9);
    CHECK(view.compensationMs() == 24.0);
    CHECK(view.state() == ViewState::NoSignal && view.averageLoad() < 0.0 && view.peakLoad() < 0.0);
    {
        RecordingCanvas c(320.0f, 360.0f);
        view.draw(c, 320.0f, 360.0f, kbve::viz::Theme::dark(), labels);
        CHECK(c.finite && c.overflows == 0 && c.drew(labels.waiting) && c.drew("23.8\xC2\xA0ms"));
    }
    // CPU : 200 blocs de 10 ms à 0,1 ms de calcul (1 %), dont un à 1 ms (10 %) : moyenne sur la dernière seconde,
    // pointe sur 3 s ; trois secondes plus tard, la pointe est oubliée.
    for (int k = 0; k < 200; ++k) view.pushLoad({k == 150 ? 1e-3f : 1e-4f, 480});
    CHECK(view.state() == ViewState::Live);
    CHECK(std::fabs(view.averageLoad() - (99.0 * 1e-4 + 1e-3) / 1.0) < 2e-5);
    CHECK(std::fabs(view.peakLoad() - 0.1) < 1e-6);
    CHECK(view.blockFrames() == 480 && std::fabs(view.blockMs() - 10.0) < 1e-9 && std::fabs(view.blockComputeMs() - 0.1) < 1e-6);
    for (int k = 0; k < 300; ++k) view.pushLoad({1e-4f, 480});
    CHECK(std::fabs(view.peakLoad() - 0.01) < 1e-6 && std::fabs(view.averageLoad() - 0.01) < 1e-6);
    view.pushLoad({-1.0f, 480});  // mesure invalide : ignorée
    view.pushLoad({1e-4f, 0});
    CHECK(std::fabs(view.averageLoad() - 0.01) < 1e-6);
    // Hôte : décalage et tampon sont des réglages, jamais additionnés ; tampon variable : sa valeur du moment est inconnue.
    kbve::viz::HostLatency host;
    host.hasSyncOffset = true;
    host.syncOffsetMs = 0.0;
    host.hasBuffering = true;
    host.bufferingMs = 960.0;
    host.bufferingFixed = false;
    view.setHost(host);
    for (float w : {50.0f, 320.0f, 420.0f, 560.0f})
        for (float h : {40.0f, 220.0f, 480.0f}) {
            RecordingCanvas c(w, h);
            view.draw(c, w, h, kbve::viz::Theme::light(), labels);
            CHECK(c.finite);
            if (w >= 320.0f && h >= 220.0f) {
                CHECK(c.overflows == 0);
                CHECK(c.drew("23.8\xC2\xA0ms") && c.drew(labels.measured) && c.drew("1\xC2\xA0%"));
                if (c.overflows != 0)
                    for (const std::string& s : c.strings) std::fprintf(stderr, "      [%.0fx%.0f] %s\n", w, h, s.c_str());
            }
            if (w >= 420.0f && h >= 480.0f) CHECK(c.drew(labels.notPublished) && c.drew("24\xC2\xA0ms"));
        }
    const std::string s = view.summary(labels);
    CHECK(s.find("23.8\xC2\xA0ms") != std::string::npos && s.find("960\xC2\xA0ms") != std::string::npos &&
          s.find(labels.setting) != std::string::npos && s.find(labels.measured) != std::string::npos);
    // Conseil relatif : la source a déjà un décalage (une caméra en demande un) ; la vue dit de combien le baisser et
    // rappelle sa valeur actuelle, sans prétendre savoir s'il est compensé.
    host.syncOffsetMs = 120.0;
    view.setHost(host);
    {
        RecordingCanvas c(560.0f, 480.0f);
        view.draw(c, 560.0f, 480.0f, kbve::viz::Theme::dark(), labels);
        CHECK(c.drew("24\xC2\xA0ms") && c.drew("120\xC2\xA0ms"));
    }
    // Plus de bloc depuis une seconde : en pause (source arrêtée).
    view.animate(1.5);
    CHECK(view.state() == ViewState::Paused);
}

void testSoloResponse() {
    // Courbe d'un module seul : les autres modules (de-esser, écho, réverbération compris) et les réglages d'ensemble
    // n'y entrent pas. Clean Speech : le de-esser, déclenché par l'impulsion, ne creuse plus les aigus du coupe-bas, et
    // le volume des réglages rapides ne décale pas la courbe.
    {
        kbve::viz::ResponseView view(kbve::viz::ResponseView::Kind::LowCut);
        kbve::EngineParams p = kbve::presets::cleanSpeech();
        p.master.outputDb = 6.0;
        ModuleBench bench(view, p);
        CHECK(std::fabs(view.responseDb(1, 10000.0) - view.responseDb(1, 2000.0)) < 0.3);
        CHECK(view.responseDb(1, 2000.0) < 0.0);  // le gain du coupe-bas lui-même (−3,46 dB), pas +6 dB
    }
    // Cathédrale : la courbe du filtre de bande est la même avec ou sans la réverbération du preset.
    {
        const kbve::EngineParams with = kbve::presets::cathedrale();
        kbve::EngineParams without = with;
        without.reverbEnabled = false;
        kbve::viz::ResponseView a(kbve::viz::ResponseView::Kind::Band), b(kbve::viz::ResponseView::Kind::Band);
        ModuleBench benchA(a, with), benchB(b, without);
        bool same = true;
        for (double hz : {300.0, 1000.0, 3000.0, 8000.0}) same = same && std::fabs(a.responseDb(1, hz) - b.responseDb(1, hz)) < 0.01;
        CHECK(same);
    }
}

void testModuleViewRegistry() {
    // Chaque module du registre a sa vue (sauf la hauteur, qui a la sienne à part) : un module ajouté sans vue se voit.
    bool all = true;
    for (const kbve::ModuleInfo& m : kbve::kModules) {
        const bool pitch = std::strcmp(m.id, "pitch") == 0;
        const bool has = kbve::viz::makeModuleView(m.id) != nullptr;
        all = all && (pitch ? !has : has);
        if (pitch == has) std::fprintf(stderr, "   (vue du module %s)\n", m.id);
    }
    CHECK(all && kbve::viz::makeModuleView("inconnu") == nullptr);
}

}  // namespace

/// Somme d'un canal d'une image (prémultiplié), sur un rectangle de pixels.
double channelSum(const kbve::viz::Image& image, int channel, int x0, int y0, int x1, int y1) {
    double sum = 0.0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) sum += image.pixel(x, y)[channel];
    return sum;
}

void testRaster() {
    // Moteur des matières (Raster.h) : formes lissées à l'aire exacte, ombres floues qui gardent leur masse, ombres
    // intérieures nulles loin des bords, dégradés justes à leurs arrêts, grain conforme à celui de Chrome.
    using namespace kbve::viz;
    const Rgba white = rgb255(255, 255, 255);
    {
        Image image(64, 64);
        Painter painter(image, 1.0f);
        painter.box({10.25f, 8.5f, 20.5f, 13.25f, 0.0f, Gradient::solid(white), false, {}, 1.0f, {}, -1.0f});
        // Calé sur les pixels, comme dans un navigateur : de 10 à 31 et de 9 à 22, bords nets.
        CHECK(channelSum(image, 3, 0, 0, 64, 64) == 21.0 * 13.0 && image.pixel(10, 9)[3] == 1.0f && image.pixel(31, 9)[3] == 0.0f);
    }
    {
        Image image(80, 80);
        Painter painter(image, 2.0f);  // densité 2 : un cercle de rayon 15 (30 pixels physiques)
        painter.box({5.0f, 5.0f, 30.0f, 30.0f, 15.0f, Gradient::solid(white), false, {}, 1.0f, {}, -1.0f});
        const double area = 3.14159265358979 * 30.0 * 30.0;
        CHECK(std::fabs(channelSum(image, 3, 0, 0, 80, 80) - area) / area < 0.005);
    }
    {
        // Ombre portée loin de sa boîte (décalée de 60) : floue, elle garde l'aire de la boîte, centrée là où il faut.
        Image image(120, 60);
        Painter painter(image, 1.0f);
        painter.box({10.0f, 20.0f, 20.0f, 20.0f, 4.0f, Gradient::solid({0, 0, 0, 0}), false,
                     {{60.0f, 0.0f, 10.0f, 0.0f, rgb255(0, 0, 0, 1.0f), false}}, 1.0f, {}, -1.0f});
        const double mass = channelSum(image, 3, 50, 0, 120, 60);
        const double area = 20.0 * 20.0 - (4.0 - 3.14159265) * 4.0 * 4.0;  // carré aux coins arrondis de rayon 4
        CHECK(std::fabs(mass - area) / area < 0.02);
        CHECK(std::fabs(channelSum(image, 3, 50, 0, 80, 60) - channelSum(image, 3, 80, 0, 110, 60)) < 1.0);  // symétrique
    }
    {
        // Ombre intérieure floue : nulle au centre d'une grande boîte, forte au bord.
        Image image(100, 100);
        Painter painter(image, 1.0f);
        painter.box({0.0f, 0.0f, 100.0f, 100.0f, 0.0f, Gradient::solid(white), false,
                     {{0.0f, 0.0f, 8.0f, 0.0f, rgb255(0, 0, 0, 0.5f), true}}, 1.0f, {}, -1.0f});
        CHECK(image.pixel(50, 50)[0] == 1.0f && image.pixel(0, 50)[0] < 0.8f && image.pixel(0, 50)[0] > 0.5f);
    }
    {
        // Dégradé à trois arrêts : les couleurs aux arrêts, au niveau près.
        Image image(10, 101);
        Painter painter(image, 1.0f);
        painter.box({0.0f, 0.0f, 10.0f, 101.0f, 0.0f,
                     Gradient::linear(180.0f, {{rgb255(0, 0, 0), 0.0f}, {rgb255(200, 100, 50), 0.5f}, {rgb255(0, 0, 0), 1.0f}}), false, {}, 1.0f, {}, -1.0f});
        const std::vector<std::uint8_t> px = image.toRgba8(false);
        const std::size_t mid = (50 * 10 + 5) * 4;
        CHECK(std::abs(px[mid] - 200) <= 1 && std::abs(px[mid + 1] - 100) <= 1 && std::abs(px[mid + 2] - 50) <= 1);
        CHECK(px[0] <= 2 && px[(100 * 10) * 4] <= 2);
    }
    {
        // Grain : la tuile de la maquette posée sur du noir a la moyenne et l'écart type mesurés sur Chrome (73,8 et
        // 15,9 sur le rouge, à 1 et 0,5 près), et la même grosseur (voisins peu corrélés) ; deux calculs donnent la même
        // tuile ; ses bords se raccordent (raccord comparable à l'écart entre voisins).
        const Grain grain;
        Image image(500, 500);
        Painter painter(image, 1.0f, &grain);
        painter.box({0.0f, 0.0f, 500.0f, 500.0f, 0.0f, Gradient::solid(rgb255(0, 0, 0, 0.0f)), true, {}, 1.0f, {}, -1.0f});
        const std::vector<std::uint8_t> px = image.toRgba8(true);
        double sum = 0.0, squares = 0.0, neighbour = 0.0, seam = 0.0;
        for (int y = 0; y < 500; ++y)
            for (int x = 0; x < 500; ++x) {
                const double v = px[(static_cast<std::size_t>(y) * 500 + x) * 4];
                sum += v;
                squares += v * v;
                if (x > 0) neighbour += std::fabs(v - px[(static_cast<std::size_t>(y) * 500 + x - 1) * 4]);
            }
        for (int y = 0; y < 500; ++y)
            seam += std::fabs(static_cast<double>(px[(static_cast<std::size_t>(y) * 500) * 4]) - px[(static_cast<std::size_t>(y) * 500 + 499) * 4]);
        const double mean = sum / 250000.0, sd = std::sqrt(squares / 250000.0 - mean * mean);
        CHECK(std::fabs(mean - 73.8) < 1.0 && std::fabs(sd - 15.9) < 0.5);
        CHECK(seam / 500.0 < 2.0 * neighbour / (500.0 * 499.0));
        const Grain again;
        CHECK(std::memcmp(grain.at(123, 45), again.at(123, 45), 4 * sizeof(float)) == 0 && grain.at(623, 545)[0] == grain.at(123, 45)[0]);
    }
    {
        // Dégradés radiaux, comme en CSS : ellipse « 120% 90% at 50% 0% » (rayons en fractions de la boîte) ; cercle
        // « circle at 40% 35% », jusqu'au coin le plus éloigné. Rouge de 200 à 0 sur le rayon : 200 × (1 − t).
        const auto red = [](const Image& image, int x, int y) { return 255.0 * image.pixel(x, y)[0]; };
        Image image(100, 100);
        Painter painter(image, 1.0f);
        painter.box({0.0f, 0.0f, 100.0f, 100.0f, 0.0f, Gradient::ellipse(0.5f, 0.0f, 1.2f, 0.9f, {{rgb255(200, 0, 0), 0.0f}, {rgb255(0, 0, 0), 1.0f}}),
                     false, {}, 1.0f, {}, -1.0f});
        const double t = std::sqrt(std::pow(49.5 / 120.0, 2.0) + std::pow(50.5 / 90.0, 2.0));
        CHECK(std::fabs(red(image, 0, 50) - 200.0 * (1.0 - t)) < 0.6 && red(image, 50, 0) > 198.0);
        Image round(10, 10);
        Painter circle(round, 1.0f);
        circle.box({0.0f, 0.0f, 10.0f, 10.0f, 0.0f, Gradient::circle(0.4f, 0.35f, {{rgb255(200, 0, 0), 0.0f}, {rgb255(0, 0, 0), 1.0f}}), false, {}, 1.0f, {}, -1.0f});
        const double far = std::sqrt(6.0 * 6.0 + 6.5 * 6.5), at = std::sqrt(5.5 * 5.5 + 6.0 * 6.0) / far;
        CHECK(std::fabs(red(round, 9, 9) - 200.0 * (1.0 - at)) < 0.6);
    }
    {
        // Matières du kit (Materials.h) : le cadre couvre toute la fenêtre, plus clair en haut ; le panneau clair est
        // plus clair que le sombre ; la tuile choisie se lève de 2 px ; un voyant allumé luit autour de lui, éteint non.
        namespace m = kbve::viz::material;
        const Grain grain;
        Image window(200, 120);
        Painter painter(window, 1.0f, &grain);
        painter.box(m::frame(200.0f, 120.0f));
        bool opaque = true;
        for (int y = 0; y < 120; ++y)
            for (int x = 0; x < 200; ++x) opaque = opaque && window.pixel(x, y)[3] > 0.999f;
        CHECK(opaque && channelSum(window, 1, 0, 10, 200, 20) > channelSum(window, 1, 0, 100, 200, 110));
        Image light(60, 60), dark(60, 60);
        Painter(light, 1.0f).box(m::modulePanel(10.0f, 10.0f, 40.0f, 40.0f, m::Tokens::light()));
        Painter(dark, 1.0f).box(m::modulePanel(10.0f, 10.0f, 40.0f, 40.0f, m::Tokens::dark()));
        CHECK(light.pixel(30, 30)[1] > 0.6f && dark.pixel(30, 30)[1] < 0.25f);
        CHECK(m::tile(10.0f, 10.0f, 68.0f, 68.0f, m::TileState::Selected).y == 8.0f && m::tile(10.0f, 10.0f, 68.0f, 68.0f, m::TileState::Normal).y == 10.0f);
        Image on(30, 30), off(30, 30);
        Painter(on, 1.0f).box(m::led(15.0f, 15.0f, 7.0f, true));
        Painter(off, 1.0f).box(m::led(15.0f, 15.0f, 7.0f, false));
        CHECK(on.pixel(21, 15)[3] > 0.05f && off.pixel(21, 15)[3] < 0.005f);
        // Temps de calcul : la tuile de grain (une fois par programme), puis le boîtier de la fenêtre du plugin (760 × 440
        // à 150 %), refait à chaque redimensionnement.
        const auto t0 = std::chrono::steady_clock::now();
        const Grain& shared = m::grain();
        const auto t1 = std::chrono::steady_clock::now();
        Image plugin(1140, 660);
        Painter(plugin, 1.5f, &shared).box(m::frame(760.0f, 440.0f));
        const auto t2 = std::chrono::steady_clock::now();
        std::printf("   (matières : %.1f ms pour la tuile de grain, %.1f ms pour le boîtier de la fenêtre, 760 × 440 à 150 %%)\n",
                    std::chrono::duration<double, std::milli>(t1 - t0).count(), std::chrono::duration<double, std::milli>(t2 - t1).count());
    }
}

void testRasterPrimitives() {
    // Les pièces des commandes : anneau à dégradés coniques (masque radial, secteur), boîte tournée, trait et polygone
    // lissés, flou, ombre d'un calque, composition, découpe arrondie, filtres de couleur.
    using namespace kbve::viz;
    const Rgba white = rgb255(255, 255, 255);
    {
        Image image(40, 40);
        Ring r;
        r.cx = 20.0f;
        r.cy = 20.0f;
        r.radius = 15.0f;
        r.thickness = 4.0f;
        r.layers = {{0.0f, {{white, 0.0f}, {white, 360.0f}}, false}};
        Painter(image, 1.0f).ring(r);
        // Plein dans l'épaisseur, vide au centre et au-dehors.
        CHECK(image.pixel(20, 7)[3] > 0.99f && image.pixel(20, 20)[3] == 0.0f && image.pixel(20, 3)[3] < 0.01f);
        Image sector(40, 40);
        r.sectorStart = 0.0f;  // de midi à trois heures, sens des aiguilles d'une montre
        r.sectorSpan = 90.0f;
        Painter(sector, 1.0f).ring(r);
        CHECK(sector.pixel(29, 11)[3] > 0.9f && sector.pixel(20, 32)[3] == 0.0f && sector.pixel(7, 20)[3] == 0.0f);
    }
    {
        // Une barre couchée tournée d'un quart de tour autour de son centre : debout.
        Image image(40, 40);
        Box bar;
        bar.x = 10.0f;
        bar.y = 18.0f;
        bar.w = 20.0f;
        bar.h = 4.0f;
        bar.background = Gradient::solid(white);
        Painter(image, 1.0f).box(bar, 90.0f, {20.0f, 20.0f});
        CHECK(image.pixel(19, 12)[3] > 0.9f && image.pixel(12, 19)[3] < 0.05f);
        CHECK(std::fabs(channelSum(image, 3, 0, 0, 40, 40) - 80.0) < 2.0);  // l'aire ne change pas
    }
    {
        // Polygone : l'aire exacte ; trait de 2 px aux bouts ronds : 20 × 2 plus un disque de rayon 1.
        Image square(40, 40), line(40, 40);
        Painter(square, 1.0f).polygon({{10.0f, 10.0f}, {30.0f, 10.0f}, {30.0f, 30.0f}, {10.0f, 30.0f}}, white);
        CHECK(std::fabs(channelSum(square, 3, 0, 0, 40, 40) - 400.0) < 4.0);
        Painter(line, 1.0f).stroke({{10.0f, 20.0f}, {30.0f, 20.0f}}, 2.0f, white);
        CHECK(std::fabs(channelSum(line, 3, 0, 0, 40, 40) - (40.0 + 3.14159265)) < 1.5);
    }
    {
        // Flou et ombre d'un calque : la masse se garde ; composition avec une opacité ; découpe ; filtres.
        Image image(40, 40);
        Painter(image, 1.0f).polygon({{18.0f, 18.0f}, {22.0f, 18.0f}, {22.0f, 22.0f}, {18.0f, 22.0f}}, white);
        const Image shadow = dropShadow(image, 5.0f, 0.0f, 1.0f, rgb255(0, 0, 0, 1.0f));
        CHECK(std::fabs(channelSum(shadow, 3, 0, 0, 40, 40) - 16.0) < 0.3 && shadow.pixel(25, 20)[3] > shadow.pixel(20, 20)[3]);
        blur(image, 2.0f);
        CHECK(std::fabs(channelSum(image, 3, 0, 0, 40, 40) - 16.0) < 0.2 && image.pixel(20, 20)[3] < 0.5f);
        Image source(4, 4), target(10, 10);
        Painter(source, 1.0f).polygon({{0.0f, 0.0f}, {4.0f, 0.0f}, {4.0f, 4.0f}, {0.0f, 4.0f}}, rgb255(255, 0, 0));
        composite(target, source, 3, 3, 0.5f);
        CHECK(std::fabs(target.pixel(4, 4)[3] - 0.5f) < 1e-5f && std::fabs(target.pixel(4, 4)[0] - 0.5f) < 1e-5f && target.pixel(0, 0)[3] == 0.0f);
        grayscale(target, 1.0f);
        CHECK(std::fabs(target.pixel(4, 4)[0] - target.pixel(4, 4)[1]) < 1e-5f && std::fabs(target.pixel(4, 4)[1] - target.pixel(4, 4)[2]) < 1e-5f);
        brightness(target, 10.0f);
        CHECK(target.pixel(4, 4)[0] <= target.pixel(4, 4)[3] + 1e-6f);  // prémultiplié : jamais plus que l'opacité
        opacity(target, 0.5f);
        CHECK(std::fabs(target.pixel(4, 4)[3] - 0.25f) < 1e-5f);
        Image full(40, 40);
        Painter(full, 1.0f).polygon({{0.0f, 0.0f}, {40.0f, 0.0f}, {40.0f, 40.0f}, {0.0f, 40.0f}}, white);
        clipToRoundedRect(full, 1.0f, 10.0f, 10.0f, 20.0f, 20.0f, 0.0f);
        CHECK(std::fabs(channelSum(full, 3, 0, 0, 40, 40) - 400.0) < 2.0 && full.pixel(5, 5)[3] == 0.0f);
        Image pill(40, 40);
        Painter(pill, 1.0f).polygon({{0.0f, 0.0f}, {40.0f, 0.0f}, {40.0f, 40.0f}, {0.0f, 40.0f}}, white);
        clipToRoundedRect(pill, 1.0f, 0.0f, 10.0f, 40.0f, 20.0f, 999.0f);  // rayon ramené à la moitié de la hauteur
        CHECK(std::fabs(channelSum(pill, 3, 0, 0, 40, 40) - (20.0 * 20.0 + 3.14159265 * 100.0)) < 4.0);
    }
}

namespace ui {

using namespace kbve::viz;

PointerEvent press(PointerAction action, Point at, int clicks = 1, bool shift = false) {
    PointerEvent e;
    e.action = action;
    e.at = at;
    e.clicks = clicks;
    e.modifiers.shift = shift;
    return e;
}
/// Un clic : appui puis relâchement au même endroit.
void click(Surface& s, Point at, int clicks = 1) {
    s.pointer(press(PointerAction::Down, at, clicks));
    s.pointer(press(PointerAction::Up, at, clicks));
}
KeyEvent keyOf(Key key, char32_t character = 0, bool shift = false) {
    KeyEvent e;
    e.key = key;
    e.character = character;
    e.modifiers.shift = shift;
    return e;
}
void type(Surface& s, const char* ascii) {
    for (const char* p = ascii; *p != '\0'; ++p) s.key(keyOf(Key::Character, static_cast<char32_t>(*p)));
}
WheelEvent wheelOf(Point at, float steps, bool shift = false) {
    WheelEvent e;
    e.at = at;
    e.steps = steps;
    e.modifiers.shift = shift;
    return e;
}
bool approx(double a, double b) { return std::fabs(a - b) < 1e-9; }

}  // namespace ui

void testControls() {
    using namespace kbve::viz;
    using namespace ui;
    {
        // Potard : toute la course en 180 px, 900 px avec Maj (pris en route sans saut), au-delà la butée ; double-clic :
        // la valeur du preset ; un seul geste (début, fin) par glisser.
        Surface s;
        Knob k(Knob::Size::M);
        k.frame = {0.0f, 0.0f, Knob::columnWidth(Knob::Size::M), Knob::columnHeight(Knob::Size::M)};
        s.add(k);
        int begins = 0, ends = 0, changes = 0;
        k.onBegin = [&] { ++begins; };
        k.onEnd = [&] { ++ends; };
        k.onChange = [&](double n) {
            ++changes;
            k.setValue(n);  // le propriétaire confirme
        };
        k.setValue(0.0);
        k.setPreset(0.7);
        const Point c = k.dialCenter();
        s.pointer(press(PointerAction::Down, c));
        s.pointer(press(PointerAction::Move, {c.x, c.y - 90.0f}));
        CHECK(approx(k.value(), 0.5) && begins == 1 && ends == 0);
        s.pointer(press(PointerAction::Move, {c.x + 200.0f, c.y - 400.0f}));  // hors du potard : la capture suit
        CHECK(k.value() == 1.0);
        s.pointer(press(PointerAction::Up, {c.x + 200.0f, c.y - 400.0f}));
        CHECK(begins == 1 && ends == 1);
        k.setValue(0.0);
        s.pointer(press(PointerAction::Down, c));
        s.pointer(press(PointerAction::Move, {c.x, c.y - 18.0f}));
        s.pointer(press(PointerAction::Move, {c.x, c.y - 18.0f}, 1, true));  // Maj prise en route : pas de saut
        CHECK(approx(k.value(), 0.1));
        s.pointer(press(PointerAction::Move, {c.x, c.y - 108.0f}, 1, true));
        CHECK(approx(k.value(), 0.2));
        s.pointer(press(PointerAction::Up, {c.x, c.y - 108.0f}, 1, true));
        click(s, c, 2);
        CHECK(approx(k.value(), 0.7) && begins == 3 && ends == 3);

        // Molette : 1 % par cran, 0,2 % avec Maj ; un réglage par pas avance d'un pas par cran entier.
        k.setValue(0.5);
        CHECK(s.wheel(wheelOf(c, 1.0f)) && approx(k.value(), 0.51));
        CHECK(s.wheel(wheelOf(c, -1.0f, true)) && approx(k.value(), 0.508));
        CHECK(!s.wheel(wheelOf({500.0f, 500.0f}, 1.0f)));  // hors des commandes : à l'hôte (défilement)
        k.setSteps(4);
        k.setValue(0.5);
        s.wheel(wheelOf(c, 0.5f));
        CHECK(k.value() == 0.5);
        s.wheel(wheelOf(c, 0.5f));
        CHECK(k.value() == 0.75);
        k.setSteps(0);

        // Clavier : la tabulation donne le focus (montré) ; flèches 1 %, 0,1 % avec Maj ; Page 10 % ; Début, Fin.
        // Espace ne règle pas un potard : elle revient à l'hôte (lecture, arrêt).
        CHECK(s.key(keyOf(Key::Tab)));
        k.setValue(0.5);
        s.key(keyOf(Key::Up));
        CHECK(approx(k.value(), 0.51));
        s.key(keyOf(Key::Down, 0, true));
        CHECK(approx(k.value(), 0.509));
        s.key(keyOf(Key::PageDown));
        CHECK(approx(k.value(), 0.409));
        s.key(keyOf(Key::End));
        CHECK(k.value() == 1.0);
        s.key(keyOf(Key::Home));
        CHECK(k.value() == 0.0);
        CHECK(!s.key(keyOf(Key::Space, U' ')));

        // Saisie : un clic sur la valeur ouvre le champ, texte tout sélectionné ; Entrée valide, Échap annule, un clic
        // ailleurs valide ; une saisie illisible ne change rien.
        k.parse = [](const std::string& text) {
            char* end = nullptr;
            const double v = std::strtod(text.c_str(), &end);
            return end != text.c_str() ? v / 100.0 : std::nan("");
        };
        k.setEditText("70");
        const Point value = {0.5f * k.frame.w, 25.3f + 2.0f + 84.0f + 14.0f + 2.0f + 9.0f};
        CHECK(k.cursor(value) == Cursor::Text);
        click(s, value);
        CHECK(s.editing(k) && s.cursor() == Cursor::Text);
        type(s, "25");
        CHECK(s.key(keyOf(Key::Enter)) && !s.editing() && approx(k.value(), 0.25));
        click(s, value);
        type(s, "90");
        s.key(keyOf(Key::Escape));
        CHECK(!s.editing() && approx(k.value(), 0.25));
        click(s, value);
        type(s, "40");
        s.pointer(press(PointerAction::Down, {500.0f, 500.0f}));
        s.pointer(press(PointerAction::Up, {500.0f, 500.0f}));
        CHECK(!s.editing() && approx(k.value(), 0.4));
        click(s, value);
        type(s, "abc");
        s.key(keyOf(Key::Enter));
        CHECK(approx(k.value(), 0.4));

        // Aller-retour par l'hôte au dernier bit près : pas de glissade (rien à redessiner).
        k.animate(1.0, false);  // la glissade de la dernière saisie se termine
        k.setValue(0.4 + 1e-12);
        CHECK(!k.animate(0.05, false));
        // Une valeur venue de l'hôte glisse en 0,2 s ; mouvements réduits : elle saute.
        k.setValue(0.9);
        CHECK(k.animate(0.05, false) && k.animate(0.2, false) && !k.animate(0.05, false));
        s.setReducedMotion(true);
        k.setValue(0.1);
        CHECK(!k.animate(0.05, true));
        s.setReducedMotion(false);

        // Sans effet : ne se règle plus, sort de l'ordre de tabulation ; son « ? » a sa bulle même bulles coupées.
        k.setDisabled(true, "Pourquoi");
        const double before = k.value();
        s.pointer(press(PointerAction::Down, c));
        s.pointer(press(PointerAction::Move, {c.x, c.y - 90.0f}));
        s.pointer(press(PointerAction::Up, {c.x, c.y - 90.0f}));
        CHECK(k.value() == before && !s.wheel(wheelOf(c, 1.0f)) && !s.key(keyOf(Key::Tab)));
        RecordingCanvas canvas;
        k.draw(canvas, 1.0f);
        const TipRequest why = k.tipAt({0.5f * k.frame.w + 28.0f + 2.0f + 6.5f, value.y});
        CHECK(why.always && why.tip.body == "Pourquoi");
    }
    {
        // Commande cachée : ni touchée ni tabulée ; cachée en plein glisser, son geste se termine (fin chez l'hôte).
        Surface s;
        Knob a(Knob::Size::S), b(Knob::Size::S);
        a.frame = b.frame = {0.0f, 0.0f, Knob::columnWidth(Knob::Size::S), Knob::columnHeight(Knob::Size::S)};
        s.add(a);
        s.add(b);
        int endsA = 0, changesB = 0;
        a.onEnd = [&] { ++endsA; };
        b.onChange = [&](double) { ++changesB; };
        b.setVisible(false);
        const Point c = a.dialCenter();
        s.pointer(press(PointerAction::Down, c));
        s.pointer(press(PointerAction::Move, {c.x, c.y - 30.0f}));
        CHECK(changesB == 0 && a.value() > 0.0);
        a.setVisible(false);
        CHECK(endsA == 1);
        s.pointer(press(PointerAction::Up, c));
        CHECK(endsA == 1);
        b.setVisible(true);
        CHECK(s.key(keyOf(Key::Tab)) && s.key(keyOf(Key::Up)) && changesB == 1);  // seul b reçoit le focus
    }
    {
        // Interrupteur : un clic bascule ; après un clic, Espace revient à l'hôte ; mené au clavier (tabulation), Espace
        // et Entrée basculent.
        Surface s;
        Switch sw;
        sw.frame = {0.0f, 0.0f, sw.width(), sw.height()};
        s.add(sw);
        int toggles = 0;
        bool state = false;
        sw.onToggle = [&](bool on) {
            ++toggles;
            state = on;
        };
        sw.setOn(false);
        click(s, {10.0f, 10.0f});
        CHECK(toggles == 1 && state);
        CHECK(!s.key(keyOf(Key::Space, U' ')) && toggles == 1);
        CHECK(s.key(keyOf(Key::Tab)) && s.key(keyOf(Key::Space, U' ')) && toggles == 2 && !state);
        CHECK(s.key(keyOf(Key::Enter)) && toggles == 3 && state);
        // La calotte glisse 0,3 s, puis plus rien ne bouge.
        CHECK(sw.animate(0.1, false) && sw.animate(0.25, false) && !sw.animate(0.1, false));
        sw.setDisabled(true);
        click(s, {10.0f, 10.0f});
        CHECK(toggles == 3);
    }
    {
        // Bouton marche, sélecteur (choix au clic, flèches au clavier), sélecteur de notes.
        Surface s;
        PowerButton power;
        power.frame = {0.0f, 0.0f, power.diameter(), power.diameter()};
        Selector selector({"Fixe", "Suit la voix"});
        selector.frame = {60.0f, 0.0f, 200.0f, Selector::kHeight};
        NotePicker notes({"Do", "Do#", "R\xC3\xA9", "R\xC3\xA9#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si"});
        notes.frame = {0.0f, 60.0f, 300.0f, NotePicker::kHeight};
        s.add(power);
        s.add(selector);
        s.add(notes);
        bool on = false;
        int chosen = -1, toggled = -1;
        power.onToggle = [&](bool v) { on = v; };
        selector.onSelect = [&](int i) { chosen = i; };
        notes.onToggle = [&](int i) { toggled = i; };
        RecordingCanvas canvas;
        s.draw(canvas, 400.0f, 120.0f, 1.0f);  // le sélecteur place ses choix en se dessinant
        click(s, {21.5f, 21.5f});
        CHECK(on);
        float second = -1.0f;
        for (float x = selector.frame.x; x < selector.frame.x + selector.frame.w && second < 0.0f; x += 1.0f)
            if (selector.part({x, 16.0f}) == 2) second = x + 4.0f;
        CHECK(second > 0.0f);
        click(s, {second, 16.0f});
        CHECK(chosen == 1);
        CHECK(s.key(keyOf(Key::Left)) && chosen == 0);  // le focus est resté au sélecteur après le clic
        click(s, {notes.frame.x + 25.0f * 4.0f + 2.0f, 70.0f});
        CHECK(toggled == 4);
        CHECK(!s.key(keyOf(Key::Space, U' ')));  // focus non montré : Espace reste à l'hôte
        CHECK(s.key(keyOf(Key::Right)) && s.key(keyOf(Key::Enter)) && toggled == 5);
    }
    {
        // Curseur : la calotte suit le pointeur (butées), double-clic : la valeur neutre ; molette et flèches : un pas ;
        // Page : dix pas.
        Surface s;
        Slider slider(-12.0, 12.0, 0.5, 0.0, 0.0);
        slider.frame = {0.0f, 0.0f, 200.0f, 30.0f};
        s.add(slider);
        int begins = 0, ends = 0;
        slider.onBegin = [&] { ++begins; };
        slider.onEnd = [&] { ++ends; };
        slider.onChange = [&](double v) { slider.setValue(v); };
        s.pointer(press(PointerAction::Down, {190.0f, 15.0f}));
        s.pointer(press(PointerAction::Move, {400.0f, 15.0f}));
        CHECK(slider.value() == 12.0);
        s.pointer(press(PointerAction::Up, {400.0f, 15.0f}));
        CHECK(begins == 1 && ends == 1);
        click(s, {100.0f, 15.0f}, 2);
        CHECK(slider.value() == 0.0);
        s.wheel(wheelOf({100.0f, 15.0f}, 1.0f));
        CHECK(slider.value() == 0.5);
        s.key(keyOf(Key::PageUp));
        CHECK(slider.value() == 5.5);
        s.key(keyOf(Key::Left));
        CHECK(slider.value() == 5.0);
    }
    {
        // Vu-mètre : graduation non linéaire ; moyenne sur 300 ms ; écrêtage : voyant allumé jusqu'au clic ; au repos
        // (plus de mesures, crête retombée), plus rien à redessiner.
        CHECK(Meter::position(-60.0) == 0.0 && Meter::position(0.0) == 1.0 && std::fabs(Meter::position(-24.0) - 0.51) < 1e-12);
        CHECK(std::fabs(Meter::position(-30.0) - 0.425) < 1e-12 && Meter::position(-90.0) == 0.0);
        CHECK(Meter::defaultFormat(-12.34) == "\xE2\x88\x92" "12,3\xC2\xA0" "dB" && Meter::defaultFormat(-12.34, '.') == "\xE2\x88\x92" "12.3\xC2\xA0" "dB");
        CHECK(Meter::defaultFormat(-0.01) == "0,0\xC2\xA0" "dB" && Meter::defaultFormat(-80.0) == "\xE2\x80\x94\xC2\xA0" "dB");
        Surface s;
        Meter out("OUT", true);
        out.frame = {0.0f, 0.0f, 240.0f, Meter::kHeight};
        s.add(out);
        out.prepare(48000.0);
        kbve::LevelFrame f;
        f.frames = 480;
        f.samples = 960;
        f.outputSidePeak = {0.5f, 0.25f};
        f.outputSideSquares = {0.1f * 480.0f, 0.1f * 480.0f};  // −10 dB de moyenne
        const std::uint64_t r0 = s.revision();
        out.push(f);
        CHECK(s.revision() != r0 && !out.clipLatched());
        RecordingCanvas canvas;
        s.draw(canvas, 300.0f, 100.0f, 1.0f);
        CHECK(canvas.drew("\xE2\x88\x92" "10,0\xC2\xA0" "dB") && !canvas.overlapping());
        // Plus étroit, rien ne se chevauche : le niveau perd son unité, puis disparaît ; la graduation garde ses bornes.
        bool clean = true, shortened = false, dropped = false;
        for (float w = 60.0f; w <= 300.0f; w += 2.0f) {
            out.frame.w = w;
            RecordingCanvas narrow;
            out.draw(narrow, 1.0f);
            const bool zero = std::any_of(narrow.boxes.begin(), narrow.boxes.end(), [](const auto& b) { return b.text == "0"; });
            clean = clean && !narrow.overlapping() && narrow.drew("\xE2\x88\x92" "60") && zero;
            const bool full = narrow.drew("10,0\xC2\xA0" "dB"), number = narrow.drew("10,0");
            shortened = shortened || (number && !full);
            dropped = dropped || !number;
        }
        CHECK(clean && shortened && dropped);
        out.frame.w = 240.0f;
        f.outputSidePeak = {1.0f, 0.25f};  // 0 dB : écrêtage
        out.push(f);
        s.animate(0.03);
        CHECK(out.clipLatched());
        float clip = -1.0f;
        for (float x = 0.0f; x < out.frame.w && clip < 0.0f; x += 1.0f)
            if (out.cursor({x, 8.0f}) == Cursor::Pointer) clip = x + 3.0f;
        f.outputSidePeak = {0.1f, 0.1f};
        f.outputSideSquares = {0.0f, 0.0f};
        for (int k = 0; k < 40; ++k) out.push(f);  // 400 ms plus calmes : la crête retombe sous l'écrêtage
        s.animate(0.03);
        CHECK(clip > 0.0f && out.clipLatched());
        click(s, {clip, 8.0f});
        CHECK(!out.clipLatched());
        f.outputSidePeak = {0.0f, 0.0f};
        for (int k = 0; k < 40; ++k) out.push(f);  // silence
        for (int k = 0; k < 200; ++k) s.animate(0.03);  // 6 s : la crête tenue est retombée
        const std::uint64_t still = s.revision();
        out.push(f);
        CHECK(!s.animate(0.03) && s.revision() == still);
    }
    {
        // Bulles : au survol, après le fondu (0,12 s) ; coupées par la préférence, sauf celles qu'on demande.
        Surface s;
        Switch sw;
        sw.frame = {100.0f, 100.0f, sw.width(), sw.height()};
        sw.setTip({"Ping-pong", "Les échos passent d'un côté à l'autre.", {"oui / non"}});
        s.add(sw);
        s.pointer(press(PointerAction::Move, {110.0f, 110.0f}));
        CHECK(s.animate(0.2));
        RecordingCanvas shown;
        s.draw(shown, 400.0f, 300.0f, 1.0f);
        CHECK(shown.drew("Ping-pong") && shown.drew("oui / non"));
        CHECK(!s.animate(0.05));  // fondu terminé : plus rien ne bouge
        s.setHoverTips(false);
        s.animate(0.2);
        RecordingCanvas hidden;
        s.draw(hidden, 400.0f, 300.0f, 1.0f);
        CHECK(!hidden.drew("Ping-pong"));
        s.setHoverTips(true);
        s.leave();
        s.animate(0.2);
        RecordingCanvas gone;
        s.draw(gone, 400.0f, 300.0f, 1.0f);
        CHECK(!gone.drew("Ping-pong") && s.cursor() == Cursor::Default);
    }
}

/// Icônes : tracés SVG (relatifs, répétés sans lettre, arcs, fermeture), les 11 modules, le monogramme.
void testIcons() {
    using kbve::viz::Point;
    using kbve::viz::parsePath;
    const auto near = [](Point a, float x, float y) { return std::fabs(a.x - x) < 1e-4f && std::fabs(a.y - y) < 1e-4f; };
    // « l » répété : une ligne brisée de trois points ; H et v.
    auto lines = parsePath("M15 6l-6 6 6 6");
    CHECK(lines.size() == 1 && lines[0].size() == 3 && near(lines[0][1], 9, 12) && near(lines[0][2], 15, 18));
    lines = parsePath("M3 19h4v-4h4");
    CHECK(lines.size() == 1 && lines[0].size() == 4 && near(lines[0][3], 11, 15));
    // Deux sous-tracés ; la fermeture revient au départ.
    lines = parsePath("M4 6h16M4 12h16");
    CHECK(lines.size() == 2 && near(lines[1][0], 4, 12));
    lines = parsePath("M0 0L10 0L10 10Z");
    CHECK(lines.size() == 1 && near(lines[0].back(), 0, 0));
    // Arc à drapeaux collés (« 010 7 ») : demi-cercle de rayon 5, extrémité exacte, milieu à 5 du centre.
    lines = parsePath("M9 8.5a5 5 0 010 7");
    CHECK(lines.size() == 1 && near(lines[0].back(), 9, 15.5f));
    {
        // Petit arc (large = 0) dans le sens horaire : sur le cercle de rayon 5 dont le centre est à gauche de la corde,
        // il passe à droite (le sommet à 5 du centre, sur l'horizontale y = 12).
        const float cx = 9.0f - std::sqrt(25.0f - 3.5f * 3.5f);
        bool onCircle = true, right = true;
        float top = 0.0f;
        for (Point p : lines[0]) {
            onCircle = onCircle && std::fabs(std::hypot(p.x - cx, p.y - 12.0f) - 5.0f) < 0.01f;
            right = right && p.x >= 9.0f - 1e-3f;
            top = std::max(top, p.x);
        }
        CHECK(onCircle && right && std::fabs(top - (cx + 5.0f)) < 0.02f);
    }
    // Courbe de Bézier : départ et arrivée exacts.
    lines = parsePath("M3 19c4 0 5-11 9-11h9");
    CHECK(lines.size() == 1 && near(lines[0].front(), 3, 19) && near(lines[0].back(), 21, 8));
    // Nombres collés (« 1.5-3.4 », « .5 ») et exposant.
    lines = parsePath("M0 0l1.5-3.4.5.5L1e1 0");
    CHECK(lines.size() == 1 && lines[0].size() == 4 && near(lines[0][1], 1.5f, -3.4f) && near(lines[0][2], 2, -2.9f) &&
          near(lines[0][3], 10, 0));
    // Tracé illisible : ce qui précède reste.
    lines = parsePath("M0 0L5 5X1 2");
    CHECK(lines.size() == 1 && lines[0].size() == 2);
    // Les 11 modules ont leur icône ; un identifiant inconnu n'en a pas.
    bool all = true;
    for (const kbve::ModuleInfo& m : kbve::kModules) all = all && !kbve::viz::moduleIcon(m.id).paths.empty();
    CHECK(all && kbve::viz::moduleIcon("nope").paths.empty());
    CHECK(kbve::viz::glyph(kbve::viz::Glyph::Settings).circles.size() == 1 && kbve::viz::glyph(kbve::viz::Glyph::Save).paths.size() == 2);
    // Monogramme : quatre formes fermées dans 125 × 160.
    const auto& kb = kbve::viz::monogram();
    bool inside = kb.size() == 4;
    for (const auto& shape : kb)
        for (Point p : shape) inside = inside && p.x >= 0 && p.x <= 125.0f && p.y >= 0 && p.y <= 160.0f;
    CHECK(inside);
    // Peinte, une icône laisse de l'encre dans son carré et rien au-dehors.
    kbve::viz::Image im(48, 48);
    kbve::viz::Painter p(im, 2.0f);
    kbve::viz::paintIcon(p, kbve::viz::moduleIcon("ringmod"), 0.0f, 0.0f, 24.0f, {1, 1, 1, 1});
    double ink = 0.0;
    for (int y = 0; y < 48; ++y)
        for (int x = 0; x < 48; ++x) ink += im.pixel(x, y)[3];
    CHECK(ink > 100.0 && ink < 48.0 * 48.0 * 0.6);
}

/// Pièces de la fenêtre (Chrome.h) : touche, afficheur du preset, module de la chaîne, barre de défilement ; et le
/// potard d'une rangée serrée.
void testChrome() {
    using namespace kbve::viz;
    using namespace ui;
    {
        // Touche : un clic relâché dessus appuie, relâché ailleurs non ; Espace et Entrée quand le focus se voit ;
        // grisée, ni clic, ni clavier, ni focus.
        Surface s;
        Keycap key;
        key.frame = {10.0f, 10.0f, 34.0f, 32.0f};
        int presses = 0;
        key.onPress = [&] { ++presses; };
        s.add(key);
        click(s, {20.0f, 20.0f});
        CHECK(presses == 1);
        s.pointer(press(PointerAction::Down, {20.0f, 20.0f}));
        s.pointer(press(PointerAction::Up, {200.0f, 20.0f}));
        CHECK(presses == 1);
        s.focus(key);
        CHECK(s.key(keyOf(Key::Space)) && s.key(keyOf(Key::Enter)) && presses == 3);
        key.setEnabled(false);
        click(s, {20.0f, 20.0f});
        CHECK(presses == 3 && !key.focusable() && !s.key(keyOf(Key::Space)) && presses == 3);
        // Largeurs : 34 pour une icône ; une lettre, 32 au moins ; un texte, 12 px de part et d'autre. Hauteurs.
        RecordingCanvas c;
        Keycap letter(Keycap::Kind::Letter), button(Keycap::Kind::Button);
        letter.setText("A");
        button.setText("Revert module");
        CHECK(key.preferredWidth(c) == 34.0f && letter.preferredWidth(c) == 32.0f);
        CHECK(button.preferredWidth(c) == std::ceil(c.textWidth("Revert module", TextStyle::Value)) + 24.0f);
        CHECK(button.height() == 30.0f && letter.height() == 32.0f);
    }
    {
        // Afficheur : la famille (lettre à lettre, espacée), le nom, le nombre de retouches seulement s'il y en a ; un
        // nom trop long finit par « … » ; étroit, sans la famille. Pas de focus.
        Display d;
        d.frame = {0.0f, 0.0f, 300.0f, Display::kHeight};
        d.setFamily("ROBOTS");
        d.setName("KlubBot Original");
        const auto count = [](const RecordingCanvas& c, const char* text) { return std::count(c.strings.begin(), c.strings.end(), text); };
        RecordingCanvas full;
        d.draw(full, 1.0f);
        CHECK(full.drew("KlubBot Original") && count(full, "S") == 1 && count(full, "0") == 0 && !d.focusable() && full.finite);
        d.setRetouches(3);
        RecordingCanvas retouched;
        d.draw(retouched, 1.0f);
        CHECK(count(retouched, "3") > 0 && retouched.drew("KlubBot Original"));
        d.setNarrow(true);
        RecordingCanvas narrow;
        d.draw(narrow, 1.0f);
        CHECK(count(narrow, "S") == 0 && narrow.drew("KlubBot Original"));
        d.setNarrow(false);
        d.frame.w = 150.0f;
        RecordingCanvas tight;
        d.draw(tight, 1.0f);
        CHECK(tight.drew("\xE2\x80\xA6") && !tight.drew("KlubBot Original"));
    }
    {
        // Module de la chaîne : un clic le choisit ; un clic sur son voyant le coupe ou le rallume sans le choisir (un
        // appui sur le voyant relâché sur la face ne fait rien) ; la bulle du voyant dit ce qu'il fera ; au clavier,
        // les flèches passent au voisin, Espace le choisit.
        Surface s;
        Tile t;
        t.setName("Ring Mod");
        t.frame = {0.0f, 0.0f, 68.0f, 68.0f};
        s.add(t);
        int selects = 0, powers = 0, step = 0;
        t.onSelect = [&] { ++selects; };
        t.onPower = [&] { ++powers; };
        t.onStep = [&](int direction) { step = direction; };
        t.powerOnTip = {"Couper le module", "", {}};
        t.powerOffTip = {"Rallumer le module", "", {}};
        const Point face{20.0f, 50.0f}, led{55.0f, 13.0f};
        click(s, face);
        CHECK(selects == 1 && powers == 0);
        click(s, led);
        CHECK(selects == 1 && powers == 1 && t.part(led) == 2 && t.part(face) == 1);
        s.pointer(press(PointerAction::Down, led));
        s.pointer(press(PointerAction::Up, face));
        CHECK(selects == 1 && powers == 1);
        CHECK(t.tipAt(led).tip.title == "Couper le module");
        t.setOn(false);
        CHECK(t.tipAt(led).tip.title == "Rallumer le module");
        s.focus(t);
        CHECK(s.key(keyOf(Key::Right)) && step == 1 && s.key(keyOf(Key::Left)) && step == -1);
        CHECK(s.key(keyOf(Key::Space)) && selects == 2);
        // Tailles : normale 68 px de large au moins (le nom l'élargit), icône seule 46 × 46.
        RecordingCanvas c;
        CHECK(t.preferredWidth(c) == 68.0f && t.preferredHeight() >= 68.0f);
        t.setName("Saturator long");
        CHECK(t.preferredWidth(c) == std::ceil(c.textWidth("Saturator long", TextStyle::TileName)) + 16.0f);
        t.setSize(Tile::Size::IconOnly);
        CHECK(t.preferredWidth(c) == 46.0f && t.preferredHeight() == 46.0f);
    }
    {
        // Barre de défilement : poignée proportionnelle (24 px au moins) ; on la tire (toute la course : tout le
        // contenu), un clic hors d'elle tourne une page (90 % de la vue), la molette 48 px par cran ; bornée ; prise
        // 3 px de part et d'autre ; rien à faire quand tout tient.
        Surface s;
        ScrollBar bar;
        bar.frame = {100.0f, 0.0f, ScrollBar::kWidth, 200.0f};
        s.add(bar);
        float last = -1.0f;
        bar.onScroll = [&](float offset) {
            last = offset;
            bar.setRange(1000.0f, 200.0f, offset);
        };
        bar.setRange(1000.0f, 200.0f, 0.0f);
        CHECK(bar.maxOffset() == 800.0f && !bar.focusable());
        s.pointer(press(PointerAction::Down, {103.0f, 20.0f}));  // poignée de 40 px, en haut
        s.pointer(press(PointerAction::Move, {103.0f, 100.0f}));  // 80 px d'une course de 160 : la moitié
        s.pointer(press(PointerAction::Up, {103.0f, 100.0f}));
        CHECK(last == 400.0f);
        click(s, {103.0f, 190.0f});  // sous la poignée : une page plus bas
        CHECK(last == 580.0f);
        CHECK(s.wheel(wheelOf({103.0f, 50.0f}, -10.0f)) && last == 800.0f);
        click(s, {98.0f, 5.0f});  // au-dessus, à 2 px du trait
        CHECK(last == 620.0f);
        bar.setRange(100.0f, 200.0f, 0.0f);
        CHECK(bar.maxOffset() == 0.0f && !bar.wheel(wheelOf({103.0f, 50.0f}, 1.0f)));
    }
    {
        // Potard d'une rangée serrée : une ligne de libellé de moins ; le cadran remonte d'autant.
        Knob k(Knob::Size::L);
        k.frame = {0.0f, 0.0f, Knob::columnWidth(Knob::Size::L), Knob::columnHeight(Knob::Size::L)};
        const float y = k.dialCenter().y;
        k.setTight(true);
        CHECK(std::fabs(y - k.dialCenter().y - 12.65f) < 1e-4f);
        CHECK(std::fabs(Knob::columnHeight(Knob::Size::L) - Knob::columnHeight(Knob::Size::L, true) - 12.65f) < 1e-4f);
    }
}

void testLibrary() {
    using namespace kbve::viz;
    using namespace ui;
    {
        // Champ du tiroir : un clic ouvre la saisie, texte tout sélectionné ; chaque frappe est rapportée (la recherche
        // filtre en direct) ; Entrée valide puis prévient ; Échap ferme sans valider et prévient ; un clic ailleurs
        // valide sans parler d'Entrée.
        Surface s;
        InputField search(InputField::Kind::Search), name(InputField::Kind::Name);
        search.frame = {10.0f, 10.0f, 200.0f, InputField::kHeight};
        name.frame = {10.0f, 60.0f, 200.0f, InputField::kHeight};
        s.add(search);
        s.add(name);
        std::vector<std::string> changes;
        int enters = 0, cancels = 0;
        search.onChange = [&](const std::string& t) { changes.push_back(t); };
        search.onEnter = [&](const std::string&) { ++enters; };
        search.onCancel = [&] { ++cancels; };
        click(s, {50.0f, 20.0f});
        CHECK(s.editing(search) && s.cursor() == Cursor::Text);
        type(s, "ro");
        CHECK(changes.size() == 2 && changes.back() == "ro" && search.text() == "ro");
        s.key(keyOf(Key::Backspace));
        CHECK(changes.back() == "r");
        CHECK(s.key(keyOf(Key::Enter)) && !s.editing() && enters == 1 && search.text() == "r");
        click(s, {50.0f, 20.0f});
        type(s, "x");
        s.key(keyOf(Key::Escape));
        CHECK(!s.editing() && cancels == 1 && enters == 1 && search.text() == "x");  // la recherche a suivi la frappe
        // Le nom : ouvert par son propriétaire, le nom proposé tout sélectionné, remplacé par la frappe ; un clic
        // ailleurs le garde.
        name.setText("KlubBot Original (perso)");
        name.open();
        CHECK(s.editing(name));
        type(s, "Mon robot");
        click(s, {500.0f, 500.0f});
        CHECK(!s.editing() && name.text() == "Mon robot");
        // La saisie suit son champ quand il bouge (le tiroir qui glisse) : un appui à sa nouvelle place reste dedans.
        name.open();
        name.frame.x = 40.0f;
        RecordingCanvas overlay;
        s.drawOverlays(overlay, 600.0f, 400.0f, 1.0f);
        s.pointer(press(PointerAction::Down, {235.0f, 70.0f}));
        CHECK(s.editing(name) && overlay.drew("Mon robot"));
        s.pointer(press(PointerAction::Up, {235.0f, 70.0f}));
        s.key(keyOf(Key::Escape));
        CHECK(!s.editing() && name.text() == "Mon robot");
        // Vide, il montre son indication grise ; sinon son texte.
        search.setText("");
        search.setPlaceholder("Rechercher un preset");
        RecordingCanvas empty;
        search.draw(empty, 1.0f);
        CHECK(empty.drew("Rechercher un preset") && empty.finite);
    }
    {
        // Couche posée (le tiroir) : rien dessous ne se touche ni ne se parcourt au clavier, et le focus d'une commande
        // dessous la quitte ; levée, tout revient.
        Surface s;
        Keycap under, back, top;
        under.frame = {0.0f, 0.0f, 50.0f, 30.0f};
        back.frame = {0.0f, 0.0f, 400.0f, 400.0f};
        top.frame = {100.0f, 100.0f, 50.0f, 30.0f};
        int unders = 0, backs = 0, tops = 0;
        under.onPress = [&] { ++unders; };
        back.onPress = [&] { ++backs; };
        top.onPress = [&] { ++tops; };
        s.add(under);
        s.add(back);
        s.add(top);
        s.focus(under);
        s.setModal(&back);
        CHECK(!s.hasFocus(under));
        click(s, {10.0f, 10.0f});
        click(s, {110.0f, 110.0f});
        CHECK(unders == 0 && backs == 1 && tops == 1);
        bool reached = false;
        for (int k = 0; k < 4; ++k) {
            s.key(keyOf(Key::Tab));
            reached = reached || s.hasFocus(under);
        }
        CHECK(!reached);
        s.setModal(nullptr);
        back.setVisible(false);
        click(s, {10.0f, 10.0f});
        CHECK(unders == 1);
    }
    {
        // Liste des presets : titres et presets de 30 px ; un clic choisit un preset, pas un titre ; bulle du preset
        // survolé ; montrer le preset chargé fait défiler juste assez ; molette bornée ; au clavier, la première flèche
        // va au preset chargé, puis d'un preset à l'autre (titres sautés), Début ; Entrée charge.
        Surface s;
        PresetList list;
        list.frame = {0.0f, 0.0f, 256.0f, 120.0f};
        s.add(list);
        std::vector<PresetList::Row> rows;
        rows.push_back({true, "ROBOTS", {}, false, -1});
        for (int k = 0; k < 6; ++k) rows.push_back({false, "Preset " + std::to_string(k), {"Preset " + std::to_string(k), "Description", {}}, k == 4, k});
        list.setRows(rows);
        int picked = -1;
        float scrolled = -1.0f;
        list.onPick = [&](int id) { picked = id; };
        list.onScroll = [&](float offset) { scrolled = offset; };
        CHECK(list.contentHeight() == 7.0f * 30.0f + 8.0f && list.maxOffset() == list.contentHeight() - 120.0f);
        list.reveal();
        CHECK(list.offset() == 60.0f && scrolled == 60.0f);
        s.focus(list);
        s.key(keyOf(Key::Down));
        s.key(keyOf(Key::Down));
        CHECK(s.key(keyOf(Key::Enter)) && picked == 5);
        s.key(keyOf(Key::Home));
        s.key(keyOf(Key::Up));  // rien avant le premier preset : le titre ne prend pas le focus
        CHECK(s.key(keyOf(Key::Enter)) && picked == 0 && list.offset() == 30.0f);
        // La recherche retire des lignes : le curseur reste sur son preset.
        std::vector<PresetList::Row> found(rows.begin() + 1, rows.end());
        list.setRows(found);
        CHECK(s.key(keyOf(Key::Enter)) && picked == 0);
        list.setRows(rows);
        CHECK(s.wheel(wheelOf({50.0f, 50.0f}, -10.0f)) && list.offset() == list.maxOffset());
        list.setOffset(0.0f);
        picked = -1;
        click(s, {50.0f, 75.0f});
        CHECK(picked == 1);
        picked = -1;
        click(s, {50.0f, 15.0f});
        CHECK(picked == -1 && list.cursor({50.0f, 15.0f}) == Cursor::Default && list.cursor({50.0f, 45.0f}) == Cursor::Pointer);
        CHECK(list.tipAt({50.0f, 75.0f}).tip.body == "Description" && list.tipAt({50.0f, 15.0f}).tip.empty());
        RecordingCanvas drawn;
        list.draw(drawn, 1.0f);
        CHECK(drawn.drew("Preset 0") && drawn.finite);
        list.setEmptyText("Aucun preset ne correspond.");
        list.setRows({});
        RecordingCanvas empty;
        list.draw(empty, 1.0f);
        CHECK(empty.drew("Aucun preset ne correspond.") && list.maxOffset() == 0.0f);
    }
    {
        // Onglets : les choix se partagent la largeur (le second commence passé le milieu).
        Surface s;
        Selector tabs({"Usine", "Mes presets"});
        tabs.setTabs(true);
        tabs.frame = {0.0f, 0.0f, 232.0f, Selector::kHeight};
        s.add(tabs);
        int chosen = -1;
        tabs.onSelect = [&](int index) { chosen = index; };
        RecordingCanvas c;
        tabs.draw(c, 1.0f);
        click(s, {200.0f, 16.0f});
        CHECK(chosen == 1 && c.drew("Usine") && c.drew("Mes presets"));
        click(s, {110.0f, 16.0f});
        CHECK(chosen == 0);
    }
    {
        // Bouton de danger : armé, il dit autre chose (son propriétaire change son texte) et se dessine sans faute.
        Surface s;
        Keycap remove(Keycap::Kind::Button);
        remove.setFace(Keycap::Face::Danger);
        remove.setText("Confirmer la suppression");
        remove.setArmed(true);
        remove.frame = {0.0f, 0.0f, 232.0f, 30.0f};
        s.add(remove);
        RecordingCanvas c;
        remove.draw(c, 1.0f);
        CHECK(c.drew("Confirmer la suppression") && c.finite);
    }
}

void testCarrierPhase() {
    // La phase de la porteuse notée pour les vues : sans effet sur le son, elle avance de f / fe à chaque échantillon,
    // -1 quand le module est coupé ; la chaîne d'ombre garde exactement celle du moteur.
    kbve::EngineParams params;
    params.ringModulatorEnabled = true;
    params.ringModulator.trackRatio = 0.0;
    params.ringModulator.frequencyHz = 70.0;
    const std::vector<float> input = voice(static_cast<int>(1.0 * kRate));
    const auto render = [&](const kbve::EngineParams& p, std::vector<float>* phase) {
        kbve::Engine engine;
        engine.setParams(p);
        engine.prepare({kRate, 480, 1});
        std::vector<float> out = input;
        std::vector<std::vector<float>> stages(kbve::Engine::kStages, std::vector<float>(input.size()));
        float* s[kbve::Engine::kStages];
        for (int k = 0; k < kbve::Engine::kStages; ++k) s[k] = stages[static_cast<std::size_t>(k)].data();
        float* channels[1] = {out.data()};
        if (phase != nullptr) phase->assign(input.size(), 0.0f);
        engine.processStages(channels, 1, static_cast<int>(out.size()), s, phase != nullptr ? phase->data() : nullptr);
        return out;
    };
    std::vector<float> phase;
    const std::vector<float> plain = render(params, nullptr), tapped = render(params, &phase);
    CHECK(std::memcmp(plain.data(), tapped.data(), plain.size() * sizeof(float)) == 0);
    bool steady = phase[0] == 0.0f;  // la porteuse part de sa phase de départ (0)
    for (std::size_t i = 1; i < phase.size(); ++i) {
        double step = static_cast<double>(phase[i]) - phase[i - 1];
        step -= std::floor(step);
        steady = steady && std::fabs(step - 70.0 / kRate) < 1e-6;
    }
    CHECK(steady);

    kbve::EngineParams off = params;
    off.ringModulatorEnabled = false;
    std::vector<float> offPhase;
    render(off, &offPhase);
    CHECK(std::all_of(offPhase.begin(), offPhase.end(), [](float p) { return p == -1.0f; }));

    using kbve::viz::ShadowChain;
    ShadowChain chain;
    chain.prepare(kRate);
    CHECK(chain.carrierPhase(ShadowChain::Current, 0) == -1.0f);  // rien de calculé
    chain.setActive(true);
    chain.setSettings(params, off);
    for (std::size_t start = 0; start < input.size(); start += 1470)
        chain.push(input.data() + start, std::min<std::size_t>(1470, input.size() - start));
    chain.update(1.0);
    bool same = true, initialOff = true;
    for (std::size_t i = 0; i < input.size(); ++i) {
        same = same && chain.carrierPhase(ShadowChain::Current, static_cast<long long>(i)) == phase[i];
        initialOff = initialOff && chain.carrierPhase(ShadowChain::Initial, static_cast<long long>(i)) == -1.0f;
    }
    CHECK(same && initialOff);
    CHECK(chain.carrierPhase(ShadowChain::Current, static_cast<long long>(input.size())) == -1.0f);  // pas encore reçu
}

void testRingScope() {
    // L'écran du modulateur en anneau : un extrait de la dernière phrase, la porteuse du moteur, et un résultat égal à
    // la sortie gauche du module ; défilement au ralenti, arrêt sur image, fondu entre deux extraits (jamais deux
    // passages sans rapport à la suite, à l'écran), recalcul qui garde la phase au milieu de l'écran.
    using kbve::viz::RingScope;
    using kbve::viz::ShadowChain;
    kbve::EngineParams params;
    params.ringModulatorEnabled = true;
    params.ringModulator.trackRatio = 0.0;
    params.ringModulator.frequencyHz = 70.0;
    params.ringModulator.spread = 0.3;
    const std::vector<float> input = voice(static_cast<int>(2.0 * kRate));
    ShadowChain chain;
    chain.prepare(kRate);
    chain.setActive(true);
    chain.setSettings(params, params);

    RingScope scope;
    scope.prepare(kRate);
    CHECK(!scope.update(chain, params, 0.1, false) && !scope.hasVoice() && scope.shownIndex() == -1);  // en attente

    for (std::size_t start = 0; start < input.size(); start += 1470)
        chain.push(input.data() + start, std::min<std::size_t>(1470, input.size() - start));
    chain.update(1.0);
    CHECK(scope.update(chain, params, 0.0, false));
    CHECK(scope.hasVoice() && scope.opacity() == 0.0);  // il apparaît en fondu
    CHECK(std::fabs(scope.carrierHz() - 70.0) < 0.01);
    const long long shown = scope.shownIndex();
    CHECK(shown >= chain.lastVoiced() - static_cast<long long>(1.5 * kRate) && shown < chain.processed());

    // Le résultat est la sortie gauche du module (porteuse en avance de l'écart stéréo), à l'entrée du module près.
    const int stage = kbve::stageOf("ringmod") - 1;
    std::vector<float> left(static_cast<std::size_t>(chain.processed())), right;
    for (std::size_t i = 0; i < left.size(); ++i) left[i] = chain.at(ShadowChain::Current, stage, static_cast<long long>(i));
    right = left;
    kbve::RingModulator ring;
    ring.setParams(params.ringModulator);
    ring.prepare({kRate, static_cast<int>(left.size()), 2});
    float* lr[2] = {left.data(), right.data()};
    ring.process(lr, 2, static_cast<int>(left.size()));
    const auto window = static_cast<long long>(std::lround(RingScope::kWindowSeconds * kRate));
    double worst = 0.0;
    for (long long i = shown; i < shown + window; ++i)
        worst = std::max(worst, static_cast<double>(std::fabs(scope.resultAt(i) - left[static_cast<std::size_t>(i)])));
    CHECK(worst < 2e-3);

    // Au ralenti ×1/100 : une seconde à l'écran, 10 ms de son ; figé, rien ne bouge.
    scope.update(chain, params, 1.0, false);
    CHECK(scope.shownIndex() - shown == static_cast<long long>(kRate / RingScope::kSlowdown));
    CHECK(scope.opacity() == 1.0);
    const long long moved = scope.shownIndex();
    scope.update(chain, params, 1.0, true);
    CHECK(scope.shownIndex() == moved && !scope.update(chain, params, 1.0, true));

    // La forme de la porteuse change : le résultat suit aussitôt, sans attendre la chaîne d'ombre.
    const long long probe = moved + window / 3;
    const float before = scope.resultAt(probe);
    kbve::EngineParams biased = params;
    biased.ringModulator.bias = 0.6;
    CHECK(scope.update(chain, biased, 0.0, true) && scope.resultAt(probe) != before);

    // Une autre fréquence : la chaîne recalcule, l'extrait est relu au même endroit, la phase du milieu de l'écran
    // est gardée.
    kbve::EngineParams faster = biased;
    faster.ringModulator.frequencyHz = 90.0;
    const long long middle = scope.shownIndex() + window / 2;
    const double phaseMiddle = scope.carrierPhaseAt(middle);
    chain.setSettings(faster, params);
    chain.update(1.0);
    CHECK(scope.update(chain, faster, 0.0, true));
    CHECK(scope.shownIndex() == moved && std::fabs(scope.carrierHz() - 90.0) < 0.01);
    CHECK(std::fabs(scope.carrierPhaseAt(middle) - phaseMiddle) < 1e-9);

    // Module coupé : la voix passe telle quelle, la porteuse est reconstituée à la fréquence réglée.
    kbve::EngineParams off = faster;
    off.ringModulatorEnabled = false;
    chain.setSettings(off, params);
    chain.update(1.0);
    scope.update(chain, off, 0.0, true);
    CHECK(std::fabs(scope.carrierHz() - 90.0) < 0.01);
    CHECK(scope.resultAt(probe) == chain.at(ShadowChain::Current, stage, probe));

    // Au fil des secondes : l'extrait s'efface, un autre apparaît ; il ne change que courbes effacées.
    chain.setSettings(params, params);
    chain.update(1.0);
    scope.update(chain, params, 0.0, false);
    bool calm = true, faded = false, replaced = false;
    long long last = scope.shownIndex();
    double lastOpacity = scope.opacity();
    for (int frame = 0; frame < 30 * 16; ++frame) {
        scope.update(chain, params, 1.0 / 30.0, false);
        const long long index = scope.shownIndex();
        const long long step = index - last;
        if (step < 0 || step > 20) {  // un autre extrait (ou le même, repris au début) : il arrive effacé
            replaced = true;
            calm = calm && lastOpacity < 0.1 && scope.opacity() == 0.0;
        }
        faded = faded || scope.opacity() < 1.0;
        last = index;
        lastOpacity = scope.opacity();
    }
    CHECK(calm && faded && replaced);

    // Le dessin : deux plans, leurs noms, rien de non fini ; sans voix, seulement les repères.
    RecordingCanvas canvas;
    scope.draw(canvas, {10.0f, 20.0f, 460.0f, 300.0f}, RingScope::Labels{}, false);
    CHECK(canvas.polylines >= 4 && canvas.finite && canvas.drew("RESULT") && canvas.drew("RIGHT DASHED"));
    RecordingCanvas dimmed;
    scope.draw(dimmed, {0.0f, 0.0f, 120.0f, 40.0f}, RingScope::Labels{}, true);
    CHECK(dimmed.finite);
    RingScope empty;
    empty.prepare(kRate);
    RecordingCanvas waiting;
    empty.draw(waiting, {0.0f, 0.0f, 300.0f, 200.0f}, RingScope::Labels{}, false);
    CHECK(waiting.polylines == 0 && waiting.lines == 3 && waiting.texts == 0);
    for (const double rectify : {-1.0, 0.0, 1.0}) {
        kbve::RingModulatorParams shape = params.ringModulator;
        shape.rectify = rectify;
        shape.bias = 1.0;
        RecordingCanvas small;
        RingScope::drawShape(small, {0.0f, 0.0f, 10.0f, 8.0f}, shape, rectify > 0.0);
        CHECK(small.finite && small.polylines > 0);
    }
}

void testStreamIndex() {
    // La chaîne d'ombre écarte le silence après une seconde de voix tue ; elle sait où chaque échantillon gardé se
    // trouve dans le flux reçu (celui de la bande en direct).
    kbve::viz::ShadowChain chain;
    chain.prepare(kRate);
    std::vector<float> tone(static_cast<std::size_t>(1.5 * kRate)), silence(static_cast<std::size_t>(3.0 * kRate), 0.0f);
    for (std::size_t i = 0; i < tone.size(); ++i) tone[i] = static_cast<float>(0.3 * std::sin(2.0 * kPi * 220.0 * static_cast<double>(i) / kRate));
    chain.push(tone.data(), tone.size());
    CHECK(chain.pushed() == chain.received() && chain.streamIndex(1000) == 1000);
    chain.push(silence.data(), silence.size());
    const long long kept = chain.received();
    const auto before = static_cast<long long>(tone.size() + silence.size());
    CHECK(chain.pushed() == before && kept < before && kept > static_cast<long long>(tone.size()));
    chain.push(tone.data(), tone.size());
    CHECK(chain.pushed() == before + static_cast<long long>(tone.size()) && chain.received() == kept + static_cast<long long>(tone.size()));
    // La voix revenue est à sa place dans le flux ; le silence gardé avant aussi.
    CHECK(chain.streamIndex(kept) == before && chain.streamIndex(kept + 500) == before + 500);
    CHECK(chain.streamIndex(kept - 1) == kept - 1);
    chain.clear();
    CHECK(chain.pushed() == 0 && chain.streamIndex(10) == 10);
}

void testLiveBand() {
    using kbve::viz::LiveBand;
    LiveBand band;
    band.prepare(kRate);
    CHECK(!band.update(1.0 / 30.0, false) && band.cursor() < 0.0);  // rien reçu, rien à dessiner

    // Une sinusoïde de crête 0,5, par paquets.
    long long pushed = 0;
    double phase = 0.0;
    float amplitude = 0.5f;
    std::vector<float> block;
    const auto feed = [&](long long count) {
        block.resize(static_cast<std::size_t>(count));
        for (float& x : block) {
            x = amplitude * static_cast<float>(std::sin(phase));
            phase += 2.0 * kPi * 200.0 / kRate;
        }
        pushed += count;
        band.push(block.data(), block.size(), pushed);
    };
    for (int k = 0; k < 172; ++k) feed(512);  // 2 s

    // Premier son : le curseur se place en retrait du son reçu ; les tranches derrière lui sont écrites.
    CHECK(band.update(1.0 / 30.0, false));
    CHECK(std::fabs(band.cursor() - (static_cast<double>(pushed) - LiveBand::kLagSeconds * kRate)) < 1.0);
    float peak = 0.0f, rms = 0.0f;
    CHECK(band.sliceAt(std::llround(1.0 * kRate), peak, rms) && std::fabs(peak - 0.5f) < 0.01f && std::fabs(rms - 0.3536f) < 0.01f);
    CHECK(!band.sliceAt(pushed - 10, peak, rms));  // devant le curseur : pas encore écrit

    // Au fil du son, qui arrive par gros paquets (4096 échantillons, un toutes les 2 à 3 images) : le curseur avance à
    // chaque image d'à peu près le son d'une image, sans à-coups, jamais au-delà du son reçu.
    const double frame = kRate / 30.0;
    double clock = 0.0, last = band.cursor(), minStep = 1e9, maxStep = 0.0;
    bool behind = true;
    for (int k = 0; k < 150; ++k) {
        clock += 1.0 / 30.0;
        while (pushed + 4096 <= std::llround((2.0 + clock) * kRate)) feed(4096);
        band.update(1.0 / 30.0, false);
        minStep = std::min(minStep, band.cursor() - last);
        maxStep = std::max(maxStep, band.cursor() - last);
        last = band.cursor();
        behind = behind && band.cursor() <= static_cast<double>(pushed);
    }
    CHECK(behind && minStep > 0.4 * frame && maxStep < 1.6 * frame);
    CHECK(static_cast<double>(pushed) - band.cursor() < 0.25 * kRate);

    // Ce qui est montré : la dernière traversée, moins l'espace vide devant le curseur.
    CHECK(band.sliceAt(std::llround(band.cursor() - 5.7 * kRate), peak, rms));
    CHECK(!band.sliceAt(std::llround(band.cursor() - 5.9 * kRate), peak, rms));

    // Le repère d'un passage : à sa place dans la traversée ; rien pour ce qui n'est pas encore écrit.
    const kbve::viz::Rect area{10.0f, 20.0f, 600.0f, 60.0f};
    const double sweep = LiveBand::kSweepSeconds * kRate;
    const long long recent = std::llround(band.cursor() - 1.0 * kRate);
    float x0 = 0.0f, x1 = 0.0f;
    CHECK(band.span(recent, recent + 1411, area, x0, x1) && x0 >= area.x && x1 <= area.x + area.w && x1 > x0);
    CHECK(std::fabs(x0 - (area.x + area.w * static_cast<float>(std::fmod(static_cast<double>(recent), sweep) / sweep))) < 0.01f);
    CHECK(!band.span(std::llround(band.cursor()) + 100, std::llround(band.cursor()) + 1000, area, x0, x1));
    RecordingCanvas canvas(800.0f, 200.0f);
    band.draw(canvas, area, "IN");
    band.drawMarker(canvas, area, recent, recent + 1411, 1.0f);
    CHECK(canvas.finite && canvas.polygons >= 3 && canvas.drew("IN"));

    // Lecture arrêtée : le curseur rejoint le son reçu, puis plus rien n'est redessiné.
    int moving = 0;
    for (int k = 0; k < 60; ++k) moving += band.update(1.0 / 30.0, false) ? 1 : 0;
    CHECK(band.cursor() == static_cast<double>(pushed) && moving > 0 && moving < 20);
    CHECK(!band.update(1.0 / 30.0, false));

    // Un silence s'écrit à plat (sous le bas de l'échelle).
    amplitude = 0.0f;
    for (int k = 0; k < 20; ++k) feed(512);
    band.update(1.0, false);
    CHECK(band.sliceAt(pushed - std::llround(0.15 * kRate), peak, rms) && peak == 0.0f && rms == 0.0f);

    // Figé : la dernière traversée complète, entière, remplacée d'un coup à la fin de la suivante.
    CHECK(band.update(1.0 / 30.0, true));
    const double page = band.cursor();
    CHECK(std::fmod(page, sweep) == 0.0 && page <= static_cast<double>(pushed) && static_cast<double>(pushed) - page < sweep);
    CHECK(band.sliceAt(std::llround(page - 5.95 * kRate), peak, rms) && !band.sliceAt(std::llround(page) + 10, peak, rms));
    CHECK(!band.update(1.0 / 30.0, true));
    while (static_cast<double>(pushed) < page + sweep) feed(1024);
    CHECK(band.update(1.0 / 30.0, true) && band.cursor() == page + sweep);
    RecordingCanvas frozen(800.0f, 200.0f);
    band.draw(frozen, area, "IN");
    CHECK(frozen.finite && frozen.lines == 1);  // la ligne du milieu, pas de curseur
    // De retour : le curseur repart en retrait du son reçu.
    CHECK(band.update(1.0 / 30.0, false) && std::fabs(band.cursor() - (static_cast<double>(pushed) - LiveBand::kLagSeconds * kRate)) < 1.0);
}

void testPitchScreen() {
    using kbve::viz::LiveBand;
    using kbve::viz::PitchScreen;
    const kbve::EngineParams params = kbve::presets::klubbotOriginal();
    const std::vector<float> input = voice(static_cast<int>(4.0 * kRate));
    std::vector<kbve::PitchFrame> frames;
    renderEngine(params, input, &frames);

    // La voix reçue par paquets : l'écran mesure la même hauteur, aux mêmes instants, que le module du moteur (le
    // premier de la chaîne : il analyse la voix qui entre).
    LiveBand band;
    PitchScreen screen;
    band.prepare(kRate);
    screen.prepare(kRate);
    screen.setSettings(pitchSettings(params), pitchSettings(params));
    long long pushed = 0;
    const auto feed = [&](const float* samples, std::size_t count) {
        pushed += static_cast<long long>(count);
        band.push(samples, count, pushed);
        screen.push(samples, count, pushed);
    };
    for (std::size_t at = 0; at < input.size(); at += 1000) feed(input.data() + at, std::min<std::size_t>(1000, input.size() - at));
    const kbve::viz::PitchView& model = screen.model();
    CHECK(model.size() == frames.size());
    bool same = model.size() == frames.size();
    int voiced = 0;
    for (std::size_t i = 0; same && i < frames.size(); ++i) {
        const auto& s = model.sample(i);
        same = s.time == frames[i].time && s.voiced == frames[i].voiced && (!s.voiced || s.input == frames[i].midi);
        voiced += s.voiced ? 1 : 0;
    }
    CHECK(same && voiced > 100);

    // Le passage montré est celui de la bande ; l'échelle glisse vers la voix montrée et la couvre (au moins une octave).
    CHECK(!screen.hasVoice());
    band.update(1.0 / 30.0, false);
    CHECK(screen.update(band, 1.0 / 30.0, false) && screen.hasVoice());
    screen.update(band, 1.0, false);  // fin d'une glissade de l'échelle, s'il y en a une
    long long begin = 0, end = 0;
    CHECK(band.shown(begin, end) && begin == 0 && end > 3 * static_cast<long long>(kRate));
    double lo = 1e9, hi = -1e9;
    for (std::size_t i = 0; i < model.size(); ++i) {
        const auto& s = model.sample(i);
        if (!s.voiced || s.time < begin || s.time >= end) continue;
        lo = std::min({lo, s.input, s.current});
        hi = std::max({hi, s.input, s.current});
    }
    CHECK(screen.low() <= lo && screen.high() >= hi && screen.high() - screen.low() >= PitchScreen::kMinSpan);
    CHECK(screen.high() - screen.low() < 2.0 * (hi - lo) + 6.0);  // et pas beaucoup plus

    // Le plan : la voix qui entre et la voix produite, les notes permises, leurs noms.
    const kbve::viz::Rect area{10.0f, 100.0f, 600.0f, 260.0f};
    const PitchScreen::Labels labels;
    const kbve::viz::PitchLabels names;
    RecordingCanvas canvas(800.0f, 400.0f);
    screen.draw(canvas, area, band, labels, names);
    CHECK(canvas.finite && canvas.polylines >= 2 && canvas.lines > 3 && canvas.drew("INPUT") && canvas.drew("ALLOWED NOTES") &&
          !canvas.drew("PRESET"));

    // Plus rien ne bouge : plus rien à redessiner.
    for (int k = 0; k < 60; ++k) band.update(1.0 / 30.0, false);
    CHECK(!screen.update(band, 1.0 / 30.0, false));

    // Un réglage retouché : les courbes glissent vers leur nouvelle forme, la trace du preset apparaît en pointillés.
    kbve::EngineParams tuned = params;
    tuned.pitch.shiftSemitones += 3.0;
    screen.setSettings(pitchSettings(tuned), pitchSettings(params));
    CHECK(model.settingsDiffer() && model.focus() == kbve::viz::PitchView::Focus::Shift);
    CHECK(screen.update(band, 1.0 / 30.0, false) && model.animating());
    screen.update(band, 0.0, true);  // figé : tout de suite à sa place
    bool arrived = true;
    for (std::size_t i = 0; i < model.size(); ++i) arrived = arrived && model.shownCurrent(model.sample(i)) == model.sample(i).current;
    CHECK(arrived && !model.animating());
    RecordingCanvas tunedCanvas(800.0f, 400.0f);
    screen.draw(tunedCanvas, area, band, labels, names);
    CHECK(tunedCanvas.finite && tunedCanvas.polylines > canvas.polylines && tunedCanvas.drew("PRESET"));

    // Module coupé : dessiné estompé, sans notes permises.
    kbve::EngineParams off = tuned;
    off.pitchEnabled = false;
    screen.setSettings(pitchSettings(off), pitchSettings(params));
    RecordingCanvas offCanvas(800.0f, 400.0f);
    screen.draw(offCanvas, area, band, labels, names);
    CHECK(offCanvas.finite && offCanvas.polylines >= 2 && !offCanvas.drew("ALLOWED NOTES"));

    // Un long silence : la voix sort du passage montré.
    const std::vector<float> silence(static_cast<std::size_t>(7.0 * kRate), 0.0f);
    for (std::size_t at = 0; at < silence.size(); at += 1000) feed(silence.data() + at, std::min<std::size_t>(1000, silence.size() - at));
    band.update(1.0, false);
    screen.update(band, 1.0 / 30.0, false);
    CHECK(!screen.hasVoice());
}

void testDynamicsScreen() {
    using kbve::viz::DynamicsScreen;
    using kbve::viz::LiveBand;
    using kbve::viz::ShadowChain;
    // Le module de hauteur coupé rend la voix telle quelle, retardée de sa latence : recalée, l'entrée du compresseur
    // est la voix de la bande, tranche par tranche.
    kbve::EngineParams params = kbve::presets::klubbotOriginal();
    params.pitchEnabled = false;
    // Des passages forts et des passages faibles (-26 dB), un quart de seconde chacun : un écart que le compresseur réduit.
    std::vector<float> input = voice(static_cast<int>(4.0 * kRate));
    for (std::size_t i = 0; i < input.size(); ++i)
        if (std::fmod(static_cast<double>(i) / kRate, 0.5) >= 0.25) input[i] *= 0.05f;
    ShadowChain chain, all;
    for (ShadowChain* c : {&chain, &all}) c->prepare(kRate, 2.0 * LiveBand::kSweepSeconds + 1.0);
    LiveBand band;
    band.prepare(kRate);
    DynamicsScreen screen;
    screen.prepare(kRate);
    screen.setKind(DynamicsScreen::Kind::Compressor);
    chain.setStages(screen.stages());
    CHECK(chain.stages() == (ShadowChain::stageBit(1) | ShadowChain::stageBit(2)) && all.stages() == ShadowChain::kAllStages);
    CHECK(chain.stageLatency(0) == 0 && chain.stageLatency(1) > 0 && chain.stageLatency(2) == chain.stageLatency(1) + kbve::Compressor::kBlock);
    for (ShadowChain* c : {&chain, &all}) {
        c->setActive(true);
        c->setSettings(params, params);
        c->update(1.0);
    }
    screen.setSettings(params, params);
    for (std::size_t at = 0; at < input.size(); at += 1000) {
        const std::size_t n = std::min<std::size_t>(1000, input.size() - at);
        chain.push(input.data() + at, n);
        all.push(input.data() + at, n);
        band.push(input.data() + at, n, chain.pushed());
    }
    // Les étages gardés sont ceux de la chaîne entière, au bit près ; les autres se lisent nuls.
    bool same = chain.processed() == all.processed() && chain.processed() > 0;
    for (long long i = 0; same && i < chain.processed(); ++i)
        same = chain.at(ShadowChain::Current, 2, i) == all.at(ShadowChain::Current, 2, i) &&
               chain.at(ShadowChain::Initial, 1, i) == all.at(ShadowChain::Initial, 1, i);
    CHECK(same && chain.at(ShadowChain::Current, 5, chain.processed() / 2) == 0.0f && all.at(ShadowChain::Current, 5, chain.processed() / 2) != 0.0f);

    CHECK(!screen.hasVoice());
    for (int k = 0; k < 120; ++k) band.update(1.0 / 30.0, false);
    CHECK(screen.update(chain, band, 1.0 / 30.0, false) && screen.hasVoice());
    long long begin = 0, end = 0;
    CHECK(band.shown(begin, end) && end > 3 * static_cast<long long>(kRate));
    int compared = 0, apart = 0;
    for (long long position = begin; position < end; position += 441) {
        float peak = 0.0f, rms = 0.0f, in = 0.0f, out = 0.0f;
        if (!band.sliceAt(position, peak, rms) || !screen.levels(position, in, out) || peak < 1e-3f) continue;
        ++compared;
        if (std::fabs(in - 20.0f * std::log10(peak)) > 1e-3f) ++apart;
    }
    CHECK(compared > 200 && apart == 0);
    // Le nivellement de KlubBot rapproche passages forts et faibles.
    CHECK(screen.gap(2) < screen.gap(0) - 1.0 && !screen.settingsDiffer());

    // Le plan : l'entrée et la sortie, le gain appliqué ; pas de seuil sans compression classique.
    const kbve::viz::Rect area{10.0f, 100.0f, 600.0f, 300.0f};
    const DynamicsScreen::Labels labels;
    RecordingCanvas canvas(800.0f, 500.0f);
    screen.draw(canvas, area, band, labels);
    CHECK(canvas.finite && canvas.polylines >= 4 && canvas.drew("INPUT") && canvas.drew("GAIN APPLIED") && !canvas.drew("THRESHOLD") &&
          !canvas.drew("PRESET"));
    CHECK(!screen.update(chain, band, 1.0 / 30.0, false));  // rien de neuf : rien à redessiner

    // Compression classique (deux réglages à la fois, comme un preset : pas d'explication) : la voix est baissée au-dessus
    // du seuil, les courbes glissent vers leur nouvelle forme, la trace du preset apparaît.
    kbve::EngineParams classic = params;
    classic.compressor.ratio = 4.0;
    classic.compressor.thresholdDb = -30.0;
    screen.setSettings(classic, params);
    CHECK(screen.settingsDiffer() && screen.focus().empty());
    chain.setSettings(classic, params);
    chain.update(1.0);
    CHECK(screen.update(chain, band, 1.0 / 30.0, false));
    CHECK(screen.update(chain, band, 0.0, true));  // figé : tout de suite à sa place
    CHECK(screen.maxReduction() < -3.0 && screen.gap(2) < screen.gap(1));
    RecordingCanvas classicCanvas(800.0f, 500.0f);
    screen.draw(classicCanvas, area, band, labels);
    CHECK(classicCanvas.finite && classicCanvas.drew("THRESHOLD") && classicCanvas.drew("PRESET") && classicCanvas.polylines > canvas.polylines);
    CHECK(!screen.update(chain, band, 1.0 / 30.0, false));

    // Un seul réglage : un geste, expliqué, qui s'efface.
    kbve::EngineParams lower = classic;
    lower.compressor.thresholdDb = -36.0;
    screen.setSettings(lower, params);
    CHECK(screen.focus() == "compressor.threshold" && screen.emphasis() == 1.0);
    screen.update(chain, band, DynamicsScreen::kExplainSeconds + 0.25, false);
    CHECK(screen.emphasis() > 0.0 && screen.emphasis() < 1.0 && screen.update(chain, band, 1.0, false));
    CHECK(screen.focus().empty() && !screen.update(chain, band, 1.0 / 30.0, false));

    // De-esser : la bande des sifflantes, baissée là où elle dépasse le seuil (le preset, de-esser coupé, ne baisse rien).
    DynamicsScreen sibilants;
    sibilants.prepare(kRate);
    sibilants.setKind(DynamicsScreen::Kind::DeEsser);
    {
        // Les premiers réglages reçus ne sont pas un geste (la fenêtre s'ouvre sur ce module).
        DynamicsScreen opened;
        opened.setKind(DynamicsScreen::Kind::DeEsser);
        kbve::EngineParams on;
        on.deEsserEnabled = true;
        opened.setSettings(on, on);
        CHECK(opened.focus().empty());
    }
    kbve::EngineParams soft = params;
    soft.deEsserEnabled = true;
    soft.deEsser.thresholdDb = -60.0;
    soft.deEsser.rangeDb = 12.0;
    sibilants.setSettings(soft, params);
    chain.setStages(sibilants.stages());
    chain.setSettings(soft, params);
    chain.update(1.0);
    CHECK(chain.at(ShadowChain::Current, 2, chain.processed() / 2) == 0.0f);  // plus gardé
    sibilants.update(chain, band, 0.0, true);
    CHECK(sibilants.hasVoice() && sibilants.reducedShare(1) > 0.05 && sibilants.reducedShare(0) == 0.0 && sibilants.maxReduction() < -1.0);
    RecordingCanvas sibilantCanvas(800.0f, 500.0f);
    sibilants.draw(sibilantCanvas, area, band, labels);
    CHECK(sibilantCanvas.finite && sibilantCanvas.drew("THRESHOLD") && sibilantCanvas.polygons > 0);

    // Un long silence : la voix sort du passage montré.
    const std::vector<float> silence(static_cast<std::size_t>(7.0 * kRate), 0.0f);
    for (std::size_t at = 0; at < silence.size(); at += 1000) {
        const std::size_t n = std::min<std::size_t>(1000, silence.size() - at);
        chain.push(silence.data() + at, n);
        band.push(silence.data() + at, n, chain.pushed());
    }
    band.update(1.0, false);
    sibilants.update(chain, band, 1.0 / 30.0, false);
    CHECK(!sibilants.hasVoice());
}

/// Courbe d'un module mesurée par un moteur neuf (la méthode de la vue OBS) : dB de la raie `bin` (16384 points).
double freshResponseDb(const kbve::EngineParams& params, const char* module, std::size_t bin) {
    kbve::Engine engine;
    engine.setParams(kbve::soloModule(params, module));
    engine.prepare({kRate, 512, 1});
    const auto latency = static_cast<std::size_t>(engine.latencySamples());
    std::vector<float> x(2048 + latency + 16384, 0.0f);
    x[2048] = 1.0f;
    float* channels[1] = {x.data()};
    engine.process(channels, 1, static_cast<int>(x.size()));
    kbve::viz::Spectrum spectrum;
    spectrum.prepare(kRate, 16384, 50.0, 16000.0);
    return 10.0 * std::log10(spectrum.bins(x.data() + 2048 + latency, false)[bin] + 1e-20);
}

void testResponseScreen() {
    using kbve::viz::LiveBand;
    using kbve::viz::ResponseScreen;
    using kbve::viz::ShadowChain;
    // Le coupe-bas à 120 Hz (12 dB par octave), la hauteur coupée : la voix (140 à 260 Hz) y perd un peu de grave.
    kbve::EngineParams params = kbve::presets::klubbotOriginal();
    params.pitchEnabled = false;
    params.filterEnabled = true;
    params.filter.type = kbve::Biquad::Type::HighPass;
    params.filter.frequencyHz = 120.0;
    params.filter.q = 0.7071;
    params.filter.outputDb = 0.0;
    const std::vector<float> input = voice(static_cast<int>(4.0 * kRate));
    ShadowChain chain;
    chain.prepare(kRate, 2.0 * LiveBand::kSweepSeconds + 1.0);
    LiveBand band;
    band.prepare(kRate);
    ResponseScreen screen;
    screen.prepare(kRate);
    screen.setKind(ResponseScreen::Kind::LowCut);
    chain.setStages(screen.stages());
    // L'entrée du coupe-bas seule ; elle n'est remplie qu'après le premier recalcul.
    CHECK(chain.stages() == ShadowChain::stageBit(kbve::stageOf("filter") - 1) && !chain.filled(ShadowChain::Current));
    chain.setActive(true);
    chain.setSettings(params, params);
    chain.update(1.0);
    CHECK(chain.filled(ShadowChain::Current) && chain.filled(ShadowChain::Initial));
    screen.setSettings(params, params);
    CHECK(screen.focus().empty() && !screen.settingsDiffer());  // les premiers réglages reçus ne sont pas un geste
    for (std::size_t at = 0; at < input.size(); at += 1000) {
        const std::size_t n = std::min<std::size_t>(1000, input.size() - at);
        chain.push(input.data() + at, n);
        band.push(input.data() + at, n, chain.pushed());
    }
    for (int k = 0; k < 120; ++k) band.update(1.0 / 30.0, false);

    // La courbe : celle d'un passe-haut de Butterworth (-3 dB à la coupure, -12,3 dB une octave plus bas, 0 dB loin
    // au-dessus), mesurée dès la première image.
    CHECK(!screen.hasVoice());
    CHECK(screen.update(chain, band, 1.0 / 30.0, false) && screen.hasVoice());
    CHECK(std::fabs(screen.responseDb(1, 120.0) + 3.0) < 0.3 && std::fabs(screen.responseDb(1, 60.0) + 12.3) < 0.6 &&
          std::fabs(screen.responseDb(1, 2000.0)) < 0.05);
    // Ce qu'elle fait à la voix montrée : les graves baissent, la présence ne bouge pas.
    CHECK(screen.regionGainDb(0) < -0.5 && std::fabs(screen.regionGainDb(2)) < 0.05);
    CHECK(!screen.update(chain, band, 1.0 / 30.0, false));  // rien de neuf : rien à redessiner

    // Le plan : la voix, la courbe, l'échelle, les zones et les fréquences repères.
    const kbve::viz::Rect area{10.0f, 100.0f, 600.0f, 300.0f};
    ResponseScreen::Labels labels;
    labels.decimal = ',';
    RecordingCanvas canvas(800.0f, 500.0f);
    screen.draw(canvas, area, labels);
    CHECK(canvas.finite && canvas.polygons >= 2 && canvas.drew("INPUT") && canvas.drew("CURRENT SETTINGS") && !canvas.drew("PRESET") &&
          canvas.drew("LOWS") && canvas.drew("PRESENCE") && canvas.drew("1\xC2\xA0kHz") && canvas.drew("0\xC2\xA0" "dB") &&
          canvas.drew("\xE2\x88\x92" "12\xC2\xA0" "dB"));

    // Un seul réglage : un geste, expliqué ; la courbe glisse vers sa nouvelle forme, la trace du preset apparaît. Puis
    // l'explication s'efface et plus rien ne bouge.
    kbve::EngineParams higher = params;
    higher.filter.frequencyHz = 300.0;
    screen.setSettings(higher, params);
    CHECK(screen.focus() == "filter.frequency" && screen.emphasis() == 1.0 && screen.settingsDiffer());
    chain.setSettings(higher, params);
    chain.update(1.0);
    CHECK(screen.update(chain, band, 1.0 / 30.0, false) && std::fabs(screen.responseDb(1, 300.0) + 3.0) < 0.3);
    CHECK(screen.update(chain, band, 1.0 / 30.0, false));  // en pleine glissade
    CHECK(screen.regionGainDb(0) < -3.0 && std::fabs(screen.regionGainDb(2)) < 0.1);
    RecordingCanvas moved(800.0f, 500.0f);
    screen.draw(moved, area, labels);
    CHECK(moved.finite && moved.drew("PRESET"));
    screen.update(chain, band, ResponseScreen::kGlideSeconds + kbve::viz::Gesture::kExplainSeconds, false);
    CHECK(screen.update(chain, band, 1.0, false) && screen.focus().empty() && !screen.update(chain, band, 1.0 / 30.0, false));

    // La courbe du moteur gardé par l'écran, après d'autres réglages, est celle d'un moteur neuf.
    bool same = true;
    for (const std::size_t bin : {std::size_t{20}, std::size_t{50}, std::size_t{112}, std::size_t{400}, std::size_t{3000}}) {
        const double hz = static_cast<double>(bin) * kRate / 16384.0;
        same = same && std::fabs(screen.responseDb(1, hz) - freshResponseDb(higher, "filter", bin)) < 1e-4 &&
               std::fabs(screen.responseDb(0, hz) - freshResponseDb(params, "filter", bin)) < 1e-4;
    }
    CHECK(same);

    // Coupe-bas coupé : courbe plate ; figé, tout de suite à sa place.
    kbve::EngineParams off = higher;
    off.filterEnabled = false;
    screen.setSettings(off, params);
    CHECK(screen.focus() == "filter.enabled" && screen.update(chain, band, 0.0, true));
    CHECK(std::fabs(screen.responseDb(1, 60.0)) < 0.1 && std::fabs(screen.responseDb(1, 5000.0)) < 0.1);

    // Filtre de bande, 300 à 3400 Hz, 24 dB par octave, une résonance à 1500 Hz : son entrée est plus loin dans la
    // chaîne ; la courbe porte la résonance, coupe loin du grave et de l'aigu. Sans dosage : plate.
    ResponseScreen radio;
    radio.prepare(kRate);
    radio.setKind(ResponseScreen::Kind::Band);
    CHECK(radio.stages() == ShadowChain::stageBit(kbve::stageOf("band") - 1));
    kbve::EngineParams phone = params;
    phone.bandFilterEnabled = true;
    phone.bandFilter = kbve::BandFilterParams{};
    phone.bandFilter.peakDb = 6.0;
    radio.setSettings(phone, phone);
    chain.setStages(radio.stages());
    CHECK(!chain.filled(ShadowChain::Current));
    radio.update(chain, band, 0.0, true);
    CHECK(!radio.hasVoice() && radio.responseDb(1, 1500.0) > 4.0 && radio.responseDb(1, 100.0) < -20.0 && radio.responseDb(1, 12000.0) < -20.0);
    chain.setSettings(phone, phone);
    chain.update(1.0);
    radio.update(chain, band, 0.0, true);
    CHECK(radio.hasVoice() && radio.regionGainDb(0) < -3.0);
    RecordingCanvas radioCanvas(800.0f, 500.0f);
    radio.draw(radioCanvas, area, labels);
    CHECK(radioCanvas.finite && radioCanvas.drew("INPUT"));
    kbve::EngineParams dry = phone;
    dry.bandFilter.mix = 0.0;
    radio.setSettings(dry, phone);
    radio.update(chain, band, 0.0, true);
    CHECK(std::fabs(radio.responseDb(1, 100.0)) < 0.05 && std::fabs(radio.responseDb(1, 12000.0)) < 0.05);

    // Un long silence : la voix sort du passage montré.
    const std::vector<float> silence(static_cast<std::size_t>(13.0 * kRate), 0.0f);
    for (std::size_t at = 0; at < silence.size(); at += 1000) {
        const std::size_t n = std::min<std::size_t>(1000, silence.size() - at);
        chain.push(silence.data() + at, n);
        band.push(silence.data() + at, n, chain.pushed());
    }
    band.update(1.0, false);
    radio.update(chain, band, 1.0, false);
    CHECK(!radio.hasVoice());

    // Le temps d'une courbe (deux par réglage retouché, au plus quinze fois par seconde).
    ResponseScreen timed;
    timed.prepare(kRate);
    timed.setKind(ResponseScreen::Kind::Band);
    const auto started = std::chrono::steady_clock::now();
    for (int k = 0; k < 10; ++k) {
        phone.bandFilter.lowHz = 200.0 + 10.0 * k;
        timed.setSettings(phone, phone);
        timed.update(chain, band, 0.0, true);
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count() / 10.0;
    std::printf("   (courbe d'un filtre : %.1f ms pour un réglage retouché)\n", ms);
}

/// Pousse `samples` dans la chaîne d'ombre et la bande, par paquets de 1000.
void feed(kbve::viz::ShadowChain& chain, kbve::viz::LiveBand& band, const std::vector<float>& samples) {
    for (std::size_t at = 0; at < samples.size(); at += 1000) {
        const std::size_t n = std::min<std::size_t>(1000, samples.size() - at);
        chain.push(samples.data() + at, n);
        band.push(samples.data() + at, n, chain.pushed());
    }
}

void testResonatorScreen() {
    using kbve::viz::LiveBand;
    using kbve::viz::ResponseScreen;
    using kbve::viz::ShadowChain;
    // Le résonateur à 200 Hz, toutes les harmoniques : l'écran des filtres, sur un axe linéaire. Son entrée seule.
    ResponseScreen screen;
    screen.prepare(kRate);
    screen.setKind(ResponseScreen::Kind::Resonator);
    CHECK(screen.stages() == ShadowChain::stageBit(kbve::stageOf("resonator") - 1));
    kbve::EngineParams params = kbve::presets::klubbotOriginal();
    params.pitchEnabled = false;
    params.resonatorEnabled = true;
    params.resonator.frequencyHz = 200.0;
    params.resonator.oddHarmonics = false;
    params.resonator.feedback = 0.8;
    params.resonator.dry = 0.5;
    params.resonator.wet = 0.5;
    screen.setSettings(params, params);
    ShadowChain chain;
    chain.prepare(kRate, 2.0 * LiveBand::kSweepSeconds + 1.0);
    chain.setStages(screen.stages());
    chain.setActive(true);
    chain.setSettings(params, params);
    chain.update(1.0);
    LiveBand band;
    band.prepare(kRate);
    feed(chain, band, voice(static_cast<int>(3.0 * kRate)));
    for (int k = 0; k < 90; ++k) band.update(1.0 / 30.0, false);
    CHECK(screen.update(chain, band, 0.0, true) && screen.hasVoice());

    // Un pic sur chaque multiple de 200 Hz, un creux entre deux ; l'axe monte à une douzaine d'harmoniques.
    bool peaks = true;
    for (int k = 1; k <= 8; ++k) peaks = peaks && screen.responseDb(1, 200.0 * k) > screen.responseDb(1, 200.0 * k + 100.0) + 6.0;
    CHECK(peaks && screen.highHz() == 2500.0);
    const kbve::viz::Rect area{10.0f, 100.0f, 600.0f, 300.0f};
    ResponseScreen::Labels labels;
    labels.decimal = ',';
    RecordingCanvas canvas(800.0f, 500.0f);
    screen.draw(canvas, area, labels);
    CHECK(canvas.finite && canvas.overflows == 0 && canvas.drew("200\xC2\xA0Hz") && canvas.drew("1\xC2\xA0kHz") && canvas.drew("2\xC2\xA0kHz") &&
          !canvas.drew("LOWS") && canvas.drew("INPUT"));

    // Harmoniques impaires seulement : un pic sur deux. Un geste, expliqué ; la courbe est celle d'un moteur neuf.
    kbve::EngineParams odd = params;
    odd.resonator.oddHarmonics = true;
    screen.setSettings(odd, params);
    CHECK(screen.focus() == "resonator.odd" && screen.settingsDiffer() && screen.update(chain, band, 0.0, true));
    CHECK(screen.responseDb(1, 600.0) > screen.responseDb(1, 400.0) + 6.0 && screen.responseDb(1, 1000.0) > screen.responseDb(1, 800.0) + 6.0);
    bool same = true;
    for (const std::size_t bin : {std::size_t{74}, std::size_t{149}, std::size_t{223}, std::size_t{500}, std::size_t{1200}}) {
        const double hz = static_cast<double>(bin) * kRate / 16384.0;
        same = same && std::fabs(screen.responseDb(1, hz) - freshResponseDb(odd, "resonator", bin)) < 1e-4 &&
               std::fabs(screen.responseDb(0, hz) - freshResponseDb(params, "resonator", bin)) < 1e-4;
    }
    CHECK(same);

    // Coupé : plat.
    kbve::EngineParams off = odd;
    off.resonatorEnabled = false;
    screen.setSettings(off, params);
    screen.update(chain, band, 0.0, true);
    CHECK(std::fabs(screen.responseDb(1, 600.0)) < 0.05 && std::fabs(screen.responseDb(1, 400.0)) < 0.05);
}

void testShapeScreen() {
    using kbve::viz::LiveBand;
    using kbve::viz::ShadowChain;
    using kbve::viz::ShapeScreen;
    // La courbe de chaque module : sa formule même ; coupé, la diagonale.
    kbve::EngineParams params = kbve::presets::klubbotOriginal();
    params.pitchEnabled = false;
    params.saturatorEnabled = true;
    params.saturator = kbve::SaturatorParams{};  // 12 dB, symétrique, dosage plein
    params.bitcrusherEnabled = true;
    params.bitcrusher = kbve::BitcrusherParams{8000.0, 4.0, 0.5};
    bool formula = true;
    for (const double x : {-0.7, -0.2, 0.05, 0.3, 0.9}) {
        formula = formula && ShapeScreen::shape(ShapeScreen::Kind::Saturator, params, x) == kbve::Saturator::transfer(params.saturator, x);
        const double q = std::round(x / 0.125) * 0.125;  // 4 bits : un pas de 1/8
        formula = formula && std::fabs(ShapeScreen::shape(ShapeScreen::Kind::Bitcrusher, params, x) - (0.5 * x + 0.5 * q)) < 1e-12;
    }
    kbve::EngineParams bypassed = params;
    bypassed.saturatorEnabled = bypassed.bitcrusherEnabled = false;
    CHECK(formula && ShapeScreen::shape(ShapeScreen::Kind::Saturator, bypassed, 0.3) == 0.3 &&
          ShapeScreen::shape(ShapeScreen::Kind::Bitcrusher, bypassed, 0.3) == 0.3);

    // La saturation : son entrée et sa sortie, remplies au premier recalcul.
    const int sat = kbve::stageOf("saturator");
    ShapeScreen screen;
    screen.prepare(kRate);
    screen.setKind(ShapeScreen::Kind::Saturator);
    CHECK(screen.stages() == (ShadowChain::stageBit(sat - 1) | ShadowChain::stageBit(sat)));
    ShadowChain chain;
    chain.prepare(kRate, 2.0 * LiveBand::kSweepSeconds + 1.0);
    chain.setStages(screen.stages());
    chain.setActive(true);
    chain.setSettings(params, params);
    chain.update(1.0);
    LiveBand band;
    band.prepare(kRate);
    screen.setSettings(params, params);
    CHECK(screen.focus().empty() && !screen.settingsDiffer());
    screen.update(chain, band, 1.0 / 30.0, false);
    CHECK(!screen.hasVoice() && !screen.hasExtract());
    const kbve::viz::Rect area{10.0f, 100.0f, 700.0f, 300.0f};
    ShapeScreen::Labels labels;
    labels.decimal = ',';
    labels.inputAxis = "AXIS IN";
    labels.outputAxis = "AXIS OUT";
    RecordingCanvas waiting(800.0f, 500.0f);
    screen.draw(waiting, area, labels);
    CHECK(waiting.finite && waiting.drew("Waiting for the voice") && waiting.drew("NO EFFECT") && waiting.drew("AXIS IN") &&
          waiting.drew("AXIS OUT") && waiting.drew("+1") && !waiting.drew("INPUT"));

    feed(chain, band, voice(static_cast<int>(4.0 * kRate)));
    chain.update(1.0 / 30.0);
    for (int k = 0; k < 120; ++k) band.update(1.0 / 30.0, false);
    CHECK(screen.update(chain, band, 1.0 / 30.0, false) && screen.hasVoice() && screen.hasExtract() && screen.opacity() < 1.0);
    // L'étendue couvre la crête de la voix montrée, arrondie au dixième ; le seuil d'arrondi est là où la courbe s'écarte
    // de 10 % de sa pente au repos ; une part de la voix le dépasse.
    CHECK(screen.peak() > 0.05 && screen.range() >= screen.peak() && screen.range() - screen.peak() < 0.1 + 1e-9);
    const double h = 1e-6;
    const double slope = (kbve::Saturator::transfer(params.saturator, h) - kbve::Saturator::transfer(params.saturator, -h)) / (2.0 * h);
    const double knee = screen.knee(1);
    CHECK(std::fabs(kbve::Saturator::transfer(params.saturator, knee) / (slope * knee) - 0.9) < 1e-6 && std::fabs(screen.knee(-1) - knee) < 1e-9);
    CHECK(screen.share() > 0.0 && screen.share() < 1.0 && screen.voiceLevels() == 0.0);

    // L'extrait : 20 ms, l'entrée et la sortie du module lues dans la chaîne au même moment de la voix, calé sur un
    // passage par zéro montant à 10 % du bord.
    const std::size_t n = screen.extractSamples();
    const long long at = screen.extractIndex();
    const long long delay = chain.stageLatency(sat) - chain.stageLatency(sat - 1);
    CHECK(n == static_cast<std::size_t>(std::lround(0.020 * kRate)) && at >= chain.oldest());
    bool read = screen.extract(0).size() == n && screen.extract(1).size() == n && screen.extract(2).size() == n;
    for (std::size_t i = 0; read && i < n; ++i) {
        const long long k = at + static_cast<long long>(i);
        read = screen.extract(0)[i] == chain.at(ShadowChain::Current, sat - 1, k) && screen.extract(1)[i] == chain.at(ShadowChain::Current, sat, k + delay) &&
               screen.extract(2)[i] == chain.at(ShadowChain::Initial, sat, k + delay);
    }
    CHECK(read && screen.extract(0)[n / 10 - 1] < 0.0f && screen.extract(0)[n / 10] >= 0.0f);
    long long from = 0, to = 0;
    CHECK(screen.extractSpan(chain, from, to) && to - from == static_cast<long long>(n));

    // Il apparaît en fondu, puis rien ne bouge : pas de voix nouvelle, il reste, même après kHoldSeconds.
    CHECK(screen.update(chain, band, ShapeScreen::kFadeSeconds, false) && screen.opacity() == 1.0);
    CHECK(!screen.update(chain, band, 1.0 / 30.0, false) && !screen.update(chain, band, ShapeScreen::kHoldSeconds + 1.0, false));
    CHECK(screen.extractIndex() == at);
    RecordingCanvas canvas(800.0f, 500.0f);
    screen.draw(canvas, area, labels);
    CHECK(canvas.finite && canvas.overflows == 0 && canvas.drew("INPUT") && canvas.drew("CURRENT SETTINGS") && !canvas.drew("PRESET") &&
          canvas.drew("20\xC2\xA0ms") && canvas.drew("0") && !canvas.drew("Waiting for the voice"));

    // Un seul réglage : un geste, expliqué ; la courbe glisse ; la chaîne recalcule et l'extrait est relu au même
    // endroit (le preset en pointillés).
    kbve::EngineParams hot = params;
    hot.saturator.driveDb = 24.0;
    screen.setSettings(hot, params);
    CHECK(screen.focus() == "saturator.drive" && screen.emphasis() == 1.0 && screen.settingsDiffer());
    chain.setSettings(hot, params);
    chain.update(1.0);
    CHECK(screen.update(chain, band, 1.0 / 30.0, false) && screen.update(chain, band, 1.0 / 30.0, false));  // en pleine glissade
    bool reread = screen.extractIndex() == at;
    for (std::size_t i = 0; reread && i < n; ++i)
        reread = screen.extract(1)[i] == chain.at(ShadowChain::Current, sat, at + static_cast<long long>(i) + delay);
    CHECK(reread && screen.knee(1) < knee);
    RecordingCanvas moved(800.0f, 500.0f);
    screen.draw(moved, area, labels);
    CHECK(moved.finite && moved.drew("PRESET"));
    screen.update(chain, band, ShapeScreen::kGlideSeconds + kbve::viz::Gesture::kExplainSeconds, false);
    CHECK(screen.update(chain, band, 1.0, false) && screen.focus().empty() && !screen.update(chain, band, 1.0 / 30.0, false));

    // De la voix nouvelle après kHoldSeconds : l'extrait s'efface, le suivant apparaît ailleurs.
    feed(chain, band, voice(static_cast<int>(1.0 * kRate)));
    chain.update(1.0 / 30.0);
    for (int k = 0; k < 30; ++k) band.update(1.0 / 30.0, false);
    CHECK(screen.update(chain, band, 1.0 / 30.0, false) && screen.opacity() < 1.0 && screen.extractIndex() == at);
    for (int k = 0; k < 40; ++k) screen.update(chain, band, 1.0 / 30.0, false);
    CHECK(screen.hasExtract() && screen.extractIndex() != at && screen.opacity() == 1.0);

    // Figé : un extrait arrive tout de suite, sans fondu.
    ShapeScreen frozen;
    frozen.prepare(kRate);
    frozen.setKind(ShapeScreen::Kind::Saturator);
    frozen.setSettings(hot, params);
    CHECK(frozen.update(chain, band, 0.0, true) && frozen.hasExtract() && frozen.opacity() == 1.0 && !frozen.update(chain, band, 1.0, true));

    // Le bitcrusher, 4 bits, dosage plein : la sortie de l'extrait tombe sur les niveaux, et chaque valeur est tenue
    // plusieurs échantillons (8 kHz).
    const int crush = kbve::stageOf("bitcrusher");
    kbve::EngineParams steps = params;
    steps.bitcrusher.mix = 1.0;
    ShapeScreen crusher;
    crusher.prepare(kRate);
    crusher.setKind(ShapeScreen::Kind::Bitcrusher);
    CHECK(crusher.stages() == (ShadowChain::stageBit(crush - 1) | ShadowChain::stageBit(crush)));
    crusher.setSettings(steps, steps);
    chain.setStages(crusher.stages());
    chain.setSettings(steps, steps);
    chain.update(1.0);
    CHECK(crusher.update(chain, band, 0.0, true) && crusher.hasVoice() && crusher.hasExtract());
    const std::size_t m = crusher.extractSamples();
    bool onLevels = m == static_cast<std::size_t>(std::lround(0.005 * kRate)) && crusher.extract(1).size() == m;
    int changes = 0;
    for (std::size_t i = 0; onLevels && i < m; ++i) {
        const double v = crusher.extract(1)[i] / 0.125;
        onLevels = std::fabs(v - std::round(v)) < 1e-4;
        changes += i > 0 && crusher.extract(1)[i] != crusher.extract(1)[i - 1] ? 1 : 0;
    }
    CHECK(onLevels && changes <= static_cast<int>(m / 4));
    CHECK(crusher.voiceLevels() >= 2.0 && crusher.voiceLevels() <= 2.0 * crusher.range() / 0.125 + 1.0 && crusher.share() == 0.0);
    RecordingCanvas crushed(800.0f, 500.0f);
    crusher.draw(crushed, area, labels);
    CHECK(crushed.finite && crushed.overflows == 0 && crushed.drew("5\xC2\xA0ms") && crushed.drew("INPUT"));
    kbve::EngineParams crushOff = steps;
    crushOff.bitcrusherEnabled = false;
    crusher.setSettings(crushOff, steps);
    CHECK(crusher.focus() == "bitcrusher.enabled" && crusher.voiceLevels() == 0.0);

    // Un long silence : la voix sort du passage montré ; l'extrait, lui, reste.
    feed(chain, band, std::vector<float>(static_cast<std::size_t>(13.0 * kRate), 0.0f));
    chain.update(1.0 / 30.0);
    band.update(1.0, false);
    crusher.update(chain, band, 1.0, false);
    CHECK(!crusher.hasVoice() && crusher.hasExtract());
}

/// Niveau efficace (dB) d'une tranche de la chaîne, calculé comme l'écran de l'écho et de la réverbération.
float sliceDb(const kbve::viz::ShadowChain& chain, kbve::viz::ShadowChain::Which which, int stage, long long begin, long long n) {
    double e = 0.0;
    for (long long i = begin; i < begin + n; ++i) {
        const double v = chain.at(which, stage, i);
        e += v * v;
    }
    return static_cast<float>(std::max(-120.0, 10.0 * std::log10(e / static_cast<double>(n) + 1e-20)));
}

void testTailScreen() {
    using kbve::viz::EchoView;
    using kbve::viz::LiveBand;
    using kbve::viz::ReverbView;
    using kbve::viz::ShadowChain;
    using kbve::viz::TailScreen;
    kbve::EngineParams params = kbve::presets::klubbotOriginal();
    params.pitchEnabled = false;
    params.delayEnabled = true;
    params.delay.timeMs = 250.0;
    params.delay.feedback = 0.5;
    params.delay.toneHz = 6000.0;
    params.delay.pingPong = false;
    params.delay.mix = 0.5;
    params.reverbEnabled = true;
    params.reverb.size = 0.5;
    params.reverb.decaySeconds = 1.5;
    params.reverb.toneHz = 8000.0;
    params.reverb.preDelayMs = 20.0;
    params.reverb.mix = 0.4;

    // L'écho : son entrée et sa sortie ; le son bref, mesuré comme la vue d'OBS, tout de suite.
    const int echo = kbve::stageOf("delay");
    TailScreen screen;
    screen.prepare(kRate);
    screen.setKind(TailScreen::Kind::Delay);
    CHECK(screen.stages() == (ShadowChain::stageBit(echo - 1) | ShadowChain::stageBit(echo)));
    screen.setSettings(params, params);
    CHECK(screen.focus().empty() && !screen.settingsDiffer());
    ShadowChain chain;
    chain.prepare(kRate, 2.0 * LiveBand::kSweepSeconds + 1.0);
    chain.setStages(screen.stages());
    chain.setActive(true);
    chain.setSettings(params, params);
    chain.update(1.0);
    LiveBand band;
    band.prepare(kRate);
    CHECK(screen.update(chain, band, 1.0 / 30.0, false) && !screen.hasExtract());
    const std::vector<EchoView::Tap> taps = EchoView::measureTaps(params, kRate);
    bool same = taps.size() >= 3 && taps.size() == screen.taps(1).size() && taps.size() == screen.taps(0).size();
    for (std::size_t k = 0; same && k < taps.size(); ++k) same = taps[k].seconds == screen.taps(1)[k].seconds && taps[k].db == screen.taps(1)[k].db;
    int audible = 0;
    for (const EchoView::Tap& tap : taps) audible += tap.db >= EchoView::kAudibleDb ? 1 : 0;
    CHECK(same && audible >= 3 && screen.repeats(1) == audible && screen.repeats(0) == audible && std::fabs(taps[0].seconds - 0.25) < 0.002);
    // Au moins trois répétitions et demie, au plus 3 s ; jusqu'à la dernière au-dessus de -48 dB, et une demi-période.
    double last = 0.0;
    for (const EchoView::Tap& tap : taps)
        if (tap.db >= -48.0) last = tap.seconds;
    CHECK(std::fabs(screen.span() - std::min(3.0, std::max(0.875, last + 0.125))) < 1e-9);
    const kbve::viz::Rect area{10.0f, 100.0f, 700.0f, 300.0f};
    TailScreen::Labels labels;
    labels.decimal = ',';
    RecordingCanvas waiting(800.0f, 500.0f);
    screen.draw(waiting, area, labels);
    CHECK(waiting.finite && waiting.overflows == 0 && waiting.drew("Waiting for the voice") && waiting.drew("A SHORT SOUND") &&
          waiting.drew("END OF THE LAST PHRASE") && waiting.drew("+0,5\xC2\xA0s") && waiting.drew("+1\xC2\xA0s") &&
          waiting.drew("\xE2\x88\x92" "24\xC2\xA0" "dB") && !waiting.drew("PRESET"));

    // Trois secondes de voix (coupée de silences de 200 ms, trop courts pour finir une phrase), puis elle se tait : la
    // chaîne garde une seconde de silence. La fin de la phrase est trouvée, figé : tout de suite, sans fondu.
    feed(chain, band, voice(static_cast<int>(3.0 * kRate)));
    feed(chain, band, std::vector<float>(static_cast<std::size_t>(1.5 * kRate), 0.0f));
    chain.update(1.0 / 30.0);
    for (int k = 0; k < 135; ++k) band.update(1.0 / 30.0, false);
    CHECK(chain.paused() && chain.processed() == chain.received());
    CHECK(screen.update(chain, band, 0.0, true) && screen.hasExtract() && screen.opacity() == 1.0);
    const long long n = screen.sliceSamples();
    const long long at = screen.extractIndex();
    const std::size_t valid = screen.extractValid();
    const long long lag = chain.stageLatency(echo - 1);  // l'entrée du module, en retard sur la voix reçue
    CHECK(n == std::lround(0.01 * kRate) && at >= chain.oldest() && (at - lag) % n == 0 && screen.extractSlices() == 130 && valid >= 90 &&
          valid <= 130);
    // Les niveaux : ceux de la chaîne, tranche par tranche (les sorties au même moment de la voix) ; la voix reçue se
    // tait entre la 30e et la 31e tranche (0,3 s), et ne reprend pas.
    const long long delay = chain.stageLatency(echo) - chain.stageLatency(echo - 1);
    bool read = screen.extractDb(0).size() == 130 && screen.extractDb(1).size() == 130 && screen.extractDb(2).size() == 130;
    for (std::size_t k = 0; read && k < valid; ++k) {
        const long long begin = at + static_cast<long long>(k) * n;
        read = std::fabs(screen.extractDb(0)[k] - sliceDb(chain, ShadowChain::Current, echo - 1, begin, n)) < 1e-4f &&
               std::fabs(screen.extractDb(1)[k] - sliceDb(chain, ShadowChain::Current, echo, begin + delay, n)) < 1e-4f &&
               std::fabs(screen.extractDb(2)[k] - sliceDb(chain, ShadowChain::Initial, echo, begin + delay, n)) < 1e-4f;
    }
    bool silent = true;
    for (std::size_t k = 30; k < valid; ++k) silent = silent && sliceDb(chain, ShadowChain::Current, 0, at - lag + static_cast<long long>(k) * n, n) <= ShadowChain::kVoiceDb;
    CHECK(read && sliceDb(chain, ShadowChain::Current, 0, at - lag + 29 * n, n) > ShadowChain::kVoiceDb && silent);
    // Après la voix, ses répétitions : 250 ms après la fin, la sortie est bien au-dessus de l'entrée.
    CHECK(screen.extractDb(1)[30 + 26] > screen.extractDb(0)[30 + 26] + 30.0f && screen.extractDb(1)[30 + 26] > -40.0f);
    long long from = 0, to = 0;
    CHECK(screen.extractSpan(chain, from, to) && to - from == static_cast<long long>(valid) * n);
    CHECK(!screen.update(chain, band, 1.0, true) && !screen.update(chain, band, 1.0, false));  // au repos : rien ne bouge
    RecordingCanvas canvas(800.0f, 500.0f);
    screen.draw(canvas, area, labels);
    CHECK(canvas.finite && canvas.overflows == 0 && canvas.drew("INPUT") && canvas.drew("CURRENT SETTINGS") && !canvas.drew("PRESET") &&
          !canvas.drew("Waiting for the voice") && canvas.drew("0,5\xC2\xA0s"));

    // Sans figer : l'extrait apparaît en fondu, puis plus rien ne bouge.
    TailScreen fading;
    fading.prepare(kRate);
    fading.setKind(TailScreen::Kind::Delay);
    fading.setSettings(params, params);
    CHECK(fading.update(chain, band, 1.0 / 30.0, false) && fading.hasExtract() && fading.opacity() < 1.0 && fading.extractIndex() == at);
    CHECK(fading.update(chain, band, TailScreen::kGlideSeconds + 0.6, false) && fading.opacity() == 1.0);
    CHECK(!fading.update(chain, band, 1.0 / 30.0, false));

    // Un seul réglage : un geste, expliqué ; les répétitions et l'échelle des temps glissent ; la chaîne recalcule et
    // l'extrait est relu au même endroit (le preset en pointillés).
    kbve::EngineParams slow = params;
    slow.delay.timeMs = 500.0;
    screen.setSettings(slow, params);
    CHECK(screen.focus() == "delay.time" && screen.emphasis() == 1.0 && screen.settingsDiffer());
    chain.setSettings(slow, params);
    chain.update(1.0);
    CHECK(screen.update(chain, band, 1.0 / 30.0, false) && std::fabs(screen.taps(1)[0].seconds - 0.5) < 0.002 &&
          std::fabs(screen.taps(0)[0].seconds - 0.25) < 0.002 && screen.span() > 1.75 - 1e-9);
    CHECK(screen.update(chain, band, 1.0 / 30.0, false) && screen.extractIndex() == at);  // en pleine glissade
    bool reread = true;
    for (std::size_t k = 0; reread && k < screen.extractValid(); ++k)
        reread = std::fabs(screen.extractDb(1)[k] - sliceDb(chain, ShadowChain::Current, echo, at + static_cast<long long>(k) * n + delay, n)) < 1e-4f;
    bool differs = false;  // les répétitions ne tombent plus au même moment
    for (std::size_t k = 30; k < screen.extractValid(); ++k) differs = differs || std::fabs(screen.extractDb(1)[k] - screen.extractDb(2)[k]) > 3.0f;
    CHECK(reread && differs);
    RecordingCanvas moved(800.0f, 500.0f);
    screen.draw(moved, area, labels);
    CHECK(moved.finite && moved.overflows == 0 && moved.drew("PRESET"));
    screen.update(chain, band, TailScreen::kGlideSeconds + kbve::viz::Gesture::kExplainSeconds, false);
    CHECK(screen.update(chain, band, 1.0, false) && screen.focus().empty() && !screen.update(chain, band, 1.0 / 30.0, false));

    // La réverbération : son entrée et sa sortie ; son extinction, celle de la vue d'OBS.
    const int room = kbve::stageOf("reverb");
    TailScreen reverb;
    reverb.prepare(kRate);
    reverb.setKind(TailScreen::Kind::Reverb);
    CHECK(reverb.stages() == (ShadowChain::stageBit(room - 1) | ShadowChain::stageBit(room)));
    reverb.setSettings(params, params);
    chain.setStages(reverb.stages());
    chain.setSettings(params, params);
    chain.update(1.0);
    const auto started = std::chrono::steady_clock::now();
    const ReverbView::Decay decay = ReverbView::measureDecay(params, kRate);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    // Les répétitions de l'écho entrent encore dans la réverbération après la voix : la fin de la phrase est celle de
    // la voix reçue, la même que pour l'écho.
    CHECK(reverb.update(chain, band, 0.0, true) && reverb.hasExtract() && reverb.extractIndex() - chain.stageLatency(room - 1) == at - lag);
    CHECK(decay.seconds > 1.1 && decay.seconds < 1.9 && reverb.decaySeconds(1) == decay.seconds && reverb.decaySeconds(0) == decay.seconds);
    CHECK(reverb.decayDb(1, 0.005) == decay.curve[0] && reverb.decayDb(1, 0.505) == decay.curve[50] && decay.curve[0] < -100.0);
    CHECK(std::fabs(reverb.span() - std::clamp(decay.end * 1.05, 0.5, 10.0)) < 1e-9);
    // Sans l'écho : après la voix, la queue de la pièce seule (relue au même endroit).
    kbve::EngineParams roomy = params;
    roomy.delayEnabled = false;
    reverb.setSettings(roomy, roomy);
    CHECK(reverb.focus().empty());  // l'écho n'est pas un réglage de la réverbération
    chain.setSettings(roomy, roomy);
    chain.update(1.0);
    CHECK(reverb.update(chain, band, 0.0, true) && reverb.extractIndex() - chain.stageLatency(room - 1) == at - lag);
    const std::size_t tail = reverb.extractValid();
    CHECK(tail >= 90 && reverb.extractDb(1)[30 + 20] > reverb.extractDb(0)[30 + 20] + 20.0f && reverb.extractDb(1)[30 + 20] > -45.0f);
    RecordingCanvas hall(800.0f, 500.0f);
    reverb.draw(hall, area, labels);
    CHECK(hall.finite && hall.overflows == 0 && hall.drew("A SHORT SOUND") && hall.drew("\xE2\x88\x92" "48\xC2\xA0" "dB") && hall.drew("\xC2\xA0s"));
    kbve::EngineParams longer = roomy;
    longer.reverb.decaySeconds = 3.0;
    reverb.setSettings(longer, roomy);
    CHECK(reverb.focus() == "reverb.decay" && reverb.update(chain, band, 0.2, false));
    CHECK(reverb.decaySeconds(1) > reverb.decaySeconds(0) + 0.8 && reverb.span() > decay.end * 1.05);
    kbve::EngineParams dry = longer;
    dry.reverbEnabled = false;
    reverb.setSettings(dry, roomy);
    reverb.update(chain, band, 1.0, true);
    CHECK(reverb.focus() == "reverb.enabled" && reverb.decaySeconds(1) == 0.0 && reverb.span() == std::clamp(decay.end * 1.05, 0.5, 10.0));
    RecordingCanvas off(800.0f, 500.0f);
    reverb.draw(off, area, labels);
    CHECK(off.finite && off.overflows == 0 && off.drew("PRESET"));

    // Le silence seul : pas de fin de phrase, pas d'extrait.
    ShadowChain quiet;
    quiet.prepare(kRate, 2.0 * LiveBand::kSweepSeconds + 1.0);
    quiet.setStages(screen.stages());
    quiet.setActive(true);
    quiet.setSettings(params, params);
    quiet.update(1.0);
    LiveBand still;
    still.prepare(kRate);
    feed(quiet, still, std::vector<float>(static_cast<std::size_t>(3.0 * kRate), 0.0f));
    quiet.update(1.0 / 30.0);
    for (int k = 0; k < 90; ++k) still.update(1.0 / 30.0, false);
    TailScreen empty;
    empty.prepare(kRate);
    empty.setKind(TailScreen::Kind::Delay);
    empty.setSettings(params, params);
    empty.update(quiet, still, 0.0, true);
    CHECK(!empty.hasExtract() && empty.extractIndex() == -1);
    std::printf("   (extinction d'une réverbération : %.1f ms par mesure)\n", ms);
}

void testSettingsSheet() {
    using namespace kbve::viz;
    using namespace ui;
    namespace m = kbve::viz::material;
    // Matières de la fiche et de ses touches de clavier dessinées (rayons de la maquette : 12 et 4 px).
    CHECK(m::sheet(0, 0, 460, 300).radius == 12.0f && m::keyLabel(0, 0, 22, 18).radius == 4.0f);

    SettingsSheet sheet;
    SettingsSheet::Content content;
    content.title = "Paramètres";
    content.theme = "Thème du module";
    content.themeNote = "Seul le panneau du module change.";
    content.tips = "Bulles d'aide au survol";
    content.tipsNote = "Les bulles qu'on ouvre soi-même restent. Ces choix sont mémorisés sur cet ordinateur, pour tous les projets.";
    content.shortcutsTitle = "RACCOURCIS CLAVIER";
    content.shortcutsNote = "Le minimum de raccourcis, et seulement quand la fenêtre du plugin a le clavier.";
    content.shortcuts = {{"Annuler", "Ctrl Z"}, {"Potard : réglage fin", "Maj + glisser"},
                         {"Potard, curseur : pas à pas, grand pas", "\xE2\x86\x91 \xE2\x86\x93 \xC2\xB7 Page_\xE2\x86\x91 Page_\xE2\x86\x93"}};
    sheet.setContent(content);
    const auto inside = [](const Rect& outer, const Rect& r) {
        return r.x >= outer.x - 0.01f && r.y >= outer.y - 0.01f && r.x + r.w <= outer.x + outer.w + 0.01f && r.y + r.h <= outer.y + outer.h + 0.01f;
    };
    const auto apart = [](const Rect& a, const Rect& b) {
        return a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y;
    };
    {
        // Centrée, 460 px au plus ; ses commandes (fermer, thème, bulles) posées dedans, sans se toucher.
        RecordingCanvas c(1120.0f, 760.0f);
        const SettingsSheet::Places p = sheet.layout(c, 1120.0f, 760.0f, 120.0f);
        CHECK(p.panel.w == SettingsSheet::kMaxWidth && std::fabs(p.panel.x + 0.5f * p.panel.w - 560.0f) <= 0.5f && p.panel.y >= 12.0f &&
              p.panel.y + p.panel.h <= 760.0f);
        CHECK(inside(p.panel, p.close) && inside(p.panel, p.theme) && inside(p.panel, p.tips));
        CHECK(apart(p.close, p.theme) && apart(p.theme, p.tips) && p.close.y < p.theme.y && p.theme.y < p.tips.y);
        // Dessinée : le voile, la fiche, ses textes (dans la fiche, sans chevauchement), les touches une à une (« _ » :
        // une espace dans la touche), « + » et « · » entre elles.
        sheet.draw(c, 1.0f);
        CHECK(c.drew("Paramètres") && c.drew("Thème du module") && c.drew("Bulles d'aide") && c.drew("Annuler") && c.drew("Ctrl") &&
              c.drew("Page \xE2\x86\x91") && c.drew("+") && c.drew("\xC2\xB7") && c.drew("mémorisés") && !c.drew("_"));
        CHECK(c.finite && c.overflows == 0 && !c.overlapping());
        bool within = true;
        for (const RecordingCanvas::TextBox& b : c.boxes)
            within = within && b.left >= p.panel.x && b.right <= p.panel.x + p.panel.w && b.y > p.panel.y && b.y < p.panel.y + p.panel.h;
        CHECK(within);
    }
    {
        // Fenêtre étroite : 20 px de marge de chaque côté ; les notes passent à la ligne.
        RecordingCanvas c(400.0f, 700.0f);
        const SettingsSheet::Places p = sheet.layout(c, 400.0f, 700.0f, 120.0f);
        CHECK(p.panel.w == 360.0f && p.panel.x == 20.0f && inside(p.panel, p.theme));
        sheet.draw(c, 1.0f);
        CHECK(c.overflows == 0 && !c.overlapping());
    }
    {
        // Ouverte, elle prend tous les clics : dehors, elle se referme ; dedans, rien. Fermée, elle ne prend rien.
        Surface s;
        Keycap under;
        under.frame = {0.0f, 0.0f, 40.0f, 30.0f};
        int pressed = 0, dismissed = 0;
        under.onPress = [&] { ++pressed; };
        sheet.onDismiss = [&] { ++dismissed; };
        s.add(under);
        s.add(sheet);
        RecordingCanvas c(1120.0f, 760.0f);
        const SettingsSheet::Places p = sheet.layout(c, 1120.0f, 760.0f, 120.0f);
        sheet.catching = true;
        click(s, {10.0f, 10.0f});
        CHECK(dismissed == 1 && pressed == 0);
        click(s, {p.panel.x + 30.0f, p.panel.y + p.panel.h - 10.0f});
        CHECK(dismissed == 1);
        sheet.catching = false;
        click(s, {10.0f, 10.0f});
        CHECK(dismissed == 1 && pressed == 1);
    }
}

int main() {
    testIcons();
    testChrome();
    testLibrary();
    testSettingsSheet();
    testRaster();
    testRasterPrimitives();
    testControls();
    testQueue();
    testTelemetryLeavesSoundUnchanged();
    testPitchViewMatchesEngine();
    testGlide();
    testExplain();
    testStages();
    testShadowChainBackground();
    testCarrierPhase();
    testRingScope();
    testStreamIndex();
    testLiveBand();
    testPitchScreen();
    testDynamicsScreen();
    testResponseScreen();
    testResonatorScreen();
    testShapeScreen();
    testTailScreen();
    testSpectrum();
    testModuleViews();
    testPauseKeepsLastPhrase();
    testDraw();
    testPresetView();
    testDeEsserView();
    testNewChips();
    testPerformanceView();
    testSoloResponse();
    testModuleViewRegistry();
    if (g_failures == 0) std::printf("Tous les tests des vues passent (%d vérifications).\n", g_checks);
    else std::fprintf(stderr, "%d échec(s) sur %d vérifications.\n", g_failures, g_checks);
    return g_failures == 0 ? 0 : 1;
}
