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

// Couche OBS du moteur : un filtre audio qui fait passer le son de la source dans le moteur du cœur.
// Tout le traitement est dans le cœur (core/) ; ici, seulement le lien avec OBS :
// - réglages décrits à OBS, qui dessine lui-même leur fenêtre : le cadre des presets, puis chaque module dans
//   un groupe à cocher avec tous ses réglages (table du cœur, kbve/Parameters.h) ;
// - presets comme dans un plugin audio : choisir un preset remplit les réglages ; une retouche le marque
//   « modifié » ; on annule les modifications, on les enregistre (presets personnels seulement, ceux d'usine
//   ne changent pas), on crée un nouveau preset ou on supprime un preset personnel (fichier presets.json du
//   dossier de configuration du module) ;
// - réglages transmis du fil de l'interface au fil audio sans jamais bloquer ce dernier ;
// - fréquence et canaux de la sortie audio d'OBS, fixés pour la session (changer de fréquence
//   demande de redémarrer OBS, qui recrée alors les filtres).

#include "kbve-filter.h"

#include "kbve-dock.h"
#include "kbve-preset-files.h"

#include <sys/stat.h>
#include <sys/types.h>

#include <callback/proc.h>
#include <callback/signal.h>
#include <obs-module.h>
#include <util/platform.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "kbve/Engine.h"
#include "kbve/Parameters.h"
#include "kbve/PresetFile.h"
#include "kbve/Presets.h"
#include "kbve/util/StreamContinuity.h"
#include "plugin-support.h"

