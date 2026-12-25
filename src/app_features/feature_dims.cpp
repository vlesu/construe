// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_dims.h"

#include "app_features/widgets.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "kernel/tolerances.h"
#include "api_features/features.h"
#include "api_geometry/geometry.h"
#include "api_sections/sections.h"
#include "api_sketch/sketch.h"
#include "api_variables/variables.h"
#include "api/core.h"
#include "sketch/data.h"

#include <QEvent>
#include <QFont>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QPainter>
#include <QPolygonF>
#include <QRegularExpression>

#include <Eigen/Dense>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace construe::app {

namespace {

constexpr int ARC_SAMPLES = 32;
constexpr int DIM_ARC_SEGMENTS = 48;
constexpr double MIN_SCREEN_PX = 4;

int rollbackLimit(const doc::Element& el) {
    if (el.rollback().kind == doc::Rollback::Kind::Start) return -1;
    if (el.rollback().kind == doc::Rollback::Kind::After) return el.indexOf(el.rollback().feature);
    return int(el.features().size()) - 1;
}

std::vector<Point2> profilePoints(const sketch::ProfileSet& ps, const doc::Profiles& prof) {
    std::vector<Point2> out;
    auto addLoop = [&](const sketch::Loop& l) {
        for (const auto& s : l.segments) {
            using K = sketch::Segment::Kind;
            switch (s.kind) {
            case K::Line:
                out.push_back(s.p1), out.push_back(s.p2);
                break;
            case K::Circle:
            case K::Arc: {
                double a0 = 0, a1 = 2 * std::numbers::pi;
                if (s.kind == K::Arc) {
                    a0 = std::atan2(s.start.y() - s.center.y(), s.start.x() - s.center.x());
                    a1 = std::atan2(s.end.y() - s.center.y(), s.end.x() - s.center.x());
                    if (a1 <= a0) a1 += 2 * std::numbers::pi;
                }
                for (int i = 0; i <= ARC_SAMPLES; ++i) {
                    const double a = a0 + (a1 - a0) * i / ARC_SAMPLES;
                    out.push_back(s.center + Point2(s.radius * std::cos(a), s.radius * std::sin(a)));
                }
                break;
            }
            case K::Ellipse:
            case K::EllipseArc: {
                const double c = std::cos(s.angle), sn = std::sin(s.angle);
                auto param = [&](const Point2& q) {
                    const Point2 d = q - s.center;
                    const double lx = d.x() * c + d.y() * sn, ly = -d.x() * sn + d.y() * c;
                    return std::atan2(ly / std::max(s.minorRadius, 1e-12), lx / std::max(s.radius, 1e-12));
                };
                double t0 = 0, t1 = 2 * std::numbers::pi;
                if (s.kind == K::EllipseArc) {
                    t0 = param(s.start), t1 = param(s.end);
                    if (t1 <= t0) t1 += 2 * std::numbers::pi;
                }
                for (int i = 0; i <= ARC_SAMPLES; ++i) {
                    const double t = t0 + (t1 - t0) * i / ARC_SAMPLES;
                    const double x = s.radius * std::cos(t), y = s.minorRadius * std::sin(t);
                    out.push_back(s.center + Point2(x * c - y * sn, x * sn + y * c));
                }
                break;
            }
            case K::Spline:
                for (const auto& q : s.curve.poles) out.push_back(q);
                break;
            }
        }
    };
    for (const auto& r : ps.regions) {
        const bool chosen = prof.all() ? r.depth % 2 == 0 : std::find(prof.regions().begin(), prof.regions().end(), r.regionId) != prof.regions().end();
        if (chosen) addLoop(r.outer);
    }
    return out;
}

QPointF screen(const Camera& cam, const Point3& p) { return cam.project(QVector3D(float(p.x()), float(p.y()), float(p.z()))); }

double len(const QPointF& v) { return std::hypot(v.x(), v.y()); }

Vec3 rotateAbout(const Vec3& v, const Vec3& a, double t) { return v * std::cos(t) + a.cross(v) * std::sin(t); }

}

