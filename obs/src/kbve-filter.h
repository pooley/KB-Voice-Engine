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

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#include "kbve/Engine.h"
#include "kbve/Telemetry.h"

/// Identifiant du filtre auprès d'OBS (enregistré dans les collections de scènes).
inline constexpr const char *kVoiceEngineFilterId = "kb_voice_engine_filter";

/// Déclare le filtre audio « KB Voice Engine » auprès d'OBS (appelé au chargement du module).
void registerVoiceEngineFilter();

/// Texte affiché pour une clé : le nom anglais d'un module pour son interrupteur (« ringmod.enabled » → « Ring
/// Modulator », le même dans toutes les langues), sinon la traduction (obs_module_text).
const char *kbveText(const char *key);

/// Ce qu'un filtre montre au panneau d'affichage. Partagé : le panneau peut le garder un instant après la
/// suppression du filtre.
struct FilterMonitor {
	/// Mesures de hauteur, déposées par le fil audio, lues par le panneau (un seul lecteur).
	kbve::PitchTelemetry pitch;
	/// Voix d'entrée du filtre (canaux mélangés), retraitée par la vue du timbre.
	kbve::AudioTelemetry input;
	/// Niveaux d'entrée et de sortie de chaque bloc (vu-mètres de la vue Preset).
	kbve::LevelTelemetry levels;
	/// Coût de chaque bloc traité (vue Latence et CPU).
	kbve::LoadTelemetry load;
	double sampleRate = 48000.0;
	int channels = 2;
	int latencySamples = 0; ///< latence du traitement, fixée à la création du filtre

	/// Réglages en cours et valeurs enregistrées du preset, mis à jour par le fil de l'interface.
	std::mutex mutex;
	kbve::EngineParams current;
	kbve::EngineParams reference;
	std::string openModule;    ///< module déplié dans la fenêtre du filtre ("" = aucun) : le panneau suit
	bool advanced = false;     ///< mode avancé de la fenêtre du filtre (sinon : mode simple, vue Preset)
	std::string presetName;    ///< preset choisi : nom, famille et description (traduits)
	std::string presetFamily;
	std::string presetDescription;
	bool modified = false;     ///< un réglage diffère des valeurs enregistrées du preset
	double quickIntensity = 100.0, quickPitch = 0.0, quickVolume = 0.0; ///< réglages rapides
	std::uint64_t version = 0; ///< augmente à chaque changement
};

/// « Rétablir » : les valeurs enregistrées du preset choisi (les retouches sont gardées dans « Réglages
/// précédents »), comme le bouton « Annuler les modifications » de la fenêtre du filtre.
void revertVoiceEngineFilter(obs_source_t *filter);

/// Moniteur du filtre `filter` ; nullptr si ce n'est pas un filtre KB Voice Engine.
std::shared_ptr<FilterMonitor> filterMonitor(obs_source_t *filter);