namespace {

constexpr const char *kSettingPreset = "preset";
constexpr const char *kSettingLoadedPreset = "loaded_preset";  // preset dont les valeurs ont été chargées
constexpr const char *kSettingNewName = "preset_name";         // nom du preset à créer
constexpr const char *kSettingOpenModule = "open_module";      // module déplié dans la fenêtre ("" = aucun)
constexpr const char *kSettingAdvanced = "advanced";           // mode avancé : modules et presets personnels
// Réglages rapides, par-dessus le preset (ils n'en font pas partie et restent quand on change de preset).
constexpr const char *kQuickIntensity = "quick.intensity"; // part de l'effet, en %
constexpr const char *kQuickPitch = "quick.pitch";         // décalage de hauteur, en demi-tons
constexpr const char *kQuickVolume = "quick.volume";       // volume de sortie, en dB
constexpr const char *kOpenPrefix = "open.";                   // bouton « Régler / Replier » : « open.<module> »
constexpr const char *kNotesId = "correction.notes";
constexpr const char *kMonotoneId = "correction.monotone";
constexpr const char *kUserPrefix = "user:";  // presets personnels : « user:<nom> »
constexpr const char *kCategoryPrefix = "category:"; // titres de familles dans la liste (jamais choisis)
constexpr const char *kPresetsFile = "presets.json";
// Redessin de la fenêtre après une retouche, une fois les gestes finis : il remplace tous les curseurs, et
// interromprait un curseur encore tenu ou une valeur en cours de saisie.
constexpr std::uint64_t kRedrawDelayNs = 1'500'000'000;

bool endsWith(const char *s, const char *suffix)
{
	const std::size_t n = std::strlen(s), m = std::strlen(suffix);
	return n >= m && std::strcmp(s + n - m, suffix) == 0;
}

bool isUserPreset(const std::string &id)
{
	return id.rfind(kUserPrefix, 0) == 0;
}

/// Texte traduit dont les « %s » sont remplacés, dans l'ordre, par `args`.
std::string textWith(const char *key, const std::vector<std::string> &args)
{
	std::string s = obs_module_text(key);
	std::size_t at = 0;
	for (const std::string &arg : args) {
		at = s.find("%s", at);
		if (at == std::string::npos)
			break;
		s.replace(at, 2, arg);
		at += arg.size();
	}
	return s;
}

/// Texte traduit dont « %s » est remplacé par `arg`.
std::string textWith(const char *key, const std::string &arg)
{
	return textWith(key, std::vector<std::string>{arg});
}

/// Les notes permises de la correction s'affichent en douze cases : réglages « correction.note.0 » à « .11 ».
std::string noteKey(int k)
{
	return "correction.note." + std::to_string(k);
}

// --- Réglages OBS <-> réglages du moteur ---

/// Écrit dans les réglages OBS les valeurs d'un jeu de réglages du moteur (valeurs, ou valeurs par défaut).
void writeParams(obs_data_t *settings, const kbve::EngineParams &e, bool asDefaults)
{
	for (const kbve::Parameter &p : kbve::parameters()) {
		const double v = p.get(e);
		if (std::strcmp(p.id, kNotesId) == 0) {
			const auto mask = static_cast<unsigned>(std::lround(v));
			for (int k = 0; k < 12; ++k) {
				const bool on = ((mask >> k) & 1u) != 0;
				if (asDefaults)
					obs_data_set_default_bool(settings, noteKey(k).c_str(), on);
				else
					obs_data_set_bool(settings, noteKey(k).c_str(), on);
			}
		} else if (p.kind == kbve::Parameter::Kind::Toggle) {
			if (asDefaults)
				obs_data_set_default_bool(settings, p.id, v >= 0.5);
			else
				obs_data_set_bool(settings, p.id, v >= 0.5);
		} else if (p.kind == kbve::Parameter::Kind::Integer) {
			if (asDefaults)
				obs_data_set_default_int(settings, p.id, std::llround(v));
			else
				obs_data_set_int(settings, p.id, std::llround(v));
		} else {
			if (asDefaults)
				obs_data_set_default_double(settings, p.id, v);
			else
				obs_data_set_double(settings, p.id, v);
		}
	}
}

/// Réglages du moteur d'après les réglages OBS. Les réglages non exposés sont ceux de KlubBot Original,
/// d'où dérivent tous les presets.
kbve::EngineParams readParams(obs_data_t *settings)
{
	kbve::EngineParams e = kbve::presets::klubbotOriginal();
	for (const kbve::Parameter &p : kbve::parameters()) {
		// Réglage renommé depuis : une scène enregistrée avant le renommage le porte sous son ancien nom.
		const char *key = p.id;
		if (!obs_data_has_user_value(settings, p.id))
			for (const kbve::ParameterAlias &a : kbve::kParameterAliases)
				if (std::strcmp(a.id, p.id) == 0 && obs_data_has_user_value(settings, a.oldId))
					key = a.oldId;
		double v;
		if (std::strcmp(p.id, kNotesId) == 0) {
			unsigned mask = 0;
			for (int k = 0; k < 12; ++k)
				if (obs_data_get_bool(settings, noteKey(k).c_str()))
					mask |= 1u << k;
			v = mask;
		} else if (p.kind == kbve::Parameter::Kind::Toggle) {
			v = obs_data_get_bool(settings, key) ? 1.0 : 0.0;
		} else if (p.kind == kbve::Parameter::Kind::Integer) {
			v = static_cast<double>(obs_data_get_int(settings, key));
		} else {
			v = obs_data_get_double(settings, key);
		}
		kbve::setParameter(e, p, v);
	}
	return e;
}

/// Réglages envoyés au moteur : ceux du preset (éventuellement retouchés), plus les réglages rapides.
kbve::EngineParams withQuickSettings(kbve::EngineParams e, obs_data_t *settings)
{
	const double shift = obs_data_get_double(settings, kQuickPitch);
	if (std::fabs(shift) > 1e-9) {
		if (!e.pitchEnabled) { // preset sans module de hauteur : il ne fait que transposer, formants gardés
			e.pitchEnabled = true;
			e.pitch.correctionEnabled = false;
			e.pitch.mix = 1.0;
			e.pitch.shiftSemitones = 0.0;
			e.pitch.formantFollow = 0.0;
			e.pitch.formantShiftSemitones = 0.0;
		}
		e.pitch.shiftSemitones = std::clamp(e.pitch.shiftSemitones + shift, -24.0, 24.0);
	}
	e.master.mix = std::clamp(obs_data_get_double(settings, kQuickIntensity) / 100.0, 0.0, 1.0);
	e.master.outputDb = obs_data_get_double(settings, kQuickVolume);
	return e;
}

/// Réglage qui agit sur le son avec les autres réglages actuels ; sinon il est grisé (et sa bulle dit pourquoi).
bool parameterActive(const char *id, const kbve::EngineParams &e)
{
	const kbve::CorrectionParams &c = e.pitch.correction;
	const bool monotone = c.monotoneMidi >= 0;
	const auto is = [id](const char *other) { return std::strcmp(id, other) == 0; };
	if (is("ringmod.frequency"))
		return e.ringModulator.trackRatio <= 0.0;  // porteuse suiveuse : elle suit la voix
	if (is("band.peakHz") || is("band.peakQ"))
		return e.bandFilter.peakDb != 0.0;
	if (is("band.shelfHz"))
		return e.bandFilter.shelfDb != 0.0;
	if (is("compressor.threshold") || is("compressor.attack") || is("compressor.release"))
		return e.compressor.ratio > 1.0;  // taux de 1 : pas de compression classique
	if (is("correction.intonation"))
		return !monotone;
	if (is(kNotesId) || is("correction.snapMin") || is("correction.snapMax") || is("correction.syllableGap"))
		return !monotone && c.amount > 0.0;
	return true;
}

/// Empreinte de ce qui rend des réglages actifs ou inactifs (tous les réglages de la table) : la fenêtre est
/// redessinée quand elle change.
std::vector<bool> activity(const kbve::EngineParams &e)
{
	std::vector<bool> active;
	active.reserve(kbve::parameters().size());
	for (const kbve::Parameter &p : kbve::parameters())
		active.push_back(parameterActive(p.id, e));
	return active;
}

/// Réglages égaux à l'arrondi des curseurs près : ce qui décide de « modifié ».
bool sameParams(const kbve::EngineParams &a, const kbve::EngineParams &b)
{
	return kbve::sameParameters(a, b, 1e-9);
}

// --- Presets personnels : { "presets": [ { "name": …, "params": { id: valeur, … } }, … ] } ---

std::string presetsPath()
{
	char *path = obs_module_config_path(kPresetsFile);
	std::string s = path ? path : "";
	bfree(path);
	return s;
}

/// Fichier des presets personnels (objet vide s'il n'existe pas encore). À libérer par l'appelant.
obs_data_t *loadUserPresets()
{
	const std::string path = presetsPath();
	obs_data_t *data = path.empty() ? nullptr : obs_data_create_from_json_file_safe(path.c_str(), "bak");
	return data ? data : obs_data_create();
}

/// Toute lecture-modification-écriture du fichier des presets personnels se fait sous ce verrou : boutons, sauvegarde
/// automatique, import par script, autres filtres (récursif : ces opérations s'appellent entre elles).
std::recursive_mutex g_presetsMutex;

/// Le fichier des presets personnels lu une fois, gardé tant qu'il ne change pas (date et taille ; nos propres
/// écritures l'invalident). Évite de le relire et de le décoder à chaque changement de preset, à chaque ouverture de la
/// liste. Sous g_presetsMutex.
struct UserPresetsCache {
	bool valid = false;
	bool exists = false;
	long long time = 0, size = 0;
	std::vector<kbve::NamedPreset> presets; ///< toutes les entrées, dans l'ordre du fichier
};
UserPresetsCache g_userPresetsCache;

bool saveUserPresets(obs_data_t *data)
{
	char *dir = obs_module_config_path("");
	if (dir) {
		os_mkdirs(dir);
		bfree(dir);
	}
	const std::string path = presetsPath();
	std::lock_guard<std::recursive_mutex> lock(g_presetsMutex);
	g_userPresetsCache.valid = false; // relu au prochain usage, réussi ou non
	return !path.empty() && obs_data_save_json_safe(data, path.c_str(), "tmp", "bak");
}

/// Entrée du fichier des presets personnels : un nom et les réglages de la table. À libérer par l'appelant.
obs_data_t *presetItem(const std::string &name, const kbve::EngineParams &e)
{
	obs_data_t *values = obs_data_create();
	for (const kbve::Parameter &p : kbve::parameters())
		obs_data_set_double(values, p.id, p.get(e));
	obs_data_t *item = obs_data_create();
	obs_data_set_string(item, "name", name.c_str());
	obs_data_set_obj(item, "params", values);
	obs_data_release(values);
	return item;
}

/// Réglages d'une entrée du fichier ; ceux qu'elle ne précise pas sont ceux de KlubBot Original.
kbve::EngineParams paramsOf(obs_data_t *item)
{
	kbve::EngineParams out = kbve::presets::klubbotOriginal();
	obs_data_t *values = obs_data_get_obj(item, "params");
	for (const kbve::Parameter &p : kbve::parameters())
		if (values && obs_data_has_user_value(values, p.id))
			kbve::setParameter(out, p, obs_data_get_double(values, p.id));
	obs_data_release(values);
	return out;
}

/// Toutes les entrées du fichier des presets personnels (nom et réglages), dans l'ordre. Relu seulement s'il a changé.
/// L'appelant tient g_presetsMutex tant qu'il se sert de la liste.
const std::vector<kbve::NamedPreset> &cachedUserPresets()
{
	const std::string path = presetsPath();
	struct stat st {};
	const bool exists = !path.empty() && os_stat(path.c_str(), &st) == 0;
	const long long time = exists ? static_cast<long long>(st.st_mtime) : 0;
	const long long size = exists ? static_cast<long long>(st.st_size) : 0;
	UserPresetsCache &cache = g_userPresetsCache;
	if (cache.valid && cache.exists == exists && cache.time == time && cache.size == size)
		return cache.presets;
	cache.presets.clear();
	obs_data_t *file = loadUserPresets();
	obs_data_array_t *list = obs_data_get_array(file, "presets");
	const std::size_t count = list ? obs_data_array_count(list) : 0;
	for (std::size_t i = 0; i < count; ++i) {
		obs_data_t *item = obs_data_array_item(list, i);
		cache.presets.push_back({obs_data_get_string(item, "name"), paramsOf(item)});
		obs_data_release(item);
	}
	obs_data_array_release(list);
	obs_data_release(file);
	cache.valid = true;
	cache.exists = exists;
	cache.time = time;
	cache.size = size;
	return cache.presets;
}

/// Position du preset personnel `name` dans la liste ; -1 s'il n'y est pas.
long findUserPreset(obs_data_array_t *list, const char *name)
{
	const std::size_t count = list ? obs_data_array_count(list) : 0;
	for (std::size_t i = 0; i < count; ++i) {
		obs_data_t *item = obs_data_array_item(list, i);
		const bool same = std::strcmp(obs_data_get_string(item, "name"), name) == 0;
		obs_data_release(item);
		if (same)
			return static_cast<long>(i);
	}
	return -1;
}

bool userPresetExists(const std::string &name)
{
	std::lock_guard<std::recursive_mutex> lock(g_presetsMutex);
	for (const kbve::NamedPreset &p : cachedUserPresets())
		if (p.name == name)
			return true;
	return false;
}

/// Réglages du preset `id`, d'usine ou personnel ; false s'il n'existe pas.
bool presetParams(const std::string &id, kbve::EngineParams &out)
{
	if (!isUserPreset(id)) {
		const kbve::presets::FactoryPreset *preset = kbve::presets::findPreset(id.c_str());
		if (!preset)
			return false;
		out = preset->make();
		return true;
	}
	const char *name = id.c_str() + std::strlen(kUserPrefix);
	std::lock_guard<std::recursive_mutex> lock(g_presetsMutex);
	for (const kbve::NamedPreset &p : cachedUserPresets())
		if (p.name == name) { // le premier du nom, comme dans le fichier
			out = p.params;
			return true;
		}
	return false;
}

/// Enregistre `e` comme preset personnel `name` (remplacé s'il existe) ; false si le fichier n'a pas pu être écrit.
bool storeUserPreset(const std::string &name, const kbve::EngineParams &e)
{
	std::lock_guard<std::recursive_mutex> lock(g_presetsMutex);
	obs_data_t *item = presetItem(name, e);

	obs_data_t *file = loadUserPresets();
	obs_data_array_t *list = obs_data_get_array(file, "presets");
	if (!list) {
		list = obs_data_array_create();
		obs_data_set_array(file, "presets", list);
	}
	const long index = findUserPreset(list, name.c_str());
	if (index >= 0) {
		obs_data_array_erase(list, static_cast<std::size_t>(index));
		obs_data_array_insert(list, static_cast<std::size_t>(index), item);
	} else {
		obs_data_array_push_back(list, item);
	}
	const bool saved = saveUserPresets(file);
	if (saved)
		obs_log(LOG_INFO, "preset personnel enregistré : %s", name.c_str());
	else
		obs_log(LOG_WARNING, "preset personnel non enregistré : %s", presetsPath().c_str());

	obs_data_array_release(list);
	obs_data_release(file);
	obs_data_release(item);
	return saved;
}

bool removeUserPreset(const std::string &name)
{
	std::lock_guard<std::recursive_mutex> lock(g_presetsMutex);
	obs_data_t *file = loadUserPresets();
	obs_data_array_t *list = obs_data_get_array(file, "presets");
	const long index = findUserPreset(list, name.c_str());
	bool removed = false;
	if (index >= 0) {
		obs_data_array_erase(list, static_cast<std::size_t>(index));
		removed = saveUserPresets(file);
		if (removed)
			obs_log(LOG_INFO, "preset personnel supprimé : %s", name.c_str());
	}
	obs_data_array_release(list);
	obs_data_release(file);
	return removed;
}

// --- Fichiers de presets : export, import (format et vérification dans le cœur, kbve/PresetFile.h) ---

/// Nom affiché d'un preset, d'usine ou personnel.
std::string presetDisplayName(const std::string &id)
{
	if (isUserPreset(id))
		return id.substr(std::strlen(kUserPrefix));
	if (const kbve::presets::FactoryPreset *p = kbve::presets::findPreset(id.c_str()))
		return p->name;
	return id;
}

/// Tous les presets personnels, dans l'ordre de la liste.
std::vector<kbve::NamedPreset> userPresets()
{
	std::lock_guard<std::recursive_mutex> lock(g_presetsMutex);
	std::vector<kbve::NamedPreset> out;
	for (const kbve::NamedPreset &p : cachedUserPresets())
		if (!p.name.empty())
			out.push_back(p);
	return out;
}

/// Écrit ces presets dans un fichier (format du cœur) ; false si rien n'a pu être écrit.
bool writePresetFile(const std::string &path, const std::vector<kbve::NamedPreset> &presets)
{
	if (path.empty() || presets.empty())
		return false;
	const std::string text = kbve::presetfile::write(presets);
	const bool ok = os_quick_write_utf8_file(path.c_str(), text.c_str(), text.size(), false);
	if (ok)
		obs_log(LOG_INFO, "presets exportés (%zu) : %s", presets.size(), path.c_str());
	else
		obs_log(LOG_WARNING, "presets non exportés : %s", path.c_str());
	return ok;
}

/// Clé du texte qui explique pourquoi un fichier est refusé.
const char *importErrorKey(kbve::presetfile::Error error)
{
	using E = kbve::presetfile::Error;
	switch (error) {
	case E::TooLarge:
		return "Preset.Import.Error.TooLarge";
	case E::NotJson:
		return "Preset.Import.Error.NotJson";
	case E::NewerVersion:
		return "Preset.Import.Error.Newer";
	case E::BadVersion:
		return "Preset.Import.Error.BadVersion";
	case E::NoPreset:
		return "Preset.Import.Error.NoPreset";
	case E::TooManyPresets:
		return "Preset.Import.Error.TooMany";
	case E::NotPresetFile:
	default:
		return "Preset.Import.Error.NotPresetFile";
	}
}

/// Ajoute des presets personnels en une seule lecture et une seule écriture du fichier. Un nom déjà pris reçoit « (2) »,
/// « (3) »… : aucun preset n'est remplacé. `names` reçoit les noms finaux ; false si le fichier n'a pas pu être écrit.
bool storeNewUserPresets(const std::vector<kbve::NamedPreset> &presets, std::vector<std::string> &names, bool &renamed)
{
	std::lock_guard<std::recursive_mutex> lock(g_presetsMutex);
	obs_data_t *file = loadUserPresets();
	obs_data_array_t *list = obs_data_get_array(file, "presets");
	if (!list) {
		list = obs_data_array_create();
		obs_data_set_array(file, "presets", list);
	}
	std::set<std::string> taken;
	for (std::size_t i = 0; i < obs_data_array_count(list); ++i) {
		obs_data_t *item = obs_data_array_item(list, i);
		taken.insert(obs_data_get_string(item, "name"));
		obs_data_release(item);
	}
	std::vector<std::string> added;
	for (const kbve::NamedPreset &p : presets) {
		std::string unique = p.name;
		for (int n = 2; taken.count(unique) != 0; ++n)
			unique = p.name + " (" + std::to_string(n) + ")";
		renamed = renamed || unique != p.name;
		taken.insert(unique);
		obs_data_t *item = presetItem(unique, p.params);
		obs_data_array_push_back(list, item);
		obs_data_release(item);
		added.push_back(unique);
	}
	const bool saved = saveUserPresets(file);
	if (saved)
		names = std::move(added);
	else
		obs_log(LOG_WARNING, "presets personnels non enregistrés : %s", presetsPath().c_str());
	obs_data_array_release(list);
	obs_data_release(file);
	return saved;
}

struct ImportOutcome {
	std::vector<std::string> names; ///< presets ajoutés, sous leur nom final
	std::string message;            ///< compte rendu traduit
};

/// Ajoute aux presets personnels ceux d'un fichier. Les presets d'usine ne sont jamais touchés, et un preset
/// personnel n'est jamais remplacé : un nom déjà pris reçoit « (2) », « (3) »…
ImportOutcome importPresetFile(const std::string &path)
{
	ImportOutcome out;
	const int64_t size = path.empty() ? -1 : os_get_file_size(path.c_str());
	char *raw = size >= 0 && static_cast<uint64_t>(size) <= kbve::presetfile::kMaxBytes ? os_quick_read_utf8_file(path.c_str())
											      : nullptr;
	if (size > 0 && static_cast<uint64_t>(size) > kbve::presetfile::kMaxBytes) {
		out.message = obs_module_text("Preset.Import.Error.TooLarge");
		return out;
	}
	if (!raw) {
		out.message = textWith("Preset.Import.Error.Unreadable", path);
		obs_log(LOG_WARNING, "presets non importés (illisible) : %s", path.c_str());
		return out;
	}
	const std::string text = raw;
	bfree(raw);
	const kbve::presetfile::ReadResult r = kbve::presetfile::read(text, kbve::presets::klubbotOriginal());
	if (!r.ok()) {
		out.message = obs_module_text(importErrorKey(r.error));
		obs_log(LOG_WARNING, "presets non importés (%s) : %s", importErrorKey(r.error), path.c_str());
		return out;
	}
	bool renamed = false;
	storeNewUserPresets(r.presets, out.names, renamed);
	if (out.names.empty()) {
		out.message = textWith("Preset.Import.Error.NotSaved", presetsPath());
		return out;
	}
	// Compte rendu : les presets ajoutés (les dix premiers nommés), puis ce qui a été corrigé ou ignoré.
	std::string list;
	for (std::size_t k = 0; k < out.names.size() && k < 10; ++k)
		list += (k ? ", " : "") + out.names[k];
	if (out.names.size() > 10)
		list += ", \xE2\x80\xA6";
	out.message = textWith("Preset.Import.Done", {std::to_string(out.names.size()), list});
	std::size_t counts[static_cast<int>(kbve::presetfile::Warning::Count)] = {};
	for (const kbve::presetfile::Issue &i : r.issues)
		++counts[static_cast<int>(i.kind)];
	using W = kbve::presetfile::Warning;
	const struct {
		W kind;
		const char *key;
	} notes[] = {{W::UnknownParameter, "Preset.Import.Unknown"},
		     {W::OutOfRange, "Preset.Import.Clamped"},
		     {W::NotANumber, "Preset.Import.NotNumber"},
		     {W::MissingParameters, "Preset.Import.Missing"},
		     {W::NameShortened, "Preset.Import.Cleaned"}};
	for (const auto &n : notes)
		if (counts[static_cast<int>(n.kind)] > 0)
			out.message += "\n" + textWith(n.key, std::to_string(counts[static_cast<int>(n.kind)]));
	const std::size_t skipped = counts[static_cast<int>(W::UnnamedPreset)] + counts[static_cast<int>(W::InvalidPreset)];
	if (skipped > 0)
		out.message += "\n" + textWith("Preset.Import.Skipped", std::to_string(skipped));
	if (renamed)
		out.message += "\n" + std::string(obs_module_text("Preset.Import.Renamed"));
	obs_log(LOG_INFO, "presets importés (%zu) : %s", out.names.size(), path.c_str());
	return out;
}

// --- Filtre ---

struct VoiceEngineFilter {
	obs_source_t *context = nullptr;
	// Déclaré avant le moteur, qui écrit dans sa file de mesures : détruit après lui.
	std::shared_ptr<FilterMonitor> monitor = std::make_shared<FilterMonitor>();
	kbve::Engine engine;
	int channels = 2;

