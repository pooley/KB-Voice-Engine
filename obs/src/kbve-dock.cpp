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

// Panneau « KB Voice Engine » : la vue d'un module du filtre choisi, en direct.
// - Les vues elles-mêmes (ce qu'elles calculent et dessinent) sont dans viz/, sans Qt ni OBS : le futur
//   plugin autonome les reprendra. Ici, seulement le lien avec OBS : liste des filtres, lecture de leurs
//   mesures et de leurs réglages, et une surface de dessin Qt (qt-canvas).
// - Tout se passe sur le fil de l'interface, au rythme d'une minuterie : le fil audio ne fait que déposer
//   ses mesures dans une file, sans jamais attendre le panneau.

#include "kbve-dock.h"

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <QComboBox>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "kbve-filter.h"
#include "kbve/viz/PerformanceView.h"
#include "kbve/viz/PitchView.h"
#include "kbve/viz/PresetView.h"
#include "kbve/viz/ModuleViews.h"
#include "kbve/viz/ShadowChain.h"
#include "kbve/viz/SpectrumView.h"
#include "plugin-support.h"
#include "qt-canvas.h"

namespace {

constexpr const char *kDockId = "kb_voice_engine_dock";
constexpr int kFrameMs = 33;         // une trentaine d'images par seconde
constexpr int kMeterFrameMs = 66;    // vues Preset et Latence et CPU (niveaux, charge) : une quinzaine d'images par seconde
constexpr int kDescribeMs = 1000;    // description pour les lecteurs d'écran : au plus une fois par seconde
constexpr int kScanEveryFrames = 30; // liste des filtres relue chaque seconde

kbve::viz::FrameLabels frameLabels()
{
	kbve::viz::FrameLabels l;
	l.input = obs_module_text("Viz.Legend.Input");
	l.preset = obs_module_text("Viz.Legend.Preset");
	l.current = obs_module_text("Viz.Legend.Current");
	l.live = obs_module_text("Viz.State.Live");
	l.paused = obs_module_text("Viz.State.Paused");
	l.noSignal = obs_module_text("Viz.State.NoSignal");
	l.inactive = obs_module_text("Viz.State.Inactive");
	l.noSignalHint = obs_module_text("Viz.NoSignalHint");
	return l;
}

kbve::viz::PitchLabels pitchLabels()
{
	kbve::viz::PitchLabels l;
	l.frame = frameLabels();
	l.allowed = obs_module_text("Viz.Allowed");
	l.freeZone = obs_module_text("Viz.FreeZone");
	l.mean = obs_module_text("Viz.Mean");
	l.colon = obs_module_text("Viz.Colon");
	l.unvoiced = obs_module_text("Viz.Unvoiced");
	l.cents = obs_module_text("Viz.Cents");
	l.semitones = obs_module_text("Viz.Semitones");
	l.seconds = obs_module_text("Viz.Seconds");
	l.off = obs_module_text("Viz.Metric.CorrectionOff");
	l.percent = obs_module_text("Viz.Percent");
	l.decimal = obs_module_text("Viz.Decimal")[0];
	l.shift = obs_module_text("Viz.Metric.Shift");
	l.notes = obs_module_text("Viz.Metric.Notes");
	l.allNotes = obs_module_text("Viz.Metric.AllNotes");
	l.monotone = obs_module_text("Viz.Metric.Monotone");
	l.correction = obs_module_text("Viz.Metric.Correction");
	l.intonation = obs_module_text("Viz.Metric.Intonation");
	l.amount = obs_module_text("Viz.Metric.Amount");
	l.notesText = obs_module_text("Viz.Text.Notes");
	l.monotoneText = obs_module_text("Viz.Text.Monotone");
	l.keepText = obs_module_text("Viz.Text.Keep");
	l.moduleOff = obs_module_text("Viz.Text.Off");
	l.explainShift = obs_module_text("Viz.Explain.Shift");
	l.explainNotes = obs_module_text("Viz.Explain.Notes");
	l.explainAllNotes = obs_module_text("Viz.Explain.AllNotes");
	l.explainZone = obs_module_text("Viz.Explain.Zone");
	l.explainSnap = obs_module_text("Viz.Explain.Snap");
	l.explainSmoothing = obs_module_text("Viz.Explain.Smoothing");
	l.explainMonotone = obs_module_text("Viz.Explain.Monotone");
	l.explainMonotoneOff = obs_module_text("Viz.Explain.MonotoneOff");
	l.explainIntonation = obs_module_text("Viz.Explain.Intonation");
	l.explainSyllable = obs_module_text("Viz.Explain.Syllable");
	l.explainSyllableOff = obs_module_text("Viz.Explain.SyllableOff");
	l.explainAmount = obs_module_text("Viz.Explain.Amount");
	l.explainModuleOn = obs_module_text("Viz.Explain.ModuleOn");
	l.explainModuleOff = obs_module_text("Viz.Explain.ModuleOff");
	l.explainCorrectionOn = obs_module_text("Viz.Explain.CorrectionOn");
	l.explainCorrectionOff = obs_module_text("Viz.Explain.CorrectionOff");
	for (int k = 0; k < 12; ++k)
		l.noteNames[k] = obs_module_text(("Note." + std::to_string(k)).c_str());
	return l;
}

const char *parameterName(const char *id)
{
	return obs_module_text(id);
}

kbve::viz::PresetLabels presetLabels()
{
	kbve::viz::PresetLabels l;
	l.frame = frameLabels();
	l.chain = obs_module_text("PresetView.Chain");
	l.levels = obs_module_text("PresetView.Levels");
	l.input = obs_module_text("PresetView.Input");
	l.output = obs_module_text("PresetView.Output");
	l.modified = obs_module_text("PresetView.Modified");
	l.revert = obs_module_text("PresetView.Revert");
	l.retouched = obs_module_text("PresetView.Retouched");
	l.noModule = obs_module_text("PresetView.NoModule");
	l.filterOff = obs_module_text("PresetView.FilterOff");
	l.nearClip = obs_module_text("PresetView.NearClip");
	l.quick = obs_module_text("PresetView.Quick");
	l.intensity = obs_module_text("PresetView.Intensity");
	l.pitchOffset = obs_module_text("PresetView.PitchOffset");
	l.volume = obs_module_text("PresetView.Volume");
	l.semitones = obs_module_text("PresetView.Semitones");
	l.allNotes = obs_module_text("PresetView.AllNotes");
	l.intonation = obs_module_text("PresetView.Intonation");
	l.formants = obs_module_text("PresetView.Formants");
	l.percent = obs_module_text("Viz.Percent");
	l.colon = obs_module_text("Viz.Colon");
	l.decimal = obs_module_text("Viz.Decimal")[0];
	l.parameterName = parameterName;
	for (int k = 0; k < 12; ++k)
		l.noteNames[k] = obs_module_text(("Note." + std::to_string(k)).c_str());
	return l;
}

kbve::viz::ViewLabels viewLabels()
{
	kbve::viz::ViewLabels l;
	l.frame = frameLabels();
	l.colon = obs_module_text("Viz.Colon");
	l.on = obs_module_text("Viz.On");
	l.off = obs_module_text("Viz.Off");
	l.semitones = obs_module_text("Viz.Semitones");
	l.percent = obs_module_text("Viz.Percent");
	l.decimal = obs_module_text("Viz.Decimal")[0];
	l.moduleOff = obs_module_text("Chain.ModuleOff");
	l.parameterName = parameterName;
	for (int r = 0; r < 4; ++r) {
		l.regionNames[r] = obs_module_text(("Spectrum.Region." + std::to_string(r)).c_str());
		l.regionWords[r] = obs_module_text(("Spectrum.Word." + std::to_string(r)).c_str());
	}
	l.gap = obs_module_text("Chain.Metric.Gap");
	l.maxReduction = obs_module_text("Chain.Metric.MaxReduction");
	l.gain = obs_module_text("Chain.Metric.Gain");
	l.amount = obs_module_text("Chain.Metric.Amount");
	l.leveling = obs_module_text("Chain.Metric.Leveling");
	l.cutoff = obs_module_text("Chain.Metric.Cutoff");
	l.band = obs_module_text("Chain.Metric.Band");
	l.frequency = obs_module_text("Chain.Metric.Frequency");
	l.harmonics = obs_module_text("Chain.Metric.Harmonics");
	l.odd = obs_module_text("Chain.Metric.Odd");
	l.all = obs_module_text("Chain.Metric.All");
	l.ringing = obs_module_text("Chain.Metric.Ringing");
	l.carrier = obs_module_text("Chain.Metric.Carrier");
	l.follows = obs_module_text("Chain.Metric.Follows");
	l.drive = obs_module_text("Chain.Metric.Drive");
	l.threshold = obs_module_text("Chain.Metric.Threshold");
	l.inCurve = obs_module_text("Chain.Metric.InCurve");
	l.rate = obs_module_text("Chain.Metric.Rate");
	l.resolution = obs_module_text("Chain.Metric.Resolution");
	l.bits = obs_module_text("Chain.Metric.Bits");
	l.time = obs_module_text("Chain.Metric.Time");
	l.repeats = obs_module_text("Chain.Metric.Repeats");
	l.level = obs_module_text("Chain.Metric.Level");
	l.size = obs_module_text("Chain.Metric.Size");
	l.decay = obs_module_text("Chain.Metric.Decay");
	l.brightness = obs_module_text("Spectrum.Brightness");
	l.sibilance = obs_module_text("Chain.Metric.Sibilance");
	l.deesserText = obs_module_text("Chain.Text.DeEsser");
	l.sibilanceEffect = obs_module_text("Chain.Effect.Sibilance");
	l.compressorText = obs_module_text("Chain.Text.Compressor");
	l.lowCutText = obs_module_text("Chain.Text.LowCut");
	l.bandText = obs_module_text("Chain.Text.Band");
	l.resonatorText = obs_module_text("Chain.Text.Resonator");
	l.ringTrackText = obs_module_text("Chain.Text.RingTrack");
	l.ringFixedText = obs_module_text("Chain.Text.RingFixed");
	l.saturatorText = obs_module_text("Chain.Text.Saturator");
	l.asymmetric = obs_module_text("Chain.Asymmetric");
	l.crushText = obs_module_text("Chain.Text.Crush");
	l.timbreVsInput = obs_module_text("Chain.Text.TimbreVsInput");
	l.timbreVsPreset = obs_module_text("Chain.Text.TimbreVsPreset");
	l.echoText = obs_module_text("Chain.Text.Echo");
	l.pingPongText = obs_module_text("Chain.Text.PingPong");
	l.reverbText = obs_module_text("Chain.Text.Reverb");
	l.brightnessEffect = obs_module_text("Spectrum.Effect");
	l.gapEffect = obs_module_text("Chain.Effect.Gap");
	l.ringingEffect = obs_module_text("Chain.Effect.Ringing");
	l.shareEffect = obs_module_text("Chain.Effect.Share");
	l.repeatsEffect = obs_module_text("Chain.Effect.Repeats");
	l.decayEffect = obs_module_text("Chain.Effect.Reverb");
	l.unchanged = obs_module_text("Chain.Unchanged");
	l.equalized = obs_module_text("Spectrum.Equalized");
	l.noEffect = obs_module_text("Chain.NoEffect");
	l.inputAxis = obs_module_text("Chain.InputAxis");
	l.outputAxis = obs_module_text("Chain.OutputAxis");
	l.gainLane = obs_module_text("Chain.GainLane");
	l.laneVoice = obs_module_text("Chain.LaneVoice");
	l.laneCarrier = obs_module_text("Chain.LaneCarrier");
	l.laneProduct = obs_module_text("Chain.LaneProduct");
	return l;
}

/// Textes de la vue Latence et CPU.
kbve::viz::PerformanceLabels performanceLabels()
{
	kbve::viz::PerformanceLabels l;
	l.frame = frameLabels();
	l.latency = obs_module_text("Perf.Latency");
	l.processing = obs_module_text("Perf.Processing");
	l.exact = obs_module_text("Perf.Exact");
	l.samplesAt = obs_module_text("Perf.SamplesAt");
	l.host = obs_module_text("Perf.Host");
	l.blocks = obs_module_text("Perf.Blocks");
	l.measured = obs_module_text("Perf.Measured");
	l.setting = obs_module_text("Perf.Setting");
	l.syncOffset = obs_module_text("Perf.SyncOffset");
	l.buffering = obs_module_text("Perf.Buffering");
	l.bufferingFixed = obs_module_text("Perf.BufferingFixed");
	l.bufferingDynamic = obs_module_text("Perf.BufferingDynamic");
	l.notPublished = obs_module_text("Perf.NotPublished");
	l.compensate = obs_module_text("Perf.Compensate");
	l.cpu = obs_module_text("Perf.Cpu");
	l.thisFilter = obs_module_text("Perf.ThisFilter");
	l.average = obs_module_text("Perf.Average");
	l.peak = obs_module_text("Perf.Peak");
	l.perBlock = obs_module_text("Perf.PerBlock");
	l.cpuNote = obs_module_text("Perf.CpuNote");
	l.waiting = obs_module_text("Perf.Waiting");
	l.colon = obs_module_text("Viz.Colon");
	l.decimal = obs_module_text("Viz.Decimal")[0];
	return l;
}

/// Zone de tracé : dessine la vue choisie, et lui transmet le pointeur pour sa bulle d'information. Les vues des
/// modules et du timbre lisent toutes la même chaîne d'ombre, qui ne calcule que si l'une d'elles est à l'écran.
class ViewWidget final : public QWidget {
public:
	explicit ViewWidget(QWidget *parent)
		: QWidget(parent),
		  pitchLabels_(pitchLabels()),
		  viewLabels_(viewLabels()),
		  presetLabels_(presetLabels()),
		  performanceLabels_(performanceLabels())
	{
		setMouseTracking(true);
		setFocusPolicy(Qt::StrongFocus); // pastilles de la vue Preset au clavier
		setAccessibleName(QString::fromUtf8(obs_module_text("Dock.Title")));
		setMinimumSize(240, 150);
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
		// Vues proposées, dans l'ordre de la liste « Vue » : Preset, puis chaque module qui a une vue, dans l'ordre de la
		// chaîne (registre des modules : un module ajouté apparaît ici de lui-même), puis le timbre de toute la chaîne,
		// la latence et le CPU. Chaque vue est nommée par le réglage de son module (« compressor.enabled »…).
		slots_.push_back({Kind::Preset, "Dock.View.Preset", "", "", nullptr});
		for (const kbve::ModuleInfo &m : kbve::kModules) {
			if (std::strcmp(m.id, "pitch") == 0) {
				slots_.push_back({Kind::Pitch, "pitch.enabled", "pitch", "correction", nullptr});
			} else if (std::unique_ptr<kbve::viz::ChainView> v = kbve::viz::makeModuleView(m.id)) {
				slots_.push_back({Kind::Chain, std::string(m.id) + ".enabled", m.id, "", v.get()});
				chainViews_.push_back(std::move(v));
			}
		}
		chainViews_.push_back(std::make_unique<kbve::viz::SpectrumView>());
		slots_.push_back({Kind::Chain, "Dock.View.Spectrum", "", "", chainViews_.back().get()});
		slots_.push_back({Kind::Performance, "Dock.View.Performance", "", "", nullptr});
		// Chaque vue porte en tête son nom : un clic dessus ouvre le choix de la vue.
		for (const Slot &slot : slots_) {
			const char *title = obs_module_text(slot.nameKey.c_str());
			if (slot.kind == Kind::Preset)
				preset_.setTitle(title, true);
			else if (slot.kind == Kind::Pitch)
				pitch_.setTitle(title, true);
			else if (slot.kind == Kind::Performance)
				performance_.setTitle(title, true);
			else
				slot.view->setTitle(title, true);
		}
	}

