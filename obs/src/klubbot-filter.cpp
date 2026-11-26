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

// Couche OBS du moteur : un filtre audio qui fait passer le son de la source dans la chaîne du cœur.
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

#include "klubbot/Chain.h"
#include "klubbot/Compressor.h"
#include "klubbot/Filter.h"
#include "klubbot/Pitch.h"
#include "klubbot/Presets.h"
#include "klubbot/Resonator.h"
#include "klubbot/RingModulator.h"
#include "plugin-support.h"

namespace {

constexpr const char *kSettingPreset = "preset";
constexpr const char *kSettingPitch = "pitch";
constexpr const char *kSettingCompressor = "compressor";
constexpr const char *kSettingFilter = "filter";
constexpr const char *kSettingRingModulator = "ring_modulator";
constexpr const char *kSettingResonator = "resonator";
constexpr const char *kPresetKlubBotOriginal = "klubbot_original";

/// Réglages des modules, calculés depuis les réglages OBS de la source.
struct ModuleSettings {
	klubbot::PitchParams pitch;
	klubbot::CompressorParams compressor;
	klubbot::FilterParams filter;
	klubbot::RingModulatorParams ringModulator;
	klubbot::ResonatorParams resonator;
};

/// Un module désactivé est contourné par ses propres réglages (dosage à zéro, filtre ouvert), lissés
/// sur 20 ms : l'activer ou le désactiver en direct ne fait pas de clic. Le module de hauteur garde sa
/// latence quand il est contourné : la voix ne saute pas dans le temps.
ModuleSettings moduleSettingsFrom(obs_data_t *settings)
{
	ModuleSettings s;
	// Un seul preset pour l'instant : KlubBot Original.
	s.pitch = klubbot::presets::klubbot_original::pitch();
	s.compressor = klubbot::presets::klubbot_original::compressor();
	s.filter = klubbot::presets::klubbot_original::filter();
	s.ringModulator = klubbot::presets::klubbot_original::ringModulator();
	s.resonator = klubbot::presets::klubbot_original::resonator();
	if (!obs_data_get_bool(settings, kSettingPitch))
		s.pitch.mix = 0.0;
	if (!obs_data_get_bool(settings, kSettingCompressor))
		s.compressor.amount = 0.0;
	if (!obs_data_get_bool(settings, kSettingFilter)) {
		s.filter.frequencyHz = 1.0;
		s.filter.outputDb = 0.0;
	}
	if (!obs_data_get_bool(settings, kSettingRingModulator))
		s.ringModulator.mix = 0.0;
	if (!obs_data_get_bool(settings, kSettingResonator)) {
		s.resonator.dry = 1.0;
		s.resonator.wet = 0.0;
	}
	return s;
}

struct KlubBotFilter {
	obs_source_t *context = nullptr;
	klubbot::Pitch pitch;
	klubbot::Compressor compressor;
	klubbot::Filter filter;
	klubbot::RingModulator ringModulator;
	klubbot::Resonator resonator;
	klubbot::Chain chain;
	int channels = 2;

	// Réglages en attente pour le fil audio. Le fil de l'interface les copie sous verrou ; le fil
	// audio ne tente le verrou que si un réglage attend, et réessaie au bloc suivant s'il est pris.
	std::mutex pendingMutex;
	ModuleSettings pending;
	std::atomic<bool> hasPending{false};

	void apply(const ModuleSettings &s) noexcept
	{
		pitch.setParams(s.pitch);
		compressor.setParams(s.compressor);
		filter.setParams(s.filter);
		ringModulator.setParams(s.ringModulator);
		resonator.setParams(s.resonator);
	}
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
	f->apply(moduleSettingsFrom(settings));
	f->chain.add(f->pitch);  // ordre du preset KlubBot Original
	f->chain.add(f->compressor);
	f->chain.add(f->filter);
	f->chain.add(f->ringModulator);
	f->chain.add(f->resonator);
	f->chain.prepare({sampleRate, AUDIO_OUTPUT_FRAMES, f->channels});

	obs_log(LOG_INFO, "filtre créé : %.0f Hz, %d canaux, latence %d échantillons", sampleRate, f->channels,
		f->chain.latencySamples());
	return f;
}

void filterDestroy(void *data)
{
	delete static_cast<KlubBotFilter *>(data);
}

void filterUpdate(void *data, obs_data_t *settings)
{
	auto *f = static_cast<KlubBotFilter *>(data);
	const ModuleSettings s = moduleSettingsFrom(settings);
	{
		std::lock_guard<std::mutex> lock(f->pendingMutex);
		f->pending = s;
	}
	f->hasPending.store(true, std::memory_order_release);
}

struct obs_audio_data *filterAudio(void *data, struct obs_audio_data *audio)
{
	auto *f = static_cast<KlubBotFilter *>(data);

	if (f->hasPending.load(std::memory_order_acquire)) {
		std::unique_lock<std::mutex> lock(f->pendingMutex, std::try_to_lock);
		if (lock.owns_lock()) {
			f->apply(f->pending);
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
		f->chain.process(planes, count, static_cast<int>(audio->frames));
	return audio;
}

void filterDefaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, kSettingPreset, kPresetKlubBotOriginal);
	for (const char *module : {kSettingPitch, kSettingCompressor, kSettingFilter, kSettingRingModulator, kSettingResonator})
		obs_data_set_default_bool(settings, module, true);
}

obs_properties_t *filterProperties(void *)
{
	obs_properties_t *props = obs_properties_create();
	obs_property_t *preset = obs_properties_add_list(props, kSettingPreset, obs_module_text("Preset"),
							 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(preset, obs_module_text("Preset.KlubBotOriginal"), kPresetKlubBotOriginal);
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
