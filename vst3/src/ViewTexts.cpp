#include "ViewTexts.h"

#include <map>
#include <mutex>

#include "Texts.h"
#include "kbve/Modules.h"

namespace kbve::vst3 {

const ViewTexts& ViewTexts::instance() {
    static const ViewTexts texts;
    return texts;
}

const char* ViewTexts::keep(const char* key, const char* fallback) {
    storage_.push_back(Texts::instance().get(key, fallback));
    return storage_.back().c_str();
}

kbve::viz::FrameLabels ViewTexts::frame() {
    kbve::viz::FrameLabels l;
    l.input = keep("Viz.Legend.Input", l.input);
    l.preset = keep("Viz.Legend.Preset", l.preset);
    l.current = keep("Viz.Legend.Current", l.current);
    l.live = keep("Viz.State.Live", l.live);
    l.paused = keep("Viz.State.Paused", l.paused);
    l.noSignal = keep("Viz.State.NoSignal", l.noSignal);
    l.inactive = keep("Viz.State.Inactive", l.inactive);
    l.noSignalHint = keep("Viz.NoSignalHint", l.noSignalHint);
    return l;
}

ViewTexts::ViewTexts() {
    kbve::viz::PresetLabels& l = preset_;
    l.frame = frame();
    l.chain = keep("PresetView.Chain", l.chain);
    l.levels = keep("PresetView.Levels", l.levels);
    l.input = keep("PresetView.Input", l.input);
    l.output = keep("PresetView.Output", l.output);
    l.modified = keep("PresetView.Modified", l.modified);
    l.revert = keep("PresetView.Revert", l.revert);
    l.retouched = keep("PresetView.Retouched", l.retouched);
    l.noModule = keep("PresetView.NoModule", l.noModule);
    l.filterOff = keep("PresetView.Bypassed", l.filterOff);  // le plugin contourné (OBS : le filtre désactivé)
    l.nearClip = keep("PresetView.NearClip", l.nearClip);
    l.quick = keep("PresetView.Quick", l.quick);
    l.intensity = keep("PresetView.Intensity", l.intensity);
    l.pitchOffset = keep("PresetView.PitchOffset", l.pitchOffset);
    l.volume = keep("PresetView.Volume", l.volume);
    l.semitones = keep("PresetView.Semitones", l.semitones);
    l.allNotes = keep("PresetView.AllNotes", l.allNotes);
    l.intonation = keep("PresetView.Intonation", l.intonation);
    l.formants = keep("PresetView.Formants", l.formants);
    l.percent = keep("Viz.Percent", l.percent);
    l.colon = keep("Viz.Colon", l.colon);
    l.decimal = Texts::instance().get("Viz.Decimal", ".").c_str()[0];
    l.parameterName = &viewParameterName;
    for (int k = 0; k < 12; ++k) {
        const std::string key = "Note." + std::to_string(k);
        l.noteNames[k] = keep(key.c_str(), l.noteNames[k]);
    }

    // Les mêmes clés que la vue de hauteur d'OBS (obs/src/kbve-dock.cpp, pitchLabels).
    kbve::viz::PitchLabels& p = pitch_;
    p.frame = l.frame;
    p.allowed = keep("Viz.Allowed", p.allowed);
    p.freeZone = keep("Viz.FreeZone", p.freeZone);
    p.mean = keep("Viz.Mean", p.mean);
    p.colon = l.colon;
    p.unvoiced = keep("Viz.Unvoiced", p.unvoiced);
    p.cents = keep("Viz.Cents", p.cents);
    p.semitones = keep("Viz.Semitones", p.semitones);
    p.seconds = keep("Viz.Seconds", p.seconds);
    p.off = keep("Viz.Metric.CorrectionOff", p.off);
    p.percent = l.percent;
    p.decimal = l.decimal;
    p.shift = keep("Viz.Metric.Shift", p.shift);
    p.notes = keep("Viz.Metric.Notes", p.notes);
    p.allNotes = keep("Viz.Metric.AllNotes", p.allNotes);
    p.monotone = keep("Viz.Metric.Monotone", p.monotone);
    p.correction = keep("Viz.Metric.Correction", p.correction);
    p.intonation = keep("Viz.Metric.Intonation", p.intonation);
    p.amount = keep("Viz.Metric.Amount", p.amount);
    p.notesText = keep("Viz.Text.Notes", p.notesText);
    p.monotoneText = keep("Viz.Text.Monotone", p.monotoneText);
    p.keepText = keep("Viz.Text.Keep", p.keepText);
    p.moduleOff = keep("Viz.Text.Off", p.moduleOff);
    p.explainShift = keep("Viz.Explain.Shift", p.explainShift);
    p.explainNotes = keep("Viz.Explain.Notes", p.explainNotes);
    p.explainAllNotes = keep("Viz.Explain.AllNotes", p.explainAllNotes);
    p.explainZone = keep("Viz.Explain.Zone", p.explainZone);
    p.explainSnap = keep("Viz.Explain.Snap", p.explainSnap);
    p.explainSmoothing = keep("Viz.Explain.Smoothing", p.explainSmoothing);
    p.explainMonotone = keep("Viz.Explain.Monotone", p.explainMonotone);
    p.explainMonotoneOff = keep("Viz.Explain.MonotoneOff", p.explainMonotoneOff);
    p.explainIntonation = keep("Viz.Explain.Intonation", p.explainIntonation);
    p.explainSyllable = keep("Viz.Explain.Syllable", p.explainSyllable);
    p.explainSyllableOff = keep("Viz.Explain.SyllableOff", p.explainSyllableOff);
    p.explainAmount = keep("Viz.Explain.Amount", p.explainAmount);
    p.explainModuleOn = keep("Viz.Explain.ModuleOn", p.explainModuleOn);
    p.explainModuleOff = keep("Viz.Explain.ModuleOff", p.explainModuleOff);
    p.explainCorrectionOn = keep("Viz.Explain.CorrectionOn", p.explainCorrectionOn);
    p.explainCorrectionOff = keep("Viz.Explain.CorrectionOff", p.explainCorrectionOff);
    for (int k = 0; k < 12; ++k) p.noteNames[k] = l.noteNames[k];
}

const char* viewParameterName(const char* id) {
    // Interrupteur d'un module : son nom court (« Pitch », « Ring Mod »), celui des pastilles de la chaîne.
    if (kbve::moduleNameOfToggle(id) != nullptr) return kbve::moduleInfoOf(id)->shortName;
    static std::mutex lock;
    static std::map<std::string, std::string> names;
    const std::lock_guard<std::mutex> guard(lock);
    auto it = names.find(id);
    if (it == names.end()) it = names.emplace(id, Texts::instance().get(id, id)).first;
    return it->second.c_str();
}

}  // namespace kbve::vst3