	/// Vues de la liste : leur nombre, le nom de chacune.
	int viewCount() const { return static_cast<int>(slots_.size()); }
	const char *viewNameKey(int index) const { return slots_[static_cast<std::size_t>(index)].nameKey.c_str(); }

	/// Vue d'un module ouvert dans la fenêtre du filtre ; -1 si aucune.
	int viewOfModule(const std::string &module) const
	{
		for (std::size_t i = 0; i < slots_.size(); ++i)
			if (!module.empty() && (module == slots_[i].module || module == slots_[i].module2))
				return static_cast<int>(i);
		return -1;
	}

	/// Vue Preset : « Rétablir » (les valeurs du preset choisi).
	std::function<void()> onRevert;

	/// Clic sur le titre (ou clic droit) : l'hôte propose les vues, à cet endroit de l'écran.
	std::function<void(const QPoint &)> onChooseView;

	/// Autre filtre suivi : vues et chaîne d'ombre repartent de zéro, à sa fréquence d'échantillonnage.
	void prepare(double sampleRate, int channels, int latencySamples)
	{
		preset_.prepare(sampleRate, channels);
		performance_.prepare(sampleRate);
		performance_.setLatency(latencySamples);
		pitch_.prepare(sampleRate);
		chain_.prepare(sampleRate);
		chain_.setBackground(true); // recalculs hors du fil de l'interface d'OBS : un curseur qu'on tire ne la fige pas
		for (auto &v : chainViews_)
			v->prepare(sampleRate);
	}

