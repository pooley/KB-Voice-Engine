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

#include <functional>
#include <string>

// Fenêtres de l'export et de l'import des presets (Qt, fil de l'interface) : choix du fichier, compte rendu. Le
// format des fichiers et leur vérification sont dans le cœur (kbve/PresetFile.h) ; leur lecture et leur écriture,
// dans le filtre.

/// Fichier où exporter (nom proposé : `suggestedName`, extension .kbvoice) ; vide si l'on renonce.
std::string chooseExportFile(const std::string &suggestedName);

/// Fichier à importer ; vide si l'on renonce.
std::string chooseImportFile();

/// Compte rendu d'un export ou d'un import.
void showPresetReport(const std::string &title, const std::string &text, bool problem);

/// Exécute `task` plus tard dans le fil de l'interface, après le retour du rappel en cours.
void runLater(std::function<void()> task);