namespace {

std::optional<FeatureDimParam::Source> extrudeDepth(const doc::Feature& f) {
    const auto* x = f.extrude();
    if (!x || (x->endType() != "blind" && x->endType() != "symmetric")) return std::nullopt;
    return FeatureDimParam::Source{x->sketch(), x->profiles(), x->depth()};
}

bool moveToStart(FeatureLengthDim& d, const doc::ExtrudeData& x, const doc::Feature& f, const doc::Element& el, const api::Session& session) {
    const Vec3 n = d.frame.normal.normalized();
    double along = 0;
    if (!x.startFrom().is_null()) {
        api::StateRef before = api::StateRef::initial();
        for (size_t i = 0; i < el.features().size() && el.features()[i] && el.features()[i]->id() != f.id(); ++i) before = api::StateRef::after(el.features()[i]->id());
        const auto S = api_sections::of(session).sectionPlane(Json{{"plane", x.startFrom()}, {"offset", "0"}}, before);
        if (!S) return false;
        along += (S->origin - d.frame.origin).dot(n);
    }
    if (!x.startOffset().empty()) {
        const auto o = api_variables::of(session).checkExpression(x.startOffset(), expr::LENGTH);
        if (!o) return false;
        along += o->value * (x.reverse() ? -1.0 : 1.0);
    }
    const Vec3 shift = n * along;
    d.frame.origin += shift;
    for (auto& p : d.profile) p += shift;
    return true;
}

bool extrudeSpan(FeatureLengthDim& d, const doc::Feature& f, const doc::Element& el, const api::SketchState* st, const api::Session& session) {
    const auto* x = f.extrude();
    const bool sym = x->endType() == "symmetric";
    d.dir = st->frame.normal * (!sym && x->reverse() ? -1.0 : 1.0);
    d.s0 = sym ? -d.value / 2 : 0.0;
    d.s1 = sym ? d.value / 2 : d.value;
    return moveToStart(d, *x, f, el, session);
}

std::optional<FeatureDimParam::Source> extrudeDepth2(const doc::Feature& f) {
    const auto* x = f.extrude();
    if (!x || x->end2Type() != "blind" || x->end2Depth().empty() || x->endType() == "symmetric" || x->endType() == "throughAllBoth") return std::nullopt;
    return FeatureDimParam::Source{x->sketch(), x->profiles(), x->end2Depth()};
}

bool extrudeSpan2(FeatureLengthDim& d, const doc::Feature& f, const doc::Element& el, const api::SketchState* st, const api::Session& session) {
    const auto* x = f.extrude();
    d.dir = st->frame.normal * (x->reverse() ? 1.0 : -1.0);
    d.s0 = 0.0;
    d.s1 = d.value;
    return moveToStart(d, *x, f, el, session);
}

std::optional<FeatureDimParam::Source> revolveAngle(const doc::Feature& f) {
    const auto* rv = f.revolve();
    if (!rv || (rv->angleType() != "angle" && rv->angleType() != "symmetric")) return std::nullopt;
    return FeatureDimParam::Source{rv->sketch(), rv->profiles(), rv->angleValue()};
}

std::optional<FeatureDimParam::Source> revolveAngle2(const doc::Feature& f) {
    const auto* rv = f.revolve();
    if (!rv || rv->angleType() != "angle" || rv->angleValue2().empty()) return std::nullopt;
    return FeatureDimParam::Source{rv->sketch(), rv->profiles(), rv->angleValue2()};
}

bool revolveArcOf(FeatureLengthDim& d, const doc::Feature& f, const doc::Element& el, const api::SketchState& st, const api::Session& session,
                  bool second) {
    const auto* rv = f.revolve();
    std::optional<std::pair<Point3, Vec3>> axis;
    if (rv->axisRef().is_object() && rv->axisRef().contains("csys")) {
        if (!rv->axisRef()["csys"].is_string()) return false;
        const auto g = api_geometry::of(session).referenceGeometry(api::StateRef::final());
        if (!g) return false;
        const auto cs = g->csys.find(rv->axisRef()["csys"].get<std::string>());
        if (cs == g->csys.end()) return false;
        const std::string part = rv->axisRef().value("axis", std::string("z"));
        const Vec3 dir = part == "x" ? cs->second.x : part == "y" ? cs->second.y : part == "z" ? cs->second.normal : Vec3::Zero();
        axis = std::make_pair(cs->second.origin, dir);
    } else if (!rv->axisRef().is_null()) {
        return false;
    } else if (!rv->axisFeature().empty()) {
        if (auto g = api_geometry::of(session).referenceGeometry(api::StateRef::final()))
            if (auto it = g->axes.find(rv->axisFeature()); it != g->axes.end()) axis = std::make_pair(it->second.point, it->second.dir);
    } else if (!rv->axisDatum().empty()) {
        const Vec3 dirs[3] = {Vec3::UnitX(), Vec3::UnitY(), Vec3::UnitZ()};
        const char* ids[3] = {"axis:x", "axis:y", "axis:z"};
        for (int k = 0; k < 3; ++k)
            if (rv->axisDatum() == ids[k]) axis = std::make_pair(Point3(Point3::Zero()), dirs[k]);
    } else {
        const doc::FeaturePtr skf = el.find(rv->sketch());
        const sketch::Entity* line = skf && skf->sketchData() ? skf->sketchData()->findEntity(rv->axisSketchLine()) : nullptr;
        const auto& pts = st.result.state.points;
        if (line && pts.count(line->p1) && pts.count(line->p2))
            axis = std::make_pair(st.frame.toWorld(pts.at(line->p1)), Vec3(st.frame.toWorld(pts.at(line->p2)) - st.frame.toWorld(pts.at(line->p1))));
    }
    if (!axis || axis->second.norm() < 1e-9) return false;
    d.axisPoint = axis->first;
    d.axisDir = axis->second.normalized() * (rv->reverse() ? -1.0 : 1.0);
    const bool sym = rv->angleType() == "symmetric";
    d.a0 = second ? -d.value : sym ? -d.value / 2 : 0.0;
    d.a1 = second ? 0.0 : sym ? d.value / 2 : d.value;
    double far = 0;
    for (const auto& p : d.profile) {
        const Vec3 r = (p - d.axisPoint) - d.axisDir * (p - d.axisPoint).dot(d.axisDir);
        far = std::max(far, r.norm());
    }
    return far >= 1e-9;
}

bool revolveArc(FeatureLengthDim& d, const doc::Feature& f, const doc::Element& el, const api::SketchState* st, const api::Session& session) {
    return revolveArcOf(d, f, el, *st, session, false);
}

bool revolveArc2(FeatureLengthDim& d, const doc::Feature& f, const doc::Element& el, const api::SketchState* st, const api::Session& session) {
    return revolveArcOf(d, f, el, *st, session, true);
}

const Json* defOf(const doc::Feature& f) {
    const auto* p = f.pattern();
    return p ? &p->def() : nullptr;
}

std::string exprAt(const Json& j, const char* ptr) {
    const Json::json_pointer p(ptr);
    if (!j.contains(p)) return {};
    const Json& v = j[p];
    if (v.is_string()) return v.get<std::string>();
    if (v.is_number()) return v.dump();
    return {};
}

std::string stringAt(const Json& j, const char* key) {
    return j.is_object() && j.contains(key) && j[key].is_string() ? j[key].get<std::string>() : std::string();
}

doc::Profiles profilesOf(const Json& def) {
    doc::Profiles p;
    if (def.contains("profiles") && def["profiles"].is_array()) {
        p.all() = false;
        for (const auto& r : def["profiles"])
            if (r.is_string()) p.regions().push_back(r.get<std::string>());
    }
    return p;
}

regen::StatePtr stateBefore(const api::Session& session, const doc::Element& el, const doc::Feature& f) {
    const auto r = api::core(session).regenResult();
    if (!r) return nullptr;
    const int i = f.id().empty() ? -1 : el.indexOf(f.id());
    const int prev = i >= 0 ? i - 1 : rollbackLimit(el);
    if (prev < 0) return r->initial;
    const auto it = r->after.find(el.features()[size_t(prev)]->id());
    return it != r->after.end() ? it->second : nullptr;
}
api::StateRef stateRefBefore(const doc::Element& el, const doc::Feature& f) {
    const int i = f.id().empty() ? -1 : el.indexOf(f.id());
    const int prev = i >= 0 ? i - 1 : rollbackLimit(el);
    return prev < 0 ? api::StateRef::initial() : api::StateRef::after(el.features()[size_t(prev)]->id());
}
regen::StatePtr stateAfter(const api::Session& session, const doc::Feature& f) {
    const auto r = api::core(session).regenResult();
    if (!r || f.id().empty()) return nullptr;
    const auto it = r->after.find(f.id());
    return it != r->after.end() ? it->second : nullptr;
}

void pointFrame(FeatureLengthDim& d, const Point3& o, const Vec3& dir) {
    d.dir = dir.normalized();
    d.frame.origin = o;
    d.frame.normal = d.dir;
    d.frame.x = d.dir.unitOrthogonal();
    d.frame.y = d.dir.cross(d.frame.x);
    d.profile = {o};
    d.s0 = 0;
    d.s1 = d.value;
}

std::optional<Vec3> planeNormal(const api::Session& session, const std::string& face, const api::StateRef& ref) {
    const auto t = api_geometry::of(session).topologyInfo(face, ref);
    if (!t || !t->surface || t->surface->kind != kernel::SurfaceInfo::Kind::Plane) return std::nullopt;
    return t->surface->dir.normalized();
}

int faceIndex(const regen::PartState& st, const std::string& name) {
    for (size_t i = 0; i < st.names.faces.size(); ++i)
        if (st.names.faces[i].full == name) return int(i);
    return -1;
}

std::optional<FeatureDimParam::Source> holeDepth(const doc::Feature& f) {
    const Json* d = defOf(f);
    if (!d || f.type() != doc::FeatureType::Hole || exprAt(*d, "/end/type") != "blind") return std::nullopt;
    return FeatureDimParam::Source{stringAt(*d, "sketch"), std::nullopt, exprAt(*d, "/end/depth")};
}

bool holeSpan(FeatureLengthDim& d, const doc::Feature& f, const doc::Element&, const api::SketchState* st, const api::Session& session) {
    const auto pts = api_features::of(session).holePoints(stringAt(*defOf(f), "sketch"));
    if (!pts || pts->empty() || !st->result.state.points.count(pts->front())) return false;
    const bool reverse = defOf(f)->value("reverse", false);
    const Point3 o = st->frame.toWorld(st->result.state.points.at(pts->front()));
    pointFrame(d, o, st->frame.normal * (reverse ? 1.0 : -1.0));
    d.frame.x = st->frame.x, d.frame.y = st->frame.y;
    return true;
}

bool isHelix(const doc::Feature& f) { return f.type() == doc::FeatureType::Sweep && defOf(f) && doc::isHelicalSweep(f); }
std::optional<FeatureDimParam::Source> helixHeight(const doc::Feature& f) {
    if (!isHelix(f) || exprAt(*defOf(f), "/height").empty()) return std::nullopt;
    return FeatureDimParam::Source{stringAt(*defOf(f), "sketch"), profilesOf(*defOf(f)), exprAt(*defOf(f), "/height")};
}
std::optional<FeatureDimParam::Source> helixPitch(const doc::Feature& f) {
    if (!isHelix(f)) return std::nullopt;
    return FeatureDimParam::Source{stringAt(*defOf(f), "sketch"), profilesOf(*defOf(f)), exprAt(*defOf(f), "/pitch")};
}

std::optional<std::pair<Point3, Vec3>> helixAxis(const doc::Feature& f, const doc::Element& el, const api::SketchState& st, const api::Session& session) {
    if (const auto after = stateAfter(session, f))
        for (const auto& sp : after->springs)
            if (sp.feature == f.id()) return std::make_pair(sp.origin, sp.dir);
    const Json& a = defOf(f)->value("axis", Json::object());
    if (!a.is_object()) return std::nullopt;
    if (a.contains("sketchLine") && a["sketchLine"].is_string()) {
        const doc::FeaturePtr skf = el.find(stringAt(*defOf(f), "sketch"));
        const sketch::Entity* line = skf && skf->sketchData() ? skf->sketchData()->findEntity(a["sketchLine"].get<std::string>()) : nullptr;
        const auto& pts = st.result.state.points;
        if (!line || !pts.count(line->p1) || !pts.count(line->p2)) return std::nullopt;
        const Point3 p1 = st.frame.toWorld(pts.at(line->p1)), p2 = st.frame.toWorld(pts.at(line->p2));
        return std::make_pair(p1, Vec3(p2 - p1));
    }
    if (a.contains("datum") && a["datum"].is_string()) {
        const std::string id = a["datum"].get<std::string>();
        if (id == "axis:x") return std::make_pair(Point3(Point3::Zero()), Vec3(Vec3::UnitX()));
        if (id == "axis:y") return std::make_pair(Point3(Point3::Zero()), Vec3(Vec3::UnitY()));
        if (id == "axis:z") return std::make_pair(Point3(Point3::Zero()), Vec3(Vec3::UnitZ()));
    }
    if (a.contains("feature") && a["feature"].is_string())
        if (auto g = api_geometry::of(session).referenceGeometry(api::StateRef::final()))
            if (auto it = g->axes.find(a["feature"].get<std::string>()); it != g->axes.end())
                return std::make_pair(it->second.point, it->second.dir);
    return std::nullopt;
}

bool helixSpan(FeatureLengthDim& d, const doc::Feature& f, const doc::Element& el, const api::SketchState* st, const api::Session& session) {
    const auto ax = helixAxis(f, el, *st, session);
    if (!ax || ax->second.norm() < 1e-9) return false;
    d.dir = ax->second.normalized();
    d.s0 = 0;
    d.s1 = d.value;
    return true;
}

std::optional<FeatureDimParam::Source> tabLeft(const doc::Feature& f) {
    const auto* x = f.extrude();
    if (!x || x->tabLeft().empty()) return std::nullopt;
    return FeatureDimParam::Source{x->sketch(), x->profiles(), x->tabLeft()};
}
std::optional<FeatureDimParam::Source> tabRight(const doc::Feature& f) {
    const auto* x = f.extrude();
    if (!x || x->tabRight().empty()) return std::nullopt;
    return FeatureDimParam::Source{x->sketch(), x->profiles(), x->tabRight()};
}
bool tabSpan(FeatureLengthDim& d, const api::SketchState& st, bool right) {
    Point3 a = d.profile.front();
    for (const auto& p : d.profile) {
        const Point2 q = st.frame.toLocal(p), b = st.frame.toLocal(a);
        if ((right ? q.x() > b.x() + 1e-9 : q.x() < b.x() - 1e-9) || (std::abs(q.x() - b.x()) <= 1e-9 && q.y() < b.y())) a = p;
    }
    d.frame.origin = a;
    d.profile = {a};
    d.dir = st.frame.x * (right ? 1.0 : -1.0);
    d.s0 = 0;
    d.s1 = d.value;
    return true;
}
bool tabSpanLeft(FeatureLengthDim& d, const doc::Feature&, const doc::Element&, const api::SketchState* st, const api::Session&) { return tabSpan(d, *st, false); }
bool tabSpanRight(FeatureLengthDim& d, const doc::Feature&, const doc::Element&, const api::SketchState* st, const api::Session&) { return tabSpan(d, *st, true); }

std::optional<FeatureDimParam::Source> flangeLength(const doc::Feature& f) {
    const Json* d = defOf(f);
    if (!d || f.type() != doc::FeatureType::SheetFlange) return std::nullopt;
    return FeatureDimParam::Source{{}, std::nullopt, exprAt(*d, "/length")};
}
bool flangeSpan(FeatureLengthDim& d, const doc::Feature& f, const doc::Element&, const api::SketchState*, const api::Session& session) {
    const auto st = stateAfter(session, f);
    if (!st) return false;
    const naming::FaceEntry* tip = nullptr;
    const naming::FaceEntry* bend = nullptr;
    for (const auto& fe : st->names.faces) {
        if (!tip && fe.base == f.id() + ".sheet(e1)") tip = &fe;
        if (!bend && (fe.base == f.id() + ".sheet(bo1)" || fe.base == f.id() + ".sheet(bi1)")) bend = &fe;
    }
    if (!tip || !bend) return false;
    auto n = planeNormal(session, tip->full, api::StateRef::after(f.id()));
    if (!n) return false;
    if (n->dot(tip->key - bend->key) < 0) *n = -*n;
    pointFrame(d, tip->key - *n * d.value, *n);
    return true;
}

std::optional<FeatureDimParam::Source> shellThickness(const doc::Feature& f) {
    const Json* d = defOf(f);
    if (!d || f.type() != doc::FeatureType::Shell) return std::nullopt;
    return FeatureDimParam::Source{{}, std::nullopt, exprAt(*d, "/thickness")};
}
bool shellSpan(FeatureLengthDim& d, const doc::Feature& f, const doc::Element& el, const api::SketchState*, const api::Session& session) {
    const Json& def = *defOf(f);
    if (!def.contains("faces") || !def["faces"].is_array() || def["faces"].empty() || !def["faces"][0].is_string()) return false;
    const std::string face = def["faces"][0].get<std::string>();
    const auto st = stateBefore(session, el, f);
    if (!st) return false;
    const int fi = faceIndex(*st, face);
    if (fi < 0) return false;
    const naming::EdgeEntry* edge = nullptr;
    for (const auto& e : st->names.edges)
        if (e.f1 != e.f2 && (e.f1 == fi || e.f2 == fi)) {
            edge = &e;
            break;
        }
    if (!edge) return false;
    const api::StateRef ref = stateRefBefore(el, f);
    const auto bf = api_geometry::of(session).edgeBlendFrame(edge->full, ref);
    if (!bf) return false;
    Vec3 in = bf->toCenter;
    if (const auto n = planeNormal(session, face, ref)) in -= *n * in.dot(*n);
    if (in.norm() < 1e-9) return false;
    pointFrame(d, bf->point, in * (def.value("outward", false) ? -1.0 : 1.0));
    return true;
}

std::optional<FeatureDimParam::Source> chamferDistance(const doc::Feature& f) {
    const auto* e = f.edgeFeature();
    if (!e || f.type() != doc::FeatureType::Chamfer) return std::nullopt;
    return FeatureDimParam::Source{{}, std::nullopt, e->size()};
}
bool chamferSpan(FeatureLengthDim& d, const doc::Feature& f, const doc::Element& el, const api::SketchState*, const api::Session& session) {
    const auto* x = f.edgeFeature();
    const auto st = stateBefore(session, el, f);
    if (!st) return false;
    const naming::EdgeEntry* edge = nullptr;
    for (const auto& e : st->names.edges) {
        if (!x->edges().empty() ? e.full == x->edges().front()
                              : !x->faces().empty() && e.f1 != e.f2 &&
                                    (st->names.faces.at(size_t(e.f1)).full == x->faces().front() || st->names.faces.at(size_t(e.f2)).full == x->faces().front())) {
            edge = &e;
            break;
        }
    }
    if (!edge) return false;
    const api::StateRef ref = stateRefBefore(el, f);
    const auto bf = api_geometry::of(session).edgeBlendFrame(edge->full, ref);
    if (!bf) return false;
    const bool second = x->flip() && !x->mode().empty();
    Vec3 along = bf->toCenter;
    if (const auto n = planeNormal(session, st->names.faces.at(size_t(second ? edge->f2 : edge->f1)).full, ref)) along -= *n * along.dot(*n);
    if (along.norm() < 1e-9) return false;
    pointFrame(d, bf->point, along);
    return true;
}

std::optional<FeatureDimParam::Source> patternSpacing(const doc::Feature& f, int k) {
    const Json* d = defOf(f);
    if (!d || f.type() != doc::FeatureType::Pattern || stringAt(*d, "mode") != "linear") return std::nullopt;
    const std::string ptr = "/directions/" + std::to_string(k) + "/spacing";
    const std::string e = exprAt(*d, ptr.c_str());
    if (e.empty()) return std::nullopt;
    return FeatureDimParam::Source{{}, std::nullopt, e};
}
std::optional<FeatureDimParam::Source> patternSpacing0(const doc::Feature& f) { return patternSpacing(f, 0); }
std::optional<FeatureDimParam::Source> patternSpacing1(const doc::Feature& f) { return patternSpacing(f, 1); }
std::optional<FeatureDimParam::Source> patternAngle(const doc::Feature& f) {
    const Json* d = defOf(f);
    if (!d || f.type() != doc::FeatureType::Pattern || stringAt(*d, "mode") != "circular") return std::nullopt;
    return FeatureDimParam::Source{{}, std::nullopt, exprAt(*d, "/angle")};
}

std::optional<Point3> patternAnchor(const doc::Feature& f, const doc::Element& el, const api::Session& session) {
    const Json& def = *defOf(f);
    if (def.contains("features") && def["features"].is_array())
        for (const auto& id : def["features"]) {
            const doc::FeaturePtr src = id.is_string() ? el.find(id.get<std::string>()) : nullptr;
            if (!src) continue;
            std::string sk = src->extrude() ? src->extrude()->sketch() : src->revolve() ? src->revolve()->sketch() : defOf(*src) ? stringAt(*defOf(*src), "sketch") : "";
            if (sk.empty()) continue;
            const auto st = api_sketch::of(session).sketchState(sk);
            if (!st || st->result.state.points.empty()) continue;
            Point2 c = Point2::Zero();
            for (const auto& [pid, p] : st->result.state.points) c += p;
            return st->frame.toWorld(c / double(st->result.state.points.size()));
        }
    if (const auto m = api_geometry::of(session).massProperties(stateRefBefore(el, f)); m && m->volume > 0) return m->centroid;
    return std::nullopt;
}

const std::vector<std::pair<std::string, kernel::Motion>>* patternInstances(const doc::Feature& f, const api::Session& session) {
    const auto st = stateAfter(session, f);
    if (!st) return nullptr;
    const auto it = st->patterns.find(f.id());
    return it != st->patterns.end() && !it->second.empty() ? &it->second : nullptr;
}

bool patternSpanOf(FeatureLengthDim& d, const doc::Feature& f, const doc::Element& el, const api::Session& session, int k) {
    const auto* inst = patternInstances(f, session);
    const auto o = patternAnchor(f, el, session);
    if (!inst || !o) return false;
    for (const auto& [label, m] : *inst) {
        const auto us = label.find('_');
        const bool alongK = us == std::string::npos ? k == 0 : (k == 0 ? label.substr(us + 1) == "0" : label.substr(0, us) == "0");
        if (!alongK || m.t.norm() < 1e-9) continue;
        pointFrame(d, *o, m.t);
        return true;
    }
    return false;
}
bool patternSpan0(FeatureLengthDim& d, const doc::Feature& f, const doc::Element& el, const api::SketchState*, const api::Session& session) {
    return patternSpanOf(d, f, el, session, 0);
}
bool patternSpan1(FeatureLengthDim& d, const doc::Feature& f, const doc::Element& el, const api::SketchState*, const api::Session& session) {
    return patternSpanOf(d, f, el, session, 1);
}

bool patternArc(FeatureLengthDim& d, const doc::Feature& f, const doc::Element& el, const api::SketchState*, const api::Session& session) {
    const auto* inst = patternInstances(f, session);
    const auto o = patternAnchor(f, el, session);
    if (!inst || !o) return false;
    const kernel::Motion& m = inst->front().second;
    Eigen::Matrix3d R;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) R(i, j) = m.r[size_t(3 * i + j)];
    const double c = std::clamp((R.trace() - 1) / 2, -1.0, 1.0), sn = std::sqrt(std::max(0.0, 1 - c * c));
    Vec3 u(R(2, 1) - R(1, 2), R(0, 2) - R(2, 0), R(1, 0) - R(0, 1));
    if (sn > 1e-6) {
        u /= 2 * sn;
    } else {
        const Eigen::Matrix3d P = R + Eigen::Matrix3d::Identity();
        int best = 0;
        for (int j = 1; j < 3; ++j)
            if (P.col(j).norm() > P.col(best).norm()) best = j;
        u = P.col(best);
    }
    if (u.norm() < 1e-9) return false;
    u.normalize();
    const Eigen::Matrix3d A = Eigen::Matrix3d::Identity() - R + u * u.transpose();
    d.axisPoint = A.colPivHouseholderQr().solve(m.t);
    d.axisDir = u;
    d.a0 = 0;
    d.a1 = d.value;
    d.frame.origin = *o;
    d.frame.normal = u;
    d.frame.x = u.unitOrthogonal();
    d.frame.y = u.cross(d.frame.x);
    d.profile = {*o};
    const Vec3 r = (*o - d.axisPoint) - u * (*o - d.axisPoint).dot(u);
    return r.norm() >= 1e-9;
}

}