	kbve::viz::PitchView &pitch() { return pitch_; }
	kbve::viz::PresetView &preset() { return preset_; }
	kbve::viz::PerformanceView &performance() { return performance_; }

	/// Voix d'entrée du filtre : gardée par la chaîne d'ombre.
	void pushAudio(const float *samples, std::size_t count) { chain_.push(samples, count); }

	void setSettings(const kbve::EngineParams &current, const kbve::EngineParams &reference)
	{
		current_ = current;
		reference_ = reference;
		preset_.setSettings(current, reference);
		pitch_.setSettings({current.pitchEnabled, current.pitch}, {reference.pitchEnabled, reference.pitch});
		chain_.setSettings(current, reference);
		if (kbve::viz::ChainView *v = chainView())
			v->setSettings(current, reference);
	}

	/// Une image : glissades et explications, calculs de la chaîne d'ombre si sa vue est à l'écran.
	void animate(double seconds)
	{
		preset_.animate(seconds);
		pitch_.animate(seconds);
		performance_.animate(seconds);
		kbve::viz::ChainView *v = chainView();
		chain_.setActive(v != nullptr && isVisible());
		chain_.update(seconds);
		if (v)
			v->update(chain_, seconds);
	}

	int mode() const { return mode_; }

	/// Ce qui est montré a changé, ou une animation est en cours (ou vient de finir) : à redessiner. Sinon, rien
	/// ne bouge à l'écran (vue en pause, sans geste), et le panneau ne coûte rien. Les vues Preset et Latence et CPU
	/// changent à chaque mesure de niveau ou de charge reçue, donc tant que la source envoie du son.
	bool needsPaint() const
	{
		return mode_ != paintedMode_ || revision() != paintedRevision_ || animating() || paintedAnimating_;
	}

