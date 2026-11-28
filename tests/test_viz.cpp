// Tests des vues : ce qu'elles montrent est ce que fait le moteur.
// - La file de mesures du fil audio : ordre, file pleine, file vide.
// - Les mesures ne changent rien au son.
// - La vue de hauteur recalcule exactement la correction rendue par le moteur, et suit un changement de réglage.
// - Un changement de réglage fait glisser les courbes, sans saut, même quand il se répète en pleine glissade.
// - L'arrêt sur la dernière phrase la garde, même après un long silence.
// - Le dessin passe à toutes les tailles, sans valeur non finie.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "kbve/Engine.h"
#include "kbve/Presets.h"
#include "kbve/Telemetry.h"
#include "kbve/viz/PitchView.h"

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

/// Surface de dessin de test : compte les tracés et vérifie que tout est fini.
class RecordingCanvas final : public kbve::viz::Canvas {
public:
    int polylines = 0, texts = 0;
    bool finite = true;
    void fillRect(float x, float y, float w, float h, kbve::viz::Color) override { check(x, y, w, h); }
    void strokeRect(float x, float y, float w, float h, kbve::viz::Color, float) override { check(x, y, w, h); }
    void line(kbve::viz::Point a, kbve::viz::Point b, kbve::viz::Color, float, bool) override { check(a.x, a.y, b.x, b.y); }
    void polyline(const kbve::viz::Point* p, std::size_t n, kbve::viz::Color, float, bool) override {
        ++polylines;
        for (std::size_t i = 0; i < n; ++i) check(p[i].x, p[i].y, 0, 0);
    }
    void dot(kbve::viz::Point c, float r, kbve::viz::Color) override { check(c.x, c.y, r, 0); }
    void text(float x, float y, const char* s, kbve::viz::Color, kbve::viz::Align) override {
        ++texts;
        check(x, y, 0, 0);
        finite = finite && s != nullptr;
    }
    float textWidth(const char* s) override { return 6.0f * static_cast<float>(std::strlen(s)); }
    float lineHeight() override { return 14.0f; }
    void clip(float, float, float, float) override {}
    void resetClip() override {}

private:
    void check(float a, float b, float c, float d) { finite = finite && std::isfinite(a) && std::isfinite(b) && std::isfinite(c) && std::isfinite(d); }
};

void testDraw() {
    const kbve::EngineParams params = kbve::presets::klubbotOriginal();
    std::vector<kbve::PitchFrame> frames;
    renderEngine(params, voice(static_cast<int>(3.0 * kRate)), &frames);
    kbve::viz::PitchView view;
    view.prepare(kRate);
    view.setSettings(pitchSettings(params), pitchSettings(params));

    RecordingCanvas empty;
    view.draw(empty, 600.0f, 300.0f, kbve::viz::Theme::dark(), kbve::viz::PitchLabels{});
    CHECK(empty.finite && empty.polylines == 0 && empty.texts > 0);  // en attente de voix

    for (const auto& f : frames) view.push(f);
    for (float w : {40.0f, 200.0f, 600.0f, 1600.0f})
        for (float h : {30.0f, 160.0f, 400.0f}) {
            RecordingCanvas c;
            view.setPointer(true, 0.5f * w, 0.5f * h);
            view.draw(c, w, h, kbve::viz::Theme::light(), kbve::viz::PitchLabels{});
            CHECK(c.finite);
            if (w >= 600.0f && h >= 160.0f) CHECK(c.polylines >= 3);  // voix d'origine, preset, réglage en cours
        }
}

}  // namespace

int main() {
    testQueue();
    testTelemetryLeavesSoundUnchanged();
    testPitchViewMatchesEngine();
    testGlide();
    testPauseKeepsLastPhrase();
    testDraw();
    if (g_failures == 0) std::printf("Tous les tests des vues passent (%d vérifications).\n", g_checks);
    else std::fprintf(stderr, "%d échec(s) sur %d vérifications.\n", g_failures, g_checks);
    return g_failures == 0 ? 0 : 1;
}