const std::vector<FeatureDimParam>& featureDimParams() {
    static const std::vector<FeatureDimParam> table = {
        {doc::FeatureType::Extrude, FeatureLengthDim::Kind::Linear, "/end/depth", "undo.group.extrude", extrudeDepth, extrudeSpan},
        {doc::FeatureType::Revolve, FeatureLengthDim::Kind::Angular, "/angle/value", "undo.group.revolve", revolveAngle, revolveArc},
        {doc::FeatureType::Revolve, FeatureLengthDim::Kind::Angular, "/angle/value2", "undo.group.revolve", revolveAngle2, revolveArc2},
        {doc::FeatureType::Extrude, FeatureLengthDim::Kind::Linear, "/end2/depth", "undo.group.extrude", extrudeDepth2, extrudeSpan2},
        {.type = doc::FeatureType::Hole, .kind = FeatureLengthDim::Kind::Linear, .param = "/end/depth", .undoGroup = "undo.group.hole",
         .source = holeDepth, .geometry = holeSpan, .plainOnly = true},
        {.type = doc::FeatureType::Sweep, .kind = FeatureLengthDim::Kind::Linear, .param = "/height", .undoGroup = "undo.group.sweep",
         .source = helixHeight, .geometry = helixSpan, .plainOnly = true},
        {.type = doc::FeatureType::Sweep, .kind = FeatureLengthDim::Kind::Linear, .param = "/pitch", .undoGroup = "undo.group.sweep",
         .source = helixPitch, .geometry = helixSpan, .plainOnly = true},
        {.type = doc::FeatureType::Extrude, .kind = FeatureLengthDim::Kind::Linear, .param = "/tab/left", .undoGroup = "undo.group.extrude",
         .source = tabLeft, .geometry = tabSpanLeft, .plainOnly = true},
        {.type = doc::FeatureType::Extrude, .kind = FeatureLengthDim::Kind::Linear, .param = "/tab/right", .undoGroup = "undo.group.extrude",
         .source = tabRight, .geometry = tabSpanRight, .plainOnly = true},
        {.type = doc::FeatureType::SheetFlange, .kind = FeatureLengthDim::Kind::Linear, .param = "/length", .undoGroup = "undo.group.sheetFlange",
         .source = flangeLength, .geometry = flangeSpan, .plainOnly = true},
        {.type = doc::FeatureType::Shell, .kind = FeatureLengthDim::Kind::Linear, .param = "/thickness", .undoGroup = "undo.group.shell",
         .source = shellThickness, .geometry = shellSpan, .plainOnly = true},
        {.type = doc::FeatureType::Chamfer, .kind = FeatureLengthDim::Kind::Linear, .param = "/distance", .undoGroup = "undo.group.chamfer",
         .source = chamferDistance, .geometry = chamferSpan, .plainOnly = true},
        {.type = doc::FeatureType::Pattern, .kind = FeatureLengthDim::Kind::Linear, .param = "/directions/0/spacing", .undoGroup = "undo.group.pattern",
         .source = patternSpacing0, .geometry = patternSpan0, .plainOnly = true},
        {.type = doc::FeatureType::Pattern, .kind = FeatureLengthDim::Kind::Linear, .param = "/directions/1/spacing", .undoGroup = "undo.group.pattern",
         .source = patternSpacing1, .geometry = patternSpan1, .plainOnly = true},
        {.type = doc::FeatureType::Pattern, .kind = FeatureLengthDim::Kind::Angular, .param = "/angle", .undoGroup = "undo.group.pattern",
         .source = patternAngle, .geometry = patternArc, .plainOnly = true},
    };
    return table;
}

