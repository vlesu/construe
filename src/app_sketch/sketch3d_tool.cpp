// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_sketch/sketch3d_tool.h"

#include "app_widgets/theme.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include <cmath>
#include <limits>

namespace construe::app {

namespace {

constexpr double CURVE_PX = 2;
constexpr double POINT_PX = 6;
constexpr double PLACE_PX = 10;
constexpr double RUBBER_PX = 1.2;
constexpr double PARALLEL_EPS = 1e-9;

double screenDistance(const QPointF& a, const QPointF& b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

std::optional<QVector3D> nearestOnLine(const QVector3D& a, const QVector3D& u, const QVector3D& o, const QVector3D& d) {
    const QVector3D w = a - o;
    const double b = QVector3D::dotProduct(u, d), c = QVector3D::dotProduct(d, d), uu = QVector3D::dotProduct(u, u);
    const double den = uu * c - b * b;
    if (std::abs(den) <= PARALLEL_EPS * uu * c) return std::nullopt;
    const double t = (b * QVector3D::dotProduct(d, w) - c * QVector3D::dotProduct(u, w)) / den;
    return a + u * float(t);
}

}

Sketch3dPlace sketch3dPlaceAt(const Sketch3dView& v, const View& view, const QPointF& s,
                              const std::function<std::optional<QVector3D>(const PickTarget&)>& vertexAt) {
    const Camera& cam = view.camera();
    {
        double best = SNAP_POINT_PX;
        std::optional<Sketch3dPlace> hit;
        for (const auto& [id, p] : v.points) {
            const double dd = screenDistance(cam.project(p), s);
            if (dd <= best) best = dd, hit = Sketch3dPlace{Sketch3dPlace::Kind::Point, p, id, -1};
        }
        if (hit) return *hit;
    }
    if (screenDistance(cam.project(QVector3D(0, 0, 0)), s) <= SNAP_POINT_PX) return {Sketch3dPlace::Kind::Origin, QVector3D(0, 0, 0), {}, -1};
    const PickTarget t = view.pickAt(s.toPoint(), false, false, false);
    if (t.kind == PickTarget::Kind::Vertex && vertexAt)
        if (const auto p = vertexAt(t)) return {Sketch3dPlace::Kind::Vertex, *p, t.name, -1};
    QVector3D o, d;
    cam.ray(s, o, d);
    const std::optional<QVector3D> anchor = v.anchor && v.points.count(*v.anchor) ? std::optional(v.points.at(*v.anchor)) : std::nullopt;
    if (anchor) {
        double best = SNAP_CURVE_PX;
        std::optional<Sketch3dPlace> hit;
        const QVector3D axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        for (int k = 0; k < 3; ++k) {
            const auto q = nearestOnLine(*anchor, axes[k], o, d);
            if (!q) continue;
            const double dd = screenDistance(cam.project(*q), s);
            if (dd <= best && (*q - *anchor).length() > 0) best = dd, hit = Sketch3dPlace{Sketch3dPlace::Kind::Axis, *q, {}, k};
        }
        if (hit) return *hit;
    }
    const QVector3D base = anchor ? *anchor : cam.center;
    const QVector3D n = cam.direction.normalized();
    const float den = QVector3D::dotProduct(d, n);
    const QVector3D at = std::abs(den) < 1e-12f ? base : o + d * (QVector3D::dotProduct(base - o, n) / den);
    return {Sketch3dPlace::Kind::Free, at, {}, -1};
}

bool Sketch3dTool::mousePress(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return base_.mousePress(e);
    pressed_ = true;
    return true;
}

bool Sketch3dTool::mouseMove(QMouseEvent* e) {
    View* v = host_.view ? host_.view() : nullptr;
    if (v && !(e->buttons() & (Qt::RightButton | Qt::MiddleButton))) {
        hover_ = sketch3dPlaceAt(host_.sketch(), *v, e->position(), host_.vertexAt);
        v->update();
    }
    if (pressed_) return true;
    return base_.mouseMove(e);
}

bool Sketch3dTool::mouseRelease(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || !pressed_) return base_.mouseRelease(e);
    pressed_ = false;
    View* v = host_.view ? host_.view() : nullptr;
    if (!v) return true;
    const Sketch3dPlace pl = sketch3dPlaceAt(host_.sketch(), *v, e->position(), host_.vertexAt);
    if (host_.placed) host_.placed(pl);
    hover_ = sketch3dPlaceAt(host_.sketch(), *v, e->position(), host_.vertexAt);
    v->update();
    return true;
}

bool Sketch3dTool::mouseDoubleClick(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return base_.mouseDoubleClick(e);
    if (host_.finished) host_.finished();
    return true;
}

bool Sketch3dTool::keyPress(QKeyEvent* e) {
    const bool chain = host_.sketch().anchor.has_value();
    if (chain && (e->key() == Qt::Key_Escape || e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)) {
        if (host_.finished) host_.finished();
        if (View* v = host_.view ? host_.view() : nullptr) v->update();
        return true;
    }
    return base_.keyPress(e);
}

void Sketch3dTool::leave() {
    hover_.reset();
    base_.leave();
}

void Sketch3dTool::paint(QPainter& p) {
    base_.paint(p);
    View* v = host_.view ? host_.view() : nullptr;
    if (!v) return;
    const Camera& cam = v->camera();
    const Sketch3dView sk = host_.sketch();
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(COLOR_SK_UNDER.color, CURVE_PX));
    for (const auto& c : sk.curves)
        for (size_t i = 0; i + 1 < c.size(); ++i) p.drawLine(cam.project(c[i]), cam.project(c[i + 1]));
    p.setPen(Qt::NoPen);
    p.setBrush(COLOR_SK_UNDER.color);
    for (const auto& [id, pt] : sk.points) p.drawEllipse(cam.project(pt), POINT_PX / 2, POINT_PX / 2);
    if (hover_) {
        const QColor axisColors[3] = {COLOR_AXIS_X.color, COLOR_AXIS_Y.color, COLOR_AXIS_Z.color};
        const QColor c = hover_->kind == Sketch3dPlace::Kind::Axis ? axisColors[hover_->axis] : COLOR_SNAP.color;
        if (sk.anchor && sk.points.count(*sk.anchor)) {
            p.setPen(QPen(c, RUBBER_PX, Qt::DashLine));
            p.drawLine(cam.project(sk.points.at(*sk.anchor)), cam.project(hover_->at));
        }
        p.setPen(QPen(c, CURVE_PX));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(cam.project(hover_->at), PLACE_PX / 2, PLACE_PX / 2);
    }
    p.restore();
}

}
