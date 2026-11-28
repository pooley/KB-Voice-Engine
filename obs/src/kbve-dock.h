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

#include <obs.h>

/// Ajoute à OBS le panneau « KB Voice Engine » (menu Docks) : la vue d'un module, en direct, pour le filtre
/// choisi. Sans effet si OBS tourne sans interface (banc de test).
void registerVoiceEngineDock();

/// Au déchargement du module.
void unregisterVoiceEngineDock();

/// Le panneau existe (OBS avec interface) : le filtre peut proposer de l'afficher.
bool voiceEngineDockAvailable();

/// Affiche le panneau, réglé sur le filtre `filter` (fil de l'interface).
void showVoiceEngineDock(obs_source_t *filter);