namespace {

std::optional<FeatureLengthDim> dimOf(const api::Session& session, const doc::Element& el, const doc::Feature& f, const FeatureDimParam& row,
                                      const FeatureDimParam::Source& src, bool plain) {
    FeatureLengthDim d;
    d.feature = f.id();
    d.kind = row.kind;
    d.param = row.param;
    d.undoGroup = row.undoGroup;
    d.expression = src.expression;
    if (d.expression.empty() || (plain && row.plainOnly && !featureDimPlainNumber(d))) return std::nullopt;
    const bool angular = row.kind == FeatureLengthDim::Kind::Angular;
    const auto v = api_variables::of(session).checkExpression(d.expression, angular ? expr::ANGLE : expr::LENGTH);
    if (!v || !(v->value > 0)) return std::nullopt;
    d.value = v->value;
    std::optional<api::SketchState> st;
    if (!src.sketch.empty()) {
        auto s = api_sketch::of(session).sketchState(src.sketch);
        if (!s) return std::nullopt;
        st = std::move(*s);
        d.frame = st->frame;
        if (src.profiles) {
            for (const auto& q : profilePoints(st->result.profiles, *src.profiles)) d.profile.push_back(st->frame.toWorld(q));
            if (d.profile.empty()) return std::nullopt;
        }
    }
    if (!row.geometry(d, f, el, st ? &*st : nullptr, session) || d.profile.empty()) return std::nullopt;
    return d;
}

}