	// Réglages en attente pour le fil audio. Le fil de l'interface les copie sous verrou ; le fil
	// audio ne tente le verrou que si un réglage attend, et réessaie au bloc suivant s'il est pris.
	std::mutex pendingMutex;
	kbve::EngineParams pending;
	std::atomic<bool> hasPending{false};

	// État de la fenêtre des réglages (fil de l'interface). OBS ne relit la description de la fenêtre
	// (boutons actifs, libellés, liste des presets) que si on le lui demande ; la demande part du tic
	// vidéo, hors des rappels de la fenêtre (OBS la reconstruit alors sans risque).
	// OBS appelle la mise à jour sur le fil de l'appelant (interface, scripts, obs-websocket) : cet état est protégé.
	std::mutex stateMutex;
	std::string referenceId;              ///< preset chargé
	kbve::EngineParams reference;         ///< ses valeurs au chargement (« modifié » = réglages qui en diffèrent)
	kbve::EngineParams lastParams;        ///< réglages à la dernière mise à jour (retouches perdues par « Défauts »)
	std::vector<bool> activity;           ///< réglages actifs au dernier changement (voir parameterActive)
	std::atomic<bool> modified{false};    ///< réglages retouchés depuis
	std::atomic<bool> deleteArmed{false}; ///< premier clic sur « Supprimer » fait : le suivant confirme
	std::atomic<std::uint64_t> redrawAt{0}; ///< instant (ns) du redessin demandé ; 0 = aucun