	/// Redessin demandé si la vue à l'écran l'attend. Les vues Preset et Latence et CPU, qui changent à chaque mesure
	/// reçue, au plus toutes les kMeterFrameMs ; les autres (glissades des courbes) à chaque image.
	void repaintIfNeeded()
	{
		if (!isVisible() || !needsPaint())
			return;
		const bool meters = kind() == Kind::Preset || kind() == Kind::Performance;
		if (meters && mode_ == paintedMode_ && painted_.isValid() && painted_.elapsed() < kMeterFrameMs)
			return;
		update();
	}

	void setMode(int mode)
	{
		mode_ = std::clamp(mode, 0, viewCount() - 1);
		if (kbve::viz::ChainView *v = chainView())
			v->setSettings(current_, reference_); // la vue reprend les réglages du moment
		update();
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter painter(this);
		QtCanvas canvas(painter, fonts_);
		// Couleurs selon le thème d'OBS : sombre ou clair, sur le fond même du panneau.
		const QColor window = palette().color(backgroundRole());
		kbve::viz::Theme theme = window.lightness() < 128 ? kbve::viz::Theme::dark() : kbve::viz::Theme::light();
		theme.surface = {static_cast<std::uint8_t>(window.red()), static_cast<std::uint8_t>(window.green()),
				 static_cast<std::uint8_t>(window.blue()), 255};
		const auto w = static_cast<float>(width()), h = static_cast<float>(height());
		if (kbve::viz::ChainView *v = chainView()) {
			v->draw(canvas, w, h, theme, viewLabels_);
		} else if (kind() == Kind::Preset) {
			preset_.draw(canvas, w, h, theme, presetLabels_);
			// La vue en mots, pour les lecteurs d'écran (preset, chaîne et retouches, niveaux).
			describe([this] { return preset_.summary(presetLabels_); });
		} else if (kind() == Kind::Performance) {
			performance_.draw(canvas, w, h, theme, performanceLabels_);
			describe([this] { return performance_.summary(performanceLabels_); });
		} else {
			pitch_.draw(canvas, w, h, theme, pitchLabels_);
		}
		paintedMode_ = mode_;
		paintedRevision_ = revision();
		paintedAnimating_ = animating();
		painted_.start();
	}

