#include "kbve/Pitch.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace kbve {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kUnvoicedSeconds = 0.012;  // grains des sons non voisés : 12 ms (plus courts, ils étalent le spectre)
constexpr double kMarkFilterHz = 500.0;     // crêtes de période cherchées sur la voix filtrée sous 500 Hz (4e ordre)
constexpr double kMixSmoothingSeconds = 0.02;
constexpr double kButterworthQ = 0.70710678118654752440;
}  // namespace

void Pitch::setParams(const PitchParams& params) noexcept {
    params_ = params;
    params_.shiftSemitones = std::clamp(params.shiftSemitones, -24.0, 24.0);
    params_.formantShiftSemitones = std::clamp(params.formantShiftSemitones, -24.0, 24.0);
    params_.formantFollow = std::clamp(params.formantFollow, 0.0, 1.0);
    params_.mix = std::clamp(params.mix, 0.0, 1.0);
    corrector_.setParams(params_.correction);
    mix_.setTarget(params_.mix);
    output_.setTarget(std::pow(10.0, params_.outputDb / 20.0));
}

void Pitch::prepare(const ProcessSpec& spec) {
    sampleRate_ = spec.sampleRate;
    channels_ = std::max(1, spec.numChannels);
    maxPeriod_ = sampleRate_ / kMinHz;
    latency_ = static_cast<int>(std::ceil(2.0 * maxPeriod_)) + 3;
    unvoicedPeriod_ = kUnvoicedSeconds * sampleRate_;

    std::size_t size = 1;
    while (size < static_cast<std::size_t>(latency_ + 4.0 * maxPeriod_ + 64.0)) size <<= 1;
    size_ = size;
    mask_ = size - 1;
    input_.assign(static_cast<std::size_t>(channels_) * size_, 0.0f);
    wet_.assign(static_cast<std::size_t>(channels_) * size_, 0.0f);
    weight_.assign(size_, 0.0f);
    markSignal_.assign(size_, 0.0f);
    const auto grainCapacity = static_cast<std::size_t>(2 * latency_ + 4);
    grain_.assign(static_cast<std::size_t>(channels_) * grainCapacity, 0.0f);
    grainWindow_.assign(grainCapacity, 0.0f);
    track_.assign(kTrackSize, TrackPoint{});
    marks_.assign(kMarkSize, Mark{});

    detector_.prepare(sampleRate_, kMinHz, kMaxHz, kHop);
    corrector_.prepare(sampleRate_ / kHop);
    markFilter1_.design(Biquad::Type::LowPass, sampleRate_, kMarkFilterHz, kButterworthQ);
    markFilter2_.design(Biquad::Type::LowPass, sampleRate_, kMarkFilterHz, kButterworthQ);
    mix_.prepare(sampleRate_, kMixSmoothingSeconds);
    output_.prepare(sampleRate_, kMixSmoothingSeconds);
    setParams(params_);
    reset();
}

void Pitch::reset() noexcept {
    std::fill(input_.begin(), input_.end(), 0.0f);
    std::fill(wet_.begin(), wet_.end(), 0.0f);
    std::fill(weight_.begin(), weight_.end(), 0.0f);
    std::fill(markSignal_.begin(), markSignal_.end(), 0.0f);
    detector_.reset();
    corrector_.reset();
    markFilter1_.reset();
    markFilter2_.reset();
    mix_.snap(mix_.target());
    output_.snap(output_.target());
    trackCount_ = markCount_ = grainMark_ = 0;
    time_ = 0;
    nextPrediction_ = 0.0;
    nextGrain_ = 0.0;
    lastGrainVoiced_ = false;
    unvoicedEnd_ = -1;
    busHz_ = 0.0f;
}

void Pitch::restartSynthesis(long long outputTime) noexcept {
    // Grains et sommes effacés ; marques reposées depuis une période avant l'instant de sortie (l'entrée, la voix
    // filtrée et les estimations de hauteur couvrent toute la latence) ; premier grain centré sur l'instant de sortie.
    std::fill(wet_.begin(), wet_.end(), 0.0f);
    std::fill(weight_.begin(), weight_.end(), 0.0f);
    const double from = std::max(0.0, static_cast<double>(outputTime));
    markCount_ = grainMark_ = 0;
    nextPrediction_ = std::max(0.0, from - maxPeriod_);
    nextGrain_ = from;
    lastGrainVoiced_ = false;
    unvoicedEnd_ = static_cast<long long>(from) - 1;
}