	// Interruptions du flux (fil audio) : filtre réactivé, source reprise, horodatage qui saute.
	kbve::StreamContinuity continuity;
	std::atomic<bool> resetPending{false}; ///< filtre désactivé : moteur à remettre à zéro au prochain bloc
	std::uint32_t loggedFaults = 0;        ///< remises à zéro de secours déjà signalées (fil du tic)
};

/// Demande à OBS de redessiner la fenêtre des réglages dans `delayNs`. Un redessin différé est repoussé tant que les
/// réglages bougent (un curseur qu'on tire n'est pas interrompu) ; un redessin immédiat déjà demandé ne l'est jamais.
void requestRedraw(VoiceEngineFilter *f, std::uint64_t delayNs)
{
	const std::uint64_t now = os_gettime_ns();
	if (delayNs == 0) {
		f->redrawAt.store(now);
		return;
	}
	std::uint64_t pending = f->redrawAt.load();
	while (!(pending != 0 && pending <= now) && !f->redrawAt.compare_exchange_weak(pending, now + delayNs)) {
	}
}

void filterTick(void *data, float)
{
	auto *f = static_cast<VoiceEngineFilter *>(data);
	std::uint64_t at = f->redrawAt.load();
	if (at != 0 && os_gettime_ns() >= at && f->redrawAt.compare_exchange_strong(at, 0))
		obs_source_update_properties(f->context);
	// Remise à zéro de secours dans le fil audio (sortie devenue non finie) : signalée ici, jamais depuis le fil audio.
	const std::uint32_t faults = f->engine.faults();
	if (faults != f->loggedFaults) {
		f->loggedFaults = faults;
		obs_log(LOG_WARNING, "sortie invalide : moteur remis à zéro (%u fois depuis la création du filtre)", faults);
	}
}

/// Après tout changement de réglages : preset de référence, état « modifié », redessin si l'un d'eux change.
void refreshState(VoiceEngineFilter *f, obs_data_t *settings, const kbve::EngineParams &current)
{
	std::lock_guard<std::mutex> state(f->stateMutex);
	f->lastParams = current;
	const std::string loaded = obs_data_get_string(settings, kSettingLoadedPreset);
	const bool presetChanged = loaded != f->referenceId;
	if (presetChanged) {
		f->referenceId = loaded;
		if (!presetParams(loaded, f->reference))
			f->reference = current;
		f->deleteArmed = false;
	}
	const bool modified = !sameParams(current, f->reference);
	const bool modifiedChanged = f->modified.exchange(modified) != modified;
	// Le preset en mots, pour la vue Preset du panneau : nom, famille, ce qu'on entend (presets d'usine).
	std::string name, family, description;
	if (isUserPreset(loaded)) {
		name = loaded.substr(std::strlen(kUserPrefix));
		family = obs_module_text("Preset.Category.user");
	} else if (const kbve::presets::FactoryPreset *p = kbve::presets::findPreset(loaded.c_str())) {
		name = p->name;
		family = obs_module_text((std::string("Preset.Category.") + p->category).c_str());
		description = obs_module_text(("Preset.Desc." + loaded).c_str());
	} else {
		name = loaded;
	}
	{
		std::lock_guard<std::mutex> lock(f->monitor->mutex);
		f->monitor->current = withQuickSettings(current, settings);
		f->monitor->reference = withQuickSettings(f->reference, settings);
		f->monitor->advanced = obs_data_get_bool(settings, kSettingAdvanced);
		f->monitor->presetName = name;
		f->monitor->presetFamily = family;
		f->monitor->presetDescription = description;
		f->monitor->modified = modified;
		f->monitor->quickIntensity = obs_data_get_double(settings, kQuickIntensity);
		f->monitor->quickPitch = obs_data_get_double(settings, kQuickPitch);
		f->monitor->quickVolume = obs_data_get_double(settings, kQuickVolume);
		++f->monitor->version;
	}
	std::vector<bool> active = activity(current);
	const bool activityChanged = active != f->activity;
	f->activity = std::move(active);
	if (presetChanged)
		requestRedraw(f, 0);
	else if (modifiedChanged || activityChanged || f->redrawAt.load() != 0)
		requestRedraw(f, kRedrawDelayNs);
}

/// Nom du preset de sauvegarde (traduit).
std::string backupName()
{
	return obs_module_text("Preset.Backup");
}

/// Filet de sécurité : des réglages retouchés (qui diffèrent des valeurs chargées) sont mis de côté sous « Réglages
/// précédents » avant d'être remplacés. Aucun changement de preset, voulu ou non, ne fait perdre un réglage.
void keepRetouches(VoiceEngineFilter *f, const kbve::EngineParams &current)
{
	bool retouched;
	{
		std::lock_guard<std::mutex> state(f->stateMutex);
		retouched = f->referenceId.empty() || !sameParams(current, f->reference);
	}
	if (retouched)
		storeUserPreset(backupName(), current);
}

/// Charge le preset `target` dans les réglages (repli : le preset par défaut s'il n'existe plus). Ses valeurs sont lues
/// AVANT que les retouches en cours ne soient mises de côté (`keep`) : choisir « Réglages précédents » échange donc les
/// réglages en cours et la sauvegarde, et « Annuler » sur ce preset rend bien la sauvegarde. `preset` et
/// `loaded_preset` sont des valeurs explicites : un changement futur du preset par défaut ne touche pas ce filtre.
void switchPreset(VoiceEngineFilter *f, obs_data_t *settings, std::string target, bool keep)
{
	kbve::EngineParams values;
	if (!presetParams(target, values)) {
		target = kbve::presets::kDefaultPresetId;
		values = kbve::presets::findPreset(target.c_str())->make();
	}
	if (keep && std::strcmp(obs_data_get_string(settings, kSettingLoadedPreset), "") != 0)
		keepRetouches(f, readParams(settings));
	obs_data_set_string(settings, kSettingPreset, target.c_str());
	writeParams(settings, values, false);
	obs_data_set_string(settings, kSettingLoadedPreset, target.c_str());
	{
		std::lock_guard<std::mutex> state(f->stateMutex);
		f->referenceId = target;
		f->reference = values;
	}
	f->deleteArmed = false;
	requestRedraw(f, 0);
}

/// Filtre désactivé : OBS ne l'appelle plus, son état se fige. À la réactivation, le moteur repart de zéro (dans le
/// fil audio, au premier bloc) : ni la voix d'avant ni les anciennes queues d'écho ne ressortent.
void filterEnabledChanged(void *data, calldata_t *cd)
{
	if (!calldata_bool(cd, "enabled"))
		static_cast<VoiceEngineFilter *>(data)->resetPending.store(true, std::memory_order_release);
}

/// Presets à exporter : tous les presets personnels, ou le preset en cours sous son nom, avec ses réglages actuels
/// (retouches comprises : ce qu'on entend).
std::vector<kbve::NamedPreset> presetsToExport(VoiceEngineFilter *f, bool all)
{
	if (all)
		return userPresets();
	obs_data_t *settings = obs_source_get_settings(f->context);
	std::vector<kbve::NamedPreset> out = {
		{presetDisplayName(obs_data_get_string(settings, kSettingLoadedPreset)), readParams(settings)}};
	obs_data_release(settings);
	return out;
}

void procExport(void *data, calldata_t *cd)
{
	auto *f = static_cast<VoiceEngineFilter *>(data);
	const char *path = calldata_string(cd, "path");
	calldata_set_bool(cd, "ok", path && writePresetFile(path, presetsToExport(f, calldata_bool(cd, "all"))));
}

void procImport(void *data, calldata_t *cd)
{
	auto *f = static_cast<VoiceEngineFilter *>(data);
	const char *path = calldata_string(cd, "path");
	const ImportOutcome outcome = importPresetFile(path ? path : "");
	calldata_set_int(cd, "imported", static_cast<long long>(outcome.names.size()));
	calldata_set_string(cd, "message", outcome.message.c_str());
	if (!outcome.names.empty())
		requestRedraw(f, 0); // la liste des presets les montre
}

const char *filterName(void *)
{
	return obs_module_text("KBVoiceEngine");
}

void *filterCreate(obs_data_t *settings, obs_source_t *source)
{
	// Aucune exception ne doit traverser ce rappel C (OBS planterait) : une allocation impossible donne un filtre absent.
	VoiceEngineFilter *f = nullptr;
	double sampleRate = 48000.0;
	try {
		f = new VoiceEngineFilter();
		f->context = source;

		// Filtre neuf (ou enregistré avant que les réglages ne soient exposés) : valeurs de son preset. Filtre enregistré
		// par une version qui n'écrivait pas `preset` en valeur explicite : il est épinglé sur son preset chargé.
		const std::string loaded = obs_data_get_string(settings, kSettingLoadedPreset);
		if (loaded.empty())
			switchPreset(f, settings, obs_data_get_string(settings, kSettingPreset), false);
		else if (!obs_data_has_user_value(settings, kSettingPreset))
			obs_data_set_string(settings, kSettingPreset, loaded.c_str());

		audio_t *audio = obs_get_audio();
		sampleRate = static_cast<double>(audio_output_get_sample_rate(audio));
		f->channels = static_cast<int>(audio_output_get_channels(audio));

		// Réglages de départ appliqués avant tout traitement : aucune transition au démarrage.
		f->monitor->sampleRate = sampleRate;
		f->monitor->openModule = obs_data_get_string(settings, kSettingOpenModule);
		f->monitor->channels = f->channels;
		const kbve::EngineParams params = readParams(settings);
		refreshState(f, settings, params);
		f->engine.setParams(withQuickSettings(params, settings));
		f->engine.prepare({sampleRate, AUDIO_OUTPUT_FRAMES, f->channels});
		f->engine.setPitchTelemetry(&f->monitor->pitch);
		f->engine.setInputTelemetry(&f->monitor->input);
		f->engine.setLevelTelemetry(&f->monitor->levels);
		f->engine.setLoadTelemetry(&f->monitor->load);
		f->monitor->latencySamples = f->engine.latencySamples();
	} catch (const std::exception &e) {
		obs_log(LOG_ERROR, "filtre non créé : %s", e.what());
		delete f;
		return nullptr;
	} catch (...) {
		obs_log(LOG_ERROR, "filtre non créé");
		delete f;
		return nullptr;
	}
	obs_add_tick_callback(filterTick, f);
	signal_handler_connect(obs_source_get_signal_handler(source), "enable", filterEnabledChanged, f);

	// Export et import des presets, aussi pour les scripts (et les tests) : appels « kbve_export_presets » et
	// « kbve_import_presets » du filtre.
	proc_handler_t *ph = obs_source_get_proc_handler(source);
	proc_handler_add(ph, "void kbve_export_presets(in string path, in bool all, out bool ok)", procExport, f);
	proc_handler_add(ph, "void kbve_import_presets(in string path, out int imported, out string message)", procImport,
			 f);

	obs_log(LOG_INFO, "filtre créé : %.0f Hz, %d canaux, latence %d échantillons", sampleRate, f->channels,
		f->engine.latencySamples());
	return f;
}

void filterDestroy(void *data)
{
	auto *f = static_cast<VoiceEngineFilter *>(data);
	signal_handler_disconnect(obs_source_get_signal_handler(f->context), "enable", filterEnabledChanged, f);
	obs_remove_tick_callback(filterTick, f);
	delete f;
}

void filterUpdate(void *data, obs_data_t *settings)
{
	auto *f = static_cast<VoiceEngineFilter *>(data);
	// Autre preset choisi (liste de la fenêtre, annulation d'OBS, outil externe) : ses valeurs remplacent les
	// réglages ici, avant d'aller au moteur. La fenêtre d'OBS transmet les réglages au filtre AVANT d'appeler
	// le rappel de la liste ; charger le preset dans ce rappel laissait le moteur un preset en retard.
	if (!obs_data_has_user_value(settings, kSettingLoadedPreset)) {
		// Bouton « Défauts » d'OBS : les réglages viennent d'être effacés. Les retouches d'avant (gardées à chaque mise
		// à jour) sont mises de côté, puis le preset par défaut est chargé.
		kbve::EngineParams last;
		bool known;
		{
			std::lock_guard<std::mutex> state(f->stateMutex);
			known = !f->referenceId.empty();
			last = f->lastParams;
		}
		if (known)
			keepRetouches(f, last);
		switchPreset(f, settings, kbve::presets::kDefaultPresetId, false);
	} else if (std::strcmp(obs_data_get_string(settings, kSettingPreset),
			       obs_data_get_string(settings, kSettingLoadedPreset)) != 0) {
		switchPreset(f, settings, obs_data_get_string(settings, kSettingPreset), true);
	}
	const kbve::EngineParams params = readParams(settings);
	refreshState(f, settings, params);
	{
		std::lock_guard<std::mutex> lock(f->pendingMutex);
		f->pending = withQuickSettings(params, settings);
	}
	f->hasPending.store(true, std::memory_order_release);
}

struct obs_audio_data *filterAudio(void *data, struct obs_audio_data *audio)
{
	auto *f = static_cast<VoiceEngineFilter *>(data);