	/// Description accessible : recalculée au plus toutes les kDescribeMs (ou à chaque changement de vue), changée
	/// seulement si elle diffère (chaque changement est annoncé aux lecteurs d'écran).
	template <class Summary> void describe(Summary summary)
	{
		if (describedMode_ == mode_ && described_.isValid() && described_.elapsed() < kDescribeMs)
			return;
		describedMode_ = mode_;
		described_.start();
		const QString text = QString::fromStdString(summary());
		if (text != accessibleDescription())
			setAccessibleDescription(text);
	}

	void mouseMoveEvent(QMouseEvent *event) override
	{
		const QPointF p = event->position();
		const auto x = static_cast<float>(p.x()), y = static_cast<float>(p.y());
		preset_.setPointer(true, x, y);
		pitch_.setPointer(true, x, y);
		for (auto &v : chainViews_)
			v->setPointer(true, x, y);
		const bool presetTarget = kind() == Kind::Preset && (!preset_.moduleAt(x, y).empty() || preset_.revertHit(x, y));
		if (presetTarget) {
			setCursor(Qt::PointingHandCursor);
			setToolTip(QString());
		} else if (titleHit(x, y)) {
			setCursor(Qt::PointingHandCursor);
			setToolTip(QString::fromUtf8(obs_module_text("Dock.ChooseView")));
		} else {
			unsetCursor();
			setToolTip(QString());
		}
		update();
	}

	void mousePressEvent(QMouseEvent *event) override
	{
		const QPointF p = event->position();
		const bool onTitle = titleHit(static_cast<float>(p.x()), static_cast<float>(p.y()));
		if (onChooseView && ((event->button() == Qt::LeftButton && onTitle) || event->button() == Qt::RightButton)) {
			onChooseView(event->globalPosition().toPoint());
			event->accept();
			return;
		}
		if (kind() == Kind::Preset && event->button() == Qt::LeftButton) {
			const auto x = static_cast<float>(p.x()), y = static_cast<float>(p.y());
			if (preset_.revertHit(x, y) && onRevert) {
				onRevert();
				event->accept();
				return;
			}
			if (openModuleView(preset_.moduleAt(x, y))) {
				event->accept();
				return;
			}
		}
		QWidget::mousePressEvent(event);
	}

	/// Clavier, vue Preset : flèches pour passer d'une pastille à l'autre, Entrée ou Espace pour ouvrir son module.
	void keyPressEvent(QKeyEvent *event) override
	{
		if (kind() == Kind::Preset) {
			switch (event->key()) {
			case Qt::Key_Right:
			case Qt::Key_Down:
				preset_.moveFocus(1);
				update();
				return;
			case Qt::Key_Left:
			case Qt::Key_Up:
				preset_.moveFocus(-1);
				update();
				return;
			case Qt::Key_Return:
			case Qt::Key_Enter:
			case Qt::Key_Space:
				if (openModuleView(preset_.focusedModule()))
					return;
				break;
			default:
				break;
			}
		}
		QWidget::keyPressEvent(event);
	}

	void focusInEvent(QFocusEvent *event) override
	{
		preset_.setFocused(true);
		if (event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason)
			if (preset_.focusedModule().empty())
				preset_.moveFocus(event->reason() == Qt::BacktabFocusReason ? -1 : 1);
		update();
		QWidget::focusInEvent(event);
	}

	void focusOutEvent(QFocusEvent *event) override
	{
		preset_.setFocused(false);
		update();
		QWidget::focusOutEvent(event);
	}

	void leaveEvent(QEvent *) override
	{
		preset_.setPointer(false, 0.0f, 0.0f);
		pitch_.setPointer(false, 0.0f, 0.0f);
		for (auto &v : chainViews_)
			v->setPointer(false, 0.0f, 0.0f);
		unsetCursor();
		update();
	}

private:
	enum class Kind { Preset, Pitch, Chain, Performance };
	struct Slot {
		Kind kind;
		std::string nameKey; ///< nom de la vue (le réglage « module.enabled », ou une clé du panneau)
		std::string module;  ///< module dont l'ouverture dans la fenêtre du filtre affiche cette vue ("" : aucun)
		std::string module2; ///< second module (la correction, avec la hauteur)
		kbve::viz::ChainView *view; ///< vue de la chaîne d'ombre (Kind::Chain)
	};

	Kind kind() const { return slots_[static_cast<std::size_t>(mode_)].kind; }