std::vector<FeatureLengthDim> featureLengthDims(const api::Session& session, const std::vector<std::string>& shownSketches,
                                                const std::string& panelFeature) {
    std::vector<FeatureLengthDim> out;
    const auto docPtr = api::core(session).document().document;
    if (!docPtr) return out;
    const doc::Element& el = docPtr->active();
    const int limit = rollbackLimit(el);
    auto shown = [&](const std::string& id) { return std::find(shownSketches.begin(), shownSketches.end(), id) != shownSketches.end(); };
    for (int i = 0; i <= limit && i < int(el.features().size()); ++i) {
        const doc::FeaturePtr f = el.features()[size_t(i)];
        if (!f || f->suppressed()) continue;
        for (const FeatureDimParam& row : featureDimParams()) {
            if (row.type != f->type()) continue;
            const auto src = row.source(*f);
            if (!src || (src->sketch.empty() ? f->id() != panelFeature : !shown(src->sketch))) continue;
            if (auto d = dimOf(session, el, *f, row, *src, true)) out.push_back(std::move(*d));
        }
    }
    return out;
}

std::optional<FeatureLengthDim> featureDimOf(const api::Session& session, const Json& definition, const std::string& editing,
                                             const std::string& param) {
    const auto docPtr = api::core(session).document().document;
    if (!docPtr || !definition.is_object() || !definition.contains("type") || !definition["type"].is_string()) return std::nullopt;
    const auto t = doc::featureTypeFromName(definition["type"].get<std::string>());
    if (!t) return std::nullopt;
    doc::Feature f;
    f.id() = editing;
    f.type() = *t;
    f.data() = doc::PatternData{definition};
    for (const FeatureDimParam& row : featureDimParams()) {
        if (row.type != f.type() || row.param != param) continue;
        const auto src = row.source(f);
        if (!src) return std::nullopt;
        return dimOf(session, docPtr->active(), f, row, *src, false);
    }
    return std::nullopt;
}

