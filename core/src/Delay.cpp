#include "kbve/Delay.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace kbve {

namespace {
constexpr double kSmoothingSeconds = 0.02;
constexpr double kTimeSmoothingSeconds = 0.1;  // le temps glisse plus lentement : pas de saut de hauteur brutal
constexpr double kMaxFeedback = 0.95;
constexpr double kLowCutHz = 100.0;
constexpr double kTwoPi = 6.28318530717958647692;

/// Coefficient d'un filtre à un pôle de fréquence de coupure `hz`.
double onePole(double hz, double sampleRate) {
    return 1.0 - std::exp(-kTwoPi * hz / sampleRate);
}
}  // namespace

void Delay::setParams(const DelayParams& params) noexcept {
    params_ = params;
    time_.setTarget(std::clamp(params.timeMs, 20.0, kMaxTimeMs) * 0.001 * sampleRate_);
    feedback_.setTarget(std::clamp(params.feedback, 0.0, kMaxFeedback));
    mix_.setTarget(std::clamp(params.mix, 0.0, 1.0));
    pingPong_.setTarget(params.pingPong ? 1.0 : 0.0);
    tone_.setTarget(onePole(std::clamp(params.toneHz, 500.0, std::min(20000.0, 0.45 * sampleRate_)), sampleRate_));
}

void Delay::prepare(const ProcessSpec& spec) {
    sampleRate_ = spec.sampleRate;
    for (SmoothedValue* s : {&feedback_, &mix_, &tone_, &pingPong_}) s->prepare(sampleRate_, kSmoothingSeconds);
    time_.prepare(sampleRate_, kTimeSmoothingSeconds);
    highCoeff_ = static_cast<float>(onePole(kLowCutHz, sampleRate_));
    const auto channels = static_cast<std::size_t>(std::max(1, spec.numChannels));
    lines_.assign(channels, FractionalDelay());
    for (FractionalDelay& line : lines_) line.prepare(static_cast<int>(std::ceil(kMaxTimeMs * 0.001 * sampleRate_)) + 4);
    loops_.assign(channels, Loop());
    setParams(params_);  // le temps dépend de la fréquence d'échantillonnage
    reset();
}

void Delay::reset() noexcept {
    mix_.snap(mix_.target());
    restart();
}

void Delay::restart() noexcept {
    for (SmoothedValue* s : {&time_, &feedback_, &tone_, &pingPong_}) s->snap(s->target());
    for (FractionalDelay& line : lines_) line.reset();
    std::fill(loops_.begin(), loops_.end(), Loop());
}

float Delay::filter(Loop& loop, float x) const noexcept {
    loop.low += static_cast<float>(tone_.current()) * (x - loop.low);
    loop.high += highCoeff_ * (loop.low - loop.high);
    return loop.low - loop.high;  // passe-bas, moins son grave
}

void Delay::process(float* const* channels, int numChannels, int numFrames) noexcept {
    const int nch = std::min(numChannels, static_cast<int>(lines_.size()));
    for (int i = 0; i < numFrames; ++i) {
        if (mix_.current() == 0.0) {
            if (mix_.target() == 0.0) continue;  // coupé : la voix telle quelle, sans répétitions en attente
            restart();
        }
        const double delay = time_.next();
        const auto feedback = static_cast<float>(feedback_.next());
        const auto mix = static_cast<float>(mix_.nextSettled());
        tone_.next();
        const double pingPong = pingPong_.nextSettled();  // 1 : ping-pong ; entre 0 et 1 : fondu d'une bascule
        int first = 0;  // premier canal en écho simple
        if (pingPong != 0.0 && nch >= 2) {
            // Gauche reçoit la voix et les répétitions de droite ; droite, les répétitions de gauche. Pendant une
            // bascule, ce qui entre dans les deux lignes passe en fondu d'un trajet à l'autre : les répétitions
            // déjà en route continuent, sans clic.
            const float left = lines_[0].read(delay), right = lines_[1].read(delay);
            const float voice = 0.5f * (channels[0][i] + channels[1][i]);
            float toLeft = voice + feedback * right, toRight = feedback * left;
            if (pingPong != 1.0) {
                const auto p = static_cast<float>(pingPong);
                toLeft = p * toLeft + (1.0f - p) * (channels[0][i] + feedback * left);
                toRight = p * toRight + (1.0f - p) * (channels[1][i] + feedback * right);
            }
            lines_[0].write(filter(loops_[0], toLeft));
            lines_[1].write(filter(loops_[1], toRight));
            if (mix != 0.0f) {
                channels[0][i] += mix * left;
                channels[1][i] += mix * right;
            }
            first = 2;  // canaux suivants : écho simple
        }
        for (int c = first; c < nch; ++c) {
            const auto k = static_cast<std::size_t>(c);
            const float echo = lines_[k].read(delay);
            lines_[k].write(filter(loops_[k], channels[c][i] + feedback * echo));
            if (mix != 0.0f) channels[c][i] += mix * echo;  // niveau nul : la voix telle quelle, au bit près (-0 compris)
        }
    }
}

}  // namespace kbve
