// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_views/graphics.h"

#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QPrinter>

#include <QTransform>

#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::app {

QImage rasterQImage(const drawing::RasterImage& img);
template <class ToDevice>
void drawImagePrimitive(QPainter& p, const drawing::Primitive& pr, const ToDevice& W) {
    if (!pr.image || pr.points.size() < 2) return;
    const QRectF r(W(Point2(pr.points[0].x(), pr.points[1].y())), W(Point2(pr.points[1].x(), pr.points[0].y())));
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(r, rasterQImage(*pr.image));
    p.restore();
}

QPainterPath sheetTextPath(const drawing::Primitive& pr);

inline QTransform sheetTransform(double pxPerMm, const QPointF& origin) { return QTransform(pxPerMm, 0, 0, -pxPerMm, origin.x(), origin.y()); }
Point2 textLocal(const drawing::Primitive& pr, const Point2& p);
std::optional<std::pair<double, double>> textExtentAlong(const drawing::Primitive& pr);

bool drawSheetGeometry(QPainter& p, const drawing::Primitive& pr, double pxPerMm, const std::function<QPointF(const Point2&)>& W);

struct SheetInk {
    QColor color = Qt::black;
    double minPenPx = 0;
    Qt::PenJoinStyle join = Qt::BevelJoin;
};
bool paintSheetPrimitive(QPainter& p, const drawing::Primitive& pr, double pxPerMm, const std::function<QPointF(const Point2&)>& W,
                         const SheetInk& ink);

void applyCutLabelFormat(api::Session& s);
inline bool drawingPickChecked(bool cutPlan, bool active, bool forDxf) { return cutPlan ? forDxf : active; }
QColor primitiveColor(const drawing::Primitive& pr);
void paintSheet(QPainter& p, const drawing::SheetGraphics& g, double pxPerMm, const QPointF& origin);
bool printSheets(QPrinter& printer, const std::vector<drawing::SheetGraphics>& sheets);

}
