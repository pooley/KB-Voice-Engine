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

#include <obs-module.h>

#include "kbve-accordion.h"
#include "kbve-dock.h"
#include "kbve-filter.h"
#include "plugin-support.h"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

bool obs_module_load(void)
{
	registerVoiceEngineFilter();
	registerVoiceEngineDock();
	// Fenêtre du filtre : « Régler / Replier » sur la ligne du titre de chaque module.
	installModuleHeaders({QString::fromUtf8(obs_module_text("Module.Open")), QString::fromUtf8(obs_module_text("Module.Close")),
			      QString::fromUtf8(obs_module_text("Module.Open.Help")),
			      QString::fromUtf8(obs_module_text("Module.Close.Help"))});
	obs_log(LOG_INFO, "plugin chargé (version %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	removeModuleHeaders();
	unregisterVoiceEngineDock();
	obs_log(LOG_INFO, "plugin déchargé");
}
