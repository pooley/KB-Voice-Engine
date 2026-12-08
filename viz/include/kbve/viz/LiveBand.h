#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include "kbve/viz/Canvas.h"

namespace kbve::viz {

/// La bande « en direct » en haut de l'écran d'un module : le niveau de la voix qui entre dans le plugin, au fil du
/// son, comme les vu-mètres d'entrée (crête et niveau efficace de chaque tranche de 10 ms, sur leur échelle, de -60 à
/// 0 dB), dessiné symétrique comme une piste. Pour rester calme, elle ne défile pas : un curseur la balaie de gauche à
/// droite en 6 s et y écrit le son (comme un moniteur cardiaque) ; ce qui est écrit ne bouge plus, et un court espace
/// vide devant le curseur sépare la traversée en cours de la précédente.
///
/// - Positions : en échantillons du flux de la voix, silences compris (ShadowChain::pushed()).
/// - Le curseur suit le son reçu, un peu en retrait (la voix arrive par paquets) : il glisse sans à-coups, et s'arrête
///   quand le son s'arrête (lecture arrêtée) ; rien n'est alors redessiné.
/// - Figé (moins d'animations demandé par le système) : pas de curseur ; la bande montre la dernière traversée
///   complète, remplacée d'un coup à la fin de la suivante.
class LiveBand {
public:
    static constexpr double kSweepSeconds = 6.0;   ///< une traversée de la bande
    static constexpr double kSliceSeconds = 0.01;  ///< une tranche
    static constexpr double kGapFraction = 0.04;   ///< espace vide devant le curseur
    static constexpr double kFloorDb = -60.0;      ///< bas de l'échelle, celle des vu-mètres
    static constexpr double kLagSeconds = 0.12;    ///< retrait du curseur sur le son reçu

    void prepare(double sampleRate);
    /// Voix reçue (canaux mélangés) ; `end` : position, dans le flux, qui suit le dernier de ces échantillons.
    void push(const float* samples, std::size_t count, long long end);
    /// Une image : `seconds` écoulées depuis la précédente ; `frozen` : rien ne bouge. Vrai s'il faut redessiner.
    bool update(double seconds, bool frozen);

    /// Position du curseur dans le flux (le son écrit dans la bande s'arrête là) ; -1 avant le premier son.
    double cursor() const noexcept { return cursor_; }
    /// Crête et niveau efficace (linéaires) de la tranche qui contient `position`, si elle est montrée.
    bool sliceAt(long long position, float& peak, float& rms) const noexcept;
    /// Abscisses, dans `area`, du passage [begin, end) du flux ; faux s'il n'est pas (ou plus) montré en entier.
    bool span(long long begin, long long end, Rect area, float& x0, float& x1) const noexcept;
    /// Passage du flux montré, [begin, end) : la fin de la traversée précédente, puis la traversée en cours jusqu'au
    /// curseur. Faux avant le premier son. Un écran posé sous la bande y écrit ce qu'il montre, au même temps.
    bool shown(long long& begin, long long& end) const noexcept;
    /// Abscisse, dans `area`, de la position `position` du flux : sa place dans sa traversée.
    float x(double position, Rect area) const noexcept { return xOf(position, area); }
    bool frozen() const noexcept { return frozen_; }

    /// Dessine la bande dans `area`, son nom au coin.
    void draw(Canvas& c, Rect area, const std::string& label) const;
    /// Repère du passage [begin, end) du flux (l'extrait qu'un écran montre en grand), à l'opacité `alpha` : une bande
    /// claire et une pointe sous la bande. Rien s'il n'est plus montré.
    void drawMarker(Canvas& c, Rect area, long long begin, long long end, float alpha) const;

private:
    struct Slice {
        long long number = -1;
        float peak = 0.0f, rms = 0.0f;
    };
    long long firstShown() const noexcept;  ///< première tranche montrée
    long long endShown() const noexcept;    ///< tranche qui suit la dernière montrée
    float xOf(double position, Rect area) const noexcept;

    double sampleRate_ = 48000.0;
    long long sliceSamples_ = 480;
    long long slices_ = 600, gap_ = 24;  ///< tranches d'une traversée, de l'espace vide
    std::vector<Slice> ring_;  ///< deux traversées : celle qu'on montre figée reste entière pendant que la suivante s'écrit
    long long head_ = -1;  ///< position qui suit le dernier échantillon reçu
    float peak_ = 0.0f;    ///< tranche en cours
    double sum_ = 0.0;
    long long count_ = 0;
    double cursor_ = -1.0;
    bool frozen_ = false;
};

}  // namespace kbve::viz
