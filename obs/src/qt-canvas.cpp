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

#include "qt-canvas.h"

#include "kbve/viz/Raster.h"

#include <QImage>
#include <QPen>
#include <QPolygonF>
#include <QVector>

namespace {

QColor toQt(kbve::viz::Color c)
{
	return QColor(c.r, c.g, c.b, c.a);
}

QPen pen(kbve::viz::Color color, float width, bool dashed)
{
	QPen p(toQt(color), static_cast<qreal>(width));
	p.setCapStyle(Qt::RoundCap);
	p.setJoinStyle(Qt::RoundJoin);
	if (dashed)
		p.setDashPattern({3.0, 3.0});
	return p;
}

/// Police d'un rôle, à partir de celle du panneau : même famille, taille et graisse adaptées.
QFont roleFont(const QFont &base, kbve::viz::TextStyle style)
{
	QFont f = base;
	const auto scale = [&](qreal k) {
		if (base.pointSizeF() > 0.0)
			f.setPointSizeF(base.pointSizeF() * k);
		else if (base.pixelSize() > 0)
			f.setPixelSize(qRound(base.pixelSize() * k));
	};
	switch (style) {
	case kbve::viz::TextStyle::Label:
		scale(0.9);
		break;
	case kbve::viz::TextStyle::Value:
		f.setWeight(QFont::DemiBold);
		f.setFeature(QFont::Tag("tnum"), 1); // chiffres de même largeur : les valeurs ne dansent pas
		break;
	case kbve::viz::TextStyle::Title:
		scale(1.2);
		f.setWeight(QFont::DemiBold);
		break;
	case kbve::viz::TextStyle::Strong:
		scale(0.9);
		f.setWeight(QFont::Bold);
		break;
	case kbve::viz::TextStyle::Caps:
		scale(0.83);
		f.setWeight(QFont::Bold);
		break;
	case kbve::viz::TextStyle::Small:
		scale(0.7);
		break;
	case kbve::viz::TextStyle::Tiny:
		scale(0.75);
		f.setWeight(QFont::Bold);
		break;
	case kbve::viz::TextStyle::Heading:
		scale(1.5);
		f.setWeight(QFont::Bold);
		break;
	case kbve::viz::TextStyle::TileName:
		scale(0.875);
		f.setWeight(QFont::Bold);
		break;
	case kbve::viz::TextStyle::Display:
		scale(1.67);
		f.setWeight(QFont::Black);
		break;
	case kbve::viz::TextStyle::DisplayCount:
		scale(1.83);
		f.setWeight(QFont::Black);
		break;
	case kbve::viz::TextStyle::DisplayLabel:
		scale(0.83);
		f.setWeight(QFont::Bold);
		break;
	case kbve::viz::TextStyle::DisplayNarrow:
		scale(1.42);
		f.setWeight(QFont::Black);
		break;
	case kbve::viz::TextStyle::DisplayCountNarrow:
		scale(1.33);
		f.setWeight(QFont::Black);
		break;
	case kbve::viz::TextStyle::Item:
		scale(1.08);
		break;
	case kbve::viz::TextStyle::ItemStrong:
		scale(1.08);
		f.setWeight(QFont::Bold);
		break;
	case kbve::viz::TextStyle::Body:
		break;
	}
	return f;
}

} // namespace

void QtCanvas::Fonts::prepare(const QFont &base)
{
	if (ready_ && base == base_)
		return;
	base_ = base;
	fonts_.clear();
	metrics_.clear();
	for (int k = 0; k < kbve::viz::kTextStyles; ++k) {
		const auto style = static_cast<kbve::viz::TextStyle>(k);
		fonts_.push_back(roleFont(base, style));
		metrics_.emplace_back(fonts_.back());
	}
	ready_ = true;
}

QtCanvas::QtCanvas(QPainter &painter) : QtCanvas(painter, own_) {}

QtCanvas::QtCanvas(QPainter &painter, Fonts &fonts) : painter_(painter), fonts_(fonts)
{
	painter_.setRenderHint(QPainter::Antialiasing, true);
	painter_.setRenderHint(QPainter::TextAntialiasing, true);
	fonts.prepare(painter.font());
}

