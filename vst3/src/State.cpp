#include "State.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>

#include <algorithm>

#include "Programs.h"
#include "kbve/ParameterValues.h"
#include "kbve/PresetFile.h"

namespace kbve::vst3 {

using namespace Steinberg;

namespace {

constexpr std::string_view kFormat = "kb-voice-engine.vst3-state";
constexpr int kVersion = 1;

/// Valeur d'un réglage rapide (multiple d'un demi), écrite en dixièmes entiers : « -1.5 », « 100.0 ». Sans printf,
/// dont le séparateur décimal suit les réglages de langue du processus.
std::string tenths(double value) {
    const long long t = std::llround(value * 10.0);
    const long long a = t < 0 ? -t : t;
    return std::string(t < 0 ? "-" : "") + std::to_string(a / 10) + "." + std::to_string(a % 10);
}

double quickValue(const kbve::QuickRange& r, std::string_view text) {
    const double v = kbve::parseQuickValue(r, text);
    return std::isfinite(v) ? kbve::quickFromNormalized(r, kbve::quickToNormalized(r, v)) : r.neutral;
}

}  // namespace

std::string writeState(const PluginState& state) {
    std::string out = std::string(kFormat) + " " + std::to_string(kVersion) + "\n";
    out += std::string("bypass ") + (state.bypass ? "1" : "0") + "\n";
    out += std::string(kbve::kQuickIntensity.id) + " " + tenths(state.quick.intensity) + "\n";
    out += std::string(kbve::kQuickPitch.id) + " " + tenths(state.quick.pitch) + "\n";
    out += std::string(kbve::kQuickVolume.id) + " " + tenths(state.quick.volume) + "\n";
    const auto& presets = kbve::presets::factoryPresets();
    if (state.program >= 0 && state.program < static_cast<int>(presets.size()))
        out += std::string("program ") + presets[static_cast<std::size_t>(state.program)].id + "\n";
    out += "\n";
    out += kbve::presetfile::write({kbve::NamedPreset{"KB Voice Engine", state.values}});
    return out;
}

bool readState(std::string_view text, PluginState& state) {
    PluginState read;
    bool header = true;
    bool first = true;
    while (header && !text.empty()) {
        const std::size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty()) {
            header = false;
            break;
        }
        const std::size_t space = line.find(' ');
        const std::string_view key = line.substr(0, space);
        const std::string_view value = space == std::string_view::npos ? std::string_view() : line.substr(space + 1);
        if (first) {  // « kb-voice-engine.vst3-state 1 »
            first = false;
            if (key != kFormat) return false;
            const int version = std::atoi(std::string(value).c_str());
            if (version < 1 || version > kVersion) return false;
            continue;
        }
        if (key == "bypass") read.bypass = value == "1";
        else if (key == kbve::kQuickIntensity.id) read.quick.intensity = quickValue(kbve::kQuickIntensity, value);
        else if (key == kbve::kQuickPitch.id) read.quick.pitch = quickValue(kbve::kQuickPitch, value);
        else if (key == kbve::kQuickVolume.id) read.quick.volume = quickValue(kbve::kQuickVolume, value);
        else if (key == "program") read.program = std::max(0, presetIndexOf(std::string(value).c_str()));  // disparu : le premier
    }
    if (first || header) return false;  // ni en-tête, ni document
    const kbve::presetfile::ReadResult r = kbve::presetfile::read(text, kbve::presets::klubbotOriginal());
    if (!r.ok() || r.presets.empty()) return false;
    read.values = r.presets.front().params;
    state = read;
    return true;
}

namespace {
constexpr std::string_view kControllerFormat = "kb-voice-engine.vst3-controller";
constexpr int kControllerVersion = 1;
}  // namespace

bool sameEdit(const EditSnapshot& a, const EditSnapshot& b) {
    return kbve::sameParameters(a.values, b.values) && a.quick.intensity == b.quick.intensity && a.quick.pitch == b.quick.pitch &&
           a.quick.volume == b.quick.volume && a.program == b.program && a.userPreset == b.userPreset &&
           (a.userPreset.empty() || kbve::sameParameters(a.userReference, b.userReference));
}

std::string writeControllerState(const ControllerState& state) {
    std::string out = std::string(kControllerFormat) + " " + std::to_string(kControllerVersion) + "\n";
    if (!state.userPreset.empty()) out += "\n" + kbve::presetfile::write({kbve::NamedPreset{state.userPreset, state.reference}});
    return out;
}

bool readControllerState(std::string_view text, ControllerState& state) {
    const std::size_t end = text.find('\n');
    std::string_view line = text.substr(0, end);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    const std::size_t space = line.find(' ');
    if (space == std::string_view::npos || line.substr(0, space) != kControllerFormat) return false;
    const int version = std::atoi(std::string(line.substr(space + 1)).c_str());
    if (version < 1 || version > kControllerVersion) return false;
    ControllerState read;
    const std::string_view rest = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
    if (rest.find_first_not_of(" \t\r\n") != std::string_view::npos) {
        const kbve::presetfile::ReadResult r = kbve::presetfile::read(rest, kbve::presets::klubbotOriginal());
        if (!r.ok() || r.presets.empty() || r.presets.front().name.empty()) return false;
        read.userPreset = r.presets.front().name;
        read.reference = r.presets.front().params;
    }
    state = read;
    return true;
}

bool readStream(IBStream* stream, std::string& text) {
    if (stream == nullptr) return false;
    text.clear();
    char buffer[4096];
    while (true) {
        int32 got = 0;
        if (stream->read(buffer, static_cast<int32>(sizeof buffer), &got) != kResultOk || got <= 0) break;
        text.append(buffer, static_cast<std::size_t>(got));
        if (text.size() > kbve::presetfile::kMaxBytes) return false;
    }
    return !text.empty();
}

bool writeStream(IBStream* stream, const std::string& text) {
    if (stream == nullptr) return false;
    int32 written = 0;
    return stream->write(const_cast<char*>(text.data()), static_cast<int32>(text.size()), &written) == kResultOk &&
           written == static_cast<int32>(text.size());
}

}  // namespace kbve::vst3
