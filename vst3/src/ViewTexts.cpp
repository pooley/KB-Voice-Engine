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

ViewTexts::ViewTexts() {
    kbve::viz::PresetLabels& l = preset_;
    l.frame.input = keep("Viz.Legend.Input", l.frame.input);
    l.frame.preset = keep("Viz.Legend.Preset", l.frame.preset);
    l.frame.current = keep("Viz.Legend.Current", l.frame.current);
    l.frame.live = keep("Viz.State.Live", l.frame.live);
    l.frame.paused = keep("Viz.State.Paused", l.frame.paused);
    l.frame.noSignal = keep("Viz.State.NoSignal", l.frame.noSignal);
    l.frame.inactive = keep("Viz.State.Inactive", l.frame.inactive);
    l.frame.noSignalHint = keep("Viz.NoSignalHint", l.frame.noSignalHint);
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
