#include "kbve/BandFilter.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace kbve {

namespace {
constexpr double kSmoothingSeconds = 0.02;
constexpr double kButterworthQ = 0.70710678118654752440;
constexpr double kButterworth4Q1 = 0.54119610014619698440;  // Butterworth d'ordre 4 : deux étages
constexpr double kButterworth4Q2 = 1.30656296487637652786;
}  // namespace

void BandFilter::setParams(const BandFilterParams& params) noexcept {
    params_ = params;
    const double q1 = params.steep ? kButterworth4Q1 : kButterworthQ;
    FilterParams f;
    f.type = Biquad::Type::HighPass;
    f.frequencyHz = params.lowHz;
    f.q = q1;
    highPass1_.setParams(f);
    f.q = kButterworth4Q2;
    highPass2_.setParams(f);
    f.type = Biquad::Type::LowPass;
    f.frequencyHz = params.highHz;
    f.q = q1;
    lowPass1_.setParams(f);
    f.q = kButterworth4Q2;
    lowPass2_.setParams(f);
    FilterParams p;
    p.type = Biquad::Type::Peak;
    p.frequencyHz = params.peakHz;
    p.q = params.peakQ;
    p.gainDb = params.peakDb;
    peak_.setParams(p);
    FilterParams shelf;
    shelf.type = Biquad::Type::HighShelf;
    shelf.frequencyHz = params.shelfHz;
    shelf.q = kButterworthQ;
    shelf.gainDb = params.shelfDb;
    shelf_.setParams(shelf);
    mix_.setTarget(std::clamp(params.mix, 0.0, 1.0));
    output_.setTarget(std::pow(10.0, params.outputDb / 20.0));
}

void BandFilter::prepare(const ProcessSpec& spec) {
    channels_ = std::max(1, spec.numChannels);
    maxBlock_ = std::max(1, spec.maxBlockSize);
    for (Filter* f : {&highPass1_, &highPass2_, &lowPass1_, &lowPass2_, &peak_, &shelf_}) f->prepare(spec);
    mix_.prepare(spec.sampleRate, kSmoothingSeconds);
    output_.prepare(spec.sampleRate, kSmoothingSeconds);
    dry_.assign(static_cast<std::size_t>(channels_ * maxBlock_), 0.0f);
    dryPointers_.assign(static_cast<std::size_t>(channels_), nullptr);
    for (int c = 0; c < channels_; ++c) dryPointers_[static_cast<std::size_t>(c)] = dry_.data() + static_cast<std::size_t>(c * maxBlock_);
    setParams(params_);
    reset();
}

void BandFilter::reset() noexcept {
    mix_.snap(mix_.target());
    restart();
}

void BandFilter::restart() noexcept {
    for (Filter* f : {&highPass1_, &highPass2_, &lowPass1_, &lowPass2_, &peak_, &shelf_}) f->reset();
    output_.snap(output_.target());
}

void BandFilter::process(float* const* channels, int numChannels, int numFrames) noexcept {
    const int nch = std::min(numChannels, channels_);
    for (int start = 0; start < numFrames; start += maxBlock_) {  // par sous-blocs : copie sèche bornée
        const int n = std::min(maxBlock_, numFrames - start);
        // La cible du dosage ne change pas pendant un appel : à zéro et posé au début du sous-bloc, il l'est jusqu'au
        // bout. Posé à zéro au milieu, la fin du sous-bloc est déjà la voix exacte (le calcul continue, sans effet).
        if (mix_.current() == 0.0) {
            if (mix_.target() == 0.0) continue;  // coupé : la voix telle quelle
            restart();
        }
        float* block[32];
        const int used = std::min(nch, 32);
        for (int c = 0; c < used; ++c) {
            block[c] = channels[c] + start;
            std::memcpy(dryPointers_[static_cast<std::size_t>(c)], block[c], static_cast<std::size_t>(n) * sizeof(float));
        }
        highPass1_.process(block, used, n);
        if (params_.steep) highPass2_.process(block, used, n);
        lowPass1_.process(block, used, n);
        if (params_.steep) lowPass2_.process(block, used, n);
        peak_.process(block, used, n);
        shelf_.process(block, used, n);
        for (int i = 0; i < n; ++i) {
            const auto mix = static_cast<float>(mix_.nextSettled());
            const auto output = static_cast<float>(output_.next());
            for (int c = 0; c < used; ++c) {
                const float dry = dryPointers_[static_cast<std::size_t>(c)][i];
                block[c][i] = (1.0f - mix) * dry + mix * (output * block[c][i]);  // exact aux deux extrêmes
            }
        }
    }
}

}  // namespace kbve
