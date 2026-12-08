/*
KB Voice Engine - banc de test du filtre OBS
Copyright (C) 2026 KB Voice Engine contributors

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

// Banc de la couche OBS : charge le vrai module dans le moteur d'OBS, sans interface, rejoue les gestes de la fenêtre
// des réglages (liste des presets, curseurs, boutons, bouton « Défauts », export et import) comme le fait OBS, et
// vérifie l'état après chaque geste : libellés, boutons grisés ou absents, valeurs, fichier des presets personnels.
//
// Usage : kbve-obs-harness <module.dll> <dossier data du module> <dossier de configuration de test, vide>
// Le moteur d'OBS (obs.dll) doit être dans le PATH ; la configuration de l'utilisateur n'est jamais touchée.
// Compilation et lancement : voir README.md à côté.

#include <callback/proc.h>
#include <obs.h>
#include <obs-module.h>
#include <util/platform.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX  // min et max de windows.h casseraient std::max des en-têtes du moteur
#include <windows.h>
#endif

#include "kbve/Presets.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

int checks = 0, failures = 0;
std::string configDir;
obs_source_t *filter = nullptr;
obs_properties_t *props = nullptr;  // la fenêtre telle qu'OBS l'a construite en dernier

void check(bool ok, const char *what)
{
	++checks;
	if (!ok) {
		++failures;
		std::printf("    ÉCHEC : %s\n", what);
	}
}

obs_data_t *settings()
{
	return obs_source_get_settings(filter);
}

std::string getString(const char *key)
{
	obs_data_t *s = settings();
	std::string v = obs_data_get_string(s, key);
	obs_data_release(s);
	return v;
}

double getDouble(const char *key)
{
	obs_data_t *s = settings();
	const double v = obs_data_get_double(s, key);
	obs_data_release(s);
	return v;
}

/// Libellé de la valeur `value` dans la liste des presets de `p` ; "" si elle n'y est pas.
std::string listLabel(obs_properties_t *p, const std::string &value)
{
	obs_property_t *list = obs_properties_get(p, "preset");
	const std::size_t count = list ? obs_property_list_item_count(list) : 0;
	for (std::size_t i = 0; i < count; ++i)
		if (value == obs_property_list_item_string(list, i))
			return obs_property_list_item_name(list, i);
	return "";
}

/// Ce que fait OBS quand le module lui demande de redessiner : relire la description de la fenêtre.
void redraw()
{
	if (props)
		obs_properties_destroy(props);
	props = obs_source_properties(filter);
}

std::string button(const char *name)
{
	obs_property_t *p = obs_properties_get(props, name);
	if (!p)
		return "(absent)";
	return std::string("[") + obs_property_description(p) + "]" + (obs_property_enabled(p) ? "" : " grisé");
}

bool buttonEnabled(const char *name)
{
	obs_property_t *p = obs_properties_get(props, name);
	return p && obs_property_enabled(p);
}

/// Preset personnel `name` dans le fichier : valeur de « pitch.shift », NAN s'il n'y est pas.
double fileShift(const std::string &name)
{
	const std::string path = configDir + "/kb-voice-engine/presets.json";
	obs_data_t *file = obs_data_create_from_json_file(path.c_str());
	double v = NAN;
	obs_data_array_t *list = file ? obs_data_get_array(file, "presets") : nullptr;
	for (std::size_t i = 0; list && i < obs_data_array_count(list); ++i) {
		obs_data_t *item = obs_data_array_item(list, i);
		if (name == obs_data_get_string(item, "name")) {
			obs_data_t *values = obs_data_get_obj(item, "params");
			v = obs_data_get_double(values, "pitch.shift");
			obs_data_release(values);
		}
		obs_data_release(item);
	}
	obs_data_array_release(list);
	obs_data_release(file);
	return v;
}

void show(const char *step)
{
	redraw();
	const std::string current = getString("preset");
	const std::string label = listLabel(props, current);
	std::printf("%s\n    preset « %s » (%s), hauteur %.2f\n    %s  %s  %s  %s\n", step, label.c_str(), current.c_str(),
		    getDouble("pitch.shift"), button("revert_preset").c_str(), button("save_preset").c_str(),
		    button("delete_preset").c_str(), button("create_preset").c_str());
	check(!label.empty(), "le preset choisi est dans la liste (sinon OBS se rabat sur la première entrée)");
}

// --- Gestes, comme les fait la fenêtre d'OBS ---

void moveSlider(const char *id, double v)
{
	obs_data_t *s = settings();
	obs_data_set_double(s, id, v);
	obs_data_release(s);
	obs_source_update(filter, nullptr);
}

void typeName(const char *name)
{
	obs_data_t *s = settings();
	obs_data_set_string(s, "preset_name", name);
	obs_data_release(s);
	obs_source_update(filter, nullptr);
}

/// Choix dans la liste, dans l'ordre exact d'OBS (WidgetInfo::ControlChanged) : la valeur change, les
/// réglages sont transmis au filtre, PUIS le rappel de la liste est appelé ; s'il demande un redessin simple,
/// OBS redessine avec la liste DÉJÀ construite (la valeur choisie doit y être). La mise à jour différée d'OBS
/// (500 ms) peut se perdre au redessin : le filtre doit avoir chargé le preset dès la première transmission.
void choose(const char *id)
{
	obs_data_t *s = settings();
	obs_data_set_string(s, "preset", id);
	obs_source_update(filter, nullptr);
	check(getString("loaded_preset") == getString("preset"), "preset chargé dès la transmission au filtre (le moteur suit)");
	const bool simpleRedraw = obs_property_modified(obs_properties_get(props, "preset"), s);
	obs_data_release(s);
	if (simpleRedraw)
		check(!listLabel(props, getString("preset")).empty(), "redessin simple : la valeur est dans l'ancienne liste");
}

/// Clic sur un bouton de la fenêtre actuelle. Un bouton grisé ne peut pas être cliqué.
void click(const char *name)
{
	obs_property_t *p = obs_properties_get(props, name);
	check(p && obs_property_enabled(p), "le bouton cliqué existe et n'est pas grisé");
	if (!p || !obs_property_enabled(p))
		return;
	const bool simpleRedraw = obs_property_button_clicked(p, filter);
	check(!simpleRedraw, "un bouton ne demande jamais de redessin simple (il réutiliserait l'ancienne liste)");
}

/// « Régler » / « Replier » d'un module (accordéon de la fenêtre), puis redessin comme le fait OBS.
void toggleModule(const char *module)
{
	click((std::string("open.") + module).c_str());
	redraw();
}

bool present(const char *name)
{
	return obs_properties_get(props, name) != nullptr;
}

bool visible(const char *name)
{
	obs_property_t *p = obs_properties_get(props, name);
	return p && obs_property_visible(p);
}

/// Case « Mode avancé », comme la fenêtre d'OBS : réglages transmis, rappel de la case (qui change la fenêtre
/// actuelle et demande un redessin simple), puis relecture complète.
void setAdvanced(bool on)
{
	obs_data_t *s = settings();
	obs_data_set_bool(s, "advanced", on);
	obs_source_update(filter, nullptr);
	const bool simpleRedraw = obs_property_modified(obs_properties_get(props, "advanced"), s);
	obs_data_release(s);
	check(simpleRedraw && visible("pitch.enabled") == on && visible("create_preset") == on,
	      "rappel de la case : modules et création de presets affichés ou masqués dans la fenêtre actuelle");
	redraw();
}

} // namespace

int main(int argc, char **argv)
{
	if (argc < 4) {
		std::printf("Usage : kbve-obs-harness <module> <data> <configuration de test>\n");
		return 2;
	}
	configDir = argv[3];
#ifdef _WIN32
	// libobs charge les modules sans suivre le PATH (dossier du programme et dossiers déclarés seulement) :
	// les dépendances du module (Qt, API de l'interface) sont cherchées à côté d'obs.dll, comme dans OBS.
	wchar_t obsDll[MAX_PATH];
	if (GetModuleFileNameW(GetModuleHandleW(L"obs.dll"), obsDll, MAX_PATH) > 0) {
		std::wstring dir(obsDll);
		dir.resize(dir.find_last_of(L"\\/"));
		AddDllDirectory(dir.c_str());
	}
#endif
	if (!obs_startup("fr-FR", argv[3], nullptr))
		return std::printf("obs_startup a échoué\n"), 1;
	obs_audio_info ai{48000, SPEAKERS_STEREO};  // la fréquence par défaut d'OBS
	if (!obs_reset_audio(&ai))
		return std::printf("obs_reset_audio a échoué\n"), 1;
	// libobs tire le nom du module de son chemin en ne coupant qu'aux « / » : écrit avec des « \ », le nom serait le
	// chemin entier, et le filtre rangerait ses presets dans un sous-dossier de ce nom.
	std::string modulePath = argv[1];
	for (char &ch : modulePath)
		if (ch == '\\')
			ch = '/';
	obs_module_t *module = nullptr;
	if (obs_open_module(&module, modulePath.c_str(), argv[2]) != MODULE_SUCCESS || !obs_init_module(module))
		return std::printf("module non chargé\n"), 1;

	// Chaque preset d'usine a sa description (ce qu'on entend) et sa famille, traduites.
	{
		bool described = true;
		for (const auto &p : kbve::presets::factoryPresets()) {
			const char *text = nullptr;
			described = described && obs_module_get_locale_string(module, (std::string("Preset.Desc.") + p.id).c_str(), &text) &&
				    text && *text;
			described = described && obs_module_get_locale_string(module, (std::string("Preset.Category.") + p.category).c_str(), &text);
		}
		check(described && kbve::presets::factoryPresets().size() == 30,
		      "les 30 presets d'usine ont une description et une famille traduites");
	}

	filter = obs_source_create_private("kb_voice_engine_filter", "banc", nullptr);
	show("1. Filtre neuf");
	check(getString("preset") == "klubbot_original" && !buttonEnabled("revert_preset"), "KlubBot Original, rien à annuler");
	check(button("save_preset") == "(absent)" && button("delete_preset") == "(absent)", "preset d'usine : ni enregistrer ni supprimer");

	// Liste par familles : titres grisés (non choisissables), presets d'usine sous leur famille.
	{
		obs_property_t *list = obs_properties_get(props, "preset");
		std::size_t robots = 0, radio = 0, demon = 0, user = 0;
		bool headingsDisabled = true;
		for (std::size_t i = 0; i < obs_property_list_item_count(list); ++i) {
			const std::string value = obs_property_list_item_string(list, i);
			if (value.rfind("category:", 0) == 0)
				headingsDisabled = headingsDisabled && obs_property_list_item_disabled(list, i);
			if (value == "category:robots") robots = i + 1;
			if (value == "category:radio") radio = i + 1;
			if (value == "demon") demon = i + 1;
			if (value == "category:user") user = i + 1;
		}
		std::size_t parole = 0, clean = 0;
		for (std::size_t i = 0; i < obs_property_list_item_count(list); ++i) {
			const std::string value = obs_property_list_item_string(list, i);
			if (value == "category:parole") parole = i + 1;
			if (value == "clean_speech") clean = i + 1;
		}
		check(parole == 1 && clean == 2 && robots > clean && radio > robots && demon > radio && headingsDisabled,
		      "liste : Parole (Clean Speech) d'abord, puis les familles dans l'ordre, titres grisés, Démon après Radio");
		check(user == 0, "pas de titre « Mes presets » sans preset perso");
		check(listLabel(props, "category:radio").find("Radio") != std::string::npos, "titre de famille traduit");
		// Textes du moteur (data/engine) lus avec ceux d'OBS : noms des presets d'usine traduits, libellés des réglages ;
		// noms des modules en anglais dans toutes les langues (ils viennent du cœur).
		check(listLabel(props, "geant") == "Géant" && listLabel(props, "fete_foraine") == "Fête foraine",
		      "noms des presets d'usine pris dans les textes du moteur");
		const auto description = [](const char *id) {
			obs_property_t *p = obs_properties_get(props, id);
			const char *d = p ? obs_property_description(p) : nullptr;
			return std::string(d ? d : "");
		};
		check(description("quick.intensity") == "Intensité" && description("quick_frame") == "Réglages rapides",
		      "libellés des réglages pris dans les textes du moteur");
		check(description("ringmod.enabled") == "Ring Modulator" && description("pitch.enabled") == "Pitch & Correction" &&
			      description("correction.enabled") == "Correction de hauteur",
		      "noms des modules en anglais (la correction reste un réglage traduit)");
	}

	// Mode simple par défaut : le preset et les réglages rapides ; modules et création de presets masqués.
	check(visible("quick.intensity") && visible("quick.pitch") && visible("quick.volume") && visible("advanced"),
	      "mode simple : réglages rapides et case du mode avancé");
	check(!visible("pitch.enabled") && !visible("ringmod.enabled") && !visible("create_preset") && !visible("preset_name"),
	      "mode simple : modules et création de presets masqués");
	check(getDouble("quick.intensity") == 100.0 && getDouble("quick.pitch") == 0.0 && getDouble("quick.volume") == 0.0,
	      "réglages rapides neutres par défaut");
	// Réglages rapides : gardés au changement de preset, et ils ne rendent pas le preset « modifié ».
	moveSlider("quick.intensity", 40.0);
	moveSlider("quick.pitch", 2.0);
	choose("roger_roger");
	show("1a. Réglages rapides, puis Roger Roger");
	check(getDouble("quick.intensity") == 40.0 && getDouble("quick.pitch") == 2.0 && !buttonEnabled("revert_preset"),
	      "réglages rapides gardés, preset non modifié");
	check(std::fabs(getDouble("pitch.shift") - 4.0) < 1e-9, "transposition du preset intacte (le décalage s'ajoute au moteur)");
	moveSlider("quick.intensity", 100.0);
	moveSlider("quick.pitch", 0.0);
	choose("klubbot_original");
	setAdvanced(true);
	show("1b. Mode avancé");
	check(visible("delay.enabled") && !obs_data_get_bool(settings(), "delay.enabled"), "écho : sa carte, coupé par défaut");
	check(visible("reverb.enabled") && !obs_data_get_bool(settings(), "reverb.enabled"), "réverbération : sa carte, coupée par défaut");
	check(!listLabel(props, "category:lieux").empty() && !listLabel(props, "cathedrale").empty() && !listLabel(props, "fete_foraine").empty(),
	      "famille Lieux, Cathédrale et Fête foraine dans la liste");
	{
		const std::string label = listLabel(props, "echo_montagne");
		check(!label.empty(), "preset Écho de montagne dans la liste");
	}

	// Accordéon : modules repliés au départ, la case du titre toujours là ; un seul module ouvert à la fois.
	check(present("pitch.enabled") && present("ringmod.enabled") && !present("pitch.shift") && !present("ringmod.track"),
	      "accordéon : modules repliés, cases des titres présentes");
	check(button("open.pitch").find("Régler") != std::string::npos, "module replié : bouton Régler");
	toggleModule("pitch");
	show("1b. Régler la hauteur");
	check(present("pitch.shift") && !present("ringmod.track") && button("open.pitch").find("Replier") != std::string::npos,
	      "hauteur ouverte (Replier), les autres repliés");
	toggleModule("ringmod");
	show("1c. Régler le modulateur en anneau");
	check(present("ringmod.track") && !present("pitch.shift"), "modulateur ouvert, hauteur repliée d'elle-même");
	toggleModule("ringmod");
	show("1d. Replier le modulateur");
	check(!present("ringmod.track") && !present("pitch.shift"), "tout replié");
	{
		obs_data_t *s = settings();
		obs_data_set_bool(s, "ringmod.enabled", false);
		obs_data_release(s);
		obs_source_update(filter, nullptr);
	}
	show("1e. Modulateur coupé, replié");
	check(!present("ringmod.track") && getString("preset") == "klubbot_original" && buttonEnabled("revert_preset"),
	      "module coupé sans le déplier : retouche du preset");
	{
		obs_data_t *s = settings();
		obs_data_set_bool(s, "ringmod.enabled", true);
		obs_data_release(s);
		obs_source_update(filter, nullptr);
	}
	show("1f. Modulateur réactivé, toujours replié");
	check(!buttonEnabled("revert_preset") && !present("ringmod.track"), "plus rien de modifié, toujours replié");

	choose("roger_roger");
	show("2. Choix de Roger Roger");
	check(std::fabs(getDouble("pitch.shift") - 4.0) < 1e-9 && !buttonEnabled("revert_preset"), "valeurs de Roger Roger, non modifié");

	moveSlider("pitch.shift", 3.66);
	show("3. Curseur de hauteur à 3,66");
	check(listLabel(props, "roger_roger").find("modifi") != std::string::npos, "la liste marque Roger Roger « modifié »");
	check(buttonEnabled("revert_preset") && button("save_preset") == "(absent)", "annuler actif ; preset d'usine non enregistrable");

	typeName("Roger");
	click("create_preset");
	show("4. Nom « Roger » + Créer le preset");
	check(getString("preset") == "user:Roger" && fileShift("Roger") == 3.66, "preset personnel Roger créé avec 3,66 et choisi");
	check(!buttonEnabled("revert_preset") && !buttonEnabled("save_preset"), "rien de modifié après création");
	check(getString("preset_name").empty(), "champ du nom vidé");
	click("create_preset");  // double clic : le champ est vide, rien ne se passe
	check(getString("preset") == "user:Roger" && std::isnan(fileShift("Roger (2)")), "double clic sans nom : aucun effet");

	moveSlider("pitch.shift", 2.0);
	show("5. Retouche à 2,00");
	check(buttonEnabled("save_preset") && buttonEnabled("revert_preset"), "enregistrer et annuler actifs");
	click("save_preset");
	show("   puis Enregistrer les modifications");
	check(fileShift("Roger") == 2.0 && !buttonEnabled("save_preset"), "Roger enregistré à 2,00, plus rien de modifié");

	typeName("Roger");
	click("create_preset");
	show("6. Créer à nouveau sous « Roger »");
	check(getString("preset") == "user:Roger (2)" && fileShift("Roger") == 2.0, "nom pris : « Roger (2) », Roger intact");

	moveSlider("pitch.shift", 1.0);
	choose("klubbot_original");
	show("7. Retouche à 1,00 puis choix de KlubBot Original");
	check(fileShift("Réglages précédents") == 1.0, "retouche gardée dans « Réglages précédents »");
	check(std::fabs(getDouble("pitch.shift") - 4.44) < 1e-9, "valeurs de KlubBot Original");

	moveSlider("pitch.shift", 5.0);
	redraw();
	click("revert_preset");
	show("8. Retouche à 5,00 puis Annuler les modifications");
	check(std::fabs(getDouble("pitch.shift") - 4.44) < 1e-9 && fileShift("Réglages précédents") == 5.0, "retour à 4,44 ; 5,00 gardé");

	choose("user:Roger (2)");
	show("9. Choix de Roger (2)");
	click("delete_preset");
	show("   premier clic sur Supprimer");
	check(button("delete_preset").find("nouveau") != std::string::npos && fileShift("Roger (2)") == 2.0, "demande confirmation, rien supprimé");
	click("delete_preset");
	show("   second clic");
	check(std::isnan(fileShift("Roger (2)")) && fileShift("Roger") == 2.0, "Roger (2) supprimé, Roger intact");
	check(getString("preset") == "klubbot_original" && std::fabs(getDouble("pitch.shift") - 2.0) < 1e-9, "le son ne change pas");
	check(listLabel(props, "klubbot_original").find("modifi") != std::string::npos, "KlubBot Original marqué modifié");

	// Réouverture d'OBS : le filtre est recréé avec ses réglages enregistrés, retouches comprises.
	obs_data_t *saved = settings();
	obs_source_release(filter);
	filter = obs_source_create_private("kb_voice_engine_filter", "banc", saved);
	obs_data_release(saved);
	show("10. Filtre recréé (redémarrage d'OBS)");
	check(std::fabs(getDouble("pitch.shift") - 2.0) < 1e-9 && buttonEnabled("revert_preset"), "retouches conservées, toujours modifié");

	// Filtre enregistré par une version sans réglages exposés : valeurs de son preset.
	obs_data_t *old = obs_data_create();
	obs_data_set_string(old, "preset", "roger_roger");
	obs_data_set_bool(old, "pitch", true);
	obs_source_release(filter);
	filter = obs_source_create_private("kb_voice_engine_filter", "banc", old);
	obs_data_release(old);
	show("11. Ancien filtre (preset seul)");
	check(std::fabs(getDouble("pitch.shift") - 4.0) < 1e-9 && getString("loaded_preset") == "roger_roger", "valeurs de Roger Roger chargées");

	// Preset personnel choisi puis supprimé hors de la fenêtre (fichier modifié) : il reste dans la liste.
	choose("user:Roger");
	show("12. Choix de Roger");
	{
		const std::string path = configDir + "/kb-voice-engine/presets.json";
		obs_data_t *file = obs_data_create_from_json_file(path.c_str());
		obs_data_array_t *list = obs_data_get_array(file, "presets");
		for (std::size_t i = obs_data_array_count(list); i-- > 0;) {
			obs_data_t *item = obs_data_array_item(list, i);
			if (std::string("Roger") == obs_data_get_string(item, "name"))
				obs_data_array_erase(list, i);
			obs_data_release(item);
		}
		obs_data_save_json(file, path.c_str());
		obs_data_array_release(list);
		obs_data_release(file);
	}
	show("    puis Roger retiré du fichier");
	check(listLabel(props, "user:Roger").find("introuvable") != std::string::npos, "Roger reste listé, signalé introuvable");
	check(std::fabs(getDouble("pitch.shift") - 2.0) < 1e-9 && getString("preset") == "user:Roger", "le son ne change pas");

	// Réglages sans effet grisés, avec une bulle d'aide qui dit pourquoi.
	const auto enabled = [](const char *name) {
		obs_property_t *p = obs_properties_get(props, name);
		return p && obs_property_enabled(p);
	};
	choose("roger_roger");
	toggleModule("ringmod");
	show("13. Roger Roger : porteuse qui suit la voix");
	check(!enabled("ringmod.frequency") && enabled("ringmod.track"), "Porteuse grisée, porteuse suiveuse active");
	const char *help = obs_property_long_description(obs_properties_get(props, "ringmod.frequency"));
	check(help && std::strstr(help, "suit la voix"), "bulle d'aide de Porteuse");
	moveSlider("ringmod.track", 0.0);
	show("    porteuse suiveuse à 0");
	check(enabled("ringmod.frequency"), "Porteuse active");
	moveSlider("band.peakDb", 0.0);
	toggleModule("band");
	show("    gain de la résonance à 0 dB");
	check(!enabled("band.peakHz") && !enabled("band.peakQ") && enabled("band.peakDb"), "fréquence et finesse grisées");
	{
		obs_data_t *s = settings();
		obs_data_set_int(s, "correction.monotone", 45);
		obs_data_release(s);
		obs_source_update(filter, nullptr);
	}
	toggleModule("correction");
	show("    mode monocorde");
	check(!enabled("correction.note.4") && !enabled("correction.snapMax") && !enabled("correction.intonation") &&
		      enabled("correction.amount") && enabled("correction.smoothing"),
	      "notes, accroche, intonation grisées ; force et lissage actifs");

	// Filtre enregistré sur un preset d'usine qui n'existe plus (renommé ou retiré) : il reste listé.
	{
		obs_data_t *s = settings();
		obs_data_set_string(s, "preset", "preset_retire");
		obs_data_set_string(s, "loaded_preset", "preset_retire");
		obs_data_set_double(s, "pitch.shift", 7.0);
		obs_data_release(s);
		obs_source_update(filter, nullptr);
	}
	show("14. Preset d'usine disparu");
	check(listLabel(props, "preset_retire").find("introuvable") != std::string::npos, "listé, signalé introuvable");
	check(std::fabs(getDouble("pitch.shift") - 7.0) < 1e-9, "le son ne change pas");

	// Clean Speech : compression classique, coupe-bas, de-esser ; réglages de la compression classique grisés
	// quand le taux vaut 1 (sans effet), gain de compensation toujours actif.
	setAdvanced(true);
	choose("clean_speech");
	show("15. Clean Speech");
	{
		obs_data_t *s = settings();
		check(obs_data_get_bool(s, "deesser.enabled") && obs_data_get_bool(s, "compressor.enabled") &&
			      !obs_data_get_bool(s, "pitch.enabled") && std::fabs(obs_data_get_double(s, "compressor.ratio") - 2.5) < 1e-9 &&
			      std::fabs(obs_data_get_double(s, "compressor.amount")) < 1e-9,
		      "valeurs de Clean Speech : compression 2,5:1 sans nivellement, de-esser, pas de hauteur");
		obs_data_release(s);
	}
	check(visible("deesser.enabled"), "groupe De-esser affiché en mode avancé");
	toggleModule("deesser");
	check(present("deesser.frequency") && present("deesser.threshold") && present("deesser.range"), "réglages du de-esser");
	toggleModule("compressor");
	check(enabled("compressor.threshold") && enabled("compressor.attack") && enabled("compressor.makeup"),
	      "compression classique active (taux 2,5)");
	moveSlider("compressor.ratio", 1.0);
	show("    taux à 1");
	check(!enabled("compressor.threshold") && !enabled("compressor.attack") && !enabled("compressor.release") &&
		      enabled("compressor.makeup") && enabled("compressor.ratio"),
	      "seuil, attaque, retour grisés ; taux et compensation actifs");
	check(buttonEnabled("export_preset") && present("import_presets"), "export et import en mode avancé");

	// Export et import par les appels du filtre (ceux des boutons, sans la fenêtre de choix de fichier).
	proc_handler_t *ph = obs_source_get_proc_handler(filter);
	const auto exportTo = [&](const std::string &path, bool all) {
		calldata_t cd;
		calldata_init(&cd);
		calldata_set_string(&cd, "path", path.c_str());
		calldata_set_bool(&cd, "all", all);
		const bool ok = proc_handler_call(ph, "kbve_export_presets", &cd) && calldata_bool(&cd, "ok");
		calldata_free(&cd);
		return ok;
	};
	const auto importFrom = [&](const std::string &path, std::string &message) {
		calldata_t cd;
		calldata_init(&cd);
		calldata_set_string(&cd, "path", path.c_str());
		long long imported = -1;
		if (proc_handler_call(ph, "kbve_import_presets", &cd)) {
			imported = calldata_int(&cd, "imported");
			const char *m = calldata_string(&cd, "message");
			message = m ? m : "";
		}
		calldata_free(&cd);
		return imported;
	};
	const auto readFile = [](const std::string &path) {
		char *raw = os_quick_read_utf8_file(path.c_str());
		std::string text = raw ? raw : "";
		bfree(raw);
		return text;
	};
	const auto count = [](const std::string &text, const std::string &part) {
		std::size_t n = 0;
		for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1))
			++n;
		return n;
	};
	const std::string one = configDir + "/un.kbvoice";
	check(exportTo(one, false), "16. export du preset en cours");
	{
		const std::string text = readFile(one);
		check(text.find("\"format\": \"kb-voice-engine.presets\"") != std::string::npos &&
			      text.find("\"name\": \"Clean Speech\"") != std::string::npos &&
			      text.find("\"compressor.ratio\": 1,") != std::string::npos && count(text, "\"name\":") == 1,
		      "fichier : format, nom, réglages actuels (taux retouché à 1), un seul preset");
	}
	std::string message;
	check(importFrom(one, message) == 1, "17. import : un preset ajouté");
	show("    après l'import");
	check(listLabel(props, "user:Clean Speech").find("perso") != std::string::npos, "« Clean Speech (perso) » dans la liste");
	check(importFrom(one, message) == 1 && message.find("Clean Speech (2)") != std::string::npos &&
		      message.find("remplac") != std::string::npos,
	      "réimport : « Clean Speech (2) », rien de remplacé, et le compte rendu le dit");
	choose("roger_roger");  // le même preset rechoisi ne recharge rien : on passe par un autre
	choose("clean_speech");
	check(std::fabs(getDouble("compressor.ratio") - 2.5) < 1e-9, "le preset d'usine Clean Speech n'a pas changé");
	// Un fichier qui porte le nom d'un preset d'usine : il devient un preset personnel, l'usine ne bouge pas.
	{
		const std::string path = configDir + "/usine.kbvoice";
		const std::string text = "{\"format\": \"kb-voice-engine.presets\", \"version\": 1, \"presets\": [{\"name\": "
					 "\"KlubBot Original\", \"params\": {\"pitch.shift\": -3, \"inconnu.reglage\": 2}}]}";
		os_quick_write_utf8_file(path.c_str(), text.c_str(), text.size(), false);
		check(importFrom(path, message) == 1 && message.find("inconnus") != std::string::npos &&
			      message.find("incomplets") != std::string::npos,
		      "import d'un « KlubBot Original » : ajouté, réglage inconnu et réglages absents signalés");
		check(std::fabs(fileShift("KlubBot Original") + 3.0) < 1e-9, "il est dans les presets personnels");
		choose("klubbot_original");
		check(std::fabs(getDouble("pitch.shift") - 4.44) < 1e-9, "le preset d'usine KlubBot Original n'a pas changé");
	}
	// Tous les presets personnels dans un fichier, puis relus.
	const std::string all = configDir + "/tous.kbvoice";
	check(exportTo(all, true), "18. export de tous les presets personnels");
	{
		obs_data_t *file = obs_data_create_from_json_file((configDir + "/kb-voice-engine/presets.json").c_str());
		obs_data_array_t *list = obs_data_get_array(file, "presets");
		check(count(readFile(all), "\"name\":") == obs_data_array_count(list), "autant de presets que dans « Mes presets »");
		obs_data_array_release(list);
		obs_data_release(file);
	}
	// Fichiers refusés : rien n'est ajouté, le compte rendu dit pourquoi.
	{
		const std::string bad = configDir + "/mauvais.kbvoice", newer = configDir + "/futur.kbvoice";
		const std::string notJson = "ce n'est pas du JSON";
		const std::string future = "{\"format\": \"kb-voice-engine.presets\", \"version\": 9, \"presets\": []}";
		os_quick_write_utf8_file(bad.c_str(), notJson.c_str(), notJson.size(), false);
		os_quick_write_utf8_file(newer.c_str(), future.c_str(), future.size(), false);
		check(importFrom(bad, message) == 0 && message.find("JSON") != std::string::npos, "19. fichier illisible refusé");
		check(importFrom(newer, message) == 0 && message.find("récente") != std::string::npos, "version plus récente refusée");
		check(importFrom(configDir + "/absent.kbvoice", message) == 0 && message.find("Impossible de lire") != std::string::npos,
		      "fichier absent : impossible de lire");
	}

	// 20. « Réglages précédents » : un échange, jamais une perte (version 0.2.2).
	{
		const char *text = nullptr;
		obs_module_get_locale_string(module, "Preset.Backup", &text);
		const std::string backupName = text ? text : "";
		const std::string backupId = "user:" + backupName;
		choose("roger_roger");
		moveSlider("pitch.shift", 1.5); // R1
		choose("lutin");
		check(std::fabs(fileShift(backupName) - 1.5) < 1e-9, "20. les retouches de Roger sont mises de côté (R1)");
		moveSlider("pitch.shift", -3.0); // R2
		choose(backupId.c_str());
		show("20. « Réglages précédents » choisi avec des retouches en cours");
		check(std::fabs(getDouble("pitch.shift") - 1.5) < 1e-9, "les réglages mis de côté reviennent (R1)");
		check(std::fabs(fileShift(backupName) + 3.0) < 1e-9, "les retouches en cours sont mises de côté à leur tour (R2)");
		check(!buttonEnabled("revert_preset"), "rien n'est marqué modifié");
		moveSlider("pitch.shift", 0.25); // R3, retouche de la sauvegarde elle-même
		redraw();
		click("revert_preset");
		show("    puis Annuler sur la sauvegarde retouchée");
		check(std::fabs(getDouble("pitch.shift") - 1.5) < 1e-9, "Annuler rend les valeurs chargées (R1), pas le fichier");
		check(std::fabs(fileShift(backupName) - 0.25) < 1e-9, "la retouche abandonnée est mise de côté (R3)");

		// Bouton « Défauts » d'OBS : réglages effacés puis mise à jour.
		choose("lutin");
		moveSlider("pitch.shift", 2.0); // R4
		{
			obs_data_t *s = settings();
			obs_data_clear(s);
			obs_data_release(s);
			obs_source_update(filter, nullptr);
		}
		show("21. Bouton « Défauts » d'OBS");
		check(getString("loaded_preset") == kbve::presets::kDefaultPresetId &&
			      std::fabs(getDouble("pitch.shift") - 4.44) < 1e-9,
		      "le preset par défaut est chargé");
		check(std::fabs(fileShift(backupName) - 2.0) < 1e-9, "les retouches effacées sont mises de côté (R4), pas les défauts");
	}
	// 22. Valeurs explicites : un filtre neuf épingle son preset ; un filtre d'une version précédente (sans `preset`
	// écrit) est épinglé sur son preset chargé ; un aller-retour JSON des réglages garde tout.
	{
		obs_data_t *s = settings();
		check(obs_data_has_user_value(s, "preset") && obs_data_has_user_value(s, "loaded_preset"),
		      "22. preset et preset chargé sont des valeurs explicites");
		obs_data_release(s);
		obs_data_t *old = obs_data_create();
		obs_data_set_string(old, "loaded_preset", "lutin");
		obs_data_set_double(old, "pitch.shift", 6.5);
		obs_source_t *previous = obs_source_create_private("kb_voice_engine_filter", "ancien", old);
		obs_data_release(old);
		obs_data_t *ps = obs_source_get_settings(previous);
		check(obs_data_has_user_value(ps, "preset") && std::string(obs_data_get_string(ps, "preset")) == "lutin" &&
			      std::fabs(obs_data_get_double(ps, "pitch.shift") - 6.5) < 1e-9,
		      "filtre d'une version précédente : épinglé sur son preset chargé, réglages gardés");
		// Aller-retour JSON (enregistrement de la collection de scènes, puis relecture).
		const std::string json = obs_data_get_json(ps);
		obs_data_release(ps);
		obs_source_release(previous);
		obs_data_t *reloaded = obs_data_create_from_json(json.c_str());
		obs_source_t *again = obs_source_create_private("kb_voice_engine_filter", "relu", reloaded);
		obs_data_release(reloaded);
		obs_data_t *as = obs_source_get_settings(again);
		check(std::string(obs_data_get_string(as, "preset")) == "lutin" && std::string(obs_data_get_string(as, "loaded_preset")) == "lutin" &&
			      std::fabs(obs_data_get_double(as, "pitch.shift") - 6.5) < 1e-9,
		      "aller-retour JSON : preset, preset chargé et réglages identiques");
		obs_data_release(as);
		obs_source_release(again);
	}
	// 23. Import de 300 presets : une seule lecture et une seule écriture du fichier (rapide), noms uniques, rien de perdu.
	{
		const std::string path = configDir + "/trois-cents.kbvoice";
		std::string text = "{\"format\": \"kb-voice-engine.presets\", \"version\": 1, \"presets\": [";
		for (int k = 0; k < 300; ++k)
			text += std::string(k ? "," : "") + "{\"name\": \"Lot " + std::to_string(k % 150) + "\", \"params\": {\"pitch.shift\": " +
				std::to_string(k % 24 - 12) + "}}";
		text += "]}";
		os_quick_write_utf8_file(path.c_str(), text.c_str(), text.size(), false);
		obs_data_t *file = obs_data_create_from_json_file((configDir + "/kb-voice-engine/presets.json").c_str());
		obs_data_array_t *list = obs_data_get_array(file, "presets");
		const std::size_t before = obs_data_array_count(list);
		obs_data_array_release(list);
		obs_data_release(file);
		const std::uint64_t started = os_gettime_ns();
		std::string message;
		const long long imported = importFrom(path, message);
		const double seconds = static_cast<double>(os_gettime_ns() - started) * 1e-9;
		file = obs_data_create_from_json_file((configDir + "/kb-voice-engine/presets.json").c_str());
		list = obs_data_get_array(file, "presets");
		const std::size_t after = obs_data_array_count(list);
		obs_data_array_release(list);
		obs_data_release(file);
		std::printf("23. import de 300 presets : %.3f s\n", seconds);
		check(imported == 300 && after == before + 300, "23. les 300 presets sont ajoutés (doublons renommés)");
		check(seconds < 2.0, "en moins de 2 s (une seule lecture et une seule écriture)");
		check(std::fabs(fileShift("Lot 7 (2)") - (157 % 24 - 12)) < 1e-9, "un nom pris deux fois reçoit « (2) »");
	}
	// 24. Fichier des presets gardé en mémoire : changer de preset ne relit pas un fichier de 300 presets ; modifié par
	// un autre programme (une autre instance d'OBS), il est relu.
	{
		const std::string path = configDir + "/kb-voice-engine/presets.json";
		redraw();
		const std::uint64_t started = os_gettime_ns();
		for (int k = 0; k < 40; ++k) {
			choose(k % 2 ? "user:Lot 3" : "lutin");
			redraw();
		}
		const double ms = static_cast<double>(os_gettime_ns() - started) * 1e-6 / 40.0;
		std::printf("24. changement de preset et fenêtre redessinée, 300 presets personnels : %.2f ms\n", ms);
		obs_data_t *file = obs_data_create_from_json_file(path.c_str());
		obs_data_array_t *list = obs_data_get_array(file, "presets");
		obs_data_t *item = obs_data_create();
		obs_data_t *values = obs_data_create();
		obs_data_set_string(item, "name", "Ailleurs");
		obs_data_set_double(values, "pitch.shift", 3.5);
		obs_data_set_obj(item, "params", values);
		obs_data_array_push_back(list, item);
		obs_data_release(values);
		obs_data_release(item);
		obs_data_save_json(file, path.c_str());
		obs_data_array_release(list);
		obs_data_release(file);
		redraw();
		check(!listLabel(props, "user:Ailleurs").empty(), "24. un preset ajouté au fichier par un autre programme apparaît dans la liste");
		choose("user:Ailleurs");
		check(std::fabs(getDouble("pitch.shift") - 3.5) < 1e-9, "il se charge avec ses réglages");
	}

	obs_properties_destroy(props);
	obs_source_release(filter);
	obs_shutdown();
	std::printf("\n%s (%d vérifications, %d échec(s))\n", failures ? "ÉCHEC" : "Tout est bon", checks, failures);
	return failures ? 1 : 0;
}