Pitch::Pitchpoint Pitch::pitchAt(double time) const noexcept {
    Pitchpoint out;
    if (trackCount_ == 0) return out;
    const std::size_t n = std::min(trackCount_, kTrackSize);
    const TrackPoint* before = nullptr;
    const TrackPoint* after = nullptr;
    for (std::size_t k = 0; k < n; ++k) {  // du plus récent au plus ancien
        const TrackPoint& p = track_[(trackCount_ - 1 - k) % kTrackSize];
        if (static_cast<double>(p.time) <= time) {
            before = &p;
            break;
        }
        after = &p;
    }
    if (before == nullptr) before = after;  // plus tôt que la plus ancienne estimation
    if (after == nullptr || after == before) {
        out.voiced = before->voiced;
        out.period = before->period;
        out.offset = before->offset;
        return out;
    }
    if (!after->voiced || !before->voiced) {
        const TrackPoint& p =
            (after->voiced && !before->voiced && static_cast<double>(after->time) - time < 0.5 * kHop) ? *after : *before;
        out.voiced = p.voiced;
        out.period = p.period;
        out.offset = p.offset;
        return out;
    }
    const double t = (time - static_cast<double>(before->time)) / static_cast<double>(after->time - before->time);
    out.voiced = true;
    out.period = before->period + t * (after->period - before->period);
    out.offset = before->offset + t * (after->offset - before->offset);
    return out;
}

void Pitch::marksAround(double time, const Mark*& before, const Mark*& after) noexcept {
    before = after = nullptr;
    if (markCount_ == 0) return;
    const std::size_t oldest = markCount_ > kMarkSize ? markCount_ - kMarkSize : 0;
    grainMark_ = std::max(grainMark_, oldest);
    while (grainMark_ + 1 < markCount_ && marks_[(grainMark_ + 1) % kMarkSize].time <= time) ++grainMark_;
    const Mark* m = &marks_[grainMark_ % kMarkSize];
    if (m->time <= time) {
        before = m;
        if (grainMark_ + 1 < markCount_) after = &marks_[(grainMark_ + 1) % kMarkSize];
    } else {
        after = m;
    }
}

float Pitch::readInput(int channel, double position) const noexcept {
    const double floorPosition = std::floor(position);
    const auto k = static_cast<long long>(floorPosition);
    const auto t = static_cast<float>(position - floorPosition);
    const float* base = input_.data() + static_cast<std::size_t>(channel) * size_;
    auto at = [&](long long n) { return n < 0 ? 0.0f : base[static_cast<std::size_t>(n) & mask_]; };
    const float ym1 = at(k - 1), y0 = at(k), y1 = at(k + 1), y2 = at(k + 2);
    return y0 + 0.5f * t * (y1 - ym1 + t * (2.0f * ym1 - 5.0f * y0 + 4.0f * y1 - y2 + t * (3.0f * (y0 - y1) + y2 - ym1)));
}