	/// Vue de la chaîne d'ombre à l'écran ; nullptr pour les vues Preset, hauteur, latence et CPU.
	kbve::viz::ChainView *chainView() const
	{
		const Slot &slot = slots_[static_cast<std::size_t>(mode_)];
		return slot.kind == Kind::Chain ? slot.view : nullptr;
	}
	std::uint64_t revision() const
	{
		if (const kbve::viz::ChainView *v = chainView())
			return v->revision();
		if (kind() == Kind::Performance)
			return performance_.revision();
		return kind() == Kind::Preset ? preset_.revision() : pitch_.revision();
	}
	bool animating() const
	{
		if (const kbve::viz::ChainView *v = chainView())
			return v->animating();
		if (kind() == Kind::Performance)
			return performance_.animating();
		return kind() == Kind::Preset ? preset_.animating() : pitch_.animating();
	}
	bool titleHit(float x, float y) const
	{
		if (const kbve::viz::ChainView *v = chainView())
			return v->titleHit(x, y);
		if (kind() == Kind::Performance)
			return performance_.titleHit(x, y);
		return kind() == Kind::Preset ? preset_.titleHit(x, y) : pitch_.titleHit(x, y);
	}
	/// Pastille de la vue Preset : la vue de son module.
	bool openModuleView(const std::string &module)
	{
		const int index = module.empty() ? -1 : viewOfModule(module);
		if (index < 0)
			return false;
		setMode(index);
		return true;
	}

	int mode_ = 0;
	int paintedMode_ = -1;
	std::uint64_t paintedRevision_ = 0;
	bool paintedAnimating_ = false;
	QElapsedTimer painted_;   ///< depuis le dernier dessin
	QElapsedTimer described_; ///< depuis la dernière description accessible
	int describedMode_ = -1;  ///< vue de la dernière description accessible
	QtCanvas::Fonts fonts_;   ///< polices du canevas, gardées d'une image à l'autre
	kbve::viz::PresetView preset_;
	kbve::viz::PitchView pitch_;
	kbve::viz::PerformanceView performance_;
	kbve::viz::ShadowChain chain_;
	std::vector<std::unique_ptr<kbve::viz::ChainView>> chainViews_;
	std::vector<Slot> slots_;
	kbve::viz::PitchLabels pitchLabels_;
	kbve::viz::ViewLabels viewLabels_;
	kbve::viz::PresetLabels presetLabels_;
	kbve::viz::PerformanceLabels performanceLabels_;
	kbve::EngineParams current_, reference_;
};

/// Un filtre KB Voice Engine d'une source.
struct FilterEntry {
	std::string uuid;
	std::string label; ///< « source — filtre »
	obs_weak_source_t *weak = nullptr;
};

/// Ce qu'OBS dit de sa latence, pour ce filtre : réglages seulement (OBS ne publie pas la valeur du moment de son
/// tampon audio quand il varie).
kbve::viz::HostLatency hostLatency(obs_source_t *filter)
{
	kbve::viz::HostLatency h;
	// La source parente n'est pas référencée par le filtre : on la retient le temps de la lire.
	if (obs_source_t *parent = obs_source_get_ref(obs_filter_get_parent(filter))) {
		h.hasSyncOffset = true;
		h.syncOffsetMs = static_cast<double>(obs_source_get_sync_offset(parent)) / 1e6;
		obs_source_release(parent);
	}
	obs_audio_info2 audio = {};
	if (obs_get_audio_info2(&audio)) {
		h.hasBuffering = true;
		h.bufferingMs = static_cast<double>(audio.max_buffering_ms);
		h.bufferingFixed = audio.fixed_buffering;
	}
	return h;
}

void collectFilters(obs_source_t *parent, obs_source_t *filter, void *param)
{
	if (std::strcmp(obs_source_get_unversioned_id(filter), kVoiceEngineFilterId) != 0)
		return;
	FilterEntry e;
	e.uuid = obs_source_get_uuid(filter);
	e.label = std::string(obs_source_get_name(parent)) + " \xE2\x80\x94 " + obs_source_get_name(filter);
	e.weak = obs_source_get_weak_source(filter);
	static_cast<std::vector<FilterEntry> *>(param)->push_back(std::move(e));
}

bool collectSource(void *param, obs_source_t *source)
{
	obs_source_enum_filters(source, collectFilters, param);
	return true;
}

void release(std::vector<FilterEntry> &entries)
{
	for (FilterEntry &e : entries)
		obs_weak_source_release(e.weak);
	entries.clear();
}

class VoiceEngineDock final : public QWidget {
public:
	explicit VoiceEngineDock(QWidget *parent) : QWidget(parent)
	{
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(4, 4, 4, 4);
		// Choix du filtre : seulement s'il y en a plusieurs (un seul : rien à choisir, la place va à la vue). Le
		// choix de la vue, lui, est sur le titre de la vue.
		bar_ = new QWidget(this);
		auto *bar = new QHBoxLayout(bar_);
		bar->setContentsMargins(0, 0, 0, 0);
		filters_ = new QComboBox(bar_);
		filters_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		filters_->setMinimumContentsLength(8);
		filters_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		bar->addWidget(new QLabel(QString::fromUtf8(obs_module_text("Dock.Filter")), bar_));
		bar->addWidget(filters_, 1);
		layout->addWidget(bar_);
		empty_ = new QLabel(QString::fromUtf8(obs_module_text("Dock.NoFilter")), this);
		empty_->setWordWrap(true);
		empty_->setAlignment(Qt::AlignCenter);
		layout->addWidget(empty_, 1);
		view_ = new ViewWidget(this);
		view_->onChooseView = [this](const QPoint &at) { chooseView(at); };
		view_->onRevert = [this] {
			if (obs_source_t *filter = selectedFilter()) {
				revertVoiceEngineFilter(filter);
				obs_source_release(filter);
			}
		};
		layout->addWidget(view_, 1);

		connect(filters_, &QComboBox::currentIndexChanged, this, [this](int) { monitor_.reset(); });
		connect(&timer_, &QTimer::timeout, this, [this] { tick(); });
		timer_.start(kFrameMs);
		clock_.start();
		scan();
	}

