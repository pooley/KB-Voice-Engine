#pragma once
#include "kbve/viz/Canvas.h"

namespace kbve::viz {

/// Couleurs des vues, en thème sombre ou clair. La surface est celle de l'hôte (fond de son panneau).
///
/// Les courbes d'un module ont toujours les mêmes rôles :
/// - le signal d'entrée, en gris neutre : c'est la référence, pas une catégorie ;
/// - le preset enregistré : une trace large, de la teinte du module, peu soutenue ;
/// - le réglage en cours : un trait fin et vif de la même teinte, posé par-dessus. Tant que rien n'est
///   retouché, il court dans la trace du preset ; il en sort dès qu'un réglage bouge.
struct Theme {
    Color surface;
    Color ink;           ///< texte principal
    Color inkSecondary;  ///< axes, légende, mentions
    Color grid;          ///< lignes de fond (demi-tons)
    Color axis;          ///< lignes qui portent un sens (notes permises)
    Color input;
    Color initial;
    Color current;
    Color zone;          ///< zones (zone libre de la correction)
    Color border;        ///< filet de la bulle d'information

    static Theme dark() {
        return {{30, 30, 30, 255},    {239, 239, 239, 255}, {156, 156, 156, 255}, {48, 48, 48, 255},
                {71, 71, 71, 255},    {156, 156, 156, 255}, {23, 87, 172, 255},   {51, 140, 237, 255},
                {51, 140, 237, 36},   {255, 255, 255, 26}};
    }
    static Theme light() {
        return {{255, 255, 255, 255}, {25, 25, 25, 255},    {102, 102, 102, 255}, {231, 231, 231, 255},
                {194, 194, 194, 255}, {140, 140, 140, 255}, {132, 185, 243, 255}, {37, 125, 224, 255},
                {37, 125, 224, 28},   {11, 11, 11, 26}};
    }
};

}  // namespace kbve::viz
