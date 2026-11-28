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

#include <QPainterPath>
#include <QPen>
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

} // namespace

QtCanvas::QtCanvas(QPainter &painter) : painter_(painter), metrics_(painter.font())
{
	painter_.setRenderHint(QPainter::Antialiasing, true);
	painter_.setRenderHint(QPainter::TextAntialiasing, true);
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

void QtCanvas::dot(kbve::viz::Point center, float radius, kbve::viz::Color color)
{
	painter_.setPen(Qt::NoPen);
	painter_.setBrush(toQt(color));
	painter_.drawEllipse(QPointF(center.x, center.y), radius, radius);
}

void QtCanvas::text(float x, float y, const char *utf8, kbve::viz::Color color, kbve::viz::Align align)
{
	const QString s = QString::fromUtf8(utf8);
	const qreal w = metrics_.horizontalAdvance(s);
	qreal left = x;
	if (align == kbve::viz::Align::Center)
		left -= 0.5 * w;
	else if (align == kbve::viz::Align::Right)
		left -= w;
	const qreal baseline = y + 0.5 * (metrics_.ascent() - metrics_.descent());
	painter_.setPen(toQt(color));
	painter_.drawText(QPointF(left, baseline), s);
}

float QtCanvas::textWidth(const char *utf8)
{
	return static_cast<float>(metrics_.horizontalAdvance(QString::fromUtf8(utf8)));
}

float QtCanvas::lineHeight()
{
	return static_cast<float>(metrics_.height());
}

void QtCanvas::clip(float x, float y, float w, float h)
{
	painter_.setClipRect(QRectF(x, y, w, h));
}

void QtCanvas::resetClip()
{
	painter_.setClipping(false);
}
