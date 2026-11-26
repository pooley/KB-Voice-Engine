#include "klubbot/Chain.h"

#include <algorithm>

#include "klubbot/util/ScopedNoDenormals.h"

namespace klubbot {

namespace {
constexpr int kMaxChannels = 32;  // pointeurs de sous-bloc sur la pile : aucune allocation dans le fil audio
}

void Chain::prepare(const ProcessSpec& spec) {
    spec_ = spec;
    spec_.maxBlockSize = std::max(1, spec.maxBlockSize);
    spec_.numChannels = std::clamp(spec.numChannels, 1, kMaxChannels);
    for (Module* m : modules_) m->prepare(spec_);
}

void Chain::reset() noexcept {
    for (Module* m : modules_) m->reset();
}

void Chain::process(float* const* channels, int numChannels, int numFrames) noexcept {
    const ScopedNoDenormals noDenormals;
    const int nch = std::min(numChannels, spec_.numChannels);
    float* block[kMaxChannels];
    for (int start = 0; start < numFrames; start += spec_.maxBlockSize) {
        const int n = std::min(spec_.maxBlockSize, numFrames - start);
        for (int c = 0; c < nch; ++c) block[c] = channels[c] + start;
        for (Module* m : modules_) m->process(block, nch, n);
    }
}

int Chain::latencySamples() const noexcept {
    int total = 0;
    for (const Module* m : modules_) total += m->latencySamples();
    return total;
}

}  // namespace klubbot