	~VoiceEngineDock() override { stop(); }

	/// Montre le panneau (même caché ou flottant), réglé sur le filtre d'identifiant `uuid`.
	void showFilter(const std::string &uuid)
	{
		scan(); // filtre peut-être tout juste ajouté
		for (std::size_t i = 0; i < entries_.size(); ++i)
			if (entries_[i].uuid == uuid)
				filters_->setCurrentIndex(static_cast<int>(i));
		// OBS a placé le panneau dans un QDockWidget : c'est lui qu'on montre (le menu Docks suit).
		QWidget *w = parentWidget();
		while (w && !qobject_cast<QDockWidget *>(w))
			w = w->parentWidget();
		if (auto *dock = qobject_cast<QDockWidget *>(w)) {
			dock->setVisible(true);
			dock->raise();
			if (dock->isFloating())
				dock->activateWindow();
		}
	}

	/// OBS se ferme : plus aucune lecture des sources.
	void stop()
	{
		timer_.stop();
		monitor_.reset();
		release(entries_);
	}

private:
	/// Liste des vues, la vue montrée cochée.
	void chooseView(const QPoint &at)
	{
		QMenu menu(this);
		for (int i = 0; i < view_->viewCount(); ++i) {
			QAction *action = menu.addAction(QString::fromUtf8(obs_module_text(view_->viewNameKey(i))));
			action->setCheckable(true);
			action->setChecked(i == view_->mode());
			connect(action, &QAction::triggered, this, [this, i] { view_->setMode(i); });
		}
		menu.exec(at);
	}

	/// Relit la liste des filtres ; la sélection suit le même filtre si elle existe encore.
	void scan()
	{
		std::vector<FilterEntry> found;
		obs_enum_sources(collectSource, &found);
		std::sort(found.begin(), found.end(),
			  [](const FilterEntry &a, const FilterEntry &b) { return a.label < b.label; });
		const bool same = found.size() == entries_.size() &&
				  std::equal(found.begin(), found.end(), entries_.begin(),
					     [](const FilterEntry &a, const FilterEntry &b) {
						     return a.uuid == b.uuid && a.label == b.label;
					     });
		if (same) {
			release(found);
			return;
		}
		const int index = filters_->currentIndex();
		const std::string selected = index >= 0 && index < static_cast<int>(entries_.size())
						     ? entries_[static_cast<std::size_t>(index)].uuid
						     : std::string();
		release(entries_);
		entries_ = std::move(found);
		const QSignalBlocker block(filters_);
		filters_->clear();
		int keep = entries_.empty() ? -1 : 0;
		for (std::size_t i = 0; i < entries_.size(); ++i) {
			filters_->addItem(QString::fromStdString(entries_[i].label));
			if (entries_[i].uuid == selected)
				keep = static_cast<int>(i);
		}
		filters_->setCurrentIndex(keep);
		if (keep < 0 || entries_[static_cast<std::size_t>(keep)].uuid != selected)
			monitor_.reset();
		empty_->setVisible(entries_.empty());
		view_->setVisible(!entries_.empty());
		bar_->setVisible(entries_.size() > 1);
	}

	/// Filtre choisi (référence à libérer) ; nullptr s'il a disparu.
	obs_source_t *selectedFilter() const
	{
		const int index = filters_->currentIndex();
		if (index < 0 || index >= static_cast<int>(entries_.size()))
			return nullptr;
		return obs_weak_source_get_source(entries_[static_cast<std::size_t>(index)].weak);
	}

	/// Moniteur du filtre choisi ; nullptr s'il a disparu.
	std::shared_ptr<FilterMonitor> selectedMonitor() const
	{
		const int index = filters_->currentIndex();
		if (index < 0 || index >= static_cast<int>(entries_.size()))
			return nullptr;
		obs_source_t *filter = obs_weak_source_get_source(entries_[static_cast<std::size_t>(index)].weak);
		std::shared_ptr<FilterMonitor> monitor = filterMonitor(filter);
		obs_source_release(filter);
		return monitor;
	}

