#pragma once
#include <functional>
#include <string>
#include <vector>

#include "kbve/viz/Controls.h"

namespace kbve::viz {

/// La fiche des paramètres de la maquette validée : un voile sur toute la fenêtre, et au centre une fiche (460 px au
/// plus) avec son titre, le thème du module, les bulles d'aide au survol, puis la liste des raccourcis clavier. Elle
/// dessine ce qui ne bouge pas (voile, fiche, textes, touches de clavier dessinées) ; son propriétaire pose dessus ses
/// commandes (fermer, sélecteur du thème, interrupteur des bulles) aux places que rend layout(). Ouverte, elle prend
/// tous les clics : un clic hors de la fiche la referme (onDismiss). Sur le cadre (encres sombres). Pixels logiques.
class SettingsSheet final : public Control {
public:
    /// Un raccourci : ce qu'il fait, et ses touches. Touches séparées par des espaces (« _ » : une espace dans une
    /// touche, « Page_↑ ») ; variantes séparées par « · » ; « + » est écrit entre deux touches, sans cadre.
    struct Shortcut {
        std::string what, keys;
    };
    struct Content {
        std::string title, theme, themeNote, tips, tipsNote, shortcutsTitle, shortcutsNote;
        std::vector<Shortcut> shortcuts;
    };
    /// Places de la fiche et des commandes posées dessus.
    struct Places {
        Rect panel, close, theme, tips;
    };

    static constexpr float kMaxWidth = 460.0f;

    void setContent(Content content);
    /// Fiche centrée dans une fenêtre de `width` × `height` ; `themeWidth` : la largeur du sélecteur du thème.
    Places layout(Canvas& c, float width, float height, float themeWidth);
    const Rect& panel() const { return panel_; }

    bool catching = false;  ///< fiche ouverte : tous les clics
    std::function<void()> onDismiss;

    bool hit(Point) const override { return catching; }
    bool focusable() const override { return false; }
    TipRequest tipAt(Point) const override { return {}; }
    void pointer(const PointerEvent& e) override;
    void draw(Canvas& c, float scale) override;

private:
    struct Key {
        std::string text;
        Rect box;
        bool boxed = true;
    };
    struct Line {
        std::string what;
        float y = 0;
        std::vector<Key> keys;
    };
    Content content_;
    unsigned version_ = 0;
    Rect window_, panel_;
    float titleY_ = 0, themeY_ = 0, tipsY_ = 0, headingY_ = 0, noteY_ = 0;
    float themeNoteY_ = 0, tipsNoteY_ = 0;
    std::vector<std::string> themeNote_, tipsNote_, shortcutsNote_;
    std::vector<Line> lines_;
    Art art_;
};

}  // namespace kbve::viz
