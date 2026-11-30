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
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "kbve/Engine.h"
#include "kbve/Presets.h"
#include "kbve/Telemetry.h"
#include "kbve/viz/ModuleViews.h"
#include "kbve/viz/PerformanceView.h"
#include "kbve/viz/PitchView.h"
#include "kbve/viz/PresetView.h"
#include "kbve/viz/ShadowChain.h"
#include "kbve/viz/SpectrumView.h"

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

int main() {
    testQueue();
    testTelemetryLeavesSoundUnchanged();
    testPitchViewMatchesEngine();
    testGlide();
    testExplain();
    testStages();
    testShadowChainBackground();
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
