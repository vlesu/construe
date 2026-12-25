// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_drawing/drawing_constructions.h"
#include "api_drawing/drawings.h"
#include "api_drawing/presentation.h"

#include "app_widgets/messages.h"
#include "app_drawing/sheet_print.h"
#include "app_widgets/theme.h"

#include "base_geom/geom2.h"
#include "base_geom/tolerance.h"
#include "drawing_annotate/dimensioning.h"
#include "api_drawing/drawing_types.h"
#include "doc/model.h"
#include "base_geom/math.h"

#include <QFormLayout>
#include <QGuiApplication>
#include <QPainter>
#include <QSignalBlocker>

#include <algorithm>
#include <numbers>
#include <cmath>
#include <limits>

namespace construe::app {

namespace {

double primDist(const drawing::Primitive& pr, const Point2& p) {
    using K = drawing::PrimitiveKind;
    switch (pr.kind) {
        case K::Line: return pr.points.size() == 2 ? geom2::distToSegment(p, pr.points[0], pr.points[1]) : 1e300;
        case K::Circle: return std::abs((p - pr.center).norm() - pr.radius);
        case K::Arc: {
            const Point2 v = p - pr.center;
            if (geom2::ccwSweep(pr.start, std::atan2(v.y(), v.x())) <= geom2::ccwSweepPositive(pr.start, pr.end)) return std::abs(v.norm() - pr.radius);
            const Point2 e0 = pr.center + pr.radius * Point2(std::cos(pr.start), std::sin(pr.start));
            const Point2 e1 = pr.center + pr.radius * Point2(std::cos(pr.end), std::sin(pr.end));
            return std::min((p - e0).norm(), (p - e1).norm());
        }
        default: return 1e300;
    }
}

void drawPrims(QPainter& p, const DrawingView& v, const std::vector<drawing::Primitive>& prims, const QColor& color) {
    const double z = v.zoom();
    for (const auto& pr : prims) {
        QPen pen(color);
        pen.setWidthF(std::max(1.5, drawing::LINE_THIN_MM * z));
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        drawSheetGeometry(p, pr, z, [&](const Point2& q) { return v.sheetToWidget(q); });
    }
}

Point2 arcMiddle(const drawing::ViewEntity& e) {
    double e1 = e.end;
    while (e1 <= e.start) e1 += 2 * std::numbers::pi;
    const double a = 0.5 * (e.start + e1);
    return e.center + e.radius * Point2(std::cos(a), std::sin(a));
}

drawing::Primitive diamond(const Point2& at, double r) {
    drawing::Primitive m;
    m.kind = drawing::PrimitiveKind::Polyline;
    m.points = {at + Point2(0, r), at + Point2(r, 0), at + Point2(0, -r), at + Point2(-r, 0), at + Point2(0, r)};
    return m;
}

drawing::Primitive marker(const Point2& at, double r) {
    drawing::Primitive m;
    m.kind = drawing::PrimitiveKind::Circle;
    m.center = at;
    m.radius = r;
    return m;
}

std::vector<drawing::Primitive> entityPrims(const drawing::ViewEntity& e) {
    drawing::Primitive p;
    switch (e.kind) {
        case drawing::ViewEntity::Kind::Point: return {marker(e.a, 0.8)};
        case drawing::ViewEntity::Kind::Line:
            p.kind = drawing::PrimitiveKind::Line;
            p.points = {e.a, e.b};
            return {p};
        case drawing::ViewEntity::Kind::Circle:
            p.kind = drawing::PrimitiveKind::Circle;
            p.center = e.center, p.radius = e.radius;
            return {p};
        case drawing::ViewEntity::Kind::Arc:
            p.kind = drawing::PrimitiveKind::Arc;
            p.center = e.center, p.radius = e.radius, p.start = e.start, p.end = e.end;
            return {p};
        default: return {};
    }
}

const char* const LINE_TYPES[][2] = {{"solid", "ui.drawing.lineSolidThin"},       {"dashDot", "ui.drawing.lineDashDotThin"},
                                     {"dashed", "ui.drawing.lineDashed"},           {"dashDotDot", "ui.drawing.lineDashDotDot"},
                                     {"wavy", "ui.drawing.lineWavy"},               {"zigzag", "ui.drawing.lineZigzag"},
                                     {"dashDotThick", "ui.drawing.lineDashDotThick"}};

api::Json pointJson(const doc::ConstructionPoint& p) {
    api::Json j{{"xy", api::Json::array({p.xy[0], p.xy[1]})}};
    if (!p.bind.empty()) {
        api::Json b{{p.bind, p.name}};
        if (p.bind == "intersect") b["intersect"] = api::Json::array({p.name, p.name2});
        if (p.at) b["at"] = *p.at;
        if (p.angle) b["angle"] = *p.angle;
        j["bind"] = b;
    }
    return j;
}

}

ConstructionTool::ConstructionTool(DrawingView* view, SheetHost host, std::function<void(bool)> placingChanged, std::function<bool()> busy,
                                   QObject* parent)
    : SheetObjectTool(view, std::move(host), parent), placingChanged_(std::move(placingChanged)), busy_(std::move(busy)) {
    bar_ = toolPanelBlock(this);
    bar_->setObjectName("consBar");
    auto* l = new QFormLayout(bar_);
    l->setContentsMargins(0, 6, 0, 0);
    line_ = new QComboBox;
    line_->setObjectName("consLineType");
    for (const auto& t : LINE_TYPES) line_->addItem(QString::fromUtf8(txt(t[1])), QString(t[0]));
    l->addRow(txt("ui.drawing.lineType"), line_);
    radius_ = app_widgets::createExprField();
    radius_->widget()->setObjectName("consRadius");
    radius_->setAllowEmpty(true);
    radius_->setNumberOnly();
    l->addRow(txt("ui.common.radius"), radius_->widget());
    info_ = new QLabel;
    info_->setObjectName("consInfo");
    info_->setWordWrap(true);
    l->addRow(info_);
    bar_->hide();
    connect(line_, &QComboBox::activated, this, [this] {
        const SheetRef ref = sheet();
        const doc::SheetConstruction* c = byIdIn(ref, selected_);
        if (!c) return;
        const std::string v = line_->currentData().toString().toStdString();
        const api::Json def{{"line", v == api_drawing::Presentation::defaultConstructionLine(c->kind) ? api::Json(nullptr) : api::Json(v)}};
        if (auto s = api_drawing::drawingsOf(h_.session()).updateConstruction(selected_, def); !s) failed(h_, s.error());
    });
    connect(radius_->widget(), &QLineEdit::editingFinished, this, [this] {
        if (!radius_->widget()->isModified()) return;
        radius_->widget()->setModified(false);
        const SheetRef ref = sheet();
        const doc::SheetConstruction* c = byIdIn(ref, selected_);
        if (!c || c->kind != "circle") return;
        const auto rv = radius_->number();
        const double r = rv.value_or(0);
        if (!rv || !(r > 0)) {
            refreshBar();
            return;
        }
        api::Json def{{"radius", r}, {"points", api::Json::array({pointJson(c->points.front())})}};
        if (auto s = api_drawing::drawingsOf(h_.session()).updateConstruction(selected_, def); !s) {
            failed(h_, s.error());
            refreshBar();
        }
    });
}

const doc::SheetConstruction* ConstructionTool::byIdIn(const SheetRef& sh, const std::string& id) {
    if (!sh || id.empty()) return nullptr;
    const int ci = sh->constructionIndex(id);
    return ci < 0 ? nullptr : &sh->constructions()[size_t(ci)];
}

bool ConstructionTool::exists(const SheetRef& s, const std::string& id) const { return byIdIn(s, id) != nullptr; }

Status ConstructionTool::deleteObject(const std::string& id) { return api_drawing::drawingsOf(h_.session()).deleteConstruction(id); }

std::vector<std::string> ConstructionTool::objectsAt(const Point2& at) const {
    if (!kind_.empty() || view_->toolActive()) return {};
    const std::string id = constructionAt(at);
    return id.empty() ? std::vector<std::string>{} : std::vector<std::string>{id};
}

QString ConstructionTool::caption(const std::string& id) const { return text("ui.sel.sheetConstruction", {{"name", QString::fromStdString(id)}}); }

std::vector<std::string> ConstructionTool::rolesOf(const std::string& id) const { return {"cons:" + id}; }

std::vector<std::string> ConstructionTool::objectIds() const {
    std::vector<std::string> out;
    if (const SheetRef sh = sheet())
        for (const auto& o : sh->constructions()) out.push_back(o.id);
    return out;
}

Status ConstructionTool::moveBy(const std::string& id, const Point2& d) {
    const SheetRef ref = sheet();
    const doc::SheetConstruction* c = byIdIn(ref, id);
    const auto* pl = c ? placementOf(c->view) : nullptr;
    if (!c || !pl || !(pl->scale > 0)) return okStatus();
    if (std::any_of(c->points.begin(), c->points.end(), [](const doc::ConstructionPoint& p) { return !p.bind.empty(); })) return okStatus();
    const Point2 dv = d / pl->scale;
    api::Json pts = api::Json::array();
    for (doc::ConstructionPoint p : c->points) {
        p.xy = {p.xy[0] + dv.x(), p.xy[1] + dv.y()};
        pts.push_back(pointJson(p));
    }
    return api_drawing::drawingsOf(h_.session()).updateConstruction(id, api::Json{{"points", pts}});
}

const drawing::ViewPlacement* ConstructionTool::placementOf(const std::string& viewId) const {
    for (const auto& p : view_->graphics().placements)
        if (p.view == viewId) return &p;
    return nullptr;
}

std::optional<ConstructionTool::Snap> ConstructionTool::snapAt(const Point2& at, bool onCircle) const {
    const SheetRef sh = sheet();
    if (!sh) return std::nullopt;
    const std::string fixedView = points_.empty() ? std::string() : points_.front().view;
    auto toView = [&](const std::string& v, const Point2& q) -> std::optional<Point2> {
        const auto* pl = placementOf(v);
        if (!pl || !(pl->scale > 0)) return std::nullopt;
        return pl->toView(q);
    };
    std::optional<Snap> best;
    double bestD = std::numeric_limits<double>::infinity();
    for (int pass = 0; pass < 2 && !best; ++pass) {
        const double tol = tolMm(pass == 0 ? PICK_POINT_PX : PICK_CURVE_PX);
        for (const auto& v : sh->views()) {
            if (!fixedView.empty() && v.id() != fixedView) continue;
            const auto& viewEnts = entitiesOf(v.id());
            for (size_t ei = 0; ei < viewEnts.size(); ++ei) {
                const auto& e = viewEnts[ei];
                const bool point = e.kind == drawing::ViewEntity::Kind::Point;
                if (point != (pass == 0)) continue;
                if (point ? (e.ref != "vertex" && e.ref != "center")
                          : (e.ref != "edge" && e.ref != "silhouette" && e.ref != "cut" && e.ref != "axis" &&
                             e.ref != "construction"))
                    continue;
                if (!filterTakesEntity(filter_, e)) continue;
                double dist = 0;
                Snap s;
                s.view = v.id();
                s.highlight = entityPrims(e);
                if (point) {
                    dist = (at - e.a).norm();
                    s.point.bind = e.ref;
                    s.sheet = e.a;
                    s.isPoint = true;
                    s.hints = {e.ref == "center" ? "ui.snap.center" : "ui.snap.vertex"};
                } else if (e.kind == drawing::ViewEntity::Kind::Circle || e.kind == drawing::ViewEntity::Kind::Arc) {
                    dist = s.highlight.empty() ? 1e300 : primDist(s.highlight.front(), at);
                    s.point.bind = e.ref;
                    s.point.side = e.side;
                    s.sheet = e.center;
                    s.hints = {"ui.snap.center"};
                    if (e.kind == drawing::ViewEntity::Kind::Arc && e.ref == "edge") s.mid = arcMiddle(e);
                } else if (e.kind == drawing::ViewEntity::Kind::Line) {
                    dist = geom2::distToSegment(at, e.a, e.b);
                    s.point.bind = e.ref;
                    s.point.side = e.side;
                    const Point2 ab = e.b - e.a;
                    const double t = ab.squaredNorm() > 0 ? std::clamp((at - e.a).dot(ab) / ab.squaredNorm(), 0.0, 1.0) : 0.5;
                    const Point2 mid = (e.a + e.b) / 2;
                    if ((at - mid).norm() <= tolMm(PICK_POINT_PX)) {
                        s.sheet = mid;
                        s.hints = {"ui.snap.mid"};
                    } else {
                        s.point.at = t;
                        s.sheet = e.a + t * ab;
                        s.hints = {e.ref == "axis" ? "ui.snap.axis" : "ui.snap.onLine"};
                        s.segment = int(ei);
                        s.mid = mid;
                    }
                    s.highlight.push_back(marker(s.sheet, 0.8));
                } else if (e.kind == drawing::ViewEntity::Kind::Curve && e.ref == "edge" && !e.polylines.empty()) {
                    double total = 0, best = 1e300, bestS = 0;
                    Point2 bestP(0, 0);
                    for (const auto& pl : e.polylines)
                        for (size_t k = 1; k < pl.size(); ++k) {
                            const Point2 ab = pl[k] - pl[k - 1];
                            const double l = ab.norm();
                            const double t = l > 0 ? std::clamp((at - pl[k - 1]).dot(ab) / (l * l), 0.0, 1.0) : 0.0;
                            const Point2 q = pl[k - 1] + t * ab;
                            if ((at - q).norm() < best) best = (at - q).norm(), bestP = q, bestS = total + t * l;
                            total += l;
                        }
                    if (!(total > 0)) continue;
                    dist = best;
                    s.point.bind = "edge";
                    s.point.at = bestS / total;
                    s.sheet = bestP;
                    s.hints = {"ui.snap.onLine"};
                    s.highlight.push_back(marker(s.sheet, 0.8));
                } else {
                    continue;
                }
                if (dist > tol || dist >= bestD) continue;
                const auto xy = toView(v.id(), s.sheet);
                if (!xy) continue;
                s.point.name = e.name;
                s.point.xy = {xy->x(), xy->y()};
                best = std::move(s);
                bestD = dist;
            }
            if (pass != 0) continue;
            const auto ents = entitiesOf(v.id());
            auto offer = [&](Snap s, double dist) {
                if (dist > tol || dist >= bestD) return;
                const auto xy = toView(v.id(), s.sheet);
                if (!xy) return;
                s.view = v.id();
                s.point.xy = {xy->x(), xy->y()};
                s.highlight.push_back(marker(s.sheet, 0.8));
                s.isPoint = true;
                best = std::move(s);
                bestD = dist;
            };
            for (const auto& e : ents) {
                if (e.ref != "edge" || !filterTakesEntity(filter_, e)) continue;
                if (e.kind == drawing::ViewEntity::Kind::Circle || e.kind == drawing::ViewEntity::Kind::Arc) {
                    const bool arc = e.kind == drawing::ViewEntity::Kind::Arc;
                    double e1 = e.end;
                    while (arc && e1 <= e.start) e1 += 2 * std::numbers::pi;
                    auto onArc = [&](double a) {
                        if (!arc) return true;
                        while (a < e.start) a += 2 * std::numbers::pi;
                        return a <= e1 + 1e-12;
                    };
                    for (int q = 0; q < 4 && onCircle; ++q) {
                        const double a = q * std::numbers::pi / 2;
                        if (!onArc(a)) continue;
                        Snap s;
                        s.sheet = e.center + e.radius * Point2(std::cos(a), std::sin(a));
                        s.point.bind = "edge";
                        s.point.name = e.name;
                        s.point.angle = 90.0 * q;
                        s.hints = {"ui.snap.quadrant"};
                        offer(std::move(s), (at - (e.center + e.radius * Point2(std::cos(a), std::sin(a)))).norm());
                    }
                    if (arc) {
                        Snap s;
                        s.sheet = arcMiddle(e);
                        s.point.bind = "edge";
                        s.point.name = e.name;
                        s.point.at = 0.5;
                        s.hints = {"ui.snap.arcMid"};
                        const double d = (at - s.sheet).norm();
                        offer(std::move(s), d);
                    }
                }
            }
            for (size_t i = 0; i < ents.size(); ++i) {
                const auto& a = ents[i];
                if (a.ref != "edge" || a.kind != drawing::ViewEntity::Kind::Line) continue;
                for (size_t j = i + 1; j < ents.size(); ++j) {
                    const auto& b = ents[j];
                    if (b.ref != "edge" || b.kind != drawing::ViewEntity::Kind::Line || a.name == b.name) continue;
                    const auto x = geom2::lineLine(a.a, a.b - a.a, b.a, b.b - b.a, 1e-12);
                    if (!x) continue;
                    auto onSeg = [&](const drawing::ViewEntity& e) { return geom2::distToSegment(*x, e.a, e.b) <= 1e-6; };
                    if (!onSeg(a) || !onSeg(b)) continue;
                    Snap s;
                    s.sheet = *x;
                    s.point.bind = "intersect";
                    s.point.name = a.name;
                    s.point.name2 = b.name;
                    s.hints = {"ui.snap.intersect"};
                    offer(std::move(s), (at - *x).norm());
                }
            }
        }
    }
    if (best) return best;
    return freeAt(at);
}

std::optional<ConstructionTool::Snap> ConstructionTool::freeAt(const Point2& at) const {
    const std::string v = !points_.empty() ? points_.front().view : view_->viewAt(at);
    if (v.empty()) return std::nullopt;
    const auto* pl = placementOf(v);
    if (!pl || !(pl->scale > 0)) return std::nullopt;
    const Point2 xy = pl->toView(at);
    Snap s;
    s.view = v;
    s.point.xy = {xy.x(), xy.y()};
    s.sheet = at;
    return s;
}

void ConstructionTool::guideSources(const std::string& viewId, std::vector<sheetsnap::Source>& src, std::vector<sheetsnap::Segment>& segs) const {
    const auto& ents = entitiesOf(viewId);
    for (size_t i = 0; i < ents.size(); ++i) {
        const auto& e = ents[i];
        if (!filterTakesEntity(filter_, e)) continue;
        if (e.kind == drawing::ViewEntity::Kind::Point && (e.ref == "vertex" || e.ref == "center")) src.push_back({e.a, int(i)});
        if (e.kind == drawing::ViewEntity::Kind::Line && e.ref == "edge") {
            src.push_back({Point2((e.a + e.b) / 2), int(i)});
            segs.push_back({e.a, e.b, int(i)});
        }
    }
    for (size_t k = 0; k < points_.size(); ++k) src.push_back({points_[k].sheet, -2 - int(k)});
}

std::optional<ConstructionTool::Snap> ConstructionTool::specialAt(const Point2& at) const {
    const bool lineSecond = directionInput(), circleSecond = kind_ == "circle" && points_.size() == 1;
    if (!lineSecond && !circleSecond) return std::nullopt;
    const Point2 F = points_.front().sheet;
    const std::string& viewId = points_.front().view;
    const auto* pl = placementOf(viewId);
    if (!pl || !(pl->scale > 0)) return std::nullopt;
    const double tol = tolMm(PICK_POINT_PX);
    std::optional<Snap> best;
    double bestD = tol;
    auto offer = [&](const drawing::ViewEntity& e, const Point2& T, std::optional<double> angle, std::optional<double> share, const char* hint) {
        const double d = (at - T).norm();
        if (d > bestD) return;
        Snap s;
        s.view = viewId;
        s.sheet = T;
        s.point.bind = "edge";
        s.point.name = e.name;
        s.point.angle = angle;
        s.point.at = share;
        const Point2 xy = pl->toView(T);
        s.point.xy = {xy.x(), xy.y()};
        s.highlight = entityPrims(e);
        s.highlight.push_back(marker(T, 0.8));
        s.hints = {hint};
        s.isPoint = true;
        best = std::move(s);
        bestD = d;
    };
    auto degrees = [](const Point2& v) {
        double a = std::atan2(v.y(), v.x()) * 180 / std::numbers::pi;
        return a < 0 ? a + 360 : a;
    };
    for (const auto& e : entitiesOf(viewId)) {
        if (e.ref != "edge" || !filterTakesEntity(filter_, e)) continue;
        const bool arc = e.kind == drawing::ViewEntity::Kind::Arc;
        if (e.kind == drawing::ViewEntity::Kind::Circle || arc) {
            std::vector<Point2> pts;
            if (lineSecond) {
                pts = sheetsnap::tangentPoints(F, e.center, e.radius);
            } else if ((F - e.center).norm() > 1e-9) {
                const Point2 u = (F - e.center).normalized();
                pts = {Point2(e.center + e.radius * u), Point2(e.center - e.radius * u)};
            }
            for (const auto& T : pts) {
                const Point2 v = T - e.center;
                if (arc && !sheetsnap::angleOnArc(std::atan2(v.y(), v.x()), e.start, e.end)) continue;
                offer(e, T, degrees(v), std::nullopt, "ui.snap.tangentCircle");
            }
        } else if (e.kind == drawing::ViewEntity::Kind::Line) {
            const auto f = sheetsnap::perpendicularFoot(F, e.a, e.b);
            if (!f || f->second < 0 || f->second > 1 || (f->first - F).norm() < 1e-9) continue;
            offer(e, f->first, std::nullopt, f->second, lineSecond ? "ui.snap.perpendicular" : "ui.snap.tangentLine");
        }
    }
    auto relate = [&](const drawing::ViewEntity& e, const Point2& T, const char* bind, const char* hint) {
        const double d = (at - T).norm();
        if (d > bestD || (T - F).norm() < tol) return;
        Snap s;
        s.view = viewId;
        s.sheet = T;
        s.point.bind = bind;
        s.point.name = e.name;
        const Point2 xy = pl->toView(T);
        s.point.xy = {xy.x(), xy.y()};
        s.highlight = entityPrims(e);
        s.highlight.push_back(marker(T, 0.8));
        s.hints = {hint};
        s.isPoint = true;
        best = std::move(s);
        bestD = d;
    };
    for (const auto& e : entitiesOf(viewId)) {
        if (e.ref != "construction" || !filterTakesEntity(filter_, e)) continue;
        const bool round = e.kind == drawing::ViewEntity::Kind::Circle || e.kind == drawing::ViewEntity::Kind::Arc;
        if (e.kind == drawing::ViewEntity::Kind::Line) {
            if ((e.b - e.a).norm() < 1e-9) continue;
            const Point2 t = (e.b - e.a).normalized(), n(-t.y(), t.x());
            if (lineSecond) {
                relate(e, F + (at - F).dot(t) * t, "parallel", "ui.snap.parallel");
                relate(e, F + (at - F).dot(n) * n, "perpendicular", "ui.snap.perpendicular");
            } else {
                relate(e, e.a + (F - e.a).dot(t) * t, "tangent", "ui.snap.tangentLine");
            }
        } else if (round) {
            std::vector<Point2> pts;
            if (lineSecond) pts = sheetsnap::tangentPoints(F, e.center, e.radius);
            else if ((F - e.center).norm() > 1e-9) {
                const Point2 u = (F - e.center).normalized();
                pts = {Point2(e.center + e.radius * u), Point2(e.center - e.radius * u)};
            }
            for (const auto& T : pts) relate(e, T, "tangent", "ui.snap.tangentCircle");
        }
    }
    return best;
}

std::optional<ConstructionTool::Snap> ConstructionTool::inferenceAt(const Point2& at) const {
    auto s = freeAt(at);
    if (!s) return std::nullopt;
    std::vector<sheetsnap::Source> src;
    std::vector<sheetsnap::Segment> segs;
    guideSources(s->view, src, segs);
    const auto inf = sheetsnap::inferAt(src, segs, at, tolMm(PICK_POINT_PX));
    if (!inf) return std::nullopt;
    auto r = freeAt(inf->point);
    if (!r || r->view != s->view) return std::nullopt;
    for (const auto& g : inf->guides) {
        r->hints.push_back(sheetsnap::guideHintKey(g.kind));
        drawing::Primitive ln;
        ln.kind = drawing::PrimitiveKind::Line;
        ln.points = {g.from, inf->point};
        r->guides.push_back(ln);
    }
    r->highlight.push_back(marker(inf->point, 0.8));
    return r;
}

void ConstructionTool::refineOnLine(Snap& s) const {
    if (s.segment < 0) return;
    const auto& ents = entitiesOf(s.view);
    if (size_t(s.segment) >= ents.size()) return;
    const auto& e = ents[size_t(s.segment)];
    std::vector<sheetsnap::Source> src;
    std::vector<sheetsnap::Segment> segs;
    guideSources(s.view, src, segs);
    const auto on = sheetsnap::guideOnSegment(e.a, e.b, s.sheet, src, segs, s.segment, tolMm(PICK_POINT_PX));
    const auto* pl = placementOf(s.view);
    if (!on || !pl || !(pl->scale > 0)) return;
    s.sheet = on->point;
    s.point.at = on->share;
    const Point2 xy = pl->toView(on->point);
    s.point.xy = {xy.x(), xy.y()};
    s.hints.push_back(sheetsnap::guideHintKey(on->guide.kind));
    drawing::Primitive ln;
    ln.kind = drawing::PrimitiveKind::Line;
    ln.points = {on->guide.from, on->point};
    s.guides.push_back(ln);
    if (!s.highlight.empty()) s.highlight.back() = marker(on->point, 0.8);
}

std::optional<ConstructionTool::Snap> ConstructionTool::pointAt(const Point2& at, bool shift) const {
    if (view_->noSnapHeld() && !(shift && directionInput())) return freeAt(at);
    if (!shift || !directionInput()) {
        auto s = snapAt(at, shift);
        if (s && s->isPoint) return s;
        if (auto sp = specialAt(at)) return sp;
        if (s && !s->point.bind.empty()) {
            refineOnLine(*s);
            return s;
        }
        if (auto inf = inferenceAt(at)) return inf;
        return s;
    }
    auto withShift = view_->noSnapHeld() ? std::nullopt : snapAt(at, true);
    const auto without = view_->noSnapHeld() ? std::nullopt : snapAt(at, false);
    if (withShift && !withShift->point.bind.empty() &&
        (!without || without->point.bind.empty() || (withShift->sheet - without->sheet).norm() > 1e-9))
        return withShift;
    const Snap& first = points_.front();
    const auto* pl = placementOf(first.view);
    if (!pl || !(pl->scale > 0)) return std::nullopt;
    Snap s;
    s.view = first.view;
    s.sheet = drawing::snapDirection(first.sheet, at);
    const Point2 xy = pl->toView(s.sheet);
    s.point.xy = {xy.x(), xy.y()};
    return s;
}

bool ConstructionTool::directionInput() const { return (kind_ == "line" || kind_ == "axis") && points_.size() == 1; }

std::string ConstructionTool::snapKindAt(const Point2& at) const {
    const auto s = snapAt(at);
    if (!s) return {};
    return s->point.bind.empty() ? std::string("free") : s->point.bind;
}

size_t ConstructionTool::requiredPoints() const {
    if (kind_ == "line" || kind_ == "axis" || kind_ == "circle") return 2;
    if (kind_ == "arc") return 3;
    return 0;
}

doc::SheetConstruction ConstructionTool::candidate(const std::optional<Snap>& extra) const {
    doc::SheetConstruction c;
    c.id = "cs0";
    c.kind = kind_;
    c.view = points_.empty() ? (extra ? extra->view : std::string()) : points_.front().view;
    for (const auto& s : points_) c.points.push_back(s.point);
    if (extra) c.points.push_back(extra->point);
    return c;
}

void ConstructionTool::updatePreview() {
    preview_.clear();
    if (kind_.empty() || points_.empty()) return;
    const auto c = candidate(hover_);
    const size_t need = requiredPoints();
    if (c.points.size() < (need ? need : 3)) {
        if (hover_ && kind_ != "pitchCircle") {
            drawing::Primitive ln;
            ln.kind = drawing::PrimitiveKind::Line;
            ln.points = {points_.front().sheet, hover_->sheet};
            preview_.push_back(ln);
        }
        return;
    }
    if (auto r = api_drawing::drawingsOf(h_.session()).previewConstruction(h_.currentSheet(), c)) preview_ = std::move(r->primitives);
}

void ConstructionTool::prompt() {
    if (kind_.empty()) return;
    status(h_, text(kind_ == "pitchCircle" ? "ui.drawing.consPitchPrompt"
                   : directionInput()     ? "ui.drawing.consDirPrompt"
                                          : "ui.drawing.consPointPrompt"));
}

void ConstructionTool::setPlacing(const std::string& kind) {
    if (kind == kind_) return;
    kind_ = kind;
    points_.clear();
    hover_.reset();
    preview_.clear();
    view_->setSnapHint(QString(), Point2(0, 0));
    dropEntities();
    if (!kind.empty()) select({});
    if (kind.empty()) status(h_, QString());
    else prompt();
    view_->setCursor(kind.empty() ? Qt::ArrowCursor : Qt::CrossCursor);
    if (placingChanged_) placingChanged_(!kind.empty());
    view_->update();
}

void ConstructionTool::resetPoints() {
    points_.clear();
    preview_.clear();
    hover_.reset();
    view_->setSnapHint(QString(), Point2(0, 0));
    prompt();
    view_->update();
}

void ConstructionTool::selectionChanged() { refreshBar(); }

void ConstructionTool::refresh() {
    hover_.reset();
    SheetObjectTool::refresh();
}

bool ConstructionTool::escape() {
    if (!kind_.empty()) {
        if (!points_.empty()) resetPoints();
        else setPlacing({});
        return true;
    }
    return SheetObjectTool::escape();
}

std::string ConstructionTool::constructionAt(const Point2& at) const {
    const double tol = tolMm(PICK_CURVE_PX);
    const auto& prims = view_->graphics().primitives;
    for (auto it = prims.rbegin(); it != prims.rend(); ++it)
        if (it->role.rfind("cons:", 0) == 0 && primDist(*it, at) <= tol) return it->role.substr(5);
    return {};
}

void ConstructionTool::showHint() {
    QString t;
    if (hover_)
        for (const auto& k : hover_->hints) t += (t.isEmpty() ? QString() : QString(" · ")) + text(k.c_str());
    view_->setSnapHint(t, hoverAt_);
}

void ConstructionTool::finish() {
    const auto c = candidate(std::nullopt);
    std::optional<Snap> chain;
    if (kind_ == "line" && !points_.empty()) chain = points_.back();
    api::Json pts = api::Json::array();
    for (const auto& p : c.points) pts.push_back(pointJson(p));
    const api::Json def{{"kind", c.kind}, {"view", c.view}, {"points", pts}};
    auto r = api_drawing::drawingsOf(h_.session()).addConstruction(h_.currentSheet(), def);
    points_.clear();
    preview_.clear();
    if (!r) {
        failed(h_, r.error());
        prompt();
        return;
    }
    if (chain) {
        chain->highlight.clear();
        chain->guides.clear();
        points_.push_back(std::move(*chain));
    }
    prompt();
    view_->update();
}

bool ConstructionTool::press(const Point2& at) {
    if (!kind_.empty()) return true;
    if (busy_ && busy_()) return false;
    if (view_->toolActive()) return false;
    if (!selected_.empty()) {
        const SheetRef ref = sheet();
        const doc::SheetConstruction* c = byIdIn(ref, selected_);
        for (size_t i = 0; c && i < selPoints_.size() && i < c->points.size(); ++i)
            if (c->points[i].bind.empty() && (selPoints_[i] - at).norm() <= tolMm(PICK_POINT_PX)) {
                pressed_ = true;
                dragging_ = false;
                dragPoint_ = int(i);
                pressAt_ = at;
                return true;
            }
    }
    const std::string id = constructionAt(at);
    if (id.empty()) return false;
    select(id);
    return true;
}

void ConstructionTool::move(const Point2& at, bool leftDown) {
    if (!kind_.empty()) {
        hover_ = pointAt(at, view_->angleSnapHeld());
        hoverAt_ = at;
        updatePreview();
        showHint();
        view_->update();
        return;
    }
    if (!leftDown || !pressed_) return;
    if (!dragging_ && (at - pressAt_).norm() * view_->zoom() > DRAG_THRESHOLD_PX) dragging_ = true;
    if (!dragging_) return;
    preview_.clear();
    const SheetRef ref = sheet();
    const doc::SheetConstruction* c = byIdIn(ref, selected_);
    const auto* pl = c ? placementOf(c->view) : nullptr;
    if (c && pl && pl->scale > 0) {
        doc::SheetConstruction m = *c;
        const Point2 xy = pl->toView(at);
        m.points[size_t(dragPoint_)].xy = {xy.x(), xy.y()};
        if (auto r = api_drawing::drawingsOf(h_.session()).previewConstruction(h_.currentSheet(), m)) preview_ = std::move(r->primitives);
    }
    view_->update();
}

void ConstructionTool::release(const Point2& at) {
    if (!kind_.empty()) {
        auto s = pointAt(at, view_->angleSnapHeld());
        if (!s) {
            status(h_, text("ui.drawing.consNoView"));
            return;
        }
        points_.push_back(std::move(*s));
        hover_.reset();
        view_->setSnapHint(QString(), at);
        if (const size_t need = requiredPoints(); need && points_.size() >= need) {
            finish();
        } else {
            updatePreview();
            prompt();
        }
        view_->update();
        return;
    }
    const bool dragged = pressed_ && dragging_;
    pressed_ = dragging_ = false;
    preview_.clear();
    view_->update();
    if (!dragged) {
        if (dragPoint_ >= 0) {
            dragPoint_ = -1;
        }
        return;
    }
    const SheetRef ref = sheet();
    const doc::SheetConstruction* c = byIdIn(ref, selected_);
    const auto* pl = c ? placementOf(c->view) : nullptr;
    const int i = std::exchange(dragPoint_, -1);
    if (!c || !pl || !(pl->scale > 0) || i < 0 || size_t(i) >= c->points.size()) return;
    const Point2 xy = pl->toView(at);
    api::Json pts = api::Json::array();
    for (size_t k = 0; k < c->points.size(); ++k) {
        doc::ConstructionPoint p = c->points[k];
        if (int(k) == i) p.xy = {xy.x(), xy.y()};
        pts.push_back(pointJson(p));
    }
    if (auto st = api_drawing::drawingsOf(h_.session()).updateConstruction(selected_, api::Json{{"points", pts}}); !st) failed(h_, st.error());
}

bool ConstructionTool::key(int k) {
    if (!kind_.empty() && (k == Qt::Key_Return || k == Qt::Key_Enter)) {
        if (kind_ == "pitchCircle" && points_.size() >= 3) finish();
        return true;
    }
    return SheetObjectTool::key(k);
}

void ConstructionTool::paint(QPainter& p) {
    std::vector<drawing::Primitive> broken, sel;
    for (const auto& e : view_->graphics().errors)
        if (e.view.rfind("cs", 0) == 0)
            for (const auto& pr : view_->graphics().primitives)
                if (pr.role == "cons:" + e.view) broken.push_back(pr);
    drawPrims(p, *view_, broken, COLOR_ERROR.color);
    if (!selected_.empty() && !dragging_) {
        for (const auto& pr : view_->graphics().primitives)
            if (pr.role == "cons:" + selected_) sel.push_back(pr);
        for (const auto& q : selPoints_) sel.push_back(marker(q, tolMm(3)));
        drawPrims(p, *view_, sel, COLOR_SELECTED.color);
    }
    for (const auto& s : points_) drawPrims(p, *view_, s.highlight.empty() ? std::vector{marker(s.sheet, tolMm(3))} : s.highlight, COLOR_SELECTED.color);
    if (hover_) {
        drawPrims(p, *view_, hover_->highlight.empty() ? std::vector{marker(hover_->sheet, tolMm(3))} : hover_->highlight, COLOR_HOVER.color);
        if (const auto m = hoverMid()) drawPrims(p, *view_, {diamond(*m, 0.8)}, COLOR_HOVER.color);
        QPen pen(COLOR_HOVER.color);
        pen.setWidthF(1.0);
        pen.setStyle(Qt::DashLine);
        p.setPen(pen);
        for (const auto& g : hover_->guides)
            if (g.points.size() == 2) p.drawLine(view_->sheetToWidget(g.points[0]), view_->sheetToWidget(g.points[1]));
    }
    drawPrims(p, *view_, preview_, COLOR_HOVER.color);
}

void ConstructionTool::refreshBar() {
    selPoints_.clear();
    const SheetRef ref = sheet();
    const doc::SheetConstruction* c = byIdIn(ref, selected_);
    bar_->setVisible(c != nullptr);
    if (!c) return;
    {
        const QSignalBlocker b(line_);
        const std::string l = c->line.empty() ? api_drawing::Presentation::defaultConstructionLine(c->kind) : c->line;
        line_->setCurrentIndex(std::max(0, line_->findData(QString::fromStdString(l))));
    }
    QString state;
    double radius = 0;
    if (auto r = api_drawing::drawingsOf(h_.session()).previewConstruction(h_.currentSheet(), *c)) {
        selPoints_ = r->points;
        for (const auto& pr : r->primitives)
            if (pr.kind != drawing::PrimitiveKind::Line) radius = pr.radius;
        if (r->error) state = errorText(*r->error);
    } else {
        state = errorText(r.error());
    }
    const auto* pl = placementOf(c->view);
    if (pl && pl->scale > 0) radius /= pl->scale;
    const bool circle = c->kind == "circle";
    radius_->widget()->setEnabled(circle);
    if (!(radius_->widget()->hasFocus() && radius_->widget()->isModified())) radius_->widget()->setText(radius > 0 ? QString::number(radius, 'g', 10) : QString());
    const int bound = int(std::count_if(c->points.begin(), c->points.end(), [](const doc::ConstructionPoint& q) { return !q.bind.empty(); }));
    const QString counts = text("ui.drawing.consBound", {{"bound", QString::number(bound)}, {"count", QString::number(c->points.size())}});
    info_->setText(state.isEmpty() ? counts : counts + "\n" + state);
}

}