	void tick()
	{
		if (++frames_ % kScanEveryFrames == 0)
			scan();
		std::shared_ptr<FilterMonitor> monitor = selectedMonitor();
		const bool newFilter = monitor != monitor_;
		if (newFilter) {
			monitor_ = monitor;
			version_ = ~std::uint64_t{0};
			if (monitor_)
				view_->prepare(monitor_->sampleRate, monitor_->channels, monitor_->latencySamples);
		}
		if (!monitor_)
			return;
		kbve::PitchFrame frame;
		while (monitor_->pitch.pop(frame))
			view_->pitch().push(frame);
		// Voix d'entrée : toujours gardée ; retraitée seulement si une vue de module ou du timbre est à l'écran.
		for (std::size_t n; (n = monitor_->input.pop(audio_.data(), audio_.size())) > 0;)
			view_->pushAudio(audio_.data(), n);
		kbve::LevelFrame level;
		while (monitor_->levels.pop(level))
			view_->preset().pushLevels(level);
		kbve::LoadFrame load;
		while (monitor_->load.pop(load))
			view_->performance().pushLoad(load);
		if (obs_source_t *filter = selectedFilter()) {
			view_->preset().setFilterEnabled(obs_source_enabled(filter));
			view_->performance().setHost(hostLatency(filter));
			obs_source_release(filter);
		}
		bool changed = false, advanced = false;
		kbve::EngineParams current, reference;
		std::string open;
		kbve::viz::PresetInfo preset;
		kbve::viz::QuickInfo quick;
		{
			std::lock_guard<std::mutex> lock(monitor_->mutex);
			if (monitor_->version != version_) {
				version_ = monitor_->version;
				current = monitor_->current;
				reference = monitor_->reference;
				open = monitor_->openModule;
				advanced = monitor_->advanced;
				preset = {monitor_->presetName, monitor_->presetFamily, monitor_->presetDescription, monitor_->modified};
				quick = {monitor_->quickIntensity, monitor_->quickPitch, monitor_->quickVolume};
				changed = true;
			}
		}
		if (changed) {
			view_->preset().setPreset(preset);
			view_->preset().setQuick(quick);
		}
		// Vue montrée : en mode simple, la vue Preset (à l'arrivée sur un filtre, ou au retour du mode avancé) ; un
		// module ouvert dans la fenêtre du filtre montre sa vue.
		if (changed && (newFilter || advanced != lastAdvanced_) && !advanced)
			view_->setMode(0);
		if (changed)
			lastAdvanced_ = advanced;
		if (changed && open != lastOpen_) {
			lastOpen_ = open;
			const int index = view_->viewOfModule(open);
			if (index >= 0 && advanced)
				view_->setMode(index);
		}
		if (changed)
			view_->setSettings(current, reference);
		// Glissade des courbes et explication après un changement de réglage, au rythme réel (pas à celui
		// de la minuterie).
		const double elapsed = static_cast<double>(clock_.nsecsElapsed()) * 1e-9;
		clock_.restart();
		view_->animate(elapsed);
		view_->repaintIfNeeded();
	}

	QWidget *bar_ = nullptr;
	QComboBox *filters_ = nullptr;
	QLabel *empty_ = nullptr;
	ViewWidget *view_ = nullptr;
	QTimer timer_;
	QElapsedTimer clock_; ///< temps réel entre deux images
	std::vector<float> audio_ = std::vector<float>(8192); ///< voix d'entrée lue par paquets
	std::string lastOpen_;                                ///< dernier module ouvert dans la fenêtre du filtre
	bool lastAdvanced_ = false;                           ///< mode avancé de la fenêtre du filtre, à la dernière lecture
	std::vector<FilterEntry> entries_;
	int frames_ = 0;
	std::shared_ptr<FilterMonitor> monitor_;
	std::uint64_t version_ = ~std::uint64_t{0};
};

QPointer<VoiceEngineDock> g_dock;
bool g_exited = false; ///< OBS se ferme : son interface (et la liste des rappels) va disparaître avant le module

void frontendEvent(enum obs_frontend_event event, void *)
{
	if (event != OBS_FRONTEND_EVENT_EXIT)
		return;
	g_exited = true;
	if (g_dock)
		g_dock->stop();
}

} // namespace

void registerVoiceEngineDock()
{
	auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	if (!main) {
		obs_log(LOG_INFO, "pas de fenêtre OBS (moteur sans interface) : pas de panneau");
		return;
	}
	auto *dock = new VoiceEngineDock(main);
	if (!obs_frontend_add_dock_by_id(kDockId, obs_module_text("Dock.Title"), dock)) {
		obs_log(LOG_WARNING, "panneau refusé par OBS (identifiant %s déjà pris ?)", kDockId);
		delete dock;
		return;
	}
	g_dock = dock;
	obs_frontend_add_event_callback(frontendEvent, nullptr);
	obs_log(LOG_INFO, "panneau ajouté : menu Docks > %s", obs_module_text("Dock.Title"));
}

bool voiceEngineDockAvailable()
{
	return !g_dock.isNull();
}

void showVoiceEngineDock(obs_source_t *filter)
{
	if (g_dock && filter)
		g_dock->showFilter(obs_source_get_uuid(filter));
}

void unregisterVoiceEngineDock()
{
	// Le panneau lui-même appartient à la fenêtre d'OBS, qui le détruit avec elle. Après la fermeture d'OBS, son interface
	// n'existe plus : retirer le rappel écrirait une erreur dans le journal (il disparaît avec elle).
	if (!g_exited && g_dock)
		obs_frontend_remove_event_callback(frontendEvent, nullptr);
}