void Pitch::placeMarks() noexcept {
    const double newest = static_cast<double>(time_ - 1);
    // Pas de marque au-delà de la dernière estimation de hauteur : chaque marque a la période de son instant.
    const double horizon = trackCount_ == 0
        ? newest
        : static_cast<double>(track_[(trackCount_ - 1) % kTrackSize].time) + kHop;
    auto signalAt = [&](long long k) { return k < 0 ? 0.0f : markSignal_[static_cast<std::size_t>(k) & mask_]; };
    for (int guard = 0; guard < 64; ++guard) {
        const double p = nextPrediction_;
        const Pitchpoint pp = pitchAt(p);
        // Hors de la voix, marques au pas des estimations : la première marque voisée tombe au plus près de
        // la reprise (un pas de grain non voisé, 12 ms, la retarderait d'autant).
        const double period = pp.voiced ? pp.period : static_cast<double>(kHop);
        const double radius = pp.voiced ? 0.25 * period : 0.0;
        const long long halfSpan = pp.voiced ? static_cast<long long>(std::lround(0.5 * period)) : 0;
        if (p + radius + static_cast<double>(halfSpan) + 2.0 > newest || p > horizon) break;
        double m = p;
        if (pp.voiced) {
            const long long k0 = std::max(0LL, static_cast<long long>(std::ceil(p - radius)));
            const long long k1 = static_cast<long long>(std::floor(p + radius));
            const Mark* last = markCount_ > 0 ? &marks_[(markCount_ - 1) % kMarkSize] : nullptr;
            const bool follows = last != nullptr && last->voiced && std::fabs(last->period - period) < 0.2 * period;
            if (follows) {
                // Là où la voix ressemble le plus à celle de la marque précédente (corrélation normalisée) :
                // grains successifs en phase, sans annulation ni rugosité. Recherche grossière puis fine.
                const auto ref = static_cast<long long>(std::lround(last->time));
                double refEnergy = 0.0;
                for (long long j = -halfSpan; j <= halfSpan; ++j) refEnergy += double(signalAt(ref + j)) * signalAt(ref + j);
                auto score = [&](long long k) {
                    double c = 0.0, e = 0.0;
                    for (long long j = -halfSpan; j <= halfSpan; ++j) {
                        const double v = signalAt(k + j);
                        c += v * signalAt(ref + j);
                        e += v * v;
                    }
                    return e > 0.0 && refEnergy > 0.0 ? c / std::sqrt(e * refEnergy) : -1.0;
                };
                long long best = k0;
                double bestScore = -2.0;
                for (long long k = k0; k <= k1; k += 2) {
                    const double sc = score(k);
                    if (sc > bestScore) {
                        bestScore = sc;
                        best = k;
                    }
                }
                for (long long k = std::max(k0, best - 1); k <= std::min(k1, best + 1); ++k) {
                    const double sc = score(k);
                    if (sc > bestScore) {
                        bestScore = sc;
                        best = k;
                    }
                }
                // Position fractionnaire : sommet de la parabole passant par les trois meilleurs scores. La
                // référence comparée est la marque précédente arrondie : on lui rend sa partie fractionnaire,
                // sinon chaque écart mesuré perd l'arrondi et les marques dérivent (période fausse).
                const double sl = score(best - 1), sr = score(best + 1);
                const double den = sl - 2.0 * bestScore + sr;
                const double frac = den < 0.0 ? std::clamp(0.5 * (sl - sr) / den, -0.5, 0.5) : 0.0;
                m = static_cast<double>(best) + frac + (last->time - static_cast<double>(ref));
                // Période de la marque : l'écart réellement mesuré avec la précédente, plus juste que
                // l'estimation, sauf écart suspect (erreur d'octave).
                const double spacing = m - last->time;
                if (std::fabs(spacing - period) < 0.15 * period) {
                    marks_[markCount_ % kMarkSize] = Mark{m, spacing, true};
                    ++markCount_;
                    nextPrediction_ = m + spacing;
                    continue;
                }
            } else {
                // Début de son voisé : crête de la voix filtrée sur une période entière (depuis une demi-période
                // avant l'instant prévu, après la marque précédente), et non sur une fenêtre étroite autour de
                // l'instant prévu. La marque tombe ainsi toujours au même endroit du cycle, quel que soit l'instant
                // où la voix commence ; les suivantes la suivent en phase. Sinon, quand les formants descendent (un
                // grain lit moins de deux périodes de la voix), le niveau dépendait de cet instant : jusqu'à 5 dB
                // d'une phrase à l'autre pour des formants descendus de 5 demi-tons.
                const double from = last != nullptr ? std::max(p - 0.5 * period, last->time + 1.0) : p - 0.5 * period;
                const long long a = std::max(0LL, static_cast<long long>(std::ceil(from)));
                const long long b = std::min(a + static_cast<long long>(std::floor(period)) - 1,
                                             static_cast<long long>(std::floor(newest - 2.0)));
                float best = -std::numeric_limits<float>::infinity();
                for (long long k = a; k <= b; ++k) {
                    const float v = signalAt(k);
                    if (v > best) {
                        best = v;
                        m = static_cast<double>(k);
                    }
                }
            }
        }
        if (markCount_ > 0) {  // marques toujours croissantes ; une demi-période d'écart au moins entre marques voisées
            const Mark& last = marks_[(markCount_ - 1) % kMarkSize];
            m = std::max(m, last.time + (last.voiced && pp.voiced ? 0.5 * period : 1.0));
        }
        marks_[markCount_ % kMarkSize] = Mark{m, period, pp.voiced};
        ++markCount_;
        nextPrediction_ = m + period;
    }
}

