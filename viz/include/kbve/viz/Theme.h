#pragma once
#include "kbve/viz/Canvas.h"

namespace kbve::viz {

/// Couleurs des vues, en thème sombre ou clair. La surface est celle de l'hôte (fond de son panneau).
///
/// Les courbes d'un module ont toujours les mêmes rôles :
/// - l'entrée (voix d'origine, ou voix qui entre dans le module), en gris neutre : la référence ;
/// - le preset enregistré : une trace bleue, plus large ;
/// - le réglage en cours (« actuel ») : un trait fin bleu clair, posé par-dessus. Tant que rien n'est retouché,
///   il court dans la trace du preset ; il en sort dès qu'un réglage bouge. Bleu et bleu clair sont écartés en
///   clarté (écart perçu 28, contre 17 pour deux bleus voisins) : on les distingue même superposés.
///
/// Lisibilité quand tout se chevauche :
/// - les zones (zone libre…) et les silhouettes (allure de la voix) sont d'un gris neutre translucide : elles ne
///   prennent jamais la teinte d'une courbe, qui resterait sinon noyée dedans ;
/// - le trait actuel et l'entrée sont bordés d'un liseré de la couleur du fond : là où ils croisent une autre
///   courbe ou une ligne, ils s'en détachent.
///
/// Une seule couleur d'état : le vert du voyant « En direct ». Les autres états sont gris.
struct Theme {
    Color surface;
    Color ink;           ///< texte principal, valeurs
    Color inkSecondary;  ///< libellés, graduations, descriptions
    Color grid;          ///< lignes de fond principales
    Color axis;          ///< lignes qui portent un sens (0 dB, notes permises, axes)
    Color input;
    Color initial;
    Color current;
    Color zone;          ///< zones et silhouettes, neutres
    Color border;        ///< filets (séparateurs, bulle d'information)
    Color live;          ///< voyant « En direct »
    Color warning;       ///< alerte (niveau proche de 0 dB), toujours accompagnée d'un libellé

    static constexpr float kHalo = 3.0f;  ///< largeur ajoutée par le liseré autour d'un trait

    static Theme dark() {
        return {{30, 30, 30, 255},    {239, 239, 239, 255}, {156, 156, 156, 255}, {48, 48, 48, 255},
                {71, 71, 71, 255},    {156, 156, 156, 255}, {47, 111, 220, 255},  {111, 211, 255, 255},
                {255, 255, 255, 16},  {255, 255, 255, 26},  {83, 197, 86, 255},   {240, 170, 60, 255}};
    }
    static Theme light() {
        return {{255, 255, 255, 255}, {25, 25, 25, 255},    {102, 102, 102, 255}, {231, 231, 231, 255},
                {194, 194, 194, 255}, {140, 140, 140, 255}, {132, 185, 243, 255}, {31, 111, 224, 255},
                {0, 0, 0, 14},        {11, 11, 11, 26},     {10, 140, 35, 255},   {190, 110, 0, 255}};
    }
};

}  // namespace kbve::viz
