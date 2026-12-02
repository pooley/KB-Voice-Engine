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
    FilterParams f;
    f.type = Biquad::Type::HighPass;
    f.frequencyHz = params.lowHz;
    f.q = kButterworth4Q1;
    highPass1_.setParams(f);
    f.q = kButterworth4Q2;
    highPass2_.setParams(f);
    f.q = kButterworthQ;
    gentleHighPass_.setParams(f);
    f.type = Biquad::Type::LowPass;
    f.frequencyHz = params.highHz;
    f.q = kButterworth4Q1;
    lowPass1_.setParams(f);
    f.q = kButterworth4Q2;
    lowPass2_.setParams(f);
    f.q = kButterworthQ;
    gentleLowPass_.setParams(f);
    steep_.setTarget(params.steep ? 1.0 : 0.0);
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
    for (Filter* f : filters()) f->prepare(spec);
    for (SmoothedValue* s : {&mix_, &output_, &steep_}) s->prepare(spec.sampleRate, kSmoothingSeconds);
    dry_.assign(static_cast<std::size_t>(channels_ * maxBlock_), 0.0f);
    gentle_.assign(static_cast<std::size_t>(channels_ * maxBlock_), 0.0f);
    dryPointers_.assign(static_cast<std::size_t>(channels_), nullptr);
    gentlePointers_.assign(static_cast<std::size_t>(channels_), nullptr);
    for (int c = 0; c < channels_; ++c) {
        const auto k = static_cast<std::size_t>(c);
        dryPointers_[k] = dry_.data() + static_cast<std::size_t>(c * maxBlock_);
        gentlePointers_[k] = gentle_.data() + static_cast<std::size_t>(c * maxBlock_);
    }
    setParams(params_);
    reset();
}

void BandFilter::reset() noexcept {
    mix_.snap(mix_.target());
    restart();
}

void BandFilter::restart() noexcept {
    for (Filter* f : filters()) f->reset();
    output_.snap(output_.target());
    steep_.snap(steep_.target());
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
        const std::size_t bytes = static_cast<std::size_t>(n) * sizeof(float);
        for (int c = 0; c < used; ++c) {
            block[c] = channels[c] + start;
            std::memcpy(dryPointers_[static_cast<std::size_t>(c)], block[c], bytes);
            std::memcpy(gentlePointers_[static_cast<std::size_t>(c)], block[c], bytes);
        }
        // Les deux pentes, toujours calculées : celle de 24 dB sur le bloc, celle de 12 dB sur sa copie.
        highPass1_.process(block, used, n);
        highPass2_.process(block, used, n);
        lowPass1_.process(block, used, n);
        lowPass2_.process(block, used, n);
        gentleHighPass_.process(gentlePointers_.data(), used, n);
        gentleLowPass_.process(gentlePointers_.data(), used, n);
        if (steep_.restsAt(0.0)) {
            for (int c = 0; c < used; ++c) std::memcpy(block[c], gentlePointers_[static_cast<std::size_t>(c)], bytes);
        } else if (!steep_.restsAt(1.0)) {
            // Fondu d'une bascule, décidé échantillon par échantillon (exact aux deux bouts : sans dépendance au
            // découpage de l'hôte).
            for (int i = 0; i < n; ++i) {
                const double w = steep_.nextSettled();
                if (w == 1.0) continue;
                for (int c = 0; c < used; ++c) {
                    const float gentle = gentlePointers_[static_cast<std::size_t>(c)][i];
                    block[c][i] = w == 0.0 ? gentle : static_cast<float>((1.0 - w) * gentle + w * block[c][i]);
                }
            }
        }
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
