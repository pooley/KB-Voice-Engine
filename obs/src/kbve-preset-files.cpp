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

#include "kbve-preset-files.h"

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QMetaObject>
#include <QStandardPaths>
#include <QString>
#include <QWidget>

namespace {

/// Fenêtre au-dessus de laquelle ouvrir les fenêtres : celle qui a le focus (la fenêtre des filtres), sinon celle d'OBS.
QWidget *mainWindow()
{
	if (QWidget *active = QApplication::activeWindow())
		return active;
	return static_cast<QWidget *>(obs_frontend_get_main_window());
}

QString filters()
{
	return QString::fromUtf8(obs_module_text("Preset.File.Filter")) + " (*.kbvoice *.json);;" +
	       QString::fromUtf8(obs_module_text("Preset.File.All")) + " (*)";
}

/// Nom de fichier sans les caractères interdits par Windows.
QString safeFileName(const std::string &name)
{
	QString s = QString::fromUtf8(name.c_str());
	for (const QChar c : QStringLiteral("\\/:*?\"<>|"))
		s.replace(c, QChar('-'));
	s = s.trimmed();
	return s.isEmpty() ? QStringLiteral("preset") : s;
}

QString lastFolder;

} // namespace

std::string chooseExportFile(const std::string &suggestedName)
{
	const QString folder = lastFolder.isEmpty()
				       ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
				       : lastFolder;
	const QString path = QFileDialog::getSaveFileName(mainWindow(),
							  QString::fromUtf8(obs_module_text("Preset.Export.Title")),
							  QDir(folder).filePath(safeFileName(suggestedName) + ".kbvoice"),
							  filters());
	if (path.isEmpty())
		return std::string();
	lastFolder = QFileInfo(path).absolutePath();
	return path.toUtf8().toStdString();
}

std::string chooseImportFile()
{
	const QString folder = lastFolder.isEmpty()
				       ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
				       : lastFolder;
	const QString path = QFileDialog::getOpenFileName(
		mainWindow(), QString::fromUtf8(obs_module_text("Preset.Import.Title")), folder, filters());
	if (path.isEmpty())
		return std::string();
	lastFolder = QFileInfo(path).absolutePath();
	return path.toUtf8().toStdString();
}

void showPresetReport(const std::string &title, const std::string &text, bool problem)
{
	QMessageBox box(problem ? QMessageBox::Warning : QMessageBox::Information, QString::fromUtf8(title.c_str()),
			QString::fromUtf8(text.c_str()), QMessageBox::Ok, mainWindow());
	box.exec();
}

void runLater(std::function<void()> task)
{
	QMetaObject::invokeMethod(qApp, [task = std::move(task)] { task(); }, Qt::QueuedConnection);
}