const QFont &QtCanvas::font(kbve::viz::TextStyle style) const
{
	return fonts_.fonts_[static_cast<std::size_t>(style)];
}

void QtCanvas::fillRect(float x, float y, float w, float h, kbve::viz::Color color)
{
	painter_.fillRect(QRectF(x, y, w, h), toQt(color));
}

void QtCanvas::strokeRect(float x, float y, float w, float h, kbve::viz::Color color, float width)
{
	painter_.setPen(pen(color, width, false));
	painter_.setBrush(Qt::NoBrush);
	painter_.drawRect(QRectF(x + 0.5f * width, y + 0.5f * width, w - width, h - width));
}

void QtCanvas::line(kbve::viz::Point a, kbve::viz::Point b, kbve::viz::Color color, float width, bool dashed)
{
	painter_.setPen(pen(color, width, dashed));
	painter_.drawLine(QPointF(a.x, a.y), QPointF(b.x, b.y));
}

void QtCanvas::polyline(const kbve::viz::Point *points, std::size_t count, kbve::viz::Color color, float width,
			bool dashed)
{
	QVector<QPointF> qt;
	qt.reserve(static_cast<int>(count));
	for (std::size_t i = 0; i < count; ++i)
		qt.append(QPointF(points[i].x, points[i].y));
	painter_.setPen(pen(color, width, dashed));
	painter_.setBrush(Qt::NoBrush);
	painter_.drawPolyline(qt.constData(), static_cast<int>(qt.size()));
}

void QtCanvas::fillPolygon(const kbve::viz::Point *points, std::size_t count, kbve::viz::Color color)
{
	QPolygonF polygon;
	polygon.reserve(static_cast<int>(count));
	for (std::size_t i = 0; i < count; ++i)
		polygon.append(QPointF(points[i].x, points[i].y));
	painter_.setPen(Qt::NoPen);
	painter_.setBrush(toQt(color));
	painter_.drawPolygon(polygon);
}

void QtCanvas::dot(kbve::viz::Point center, float radius, kbve::viz::Color color)
{
	painter_.setPen(Qt::NoPen);
	painter_.setBrush(toQt(color));
	painter_.drawEllipse(QPointF(center.x, center.y), radius, radius);
}

void QtCanvas::text(float x, float y, const char *utf8, kbve::viz::Color color, kbve::viz::Align align,
		    kbve::viz::TextStyle style)
{
	const QFontMetricsF &m = fonts_.metrics_[static_cast<std::size_t>(style)];
	const QString s = QString::fromUtf8(utf8);
	const qreal w = m.horizontalAdvance(s);
	qreal left = x;
	if (align == kbve::viz::Align::Center)
		left -= 0.5 * w;
	else if (align == kbve::viz::Align::Right)
		left -= w;
	const qreal baseline = y + 0.5 * (m.ascent() - m.descent());
	painter_.setFont(font(style));
	painter_.setPen(toQt(color));
	painter_.drawText(QPointF(left, baseline), s);
}

float QtCanvas::textWidth(const char *utf8, kbve::viz::TextStyle style)
{
	return static_cast<float>(fonts_.metrics_[static_cast<std::size_t>(style)].horizontalAdvance(QString::fromUtf8(utf8)));
}

float QtCanvas::lineHeight(kbve::viz::TextStyle style)
{
	return static_cast<float>(fonts_.metrics_[static_cast<std::size_t>(style)].height());
}

void QtCanvas::clip(float x, float y, float w, float h)
{
	painter_.setClipRect(QRectF(x, y, w, h));
}

void QtCanvas::resetClip()
{
	painter_.setClipping(false);
}

void QtCanvas::image(float x, float y, float w, float h, const kbve::viz::Image &image)
{
	// Matière calculée (Raster.h) : convertie en 8 bits à chaque dessin (à mettre en cache le jour où le panneau
	// d'OBS s'en sert pour de bon).
	if (image.empty())
		return;
	const std::vector<std::uint8_t> pixels = image.toRgba8(true);
	const QImage view(pixels.data(), image.width(), image.height(), image.width() * 4,
			  QImage::Format_RGBA8888_Premultiplied);
	painter_.drawImage(QRectF(x, y, w, h), view);
}
