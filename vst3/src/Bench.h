#pragma once
#include <memory>
#include <string>
#include <vector>

#include "State.h"
#include "kbve/ParameterValues.h"
#include "kbve/Telemetry.h"
#include "kbve/viz/Controls.h"

namespace kbve::vst3 {

class Controller;

/// Banc des commandes (jalon 4, lot 3) : les commandes du kit reliées aux vrais réglages du plugin, pour les essayer
/// dans un logiciel audio avant la mise en page de l'interface (lot 4), qui le remplacera. Sur le panneau du module, le
/// modulateur en anneau : bouton marche, porteuse fixe ou qui suit la voix, ses potards ; dessous, comme la barre de
/// monitoring de la maquette, les vu-mètres d'entrée et de sortie et les trois réglages rapides.
///
/// Les commandes montrent le modèle du contrôleur (sync, à chaque image) et lui rendent les gestes comme le veut le
/// SDK : beginEdit, puis setParamNormalized et performEdit à chaque valeur, endEdit.
class Bench {
public:
    explicit Bench(Controller& controller);
    Bench(const Bench&) = delete;
    Bench& operator=(const Bench&) = delete;

    /// Met les commandes à jour : réglages en cours, valeurs du preset de référence, réglages rapides.
    void sync(const PluginState& model, const kbve::EngineParams& reference);
    /// Niveaux mesurés par le traitement (vu-mètres).
    void prepare(double sampleRate);
    void push(const kbve::LevelFrame& frame);

    /// Panneau sur le thème clair (par défaut) ou sombre.
    void setLight(bool light);
    /// Dessine le panneau, ses textes et les commandes, à la taille de la vue (pixels logiques).
    void draw(kbve::viz::Canvas& c, float width, float height, float scale);
    kbve::viz::Surface& surface() { return surface_; }

private:
    /// Un potard et son réglage ; les textes fixes de sa bulle, lus une fois.
    struct Bound {
        const kbve::Parameter* parameter = nullptr;
        kbve::viz::Knob knob;
        std::string title, help, why, range;
        explicit Bound(kbve::viz::Knob::Size size) : knob(size) {}
    };
    /// Un réglage rapide : son curseur, son nom (court, en capitales, et entier pour la bulle), sa valeur affichée, sa
    /// graduation (bornes et zéro).
    struct Quick {
        const kbve::QuickRange* range = nullptr;
        kbve::viz::Slider slider;
        std::string label, title, help, rangeText, value;
        std::string first, zero, last;
        explicit Quick(const kbve::QuickRange& r);
    };

    Bound& bind(const char* id, kbve::viz::Knob::Size size);
    void syncKnob(Bound& b, bool bypassed);
    void layout(kbve::viz::Canvas& c, float width, float height);
    /// Geste complet sur un réglage (bouton, sélecteur) : début, valeur normalisée, fin.
    void edit(unsigned id, double normalized);
    void begin(unsigned id);
    void perform(unsigned id, double normalized);
    void end(unsigned id);

    Controller& controller_;
    kbve::Language language_;
    kbve::viz::Surface surface_;
    kbve::viz::PowerButton power_;
    kbve::viz::Selector carrier_;
    std::vector<std::unique_ptr<Bound>> knobs_;  ///< porteuse fixe, porteuse suiveuse, dosage, part directe, écart, redressement
    std::vector<std::unique_ptr<Quick>> quick_;  ///< intensité, décalage de hauteur, volume
    kbve::viz::Meter in_, out_;

    kbve::EngineParams values_, reference_;  ///< dernier modèle montré
    double lastTrack_ = 0.0;                 ///< multiple de la voix repris quand la porteuse suit de nouveau la voix
    bool light_ = true;

    std::string title_, description_, carrierLabel_, modifiedPattern_, presetNote_;
    kbve::viz::Rect panel_;
    float titleX_ = 0.0f, descriptionWidth_ = 0.0f, captionRight_ = 0.0f;
    float quickHeadY_ = 0.0f;   ///< ligne des noms et valeurs des réglages rapides
    bool quickScale_ = true;    ///< graduation sous leurs curseurs (pas sous 1000 px de large, comme la maquette)
    kbve::viz::Art panelArt_;
};

}  // namespace kbve::vst3