void Pitch::synthesize(double outputTime) noexcept {
    const double newest = static_cast<double>(time_ - 1);
    for (int guard = 0; guard < 16; ++guard) {
        // Reprise de la voix après des grains non voisés : le prochain grain est avancé sur la première marque
        // voisée qu'il est encore temps de servir d'une fenêtre entière. Sinon le grain non voisé prévu, long,
        // porterait le début de la voyelle à sa hauteur d'origine (petit « clic » de hauteur à chaque reprise).
        if (!lastGrainVoiced_) {
            const std::size_t oldest = markCount_ > kMarkSize ? markCount_ - kMarkSize : 0;
            for (std::size_t k = markCount_; k > oldest; --k) {
                const Mark& m = marks_[(k - 1) % kMarkSize];
                if (m.time <= outputTime + 1.0) break;  // plus anciennes : passées
                if (m.voiced && m.time - m.period > outputTime + 1.0 && m.time < nextGrain_) nextGrain_ = m.time;
            }
        }
        const double s = nextGrain_;
        // Sources du grain : les deux marques voisées qui encadrent son instant, mêlées selon sa position
        // entre elles ; une seule si l'autre manque ; sinon un grain non voisé pris à l'instant même.
        const Mark* before = nullptr;
        const Mark* after = nullptr;
        marksAround(s, before, after);
        // Marque suivante pas encore posée derrière une marque voisée : la voix continue sans doute. Le grain
        // reste voisé (il attend sa marque suivante jusqu'à son échéance) ; le juger non voisé faute de
        // marque le figerait trop tôt en grain long, et les suivants avec lui (voix non transposée).
        const bool pending = after == nullptr && before != nullptr && before->voiced;
        const bool voicedBefore = before != nullptr && before->voiced && (pending || s - before->time <= before->period);
        const bool voicedAfter = after != nullptr && after->voiced && after->time - s <= after->period;
        const bool voiced = voicedBefore || voicedAfter;
        const Mark* main = voicedBefore ? before : after;
        // Pas encore l'heure de ce grain, même à sa plus grande demi-longueur (une période voisée, ou le grain non
        // voisé) : on s'arrête avant de calculer sa hauteur. Le cas de presque chaque échantillon.
        const double longestHalf = voiced ? std::max(voicedBefore ? before->period : 0.0, voicedAfter ? after->period : 0.0)
                                          : unvoicedPeriod_;
        if (s - longestHalf > outputTime + 1.0) break;
        const Pitchpoint pp = pitchAt(s);
        const double offset = params_.correctionEnabled ? pp.offset : 0.0;
        const double semitones = params_.shiftSemitones + offset;
        const double pitchRatio = std::exp2(semitones / 12.0);
        const double formantRatio =
            std::exp2((params_.formantFollow * semitones + params_.formantShiftSemitones) / 12.0);

        double half, hop, sourceA, sourceB = 0.0, blend = 0.0;
        if (voiced) {
            double period = main->period;
            sourceA = main->time;
            if (voicedBefore && voicedAfter) {
                blend = std::clamp((s - before->time) / (after->time - before->time), 0.0, 1.0);
                period = before->period + blend * (after->period - before->period);
                sourceA = before->time;
                sourceB = after->time;
            }
            // Grain de deux périodes de la voix (moins si les formants montent). Quand la voix descend, les
            // grains s'écartent plus que leur demi-longueur : on accepte ce creux entre deux grains, qui ne
            // module qu'au rythme de la nouvelle période (comme une voix plus grave), plutôt que d'allonger
            // les grains sur plusieurs périodes : chacun porterait alors la hauteur d'origine, qui resterait
            // audible sous la nouvelle (mesuré : voix ramenée d'une octave et demie restée à sa hauteur).
            hop = period / pitchRatio;
            half = period / std::max(formantRatio, 1.0);
        } else {
            half = unvoicedPeriod_ / std::max(formantRatio, 1.0);
            hop = half;
            sourceA = s;
        }
        // L'entrée lue doit être arrivée : jusqu'à la source la plus tardive + half × formantRatio.
        const double latest = std::max(sourceA, blend > 0.0 ? sourceB : sourceA);
        half = std::min(half, (latency_ - 3.0 - std::max(0.0, latest - s)) / (1.0 + formantRatio));
        if (!voiced) {
            // Grain non voisé décidé tard (il attendait une marque voisée qui n'est pas venue) : raccourci,
            // symétrique, plutôt qu'amputé de son début (clic) ; le suivant reprend sa taille.
            half = std::min(half, std::max(1.0, s - outputTime));
            hop = half;
        }
        if (s - half > outputTime + 1.0) break;  // pas encore l'heure de ce grain
        // Seconde source indisponible à temps (voix très grave) : grain d'une seule marque, la plus proche.
        if (blend > 0.0 && sourceB + half * formantRatio > newest - 2.0) {
            if (blend > 0.5) sourceA = sourceB;
            blend = 0.0;
        }

        // Grain : fenêtre de Hann, entrée lue au rythme des formants, puis moyenne pondérée retirée
        // (sinon la suite des grains fabrique du grave qui n'existe pas dans la voix).
        const auto t0 = std::max(static_cast<long long>(std::ceil(s - half)), std::max(0LL, static_cast<long long>(outputTime)));
        const auto t1 = static_cast<long long>(std::floor(s + half));
        if (voiced && !lastGrainVoiced_) {
            // Premier grain voisé : la fin des grains non voisés s'efface sous sa montée (fondu complémentaire)
            // et s'arrête à son centre ; la voyelle repart transposée.
            for (long long t = t0; t <= unvoicedEnd_; ++t) {
                const double x = static_cast<double>(t) - s;
                const auto keep = static_cast<float>(x >= 0.0 ? 0.0 : 0.5 * (1.0 - std::cos(kPi * x / half)));
                const std::size_t o = static_cast<std::size_t>(t) & mask_;
                weight_[o] *= keep;
                for (int c = 0; c < channels_; ++c) wet_[static_cast<std::size_t>(c) * size_ + o] *= keep;
            }
        }
        const std::size_t capacity = grainWindow_.size();
        const auto count = static_cast<std::size_t>(std::max(0LL, std::min(t1 - t0 + 1, static_cast<long long>(capacity))));
        double windowSum = 0.0;
        for (std::size_t j = 0; j < count; ++j) {
            const double x = static_cast<double>(t0 + static_cast<long long>(j)) - s;
            const auto w = static_cast<float>(0.5 * (1.0 + std::cos(kPi * x / half)));
            grainWindow_[j] = w;
            windowSum += w;
            const double positionA = std::min(sourceA + x * formantRatio, newest - 2.0);
            if (blend > 0.0) {
                const double positionB = std::min(sourceB + x * formantRatio, newest - 2.0);
                const auto b = static_cast<float>(blend);
                for (int c = 0; c < channels_; ++c)
                    grain_[static_cast<std::size_t>(c) * capacity + j] =
                        (1.0f - b) * readInput(c, positionA) + b * readInput(c, positionB);
            } else {
                for (int c = 0; c < channels_; ++c) grain_[static_cast<std::size_t>(c) * capacity + j] = readInput(c, positionA);
            }
        }
        for (int c = 0; c < channels_; ++c) {
            float* g = grain_.data() + static_cast<std::size_t>(c) * capacity;
            double weighted = 0.0;
            for (std::size_t j = 0; j < count; ++j) weighted += double(grainWindow_[j]) * g[j];
            const auto mean = static_cast<float>(windowSum > 0.0 ? weighted / windowSum : 0.0);
            float* acc = wet_.data() + static_cast<std::size_t>(c) * size_;
            for (std::size_t j = 0; j < count; ++j)
                acc[static_cast<std::size_t>(t0 + static_cast<long long>(j)) & mask_] += grainWindow_[j] * (g[j] - mean);
        }
        for (std::size_t j = 0; j < count; ++j) weight_[static_cast<std::size_t>(t0 + static_cast<long long>(j)) & mask_] += grainWindow_[j];
        lastGrainVoiced_ = voiced;
        if (!voiced) unvoicedEnd_ = std::max(unvoicedEnd_, t1);
        nextGrain_ = s + hop;
    }
}