	if (f->hasPending.load(std::memory_order_acquire)) {
		std::unique_lock<std::mutex> lock(f->pendingMutex, std::try_to_lock);
		if (lock.owns_lock()) {
			f->engine.setParams(f->pending);
			f->hasPending.store(false, std::memory_order_relaxed);
		}
	}

	// Flux interrompu (filtre réactivé, source reprise, horodatage qui saute) : l'état du moteur est périmé. La remise à
	// zéro n'alloue rien.
	const bool gap = f->continuity.interrupted(audio->timestamp, static_cast<int>(audio->frames), f->monitor->sampleRate);
	if (f->resetPending.exchange(false, std::memory_order_acq_rel) || gap)
		f->engine.reset();

	float *planes[MAX_AUDIO_CHANNELS];
	int count = 0;
	while (count < f->channels && count < MAX_AUDIO_CHANNELS && audio->data[count]) {
		planes[count] = reinterpret_cast<float *>(audio->data[count]);
		++count;
	}
	if (count > 0 && audio->frames > 0)
		f->engine.process(planes, count, static_cast<int>(audio->frames));
	return audio;
}

void filterDefaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, kSettingPreset, kbve::presets::kDefaultPresetId);
	obs_data_set_default_string(settings, kSettingLoadedPreset, "");
	obs_data_set_default_string(settings, kSettingNewName, "");
	obs_data_set_default_string(settings, kSettingOpenModule, "");
	obs_data_set_default_bool(settings, kSettingAdvanced, false);
	obs_data_set_default_double(settings, kQuickIntensity, 100.0);
	obs_data_set_default_double(settings, kQuickPitch, 0.0);
	obs_data_set_default_double(settings, kQuickVolume, 0.0);
	writeParams(settings, kbve::presets::findPreset(kbve::presets::kDefaultPresetId)->make(), true);
}

