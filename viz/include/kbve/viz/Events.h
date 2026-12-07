#pragma once
#include "kbve/viz/Canvas.h"

namespace kbve::viz {

/// Événements de l'interface, tels que l'hôte les transmet aux commandes (Controls.h) : pointeur, molette, clavier.
/// Indépendants de toute bibliothèque graphique, comme le reste de kbve/viz. Coordonnées en pixels logiques de la
/// surface des commandes.

/// Touches de modification tenues pendant l'événement.
struct Modifiers {
    bool shift = false;
    bool control = false;  ///< Ctrl (Cmd sous macOS)
    bool alt = false;
};

/// Pointeur : appui, déplacement, relâchement, ou annulation (l'hôte a repris la souris). Après un appui sur une
/// commande, les déplacements et le relâchement lui reviennent, même hors d'elle (capture).
enum class PointerAction { Down, Move, Up, Cancel };

struct PointerEvent {
    PointerAction action = PointerAction::Move;
    Point at;
    Modifiers modifiers;
    int clicks = 1;       ///< 2 pour le second appui d'un double-clic
    bool primary = true;  ///< bouton principal ; les autres ne règlent rien
};

/// Molette : en crans, positifs quand on pousse la molette (vers le haut). Un pavé tactile donne des fractions.
struct WheelEvent {
    Point at;
    float steps = 0.0f;
    Modifiers modifiers;
};

/// Touches utiles aux commandes ; Character : un caractère tapé (saisie d'une valeur).
enum class Key { None, Up, Down, Left, Right, PageUp, PageDown, Home, End, Enter, Escape, Tab, Backspace, Delete, Space, Character };

struct KeyEvent {
    Key key = Key::None;
    char32_t character = 0;  ///< pour Key::Character : le caractère (UTF-32)
    Modifiers modifiers;
};

/// Curseur que la commande sous le pointeur demande à l'hôte.
enum class Cursor { Default, Pointer, Grab, Text };

}  // namespace kbve::viz