void Pitch::process(float* const* channels, int numChannels, int numFrames) noexcept {
    const int nch = std::min(numChannels, channels_);
    for (int i = 0; i < numFrames; ++i) {
        const long long t = time_;
        const std::size_t slot = static_cast<std::size_t>(t) & mask_;
        // Analyse sur la paire avant : au-delà de deux canaux (5.1, 7.1), une source stéréo n'occupe qu'elle, et un
        // micro mono y est recopié comme partout ailleurs. En mono et en stéréo, tous les canaux.
        float mono = 0.0f;
        const int front = std::min(nch, 2);
        for (int c = 0; c < nch; ++c) {
            input_[static_cast<std::size_t>(c) * size_ + slot] = channels[c][i];
            if (c < front) mono += channels[c][i];
        }
        mono /= static_cast<float>(std::max(1, front));
        markSignal_[slot] = markFilter2_.process(markFilter1_.process(mono));

        PitchDetector::Estimate estimate;
        if (detector_.push(mono, t, estimate)) {
            const double midi = estimate.voiced
                ? 69.0 + 12.0 * std::log2(sampleRate_ / estimate.periodSamples / params_.correction.referenceHz)
                : 0.0;
            const double offset = corrector_.update(estimate.voiced, midi);
            track_[trackCount_ % kTrackSize] = TrackPoint{estimate.centerTime, estimate.periodSamples, estimate.voiced, offset};
            ++trackCount_;
            if (telemetry_ != nullptr)
                telemetry_->push(PitchFrame{estimate.centerTime, estimate.voiced, midi, offset});
        }

        time_ = t + 1;
        const long long out = t - latency_;
        // Coupé (dosage à zéro, lissage terminé) : ni marques ni grains, la voix sort retardée de la latence. Rallumé,
        // la synthèse repart de l'instant de sortie, sur l'analyse qui n'a jamais cessé.
        bool synthesizing = true;
        if (mix_.current() == 0.0) {
            if (mix_.target() == 0.0) synthesizing = false;
            else restartSynthesis(out);
        }
        if (synthesizing) {
            placeMarks();
            synthesize(static_cast<double>(out));
        }

        const auto mix = static_cast<float>(mix_.nextSettled());
        const auto gain = static_cast<float>(output_.next());
        if (pitchBus_ != nullptr) {
            if ((t & 15) == 0) {  // fondamentale de la voix traitée à l'instant de sortie
                const Pitchpoint pp = pitchAt(static_cast<double>(out));
                if (out >= 0 && pp.voiced && pp.period > 0.0) {
                    const double offset = params_.correctionEnabled ? pp.offset : 0.0;
                    const double ratio = mix > 0.5f ? std::exp2((params_.shiftSemitones + offset) / 12.0) : 1.0;
                    busHz_ = static_cast<float>(sampleRate_ / pp.period * ratio);
                } else {
                    busHz_ = 0.0f;
                }
            }
            pitchBus_[i] = busHz_;
        }
        if (out < 0) {
            for (int c = 0; c < nch; ++c) channels[c][i] = 0.0f;
            continue;
        }
        const std::size_t o = static_cast<std::size_t>(out) & mask_;
        if (!synthesizing) {
            for (int c = 0; c < nch; ++c) channels[c][i] = input_[static_cast<std::size_t>(c) * size_ + o];
            continue;
        }
        const float norm = gain * (weight_[o] > 1.0f ? 1.0f / weight_[o] : 1.0f);
        weight_[o] = 0.0f;
        for (int c = 0; c < channels_; ++c) {
            float& acc = wet_[static_cast<std::size_t>(c) * size_ + o];
            if (c < nch) {
                const float dry = input_[static_cast<std::size_t>(c) * size_ + o];
                channels[c][i] = dry + mix * (acc * norm - dry);
            }
            acc = 0.0f;
        }
    }
}

}  // namespace kbve
