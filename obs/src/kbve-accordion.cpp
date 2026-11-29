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

// Boutons « Régler / Replier » dans le titre des modules.
// - OBS dessine la fenêtre du filtre à partir des propriétés : un module est un groupe à cocher, et l'API ne permet
//   pas de placer un bouton dans le titre d'un groupe. Le bouton d'origine est donc la première ligne du groupe.
// - Ici, une fois la fenêtre construite, chaque bouton d'origine est remplacé par un bouton posé sur la ligne du
//   titre (à droite) ; la ligne d'origine est masquée, et le nouveau bouton déclenche l'original (même effet,
//   même enregistrement des réglages). La ligne du titre est agrandie à la hauteur du bouton, titre centré, pour
//   que le bouton reste dans la carte du module.
// - Le bouton est un voisin du groupe, pas un enfant : un groupe décoché (module coupé) désactive ses enfants, et
//   on doit pouvoir déplier un module coupé.
// - Si la fenêtre d'OBS n'a pas la forme attendue, rien n'est changé : le bouton reste à sa place d'origine.

#include "kbve-accordion.h"

#include <QApplication>
#include <QEvent>
#include <QFormLayout>
#include <QGroupBox>
#include <QHash>
#include <QPointer>
#include <QPushButton>
#include <QStyle>
#include <QStyleOptionGroupBox>

#include <algorithm>

namespace {

constexpr const char *kHeaderName = "kbveModuleHeader";
constexpr const char *kBaseMargins = "kbveBaseMargins"; ///< marges d'origine du formulaire du groupe
constexpr const char *kBaseSheet = "kbveBaseSheet";     ///< feuille de style d'origine du groupe
constexpr int kInset = 6;       ///< marge au-dessus et au-dessous du bouton, dans la ligne du titre
constexpr int kRightMargin = 8; ///< bouton à cette distance du bord droit du groupe

/// Masque la ligne du formulaire qui porte `button` (le bouton lui-même, ou le conteneur de son icône d'aide).
bool hideRow(QWidget *button, QGroupBox *group)
{
	for (QWidget *w = button; w && w != group; w = w->parentWidget()) {
		QWidget *parent = w->parentWidget();
		auto *form = parent ? qobject_cast<QFormLayout *>(parent->layout()) : nullptr;
		if (!form)
			continue;
		int row = -1;
		QFormLayout::ItemRole role;
		form->getWidgetPosition(w, &row, &role);
		if (row < 0)
			continue;
		form->setRowVisible(row, false);
		return true;
	}
	return false;
}

/// Zone de la case et du nom du groupe (coordonnées du groupe), selon le style en cours (thème d'OBS compris).
QRect titleRect(QGroupBox *group)
{
	QStyleOptionGroupBox opt;
	opt.initFrom(group);
	opt.text = group->title();
	opt.lineWidth = 1;
	opt.midLineWidth = 0;
	opt.textAlignment = group->alignment();
	opt.subControls = QStyle::SC_GroupBoxFrame | QStyle::SC_GroupBoxLabel;
	if (group->isCheckable()) {
		opt.subControls |= QStyle::SC_GroupBoxCheckBox;
		opt.state |= group->isChecked() ? QStyle::State_On : QStyle::State_Off;
	}
	if (group->isFlat())
		opt.features |= QStyleOptionFrame::Flat;
	QStyle *style = group->style();
	QRect rect = style->subControlRect(QStyle::CC_GroupBox, &opt, QStyle::SC_GroupBoxLabel, group);
	if (group->isCheckable())
		rect = rect.united(style->subControlRect(QStyle::CC_GroupBox, &opt, QStyle::SC_GroupBoxCheckBox, group));
	return rect;
}

class ModuleHeaders final : public QObject {
public:
	explicit ModuleHeaders(const ModuleButtonTexts &texts) : texts_(texts) {}

	bool eventFilter(QObject *object, QEvent *event) override
	{
		switch (event->type()) {
		case QEvent::Show:
			if (auto *button = qobject_cast<QPushButton *>(object);
			    button && button->objectName() != QLatin1String(kHeaderName) && isModuleButton(button))
				adopt(button);
			else if (auto *group = qobject_cast<QGroupBox *>(object); group && headers_.contains(group))
				schedule(group);
			break;
		case QEvent::Hide:
			if (auto *group = qobject_cast<QGroupBox *>(object); group && headers_.contains(group))
				if (QPushButton *header = headers_.value(group))
					header->hide();
			break;
		case QEvent::Move:
		case QEvent::Resize:
		case QEvent::StyleChange:
		case QEvent::FontChange:
			if (auto *group = qobject_cast<QGroupBox *>(object); group && headers_.contains(group))
				place(group);
			break;
		default:
			break;
		}
		return false;
	}

private:
	bool isModuleButton(const QPushButton *button) const
	{
		const QString text = button->text();
		return text == texts_.open || text == texts_.close;
	}

