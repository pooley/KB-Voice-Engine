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

#include <QFont>
#include <QFontMetricsF>
#include <QPainter>

#include <vector>

#include "kbve/viz/Canvas.h"

/// Surface de dessin des vues (kbve/viz) sur un QPainter : le seul lien entre les vues et Qt. Les rôles de texte
/// partent de la police du panneau (celle du thème d'OBS) : libellés un peu plus petits, valeurs en demi-gras à
/// chiffres alignés, titre plus grand.
class QtCanvas final : public kbve::viz::Canvas {
public:
	explicit QtCanvas(QPainter &painter);

	using kbve::viz::Canvas::lineHeight;
	using kbve::viz::Canvas::text;
	using kbve::viz::Canvas::textWidth;

	void fillRect(float x, float y, float w, float h, kbve::viz::Color color) override;
	void strokeRect(float x, float y, float w, float h, kbve::viz::Color color, float width) override;
	void line(kbve::viz::Point a, kbve::viz::Point b, kbve::viz::Color color, float width, bool dashed) override;
	void polyline(const kbve::viz::Point *points, std::size_t count, kbve::viz::Color color, float width,
		      bool dashed) override;
	void fillPolygon(const kbve::viz::Point *points, std::size_t count, kbve::viz::Color color) override;
	void dot(kbve::viz::Point center, float radius, kbve::viz::Color color) override;
	void text(float x, float y, const char *utf8, kbve::viz::Color color, kbve::viz::Align align,
		  kbve::viz::TextStyle style) override;
	float textWidth(const char *utf8, kbve::viz::TextStyle style) override;
	float lineHeight(kbve::viz::TextStyle style) override;
	void clip(float x, float y, float w, float h) override;
	void resetClip() override;

private:
	const QFont &font(kbve::viz::TextStyle style) const;

	QPainter &painter_;
	std::vector<QFont> fonts_;            ///< une par rôle (ordre de TextStyle)
	std::vector<QFontMetricsF> metrics_;  ///< une par rôle
};
