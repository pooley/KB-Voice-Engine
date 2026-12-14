#pragma once
#include <functional>
#include <string>
#include <vector>

#include "kbve/viz/Controls.h"

namespace kbve::viz {

/// Les pièces du tiroir de la bibliothèque de presets, celles de la maquette validée : le champ de saisie (recherche,
/// nom d'un preset) et la liste des presets. Même contrat que les commandes (Controls.h) : le propriétaire leur donne
/// ce qu'elles montrent et reçoit leurs gestes par des fonctions. Sur le cadre (encres sombres). Pixels logiques.

// --- Champ de saisie ---------------------------------------------------------------------------------------------------

/// Champ du tiroir : un creux sombre de 30 px, le texte calé à gauche (13 px), ou une indication grise s'il est vide.
/// La recherche a sa loupe ; le nom d'un preset, son filet vert. Un clic, ou Entrée et Espace au clavier, ouvre la
/// saisie (Surface::edit), tout le texte sélectionné.
class InputField final : public Control {
public:
    enum class Kind { Search, Name };
    explicit InputField(Kind kind);
    static constexpr float kHeight = 30.0f;

    void setText(std::string text);
    const std::string& text() const { return text_; }
    void setPlaceholder(std::string text);
    /// Ouvre la saisie (le nom proposé d'un preset : tout de suite prêt à être remplacé).
    void open();
    bool editing() const;

    std::function<void(const std::string&)> onChange;  ///< à chaque frappe (la recherche filtre la liste)
    std::function<void(const std::string&)> onEnter;   ///< Entrée (le texte est déjà validé)
    std::function<void()> onCancel;                    ///< Échap

    void pointer(const PointerEvent& e) override;
    bool key(const KeyEvent& e) override;
    Cursor cursor(Point) const override { return Cursor::Text; }
    void draw(Canvas& c, float scale) override;

private:
    float padLeft() const { return kind_ == Kind::Search ? 30.0f : 8.0f; }
    float padRight() const { return kind_ == Kind::Search ? 10.0f : 8.0f; }

    Kind kind_;
    std::string text_, placeholder_;
    Art art_;
};

// --- Liste des presets -------------------------------------------------------------------------------------------------

/// Liste des presets du tiroir : des titres de famille (petites capitales espacées) et des presets (13 px). Le preset
/// chargé a son voyant, son nom en gras et une touche discrète ; un preset survolé s'éclaire ; sa bulle donne sa
/// description. Elle défile (molette ; la barre de défilement est à son propriétaire). Au clavier : les flèches passent
/// d'un preset à l'autre, Début et Fin, Entrée ou Espace le chargent. Vide : une phrase.
class PresetList final : public Control {
public:
    struct Row {
        bool heading = false;  ///< titre de famille (sinon un preset)
        std::string text;
        Tip tip;
        bool current = false;  ///< le preset chargé
        int id = -1;           ///< ce que reçoit onPick
        bool operator==(const Row& o) const {
            return heading == o.heading && text == o.text && tip == o.tip && current == o.current && id == o.id;
        }
    };
    static constexpr float kRowHeight = 30.0f;  ///< un preset (6 + ligne de 13 px + 6), un titre (12 + 10 px + 4)
    static constexpr float kPadX = 6.0f, kPadBottom = 8.0f;

    void setRows(std::vector<Row> rows);
    const std::vector<Row>& rows() const { return rows_; }
    void setEmptyText(std::string text);
    /// Hauteur de tout le contenu (marge du bas comprise).
    float contentHeight() const;
    float maxOffset() const;
    float offset() const { return offset_; }
    /// Décalage du défilement (borné).
    void setOffset(float offset);
    /// Largeur laissée à droite pour la barre de défilement.
    void setGutter(float gutter);
    /// Fait défiler juste assez pour montrer le preset chargé (à l'ouverture du tiroir).
    void reveal();
    /// Ligne sous le point (-1 : aucune).
    int rowAt(Point p) const;

    std::function<void(int)> onPick;      ///< un preset choisi (son id)
    std::function<void(float)> onScroll;  ///< le défilement a changé (molette, clavier) : la barre suit

    int part(Point p) const override;
    void pointer(const PointerEvent& e) override;
    bool wheel(const WheelEvent& e) override;
    bool key(const KeyEvent& e) override;
    TipRequest tipAt(Point p) const override;
    Cursor cursor(Point p) const override;
    void draw(Canvas& c, float scale) override;

private:
    Rect rowBox(int index) const;
    void scrollTo(float offset);
    void show(int index);  ///< fait défiler pour montrer la ligne
    int step(int from, int direction) const;  ///< preset voisin (les titres sont sautés) ; -1 : aucun

    std::vector<Row> rows_;
    std::string empty_;
    float offset_ = 0.0f, gutter_ = 0.0f;
    int cursor_ = -1;   ///< preset du focus clavier
    int pressed_ = -1;  ///< ligne sous l'appui
    std::vector<Art> rowArts_;
};

}  // namespace kbve::viz
