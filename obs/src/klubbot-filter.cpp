/*
KlubBot Voice Engine - filtre audio OBS
Copyright (C) 2026 KlubBot Voice Engine contributors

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
// - réglages décrits à OBS, qui dessine lui-même leur fenêtre (preset, modules actifs) ;
// - réglages transmis du fil de l'interface au fil audio sans jamais bloquer ce dernier ;
// - fréquence et canaux de la sortie audio d'OBS, fixés pour la session (changer de fréquence
//   demande de redémarrer OBS, qui recrée alors les filtres).

#include "klubbot-filter.h"

#include <obs-module.h>

#include <atomic>
#include <mutex>
#include <new>

#include "klubbot/Engine.h"
#include "klubbot/Presets.h"
#include "plugin-support.h"

namespace {

constexpr const char *kSettingPreset = "preset";
constexpr const char *kSettingPitch = "pitch";
constexpr const char *kSettingCompressor = "compressor";
constexpr const char *kSettingFilter = "filter";
constexpr const char *kSettingRingModulator = "ring_modulator";
constexpr const char *kSettingResonator = "resonator";

/// Réglages du moteur d'après les réglages OBS de la source : le preset choisi, puis les modules
/// coupés par l'utilisateur (un module coupé dans le preset le reste).
klubbot::EngineParams engineParamsFrom(obs_data_t *settings)
{
	const klubbot::presets::FactoryPreset *preset = klubbot::presets::findPreset(obs_data_get_string(settings, kSettingPreset));
	if (!preset)
		preset = &klubbot::presets::factoryPresets()[0];
	klubbot::EngineParams e = preset->make();
	e.pitchEnabled = e.pitchEnabled && obs_data_get_bool(settings, kSettingPitch);
	e.compressorEnabled = e.compressorEnabled && obs_data_get_bool(settings, kSettingCompressor);
	e.filterEnabled = e.filterEnabled && obs_data_get_bool(settings, kSettingFilter);
	e.ringModulatorEnabled = e.ringModulatorEnabled && obs_data_get_bool(settings, kSettingRingModulator);
	e.resonatorEnabled = e.resonatorEnabled && obs_data_get_bool(settings, kSettingResonator);
	return e;
}

struct KlubBotFilter {
	obs_source_t *context = nullptr;
	klubbot::Engine engine;
	int channels = 2;

	// Réglages en attente pour le fil audio. Le fil de l'interface les copie sous verrou ; le fil
	// audio ne tente le verrou que si un réglage attend, et réessaie au bloc suivant s'il est pris.
	std::mutex pendingMutex;
	klubbot::EngineParams pending;
	std::atomic<bool> hasPending{false};
};

const char *filterName(void *)
{
	return obs_module_text("KlubBotVoiceEngine");
}

void *filterCreate(obs_data_t *settings, obs_source_t *source)
{
	auto *f = new (std::nothrow) KlubBotFilter();
	if (!f)
		return nullptr;
	f->context = source;

	audio_t *audio = obs_get_audio();
	const double sampleRate = static_cast<double>(audio_output_get_sample_rate(audio));
	f->channels = static_cast<int>(audio_output_get_channels(audio));

	// Réglages de départ appliqués avant tout traitement : aucune transition au démarrage.
	f->engine.setParams(engineParamsFrom(settings));
	f->engine.prepare({sampleRate, AUDIO_OUTPUT_FRAMES, f->channels});

	obs_log(LOG_INFO, "filtre créé : %.0f Hz, %d canaux, latence %d échantillons", sampleRate, f->channels,
		f->engine.latencySamples());
	return f;
}

void filterDestroy(void *data)
{
	delete static_cast<KlubBotFilter *>(data);
}

void filterUpdate(void *data, obs_data_t *settings)
{
	auto *f = static_cast<KlubBotFilter *>(data);
	const klubbot::EngineParams params = engineParamsFrom(settings);
	{
		std::lock_guard<std::mutex> lock(f->pendingMutex);
		f->pending = params;
	}
	f->hasPending.store(true, std::memory_order_release);
}

struct obs_audio_data *filterAudio(void *data, struct obs_audio_data *audio)
{
	auto *f = static_cast<KlubBotFilter *>(data);

	if (f->hasPending.load(std::memory_order_acquire)) {
		std::unique_lock<std::mutex> lock(f->pendingMutex, std::try_to_lock);
		if (lock.owns_lock()) {
			f->engine.setParams(f->pending);
			f->hasPending.store(false, std::memory_order_relaxed);
		}
	}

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
	obs_data_set_default_string(settings, kSettingPreset, klubbot::presets::factoryPresets()[0].id);
	for (const char *module : {kSettingPitch, kSettingCompressor, kSettingFilter, kSettingRingModulator, kSettingResonator})
		obs_data_set_default_bool(settings, module, true);
}

obs_properties_t *filterProperties(void *)
{
	obs_properties_t *props = obs_properties_create();
	obs_property_t *preset = obs_properties_add_list(props, kSettingPreset, obs_module_text("Preset"),
							 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	for (const auto &p : klubbot::presets::factoryPresets())
		obs_property_list_add_string(preset, p.name, p.id);
	obs_properties_add_bool(props, kSettingPitch, obs_module_text("Pitch"));
	obs_properties_add_bool(props, kSettingCompressor, obs_module_text("Compressor"));
	obs_properties_add_bool(props, kSettingFilter, obs_module_text("Filter"));
	obs_properties_add_bool(props, kSettingRingModulator, obs_module_text("RingModulator"));
	obs_properties_add_bool(props, kSettingResonator, obs_module_text("Resonator"));
	return props;
}

} // namespace

void registerKlubBotFilter()
{
	obs_source_info info = {};
	info.id = "klubbot_voice_engine_filter";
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
