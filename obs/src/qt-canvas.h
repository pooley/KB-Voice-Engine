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
	/// Polices des rôles de texte et leurs mesures, calculées pour une police de base et gardées par l'appelant : un
	/// panneau redessiné trente fois par seconde ne les recrée pas. Recalculées si la police de base change.
	class Fonts {
	public:
		void prepare(const QFont &base);

	private:
		friend class QtCanvas;
		bool ready_ = false;
		QFont base_;
		std::vector<QFont> fonts_;           ///< une par rôle (ordre de TextStyle)
		std::vector<QFontMetricsF> metrics_; ///< une par rôle
	};

	/// Polices calculées pour ce dessin seulement.
	explicit QtCanvas(QPainter &painter);
	/// Polices gardées par l'appelant (mises à jour si la police du peintre a changé).
	QtCanvas(QPainter &painter, Fonts &fonts);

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
	void image(float x, float y, float w, float h, const kbve::viz::Image &image) override;

private:
	const QFont &font(kbve::viz::TextStyle style) const;

	QPainter &painter_;
	Fonts own_;           ///< polices de ce dessin, faute de polices gardées
	const Fonts &fonts_;
};