	void adopt(QPushButton *original)
	{
		QGroupBox *group = nullptr;
		for (QWidget *w = original->parentWidget(); w && !group; w = w->parentWidget())
			group = qobject_cast<QGroupBox *>(w);
		if (!group || !group->isCheckable() || !group->parentWidget())
			return;
		if (!hideRow(original, group))
			return; // forme inattendue : le bouton d'origine reste à sa place
		QPointer<QPushButton> header = headers_.value(group);
		if (!header) {
			header = new QPushButton(group->parentWidget());
			header->setObjectName(QLatin1String(kHeaderName));
			header->setProperty("toolButton", true); // même allure que les boutons des propriétés d'OBS
			header->setCursor(Qt::PointingHandCursor);
			headers_.insert(group, header);
			connect(group, &QObject::destroyed, this, [this, group, header] {
				headers_.remove(group);
				if (header)
					header->deleteLater();
			});
		}
		const bool open = original->text() == texts_.open;
		header->setText(original->text());
		header->setToolTip(open ? texts_.openHelp : texts_.closeHelp);
		header->setAccessibleName(group->title() + QLatin1String(" : ") + original->text());
		QObject::disconnect(header, &QPushButton::clicked, nullptr, nullptr);
		// Le signal de l'original, et pas click() : un module coupé désactive son bouton d'origine.
		connect(header, &QPushButton::clicked, original, [original] { emit original->clicked(false); });
		if (group->isVisible())
			header->show();
		place(group);
		schedule(group);
	}

	/// Placement repris au prochain tour de la boucle d'événements : à l'affichage, la mise en page du groupe
	/// n'est pas encore faite.
	void schedule(QGroupBox *group)
	{
		QMetaObject::invokeMethod(
			this,
			[this, target = QPointer<QGroupBox>(group)] {
				if (target && headers_.contains(target))
					place(target);
			},
			Qt::QueuedConnection);
	}

	/// Ligne du titre à la hauteur du bouton (plus une marge égale dessus et dessous), titre centré sur elle,
	/// bouton à droite ; module replié : rien sous la ligne du titre.
	void place(QGroupBox *group)
	{
		QPushButton *header = headers_.value(group);
		if (!header || header->parentWidget() != group->parentWidget())
			return;
		if (!group->isVisible()) {
			header->hide();
			return;
		}
		auto *form = qobject_cast<QFormLayout *>(group->layout());
		bool expanded = false;
		for (int row = 0; form && row < form->rowCount() && !expanded; ++row)
			expanded = form->isRowVisible(row);

		// Feuille de style propre au groupe, ajoutée à celle du thème : seules la hauteur de la ligne du titre, la
		// position du titre et, replié, la marge du bas changent (fond, coins, police restent ceux du thème).
		const QSize size = header->sizeHint();
		const int band = size.height() + 2 * kInset;
		const int titleTop = kInset + (size.height() - titleRect(group).height()) / 2;
		if (!group->property(kBaseSheet).isValid())
			group->setProperty(kBaseSheet, group->styleSheet());
		const QString sheet = group->property(kBaseSheet).toString() +
				      QStringLiteral("QGroupBox { padding-top: %1px; %2 } QGroupBox::title { top: %3px; }")
					      .arg(band)
					      .arg(expanded ? QString() : QStringLiteral("padding-bottom: 0px;"))
					      .arg(std::max(0, titleTop));
		if (group->styleSheet() != sheet)
			group->setStyleSheet(sheet); // le groupe se remet en page : place() repassera
		if (form) {
			QMargins margins = form->contentsMargins();
			if (!group->property(kBaseMargins).isValid())
				group->setProperty(kBaseMargins, QPoint(margins.top(), margins.bottom()));
			const QPoint base = group->property(kBaseMargins).toPoint();
			QMargins wanted = margins;
			wanted.setTop(expanded ? base.x() : 0);
			wanted.setBottom(expanded ? base.y() : 0);
			if (wanted != margins)
				form->setContentsMargins(wanted);
		}
		// Replié, la hauteur minimale que Qt calcule pour le groupe (titre plus place pour un contenu) dépasse sa
		// taille idéale (la ligne du titre seule) : sa hauteur est plafonnée à cette taille pour que la carte se
		// resserre.
		const int maximum = expanded ? QWIDGETSIZE_MAX : group->sizeHint().height();
		if (group->maximumHeight() != maximum)
			group->setMaximumHeight(maximum);

		const QRect title = titleRect(group);
		const int x = std::max(title.right() + 8, group->width() - size.width() - kRightMargin);
		header->setGeometry(QRect(group->geometry().topLeft() + QPoint(x, kInset), size));
		header->show();
		header->raise();
	}

	ModuleButtonTexts texts_;
	QHash<QGroupBox *, QPointer<QPushButton>> headers_;
};

ModuleHeaders *g_headers = nullptr;

} // namespace

void installModuleHeaders(const ModuleButtonTexts &texts)
{
	if (!qApp || g_headers)
		return;
	g_headers = new ModuleHeaders(texts);
	qApp->installEventFilter(g_headers);
}

void removeModuleHeaders()
{
	if (!g_headers)
		return;
	if (qApp)
		qApp->removeEventFilter(g_headers);
	delete g_headers;
	g_headers = nullptr;
}