std::optional<FeatureDimArrow> featureDimArrow(const FeatureLengthDim& d) {
    if (d.profile.empty()) return std::nullopt;
    if (d.kind == FeatureLengthDim::Kind::Linear) {
        Point3 c = Point3::Zero();
        for (const auto& p : d.profile) c += p;
        c /= double(d.profile.size());
        const Point3 base = c + d.dir * (d.s1 - (c - d.frame.origin).dot(d.dir));
        return FeatureDimArrow{base, d.dir, 1};
    }
    double R = 0;
    Vec3 r0 = Vec3::Zero();
    Point3 c = d.axisPoint;
    for (const auto& p : d.profile) {
        const Vec3 r = (p - d.axisPoint) - d.axisDir * (p - d.axisPoint).dot(d.axisDir);
        if (r.norm() > R) R = r.norm(), r0 = r, c = d.axisPoint + d.axisDir * (p - d.axisPoint).dot(d.axisDir);
    }
    if (R < 1e-9) return std::nullopt;
    const Vec3 rt = r0 * std::cos(d.a1) + d.axisDir.cross(r0) * std::sin(d.a1);
    return FeatureDimArrow{c + rt, d.axisDir.cross(rt).normalized(), 180 / (std::numbers::pi * R)};
}

QString featureDimText(const FeatureLengthDim& d, const expr::DocumentUnits& u) {
    QString t = d.kind == FeatureLengthDim::Kind::Angular
                    ? formatNumber(d.value / expr::angleFactor(u.angle)) + (u.angle == expr::AngleUnit::deg ? QString::fromUtf8("°") : QString(" rad"))
                    : formatNumber(d.value / expr::lengthFactor(u.length));
    if (!featureDimPlainNumber(d)) t = QString::fromUtf8("ƒ ") + t;
    return t;
}

bool featureDimPlainNumber(const FeatureLengthDim& d) {
    static const QRegularExpression plain("^\\s*[+-]?[0-9.,]+(e[+-]?[0-9]+)?\\s*(mm|cm|m|in|ft|deg|rad|°)?\\s*$");
    return plain.match(QString::fromStdString(d.expression)).hasMatch();
}

std::optional<FeatureDimDrag> featureDimDrag(const FeatureLengthDim& d, const Camera& cam) {
    FeatureDimDrag g;
    Point3 at;
    Vec3 dir;
    double perWorld = 1;
    if (d.kind == FeatureLengthDim::Kind::Linear) {
        at = d.frame.origin + d.dir * d.s1;
        dir = d.dir;
        g.value0 = d.value;
        if (std::abs(d.s0 + d.s1) < 1e-9 && d.s0 < 0) perWorld = 2;
    } else {
        g.angular = true;
        g.value0 = d.value * 180 / std::numbers::pi;
        double R = 0;
        Vec3 r0 = Vec3::Zero();
        Point3 c = d.axisPoint;
        for (const auto& p : d.profile) {
            const Vec3 r = (p - d.axisPoint) - d.axisDir * (p - d.axisPoint).dot(d.axisDir);
            if (r.norm() > R) R = r.norm(), r0 = r, c = d.axisPoint + d.axisDir * (p - d.axisPoint).dot(d.axisDir);
        }
        if (R < 1e-9) return std::nullopt;
        const bool second = d.param == "/angle/value2";
        const bool sym = !second && std::abs(d.a0 + d.a1) < 1e-12 && d.a0 < 0;
        const double th = second ? d.a0 : d.a1;
        const Vec3 rt = r0 * std::cos(th) + d.axisDir.cross(r0) * std::sin(th);
        at = c + rt;
        dir = d.axisDir.cross(rt).normalized() * (second ? -1.0 : 1.0);
        perWorld = 180 / (std::numbers::pi * R) * (sym ? 2 : 1);
    }
    const QPointF a = screen(cam, at), b = screen(cam, at + dir * cam.mmPerPx());
    const double l = len(b - a);
    if (l < 0.2) return std::nullopt;
    g.axis = (b - a) / l;
    g.perPx = cam.mmPerPx() / l * perWorld;
    return g;
}

