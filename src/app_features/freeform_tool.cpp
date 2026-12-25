// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/freeform_tool.h"

#include "app_widgets/theme.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>

#include <algorithm>
#include <cmath>
#include <limits>

namespace construe::app {

namespace {

constexpr double CAGE_EDGE_PX = 1.2;
constexpr double CAGE_SHARP_EDGE_PX = 2.6;
constexpr double CAGE_NODE_PX = 7;
constexpr double CAGE_SELECTED_NODE_PX = 10;
constexpr int CAGE_MIRROR_ALPHA = 90;
constexpr int CAGE_PROBLEM_ALPHA = 110;

}

std::optional<std::string> cageNodeAt(const FreeformCageView& cage, const Camera& camera, const QPointF& s) {
    std::optional<std::string> best;
    double bestDepth = std::numeric_limits<double>::infinity();
    for (const auto& [n, p] : cage.nodes) {
        double depth = 0;
        const QPointF q = camera.project(p, &depth);
        if (std::hypot(q.x() - s.x(), q.y() - s.y()) > PICK_POINT_PX || depth >= bestDepth) continue;
        bestDepth = depth;
        const auto it = cage.sampleOf.find(n);
        best = it != cage.sampleOf.end() ? it->second : n;
    }
    return best;
}

QVector3D screenParallelMove(const Camera& camera, const QVector3D& node0, const QPointF& press, const QPointF& at) {
    const QVector3D n = camera.direction.normalized();
    auto hit = [&](const QPointF& s) {
        QVector3D o, d;
        camera.ray(s, o, d);
        const float den = QVector3D::dotProduct(d, n);
        if (std::abs(den) < 1e-12f) return node0;
        const float t = QVector3D::dotProduct(node0 - o, n) / den;
        return o + d * t;
    };
    return node0 + (hit(at) - hit(press));
}

void FreeformTool::setCage(FreeformCageView cage) {
    cage_ = std::move(cage);
    std::erase_if(selected_, [&](const std::string& n) { return !cage_.nodes.count(n); });
}

void FreeformTool::setShownPositions(std::map<std::string, QVector3D> moved) { moved_ = std::move(moved); }

void FreeformTool::setSelectedNodes(std::vector<std::string> nodes) { selected_ = std::move(nodes); }

QVector3D FreeformTool::shown(const std::string& n) const {
    if (const auto it = moved_.find(n); it != moved_.end()) return it->second;
    const auto it = cage_.nodes.find(n);
    return it != cage_.nodes.end() ? it->second : QVector3D();
}

void FreeformTool::cancel() {
    const bool was = dragging_;
    dragging_ = false;
    if (!node_.empty()) swallowRelease_ = true;
    node_.clear();
    moved_.clear();
    if (was && host_.cancelled) host_.cancelled();
}

bool FreeformTool::mousePress(QMouseEvent* e) {
    swallowRelease_ = false;
    if (e->button() != Qt::LeftButton) return base_.mousePress(e);
    View* v = host_.view ? host_.view() : nullptr;
    const auto n = v ? cageNodeAt(cage_, v->camera(), e->position()) : std::nullopt;
    if (!n) return base_.mousePress(e);
    node_ = *n;
    press_ = e->position();
    node0_ = cage_.nodes.at(*n);
    dragging_ = false;
    return true;
}

bool FreeformTool::mouseMove(QMouseEvent* e) {
    if (node_.empty()) return base_.mouseMove(e);
    if (!(e->buttons() & Qt::LeftButton)) return true;
    if (!dragging_ && (e->position() - press_).manhattanLength() <= DRAG_THRESHOLD_PX) return true;
    dragging_ = true;
    View* v = host_.view ? host_.view() : nullptr;
    if (!v) return true;
    const QVector3D at = screenParallelMove(v->camera(), node0_, press_, e->position());
    if (host_.dragged) host_.dragged(node_, at);
    v->update();
    return true;
}

bool FreeformTool::mouseRelease(QMouseEvent* e) {
    if (swallowRelease_ && e->button() == Qt::LeftButton) {
        swallowRelease_ = false;
        return true;
    }
    if (node_.empty() || e->button() != Qt::LeftButton) return base_.mouseRelease(e);
    const std::string n = node_;
    node_.clear();
    if (!dragging_) {
        if (host_.nodeClicked) host_.nodeClicked(n, e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier));
        return true;
    }
    dragging_ = false;
    View* v = host_.view ? host_.view() : nullptr;
    const QVector3D at = v ? screenParallelMove(v->camera(), node0_, press_, e->position()) : node0_;
    if (host_.released) host_.released(n, at);
    return true;
}

bool FreeformTool::keyPress(QKeyEvent* e) {
    if (e->key() == Qt::Key_Escape && !node_.empty()) {
        cancel();
        if (View* v = host_.view ? host_.view() : nullptr) v->update();
        return true;
    }
    return base_.keyPress(e);
}

void FreeformTool::paint(QPainter& p) {
    View* v = host_.view ? host_.view() : nullptr;
    if (v && !cage_.nodes.empty()) {
        const Camera& cam = v->camera();
        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        auto at = [&](const std::string& n) { return cam.project(shown(n)); };
        QColor problem = COLOR_ERROR.color;
        problem.setAlpha(CAGE_PROBLEM_ALPHA);
        p.setPen(Qt::NoPen);
        p.setBrush(problem);
        for (const auto& s : cage_.problemSides) p.drawPolygon(QPolygonF{at(s[0]), at(s[1]), at(s[2]), at(s[3])});
        p.setBrush(Qt::NoBrush);
        for (const auto& e : cage_.edges) {
            QColor c = COLOR_INFO.color;
            if (cage_.mirrored(e.a) && cage_.mirrored(e.b)) c.setAlpha(CAGE_MIRROR_ALPHA);
            p.setPen(QPen(c, e.sharp ? CAGE_SHARP_EDGE_PX : CAGE_EDGE_PX));
            p.drawLine(at(e.a), at(e.b));
        }
        p.setPen(Qt::NoPen);
        for (const auto& [n, pos] : cage_.nodes) {
            (void)pos;
            QColor c = COLOR_INFO.color;
            if (cage_.mirrored(n)) c.setAlpha(CAGE_MIRROR_ALPHA);
            const bool sel = std::find(selected_.begin(), selected_.end(), n) != selected_.end();
            if (sel) c = COLOR_SELECTED.color;
            p.setBrush(c);
            const double r = (sel ? CAGE_SELECTED_NODE_PX : CAGE_NODE_PX) / 2;
            p.drawEllipse(at(n), r, r);
        }
        p.restore();
    }
    base_.paint(p);
}

}
