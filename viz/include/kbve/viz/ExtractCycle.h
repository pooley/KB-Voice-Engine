#pragma once
#include <algorithm>
#include <cstdint>

#include "kbve/viz/ShadowChain.h"

namespace kbve::viz {

/// Le cycle d'un extrait de la voix qu'un écran montre en grand (saturation, bitcrusher, écho, réverbération) : il
/// apparaît en fondu et ne bouge pas ; il reste au moins kHoldSeconds, puis, si de la voix nouvelle est arrivée et
/// qu'un autre extrait s'y trouve, il s'efface lentement et le suivant apparaît. Quand la chaîne d'ombre recalcule (un
/// réglage a changé), il est relu au même endroit ; s'il n'y est plus gardé, il est remplacé. Figé (moins d'animations
/// demandé par le système) : rien ne s'efface, un extrait n'est remplacé que si la chaîne l'a oublié.
///
/// L'écran fournit la recherche, la lecture et l'oubli de ses extraits ; le cycle décide quand. Fil d'affichage.
class ExtractCycle {
public:
    static constexpr double kHoldSeconds = 4.0;  ///< un extrait reste au moins autant
    static constexpr double kFadeSeconds = 0.6;  ///< il s'efface, puis le suivant apparaît

    void reset() noexcept { *this = ExtractCycle(); }
    bool shown() const noexcept { return stage_ != Stage::Empty; }
    /// Début de l'extrait montré (indice gardé de la chaîne, choisi par l'écran) ; -1 sans extrait.
    long long begin() const noexcept { return begin_; }
    /// Opacité de l'extrait : 0 → 1 en apparaissant, 1 → 0 en s'effaçant.
    double opacity() const noexcept { return fade_; }

    /// Une image : `seconds` écoulées depuis la précédente. `pick(chain)` donne le début d'un extrait à montrer (-1 :
    /// aucun) ; `kept(chain, begin)`, s'il est encore lisible ; `load(chain, begin)` le lit ; `forget()` oublie ce qui
    /// était lu. Vrai s'il faut redessiner.
    template <class Pick, class Kept, class Load, class Forget>
    bool update(const ShadowChain& chain, double seconds, bool frozen, Pick&& pick, Kept&& kept, Load&& load, Forget&& forget) {
        bool redraw = false;
        const long long processed = chain.processed();
        const std::uint64_t g0 = chain.generation(ShadowChain::Initial), g1 = chain.generation(ShadowChain::Current);
        const auto drop = [&] {
            if (stage_ != Stage::Empty) redraw = true;
            forget();
            stage_ = Stage::Empty;
            begin_ = pending_ = -1;
            fade_ = shownFor_ = 0.0;
            stale_ = false;
        };
        if (processed < lastProcessed_) {  // la chaîne a été vidée
            drop();
            triedAt_ = -1;
        }
        lastProcessed_ = processed;

        // La chaîne a recalculé : relu au même endroit, ou remplacé s'il n'est plus gardé.
        if (stage_ != Stage::Empty && (g0 != generation_[0] || g1 != generation_[1])) {
            if (kept(chain, begin_)) {
                load(chain, begin_);
                generation_[0] = g0;
                generation_[1] = g1;
                redraw = true;
            } else {
                stale_ = true;
            }
        }

        bool next = stage_ == Stage::Empty;
        if (stage_ != Stage::Empty) {
            if (frozen) {
                if (fade_ != 1.0 || stage_ != Stage::Shown) redraw = true;
                fade_ = 1.0;
                stage_ = Stage::Shown;
                next = stale_;
            } else if (seconds > 0.0) {
                shownFor_ += seconds;
                if (stage_ == Stage::In) {
                    fade_ = std::min(1.0, fade_ + seconds / kFadeSeconds);
                    if (fade_ >= 1.0) stage_ = Stage::Shown;
                    redraw = true;
                } else if (stage_ == Stage::Shown) {
                    if (stale_) {
                        stage_ = Stage::Out;
                    } else if (shownFor_ >= kHoldSeconds && processed != triedAt_) {
                        const long long at = pick(chain);
                        triedAt_ = processed;
                        if (at >= 0 && at != begin_) {
                            pending_ = at;
                            stage_ = Stage::Out;
                        }
                    }
                }
                if (stage_ == Stage::Out) {
                    fade_ = std::max(0.0, fade_ - seconds / kFadeSeconds);
                    next = fade_ <= 0.0;
                    redraw = true;
                }
            }
        }
        if (next) {
            long long at = -1;
            if (pending_ >= 0 && kept(chain, pending_)) {
                at = pending_;
            } else if (stage_ != Stage::Empty || processed != triedAt_) {
                at = pick(chain);
                triedAt_ = processed;
            }
            pending_ = -1;
            if (at >= 0) {
                load(chain, at);
                begin_ = at;
                stale_ = false;
                generation_[0] = g0;
                generation_[1] = g1;
                stage_ = frozen ? Stage::Shown : Stage::In;
                fade_ = frozen ? 1.0 : 0.0;
                shownFor_ = 0.0;
                redraw = true;
            } else if (stage_ != Stage::Empty) {
                drop();
            }
        }
        return redraw;
    }

private:
    enum class Stage { Empty, In, Shown, Out };
    Stage stage_ = Stage::Empty;
    long long begin_ = -1, pending_ = -1;
    long long triedAt_ = -1;  ///< voix traitée par la chaîne à la dernière recherche
    long long lastProcessed_ = -1;
    double fade_ = 0.0, shownFor_ = 0.0;
    bool stale_ = false;
    std::uint64_t generation_[2] = {~std::uint64_t{0}, ~std::uint64_t{0}};
};

}  // namespace kbve::viz
