// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_sketch/sketch_editor.h"
#include "api_sketch/sketch.h"
#include "api_variables/variables.h"
#include "api/core.h"

#include "api_sketch/sketch_ops.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "base_geom/geom2.h"
#include "base_geom/spline.h"

#include <cmath>
#include <map>
#include <numbers>
#include <set>

namespace construe::app {

namespace {
std::vector<std::string> curvePoints(const sketch::Entity& e) {
    std::vector<std::string> v;
    for (const auto* p : {&e.p1, &e.p2, &e.center, &e.start, &e.end})
        if (!p->empty()) v.push_back(*p);
    v.insert(v.end(), e.poles.begin(), e.poles.end());
    return v;
}
}

void SketchEditor::startPattern(bool circular) {
    const auto* d = data();
    if (!d) return;
    std::map<std::string, std::string> owner;
    for (const auto& e : d->entities)
        for (const auto& p : curvePoints(e)) owner[p] = e.id;
    std::vector<std::string> src;
    auto add = [&](const std::string& id) {
        if (std::find(src.begin(), src.end(), id) == src.end()) src.push_back(id);
    };
    for (const auto& id : selection_) {
        const auto* e = d->findEntity(id);
        if (!e) continue;
        if (e->type == sketch::EntityType::Point) {
            const auto o = owner.find(id);
            if (o == owner.end()) add(id);
            else if (const auto* c = d->findEntity(o->second); c && c->type != sketch::EntityType::Text) add(c->id);
        } else if (api::sketchops::acceptsElement(*d, sketch::SketchOp::LinearPattern, id)) {
            add(id);
        }
    }
    if (src.empty()) {
        startSourcePick(circular ? Tool::PatternCircular : Tool::PatternLinear);
        return;
    }
    setTool(circular ? Tool::PatternCircular : Tool::PatternLinear);
    pending_ = src;
    for (const auto& id : src) selection_.insert(id);
    if (circular) {
        emit hint(txt("ui.sketch.clickTheCenterASketch"));
        view_.update();
        return;
    }
    double minx = 1e300, maxx = -1e300, miny = 1e300, maxy = -1e300;
    auto grow = [&](double x, double y) { minx = std::min(minx, x), maxx = std::max(maxx, x), miny = std::min(miny, y), maxy = std::max(maxy, y); };
    for (const auto& id : src) {
        const auto* e = d->findEntity(id);
        if (e->type == sketch::EntityType::Point) grow(e->x, e->y);
        for (const auto& pid : curvePoints(*e))
            if (const auto* p = d->findEntity(pid)) {
                const double r = e->type == sketch::EntityType::Circle ? e->r : sketch::isEllipseType(e->type) ? std::max(e->rx, e->ry) : 0;
                grow(p->x - r, p->y - r), grow(p->x + r, p->y + r);
            }
    }
    const double extent = std::max(maxx - minx, maxy - miny);
    const double mm = extent > 1e-9 ? extent * PATTERN_STEP_FACTOR : PATTERN_STEP_DEFAULT_MM;
    const auto u = api_variables::of(session_).units();
    PatternBoxValues v;
    v.step1 = v.step2 = plainNumber(mm / expr::lengthFactor(u.length));
    v.angle2 = plainNumber(std::numbers::pi / 2 / expr::angleFactor(u.angle));
    v.angle1 = "0";
    openPatternBox(v, {});
}

void SketchEditor::clickPatternCenter(const QPointF& s) {
    const ToolTarget t = toolTargetAt(s);
    const Hit h = t.hit;
    if (h.kind != Hit::Kind::Point || std::find(pending_.begin(), pending_.end(), h.id) != pending_.end()) {
        emit hint(txt("ui.sketch.requiredSketchPointOrOrigin"));
        return;
    }
    const auto u = api_variables::of(session_).units();
    PatternBoxValues v;
    v.circular = true;
    v.center = h.id;
    v.angle = plainNumber(2 * std::numbers::pi / expr::angleFactor(u.angle));
    openPatternBox(v, {});
}

void SketchEditor::clickPatternLine(const QPointF& s) {
    if (!patternBox_->widget()->isVisible() || (!patternBox_->pickingLine() && !patternBox_->pickingLine2())) return;
    const std::string id = toolTargetId(toolTargetAt(s));
    const auto d = dataWithProjections();
    const auto* e = id.empty() ? nullptr : d.findEntity(id);
    const auto* g = e ? d.groupOfMember(e->id) : nullptr;
    const bool sketchLine = e && api::sketchops::patternAxis(d, e->id) && !(g && g->id == patternEditing_);
    const bool modelLine = id.rfind("srce:", 0) == 0 && sourceLine(id.substr(5));
    if (!sketchLine && !modelLine) {
        emit hint(txt("ui.sketch.requiredSketchLineOrAxis"));
        return;
    }
    if (patternBox_->pickingLine2()) patternBox_->setLine2(id);
    else patternBox_->setLine(id);
    emit hint("");
    view_.update();
}

bool SketchEditor::previewModelRefs(sketch::SketchData& sd, Json& params) const {
    int n = 0;
    for (const char* key : {"line", "line2", "center"}) {
        if (!params.contains(key) || !params[key].is_string()) continue;
        const std::string v = params[key].get<std::string>();
        if (v.rfind("srce:", 0) != 0 && v.rfind("srcv:", 0) != 0) continue;
        const std::string source = v.substr(5);
        std::string id;
        for (const auto& e : sd.entities)
            if (e.type == sketch::EntityType::Projected && e.source == source) id = e.id;
        if (id.empty()) {
            auto pr = api_sketch::of(session_).projectionPreview(feature_, {source});
            if (!pr || pr->empty() || !pr->front()) return false;
            id = "~pattern" + std::to_string(++n);
            sketch::Entity e;
            e.id = id, e.type = sketch::EntityType::Projected, e.source = source, e.construction = true;
            sd.entities.push_back(e);
            sd.projections[id] = *pr->front();
        }
        params[key] = id;
    }
    return true;
}

void SketchEditor::openPatternBox(const PatternBoxValues& v, const std::string& editing) {
    patternEditing_ = editing;
    patternBox_->open(cursor_.toPoint(), v, !editing.empty());
    emit hint("");
    view_.update();
}

void SketchEditor::patternAccepted() {
    auto& s = session_;
    Json params = patternBox_->params();
    const bool circular = patternBox_->values().circular;
    Status st = okStatus();
    api::core(s).beginGroup(circular ? "undo.group.sketchPatternCircular" : "undo.group.sketchPatternLinear");
    for (const char* key : {"line", "line2", "center"}) {
        if (!st || !params.contains(key) || !params[key].is_string()) continue;
        const std::string v = params[key].get<std::string>();
        if (v.rfind("srce:", 0) != 0 && v.rfind("srcv:", 0) != 0) continue;
        Json items = Json::array();
        const std::string tmp = projectionFor(items, v.substr(5));
        if (items.empty()) {
            params[key] = tmp;
            continue;
        }
        auto r = api_sketch::of(s).sketchAdd(items);
        if (!r) st = r.error();
        else params[key] = r->at(tmp);
    }
    if (!st) {
    } else if (patternEditing_.empty()) {
        auto r = api_sketch::of(s).sketchGroupCreate(patternBox_->type(), pending_, params);
        if (!r) st = r.error();
    } else {
        st = api_sketch::of(s).sketchGroupUpdate(patternEditing_, pending_, params);
    }
    api::core(s).endGroup();
    if (!st) {
        if (const auto* n = st.error().stringParam("name")) patternBox_->markError(*n);
        emit commandFailed(st.error());
        return;
    }
    patternClosed();
    refresh();
}

void SketchEditor::patternClosed() {
    patternBox_->widget()->hide();
    patternEditing_.clear();
    pending_.clear();
    setTool(Tool::Select);
    view_.setFocus();
}

bool SketchEditor::selectionHasGroupMember() const {
    const auto* d = data();
    if (!d) return false;
    for (const auto& id : selection_)
        if (d->groupOfMember(id)) return true;
    return false;
}

void SketchEditor::unlinkSelection() {
    const auto* d = data();
    if (!d) return;
    std::vector<std::string> groups;
    for (const auto& id : selection_)
        if (const auto* g = d->groupOfMember(id); g && std::find(groups.begin(), groups.end(), g->id) == groups.end()) groups.push_back(g->id);
    if (groups.empty()) {
        emit hint(txt("ui.sketch.selectAPatternElement"));
        return;
    }
    auto& s = session_;
    api::core(s).beginGroup("undo.group.sketchUnlink");
    for (const auto& g : groups)
        if (auto r = api_sketch::of(s).sketchGroupUnlink(g); !r) emit commandFailed(r.error());
    api::core(s).endGroup();
    refresh();
}

std::vector<std::vector<QPointF>> SketchEditor::patternPreview() const {
    std::vector<std::vector<QPointF>> out;
    if (!patternBox_->widget()->isVisible() || !data()) return out;
    sketch::SketchData d = dataWithProjections();
    Json params = patternBox_->params();
    if (!previewModelRefs(d, params)) return out;
    auto items = api::sketchops::groupItems(d, patternBox_->type(), pending_, params, api_variables::of(session_).units(),
                                            api_variables::of(session_).variableValues().env());
    if (!items) return out;
    std::map<std::string, Point2> pts;
    for (const auto& it : *items)
        if (it.entity && it.entity->type == sketch::EntityType::Point) pts["@" + it.role] = Point2(it.entity->x, it.entity->y);
    auto P = [&](const std::string& ref) { return pts.count(ref) ? pts.at(ref) : Point2(0, 0); };
    for (const auto& it : *items) {
        if (!it.entity) continue;
        const auto& e = *it.entity;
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
            spline::Curve sc;
            for (const auto& q : e.poles) sc.poles.push_back(P(q));
            sc.weights = e.weights;
            if (e.type == sketch::EntityType::Bezier) {
                sc = spline::bezier(sc.poles, e.weights);
            } else {
                sc.degree = e.degree, sc.knots = e.knots, sc.mults = e.mults, sc.periodic = e.periodic;
            }
            if (spline::validate(sc).empty()) {
                const spline::Flat fl = spline::expand(sc);
                for (int i = 0; i <= 64; ++i) pl.push_back(toScreen(spline::eval(fl, fl.a + (fl.b - fl.a) * i / 64)));
            }
        } else if (e.type == sketch::EntityType::Point) {
            const auto slash = it.role.find('/');
            if (slash == std::string::npos || std::find(pending_.begin(), pending_.end(), it.role.substr(slash + 1)) == pending_.end()) continue;
            const QPointF q = toScreen(Point2(e.x, e.y));
            pl = {q + QPointF(-3, 0), q + QPointF(3, 0)};
        }
        if (!pl.empty()) out.push_back(std::move(pl));
    }
    return out;
}

}
