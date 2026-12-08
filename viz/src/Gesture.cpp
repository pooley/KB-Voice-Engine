#include "kbve/viz/Gesture.h"

#include <algorithm>
#include <cstring>

#include "kbve/Parameters.h"

namespace kbve::viz {

namespace {

/// Le réglage appartient au module (« band.low » pour « band »).
bool ofModule(const Parameter& p, const std::string& module) {
    return std::strncmp(p.id, module.c_str(), module.size()) == 0 && p.id[module.size()] == '.';
}

}  // namespace

void Gesture::setModule(const char* module) {
    if (module_ == module) return;
    module_ = module;
    focus_.clear();
    age_ = kExplainSeconds + kFadeSeconds;
}

void Gesture::observe(const EngineParams& current) {
    if (seen_ && !module_.empty()) {
        const Parameter* moved = nullptr;
        int count = 0;
        for (const Parameter& p : parameters())
            if (ofModule(p, module_) && p.get(current) != p.get(last_)) {
                moved = &p;
                ++count;
            }
        if (count == 1) {
            focus_ = moved->id;
            age_ = 0.0;
        } else if (count > 1) {
            focus_.clear();
            age_ = kExplainSeconds + kFadeSeconds;
        }
    }
    last_ = current;
    seen_ = true;
}

bool Gesture::advance(double seconds) {
    const bool fading = !focus_.empty() && age_ > kExplainSeconds && age_ < kExplainSeconds + kFadeSeconds;
    age_ = std::min(kExplainSeconds + kFadeSeconds, age_ + std::max(0.0, seconds));
    return fading;
}

const std::string& Gesture::focus() const noexcept {
    static const std::string none;
    return emphasis() > 0.0 ? focus_ : none;
}

double Gesture::emphasis() const noexcept {
    if (focus_.empty()) return 0.0;
    if (age_ <= kExplainSeconds) return 1.0;
    return std::max(0.0, 1.0 - (age_ - kExplainSeconds) / kFadeSeconds);
}

bool Gesture::differ(const EngineParams& a, const EngineParams& b, const char* module) {
    const std::string m = module;
    for (const Parameter& p : parameters())
        if (ofModule(p, m) && p.get(a) != p.get(b)) return true;
    if (m == "compressor") {  // la courbe de nivellement n'est pas un réglage de la table
        const CompressorParams &x = a.compressor, &y = b.compressor;
        if (x.points != y.points) return true;
        for (int k = 0; k < std::min(x.points, CompressorParams::kMaxPoints); ++k) {
            const auto u = static_cast<std::size_t>(k);
            if (x.levelDb[u] != y.levelDb[u] || x.gainDb[u] != y.gainDb[u]) return true;
        }
    }
    return false;
}

}  // namespace kbve::viz