// --- Cadre des presets ---
// Les boutons ne demandent jamais à OBS de redessiner directement (ce redessin réutiliserait l'ancienne
// liste des presets) : ils changent les réglages, puis refreshState demande un redessin complet.

/// Autre preset choisi dans la liste : filterUpdate, appelé juste avant par OBS, en a déjà chargé les valeurs
/// (et le moteur avec) ; ici, les curseurs sont seulement redessinés pour les montrer.
bool presetModified(obs_properties_t *, obs_property_t *, obs_data_t *)
{
	return true;
}

/// « Annuler les modifications » : les valeurs enregistrées du preset choisi.
bool revertClicked(obs_properties_t *, obs_property_t *, void *data)
{
	auto *f = static_cast<VoiceEngineFilter *>(data);
	if (!f)
		return false;
	obs_data_t *settings = obs_source_get_settings(f->context);
	// Retour aux valeurs du chargement (et non au fichier : si le preset chargé est « Réglages précédents », le fichier
	// contient déjà les retouches échangées) ; les retouches abandonnées sont mises de côté, comme à tout changement.
	kbve::EngineParams reference;
	bool known;
	{
		std::lock_guard<std::mutex> state(f->stateMutex);
		known = !f->referenceId.empty();
		reference = f->reference;
	}
	if (known) {
		keepRetouches(f, readParams(settings));
		writeParams(settings, reference, false);
		f->deleteArmed = false;
		requestRedraw(f, 0);
	} else {
		switchPreset(f, settings, obs_data_get_string(settings, kSettingLoadedPreset), true);
	}
	obs_data_release(settings);
	obs_source_update(f->context, nullptr);
	return false;
}

/// « Enregistrer les modifications » : les réglages remplacent ceux du preset personnel choisi.
bool saveClicked(obs_properties_t *, obs_property_t *, void *data)
{
	auto *f = static_cast<VoiceEngineFilter *>(data);
	if (!f)
		return false;
	obs_data_t *settings = obs_source_get_settings(f->context);
	const std::string id = obs_data_get_string(settings, kSettingLoadedPreset);
	const kbve::EngineParams current = readParams(settings);
	if (isUserPreset(id) && storeUserPreset(id.substr(std::strlen(kUserPrefix)), current)) {
		std::lock_guard<std::mutex> state(f->stateMutex);
		f->reference = current; // les valeurs enregistrées sont désormais celles-ci : plus rien de modifié
	}
	f->deleteArmed = false;
	obs_data_release(settings);
	obs_source_update(f->context, nullptr);
	requestRedraw(f, 0);
	return false;
}

/// « Créer le preset avec ces réglages » : nouveau preset personnel au nom saisi (« nom (2) » si ce nom
/// est déjà pris : un preset existant n'est jamais remplacé par une création).
bool createClicked(obs_properties_t *, obs_property_t *, void *data)
{
	auto *f = static_cast<VoiceEngineFilter *>(data);
	if (!f)
		return false;
	obs_data_t *settings = obs_source_get_settings(f->context);
	std::string name = obs_data_get_string(settings, kSettingNewName);
	name.erase(0, name.find_first_not_of(" \t"));
	name.erase(name.find_last_not_of(" \t") + 1);
	if (!name.empty()) {
		std::lock_guard<std::recursive_mutex> lock(g_presetsMutex); // nom libre puis enregistrement, d'un seul tenant
		std::string unique = name;
		for (int n = 2; userPresetExists(unique); ++n)
			unique = name + " (" + std::to_string(n) + ")";
		if (storeUserPreset(unique, readParams(settings))) {
			const std::string id = kUserPrefix + unique;
			obs_data_set_string(settings, kSettingPreset, id.c_str());
			obs_data_set_string(settings, kSettingLoadedPreset, id.c_str());
			obs_data_set_string(settings, kSettingNewName, "");
		}
	}
	f->deleteArmed = false;
	obs_data_release(settings);
	obs_source_update(f->context, nullptr);
	requestRedraw(f, 0);
	return false;
}

/// « Supprimer » : un premier clic arme le bouton (son libellé demande confirmation), le second supprime
/// le preset personnel. Le son ne change pas : les réglages restent, rattachés à KlubBot Original (modifié).
bool deleteClicked(obs_properties_t *, obs_property_t *, void *data)
{
	auto *f = static_cast<VoiceEngineFilter *>(data);
	if (!f)
		return false;
	if (!f->deleteArmed.exchange(true)) {
		requestRedraw(f, 0);
		return false;
	}
	f->deleteArmed = false;
	obs_data_t *settings = obs_source_get_settings(f->context);
	const std::string id = obs_data_get_string(settings, kSettingLoadedPreset);
	if (isUserPreset(id) && removeUserPreset(id.substr(std::strlen(kUserPrefix)))) {
		const char *fallback = kbve::presets::kDefaultPresetId;
		obs_data_set_string(settings, kSettingPreset, fallback);
		obs_data_set_string(settings, kSettingLoadedPreset, fallback);
	}
	obs_data_release(settings);
	obs_source_update(f->context, nullptr);
	requestRedraw(f, 0);
	return false;
}

/// Exécute `task` après le retour du rappel en cours, sur le filtre s'il existe encore. Les fenêtres de choix de fichier
/// et de compte rendu ont leur propre boucle d'événements : ouvertes dans le rappel d'un bouton, elles laisseraient OBS
/// reconstruire la fenêtre des réglages (et libérer le bouton) pendant qu'elles sont affichées.
void laterOnFilter(VoiceEngineFilter *f, std::function<void(VoiceEngineFilter *)> task)
{
	obs_weak_source_t *weak = obs_source_get_weak_source(f->context);
	runLater([weak, task] {
		obs_source_t *source = obs_weak_source_get_source(weak);
		obs_weak_source_release(weak);
		if (!source)
			return;
		if (auto *g = static_cast<VoiceEngineFilter *>(obs_obj_get_data(source)))
			task(g);
		obs_source_release(source);
	});
}

void exportCurrent(VoiceEngineFilter *f)
{
	const std::vector<kbve::NamedPreset> presets = presetsToExport(f, false);
	const std::string path = chooseExportFile(presets.front().name);
	if (!path.empty()) {
		const bool ok = writePresetFile(path, presets);
		showPresetReport(obs_module_text("Preset.Export.Title"),
				 ok ? textWith("Preset.Export.Done", {presets.front().name, path})
				    : textWith("Preset.Export.Failed", path),
				 !ok);
	}
}

/// « Exporter ce preset… » : le preset en cours, avec ses réglages actuels, dans un fichier.
bool exportCurrentClicked(obs_properties_t *, obs_property_t *, void *data)
{
	if (auto *f = static_cast<VoiceEngineFilter *>(data))
		laterOnFilter(f, exportCurrent);
	return false;
}

void exportAll(VoiceEngineFilter *f)
{
	const std::vector<kbve::NamedPreset> presets = presetsToExport(f, true);
	if (presets.empty())
		return;
	const std::string path = chooseExportFile(obs_module_text("Preset.ExportAll.FileName"));
	if (!path.empty()) {
		const bool ok = writePresetFile(path, presets);
		showPresetReport(obs_module_text("Preset.Export.Title"),
				 ok ? textWith("Preset.ExportAll.Done", {std::to_string(presets.size()), path})
				    : textWith("Preset.Export.Failed", path),
				 !ok);
	}
}

/// « Exporter mes presets… » : tous les presets personnels dans un seul fichier (pour une autre machine).
bool exportAllClicked(obs_properties_t *, obs_property_t *, void *data)
{
	if (auto *f = static_cast<VoiceEngineFilter *>(data))
		laterOnFilter(f, exportAll);
	return false;
}

void importInto(VoiceEngineFilter *f)
{
	const std::string path = chooseImportFile();
	if (path.empty())
		return;
	const ImportOutcome outcome = importPresetFile(path);
	showPresetReport(obs_module_text("Preset.Import.Title"), outcome.message, outcome.names.empty());
	if (!outcome.names.empty())
		requestRedraw(f, 0); // la liste des presets les montre
}

