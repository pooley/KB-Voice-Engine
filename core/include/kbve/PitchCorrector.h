#pragma once

namespace kbve {

/// Réglages de la correction de hauteur.
struct CorrectionParams {
    double amount = 1.0;             ///< 0..1 : part de la correction appliquée
    unsigned allowedNotes = 0xFFFu;  ///< bit k = note k permise (0 = do, 1 = do#, … 11 = si) ; 0 = toutes
    double referenceHz = 440.0;      ///< fréquence du la 4
    double snapMinSemitones = 0.25;  ///< zone libre : à moins de cet écart d'une note, la voix reste naturelle
    double snapMaxSemitones = 2.65;  ///< accroche : la note en cours est gardée tant que l'écart reste en deçà
    double smoothingMs = 50.0;       ///< transition vers la hauteur corrigée
    int monotoneMidi = -1;           ///< >= 0 : toute la voix ramenée sur cette note (robot monocorde)
    double intonation = 1.0;         ///< 0..3 : écarts à la hauteur moyenne de la voix multipliés (1 = naturels, 2 = chantés)
    double syllableGapMs = 0.0;      ///< > 0 : après une coupure non voisée plus longue, nouvelle note (une note par syllabe)
};

/// Correction de hauteur : à partir de la hauteur détectée, donne le décalage (en demi-tons) qui amène la
/// voix sur une note permise.
///
/// - À moins de snapMin d'une note : aucune correction, la voix garde ses inflexions.
/// - Au-delà : la voix est ramenée sur la note.
/// - La note en cours est gardée tant que la voix ne s'en écarte pas de plus de snapMax ; sinon la note
///   permise la plus proche la remplace.
/// - Le décalage est lissé (smoothing) : passages d'une note à l'autre sans saut.
/// - Pendant les sons non voisés (consonnes), le décalage est tenu ; après un long silence, il revient à 0
///   et la note en cours est oubliée.
/// - Syllabes : avec syllableGapMs, chaque reprise de la voix après une consonne ou une pause choisit sa
///   note ; avec une forte accroche (snapMax), la syllabe la tient jusqu'au bout, même si la voix glisse.
/// - Intonation : avant tout cela, l'écart à la hauteur moyenne de la voix (moyenne glissante de quelques
///   secondes) est multiplié ; au-delà de 1, chaque syllabe tombe sur une note plus franche (voix chantée).
/// - Un lissage court (4 ms) donne des notes plates : la correction suit alors aussi les petites
///   irrégularités de la voix.
class PitchCorrector {
public:
    /// updateRateHz : cadence des appels à update().
    void prepare(double updateRateHz) noexcept;
    void setParams(const CorrectionParams& params) noexcept;
    const CorrectionParams& params() const noexcept { return params_; }
    void reset() noexcept;

    /// Nouvelle estimation de hauteur (note MIDI fractionnaire, ignorée si non voisée) : renvoie le décalage
    /// lissé à appliquer, en demi-tons.
    double update(bool voiced, double midi) noexcept;

    /// Note permise la plus proche (MIDI entier) ; toutes les notes si aucune n'est cochée.
    int nearestAllowed(double midi) const noexcept;

    /// Hauteur moyenne de la voix (moyenne glissante), autour de laquelle l'intonation est amplifiée ;
    /// false tant qu'aucune voix n'a été reçue, et en mode monocorde (elle n'y sert pas).
    bool mean(double& out) const noexcept {
        out = mean_;
        return hasMean_ && params_.monotoneMidi < 0;
    }

private:
    void updateCoefficient() noexcept;

    CorrectionParams params_;
    double rate_ = 344.5;
    double coefficient_ = 0.0;
    double meanCoefficient_ = 0.0;
    double mean_ = 0.0;
    bool hasMean_ = false;
    double offset_ = 0.0;
    double target_ = 0.0;
    int note_ = 0;
    bool hasNote_ = false;
    int unvoicedRun_ = 0;
};

}  // namespace kbve