double featureDimDragValue(const FeatureDimDrag& g, double alongPx, bool free) {
    double v = g.value0 + alongPx * g.perPx;
    if (!free) {
        const double minStep = MANIP_SNAP_PX * g.perPx;
        double step = std::pow(10.0, std::floor(std::log10(minStep)));
        for (double k : {1.0, 2.0, 5.0, 10.0})
            if (k * step >= minStep) {
                step *= k;
                break;
            }
        v = std::round(v / step) * step;
    }
    return g.angular ? std::clamp(v, MANIP_ANGLE_MIN_DEG, MANIP_ANGLE_MAX_DEG) : std::max(v, kernel::KERNEL_MIN_DIMENSION);
}

QString featureDimDragText(const FeatureDimDrag& g, double value, const expr::DocumentUnits& u) {
    return g.angular ? plainNumber(value * std::numbers::pi / 180 / expr::angleFactor(u.angle)) : plainNumber(value / expr::lengthFactor(u.length));
}

std::optional<FeatureDimScreen> layoutFeatureDim(const FeatureLengthDim& d, const Camera& cam, const expr::DocumentUnits& units) {
    FeatureDimScreen s;
    const double mmPx = cam.mmPerPx();
    const double g = d.place.offsetPx * mmPx, ext = (d.place.offsetPx + FEATURE_DIM_EXT_PX) * mmPx;
    const double along = std::clamp(d.place.along, 0.0, 1.0);
    QPointF labelAt;
    if (d.kind == FeatureLengthDim::Kind::Linear) {
        const QPointF o = screen(cam, d.frame.origin), nd = screen(cam, d.frame.origin + d.dir) - o;
        const double nl = len(nd);
        const Vec3 cands[4] = {d.frame.x, d.frame.y, -d.frame.x, -d.frame.y};
        Vec3 u = cands[0];
        double best = -1;
        for (const auto& c : cands) {
            const QPointF cs = screen(cam, d.frame.origin + c) - o;
            const double perp = nl > 1e-12 ? std::abs(cs.x() * nd.y() - cs.y() * nd.x()) / nl : len(cs);
            if (perp > best + 1e-9) best = perp, u = c;
        }
        Point3 a = d.profile.front();
        double am = a.dot(u);
        for (const auto& p : d.profile)
            if (p.dot(u) > am + 1e-12) am = p.dot(u), a = p;
        const Point3 e0 = a + d.dir * d.s0, e1 = a + d.dir * d.s1;
        const QPointF p0 = screen(cam, e0 + u * g), p1 = screen(cam, e1 + u * g);
        if (len(p1 - p0) < MIN_SCREEN_PX) return std::nullopt;
        s.extension.push_back(QLineF(screen(cam, e0), screen(cam, e0 + u * ext)));
        s.extension.push_back(QLineF(screen(cam, e1), screen(cam, e1 + u * ext)));
        s.dimension.push_back(QLineF(p0, p1));
        s.arrows.push_back({p0, p0 - p1});
        s.arrows.push_back({p1, p1 - p0});
        labelAt = p0 + (p1 - p0) * along;
    } else {
        Point3 a = d.profile.front();
        double far = -1;
        for (const auto& p : d.profile) {
            const Vec3 r = (p - d.axisPoint) - d.axisDir * (p - d.axisPoint).dot(d.axisDir);
            if (r.norm() > far + 1e-12) far = r.norm(), a = p;
        }
        const Point3 c = d.axisPoint + d.axisDir * (a - d.axisPoint).dot(d.axisDir);
        const Vec3 r0 = a - c;
        const double R = r0.norm();
        const Vec3 u0 = r0 / R;
        auto at = [&](double t, double rad) { return Point3(c + rotateAbout(u0, d.axisDir, t) * rad); };
        std::vector<QPointF> arc;
        for (int i = 0; i <= DIM_ARC_SEGMENTS; ++i) arc.push_back(screen(cam, at(d.a0 + (d.a1 - d.a0) * i / DIM_ARC_SEGMENTS, R + g)));
        double total = 0;
        for (size_t i = 1; i < arc.size(); ++i) total += len(arc[i] - arc[i - 1]), s.dimension.push_back(QLineF(arc[i - 1], arc[i]));
        if (total < MIN_SCREEN_PX) return std::nullopt;
        s.extension.push_back(QLineF(screen(cam, at(d.a0, R)), screen(cam, at(d.a0, R + ext))));
        s.extension.push_back(QLineF(screen(cam, at(d.a1, R)), screen(cam, at(d.a1, R + ext))));
        s.arrows.push_back({arc.front(), arc.front() - arc[1]});
        s.arrows.push_back({arc.back(), arc.back() - arc[arc.size() - 2]});
        labelAt = screen(cam, at(d.a0 + (d.a1 - d.a0) * along, R + g));
    }
    s.text = featureDimText(d, units);
    QFont f;
    f.setPixelSize(DIM_TEXT_PX);
    const QFontMetricsF fm(f);
    const double w = fm.horizontalAdvance(s.text) + 6, h = fm.height() + 2;
    s.label = QRectF(labelAt.x() - w / 2, labelAt.y() - h / 2, w, h);
    return s;
}

