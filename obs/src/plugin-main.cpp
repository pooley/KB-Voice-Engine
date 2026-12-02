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
#include <util/text-lookup.h>

#include <cstring>
#include <string>

#include "kbve-accordion.h"
#include "kbve-dock.h"
#include "kbve-filter.h"
#include "plugin-support.h"

OBS_DECLARE_MODULE()

// Textes : ceux de la fenêtre d'OBS (data/locale) et ceux du moteur, communs à tous les hôtes (data/engine, copiés
// depuis le dossier locale/ du dépôt à la compilation). Une seule table : l'anglais d'abord, puis la langue d'OBS
// par-dessus. Remplace OBS_MODULE_USE_DEFAULT_LOCALE, qui ne lit que data/locale.
lookup_t *obs_module_lookup = NULL;

const char *obs_module_text(const char *val)
{
	const char *out = val;
	text_lookup_getstr(obs_module_lookup, val, &out);
	return out;
}

bool obs_module_get_string(const char *val, const char **out)
{
	return text_lookup_getstr(obs_module_lookup, val, out);
}

/// Ajoute à la table le fichier data/engine/<locale>.ini, s'il existe.
static void addEngineTexts(const char *locale)
{
	const std::string name = std::string("engine/") + locale + ".ini";
	char *path = obs_module_file(name.c_str());
	if (!path)
		return;
	if (!obs_module_lookup)
		obs_module_lookup = text_lookup_create(path);
	else
		text_lookup_add(obs_module_lookup, path);
	bfree(path);
}

void obs_module_set_locale(const char *locale)
{
	if (obs_module_lookup)
		text_lookup_destroy(obs_module_lookup);
	obs_module_lookup = obs_module_load_locale(obs_current_module(), "en-US", locale);
	addEngineTexts("en-US");
	if (std::strcmp(locale, "en-US") != 0)
		addEngineTexts(locale);
}

void obs_module_free_locale(void)
{
	text_lookup_destroy(obs_module_lookup);
	obs_module_lookup = NULL;
}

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
