// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_sketch/sketch_editor.h"
#include "api_sketch/sketch.h"
#include "api_variables/variables.h"
#include "api/core.h"
#include "api_sketch/sketch_ops.h"
#include "app_widgets/expr_input.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "base_geom/geom2.h"
#include "base_geom/spline.h"

#include <QGuiApplication>

#include <cmath>
#include <map>
#include <numbers>
#include <set>

namespace construe::app {

namespace {

using Motion = api::sketchops::Motion;

bool isTransformTool(SketchTool t) {
    return t == SketchTool::Move || t == SketchTool::Rotate || t == SketchTool::Copy || t == SketchTool::Scale;
}

QString transformHint(SketchTool t, size_t picked) {
    if (picked == 0) return txt(t == SketchTool::Move || t == SketchTool::Copy ? "ui.sketch.transformBase" : "ui.sketch.transformCenter");
    if (t == SketchTool::Move || t == SketchTool::Copy) return txt("ui.sketch.transformTarget");
    if (picked == 1) return txt("ui.sketch.transformFrom");
    return txt(t == SketchTool::Rotate ? "ui.sketch.transformAngle" : "ui.sketch.transformFactor");
}

size_t transformPointCount(SketchTool t) { return t == SketchTool::Move || t == SketchTool::Copy ? 2 : 3; }

}

void SketchEditor::startTransform(Tool t) {
    std::vector<std::string> sel(selection_.begin(), selection_.end());
    if (sel.empty()) {
        startingTransform_ = true;
        startSourcePick(t);
        startingTransform_ = false;
        return;
    }
    startingTransform_ = true;
    setTool(t);
    startingTransform_ = false;
    pending_ = sel;
    for (const auto& id : sel) selection_.insert(id);
    transformPts_.clear();
    toolHint_ = transformHint(t, 0);
    emit hint(toolHint_);
    view_.update();
}

std::optional<Point2> SketchEditor::transformPoint(const QPointF& s) const {
    const Snap sn = snapAt(s, false);
    if (sn.kind != Snap::Kind::None) return sn.at;
    return toLocal(s);
}

std::optional<Motion> SketchEditor::transformMotion(const Point2& p) const {
    if (transformPts_.empty()) return std::nullopt;
    Motion m;
    if (tool_ == Tool::Move || tool_ == Tool::Copy) {
        m.vector = p - transformPts_[0];
        return m;
    }
    if (transformPts_.size() < 2) return std::nullopt;
    const Point2 c = transformPts_[0], a = transformPts_[1] - c, b = p - c;
    m.center = c;
    if (tool_ == Tool::Rotate) {
        if (a.norm() < 1e-12 || b.norm() < 1e-12) return std::nullopt;
        m.kind = Motion::Kind::Rotate;
        m.angle = std::atan2(a.x() * b.y() - a.y() * b.x(), a.dot(b));
        if (m.angle < 0) m.angle += 2 * std::numbers::pi;
        return m;
    }
    if (a.norm() < 1e-12 || b.norm() < 1e-12) return std::nullopt;
    m.kind = Motion::Kind::Scale;
    m.factor = b.norm() / a.norm();
    return m;
}

bool SketchEditor::applyTransform(const Motion& m, int copies) {
    const bool keep = !(QGuiApplication::keyboardModifiers() & Qt::ShiftModifier);
    auto r = api_sketch::of(session_).sketchTransform(pending_, m, copies, keep);
    if (!r) {
        emit commandFailed(r.error(), errorText(r.error()));
        return false;
    }
    const std::vector<std::string> sel = pending_;
    const Tool t = tool_;
    refresh();
    if (t == Tool::Copy) {
        transformPts_.resize(1);
        emit hint(transformHint(t, 1));
        view_.update();
        return true;
    }
    setTool(Tool::Select);
    for (const auto& id : sel) selection_.insert(id);
    emit statusChanged();
    view_.update();
    return true;
}

void SketchEditor::clickTransform(const QPointF& s) {
    if (sourcePick_) {
        clickSource(s);
        return;
    }
    const auto p = transformPoint(s);
    if (!p) return;
    if (transformPts_.size() + 1 < transformPointCount(tool_)) {
        if (transformPts_.size() == 1 && (*p - transformPts_[0]).norm() < 1e-9) return;
        transformPts_.push_back(*p);
        emit hint(transformHint(tool_, transformPts_.size()));
        view_.update();
        return;
    }
    const auto m = transformMotion(*p);
    if (!m) return;
    applyTransform(*m, tool_ == Tool::Copy ? 1 : 0);
}

bool SketchEditor::applyTransformInput() {
    QLineEdit* in = drawInput();
    if (!in || transformPts_.empty()) return false;
    auto vars = api_variables::of(session_);
    auto value = [&](const QString& t, expr::Dim dim) -> std::optional<double> {
        auto q = vars.checkExpression(normalizeExprInput(t.trimmed()), dim);
        if (!q) {
            emit hint(errorText(q.error()));
            return std::nullopt;
        }
        return q->value;
    };
    Motion m;
    int copies = 0;
    const QStringList parts = in->text().split(';');
    if (tool_ == Tool::Move || tool_ == Tool::Copy) {
        if (parts.size() < 2) return false;
        const auto dx = value(parts[0], expr::LENGTH), dy = value(parts[1], expr::LENGTH);
        if (!dx || !dy) return false;
        m.vector = Point2(*dx, *dy);
        if (tool_ == Tool::Copy) {
            copies = 1;
            if (parts.size() > 2) {
                const auto n = value(parts[2], expr::DIMLESS);
                if (!n || *n < 1 || std::abs(*n - std::round(*n)) > 1e-9) return false;
                copies = int(std::lround(*n));
            }
        }
    } else if (tool_ == Tool::Rotate) {
        const auto a = value(parts[0], expr::ANGLE);
        if (!a) return false;
        m.kind = Motion::Kind::Rotate, m.center = transformPts_[0], m.angle = *a;
    } else {
        const auto f = value(parts[0], expr::DIMLESS);
        if (!f) return false;
        m.kind = Motion::Kind::Scale, m.center = transformPts_[0], m.factor = *f;
    }
    return applyTransform(m, copies);
}

std::vector<std::vector<QPointF>> SketchEditor::transformPreview() const {
    std::vector<std::vector<QPointF>> out;
    const auto* d0 = data();
    if (!d0 || sourcePick_ || transformPts_.empty() || transformPts_.size() + 1 < transformPointCount(tool_) || !cursorValid_) return out;
    const auto p = transformPoint(cursor_);
    if (!p) return out;
    const auto m = transformMotion(*p);
    if (!m) return out;
    int n = 0;
    auto plan = api::sketchops::transform(*d0, pending_, *m, tool_ == Tool::Copy ? 1 : 0, true,
                                          [&n](bool) { return "preview" + std::to_string(++n); });
    if (!plan) return out;
    const sketch::SketchData& d = plan->data;
    std::set<std::string> shown;
    if (tool_ == Tool::Copy) shown.insert(plan->created.begin(), plan->created.end());
    else shown.insert(pending_.begin(), pending_.end());
    auto P = [&](const std::string& id) {
        const auto* e = d.findEntity(id);
        return e ? Point2(e->x, e->y) : Point2(0, 0);
    };
    for (const auto& e : d.entities) {
        if (!shown.count(e.id)) continue;
        std::vector<QPointF> pl;
        if (e.type == sketch::EntityType::Line) {
            pl = {toScreen(P(e.p1)), toScreen(P(e.p2))};
        } else if (e.type == sketch::EntityType::Circle || e.type == sketch::EntityType::Arc) {
            const Point2 c = P(e.center);
            double r = e.r, a0 = 0, sw = 2 * std::numbers::pi;
            if (e.type == sketch::EntityType::Arc) {
                const Point2 s0 = P(e.start) - c, s1 = P(e.end) - c;
                r = s0.norm();
                a0 = std::atan2(s0.y(), s0.x());
                sw = geom2::ccwSweepPositive(a0, std::atan2(s1.y(), s1.x()));
            }
            for (int i = 0; i <= 64; ++i) pl.push_back(toScreen(c + r * Point2(std::cos(a0 + sw * i / 64), std::sin(a0 + sw * i / 64))));
        } else if (sketch::isEllipseType(e.type)) {
            const Point2 c = P(e.center), ax(std::cos(e.angle), std::sin(e.angle)), ay(-ax.y(), ax.x());
            double t0 = 0, sw = 2 * std::numbers::pi;
            if (e.type == sketch::EntityType::EllipseArc && e.rx > 0 && e.ry > 0) {
                auto param = [&](const Point2& q) { const Point2 w = q - c; return std::atan2(w.dot(ay) / e.ry, w.dot(ax) / e.rx); };
                t0 = param(P(e.start));
                sw = geom2::ccwSweepPositive(t0, param(P(e.end)));
            }
            for (int i = 0; i <= 64; ++i) {
                const double t = t0 + sw * i / 64;
                pl.push_back(toScreen(c + e.rx * std::cos(t) * ax + e.ry * std::sin(t) * ay));
            }
        } else if (sketch::isSplineType(e.type)) {
            for (const auto& q : e.poles) pl.push_back(toScreen(P(q)));
        } else if (e.type == sketch::EntityType::Point) {
            const QPointF q = toScreen(Point2(e.x, e.y));
            pl = {q + QPointF(-3, 0), q + QPointF(3, 0)};
        }
        if (!pl.empty()) out.push_back(std::move(pl));
    }
    return out;
}

}