std::optional<FeatureDimPlaceDrag> featureDimPlaceDrag(const FeatureLengthDim& d, const Camera& cam) {
    const auto s = layoutFeatureDim(d, cam, expr::DocumentUnits{});
    if (!s) return std::nullopt;
    FeatureDimPlaceDrag g;
    g.place0 = d.place;
    const double mmPx = cam.mmPerPx(), off = d.place.offsetPx * mmPx, along = std::clamp(d.place.along, 0.0, 1.0);
    Point3 base;
    Vec3 out, tangent;
    double worldLength = 0;
    if (d.kind == FeatureLengthDim::Kind::Linear) {
        const QPointF o = screen(cam, d.frame.origin), nd = screen(cam, d.frame.origin + d.dir) - o;
        const double nl = len(nd);
        const Vec3 cands[4] = {d.frame.x, d.frame.y, -d.frame.x, -d.frame.y};
        Vec3 u = cands[0];
        double best = -1;
        for (const auto& c : cands) {
            const QPointF cs = screen(cam, d.frame.origin + c) - o;
            const double perp = nl > 1e-12 ? std::abs(cs.x() * nd.y() - cs.y() * nd.x()) / nl : len(cs);
            if (perp > best + 1e-9) best = perp, u = c;
        }
        Point3 a = d.profile.front();
        double am = a.dot(u);
        for (const auto& p : d.profile)
            if (p.dot(u) > am + 1e-12) am = p.dot(u), a = p;
        base = a + d.dir * (d.s0 + (d.s1 - d.s0) * along);
        out = u;
        tangent = d.dir;
        worldLength = d.s1 - d.s0;
    } else {
        Point3 a = d.profile.front();
        double far = -1;
        for (const auto& p : d.profile) {
            const Vec3 r = (p - d.axisPoint) - d.axisDir * (p - d.axisPoint).dot(d.axisDir);
            if (r.norm() > far + 1e-12) far = r.norm(), a = p;
        }
        const Point3 c = d.axisPoint + d.axisDir * (a - d.axisPoint).dot(d.axisDir);
        const double R = (a - c).norm();
        const Vec3 rt = rotateAbout((a - c) / R, d.axisDir, d.a0 + (d.a1 - d.a0) * along);
        base = c + rt * R;
        out = rt;
        tangent = d.axisDir.cross(rt);
        worldLength = (R + off) * (d.a1 - d.a0);
    }
    const Point3 at = base + out * off;
    const QPointF L = screen(cam, at);
    const QPointF t = screen(cam, at + tangent * mmPx) - L, n = screen(cam, at + out * mmPx) - L;
    if (len(t) >= 0.2 && worldLength > 0) {
        g.alongDir = t / len(t);
        g.alongPerPx = mmPx / len(t) / worldLength;
    }
    if (len(n) >= 0.2) {
        g.offsetDir = n / len(n);
        g.offsetPerPx = 1 / len(n);
    }
    return g;
}

FeatureDimPlacement featureDimPlaceValue(const FeatureDimPlaceDrag& g, const QPointF& delta) {
    FeatureDimPlacement p = g.place0;
    const bool hasA = g.alongPerPx > 0, hasB = g.offsetPerPx > 0;
    const QPointF A = hasA ? g.alongDir / g.alongPerPx : QPointF(), B = hasB ? g.offsetDir / g.offsetPerPx : QPointF();
    const double det = A.x() * B.y() - A.y() * B.x();
    double da = 0, db = 0;
    if (hasA && hasB && std::abs(det) > 1e-9 * len(A) * len(B)) {
        da = (delta.x() * B.y() - delta.y() * B.x()) / det;
        db = (A.x() * delta.y() - A.y() * delta.x()) / det;
    } else if (hasA) {
        da = (delta.x() * g.alongDir.x() + delta.y() * g.alongDir.y()) * g.alongPerPx;
    } else if (hasB) {
        db = (delta.x() * g.offsetDir.x() + delta.y() * g.offsetDir.y()) * g.offsetPerPx;
    }
    p.along = std::clamp(p.along + da, 0.0, 1.0);
    p.offsetPx = std::max(0.0, p.offsetPx + db);
    return p;
}

bool featureDimLineHit(const FeatureDimScreen& s, const QPointF& p) {
    for (const auto& [tip, dir] : s.arrows)
        if (len(p - tip) <= DIM_ARROW_PX) return false;
    for (const auto& l : s.dimension) {
        const QPointF ab = l.p2() - l.p1();
        const double L2 = ab.x() * ab.x() + ab.y() * ab.y();
        const double t = L2 > 0 ? std::clamp(((p - l.p1()).x() * ab.x() + (p - l.p1()).y() * ab.y()) / L2, 0.0, 1.0) : 0.0;
        if (len(p - (l.p1() + ab * t)) <= PICK_CURVE_PX) return true;
    }
    return false;
}

void paintFeatureDim(QPainter& p, const FeatureDimScreen& s, const QColor& col) {
    p.setPen(QPen(col, 1));
    for (const auto& l : s.extension) p.drawLine(l);
    for (const auto& l : s.dimension) p.drawLine(l);
    for (const auto& [tip, dir] : s.arrows) {
        const double l = len(dir);
        const QPointF u = l > 0 ? dir / l : QPointF(1, 0), n(-u.y(), u.x());
        const QPointF base = tip - u * DIM_ARROW_PX;
        p.setBrush(col);
        p.setPen(Qt::NoPen);
        p.drawPolygon(QPolygonF{tip, base + n * 3, base - n * 3});
        p.setBrush(Qt::NoBrush);
    }
    QFont f;
    f.setPixelSize(DIM_TEXT_PX);
    p.setFont(f);
    p.fillRect(s.label, QColor(255, 255, 255, 200));
    p.setPen(col);
    p.drawText(s.label, Qt::AlignCenter, s.text);
}

FeatureDimensionEdit::FeatureDimensionEdit(api::Session& session, QWidget& host, QObject* parent)
    : QObject(parent), session_(session) {
    app_widgets::InPlaceValueHooks hooks;
    hooks.commit = [this](const app_widgets::InPlaceValueEdit::Entry& e) { commit(e); };
    edit_ = app_widgets::createInPlaceValueEdit(session, host, std::move(hooks), this);
    edit_->onHint(this, [this](const QString& t) { emit hint(t); });
    edit_->onCommandFailed(this, [this](const construe::Error& e, const QString& c) { emit commandFailed(e, c); });
}

void FeatureDimensionEdit::open(const FeatureLengthDim& d, const QRectF& under) {
    finish(false);
    feature_ = d.feature;
    param_ = d.param;
    undoGroup_ = d.undoGroup;
    angle_ = d.kind == FeatureLengthDim::Kind::Angular;
    const auto docPtr = api::core(session_).document().document;
    shown_ = displayExpr(d.expression, angle_ ? docPtr->angleUnit() : docPtr->lengthUnit());
    edit_->openValue("featureDimensionField", shown_, angle_, under);
}

void FeatureDimensionEdit::commit(const app_widgets::InPlaceValueEdit::Entry& in) {
    api::Session& s = session_;
    if (in.value.empty() || in.text == shown_.trimmed()) return;
    auto def = api_features::of(s).featureDefinition(feature_);
    if (!def) {
        emit commandFailed(def.error(), {});
        return;
    }
    Json j = *def;
    j[Json::json_pointer(param_)] = in.value;
    api::core(s).beginGroup(undoGroup_);
    const Status r = api_features::of(s).updateFeature(feature_, j);
    api::core(s).endGroup();
    if (!r) emit commandFailed(r.error(), {});
}

}
