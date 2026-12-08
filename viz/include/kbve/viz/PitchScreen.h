#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

#include "kbve/util/PitchDetector.h"
#include "kbve/viz/Canvas.h"
#include "kbve/viz/LiveBand.h"
#include "kbve/viz/PitchView.h"

namespace kbve::viz {

/// L'écran du module de hauteur dans la fenêtre du plugin, sous la bande en direct (LiveBand) et sur son temps : la
/// hauteur de la voix s'y écrit au fil du son, au même curseur et à la même place que son niveau au-dessus.
///
/// - La voix qui entre (gris) : sa hauteur, mesurée ici par le détecteur du module (PitchDetector, mêmes réglages) sur
///   la voix reçue. Le module est le premier de la chaîne : c'est la voix qu'il analyse.
/// - La voix produite avec les réglages en cours (ambre), et avec les valeurs du preset (ambre en pointillés, si elles
///   diffèrent) : la correction du moteur (PitchCorrector) rejouée sur la hauteur mesurée, par le modèle de PitchView.
///   Un réglage qui change recalcule tout ce qui est montré : on voit aussitôt ce qu'il change, sur la phrase déjà
///   écrite, et les courbes glissent vers leur nouvelle forme.
/// - Ce qui règle la correction, en vert : les notes permises (lignes fines), la note du monocorde, la hauteur moyenne
///   quand l'intonation l'écarte. Le réglage qui vient de bouger est expliqué (PitchView::explanation) : ce qu'il
///   touche ressort, le reste s'estompe ; la zone libre autour des notes apparaît quand on la règle.
/// - L'échelle (en notes) suit la voix montrée sans va-et-vient : elle ne change que si la voix en sort, ou n'en occupe
///   plus que la moitié, et glisse alors vers la nouvelle.
/// - Figé (moins d'animations demandé par le système) : l'écran montre, comme la bande, la dernière traversée
///   complète ; rien ne glisse.
///
/// Fil d'affichage uniquement.
class PitchScreen {
public:
    /// Noms des courbes, écrits à leur couleur au coin du plan (traduits par l'hôte).
    struct Labels {
        std::string input = "INPUT", current = "CURRENT SETTINGS", preset = "PRESET", notes = "ALLOWED NOTES";
        std::string monotone = "Monotone", mean = "Average pitch";
    };

    static constexpr double kRangeSeconds = 0.6;  ///< glissade de l'échelle
    static constexpr float kMinSpan = 12.0f;      ///< au moins une octave montrée

    void prepare(double sampleRate);
    /// Voix reçue (canaux mélangés) ; `end` : position, dans le flux, qui suit le dernier de ces échantillons (celle de
    /// LiveBand::push).
    void push(const float* samples, std::size_t count, long long end);
    /// Réglages du module : en cours, et valeurs du preset.
    void setSettings(const PitchSettings& current, const PitchSettings& initial);
    /// Une image : `seconds` écoulées ; `band` : la bande au-dessus (son passage montré) ; `frozen` : rien ne glisse.
    /// Vrai s'il faut redessiner.
    bool update(const LiveBand& band, double seconds, bool frozen);

    /// Une mesure voisée dans le passage montré (à la dernière image).
    bool hasVoice() const noexcept { return voiced_; }
    /// Notes montrées (MIDI), en ce moment (pendant une glissade, entre départ et arrivée).
    float low() const noexcept;
    float high() const noexcept;
    /// Le modèle : mesures, courbes recalculées, réglage expliqué.
    const PitchView& model() const noexcept { return model_; }

    /// Dessine le plan dans `area` (même largeur que la bande) ; `names` : les noms des notes.
    void draw(Canvas& c, Rect area, const LiveBand& band, const Labels& labels, const PitchLabels& names) const;

private:
    PitchDetector detector_;
    PitchView model_;
    PitchSettings current_;
    double sampleRate_ = 48000.0;
    long long next_ = -1;  ///< position attendue du prochain échantillon reçu
    bool voiced_ = false;
    std::uint64_t seen_ = 0;  ///< révision du modèle à la dernière image
    float fromLow_ = 48.0f, fromHigh_ = 72.0f, toLow_ = 48.0f, toHigh_ = 72.0f;
    double rangeAge_ = kRangeSeconds;
};

}  // namespace kbve::viz