/// « Importer des presets… » : ceux d'un fichier rejoignent « Mes presets » (jamais à la place d'un autre).
bool importClicked(obs_properties_t *, obs_property_t *, void *data)
{
	if (auto *f = static_cast<VoiceEngineFilter *>(data))
		laterOnFilter(f, importInto);
	return false;
}

/// Gestion des presets personnels (enregistrer, supprimer, créer, exporter, importer) : en mode avancé seulement, le
/// seul où l'on retouche les modules.
const char *const kPresetManagement[] = {"save_preset",  "delete_preset", "preset_name",   "create_preset",
					 "export_preset", "export_all",   "import_presets"};

void addPresetFrame(obs_properties_t *props, VoiceEngineFilter *f, bool advanced)
{
	obs_data_t *settings = f ? obs_source_get_settings(f->context) : nullptr;
	const std::string current = settings ? obs_data_get_string(settings, kSettingLoadedPreset) : "";
	const std::string chosen = settings ? obs_data_get_string(settings, kSettingPreset) : "";
	obs_data_release(settings);
	const bool modified = f && f->modified.load();
	const bool user = isUserPreset(current);
	const std::string userName = user ? current.substr(std::strlen(kUserPrefix)) : "";

	obs_properties_t *frame = obs_properties_create();

	// Liste : presets d'usine par famille (titre grisé, non choisissable), puis personnels ; le preset en cours porte
	// la mention « modifié ».
	obs_property_t *list = obs_properties_add_list(frame, kSettingPreset, obs_module_text("Preset"),
						       OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	const auto heading = [list](const std::string &key, const std::string &value) {
		const std::string title = "\xE2\x80\x94 " + std::string(obs_module_text(key.c_str())) + " \xE2\x80\x94";
		obs_property_list_item_disable(list, obs_property_list_add_string(list, title.c_str(), value.c_str()), true);
	};
	const std::string mark = obs_module_text("Preset.Modified");
	for (const char *category : kbve::presets::presetCategories()) {
		heading(std::string("Preset.Category.") + category, std::string(kCategoryPrefix) + category);
		for (const auto &p : kbve::presets::factoryPresets())
			if (std::strcmp(p.category, category) == 0)
				obs_property_list_add_string(list, (p.name + (modified && current == p.id ? mark : "")).c_str(), p.id);
	}
	std::size_t userCount = 0;
	{
		std::lock_guard<std::recursive_mutex> lock(g_presetsMutex);
		const std::vector<kbve::NamedPreset> &users = cachedUserPresets();
		userCount = users.size();
		if (!users.empty())
			heading("Preset.Category.user", std::string(kCategoryPrefix) + "user");
		for (const kbve::NamedPreset &p : users) {
			const std::string id = kUserPrefix + p.name;
			const std::string label =
				p.name + obs_module_text("Preset.UserSuffix") + (modified && current == id ? mark : "");
			obs_property_list_add_string(list, label.c_str(), id.c_str());
		}
	}
	// Preset choisi mais disparu (personnel supprimé ailleurs, preset d'usine renommé ou retiré d'une version) :
	// gardé dans la liste, signalé introuvable. Absent, la liste d'OBS se rabattrait d'elle-même sur sa
	// première entrée et en chargerait les valeurs par-dessus les réglages.
	bool listed = false;
	for (std::size_t i = 0; i < obs_property_list_item_count(list); ++i)
		listed = listed || chosen == obs_property_list_item_string(list, i);
	if (!listed && !chosen.empty()) {
		const std::string label = isUserPreset(chosen)
			? chosen.substr(std::strlen(kUserPrefix)) + obs_module_text("Preset.Missing")
			: chosen + obs_module_text("Preset.MissingFactory");
		obs_property_list_add_string(list, label.c_str(), chosen.c_str());
	}
	obs_property_set_modified_callback(list, presetModified);

	obs_property_t *revert =
		obs_properties_add_button(frame, "revert_preset", obs_module_text("Preset.Revert"), revertClicked);
	obs_property_set_long_description(revert, obs_module_text("Preset.Revert.Help"));
	obs_property_set_enabled(revert, modified);

	if (user) {
		obs_property_t *save = obs_properties_add_button(
			frame, "save_preset", textWith("Preset.Save", userName).c_str(), saveClicked);
		obs_property_set_long_description(save, obs_module_text("Preset.Save.Help"));
		obs_property_set_enabled(save, modified);
		const bool armed = f && f->deleteArmed.load();
		obs_property_t *remove = obs_properties_add_button(
			frame, "delete_preset",
			textWith(armed ? "Preset.DeleteConfirm" : "Preset.Delete", userName).c_str(), deleteClicked);
		obs_property_set_long_description(remove, obs_module_text("Preset.Delete.Help"));
	}

	obs_property_t *name =
		obs_properties_add_text(frame, kSettingNewName, obs_module_text("Preset.NewName"), OBS_TEXT_DEFAULT);
	obs_property_set_long_description(name, obs_module_text("Preset.NewName.Help"));
	obs_property_t *create =
		obs_properties_add_button(frame, "create_preset", obs_module_text("Preset.Create"), createClicked);
	obs_property_set_long_description(create, obs_module_text("Preset.Create.Help"));
	obs_property_t *exportOne =
		obs_properties_add_button(frame, "export_preset", obs_module_text("Preset.Export"), exportCurrentClicked);
	obs_property_set_long_description(exportOne, obs_module_text("Preset.Export.Help"));
	obs_property_t *exportAll =
		obs_properties_add_button(frame, "export_all", obs_module_text("Preset.ExportAll"), exportAllClicked);
	obs_property_set_long_description(exportAll, obs_module_text("Preset.ExportAll.Help"));
	obs_property_set_enabled(exportAll, userCount > 0);
	obs_property_t *import =
		obs_properties_add_button(frame, "import_presets", obs_module_text("Preset.Import"), importClicked);
	obs_property_set_long_description(import, obs_module_text("Preset.Import.Help"));
	for (const char *id : kPresetManagement)
		if (obs_property_t *p = obs_properties_get(frame, id))
			obs_property_set_visible(p, advanced);

	obs_properties_add_group(props, "preset_frame", obs_module_text("Preset.Frame"), OBS_GROUP_NORMAL, frame);
}

/// Réglages rapides : intensité, décalage de hauteur, volume.
void addQuickFrame(obs_properties_t *props)
{
	obs_properties_t *frame = obs_properties_create();
	obs_property_t *p = obs_properties_add_float_slider(frame, kQuickIntensity, obs_module_text("Quick.Intensity"),
							    0.0, 100.0, 1.0);
	obs_property_float_set_suffix(p, obs_module_text("Unit.Percent"));
	obs_property_set_long_description(p, obs_module_text("Quick.Intensity.Help"));
	p = obs_properties_add_float_slider(frame, kQuickPitch, obs_module_text("Quick.Pitch"), -12.0, 12.0, 0.5);
	obs_property_float_set_suffix(p, obs_module_text("Unit.Semitones"));
	obs_property_set_long_description(p, obs_module_text("Quick.Pitch.Help"));
	p = obs_properties_add_float_slider(frame, kQuickVolume, obs_module_text("Quick.Volume"), -24.0, 12.0, 0.5);
	obs_property_float_set_suffix(p, " dB");
	obs_property_set_long_description(p, obs_module_text("Quick.Volume.Help"));
	obs_properties_add_group(props, "quick_frame", obs_module_text("Quick.Frame"), OBS_GROUP_NORMAL, frame);
}

/// Mode avancé coché ou décoché : les modules et la gestion des presets personnels apparaissent ou disparaissent.
bool advancedModified(obs_properties_t *props, obs_property_t *, obs_data_t *settings)
{
	const bool advanced = obs_data_get_bool(settings, kSettingAdvanced);
	for (const kbve::Parameter &p : kbve::parameters())
		if (endsWith(p.id, ".enabled"))
			if (obs_property_t *group = obs_properties_get(props, p.id))
				obs_property_set_visible(group, advanced);
	for (const char *id : kPresetManagement)
		if (obs_property_t *p = obs_properties_get(props, id))
			obs_property_set_visible(p, advanced);
	return true;
}

/// « Régler » / « Replier » d'un module : il s'ouvre (les autres se replient), ou se replie s'il était ouvert. Le
/// panneau d'affichage passe à la vue de ce module.
bool moduleClicked(obs_properties_t *, obs_property_t *property, void *data)
{
	auto *f = static_cast<VoiceEngineFilter *>(data);
	if (!f)
		return false;
	const std::string module = std::string(obs_property_name(property)).substr(std::strlen(kOpenPrefix));
	obs_data_t *settings = obs_source_get_settings(f->context);
	const bool close = module == obs_data_get_string(settings, kSettingOpenModule);
	obs_data_set_string(settings, kSettingOpenModule, close ? "" : module.c_str());
	obs_data_release(settings);
	{
		std::lock_guard<std::mutex> lock(f->monitor->mutex);
		f->monitor->openModule = close ? "" : module;
		++f->monitor->version;
	}
	requestRedraw(f, 0);
	return false;
}

/// « Afficher le panneau » : le panneau KB Voice Engine, réglé sur ce filtre.
bool showPanelClicked(obs_properties_t *, obs_property_t *, void *data)
{
	auto *f = static_cast<VoiceEngineFilter *>(data);
	if (!f)
		return false;
	showVoiceEngineDock(f->context);
	return false;
}

// --- Réglages des modules ---

/// Suffixe affiché après la valeur d'un curseur (son unité), et pas du curseur.
void sliderUnit(const char *unit, const char *&suffix, double &step)
{
	suffix = "";
	step = 0.01;
	if (std::strcmp(unit, "dB") == 0) {
		suffix = " dB";
		step = 0.1;
	} else if (std::strcmp(unit, "Hz") == 0) {
		suffix = " Hz";
		step = 0.1;
	} else if (std::strcmp(unit, "ms") == 0) {
		suffix = " ms";
		step = 1.0;
	} else if (std::strcmp(unit, "s") == 0) {
		suffix = " s";
		step = 0.05;
	} else if (std::strcmp(unit, "st") == 0) {
		suffix = obs_module_text("Unit.Semitones");
	}
}

void describe(obs_property_t *prop, const char *id, bool active);

/// Liste des notes du mode monocorde (désactivé, ou une note de mi 1 à do 6).
void addMonotoneList(obs_properties_t *group, const kbve::Parameter &p)
{
	obs_property_t *list =
		obs_properties_add_list(group, p.id, obs_module_text(p.id), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(list, obs_module_text("Monotone.Off"), -1);
	describe(list, p.id, true);
	for (int midi = 28; midi <= 84; ++midi) {
		char label[64];
		std::snprintf(label, sizeof(label), "%s %d (%.0f Hz)",
			      obs_module_text(("Note." + std::to_string(midi % 12)).c_str()), midi / 12 - 1,
			      440.0 * std::exp2((midi - 69) / 12.0));
		obs_property_list_add_int(list, label, midi);
	}
}

/// Bulle d'aide d'un réglage, s'il en a une (« <id>.Help ») ; grisé s'il est sans effet.
void describe(obs_property_t *prop, const char *id, bool active)
{
	const char *help = nullptr;
	if (obs_module_get_string((std::string(id) + ".Help").c_str(), &help))
		obs_property_set_long_description(prop, help);
	obs_property_set_enabled(prop, active);
}

obs_properties_t *filterProperties(void *data)
{
	auto *f = static_cast<VoiceEngineFilter *>(data);
	obs_properties_t *props = obs_properties_create();
	// La fenêtre des réglages ne sait pas dessiner : la vue des modules est dans le panneau, ouvert d'ici.
	if (f && voiceEngineDockAvailable()) {
		obs_property_t *show =
			obs_properties_add_button(props, "show_panel", obs_module_text("Dock.Show"), showPanelClicked);
		obs_property_set_long_description(show, obs_module_text("Dock.Show.Help"));
	}
	kbve::EngineParams current = kbve::presets::klubbotOriginal();
	std::string open;
	bool advanced = false;
	if (f) {
		obs_data_t *settings = obs_source_get_settings(f->context);
		current = readParams(settings);
		open = obs_data_get_string(settings, kSettingOpenModule);
		advanced = obs_data_get_bool(settings, kSettingAdvanced);
		obs_data_release(settings);
	}
	// Mode simple (par défaut) : le preset et les réglages rapides. Mode avancé : en plus, chaque module.
	addPresetFrame(props, f, advanced);
	addQuickFrame(props);
	obs_property_t *mode = obs_properties_add_bool(props, kSettingAdvanced, obs_module_text("Advanced"));
	obs_property_set_long_description(mode, obs_module_text("Advanced.Help"));
	obs_property_set_modified_callback(mode, advancedModified);

	// Accordéon : un groupe à cocher par module (son réglage « .enabled »), dans l'ordre de la chaîne. La case du
	// titre montre et change l'état du module, ouvert ou replié. Un seul module est ouvert à la fois : ses
	// réglages s'affichent sous « Replier » ; les autres n'ont que « Régler ».
	obs_properties_t *group = nullptr;
	bool expanded = false;
	for (const kbve::Parameter &p : kbve::parameters()) {
		if (endsWith(p.id, ".enabled")) {
			const std::string module = kbve::moduleOf(p.id);
			expanded = module == open;
			group = obs_properties_create();
			obs_property_set_visible(
				obs_properties_add_group(props, p.id, obs_module_text(p.id), OBS_GROUP_CHECKABLE, group),
				advanced);
			obs_property_t *toggle = obs_properties_add_button(group, (kOpenPrefix + module).c_str(),
									   obs_module_text(expanded ? "Module.Close" : "Module.Open"),
									   moduleClicked);
			obs_property_set_long_description(toggle,
							  obs_module_text(expanded ? "Module.Close.Help" : "Module.Open.Help"));
			continue;
		}
		if (!group || !expanded)
			continue;
		const bool active = parameterActive(p.id, current);
		if (std::strcmp(p.id, kNotesId) == 0) {
			for (int k = 0; k < 12; ++k)
				describe(obs_properties_add_bool(group, noteKey(k).c_str(),
								 obs_module_text(("Note." + std::to_string(k)).c_str())),
					 p.id, active);
		} else if (std::strcmp(p.id, kMonotoneId) == 0) {
			addMonotoneList(group, p);
		} else if (p.kind == kbve::Parameter::Kind::Toggle) {
			describe(obs_properties_add_bool(group, p.id, obs_module_text(p.id)), p.id, active);
		} else if (p.kind == kbve::Parameter::Kind::Integer) {
			describe(obs_properties_add_int_slider(group, p.id, obs_module_text(p.id), static_cast<int>(p.min),
							       static_cast<int>(p.max), 1),
				 p.id, active);
		} else {
			const char *suffix;
			double step;
			sliderUnit(p.unit, suffix, step);
			obs_property_t *slider =
				obs_properties_add_float_slider(group, p.id, obs_module_text(p.id), p.min, p.max, step);
			obs_property_float_set_suffix(slider, suffix);
			describe(slider, p.id, active);
		}
	}
	return props;
}

} // namespace

void revertVoiceEngineFilter(obs_source_t *filter)
{
	if (!filter || std::strcmp(obs_source_get_unversioned_id(filter), kVoiceEngineFilterId) != 0)
		return;
	if (auto *f = static_cast<VoiceEngineFilter *>(obs_obj_get_data(filter)))
		revertClicked(nullptr, nullptr, f);
}

std::shared_ptr<FilterMonitor> filterMonitor(obs_source_t *filter)
{
	if (!filter || std::strcmp(obs_source_get_unversioned_id(filter), kVoiceEngineFilterId) != 0)
		return nullptr;
	auto *f = static_cast<VoiceEngineFilter *>(obs_obj_get_data(filter));
	return f ? f->monitor : nullptr;
}

void registerVoiceEngineFilter()
{
	obs_source_info info = {};
	info.id = kVoiceEngineFilterId;
	info.type = OBS_SOURCE_TYPE_FILTER;
	info.output_flags = OBS_SOURCE_AUDIO;
	info.get_name = filterName;
	info.create = filterCreate;
	info.destroy = filterDestroy;
	info.update = filterUpdate;
	info.filter_audio = filterAudio;
	info.get_defaults = filterDefaults;
	info.get_properties = filterProperties;
	obs_register_source(&info);
}
