#include "kbve/Reverb.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>

namespace kbve {

namespace {
constexpr double kSmoothingSeconds = 0.02;
constexpr double kSlowSmoothingSeconds = 0.2;  // taille et pré-délai : les murs se déplacent, sans clic
constexpr double kTwoPi = 6.28318530717958647692;
constexpr double kLowCutHz = 120.0;
constexpr int kUpdateEvery = 32;  // longueurs et gains des lignes recalculés tous les 32 échantillons
// Longueurs des lignes (ms) pour la taille moyenne : premières entre elles, pour des échos qui ne coïncident pas.
constexpr double kLineMs[Reverb::kLines] = {29.7, 37.1, 41.1, 43.7, 53.1, 59.3, 67.9, 73.1};
constexpr double kDiffuserMs[4] = {4.77, 3.59, 12.73, 9.31};
constexpr float kDiffusion = 0.7f;
constexpr double kMinScale = 0.3, kMaxScale = 1.5;  // taille 0 : petite salle ; taille 1 : grand hall
constexpr float kOutputGain = 0.35f;                // réverbération au niveau 1 : à peu près aussi forte que la voix

double onePole(double hz, double sampleRate) {
    return 1.0 - std::exp(-kTwoPi * hz / sampleRate);
}
}  // namespace

float Reverb::Allpass::process(float x, float g) noexcept {
    const float delayed = buffer[position];
    const float v = x + g * delayed;
    buffer[position] = v;
    position = position + 1 == buffer.size() ? 0 : position + 1;
    return delayed - g * v;
}

void Reverb::setParams(const ReverbParams& params) noexcept {
    params_ = params;
    size_.setTarget(std::clamp(params.size, 0.0, 1.0));
    decay_.setTarget(std::clamp(params.decaySeconds, 0.2, 10.0));
    tone_.setTarget(onePole(std::clamp(params.toneHz, 1000.0, std::min(20000.0, 0.45 * sampleRate_)), sampleRate_));
    preDelay_.setTarget(std::clamp(params.preDelayMs, 0.0, kMaxPreDelayMs) * 0.001 * sampleRate_);
    mix_.setTarget(std::clamp(params.mix, 0.0, 1.0));
}

void Reverb::prepare(const ProcessSpec& spec) {
    sampleRate_ = spec.sampleRate;
    for (SmoothedValue* s : {&decay_, &tone_, &mix_}) s->prepare(sampleRate_, kSmoothingSeconds);
    for (SmoothedValue* s : {&size_, &preDelay_}) s->prepare(sampleRate_, kSlowSmoothingSeconds);
    highCoeff_ = static_cast<float>(onePole(kLowCutHz, sampleRate_));
    preDelayLine_.prepare(static_cast<int>(std::ceil(kMaxPreDelayMs * 0.001 * sampleRate_)) + 4);
    for (int k = 0; k < 4; ++k) diffusers_[static_cast<std::size_t>(k)].buffer.assign(
        static_cast<std::size_t>(std::max(1.0, std::round(kDiffuserMs[k] * 0.001 * sampleRate_))), 0.0f);
    for (int k = 0; k < kLines; ++k)
        lines_[static_cast<std::size_t>(k)].prepare(static_cast<int>(std::ceil(kLineMs[k] * kMaxScale * 0.001 * sampleRate_)) + 4);
    setParams(params_);  // pré-délai et filtres dépendent de la fréquence d'échantillonnage
    reset();
}

void Reverb::reset() noexcept {
    mix_.snap(mix_.target());
    restart();
}

void Reverb::restart() noexcept {
    for (SmoothedValue* s : {&size_, &decay_, &tone_, &preDelay_}) s->snap(s->target());
    preDelayLine_.reset();
    for (Allpass& a : diffusers_) {
        std::fill(a.buffer.begin(), a.buffer.end(), 0.0f);
        a.position = 0;
    }
    for (FractionalDelay& line : lines_) line.reset();
    damp_.fill(0.0f);
    inputHigh_ = 0.0f;
    countdown_ = 0;
    linesSize_ = linesDecay_ = std::numeric_limits<double>::quiet_NaN();  // à recalculer (fréquence peut-être changée)
    updateLines();
}

void Reverb::updateLines() noexcept {
    if (size_.current() == linesSize_ && decay_.current() == linesDecay_) return;  // taille et durée posées
    linesSize_ = size_.current();
    linesDecay_ = decay_.current();
    const double scale = kMinScale + (kMaxScale - kMinScale) * size_.current();
    const double decay = decay_.current() * sampleRate_;  // durée d'extinction de 60 dB, en échantillons
    for (int k = 0; k < kLines; ++k) {
        const auto i = static_cast<std::size_t>(k);
        length_[i] = std::max(4.0, kLineMs[k] * scale * 0.001 * sampleRate_);
        gain_[i] = static_cast<float>(std::pow(10.0, -3.0 * length_[i] / decay));  // -60 dB après `decay`
    }
}

void Reverb::process(float* const* channels, int numChannels, int numFrames) noexcept {
    if (numChannels <= 0) return;
    const int front = std::min(numChannels, 2);  // envoi depuis la paire avant (5.1 : une source stéréo n'occupe qu'elle)
    const float norm = 1.0f / static_cast<float>(front);
    for (int i = 0; i < numFrames; ++i) {
        if (mix_.current() == 0.0) {
            if (mix_.target() == 0.0) continue;  // coupé : la voix telle quelle, la pièce reste vide
            restart();
        }
        size_.next();
        decay_.next();
        const auto tone = static_cast<float>(tone_.next());
        const double preDelay = preDelay_.next();
        const auto mix = static_cast<float>(mix_.nextSettled());
        if (--countdown_ <= 0) {
            updateLines();
            countdown_ = kUpdateEvery;
        }

        // Entrée : canaux mélangés, sans grave, pré-délai, diffusion.
        float x = 0.0f;
        for (int c = 0; c < front; ++c) x += channels[c][i];
        x *= norm;
        inputHigh_ += highCoeff_ * (x - inputHigh_);
        x -= inputHigh_;
        const float delayed = preDelay >= 2.0 ? preDelayLine_.read(preDelay) : x;
        preDelayLine_.write(x);
        float diffused = delayed;
        for (Allpass& a : diffusers_) diffused = a.process(diffused, kDiffusion);

        // Réseau : lecture, extinction et passe-bas par ligne, matrice de Householder, réécriture.
        std::array<float, kLines> y{};
        float sum = 0.0f;
        for (int k = 0; k < kLines; ++k) {
            const auto j = static_cast<std::size_t>(k);
            damp_[j] += tone * (lines_[j].read(length_[j]) - damp_[j]);
            y[j] = gain_[j] * damp_[j];
            sum += y[j];
        }
        const float reflect = (2.0f / static_cast<float>(kLines)) * sum;
        for (int k = 0; k < kLines; ++k) {
            const auto j = static_cast<std::size_t>(k);
            lines_[j].write(y[j] - reflect + ((k & 1) ? -diffused : diffused));
        }
        if (mix == 0.0f) continue;  // niveau nul : la voix telle quelle, au bit près

        // Sortie stéréo : deux combinaisons décorrélées des lignes.
        const float left = kOutputGain * (y[0] - y[2] + y[4] - y[6] + 0.5f * (y[1] + y[7]));
        const float right = kOutputGain * (y[1] - y[3] + y[5] - y[7] + 0.5f * (y[2] + y[6]));
        if (numChannels == 1) {
            channels[0][i] += mix * 0.5f * (left + right);
            continue;
        }
        channels[0][i] += mix * left;
        channels[1][i] += mix * right;
        for (int c = 2; c < numChannels; ++c) channels[c][i] += mix * 0.5f * (left + right);
    }
}

}  // namespace kbve
