// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_sketch/sketch_editor.h"
#include "api_sketch/sketch.h"
#include "api_variables/variables.h"
#include "api/core.h"
#include "app_widgets/command_menu.h"

#include "api_sketch/sketch_ops.h"
#include "base_geom/geom2.h"
#include "app_widgets/expr_input.h"
#include "app_widgets/messages.h"
#include "app_sketch/sketch_picker.h"
#include "app_widgets/theme.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "base_geom/spline.h"
#include "sketch/offset.h"
#include "sketch/sketch.h"

#include <QMenu>

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

namespace construe::app {

namespace {

struct CurveGeom {
    enum Kind { Line, Arc, Circle, Spline } kind = Line;
    Point2 a = Point2::Zero(), b = Point2::Zero(), c = Point2::Zero();
    double r = 0;
    std::vector<Point2> pts;
};

std::vector<Point2> splinePolyline(const spline::Curve& c) {
    std::vector<Point2> v;
    if (!spline::validate(c).empty()) return v;
    const spline::Flat f = spline::expand(c);
    const auto br = spline::breaks(f);
    v.push_back(spline::eval(f, br.front()));
    for (size_t k = 0; k + 1 < br.size(); ++k)
        for (int i = 1; i <= 16; ++i) v.push_back(spline::eval(f, br[k] + (br[k + 1] - br[k]) * i / 16));
    return v;
}

std::optional<CurveGeom> curveGeom(const sketch::SketchData& d, const std::string& id) {
    const auto* e = d.findEntity(id);
    if (!e) return std::nullopt;
    auto P = [&](const std::string& p) {
        const auto* q = d.findEntity(p);
        return q ? Point2(q->x, q->y) : Point2(0, 0);
    };
    CurveGeom g;
    if (e->type == sketch::EntityType::Line) {
        g.kind = CurveGeom::Line, g.a = P(e->p1), g.b = P(e->p2);
    } else if (e->type == sketch::EntityType::Arc) {
        g.kind = CurveGeom::Arc, g.c = P(e->center), g.a = P(e->start), g.b = P(e->end), g.r = (g.a - g.c).norm();
    } else if (e->type == sketch::EntityType::Circle) {
        g.kind = CurveGeom::Circle, g.c = P(e->center), g.r = e->r;
    } else if (e->type == sketch::EntityType::Bezier || e->type == sketch::EntityType::BSpline) {
        g.kind = CurveGeom::Spline, g.pts = splinePolyline(sketch::splineCurve(*e, sketch::SolvedState{}, &d));
        if (g.pts.empty()) return std::nullopt;
    } else if (e->type == sketch::EntityType::Projected) {
        const auto it = d.projections.find(id);
        if (it == d.projections.end()) return std::nullopt;
        const auto& p = it->second;
        if (p.kind == sketch::Projection::Kind::Line) g.kind = CurveGeom::Line, g.a = Point2(p.x1, p.y1), g.b = Point2(p.x2, p.y2);
        else if (p.kind == sketch::Projection::Kind::Arc)
            g.kind = CurveGeom::Arc, g.c = Point2(p.cx, p.cy), g.r = p.r, g.a = Point2(p.sx, p.sy), g.b = Point2(p.ex, p.ey);
        else if (p.kind == sketch::Projection::Kind::Circle) g.kind = CurveGeom::Circle, g.c = Point2(p.cx, p.cy), g.r = p.r;
        else return std::nullopt;
    } else {
        return std::nullopt;
    }
    return g;
}

std::vector<Point2> polyline(const CurveGeom& g) {
    if (g.kind == CurveGeom::Line) return {g.a, g.b};
    if (g.kind == CurveGeom::Spline) return g.pts;
    double a0 = 0, sw = 2 * std::numbers::pi;
    if (g.kind == CurveGeom::Arc) {
        a0 = std::atan2((g.a - g.c).y(), (g.a - g.c).x());
        sw = geom2::ccwSweepPositive(a0, std::atan2((g.b - g.c).y(), (g.b - g.c).x()));
    }
    std::vector<Point2> v;
    for (int i = 0; i <= 64; ++i) v.push_back(g.c + g.r * Point2(std::cos(a0 + sw * i / 64), std::sin(a0 + sw * i / 64)));
    return v;
}

}

std::string SketchEditor::offsetCurveAt(const QPointF& s) const {
    const Hit h = hitAt(s);
    const sketch::SketchData d = dataWithProjections();
    const auto* e = h.kind == Hit::Kind::Curve ? d.findEntity(h.id) : nullptr;
    if (!e || !curveGeom(d, e->id)) return {};
    if (e->construction) {
        const auto g = geo();
        for (const auto& c : d.entities)
            if (!c.construction && c.type != sketch::EntityType::Projected && curveGeom(d, c.id) && g.distToEntity(c, s) <= PICK_CURVE_PX)
                return c.id;
    }
    return e->id;
}

void SketchEditor::startOffset() {
    const sketch::SketchData d = dataWithProjections();
    std::vector<std::string> sel;
    for (const auto& id : selection_)
        if (curveGeom(d, id)) sel.push_back(id);
    setTool(Tool::Offset);
    pending_.clear();
    offsetSide_ = 1;
    if (sel.empty()) {
        emit hint(text("ui.offset.pick"));
        return;
    }
    pending_ = sel;
    for (const auto& id : sel) selection_.insert(id);
    emit hint(text("ui.offset.side"));
    view_.update();
}

void SketchEditor::startOffsetEdit(const std::string& groupId, const QPointF& at) {
    const auto* g = data() ? data()->findGroup(groupId) : nullptr;
    if (!g || g->type != "offset") return;
    const std::vector<std::string> sources = g->sources;
    const auto it = g->params.find("distance");
    const QString value = it == g->params.end() ? QString() : QString::fromStdString(it->second.text);
    setTool(Tool::Offset);
    offsetEditing_ = groupId;
    pending_ = sources;
    selection_.clear();
    for (const auto& id : sources) selection_.insert(id);
    offsetContour_ = true;
    offsetSide_ = 1;
    openOffsetValue(at, value, "ui.offset.edit");
}

void SketchEditor::openOffsetValue(const QPointF& s, const QString& value, const char* hintKey) {
    if (const auto p = toLocal(s)) clicks_ = {*p};
    cursor_ = s;
    openDrawInput(value, expr::LENGTH, true);
    connect(drawInput(), &QLineEdit::textChanged, &view_, static_cast<void (QWidget::*)()>(&QWidget::update), Qt::UniqueConnection);
    emit hint(text(hintKey));
    view_.update();
}

void SketchEditor::offsetChoice(const std::string& curve, const QPointF& s) {
    const auto contour = api::sketchops::contourOf(dataWithProjections(), curve);
    QMenu menu(&view_);
    menu.setObjectName("offsetMenu");
    QAction* seg = addCommandItem(menu, "offsetSegment");
    QAction* con = addCommandItem(menu, "offsetContour");
    con->setEnabled(!contour.empty());
    if (contour.empty()) con->setToolTip(text("ui.offset.notClosed"));
    QAction* chosen = menu.exec(view_.mapToGlobal(s.toPoint()));
    if (chosen == seg) {
        pending_ = {curve};
        selection_ = {curve};
        emit hint(text("ui.offset.side"));
    } else if (chosen == con) {
        pending_ = contour;
        selection_.clear();
        for (const auto& id : contour) selection_.insert(id);
        offsetContour_ = true;
        offsetSide_ = 1;
        const auto u = api_variables::of(session_).units();
        openOffsetValue(s, plainNumber(2 / expr::lengthFactor(u.length)), "ui.offset.contourValue");
    }
    view_.update();
}

void SketchEditor::setOffsetEdges(std::vector<std::string> edges) {
    offsetEdges_ = std::move(edges);
    offsetEdgeGeometry_.clear();
    if (offsetEdges_.empty()) return;
    if (auto g = api_sketch::of(session_).projectionPreview(feature_, offsetEdges_))
        for (size_t i = 0; i < offsetEdges_.size() && i < g->size(); ++i)
            if ((*g)[i]) offsetEdgeGeometry_[offsetEdges_[i]] = *(*g)[i];
}

void SketchEditor::clickOffset(const QPointF& s) {
    const auto p = toLocal(s);
    if (!data() || !p) return;
    if (offsetContour_) {
        if (ctrlHeld_) toggleOffsetSource(s);
        if (drawInput()) drawInput()->setFocus();
        return;
    }
    if (pending_.empty()) {
        if (const std::string curve = offsetCurveAt(s); !curve.empty()) {
            offsetChoice(curve, s);
            return;
        }
        const PickTarget t = view_.pickAt(s.toPoint(), false, true, false);
        if (t.kind == PickTarget::Kind::Edge) {
            auto c = api_sketch::of(session_).sketchEdgeContour(feature_, t.name);
            if (!c || c->empty()) {
                emit hint(text("ui.offset.notClosed"));
                return;
            }
            std::vector<std::string> edges;
            for (const auto& name : *c) {
                std::string proj;
                for (const auto& e : data()->entities)
                    if (e.type == sketch::EntityType::Projected && e.source == name) proj = e.id;
                if (proj.empty()) edges.push_back(name);
                else pending_.push_back(proj);
            }
            setOffsetEdges(edges);
            selection_.clear();
            for (const auto& id : pending_) selection_.insert(id);
            offsetContour_ = true;
            offsetSide_ = 1;
            const auto u = api_variables::of(session_).units();
            openOffsetValue(s, plainNumber(2 / expr::lengthFactor(u.length)), "ui.offset.contourValue");
            return;
        }
        emit hint(text("ui.offset.pick"));
        return;
    }
    const sketch::SketchData d = dataWithProjections();
    std::string best;
    double bestD = 1e300, dist = 0;
    int side = 1;
    for (const auto& id : pending_) {
        const auto g = curveGeom(d, id);
        if (!g) continue;
        double dd = 0, signedD = 0;
        if (g->kind == CurveGeom::Line) {
            const Point2 ab = g->b - g->a, u = ab.normalized(), w = *p - g->a;
            const double t = std::clamp(w.dot(ab) / std::max(ab.squaredNorm(), 1e-300), 0.0, 1.0);
            dd = (*p - (g->a + ab * t)).norm();
            signedD = u.x() * w.y() - u.y() * w.x();
        } else if (g->kind == CurveGeom::Spline) {
            dd = 1e300;
            for (size_t i = 0; i + 1 < g->pts.size(); ++i) {
                const Point2 ab = g->pts[i + 1] - g->pts[i], w = *p - g->pts[i];
                if (!(ab.squaredNorm() > 0)) continue;
                const double t = std::clamp(w.dot(ab) / ab.squaredNorm(), 0.0, 1.0);
                const double di = (*p - (g->pts[i] + ab * t)).norm();
                if (di >= dd) continue;
                const Point2 u = ab.normalized();
                dd = di, signedD = (u.x() * w.y() - u.y() * w.x()) >= 0 ? di : -di;
            }
        } else {
            signedD = g->r - (*p - g->c).norm();
            dd = std::abs(signedD);
        }
        if (dd < bestD) bestD = dd, best = id, side = signedD >= 0 ? 1 : -1, dist = std::abs(signedD);
    }
    if (best.empty()) return;
    offsetSide_ = api::sketchops::offsetSign(d, pending_, best, side);
    if (offsetSide_ == 0) {
        emit hint(text("ui.offset.pick"));
        return;
    }
    const auto u = api_variables::of(session_).units();
    openOffsetValue(s, plainNumber(std::max(dist, 1e-3) / expr::lengthFactor(u.length)), "ui.offset.side");
}

void SketchEditor::toggleOffsetSource(const QPointF& s) {
    const auto* d = data();
    const auto* edited = d && !offsetEditing_.empty() ? d->findGroup(offsetEditing_) : nullptr;
    auto toggle = [&](const std::string& id) {
        if (edited && edited->hasMember(id)) return;
        const auto it = std::find(pending_.begin(), pending_.end(), id);
        if (it == pending_.end()) {
            pending_.push_back(id);
            selection_.insert(id);
        } else if (pending_.size() + offsetEdges_.size() > 1) {
            pending_.erase(it);
            selection_.erase(id);
        }
    };
    const Hit h = hitAt(s);
    if (const sketch::SketchData dd = dataWithProjections(); h.kind == Hit::Kind::Curve && curveGeom(dd, h.id)) {
        toggle(h.id);
    } else if (const PickTarget t = view_.pickAt(s.toPoint(), false, true, false); t.kind == PickTarget::Kind::Edge) {
        std::string proj;
        for (const auto& e : d->entities)
            if (e.type == sketch::EntityType::Projected && e.source == t.name) proj = e.id;
        if (!proj.empty()) {
            toggle(proj);
        } else {
            std::vector<std::string> edges = offsetEdges_;
            const auto it = std::find(edges.begin(), edges.end(), t.name);
            if (it == edges.end()) edges.push_back(t.name);
            else if (pending_.size() + edges.size() > 1) edges.erase(it);
            setOffsetEdges(edges);
        }
    }
    view_.update();
}

sketch::SketchData SketchEditor::offsetData(std::vector<std::string>& sources) const {
    sketch::SketchData sd = dataWithProjections();
    sources = pending_;
    int k = 0;
    for (const auto& name : offsetEdges_) {
        const auto it = offsetEdgeGeometry_.find(name);
        if (it == offsetEdgeGeometry_.end()) continue;
        sketch::Entity e;
        e.id = "~offset" + std::to_string(++k);
        e.type = sketch::EntityType::Projected;
        e.source = name;
        e.construction = true;
        sd.entities.push_back(e);
        sd.projections[e.id] = it->second;
        sources.push_back(e.id);
    }
    return sd;
}

namespace {
std::string signedText(const std::string& typed, double value, int side, api::Session& s) {
    if (side > 0) return typed;
    std::string t = typed;
    while (!t.empty() && t.front() == ' ') t.erase(t.begin());
    if (!t.empty() && t.front() == '-')
        if (auto q = api_variables::of(s).checkExpression(t.substr(1), expr::LENGTH); q && std::abs(q->value + value) <= 1e-9 * std::max(1.0, std::abs(value)))
            return t.substr(1);
    return "-(" + typed + ")";
}
}

std::vector<std::vector<QPointF>> SketchEditor::offsetPreview(std::vector<std::vector<QPointF>>& edges) const {
    std::vector<std::vector<QPointF>> out;
    auto screen = [&](const std::vector<Point2>& v) {
        std::vector<QPointF> pl;
        for (const auto& q : v) pl.push_back(toScreen(q));
        return pl;
    };
    std::vector<std::string> sources;
    const sketch::SketchData sd = offsetData(sources);
    for (size_t i = pending_.size(); i < sources.size(); ++i)
        if (const auto g = curveGeom(sd, sources[i])) edges.push_back(screen(polyline(*g)));
    if (!drawInput() || !drawInput()->isVisible() || sources.empty()) return out;
    auto& s = session_;
    const std::string typed = normalizeExprInput(drawInput()->text());
    const auto q = api_variables::of(s).checkExpression(typed, expr::LENGTH);
    if (!q) return out;
    auto items = api::sketchops::groupItems(sd, "offset", sources, Json{{"distance", signedText(typed, q->value, offsetSide_, s)}},
                                            api_variables::of(s).units(), api_variables::of(s).variableValues().env());
    if (!items) return out;
    std::map<std::string, Point2> pts;
    for (const auto& it : *items)
        if (it.entity && it.entity->type == sketch::EntityType::Point) pts["@" + it.role] = Point2(it.entity->x, it.entity->y);
    auto P = [&](const std::string& ref) { return pts.count(ref) ? pts.at(ref) : Point2(0, 0); };
    for (const auto& it : *items) {
        if (!it.entity) continue;
        const auto& e = *it.entity;
        CurveGeom g;
        if (e.type == sketch::EntityType::Line) g.kind = CurveGeom::Line, g.a = P(e.p1), g.b = P(e.p2);
        else if (e.type == sketch::EntityType::Arc) g.kind = CurveGeom::Arc, g.c = P(e.center), g.a = P(e.start), g.b = P(e.end), g.r = (g.a - g.c).norm();
        else if (e.type == sketch::EntityType::Circle) g.kind = CurveGeom::Circle, g.c = P(e.center), g.r = e.r;
        else if (e.type == sketch::EntityType::BSpline) {
            spline::Curve c;
            for (const auto& q : e.poles) c.poles.push_back(P(q));
            c.degree = e.degree, c.knots = e.knots, c.mults = e.mults, c.periodic = e.periodic;
            g.kind = CurveGeom::Spline, g.pts = splinePolyline(c);
        } else continue;
        out.push_back(screen(polyline(g)));
    }
    return out;
}

bool SketchEditor::applyOffsetInput() {
    auto& s = session_;
    const std::string typed = normalizeExprInput(drawInput()->text());
    const auto q = api_variables::of(s).checkExpression(typed, expr::LENGTH);
    if (!q || !(std::abs(q->value) > sketch::OFFSET_MIN)) {
        emit hint(q ? text("ui.status.tooSmall") : errorText(q.error()));
        return false;
    }
    const Json params = {{"distance", signedText(typed, q->value, offsetSide_, s)}};
    std::vector<std::string> trial;
    const sketch::SketchData sd = offsetData(trial);
    if (auto items = api::sketchops::groupItems(sd, "offset", trial, params, api_variables::of(s).units(), api_variables::of(s).variableValues().env()); !items) {
        emit commandFailed(items.error(), items.error().code == "API_INVALID_ARGUMENT" ? text("ui.offset.impossible") : QString());
        return false;
    }
    api::core(s).beginGroup("undo.group.offset");
    std::vector<std::string> sources = pending_;
    Status st = okStatus();
    if (!offsetEdges_.empty()) {
        Json items = Json::array();
        for (size_t i = 0; i < offsetEdges_.size(); ++i)
            items.push_back({{"id", "t" + std::to_string(i + 1)}, {"type", "projected"}, {"source", offsetEdges_[i]}, {"construction", true}});
        if (auto r = api_sketch::of(s).sketchAdd(items)) {
            for (size_t i = 0; i < offsetEdges_.size(); ++i)
                if (const auto it = r->find("t" + std::to_string(i + 1)); it != r->end()) sources.push_back(it->second);
        } else {
            st = r.error();
        }
    }
    if (st) {
        if (offsetEditing_.empty()) {
            if (auto r = api_sketch::of(s).sketchGroupCreate("offset", sources, params); !r) st = r.error();
        } else {
            st = api_sketch::of(s).sketchGroupUpdate(offsetEditing_, sources, params);
        }
    }
    api::core(s).endGroup();
    if (!st) emit commandFailed(st.error(), st.error().code == "API_INVALID_ARGUMENT" ? text("ui.offset.impossible") : QString());
    setTool(Tool::Select);
    refresh();
    return true;
}

}
