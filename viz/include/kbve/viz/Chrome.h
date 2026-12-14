#pragma once
#include <functional>
#include <string>

#include "kbve/viz/Controls.h"
#include "kbve/viz/Icons.h"

namespace kbve::viz {

/// Les pièces de la fenêtre, celles de la maquette validée : touches (barre du haut, en-tête du module), afficheur du
/// preset, modules de la chaîne, barre de défilement. Même contrat que les commandes (Controls.h) : le propriétaire
/// leur donne ce qu'elles montrent et reçoit leurs gestes par des fonctions. Pixels logiques.

// --- Touche --------------------------------------------------------------------------------------------------------

/// Touche : une face douce sur un socle, qui s'enfonce d'un pixel sous le doigt. Trois formes :
/// - Icon : une icône de 16 px sur une touche de 34 × 32 ;
/// - Letter : une lettre ou un signe (A, B, A → B), 32 px de large au moins, 9 px de part et d'autre, 32 de haut ;
/// - Button : un texte (« Rétablir le module »), 12 px de part et d'autre, 30 de haut ; posée sur le panneau, elle
///   prend les encres et le relief de son thème (setLight).
/// Survolée, son encre s'éclaire ; grisée, elle perd son relief (un filet) ; tenue (le choix A ou B), sa face
/// s'éclaircit et un voyant s'allume dans son coin. Un clic, ou Espace et Entrée au clavier : onPress.
/// Faces d'un bouton (Button, sur le cadre) : normale, principale (face claire, encre sombre : « Enregistrer »), danger
/// (encre rouge : « Supprimer » ; armée, la face devient rouge et l'encre blanche : le second clic confirme).
class Keycap final : public Control {
public:
    enum class Kind { Icon, Letter, Button };
    enum class Face { Normal, Primary, Danger };
    explicit Keycap(Kind kind = Kind::Icon);

    void setIcon(const Icon* icon);
    void setText(std::string text);
    void setEnabled(bool enabled);
    void setLatched(bool latched);
    void setFace(Face face);
    void setArmed(bool armed);
    const std::string& text() const { return text_; }
    bool enabled() const { return enabled_; }

    /// Taille voulue (texte compris) : la place à lui donner.
    float preferredWidth(Canvas& c) const;
    float height() const { return kind_ == Kind::Button ? 30.0f : 32.0f; }

    std::function<void()> onPress;

    bool focusable() const override { return enabled_; }
    void pointer(const PointerEvent& e) override;
    bool key(const KeyEvent& e) override;
    Cursor cursor(Point) const override { return enabled_ ? Cursor::Pointer : Cursor::Default; }
    void draw(Canvas& c, float scale) override;

private:
    void press();
    Kind kind_;
    Face face_ = Face::Normal;
    const Icon* icon_ = nullptr;
    std::string text_;
    bool enabled_ = true, latched_ = false, armed_ = false;
    Art art_;
};

// --- Afficheur du preset -------------------------------------------------------------------------------------------

/// L'afficheur du preset, l'écran du visage de KlubBot : dalle vert nuit creusée, la famille du preset en petites
/// capitales, le nom en points allumés avec leur halo, et le losange suivi du nombre de retouches. La place du nombre
/// reste réservée quand il n'y a rien à compter : rien ne bouge quand on retouche. Un nom trop long finit par « … ».
/// Étroit (sous 840 px de fenêtre) : sans la famille, marges réduites.
class Display final : public Control {
public:
    void setFamily(std::string family);
    void setName(std::string name);
    void setRetouches(int count);
    void setNarrow(bool narrow);
    static constexpr float kHeight = 42.0f;

    bool focusable() const override { return false; }
    void draw(Canvas& c, float scale) override;

private:
    std::string family_, name_;
    int retouches_ = 0;
    bool narrow_ = false;
    Art art_;
};

// --- Module de la chaîne -------------------------------------------------------------------------------------------

/// Un module de la chaîne : une touche carrée avec son icône, son nom court, son voyant au coin (allumé : actif ; un
/// clic dessus coupe ou rallume le module sans l'ouvrir) et, retouché, le losange et le nombre de retouches. Choisi,
/// il se lève, sa face s'éclaircit ; coupé, il perd son relief. Trois tailles : normale (68 × 68 au moins), serrée
/// (sous 1000 px de fenêtre : 60 × 62), icône seule (sous 840 px, sauf le module choisi : 46 × 46).
/// Gestes : un clic choisit le module ; au clavier, Espace et Entrée le choisissent, les flèches passent au voisin.
class Tile final : public Control {
public:
    enum class Size { Normal, Compact, IconOnly };

    void setIcon(const Icon* icon);
    void setName(std::string name);
    void setSelected(bool selected);
    void setOn(bool on);
    void setRetouches(int count);
    void setSize(Size size);
    bool selected() const { return selected_; }

    /// Taille voulue (nom compris).
    float preferredWidth(Canvas& c) const;
    float preferredHeight() const;

    /// Bulles du voyant : module actif (« Couper le module »), coupé (« Rallumer le module »).
    Tip powerOnTip, powerOffTip;

    std::function<void()> onSelect, onPower;
    std::function<void(int)> onStep;  ///< flèche gauche (-1) ou droite (+1) : le voisin prend le focus

    int part(Point p) const override;
    void pointer(const PointerEvent& e) override;
    bool key(const KeyEvent& e) override;
    TipRequest tipAt(Point p) const override;
    Cursor cursor(Point) const override { return Cursor::Pointer; }
    void draw(Canvas& c, float scale) override;

private:
    Rect ledBox() const;
    float lift() const { return selected_ ? -2.0f : 0.0f; }  ///< le module choisi se lève de 2 px

    const Icon* icon_ = nullptr;
    std::string name_;
    bool selected_ = false, on_ = true;
    int retouches_ = 0;
    Size size_ = Size::Normal;
    bool downOnLed_ = false;
    Art art_;
};

// --- Barre de défilement -------------------------------------------------------------------------------------------

/// Barre de défilement verticale du kit : un trait plein de 6 px (blanc sur le cadre et le thème sombre, noir sur le
/// thème clair), sans rail. On la tire, ou on clique au-dessus ou au-dessous d'elle (une page) ; la molette au-dessus
/// d'elle fait défiler. Cachée quand tout tient.
class ScrollBar final : public Control {
public:
    static constexpr float kWidth = 6.0f;

    /// Contenu haut de `content` pixels vu par une fenêtre de `view` pixels, décalé de `offset`.
    void setRange(float content, float view, float offset);
    float offset() const { return offset_; }
    float maxOffset() const { return content_ > view_ ? content_ - view_ : 0.0f; }

    /// Nouveau décalage demandé (déjà borné).
    std::function<void(float)> onScroll;

    bool hit(Point p) const override;
    bool focusable() const override { return false; }
    void pointer(const PointerEvent& e) override;
    bool wheel(const WheelEvent& e) override;
    void draw(Canvas& c, float scale) override;

private:
    Rect thumb() const;
    void scrollTo(float offset);

    float content_ = 0.0f, view_ = 0.0f, offset_ = 0.0f;
    bool dragging_ = false;
    float grabY_ = 0.0f, grabOffset_ = 0.0f;
};

}  // namespace kbve::viz
