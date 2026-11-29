/*
KB Voice Engine - filtre audio OBS
Copyright (C) 2026 KB Voice Engine contributors

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#pragma once

#include <QString>

/// Textes des boutons « Régler » / « Replier » des modules, tels que la fenêtre du filtre les affiche.
struct ModuleButtonTexts {
	QString open, close;         ///< libellés
	QString openHelp, closeHelp; ///< bulles d'aide
};

/// Fenêtre du filtre : le bouton « Régler / Replier » de chaque module passe dans la ligne du titre de son groupe,
/// à droite, centré verticalement sur la case et le nom du module. Il reste actif quand le module est coupé (case
/// décochée) : on peut toujours ouvrir ou replier ses réglages. Sans effet hors de l'interface d'OBS.
void installModuleHeaders(const ModuleButtonTexts &texts);
void removeModuleHeaders();
