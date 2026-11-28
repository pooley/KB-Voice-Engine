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
#include <memory>
#include <string>
#include <vector>

#include "kbve-filter.h"
#include "kbve/viz/PitchView.h"
#include "plugin-support.h"
#include "qt-canvas.h"

namespace {

constexpr const char *kDockId = "kb_voice_engine_dock";
constexpr int kFrameMs = 33;         // une trentaine d'images par seconde
constexpr int kScanEveryFrames = 30; // liste des filtres relue chaque seconde

kbve::viz::PitchLabels pitchLabels()
{
	kbve::viz::PitchLabels l;
	l.input = obs_module_text("Viz.Input");
	l.initial = obs_module_text("Viz.Initial");
	l.current = obs_module_text("Viz.Current");
	l.same = obs_module_text("Viz.Same");
	l.allowed = obs_module_text("Viz.Allowed");
	l.freeZone = obs_module_text("Viz.FreeZone");
	l.mean = obs_module_text("Viz.Mean");
	l.monotone = obs_module_text("Viz.Monotone");
	l.colon = obs_module_text("Viz.Colon");
	l.waiting = obs_module_text("Viz.Waiting");
	l.live = obs_module_text("Viz.Live");
	l.paused = obs_module_text("Viz.Paused");
	l.moduleOff = obs_module_text("Viz.ModuleOff");
	l.unvoiced = obs_module_text("Viz.Unvoiced");
	l.cents = obs_module_text("Viz.Cents");
	l.semitones = obs_module_text("Viz.Semitones");
	l.seconds = obs_module_text("Viz.Seconds");
	l.decimal = obs_module_text("Viz.Decimal")[0];
	for (int k = 0; k < 12; ++k)
		l.noteNames[k] = obs_module_text(("Note." + std::to_string(k)).c_str());
	return l;
}

/// Zone de tracé : dessine la vue choisie, et lui transmet le pointeur pour sa bulle d'information.
class ViewWidget final : public QWidget {
public:
	explicit ViewWidget(QWidget *parent) : QWidget(parent), labels_(pitchLabels())
	{
		setMouseTracking(true);
		setMinimumSize(240, 150);
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	}

	kbve::viz::PitchView &pitch() { return pitch_; }

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter painter(this);
		QtCanvas canvas(painter);
		// Couleurs selon le thème d'OBS : sombre ou clair, sur le fond même du panneau.
		const QColor window = palette().color(backgroundRole());
		kbve::viz::Theme theme = window.lightness() < 128 ? kbve::viz::Theme::dark() : kbve::viz::Theme::light();
		theme.surface = {static_cast<std::uint8_t>(window.red()), static_cast<std::uint8_t>(window.green()),
				 static_cast<std::uint8_t>(window.blue()), 255};
		pitch_.draw(canvas, static_cast<float>(width()), static_cast<float>(height()), theme, labels_);
	}

	void mouseMoveEvent(QMouseEvent *event) override
	{
		const QPointF p = event->position();
		pitch_.setPointer(true, static_cast<float>(p.x()), static_cast<float>(p.y()));
		update();
	}

	void leaveEvent(QEvent *) override
	{
		pitch_.setPointer(false, 0.0f, 0.0f);
		update();
	}

private:
	kbve::viz::PitchView pitch_;
	kbve::viz::PitchLabels labels_;
};

/// Un filtre KB Voice Engine d'une source.
struct FilterEntry {
	std::string uuid;
	std::string label; ///< « source — filtre »
	obs_weak_source_t *weak = nullptr;
};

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
		auto *bar = new QHBoxLayout();
		filters_ = new QComboBox(this);
		filters_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		filters_->setMinimumContentsLength(12);
		views_ = new QComboBox(this);
		views_->addItem(QString::fromUtf8(obs_module_text("Dock.View.Pitch")));
		bar->addWidget(new QLabel(QString::fromUtf8(obs_module_text("Dock.Filter")), this));
		bar->addWidget(filters_, 1);
		bar->addWidget(new QLabel(QString::fromUtf8(obs_module_text("Dock.View")), this));
		bar->addWidget(views_);
		layout->addLayout(bar);
		empty_ = new QLabel(QString::fromUtf8(obs_module_text("Dock.NoFilter")), this);
		empty_->setWordWrap(true);
		empty_->setAlignment(Qt::AlignCenter);
		layout->addWidget(empty_, 1);
		view_ = new ViewWidget(this);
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
		if (monitor != monitor_) {
			monitor_ = monitor;
			version_ = ~std::uint64_t{0};
			if (monitor_)
				view_->pitch().prepare(monitor_->sampleRate);
		}
		if (!monitor_)
			return;
		kbve::PitchFrame frame;
		while (monitor_->pitch.pop(frame))
			view_->pitch().push(frame);
		bool changed = false;
		kbve::EngineParams current, reference;
		{
			std::lock_guard<std::mutex> lock(monitor_->mutex);
			if (monitor_->version != version_) {
				version_ = monitor_->version;
				current = monitor_->current;
				reference = monitor_->reference;
				changed = true;
			}
		}
		if (changed)
			view_->pitch().setSettings({current.pitchEnabled, current.pitch},
						   {reference.pitchEnabled, reference.pitch});
		// Glissade des courbes après un changement de réglage, au rythme réel (pas à celui de la minuterie).
		view_->pitch().animate(static_cast<double>(clock_.nsecsElapsed()) * 1e-9);
		clock_.restart();
		if (view_->isVisible())
			view_->update();
	}

	QComboBox *filters_ = nullptr;
	QComboBox *views_ = nullptr;
	QLabel *empty_ = nullptr;
	ViewWidget *view_ = nullptr;
	QTimer timer_;
	QElapsedTimer clock_; ///< temps réel entre deux images
	std::vector<FilterEntry> entries_;
	int frames_ = 0;
	std::shared_ptr<FilterMonitor> monitor_;
	std::uint64_t version_ = ~std::uint64_t{0};
};

QPointer<VoiceEngineDock> g_dock;

void frontendEvent(enum obs_frontend_event event, void *)
{
	if (event == OBS_FRONTEND_EVENT_EXIT && g_dock)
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
	// Le panneau lui-même appartient à la fenêtre d'OBS, qui le détruit avec elle.
	obs_frontend_remove_event_callback(frontendEvent, nullptr);
}
