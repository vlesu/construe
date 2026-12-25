// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_reconstruct/reconstruct.h"
#include "api_sketch/sketch_relations.h"

#include "api/core.h"
#include "api_sketch/sketch_types.h"
#include "api/theme_host.h"
#include "api_elements/elements.h"
#include "api_features/features.h"
#include "api_sketch/sketch.h"
#include "base_geom/constants.h"
#include "base_util/number_format.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "expr/quantity.h"
#include "rec/congruence.h"
#include "rec/plan.h"
#include "regen/assembly_model.h"
#include "regen/names.h"
#include "regen/part_model.h"
#include "regen/rebuild.h"
#include "regen/results.h"
#include "sketch/sketch.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_exchange.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_healing.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"
#include "kernel/tolerances.h"

#include <Eigen/Geometry>

#include <chrono>
#include <algorithm>
#include <functional>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <limits>
#include <set>

namespace construe::api {

namespace {

Error notFound(const std::string& id) { return Error("API_NOT_FOUND").with("id", id); }
Error notBody(const std::string& id) { return Error("API_NOT_BODY").with("id", id); }

class TempSession {
public:
    explicit TempSession(const kernel::Kernel& k) : s_(createSession(k)) {}

    Session& session() { return *s_; }
    void reset(doc::Document d) { (void)ThemeHost(*s_).commit(std::move(d), "undo.reconstruct"); }
    Result<std::string> addElement(const std::string& kind) { return api_elements::of(*s_).addElement(kind); }
    Status renameElement(const std::string& id, const std::string& name) { return api_elements::of(*s_).renameElement(id, name); }
    Status moveElement(const std::string& id, int position) { return api_elements::of(*s_).moveElement(id, position); }
    bool waitIdle(int ms) { return core(*s_).waitIdle(ms); }
    PartResultPtr regenResult() const { return core(*s_).regenResult(); }
    Result<std::string> addFeature(const Json& definition) { return api_features::of(*s_).addFeature(definition); }
    Result<FeatureStatusInfo> featureStatus(const std::string& id) const { return api_features::of(*s_).featureStatus(id); }
    Status deleteFeature(const std::string& id) { return api_features::of(*s_).deleteFeature(id); }
    Result<std::string> createSketch(const Json& plane) { return api_sketch::of(*s_).createSketch(plane); }
    Result<SketchState> sketchState(const std::string& id) const { return api_sketch::of(*s_).sketchState(id); }
    Result<std::map<std::string, std::string>> sketchAdd(const Json& items) { return api_sketch::of(*s_).sketchAdd(items); }
    Status exitSketch() { return api_sketch::of(*s_).exitSketch(); }
    Status undo() { return core(*s_).undo(); }
    const doc::Document& doc() const {
        snapshot_ = ThemeHost(*s_).document();
        return *snapshot_;
    }
    Status commit(doc::Document nd, const std::string& labelKey, const std::string& subject) {
        return ThemeHost(*s_).commit(std::move(nd), labelKey, {.subject = subject});
    }
    Result<std::vector<std::string>> fullyDefineWith(const FullyDefineLayout& layout, const std::function<std::string(double, bool)>& valueText) {
        return api_sketch::of(*s_).sketchFullyDefineWith(layout, valueText);
    }

private:
    SessionPtr s_;
    mutable std::shared_ptr<const doc::Document> snapshot_;
};

constexpr int REC_WAIT_MS = 600000;
constexpr double REC_NAME_TOL = 1e-4;
constexpr double REC_PLANE_TOL = 1e-6;
constexpr size_t REC_ATTEMPTS_MAX_WORK = 4000;
constexpr double REC_NOTE_FACE_TOL = 1e-3;
std::string recHistorySuffix() { return doc::nameBase("reconstruct.history"); }
constexpr double REC_REMAP_REL = 1e-2;

thread_local bool t_rawNumbers = false;
thread_local bool t_noiseRemoved = false;

constexpr double RIB_END_INSET = 0.05;
constexpr double RIB_OUTSIDE_REL = 1e-6;

std::string num(double v) {
    const double r = std::round(v * 1e6) / 1e6;
    if (!t_rawNumbers && std::abs(v - r) <= rec::REC_LIN_TOL) {
        if (!t_noiseRemoved && std::abs(v) >= 1e-12 && significantDigits(v, 10) != significantDigits(r, 10)) t_noiseRemoved = true;
        v = r;
    }
    if (std::abs(v) < 1e-12) v = 0;
    return significantDigits(v, 10);
}
Json arr3(const Vec3& v) { return Json::array({v.x(), v.y(), v.z()}); }

std::string datumAxis(const Point3& o, const Vec3& d) {
    for (const auto& a : sketch::datumAxisDirections())
        if (d.normalized().cross(a.dir).norm() <= REC_PLANE_TOL && o.cross(a.dir).norm() <= REC_PLANE_TOL * 10) return a.id;
    return {};
}

struct AddedCurve {
    std::string id;
    bool line = false;
    std::string a, b;
    Point2 pa = Point2::Zero(), pb = Point2::Zero();
};

std::vector<Json> revolveDimensions(const std::vector<AddedCurve>& curves, const std::map<std::string, std::string>& ids, const std::string& axis,
                                    const std::function<std::string(double)>& mm) {
    const double tol = rec::REC_LIN_TOL * 100;
    auto real = [&](const std::string& t) { return ids.count(t) ? ids.at(t) : std::string(); };
    auto across = [&](const Point2& p, const AddedCurve* self) -> const AddedCurve* {
        for (const auto& c : curves)
            if (&c != self && c.line && std::abs(c.pa.y() - c.pb.y()) <= tol && ((c.pa - p).norm() <= tol || (c.pb - p).norm() <= tol)) return &c;
        return nullptr;
    };
    auto inside = [&](const Point2& q) {
        bool in = false;
        for (const auto& c : curves) {
            const Point2 &a = c.pa, &b = c.pb;
            if ((a.y() > q.y()) != (b.y() > q.y()) && q.x() < a.x() + (b.x() - a.x()) * (q.y() - a.y()) / (b.y() - a.y())) in = !in;
        }
        return in;
    };
    std::vector<Json> out;
    std::vector<double> levels;
    std::set<const AddedCurve*> bottoms;
    for (const auto& c : curves) {
        if (!c.line || std::abs(c.pa.x() - c.pb.x()) > tol || (c.pa - c.pb).norm() <= tol || c.pa.x() <= tol) continue;
        const AddedCurve* l = across(c.pa, &c);
        const AddedCurve* r = across(c.pb, &c);
        if (!l || !r) continue;
        const Point2 lo = (l->pa - c.pa).norm() <= tol ? l->pb : l->pa, ro = (r->pa - c.pb).norm() <= tol ? r->pb : r->pa;
        const std::string lid = (l->pa - c.pa).norm() <= tol ? l->b : l->a;
        if (std::abs(lo.x() - ro.x()) > tol || std::abs(lo.x() - c.pa.x()) <= tol) continue;
        if (inside(Point2((lo.x() + c.pa.x()) / 2, (c.pa.y() + c.pb.y()) / 2))) continue;
        if (real(c.id).empty() || real(lid).empty()) continue;
        out.push_back({{"type", "distance"}, {"refs", {real(lid), real(c.id)}}, {"value", mm(std::abs(lo.x() - c.pa.x()))}});
        bottoms.insert(&c);
    }
    auto seen = [&](const std::vector<double>& v, double x) { return std::any_of(v.begin(), v.end(), [&](double y) { return std::abs(x - y) <= tol; }); };
    for (const auto& c : curves)
        for (const auto& [id, p] : {std::pair{c.a, c.pa}, std::pair{c.b, c.pb}}) {
            if (p.x() <= tol || seen(levels, p.x())) continue;
            levels.push_back(p.x());
            const bool onlyBottoms = std::all_of(curves.begin(), curves.end(), [&](const AddedCurve& o) {
                const bool reaches = std::abs(o.pa.x() - p.x()) <= tol || std::abs(o.pb.x() - p.x()) <= tol;
                const bool sideLine = o.line && std::abs(o.pa.y() - o.pb.y()) <= tol;
                return !reaches || bottoms.count(&o) || sideLine;
            });
            if (onlyBottoms && std::any_of(bottoms.begin(), bottoms.end(), [&](const AddedCurve* b) { return std::abs(b->pa.x() - p.x()) <= tol; }))
                continue;
            if (real(id).empty()) continue;
            out.push_back({{"type", "distance"}, {"refs", {real(id), axis}}, {"value", mm(2 * p.x())}, {"diametral", true}});
        }
    return out;
}

Point2 curvePoint(const kernel::Curve2& c) {
    using C2 = kernel::Curve2::Kind;
    if (c.kind == C2::Line) return (c.p1 + c.p2) / 2;
    if (c.kind == C2::Arc) return c.start;
    if (c.kind == C2::Spline) return c.p1;
    if (c.kind == C2::Ellipse) return c.center + c.radius * Point2(std::cos(c.angle), std::sin(c.angle));
    return c.center + Point2(c.radius, 0);
}

struct RemapGeo {
    naming::EntityKind kind = naming::EntityKind::Face;
    Point3 key = Point3::Zero();
    double measure = 0;
    int type = -1;
    std::optional<Vec3> normal;
};
RemapGeo remapGeo(const kernel::Kernel& k, const regen::PartState& st, naming::EntityKind kind, int idx, const regen::Motion3& m) {
    RemapGeo g;
    g.kind = kind;
    if (kind == naming::EntityKind::Face) {
        const auto& fe = st.names.faces.at(size_t(idx));
        const kernel::Shape& body = st.bodies.at(size_t(fe.body)).shape;
        const auto si = kernel::geometry(k).faceSurface(body, fe.face);
        g.key = fe.key, g.measure = fe.measure, g.type = int(si.kind);
        if (si.kind == kernel::SurfaceInfo::Kind::Plane) g.normal = m.applyDir(kernel::geometry(k).faceNormalAt(body, fe.face, fe.key).normalized());
    } else if (kind == naming::EntityKind::Edge) {
        const auto& ee = st.names.edges.at(size_t(idx));
        g.key = ee.key, g.measure = ee.measure, g.type = int(kernel::geometry(k).edgeCurve(st.bodies.at(size_t(ee.body)).shape, ee.logical).kind);
    } else {
        g.key = st.names.vertices.at(size_t(idx)).key;
    }
    g.key = m.apply(g.key);
    return g;
}

struct RemapTarget {
    std::string prefix;
    regen::StatePtr state;
    regen::Motion3 motion;
};

struct RemapIndex {
    struct Cand {
        RemapGeo geo;
        std::string name;
    };
    std::map<naming::EntityKind, std::vector<Cand>> byKind;
};

RemapIndex remapIndex(const kernel::Kernel& k, const std::vector<RemapTarget>& to) {
    RemapIndex out;
    for (const auto kind : {naming::EntityKind::Face, naming::EntityKind::Edge, naming::EntityKind::Vertex}) {
        auto& list = out.byKind[kind];
        for (const auto& t : to) {
            if (!t.state) continue;
            const auto& names = t.state->names;
            const size_t n = kind == naming::EntityKind::Face ? names.faces.size()
                             : kind == naming::EntityKind::Edge ? names.edges.size() : names.vertices.size();
            for (size_t i = 0; i < n; ++i) {
                const std::string& full = kind == naming::EntityKind::Face ? names.faces[i].full
                                          : kind == naming::EntityKind::Edge ? names.edges[i].full : names.vertices[i].full;
                const auto nr = naming::resolve(full, kind, names);
                if (naming::refFate(nr, false) != naming::RefFate::Resolved || nr.entities.front().index != int(i)) continue;
                list.push_back({remapGeo(k, *t.state, kind, int(i), t.motion), t.prefix + full});
            }
        }
    }
    return out;
}

std::optional<std::string> remapName(const kernel::Kernel& k, const regen::PartState& from, const std::string& name,
                                     const RemapIndex& index, double tol) {
    auto pn = naming::parse(name);
    if (!pn) return std::nullopt;
    const auto rr = naming::resolve(name, pn->kind, from.names);
    if (naming::refFate(rr, false) != naming::RefFate::Resolved) return std::nullopt;
    const RemapGeo g = remapGeo(k, from, pn->kind, rr.entities.front().index, regen::Motion3{});
    struct Hit {
        double d;
        const std::string* name;
    };
    std::vector<Hit> hits;
    if (auto it = index.byKind.find(pn->kind); it != index.byKind.end())
        for (const auto& c : it->second) {
            if (c.geo.type != g.type) continue;
            const double d = (c.geo.key - g.key).norm();
            if (d > tol) continue;
            if (std::abs(c.geo.measure - g.measure) > REC_REMAP_REL * std::max(c.geo.measure, g.measure) + tol) continue;
            if (g.normal && (!c.geo.normal || c.geo.normal->dot(*g.normal) < 1 - rec::REC_ANGLE_TOL)) continue;
            hits.push_back({d, &c.name});
        }
    if (hits.empty()) return std::nullopt;
    std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.d < b.d; });
    if (hits.size() > 1 && hits[1].d - hits[0].d <= tol / 10) return std::nullopt;
    return *hits[0].name;
}

}

std::optional<doc::Document> ReconstructApi::buildReconstruction(const doc::Document& from, const std::string& bodyId, int position, const std::string& name,
                                                          const rec::Plan& P, const std::optional<kernel::Shape>& baseShape, size_t first,
                                                          const std::set<size_t>& skipOps, bool verify, const kernel::Shape& source,
                                                          double roundTol, ReconstructReport& report, size_t& failedOp,
                                                          const Cancel* cancel) const {
    failedOp = SIZE_MAX;
    struct RawNumbers {
        bool old;
        explicit RawNumbers(bool raw) : old(t_rawNumbers) { t_rawNumbers = raw; }
        ~RawNumbers() { t_rawNumbers = old; }
    } rawNumbers(roundTol < 0);
    const bool raw = roundTol < 0;
    if (raw) roundTol = 0;
    report.roundChanged = false;
    report.baseMatchesCore = false;
    auto rounded = [&report, roundTol](double v) {
        const double r = rec::roundValue(v, roundTol);
        if (num(r) != num(v)) report.roundChanged = true;
        return r;
    };
    auto mm = [rounded](double v) { return num(rounded(v)) + expr::unitSuffix(expr::LENGTH); };
    auto dimText = [rounded](double v, bool angle) {
        return angle ? num(rounded(v * 180 / PI)) + expr::unitSuffix(expr::ANGLE) : num(rounded(v)) + expr::unitSuffix(expr::LENGTH);
    };
    using OK = rec::Op::Kind;
    doc::Document base = from;
    base.activeElement() = bodyId;
    std::string sourceName;
    if (const int bi = base.elementIndex(bodyId); bi >= 0)
        if (const auto* pd = base.elements()[size_t(bi)].features()[0]->pattern()) sourceName = pd->def().value("source", std::string());
    TempSession T(self().k_);
    T.reset(base);
    auto partId = T.addElement("part");
    if (!partId) return std::nullopt;
    if (!T.renameElement(*partId, name) || !T.moveElement(*partId, position)) return std::nullopt;
    report.element = *partId;
    report.features.clear();
    report.base = false;
    report.rounded = false;
    auto fail = [&](const std::string& why) -> std::optional<doc::Document> {
        std::string kept;
        for (size_t j : skipOps) kept += (kept.empty() ? " without op " : ",") + std::to_string(j);
        report.notes.push_back({"verify", "from op " + std::to_string(first) + (baseShape ? " with base" : "") + kept +
                                              (roundTol > 0 ? " rounded" : raw ? " raw" : "") + ": " + why});
        return std::nullopt;
    };
    auto failAt = [&](size_t i, const std::string& why) {
        failedOp = i;
        return fail(why);
    };
    auto state = [&]() -> regen::StatePtr {
        if (!T.waitIdle(REC_WAIT_MS)) return nullptr;
        auto pr = T.regenResult();
        return pr ? pr->final : nullptr;
    };
    auto addFeat = [&](const Json& def) -> std::optional<std::string> {
        auto r = T.addFeature(def);
        if (!r) return std::nullopt;
        if (!T.waitIdle(REC_WAIT_MS)) return std::nullopt;
        auto st = T.featureStatus(*r);
        if (!st || (st->evaluated && st->status == regen::FeatureStatus::Error)) {
            if (std::getenv("CONSTRUE_REC_TRACE") && st)
                for (const auto& m : st->messages) std::fprintf(stderr, "feature error: %s %s\n", m.e.code.c_str(), def.dump().substr(0, 200).c_str());
            return std::nullopt;
        }
        const std::string type = def.value("type", std::string());
        if (type == "fillet" || type == "chamfer")
            for (const auto& m : st->messages)
                if (m.e.code == "REGEN_DRESS_ONE_BY_ONE" || m.e.code == "REGEN_FILLET_REDUCED") return std::nullopt;
        return *r;
    };
    auto planeRef = [&](const Plane& p, const Point3& interior) -> Json {
        for (const auto& d : sketch::datumPlaneNormals())
            if (p.normal.cross(d.dir).norm() <= REC_PLANE_TOL && std::abs(p.origin.dot(d.dir)) <= REC_PLANE_TOL * 10) return Json{{"datum", d.id}};
        if (auto st = state()) {
            std::string best;
            for (const auto& fe : st->names.faces) {
                const auto& shape = st->bodies[size_t(fe.body)].shape;
                const auto si = kernel::geometry(self().k_).faceSurface(shape, fe.face);
                if (si.kind != kernel::SurfaceInfo::Kind::Plane || si.dir.normalized().dot(p.normal) < 1 - REC_PLANE_TOL) continue;
                if (std::abs((p.origin - si.point).dot(p.normal)) > REC_PLANE_TOL * 10) continue;
                if (kernel::geometry(self().k_).distanceToFace(shape, fe.face, interior) > REC_PLANE_TOL * 10) continue;
                if (best.empty() || fe.full < best) best = fe.full;
            }
            if (!best.empty()) return Json{{"face", best}};
        }
        return Json{{"frame", {{"origin", arr3(p.origin)}, {"x", arr3(p.x)}, {"y", arr3(p.y)}}}};
    };
    auto openSketch = [&](const Plane& p, const Point3& interior) -> std::optional<std::pair<std::string, Plane>> {
        auto sid = T.createSketch(planeRef(p, interior));
        if (!sid) return std::nullopt;
        if (!T.waitIdle(REC_WAIT_MS)) return std::nullopt;
        auto ss = T.sketchState(*sid);
        if (!ss) return std::nullopt;
        return std::make_pair(*sid, ss->frame);
    };
    auto closeSketch = [&](const std::vector<Json>& dims = {}) {
        (void)sketchops::addDesignRelations(T.session(), rec::REC_LIN_TOL * 100);
        if (!dims.empty()) (void)sketchops::addKeepingSolvable(T.session(), dims);
        FullyDefineLayout layout;
        layout.besideElement = true;
        (void)T.fullyDefineWith(layout, dimText);
        (void)T.exitSketch();
    };
    auto addCurves = [&](const rec::Op& op, const Plane& frame, std::vector<std::string>* axisLines, bool constructionAxis,
                         std::vector<AddedCurve>* curvesOut = nullptr) -> std::optional<std::map<std::string, std::string>> {
        const bool flip = frame.normal.dot(op.plane.normal) < 0;
        auto L = [&](const Point2& q) { return frame.toLocal(op.plane.toWorld(q)); };
        Json items = Json::array();
        int n = 0;
        std::vector<std::pair<std::string, Point2>> ends;
        auto pt = [&](const Point2& q, bool end) {
            const std::string id = "t" + std::to_string(++n);
            items.push_back({{"id", id}, {"type", "point"}, {"x", q.x()}, {"y", q.y()}});
            if (end) ends.push_back({id, q});
            return id;
        };
        using C2 = kernel::Curve2::Kind;
        for (const auto& c : op.curves) {
            if (c.kind == C2::Line) {
                const std::string a = pt(L(c.p1), true), b = pt(L(c.p2), true);
                const std::string id = "t" + std::to_string(++n);
                items.push_back({{"id", id}, {"type", "line"}, {"p1", a}, {"p2", b}});
                if (curvesOut) curvesOut->push_back({id, true, a, b, c.p1, c.p2});
                if (axisLines && op.kind == OK::Revolve && std::abs(c.p1.x()) <= 1e-9 && std::abs(c.p2.x()) <= 1e-9) axisLines->push_back(id);
            } else if (c.kind == C2::Circle) {
                const std::string ce = pt(L(c.center), false);
                items.push_back({{"id", "t" + std::to_string(++n)}, {"type", "circle"}, {"center", ce}, {"r", c.radius}});
            } else if (c.kind == C2::Arc) {
                const std::string ce = pt(L(c.center), false);
                const std::string s = pt(L(flip ? c.end : c.start), true), e = pt(L(flip ? c.start : c.end), true);
                items.push_back({{"id", "t" + std::to_string(++n)}, {"type", "arc"}, {"center", ce}, {"start", s}, {"end", e}});
                if (curvesOut) curvesOut->push_back({"t" + std::to_string(n), false, s, e, flip ? c.end : c.start, flip ? c.start : c.end});
            } else if (c.kind == C2::Ellipse) {
                const std::string ce = pt(L(c.center), false);
                const Vec3 u = std::cos(c.angle) * op.plane.x + std::sin(c.angle) * op.plane.y;
                items.push_back({{"id", "t" + std::to_string(++n)}, {"type", "ellipse"}, {"center", ce}, {"rx", c.radius}, {"ry", c.minor},
                                 {"angle", std::atan2(u.dot(frame.y), u.dot(frame.x))}});
            } else if (c.kind == C2::Spline) {
                Json poles = Json::array();
                const auto& sp = c.spline;
                for (size_t i = 0; i < sp.poles.size(); ++i) poles.push_back(pt(L(sp.poles[i]), i == 0 || i + 1 == sp.poles.size()));
                Json e{{"id", "t" + std::to_string(++n)}, {"type", "bspline"}, {"poles", poles}, {"degree", sp.degree},
                       {"knots", sp.knots}, {"mults", sp.mults}};
                if (!sp.weights.empty()) e["weights"] = sp.weights;
                items.push_back(e);
            }
        }
        if (constructionAxis && axisLines) {
            double y0 = 0, y1 = 0;
            for (const auto& c : op.curves)
                for (const Point2& q : {c.p1, c.p2, c.start, c.end, c.center}) y0 = std::min(y0, q.y()), y1 = std::max(y1, q.y());
            if (y1 - y0 < 1) y1 = y0 + 1;
            const std::string a = pt(L(Point2(0, y0)), false), b = pt(L(Point2(0, y1)), false);
            const std::string id = "t" + std::to_string(++n);
            items.push_back({{"id", id}, {"type", "line"}, {"p1", a}, {"p2", b}, {"construction", true}});
            axisLines->push_back(id);
        }
        std::vector<bool> used(ends.size(), false);
        for (size_t i = 0; i < ends.size(); ++i) {
            if (used[i]) continue;
            std::string prev = ends[i].first;
            for (size_t j = i + 1; j < ends.size(); ++j)
                if (!used[j] && (ends[j].second - ends[i].second).norm() <= rec::REC_LIN_TOL * 100) {
                    used[j] = true;
                    items.push_back({{"type", "coincident"}, {"refs", {prev, ends[j].first}}});
                    prev = ends[j].first;
                }
        }
        auto r = T.sketchAdd(items);
        if (!r) return std::nullopt;
        return *r;
    };
    auto addPoints = [&](const std::vector<Point3>& pts, const Plane& frame) -> std::optional<std::vector<std::string>> {
        Json items = Json::array();
        int n = 0;
        for (const auto& p : pts) {
            const Point2 q = frame.toLocal(p);
            items.push_back({{"id", "t" + std::to_string(++n)}, {"type", "point"}, {"x", q.x()}, {"y", q.y()}});
        }
        auto r = T.sketchAdd(items);
        if (!r) return std::nullopt;
        std::vector<std::string> ids;
        for (int k = 1; k <= n; ++k) ids.push_back(r->count("t" + std::to_string(k)) ? r->at("t" + std::to_string(k)) : std::string());
        return ids;
    };
    auto circularAxis = [&](const rec::Op& p, bool& reverse) -> std::optional<Json> {
        if (const std::string d = datumAxis(p.axisOrigin, p.axisDir); !d.empty()) {
            for (const auto& a : sketch::datumAxisDirections())
                if (d == a.id) reverse = p.axisDir.dot(a.dir) < 0;
            return Json{{"datum", d}};
        }
        auto st = state();
        if (!st) return std::nullopt;
        std::string best;
        Vec3 bestDir = Vec3::UnitZ();
        for (const auto& fe : st->names.faces) {
            const auto si = kernel::geometry(self().k_).faceSurface(st->bodies[size_t(fe.body)].shape, fe.face);
            if (si.kind != kernel::SurfaceInfo::Kind::Cylinder) continue;
            if (si.dir.normalized().cross(p.axisDir.normalized()).norm() > REC_PLANE_TOL) continue;
            if ((p.axisOrigin - si.point).cross(si.dir.normalized()).norm() > REC_PLANE_TOL * 10) continue;
            if (best.empty() || fe.full < best) best = fe.full, bestDir = si.dir;
        }
        if (best.empty()) return std::nullopt;
        reverse = p.axisDir.dot(bestDir) < 0;
        return Json{{"face", best}};
    };
    std::map<std::string, Point3> probeOf;
    auto edgeNames = [&](const std::vector<rec::EdgeKey>& keys) -> std::optional<std::vector<std::string>> {
        probeOf.clear();
        auto st = state();
        if (!st) return std::nullopt;
        std::vector<std::string> out;
        auto lookup = [&](const rec::EdgeKey& ek) {
            for (const auto& e : st->names.edges)
                if ((e.key - ek.key).norm() <= REC_NAME_TOL && std::abs(e.measure - ek.length) <= REC_NAME_TOL) return e.full;
            return std::string();
        };
        auto unionOf = [&](const rec::EdgeKey& ek) {
            using CK = kernel::CurveInfo::Kind;
            std::vector<std::string> none;
            if (ek.kind == CK::Other) return none;
            struct Cand {
                const naming::EdgeEntry* e;
                kernel::CurveInfo c;
            };
            std::vector<Cand> cands;
            for (const auto& e : st->names.edges) {
                if (e.measure > ek.length + REC_NAME_TOL || (e.key - ek.key).norm() > ek.length + REC_NAME_TOL) continue;
                auto c = kernel::geometry(self().k_).edgeCurve(st->bodies[size_t(e.body)].shape, e.logical);
                if (c.kind == ek.kind) cands.push_back({&e, c});
            }
            auto sameCurve = [](const kernel::CurveInfo& a, const kernel::CurveInfo& b) {
                if (a.kind == CK::Circle)
                    return (a.center - b.center).norm() <= REC_NAME_TOL && std::abs(a.radius - b.radius) <= REC_NAME_TOL &&
                           a.axis.normalized().cross(b.axis.normalized()).norm() <= REC_PLANE_TOL;
                const Vec3 d = (a.p2 - a.p1).normalized();
                auto off = [&](const Point3& q) { return (q - a.p1 - (q - a.p1).dot(d) * d).norm(); };
                return d.cross((b.p2 - b.p1).normalized()).norm() <= REC_PLANE_TOL && off(b.p1) <= REC_NAME_TOL && off(b.p2) <= REC_NAME_TOL;
            };
            std::vector<bool> used(cands.size(), false);
            for (size_t i = 0; i < cands.size(); ++i) {
                if (used[i]) continue;
                std::vector<size_t> group;
                for (size_t j = i; j < cands.size(); ++j)
                    if (!used[j] && sameCurve(cands[i].c, cands[j].c)) group.push_back(j), used[j] = true;
                if (group.size() < 2 || group.size() > 12) continue;
                for (unsigned mask = 1; mask < (1u << group.size()); ++mask) {
                    std::vector<size_t> pick;
                    for (size_t q = 0; q < group.size(); ++q)
                        if (mask & (1u << q)) pick.push_back(group[q]);
                    if (pick.size() < 2) continue;
                    double len = 0;
                    Vec3 key = Vec3::Zero();
                    for (size_t q : pick) len += cands[q].e->measure, key += cands[q].e->measure * Vec3(cands[q].e->key);
                    const double tol = REC_NAME_TOL * double(pick.size());
                    if (std::abs(len - ek.length) > tol || len <= 0 || (Point3(key / len) - ek.key).norm() > tol) continue;
                    std::vector<std::string> names;
                    for (size_t q : pick) names.push_back(cands[q].e->full);
                    return names;
                }
            }
            return none;
        };
        auto containing = [&](const rec::EdgeKey& ek) {
            using CK = kernel::CurveInfo::Kind;
            if (ek.kind == CK::Other || !(ek.length > 0)) return std::string();
            for (const auto& e : st->names.edges) {
                if (e.measure < ek.length - REC_NAME_TOL || e.kernelEdges.empty()) continue;
                const auto& shape = st->bodies[size_t(e.body)].shape;
                const auto c = kernel::geometry(self().k_).edgeCurve(shape, e.logical);
                if (c.kind != ek.kind) continue;
                std::vector<Point3> pts;
                if (c.kind == CK::Line) {
                    const Vec3 d = (c.p2 - c.p1).normalized();
                    pts = {ek.key, ek.key + d * (ek.length / 2), ek.key - d * (ek.length / 2)};
                } else {
                    const Vec3 ax = c.axis.normalized();
                    Vec3 u = ek.key - c.center;
                    u -= u.dot(ax) * ax;
                    if (u.norm() <= REC_NAME_TOL || !(c.radius > 0)) continue;
                    u.normalize();
                    const Vec3 v = ax.cross(u);
                    const double half = ek.length / c.radius / 2;
                    for (const double a : {0.0, half, -half}) pts.push_back(c.center + c.radius * (std::cos(a) * u + std::sin(a) * v));
                }
                bool on = true;
                for (const auto& q : pts) {
                    double d = std::numeric_limits<double>::infinity();
                    for (int ke : e.kernelEdges) d = std::min(d, kernel::geometry(self().k_).distanceToEdge(shape, ke, q));
                    if (d > REC_NAME_TOL * 10) on = false;
                }
                if (on) {
                    probeOf[e.full] = pts[0];
                    return e.full;
                }
            }
            return std::string();
        };
        for (const auto& ek : keys) {
            std::vector<std::string> found{lookup(ek)};
            if (found[0].empty() && !ek.pieces.empty()) {
                found.clear();
                for (const auto& pc : ek.pieces) found.push_back(lookup(pc));
            }
            if (std::find(found.begin(), found.end(), std::string()) != found.end())
                if (auto u = unionOf(ek); !u.empty()) found = u;
            if (std::find(found.begin(), found.end(), std::string()) != found.end())
                if (auto c = containing(ek); !c.empty()) found = {c};
            for (const auto& f : found) {
                if (f.empty()) return std::nullopt;
                if (std::find(out.begin(), out.end(), f) == out.end()) out.push_back(f);
            }
        }
        return out;
    };

    if (baseShape) {
        auto brep = kernel::exchange(self().k_).shapeToBrep(*baseShape);
        if (!brep) return fail("brep");
        doc::Document nd = T.doc();
        auto f = std::make_shared<doc::Feature>();
        f->id() = doc::allocate(nd, doc::IdKind::Feature);
        f->type() = doc::FeatureType::Import;
        f->name() = doc::defaultFeatureName(nd.active(), doc::FeatureType::Import);
        doc::PatternData pd;
        pd.def() = Json{{"brep", *brep}};
        if (!sourceName.empty()) pd.def()["source"] = sourceName;
        f->data() = std::move(pd);
        const std::string fid = f->id();
        nd.active().features().push_back(f);
        if (!T.commit(std::move(nd), "undo.addFeature", fid)) return fail("import");
        report.base = true;
        report.features.push_back({fid, "import"});
    }
    {
        std::map<size_t, std::string> featOf;
        struct SharedSketch {
            std::string sketch;
            Plane frame;
            std::vector<sketch::Region> regions;
        };
        std::map<size_t, SharedSketch> sharedSketch;
        auto regionsInside = [](const SharedSketch& sh, const rec::Op& op) {
            Json ids = Json::array();
            for (const auto& r : sh.regions)
                if (rec::insideCurves(op.curves, op.plane.toLocal(sh.frame.toWorld(r.interiorPoint)))) ids.push_back(r.regionId);
            return ids;
        };
        std::set<size_t> skip = skipOps;
        double volumeBefore = std::numeric_limits<double>::quiet_NaN();
        bool chainDone = false;
        for (size_t i = first; i < P.ops.size(); ++i) {
            if (cancelled(cancel)) return std::nullopt;
            if (skip.count(i)) continue;
            const rec::Op& op = P.ops[i];
            if (op.kind != OK::Fillet && op.kind != OK::Chamfer) chainDone = false;
            if (std::getenv("CONSTRUE_REC_TRACE")) std::fprintf(stderr, "start op %zu kind %d\n", i, int(op.kind)), std::fflush(stderr);
            std::optional<std::string> fid;
            const std::string idx = "op " + std::to_string(i);
            switch (op.kind) {
                case OK::Extrude: {
                    if (op.sketchOf >= 0 && sharedSketch.count(size_t(op.sketchOf))) {
                        const auto& sh = sharedSketch.at(size_t(op.sketchOf));
                        const Json prof = regionsInside(sh, op);
                        if (prof.empty()) return failAt(i, idx + " regions");
                        const Vec3 want = op.reverse ? Vec3(-op.plane.normal) : op.plane.normal;
                        const bool rev = sh.frame.normal.dot(want) < 0;
                        fid = addFeat({{"type", "extrude"}, {"sketch", sh.sketch}, {"profiles", prof}, {"direction", rev ? "reverse" : "normal"},
                                       {"end", {{"type", "blind"}, {"depth", mm(op.depth)}}}, {"operation", op.cut ? "cut" : "add"}, {"targets", "all"}});
                        break;
                    }
                    rec::Op eop = op;
                    for (size_t j = i + 1; j < P.ops.size(); ++j)
                        if (P.ops[j].target == int(i) && P.ops[j].kind == OK::Pattern && P.ops[j].circular && !P.ops[j].curves.empty()) {
                            bool rv = false;
                            if (!circularAxis(P.ops[j], rv)) {
                                eop.curves = P.ops[j].curves;
                                skip.insert(j);
                            }
                        }
                    Point3 interior = op.plane.origin;
                    if (!eop.curves.empty()) {
                        const auto& c = eop.curves[0];
                        interior = op.plane.toWorld(curvePoint(c));
                    }
                    auto sk = openSketch(op.plane, interior);
                    if (!sk) return failAt(i, idx + " sketch");
                    if (op.text && sk->second.normal.dot(op.plane.normal) > 0) {
                        std::vector<rec::Op::Text> texts = {*op.text};
                        texts.insert(texts.end(), op.moreTexts.begin(), op.moreTexts.end());
                        Json items = Json::array();
                        for (size_t q = 0; q < texts.size(); ++q) {
                            const auto& tx = texts[q];
                            const Point2 a = sk->second.toLocal(op.plane.toWorld(tx.anchor));
                            const Point2 b = sk->second.toLocal(op.plane.toWorld(tx.anchor + Point2(std::cos(tx.angle), std::sin(tx.angle))));
                            const double ang = std::atan2(b.y() - a.y(), b.x() - a.x());
                            const std::string pid = "t" + std::to_string(2 * q + 1), tid = "t" + std::to_string(2 * q + 2);
                            items.push_back({{"id", pid}, {"type", "point"}, {"x", a.x()}, {"y", a.y()}});
                            Json item = {{"id", tid}, {"type", "text"}, {"anchor", pid}, {"text", tx.text}, {"font", tx.font},
                                         {"height", rounded(tx.height)}, {"angle", ang}};
                            if (tx.kerning) item["kerning"] = true;
                            items.push_back(item);
                        }
                        if (!T.sketchAdd(items)) return failAt(i, idx + " text");
                    } else {
                        rec::Op all = eop;
                        all.curves.insert(all.curves.end(), op.shared.begin(), op.shared.end());
                        if (!addCurves(all, sk->second, nullptr, false)) return failAt(i, idx + " curves");
                    }
                    closeSketch();
                    Json prof = "all";
                    if (!op.shared.empty() && !op.text) {
                        SharedSketch sh{sk->first, sk->second, {}};
                        if (auto ss = T.sketchState(sk->first)) sh.regions = ss->result.profiles.regions;
                        prof = regionsInside(sh, eop);
                        if (!prof.empty()) {
                            sharedSketch[i] = std::move(sh);
                        } else {
                            if (std::getenv("CONSTRUE_REC_TRACE")) {
                                std::fprintf(stderr, "shared sketch op %zu: %zu regions, own curves %zu, shared %zu\n", i, sh.regions.size(), eop.curves.size(), op.shared.size());
                                for (const auto& r : sh.regions) {
                                    const Point2 q = op.plane.toLocal(sh.frame.toWorld(r.interiorPoint));
                                    std::fprintf(stderr, "  region %s interior (%.6g %.6g)\n", r.regionId.c_str(), q.x(), q.y());
                                }
                                for (const auto& c : eop.curves)
                                    std::fprintf(stderr, "  curve %d p1(%.6g %.6g) p2(%.6g %.6g) c(%.6g %.6g) r %.6g\n", int(c.kind), c.p1.x(), c.p1.y(), c.p2.x(), c.p2.y(), c.center.x(), c.center.y(), c.radius);
                            }
                            if (!T.deleteFeature(sk->first)) return failAt(i, idx + " regions");
                            sk = openSketch(op.plane, interior);
                            if (!sk) return failAt(i, idx + " sketch");
                            if (!addCurves(eop, sk->second, nullptr, false)) return failAt(i, idx + " curves");
                            closeSketch();
                            prof = "all";
                        }
                    }
                    const Vec3 want = op.reverse ? Vec3(-op.plane.normal) : op.plane.normal;
                    const bool rev = sk->second.normal.dot(want) < 0;
                    const Json end = op.through ? Json{{"type", op.both ? "throughAllBoth" : "throughAll"}}
                                                : Json{{"type", "blind"}, {"depth", mm(op.depth)}};
                    fid = addFeat({{"type", "extrude"}, {"sketch", sk->first}, {"profiles", prof}, {"direction", rev ? "reverse" : "normal"},
                                   {"end", end}, {"operation", op.cut ? "cut" : "add"}, {"targets", "all"}});
                    break;
                }
                case OK::Revolve: {
                    auto sk = openSketch(op.plane, op.plane.origin);
                    if (!sk) return failAt(i, idx + " sketch");
                    const std::string datum = datumAxis(op.axisOrigin, op.axisDir);
                    bool onAxis = false;
                    for (const auto& c : op.curves)
                        onAxis = onAxis || (c.kind == kernel::Curve2::Kind::Line && std::abs(c.p1.x()) <= 1e-9 && std::abs(c.p2.x()) <= 1e-9);
                    std::vector<std::string> axisLines;
                    std::vector<AddedCurve> curves;
                    auto added = addCurves(op, sk->second, &axisLines, datum.empty() && !onAxis, &curves);
                    if (!added) return failAt(i, idx + " curves");
                    std::string axisRef = axisLines.empty() ? std::string() : added->at(axisLines[0]);
                    if (axisRef.empty() && !datum.empty()) {
                        const Plane& fr = sk->second;
                        const Vec3 a = op.axisDir.normalized();
                        const Vec3 off = (fr.origin - op.axisOrigin) - (fr.origin - op.axisOrigin).dot(a) * a;
                        const char* src = std::abs(std::abs(a.dot(fr.y)) - 1) <= REC_PLANE_TOL ? "sketch:y"
                                          : std::abs(std::abs(a.dot(fr.x)) - 1) <= REC_PLANE_TOL ? "sketch:x"
                                                                                                 : nullptr;
                        if (src && off.norm() <= rec::REC_LIN_TOL * 100)
                            if (auto pr = T.sketchAdd(Json::array({{{"id", "t1"}, {"type", "projected"}, {"source", src}, {"construction", true}}})); pr && pr->count("t1"))
                                axisRef = pr->at("t1");
                    }
                    closeSketch(axisRef.empty() ? std::vector<Json>{} : revolveDimensions(curves, *added, axisRef, mm));
                    Json axis;
                    if (!datum.empty()) axis = {{"datum", datum}};
                    else if (!axisLines.empty()) axis = {{"sketchLine", added->at(axisLines[0])}};
                    else return failAt(i, idx + " axis");
                    const Json angle = op.sector > 0 ? Json{{"type", "symmetric"}, {"value", num(op.sector * 180 / PI) + expr::unitSuffix(expr::ANGLE)}} : Json{{"type", "full"}};
                    fid = addFeat({{"type", "revolve"}, {"sketch", sk->first}, {"profiles", "all"}, {"axis", axis}, {"angle", angle},
                                   {"operation", op.cut ? "cut" : "add"}, {"targets", "all"}});
                    break;
                }
                case OK::Hole:
                case OK::CircleCut: {
                    std::vector<Point3> pts = op.points;
                    for (size_t j = i + 1; j < P.ops.size(); ++j)
                        if (P.ops[j].target == int(i) && P.ops[j].kind == OK::Pattern && P.ops[j].circular) {
                            bool rv = false;
                            if (!circularAxis(P.ops[j], rv)) {
                                pts = P.ops[j].points;
                                skip.insert(j);
                            }
                        }
                    auto sk = openSketch(op.plane, pts[0]);
                    if (!sk) return failAt(i, idx + " sketch");
                    std::vector<std::string> centers;
                    if (op.kind == OK::Hole) {
                        auto ids = addPoints(pts, sk->second);
                        if (!ids) return failAt(i, idx + " points");
                        centers = *ids;
                    } else {
                        rec::Op circles = op;
                        circles.curves.clear();
                        for (const auto& p : pts) {
                            kernel::Curve2 c;
                            c.kind = kernel::Curve2::Kind::Circle;
                            c.center = op.plane.toLocal(p);
                            c.radius = op.radius;
                            circles.curves.push_back(c);
                        }
                        auto added = addCurves(circles, sk->second, nullptr, false);
                        if (!added) return failAt(i, idx + " circles");
                        for (size_t k = 0; k < pts.size(); ++k) {
                            const std::string t = "t" + std::to_string(2 * k + 1);
                            centers.push_back(added->count(t) ? added->at(t) : std::string());
                        }
                    }
                    std::vector<Json> radial;
                    for (size_t j = i + 1; j < P.ops.size(); ++j) {
                        const auto& pj = P.ops[j];
                        if (pj.target != int(i) || pj.kind != OK::Pattern || !pj.circular || skip.count(j)) continue;
                        const Plane& fr = sk->second;
                        if (pj.axisDir.normalized().cross(fr.normal).norm() > REC_PLANE_TOL) continue;
                        const Point3 a = pj.axisOrigin + (fr.origin - pj.axisOrigin).dot(fr.normal) * fr.normal;
                        if ((a - fr.origin).norm() > rec::REC_LIN_TOL * 100) continue;
                        for (size_t k = 0; k < pts.size() && k < centers.size(); ++k) {
                            const double r = (fr.toLocal(pts[k])).norm();
                            if (centers[k].empty() || r <= rec::REC_LIN_TOL * 100) continue;
                            radial.push_back({{"type", "distance"}, {"refs", {centers[k], "origin"}}, {"value", mm(r)}});
                        }
                    }
                    closeSketch(radial);
                    const bool rev = sk->second.normal.dot(op.plane.normal) < 0;
                    if (op.kind == OK::Hole) {
                        Json def = {{"type", "hole"}, {"sketch", sk->first}, {"kind", op.holeKind}, {"size", op.size}};
                        if (op.holeKind != "tapped") def["fit"] = op.fit;
                        else if (op.pitch > 0) def["pitch"] = op.pitch;
                        def["end"] = op.through ? Json{{"type", "throughAll"}} : Json{{"type", "blind"}, {"depth", mm(op.depth)}};
                        if (rev) def["reverse"] = true;
                        fid = addFeat(def);
                    } else {
                        const Json end = op.both ? Json{{"type", "throughAllBoth"}}
                                         : op.through ? Json{{"type", "throughAll"}}
                                                      : Json{{"type", "blind"}, {"depth", mm(op.depth)}};
                        fid = addFeat({{"type", "extrude"}, {"sketch", sk->first}, {"profiles", "all"}, {"direction", rev ? "normal" : "reverse"},
                                       {"end", end}, {"operation", "cut"}, {"targets", "all"}});
                    }
                    break;
                }
                case OK::Pattern: {
                    auto t = featOf.find(size_t(op.target));
                    if (t == featOf.end()) return failAt(i, idx + " pattern target");
                    Json def = {{"type", "pattern"}, {"features", {t->second}}};
                    if (op.circular) {
                        bool rv = false;
                        auto axis = circularAxis(op, rv);
                        if (!axis) return failAt(i, idx + " pattern axis");
                        def["mode"] = "circular";
                        def["axis"] = *axis;
                        def["count"] = std::to_string(op.count);
                        def["angle"] = "360" + expr::unitSuffix(expr::ANGLE);
                        if (rv) def["reverse"] = true;
                    } else {
                        def["mode"] = "linear";
                        Json dirs = Json::array();
                        for (const auto& d : op.linear) {
                            const std::string ax = datumAxis(Point3::Zero(), d.dir);
                            if (ax.empty()) return failAt(i, idx + " pattern direction");
                            Json jd = {{"ref", {{"datum", ax}}}, {"count", std::to_string(d.count)}, {"spacing", mm(std::abs(d.spacing))}};
                            bool neg = d.spacing < 0;
                            for (const auto& a : sketch::datumAxisDirections())
                                if (ax == a.id && d.dir.dot(a.dir) < 0) neg = !neg;
                            if (neg) jd["reverse"] = true;
                            dirs.push_back(jd);
                        }
                        def["directions"] = dirs;
                    }
                    fid = addFeat(def);
                    break;
                }
                case OK::Mirror: {
                    auto t = featOf.find(size_t(op.target));
                    if (t == featOf.end()) return failAt(i, idx + " mirror target");
                    Json feats = Json::array({t->second});
                    if (op.both && size_t(op.target) < P.ops.size() && P.ops[size_t(op.target)].target >= 0) {
                        auto t2 = featOf.find(size_t(P.ops[size_t(op.target)].target));
                        if (t2 == featOf.end()) return failAt(i, idx + " mirror target");
                        feats = Json::array({t2->second, t->second});
                    }
                    fid = addFeat({{"type", "mirror"}, {"features", feats}, {"plane", {{"datum", op.mirrorPlane}}}});
                    break;
                }
                case OK::Draft: {
                    auto st = state();
                    if (!st) return failAt(i, idx + " state");
                    auto planarFace = [&](const Point3& at, const Vec3& n, bool eitherSide) -> std::pair<std::string, Vec3> {
                        std::string best;
                        Vec3 bestN = n;
                        for (const auto& fe : st->names.faces) {
                            const auto& shape = st->bodies[size_t(fe.body)].shape;
                            const auto si = kernel::geometry(self().k_).faceSurface(shape, fe.face);
                            if (si.kind != kernel::SurfaceInfo::Kind::Plane) continue;
                            const double c = si.dir.normalized().dot(n.normalized());
                            if (c < 1 - REC_PLANE_TOL && !(eitherSide && c < -1 + REC_PLANE_TOL)) continue;
                            if (kernel::geometry(self().k_).distanceToFace(shape, fe.face, at) > REC_PLANE_TOL * 10) continue;
                            if (best.empty() || fe.full < best) best = fe.full, bestN = si.dir.normalized();
                        }
                        return {best, bestN};
                    };
                    auto draftFace = [&](const Point3& at, const Vec3& n) {
                        std::string best;
                        for (const auto& fe : st->names.faces) {
                            const auto& shape = st->bodies[size_t(fe.body)].shape;
                            const auto kind = kernel::geometry(self().k_).faceSurface(shape, fe.face).kind;
                            if (kind != kernel::SurfaceInfo::Kind::Plane && kind != kernel::SurfaceInfo::Kind::Cylinder) continue;
                            if (kernel::geometry(self().k_).distanceToFace(shape, fe.face, at) > REC_PLANE_TOL * 10) continue;
                            if (kernel::geometry(self().k_).faceNormalAt(shape, fe.face, at).normalized().dot(n.normalized()) < 1 - REC_PLANE_TOL) continue;
                            if (best.empty() || fe.full < best) best = fe.full;
                        }
                        return best;
                    };
                    Json faces = Json::array();
                    for (size_t j = 0; j < op.points.size(); ++j) {
                        const std::string name = draftFace(op.points[j], op.normals[j]);
                        if (name.empty()) return failAt(i, idx + " draft face");
                        if (std::find(faces.begin(), faces.end(), Json(name)) == faces.end()) faces.push_back(name);
                    }
                    Json neutral;
                    Vec3 nref = op.plane.normal;
                    for (const auto& d : sketch::datumPlaneNormals())
                        if (neutral.is_null() && op.plane.normal.cross(d.dir).norm() <= REC_PLANE_TOL && std::abs(op.plane.origin.dot(d.dir)) <= REC_PLANE_TOL * 10)
                            neutral = Json{{"datum", d.id}}, nref = d.dir;
                    if (neutral.is_null()) {
                        const auto [name, n] = planarFace(op.points[0], op.plane.normal, true);
                        if (name.empty()) return failAt(i, idx + " neutral");
                        neutral = Json{{"face", name}}, nref = n;
                    }
                    const Vec3 pull = op.reverse ? Vec3(-op.plane.normal) : op.plane.normal;
                    Json def = {{"type", "draft"}, {"faces", faces}, {"neutral", neutral}, {"angle", dimText(op.angle, true)}};
                    if (nref.dot(pull) < 0) def["reverse"] = true;
                    fid = addFeat(def);
                    break;
                }
                case OK::Loft: {
                    std::vector<std::string> sketches;
                    for (int sec = 0; sec < 2; ++sec) {
                        rec::Op so = op;
                        if (sec == 1) so.plane = op.plane2, so.curves = op.curves2;
                        if (so.curves.empty()) return failAt(i, idx + " section");
                        const auto& c = so.curves[0];
                        const Point3 interior = so.plane.toWorld(curvePoint(c));
                        auto sk = openSketch(so.plane, interior);
                        if (!sk) return failAt(i, idx + " sketch");
                        if (!addCurves(so, sk->second, nullptr, false)) return failAt(i, idx + " curves");
                        closeSketch();
                        sketches.push_back(sk->first);
                    }
                    fid = addFeat({{"type", "loft"}, {"sections", {{{"sketch", sketches[0]}}, {{"sketch", sketches[1]}}}}, {"operation", op.cut ? "cut" : "add"}});
                    break;
                }
                case OK::Sweep: {
                    if (op.curves.empty()) return failAt(i, idx + " profile");
                    const Point3 interior = op.plane.toWorld(curvePoint(op.curves[0]));
                    auto sk = openSketch(op.plane, interior);
                    if (!sk) return failAt(i, idx + " sketch");
                    if (!addCurves(op, sk->second, nullptr, false)) return failAt(i, idx + " curves");
                    closeSketch();
                    if (!op.points.empty()) {
                        Json ents = Json::array();
                        int n = 0;
                        auto point = [&](const Point3& q) {
                            const std::string id = "e" + std::to_string(++n);
                            ents.push_back({{"id", id}, {"type", "point"}, {"x", q.x()}, {"y", q.y()}, {"z", q.z()}});
                            return id;
                        };
                        std::string prev;
                        for (size_t q = 0; q + 2 < op.points.size() && q / 3 < op.normals.size(); q += 3) {
                            const Point3 &a = op.points[q], &b = op.points[q + 1], &c = op.points[q + 2];
                            const std::string pa = prev.empty() ? point(a) : prev, pb = point(b);
                            if (op.normals[q / 3].isZero()) {
                                ents.push_back({{"id", "e" + std::to_string(++n)}, {"type", "line"}, {"p1", pa}, {"p2", pb}});
                            } else {
                                const std::string pc = point(c);
                                const bool ccw = (a - c).cross(b - c).dot(op.normals[q / 3]) > 0;
                                ents.push_back({{"id", "e" + std::to_string(++n)}, {"type", "arc"}, {"center", pc}, {"start", ccw ? pa : pb}, {"end", ccw ? pb : pa}});
                            }
                            prev = pb;
                        }
                        auto pk = addFeat({{"type", "sketch3d"}, {"entities", ents}, {"constraints", Json::array()}});
                        if (!pk) return failAt(i, idx + " path sketch");
                        fid = addFeat({{"type", "sweep"}, {"sketch", sk->first}, {"profiles", "all"}, {"path", {{"sketch", *pk}}},
                                       {"operation", op.cut ? "cut" : "add"}});
                        break;
                    }
                    rec::Op path;
                    if (!op.curves2.empty()) {
                        path.plane = op.plane2;
                        path.curves = op.curves2;
                    } else {
                        const Vec3 d = op.axisDir.normalized();
                        path.plane.origin = op.plane.origin;
                        path.plane.normal = d.cross(op.plane.normal).normalized();
                        path.plane.x = d;
                        path.plane.y = path.plane.normal.cross(d);
                        kernel::Curve2 line;
                        line.kind = kernel::Curve2::Kind::Line;
                        line.p1 = Point2(0, 0);
                        line.p2 = Point2(op.depth, 0);
                        path.curves = {line};
                    }
                    auto pk = openSketch(path.plane, path.plane.origin);
                    if (!pk) return failAt(i, idx + " path sketch");
                    if (!addCurves(path, pk->second, nullptr, false)) return failAt(i, idx + " path");
                    closeSketch();
                    fid = addFeat({{"type", "sweep"}, {"sketch", sk->first}, {"profiles", "all"}, {"path", {{"sketch", pk->first}}},
                                   {"operation", op.cut ? "cut" : "add"}});
                    break;
                }
                case OK::Rib: {
                    if (op.curves.empty()) return failAt(i, idx + " profile");
                    auto sk = openSketch(op.plane, op.plane.toWorld(curvePoint(op.curves[0])));
                    if (!sk) return failAt(i, idx + " sketch");
                    rec::Op ribOp = op;
                    if (ribOp.curves.size() == 1 && ribOp.curves[0].kind == kernel::Curve2::Kind::Line) {
                        auto& c = ribOp.curves[0];
                        const Point2 dl = (c.p2 - c.p1) * RIB_END_INSET;
                        c.p1 += dl;
                        c.p2 -= dl;
                    }
                    if (!addCurves(ribOp, sk->second, nullptr, false)) return failAt(i, idx + " curves");
                    closeSketch();
                    fid = addFeat({{"type", "rib"}, {"sketch", sk->first}, {"thickness", mm(op.depth)}});
                    bool good = false;
                    if (fid && i < P.after.size()) {
                        auto cur = state();
                        if (cur && cur->bodies.size() == 1) {
                            auto out = kernel::booleans(self().k_).boolean(kernel::BoolKind::Subtract, cur->bodies[0].shape, P.after[i]);
                            const double v = kernel::mass(self().k_).massProperties(P.after[i]).volume;
                            good = out && (out->shape.null() || kernel::mass(self().k_).massProperties(out->shape).volume <= RIB_OUTSIDE_REL * v);
                        }
                        if (!good && !T.undo()) return failAt(i, idx + " feature");
                    }
                    if (!good) fid = addFeat({{"type", "rib"}, {"sketch", sk->first}, {"thickness", mm(op.depth)}, {"flip", true}});
                    break;
                }
                case OK::Shell: {
                    auto st = state();
                    if (!st) return failAt(i, idx + " state");
                    Json faces = Json::array();
                    for (const auto& at : op.points) {
                        std::string best;
                        for (const auto& fe : st->names.faces)
                            if (kernel::geometry(self().k_).distanceToFace(st->bodies[size_t(fe.body)].shape, fe.face, at) <= REC_PLANE_TOL * 10 &&
                                (best.empty() || fe.full < best))
                                best = fe.full;
                        if (best.empty()) return failAt(i, idx + " shell face");
                        if (std::find(faces.begin(), faces.end(), Json(best)) == faces.end()) faces.push_back(best);
                    }
                    Json def = {{"type", "shell"}, {"faces", faces}, {"thickness", mm(op.depth)}};
                    if (op.reverse) def["outward"] = true;
                    fid = addFeat(def);
                    break;
                }
                case OK::Fillet:
                case OK::Chamfer: {
                    if (auto cur = state(); cur && cur->bodies.size() == 1) volumeBefore = kernel::mass(self().k_).volume(cur->bodies[0].shape);
                    auto names = edgeNames(op.edges);
                    if (!names) {
                        auto cur = state();
                        if (cur) {
                            std::vector<std::string> gone;
                            for (const auto& e : cur->names.edges) {
                                if (e.kernelEdges.empty()) continue;
                                const auto& shape = cur->bodies[size_t(e.body)].shape;
                                const Point3 mid = kernel::measure(self().k_).edgeMidpoint(shape, e.kernelEdges[e.kernelEdges.size() / 2]);
                                if (kernel::measure(self().k_).distanceToShape(P.after[i], mid) > rec::REC_MATCH_DIST * 10 && kernel::measure(self().k_).distanceToShape(P.after[i], mid) < op.size2) gone.push_back(e.full);
                            }
                            if (!gone.empty()) names = gone;
                        }
                    }
                    if (!names && chainDone) {
                        if (std::getenv("CONSTRUE_REC_TRACE")) std::fprintf(stderr, "  op %zu done by the chain\n", i);
                        continue;
                    }
                    if (!names) return failAt(i, idx + " edges");
                    if (std::getenv("CONSTRUE_REC_TRACE")) std::fprintf(stderr, "fillet feature: %zu edges, keys %zu, size %g\n", names->size(), op.edges.size(), op.size2), std::fflush(stderr);
                    if (op.kind == OK::Chamfer && op.size3 > 0 && !op.points.empty()) {
                        const double deg = std::atan2(op.size3, op.size2) * 180 / PI;
                        const bool wholeDeg = std::abs(deg - std::round(deg)) <= 1e-6;
                        std::vector<std::pair<std::string, Point3>> refOf;
                        std::map<std::string, int> swapOf;
                        {
                            auto cur = state();
                            if (!cur) return failAt(i, idx + " edges");
                            for (const auto& n : *names) {
                                const naming::EdgeEntry* e = nullptr;
                                for (const auto& x : cur->names.edges)
                                    if (x.full == n) e = &x;
                                if (!e || e->kernelEdges.empty()) return failAt(i, idx + " edges");
                                const Point3 mid = kernel::measure(self().k_).edgeMidpoint(cur->bodies[size_t(e->body)].shape, e->kernelEdges[e->kernelEdges.size() / 2]);
                                Point3 ref = op.points[0];
                                for (const auto& q : op.points)
                                    if ((q - mid).norm() < (ref - mid).norm()) ref = q;
                                refOf.push_back({n, ref});
                                swapOf[n] = 0;
                            }
                        }
                        auto flipNow = [&](const std::string& n, const Point3& ref) -> int {
                            auto cur = state();
                            if (!cur) return -1;
                            for (const auto& e : cur->names.edges) {
                                if (e.full != n) continue;
                                const auto& shape = cur->bodies[size_t(e.body)].shape;
                                const auto ct = kernel::canonicalTopology(self().k_, shape);
                                if (size_t(e.logical) >= ct.logicalEdges.size()) return -1;
                                const auto [f1, f2] = ct.logicalEdges[size_t(e.logical)].faces;
                                return (kernel::geometry(self().k_).distanceToFace(shape, f2, ref) < kernel::geometry(self().k_).distanceToFace(shape, f1, ref) ? 1 : 0) ^ swapOf[n];
                            }
                            return -1;
                        };
                        int added = 0, pushed = 0;
                        auto build = [&]() -> bool {
                            std::vector<std::pair<std::string, Point3>> rest = refOf;
                            while (!rest.empty()) {
                                std::vector<int> fl;
                                for (const auto& [n, ref] : rest) fl.push_back(flipNow(n, ref));
                                if (std::count(fl.begin(), fl.end(), -1)) return false;
                                Json edges = Json::array();
                                std::vector<std::pair<std::string, Point3>> next;
                                for (size_t q = 0; q < rest.size(); ++q)
                                    if (fl[q] == fl[0]) edges.push_back(rest[q].first);
                                    else next.push_back(rest[q]);
                                Json def = {{"type", "chamfer"}, {"edges", edges}, {"distance", mm(op.size2)}};
                                if (wholeDeg) def["mode"] = "distanceAngle", def["angle"] = num(std::round(deg)) + expr::unitSuffix(expr::ANGLE);
                                else def["mode"] = "twoDistances", def["distance2"] = mm(op.size3);
                                if (fl[0]) def["flip"] = true;
                                if (fid) report.features.push_back({*fid, "chamfer"}), ++pushed;
                                fid = addFeat(def);
                                if (!fid) return false;
                                ++added;
                                rest = std::move(next);
                            }
                            return true;
                        };
                        bool built = build();
                        for (int round = 0; round < 2 && built; ++round) {
                            auto after = state();
                            if (!after || after->bodies.size() != 1) break;
                            bool wrong = false;
                            for (const auto& [n, ref] : refOf) {
                                const double off = kernel::measure(self().k_).distanceToShape(after->bodies[0].shape, ref);
                                if (std::getenv("CONSTRUE_REC_TRACE"))
                                    std::fprintf(stderr, "chamfer edge %s swap %d ref (%.4g %.4g %.4g) off %.4g\n", n.c_str(), swapOf[n], ref.x(), ref.y(), ref.z(), off);
                                if (off > rec::REC_MATCH_DIST * 10) swapOf[n] ^= 1, wrong = true;
                            }
                            if (!wrong || round == 1) break;
                            for (; added > 0; --added)
                                if (!T.undo()) return failAt(i, idx + " feature");
                            for (; pushed > 0; --pushed) report.features.pop_back();
                            fid.reset();
                            built = build();
                        }
                        if (!built) fid.reset();
                        break;
                    }
                    if (op.kind == OK::Fillet && op.size3 > 0 && !op.points.empty()) {
                        auto cur = state();
                        if (!cur || names->size() != 1) return failAt(i, idx + " variable edge");
                        const naming::EdgeEntry* e = nullptr;
                        for (const auto& x : cur->names.edges)
                            if (x.full == names->front()) e = &x;
                        if (!e) return failAt(i, idx + " variable edge");
                        const auto& shape = cur->bodies[size_t(e->body)].shape;
                        const auto ct = kernel::canonicalTopology(self().k_, shape);
                        if (size_t(e->logical) >= ct.logicalEdges.size() || ct.logicalEdges[size_t(e->logical)].ends.size() != 2)
                            return failAt(i, idx + " variable edge");
                        const auto& ends = ct.logicalEdges[size_t(e->logical)].ends;
                        const Point3 v0 = kernel::measure(self().k_).vertexPoint(shape, ends[0]), v1 = kernel::measure(self().k_).vertexPoint(shape, ends[1]);
                        const bool startAt0 = (op.points[0] - v0).norm() <= (op.points[0] - v1).norm();
                        const double r0 = startAt0 ? op.size2 : op.size3, r1 = startAt0 ? op.size3 : op.size2;
                        Json def = {{"type", "fillet"}, {"edges", Json::array({e->full})}, {"radius", mm(r0)},
                                    {"variable", Json::array({{{"edge", e->full}, {"points", Json::array({{{"at", 0}, {"radius", mm(r0)}}, {{"at", 1}, {"radius", mm(r1)}}})}}})}};
                        if (op.reverse) def["transition"] = "linear";
                        fid = addFeat(def);
                        break;
                    }
                    struct Picked {
                        std::string name;
                        std::vector<int> ends;
                    };
                    std::vector<Picked> picked;
                    {
                        auto cur = state();
                        if (!cur) return failAt(i, idx + " edges");
                        std::map<int, kernel::CanonicalTopology> topo;
                        for (const auto& n : *names) {
                            const naming::EdgeEntry* e = nullptr;
                            for (const auto& x : cur->names.edges)
                                if (x.full == n) e = &x;
                            if (!e || e->kernelEdges.empty()) {
                                picked.push_back({n, {}});
                                continue;
                            }
                            const auto& shape = cur->bodies[size_t(e->body)].shape;
                            const auto probe = probeOf.find(n);
                            const Point3 mid = probe != probeOf.end() ? probe->second : kernel::measure(self().k_).edgeMidpoint(shape, e->kernelEdges[e->kernelEdges.size() / 2]);
                            if (!P.after.empty() && i < P.after.size() && !P.after[i].null() && kernel::measure(self().k_).distanceToShape(P.after[i], mid) <= rec::REC_MATCH_DIST * 10) {
                                if (std::getenv("CONSTRUE_REC_TRACE")) std::fprintf(stderr, "  edge %s stays after the operation: dropped\n", n.c_str());
                                continue;
                            }
                            auto t = topo.find(e->body);
                            if (t == topo.end()) t = topo.emplace(e->body, kernel::canonicalTopology(self().k_, shape)).first;
                            std::vector<int> ends;
                            if (size_t(e->logical) < t->second.logicalEdges.size())
                                for (int v : t->second.logicalEdges[size_t(e->logical)].ends) ends.push_back(e->body * 1000000 + v);
                            picked.push_back({n, ends});
                        }
                    }
                    if (picked.empty() && chainDone) {
                        if (std::getenv("CONSTRUE_REC_TRACE")) std::fprintf(stderr, "  op %zu done by the chain\n", i);
                        continue;
                    }
                    if (picked.empty()) return failAt(i, idx + " edges");
                    auto featureOf = [&](const std::vector<size_t>& which) {
                        Json edges = Json::array();
                        for (size_t q : which) edges.push_back(picked[q].name);
                        Json def = {{"type", op.kind == OK::Fillet ? "fillet" : "chamfer"}, {"edges", edges}};
                        def[op.kind == OK::Fillet ? "radius" : "distance"] = mm(op.size2);
                        return def;
                    };
                    std::vector<size_t> all(picked.size());
                    for (size_t q = 0; q < all.size(); ++q) all[q] = q;
                    fid = addFeat(featureOf(all));
                    if (!fid && picked.size() > 1) {
                        if (!T.undo()) return failAt(i, idx + " feature");
                        std::vector<int> comp(picked.size(), -1);
                        int groups = 0;
                        for (size_t q = 0; q < picked.size(); ++q) {
                            if (comp[q] >= 0) continue;
                            comp[q] = groups;
                            for (bool grown = true; grown;) {
                                grown = false;
                                for (size_t r = 0; r < picked.size(); ++r) {
                                    if (comp[r] >= 0) continue;
                                    for (size_t s = 0; s < picked.size() && comp[r] < 0; ++s)
                                        if (comp[s] == groups)
                                            for (int v : picked[r].ends)
                                                if (std::find(picked[s].ends.begin(), picked[s].ends.end(), v) != picked[s].ends.end()) comp[r] = groups, grown = true;
                                }
                            }
                            ++groups;
                        }
                        std::vector<std::vector<size_t>> parts;
                        for (int g = 0; g < groups; ++g) {
                            std::vector<size_t> grp;
                            for (size_t q = 0; q < picked.size(); ++q)
                                if (comp[q] == g) grp.push_back(q);
                            parts.push_back(grp);
                        }
                        bool ok = true;
                        for (size_t pi = 0; pi < parts.size() && ok; ++pi) {
                            if (fid) report.features.push_back({*fid, op.kind == OK::Fillet ? "fillet" : "chamfer"});
                            fid = addFeat(featureOf(parts[pi]));
                            if (fid) continue;
                            if (parts[pi].size() == 1 || !T.undo()) {
                                ok = false;
                                break;
                            }
                            if (std::getenv("CONSTRUE_REC_TRACE")) std::fprintf(stderr, "  group of %zu edges fails: edge by edge\n", parts[pi].size());
                            for (size_t q : parts[pi]) {
                                if (fid) report.features.push_back({*fid, op.kind == OK::Fillet ? "fillet" : "chamfer"});
                                fid = addFeat(featureOf({q}));
                                if (!fid) {
                                    ok = false;
                                    break;
                                }
                            }
                        }
                        if (!ok) fid.reset();
                        if (std::getenv("CONSTRUE_REC_TRACE")) std::fprintf(stderr, "  by %d groups: %s\n", groups, ok ? "built" : "failed");
                    }
                    break;
                }
            }
            if (!fid) return failAt(i, idx + " feature");
            featOf[i] = *fid;
            if (!baseShape && i + 1 == P.baseOps && !P.core.null())
                if (auto cur = state(); cur && cur->bodies.size() == 1) report.baseMatchesCore = rec::bodiesMatch(self().k_, cur->bodies[0].shape, P.core, 0);
            if (std::getenv("CONSTRUE_REC_TRACE"))
                if (auto ts = state(); ts && !ts->bodies.empty()) std::fprintf(stderr, "built op %zu: V %.6f\n", i, kernel::mass(self().k_).volume(ts->bodies[0].shape));
            report.features.push_back({*fid, doc::featureTypeName(T.doc().active().find(*fid)->type())});
            if ((op.kind == OK::Fillet || op.kind == OK::Chamfer) && std::isfinite(volumeBefore)) {
                auto change = [&](size_t j) {
                    return j < P.dv.size() && std::isfinite(P.dv[j]) ? std::optional<double>(P.dv[j]) : std::nullopt;
                };
                std::vector<size_t> run;
                for (size_t j = i + 1; j < P.ops.size() && !skip.count(j) && (P.ops[j].kind == OK::Fillet || P.ops[j].kind == OK::Chamfer); ++j)
                    run.push_back(j);
                const auto own = change(i);
                if (own && !run.empty())
                    if (auto cur = state(); cur && cur->bodies.size() == 1) {
                        const double built = kernel::mass(self().k_).volume(cur->bodies[0].shape) - volumeBefore;
                        auto close = [&](double expect) { return std::abs(built - expect) <= rec::REC_FINISH_CHAIN_REL * std::abs(expect); };
                        double sum = *own;
                        size_t upto = SIZE_MAX;
                        for (size_t q = 0; q < run.size(); ++q) {
                            const auto c = change(run[q]);
                            if (!c) break;
                            sum += *c;
                            if (close(sum)) upto = q;
                        }
                        if (upto != SIZE_MAX && !close(*own)) {
                            if (std::getenv("CONSTRUE_REC_TRACE")) std::fprintf(stderr, "  op %zu also does ops up to %zu\n", i, run[upto]);
                            for (size_t q = 0; q <= upto; ++q) skip.insert(run[q]);
                            chainDone = true;
                        }
                    }
            }
            volumeBefore = std::numeric_limits<double>::quiet_NaN();
        }
    }
    auto st = state();
    if (!st) return fail("regeneration");
    auto pr = T.regenResult();
    for (const auto& f : T.doc().active().features()) {
        auto it = pr->featureStatus.find(f->id());
        if (it != pr->featureStatus.end() && it->second.status == regen::FeatureStatus::Error) return fail("feature " + f->id() + " error");
    }
    auto describe = [&]() {
        report.faces = 0;
        for (const auto& b : st->bodies) report.faces += kernel::canonicalTopology(self().k_, b.shape).counts.faces;
        report.baseFaces = baseShape ? kernel::canonicalTopology(self().k_, *baseShape).counts.faces : 0;
        report.noteFaces.assign(report.notes.size(), {});
        if (!baseShape) return;
        for (size_t i = 0; i < report.notes.size() && i < report.notePoints.size(); ++i)
            for (const auto& fe : st->names.faces) {
                const auto& shape = st->bodies[size_t(fe.body)].shape;
                const bool on = std::any_of(report.notePoints[i].begin(), report.notePoints[i].end(),
                                            [&](const Point3& p) { return kernel::geometry(self().k_).distanceToFace(shape, fe.face, p) <= REC_NOTE_FACE_TOL; });
                if (on && std::find(report.noteFaces[i].begin(), report.noteFaces[i].end(), fe.full) == report.noteFaces[i].end())
                    report.noteFaces[i].push_back(fe.full);
            }
    };
    if (!verify) {
        describe();
        return T.doc();
    }
    std::vector<kernel::Shape> shapes;
    for (const auto& b : st->bodies) shapes.push_back(b.shape);
    if (shapes.empty() || !rec::bodiesMatch(self().k_, source, shapes.size() == 1 ? shapes[0] : kernel::booleans(self().k_).combine(shapes).shape, roundTol))
        return fail("shape mismatch");
    report.rounded = roundTol > 0;
    describe();
    return T.doc();
}

std::optional<doc::Document> ReconstructApi::reconstructSolid(const doc::Document& from, const std::string& bodyElement, int position,
                                                       const std::string& name, const kernel::Shape& solid, double roundTol,
                                                       ReconstructReport& rep, const Cancel* cancel, bool importOnly, double bodySeconds) const {
    Cancel bodyCancel;
    bodyCancel.parent = cancel;
    if (bodySeconds > 0)
        bodyCancel.deadline = std::chrono::steady_clock::now() +
                              std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(bodySeconds * rec::REC_TIME_SCALE));
    const rec::Plan plan = [&] {
        rec::Plan p = importOnly ? rec::Plan{} : rec::recognize(self().k_, solid, &bodyCancel);
        if (p.after.size() == p.ops.size())
            for (size_t i = 0; i < p.after.size(); ++i)
                p.dv.push_back(i >= 1 && !p.after[i].null() && !p.after[i - 1].null()
                                   ? kernel::mass(self().k_).volume(p.after[i]) - kernel::mass(self().k_).volume(p.after[i - 1])
                                   : std::numeric_limits<double>::quiet_NaN());
        return p;
    }();
    if (importOnly) rep.notes.push_back({"limit", "product time spent: the body stays imported"});
    if (cancelled(cancel)) return std::nullopt;
    if (!importOnly && cancelled(&bodyCancel)) rep.notes.push_back({"limit", "body time spent: the best plan found so far"});
    rep.notePoints.assign(rep.notes.size(), {});
    for (const auto& n : plan.notes) rep.notes.push_back({n.kind, n.detail}), rep.notePoints.push_back(n.at);
    size_t attemptsWork = 0;
    auto attemptBuild = [&](const rec::Plan& pl, const std::optional<kernel::Shape>& base, size_t first, const std::set<size_t>& skip,
                            const kernel::Shape& expected, double tol, size_t& failed) {
        attemptsWork += pl.ops.size() - std::min(first, pl.ops.size()) + 1;
        return buildReconstruction(from, bodyElement, position, name, pl, base, first, skip, true, expected, tol, rep, failed, cancel);
    };
    auto attemptsSpent = [&] { return attemptsWork >= REC_ATTEMPTS_MAX_WORK; };
    auto exactBuild = [&](const rec::Plan& pl, const std::optional<kernel::Shape>& base, size_t first, const std::set<size_t>& skip,
                          const kernel::Shape& expected, size_t& failed) -> std::optional<doc::Document> {
        t_noiseRemoved = false;
        auto nd = attemptBuild(pl, base, first, skip, expected, 0, failed);
        if (nd || cancelled(cancel) || failed != SIZE_MAX || !t_noiseRemoved) return nd;
        if (std::getenv("CONSTRUE_REC_TRACE")) std::fprintf(stderr, "exact attempt mismatched: again without noise removal\n");
        return attemptBuild(pl, base, first, skip, expected, -1, failed);
    };
    auto attempt = [&](const std::optional<kernel::Shape>& base, size_t first, const std::set<size_t>& skip,
                       size_t& failed) -> std::optional<doc::Document> {
        if (roundTol > 0) {
            auto nd = attemptBuild(plan, base, first, skip, solid, roundTol, failed);
            if (nd || cancelled(cancel)) return nd;
            if (!rep.roundChanged) {
                if (std::getenv("CONSTRUE_REC_TRACE")) std::fprintf(stderr, "exact attempt skipped: nothing rounded\n");
                return nd;
            }
        }
        return exactBuild(plan, base, first, skip, solid, failed);
    };
    auto blockStart = [&](size_t i) {
        while (i > 0 && plan.resume[i - 1] == plan.resume[i]) --i;
        return i;
    };
    auto keepBlock = [&](const kernel::Shape& body, size_t b) -> std::optional<kernel::Shape> {
        const kernel::Shape& withBlock = plan.after[b];
        const kernel::Shape& removed = b > 0 ? plan.after[b - 1] : plan.core;
        const bool cuts = kernel::mass(self().k_).volume(removed) > kernel::mass(self().k_).volume(withBlock);
        auto delta = cuts ? kernel::booleans(self().k_).boolean(kernel::BoolKind::Subtract, removed, withBlock) : kernel::booleans(self().k_).boolean(kernel::BoolKind::Subtract, withBlock, removed);
        if (!delta || delta->shape.null() || kernel::topology(self().k_).counts(delta->shape).solids < 1) return std::nullopt;
        auto r = kernel::booleans(self().k_).boolean(cuts ? kernel::BoolKind::Subtract : kernel::BoolKind::Union, body, delta->shape);
        if (!r || r->shape.null() || kernel::topology(self().k_).counts(r->shape).solids != 1 || !(kernel::mass(self().k_).volume(r->shape) > 0)) return std::nullopt;
        return r->shape;
    };
    auto unbuiltBlock = [&](const kernel::Shape& body, size_t b) -> std::optional<kernel::Shape> {
        const kernel::Shape& withBlock = plan.after[b];
        const kernel::Shape& removed = b > 0 ? plan.after[b - 1] : plan.core;
        const bool cuts = kernel::mass(self().k_).volume(removed) > kernel::mass(self().k_).volume(withBlock);
        auto delta = cuts ? kernel::booleans(self().k_).boolean(kernel::BoolKind::Subtract, removed, withBlock) : kernel::booleans(self().k_).boolean(kernel::BoolKind::Subtract, withBlock, removed);
        if (!delta || delta->shape.null() || kernel::topology(self().k_).counts(delta->shape).solids < 1) return std::nullopt;
        auto r = kernel::booleans(self().k_).boolean(cuts ? kernel::BoolKind::Union : kernel::BoolKind::Subtract, body, delta->shape);
        if (!r || r->shape.null() || kernel::topology(self().k_).counts(r->shape).solids != 1 || !(kernel::mass(self().k_).volume(r->shape) > 0)) return std::nullopt;
        return r->shape;
    };
    if (std::getenv("CONSTRUE_REC_TRACE")) std::fprintf(stderr, "attempts\n"), std::fflush(stderr);
    std::optional<doc::Document> nd;
    std::optional<kernel::Shape> base;
    size_t first = 0;
    bool coreTried = false;
    std::set<size_t> skip;
    struct Saved {
        std::optional<kernel::Shape> base;
        size_t first = 0;
        bool coreTried = false;
        size_t failed = SIZE_MAX;
    };
    std::optional<Saved> beforeSkip;
    bool keeping = true;
    int widen = 0;
    bool reorderTried = false;
    if (plan.baseKind == "none") base = plan.core, first = plan.baseOps, coreTried = true;
    const auto attemptsStart = std::chrono::steady_clock::now();
    size_t firstFailed = SIZE_MAX;
    bool unbuiltTried = false;
    auto tryUnbuilt = [&]() -> std::optional<doc::Document> {
        if (unbuiltTried || firstFailed == SIZE_MAX) return std::nullopt;
        unbuiltTried = true;
        std::set<size_t> left;
        kernel::Shape expected = solid;
        size_t failed = firstFailed;
        for (size_t round = 0; round < plan.after.size(); ++round) {
            if (cancelled(cancel)) return std::nullopt;
            if (attemptsSpent()) break;
            if (failed == SIZE_MAX || failed < plan.baseOps || failed >= plan.after.size()) break;
            const auto kind = plan.ops[failed].kind;
            if (kind != rec::Op::Kind::Fillet && kind != rec::Op::Kind::Chamfer) break;
            const size_t b = blockStart(failed);
            if (left.count(b)) break;
            for (size_t j = b; j < plan.resume[failed]; ++j) left.insert(j);
            const size_t from0 = *left.begin();
            bool suffix = true;
            for (size_t j = from0; j < plan.ops.size(); ++j) suffix = suffix && left.count(j);
            if (suffix) {
                expected = from0 > 0 ? plan.after[from0 - 1] : plan.core;
            } else {
                auto e = unbuiltBlock(expected, b);
                if (!e) break;
                expected = *e;
            }
            failed = SIZE_MAX;
            std::optional<doc::Document> d;
            bool exact = true;
            if (roundTol > 0) {
                d = attemptBuild(plan, std::nullopt, 0, left, expected, roundTol, failed);
                exact = rep.roundChanged;
            }
            if (!d && !cancelled(cancel) && exact) {
                size_t f2 = SIZE_MAX;
                d = exactBuild(plan, std::nullopt, 0, left, expected, f2);
                if (failed == SIZE_MAX) failed = f2;
            }
            if (std::getenv("CONSTRUE_REC_TRACE")) std::fprintf(stderr, "unbuilt %zu blocks: %s\n", left.size(), d ? "built" : "failed"), std::fflush(stderr);
            if (d) {
                for (size_t j : left)
                    if (j == blockStart(j))
                        rep.notes.push_back({"unbuilt", "op " + std::to_string(j) + " " + (plan.ops[j].kind == rec::Op::Kind::Fillet ? "fillet " : "chamfer ") +
                                                            num(plan.ops[j].size2) + " mm on " + std::to_string(plan.ops[j].edges.size()) + " edges not built"});
                rep.notePoints.resize(rep.notes.size());
                return d;
            }
        }
        return std::nullopt;
    };
    for (size_t guard = 0; guard < 2 * plan.ops.size() + 5 && !nd && !plan.ops.empty(); ++guard) {
        if (cancelled(cancel)) return std::nullopt;
        if (attemptsSpent()) {
            rep.notes.push_back({"limit", "attempts work spent"});
            break;
        }
        size_t failed = SIZE_MAX;
        nd = attempt(base, first, skip, failed);
        if (nd) {
            rep.level = base ? "partial" : "full";
            break;
        }
        if (std::getenv("CONSTRUE_REC_TRACE")) std::fprintf(stderr, "attempt failed at %zu\n", failed), std::fflush(stderr);
        const bool finishing = failed != SIZE_MAX && failed >= plan.baseOps && failed < plan.after.size();
        if (!base && first == 0 && finishing && firstFailed == SIZE_MAX) firstFailed = failed;
        const bool finishingFailed = finishing && (plan.ops[failed].kind == rec::Op::Kind::Fillet || plan.ops[failed].kind == rec::Op::Kind::Chamfer);
        const bool joinable = !finishingFailed && failed == SIZE_MAX && !rec::finishingJoinedRun(plan).empty();
        if (!reorderTried && !base && first == 0 && (finishingFailed || joinable)) {
            reorderTried = true;
            std::vector<rec::Plan> variants;
            if (finishingFailed) {
                variants = finishingReordered(plan, failed);
                for (auto& moved : finishingMovedEarlier(plan, failed)) variants.push_back(std::move(moved));
            }
            for (auto& moved : rec::finishingJoinedRun(plan)) variants.push_back(std::move(moved));
            for (auto& moved : variants) {
                if (cancelled(cancel)) return std::nullopt;
                if (attemptsSpent()) break;
                size_t f2 = SIZE_MAX;
                bool exact = true;
                if (roundTol > 0) {
                    nd = attemptBuild(moved, std::nullopt, 0, {}, solid, roundTol, f2);
                    exact = rep.roundChanged;
                }
                if (!nd && !cancelled(cancel) && exact) nd = exactBuild(moved, std::nullopt, 0, {}, solid, f2);
                if (nd) break;
            }
            if (nd) {
                rep.level = "full";
                break;
            }
        }
        if (finishing && keeping && !skip.count(failed)) {
            const size_t b = blockStart(failed);
            if (auto kept = keepBlock(base ? *base : plan.core, b)) {
                if (!beforeSkip) beforeSkip = Saved{base, first, coreTried, failed};
                if (!base) first = plan.baseOps, coreTried = true;
                base = *kept;
                for (size_t j = b; j < plan.resume[failed]; ++j) skip.insert(j);
                continue;
            }
        }
        if (beforeSkip) {
            bool widened = false;
            while (!widened && widen < 2) {
                ++widen;
                const size_t f = beforeSkip->failed;
                size_t from = blockStart(f), to = plan.resume[f];
                if (widen == 1) {
                    const auto kind = plan.ops[f].kind;
                    while (from > plan.baseOps && plan.ops[from - 1].kind == kind) from = blockStart(from - 1);
                    while (to < plan.after.size() && plan.ops[to].kind == kind) to = plan.resume[to];
                } else {
                    to = plan.after.size();
                }
                std::set<size_t> wide;
                for (size_t j = from; j < to; ++j) wide.insert(j);
                if (wide == skip) continue;
                kernel::Shape body = beforeSkip->base ? *beforeSkip->base : plan.core;
                bool ok = true;
                for (size_t j = from; j < to && ok; j = plan.resume[j])
                    if (auto kept = keepBlock(body, j)) body = *kept;
                    else ok = false;
                if (!ok) continue;
                first = beforeSkip->base ? beforeSkip->first : plan.baseOps;
                coreTried = beforeSkip->base ? beforeSkip->coreTried : true;
                base = body;
                skip = std::move(wide);
                widened = true;
            }
            if (widened) continue;
            keeping = false;
            skip.clear();
            base = beforeSkip->base, first = beforeSkip->first, coreTried = beforeSkip->coreTried, failed = beforeSkip->failed;
            beforeSkip.reset();
        }
        if (failed != SIZE_MAX && failed >= plan.baseOps && failed < plan.after.size()) {
            if ((nd = tryUnbuilt())) {
                rep.level = "partial";
                break;
            }
            if (cancelled(cancel)) return std::nullopt;
            base = plan.after[failed];
            first = plan.resume[failed];
            continue;
        }
        if (failed == SIZE_MAX && coreTried && first >= plan.baseOps && first < plan.after.size()) {
            base = plan.after[first];
            first = plan.resume[first];
            continue;
        }
        if (coreTried) break;
        base = plan.core, first = plan.baseOps, coreTried = true;
        if (failed == SIZE_MAX && rep.baseMatchesCore && first < plan.after.size()) {
            if (std::getenv("CONSTRUE_REC_TRACE")) std::fprintf(stderr, "attempt from the core skipped: the rebuilt base is the core\n");
            base = plan.after[first];
            first = plan.resume[first];
        }
    }
    if (!nd && !cancelled(cancel) && (nd = tryUnbuilt())) rep.level = "partial";
    if (std::getenv("CONSTRUE_REC_TRACE"))
        std::fprintf(stderr, "attempts work %zu of %zu operations, %.2f s\n", attemptsWork, plan.ops.size(),
                     std::chrono::duration<double>(std::chrono::steady_clock::now() - attemptsStart).count()),
            std::fflush(stderr);
    if (!nd) {
        if (cancelled(cancel)) return std::nullopt;
        size_t failed = SIZE_MAX;
        nd = buildReconstruction(from, bodyElement, position, name, plan, solid, plan.ops.size(), {}, false, solid, 0, rep, failed, cancel);
        rep.level = "importOnly";
    }
    return nd;
}

Result<ReconstructReport> ReconstructApi::reconstructBody(const std::string& bodyElement, const ReconstructOptions& options) {
    auto p = prepareReconstruct(bodyElement, options);
    if (!p) return p.error();
    return applyReconstruct(std::move(*p));
}

Result<ReconstructPrepared> ReconstructApi::prepareReconstruct(const std::string& bodyElement, const ReconstructOptions& options,
                                                        const Cancel* cancel) const {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (self().ctx()) return Error("API_SKETCH_OPEN").with("id", *self().ctx());
    const int bi = self().doc().elementIndex(bodyElement);
    if (bi < 0) return notFound(bodyElement);
    const doc::Element& el = self().doc().elements()[size_t(bi)];
    if (!el.isBody()) return notBody(bodyElement);
    const auto* pd = el.features()[0]->pattern();
    auto shape = kernel::exchange(self().k_).shapeFromBrep(pd ? pd->def().value("brep", std::string()) : std::string());
    if (!shape) return shape.error();
    std::optional<ReconstructReport::Heal> heal;
    if (options.healTolerance > 0)
        if (auto h = kernel::healing(self().k_).healShape(*shape, options.healTolerance, cancel); h && h->toleranceBefore > kernel::KERNEL_MAX_ENTITY_TOL) {
            heal = ReconstructReport::Heal{h->healed, h->toleranceBefore, h->healed ? h->toleranceAfter : h->toleranceBefore};
            if (h->healed) shape = h->shape;
        }
    if (kernel::topology(self().k_).counts(*shape).solids == 0) return notBody(bodyElement);
    std::vector<kernel::Shape> solids;
    const auto comps = kernel::booleans(self().k_).components(*shape);
    if (comps.size() > 1)
        for (auto& [sol, faces] : comps)
            if (kernel::topology(self().k_).counts(sol).solids > 0) solids.push_back(sol);
    if (solids.empty()) solids.push_back(*shape);
    const auto groups = solids.size() > 1 ? rec::groupCongruent(self().k_, solids) : std::vector<rec::CongruenceEntry>(1);
    std::vector<size_t> reps;
    std::map<size_t, size_t> partOf;
    for (size_t i = 0; i < solids.size(); ++i)
        if (groups[i].group == int(i)) partOf[i] = reps.size(), reps.push_back(i);
    const std::string bodyName = el.name();
    doc::Document cur = self().doc();
    auto freeName = [&](const doc::Document& d, const std::string& stem, bool replacing = true) {
        return doc::uniqueName(stem, [&](const std::string& n) {
            for (const auto& e : d.elements())
                if (e.name() == n && !(replacing && options.replace && e.id() == bodyElement)) return true;
            return false;
        });
    };
    ReconstructReport total;
    const auto productStart = std::chrono::steady_clock::now();
    for (size_t pi = 0; pi < reps.size(); ++pi) {
        const size_t i = reps[pi];
        reportProgress(cancel, int(pi), int(reps.size()));
        if (cancelled(cancel)) return Error("API_CANCELLED");
        const int bodyNo = int(i) + 1;
        const std::string stem = options.replace ? (solids.size() == 1 ? bodyName : bodyName + doc::nameBaseWithNumber("reconstruct.body", bodyNo))
                                                 : bodyName + (solids.size() == 1 ? recHistorySuffix() : doc::nameBaseWithNumber("reconstruct.historyBody", bodyNo));
        const std::string name = freeName(cur, stem);
        ReconstructReport rep;
        const bool late = pi > 0 && std::chrono::duration<double>(std::chrono::steady_clock::now() - productStart).count() > options.productSeconds;
        kernel::Shape solid = solids[i];
        std::string splineNote;
        if (options.healTolerance > 0 && !late)
            if (auto c = kernel::healing(self().k_).canonicalFaces(solid, options.healTolerance); c && c->replaced > 0) {
                solid = c->shape;
                char buf[96];
                std::snprintf(buf, sizeof buf, "%d faces replaced by analytic surfaces, gap <= %.3g mm", c->replaced, c->maxGap);
                splineNote = buf;
            }
        auto nd = reconstructSolid(cur, bodyElement, bi + 1 + int(pi), name, solid, std::max(0.0, options.roundTolerance), rep, cancel, late, options.bodySeconds);
        if (!nd && cancelled(cancel)) return Error("API_CANCELLED");
        if (!nd) return Error("API_STATE_UNAVAILABLE").with("detail", std::string("reconstruction failed"));
        if (!splineNote.empty()) rep.notes.push_back({"spline", splineNote});
        cur = std::move(*nd);
        rep.instances = 0;
        for (const auto& g : groups) rep.instances += g.group == int(i) ? 1 : 0;
        total.parts.push_back(rep);
    }
    total.instances = int(solids.size());
    const auto& p0 = total.parts.front();
    total.element = p0.element;
    bool allFull = true, allImport = true;
    for (size_t i = 0; i < total.parts.size(); ++i) {
        const auto& p = total.parts[i];
        allFull = allFull && p.level == "full";
        allImport = allImport && p.level == "importOnly";
        total.features.insert(total.features.end(), p.features.begin(), p.features.end());
        total.base = total.base || p.base;
        const std::string prefix = total.parts.size() > 1 ? "solid " + std::to_string(reps[i] + 1) + ": " : "";
        for (size_t j = 0; j < p.notes.size(); ++j) {
            total.notes.push_back({p.notes[j].first, prefix + p.notes[j].second});
            total.noteFaces.push_back(j < p.noteFaces.size() ? p.noteFaces[j] : std::vector<std::string>{});
        }
        if (p.faces >= 0 && p.baseFaces >= 0 && total.faces != -2) {
            total.faces = std::max(0, total.faces) + p.faces * p.instances;
            total.baseFaces = std::max(0, total.baseFaces) + p.baseFaces * p.instances;
        } else {
            total.faces = total.baseFaces = -2;
        }
    }
    if (total.faces < 0) total.faces = total.baseFaces = -1;
    total.level = allFull ? "full" : allImport ? "importOnly" : "partial";
    const bool replacing = options.replace && allFull;
    if (options.replace && !allFull) {
        if (!options.keepPartial) {
            total.element = bodyElement;
            total.heal = heal;
            return ReconstructPrepared{self().doc(), std::move(total), self().revision(), true};
        }
        if (solids.size() == 1) {
            const int bi = cur.elementIndex(bodyElement), ei = cur.elementIndex(total.parts[0].element);
            if (bi >= 0 && ei >= 0) {
                cur.elements()[size_t(bi)].name().clear();
                cur.elements()[size_t(ei)].name().clear();
                cur.elements()[size_t(bi)].name() = freeName(cur, bodyName + doc::nameBase("reconstruct.sourceBody"), false);
                cur.elements()[size_t(ei)].name() = freeName(cur, bodyName, false);
            }
        } else {
            for (size_t pi = 0; pi < reps.size(); ++pi) {
                const int ei = cur.elementIndex(total.parts[pi].element);
                if (ei < 0) continue;
                cur.elements()[size_t(ei)].name().clear();
                cur.elements()[size_t(ei)].name() = freeName(cur, bodyName + doc::nameBaseWithNumber("reconstruct.historyBody", int(reps[pi]) + 1), false);
            }
        }
    }
    total.heal = heal;
    total.rounded = false;
    for (const auto& p : total.parts) total.rounded = total.rounded || p.rounded;
    cur.activeElement() = total.element;
    if (solids.size() > 1) {
        doc::Element a;
        a.id() = doc::allocate(cur, doc::IdKind::Element);
        a.kind() = "assembly";
        a.name() = freeName(cur, replacing ? bodyName : bodyName + recHistorySuffix(), replacing);
        a.rollback() = {doc::Rollback::Kind::End, {}};
        std::vector<int> numbered(reps.size(), 0);
        for (size_t i = 0; i < solids.size(); ++i) {
            const size_t part = partOf.at(size_t(groups[i].group));
            const auto& p = total.parts[part];
            const int pi = cur.elementIndex(p.element);
            if (pi < 0) continue;
            doc::Instance in;
            in.id() = doc::allocate(cur, doc::IdKind::Instance);
            in.refElement() = p.element;
            in.name() = cur.elements()[size_t(pi)].name() + " <" + std::to_string(++numbered[part]) + ">";
            if (groups[i].group != int(i)) {
                const auto& m = groups[i].motion;
                Eigen::Quaterniond q(regen::rotationOf(m));
                q.normalize();
                if (q.w() < 0) q.coeffs() = -q.coeffs();
                in.position() = {m.t.x(), m.t.y(), m.t.z()};
                in.rotation() = {q.w(), q.x(), q.y(), q.z()};
            }
            in.fixed() = true;
            a.instances().push_back(in);
        }
        total.assembly = a.id();
        cur.elements().insert(cur.elements().begin() + (bi + 1 + int(reps.size())), std::move(a));
        cur.activeElement() = total.assembly;
    }
    if (replacing) {
        const std::string result = total.assembly.empty() ? total.element : total.assembly;
        const double tol = rec::REC_MATCH_DIST + rec::REC_ROUND_SPREAD * std::max(0.0, options.roundTolerance) + std::max(0.0, options.healTolerance);
        if (auto s = remapBodyMateRefs(cur, bodyElement, result, tol, total.remapped, total.lostRefs, total.lostKinds, cancel); !s) return s.error();
        for (auto& e : cur.elements())
            for (auto& in : e.instances())
                if (in.refFile().empty() && in.refElement() == bodyElement) in.refElement() = result;
        for (auto& e : cur.elements())
            for (auto& sh : e.sheets())
                for (auto& v : sh.views())
                    if (v.refFile().empty() && v.refElement() == bodyElement) v.refElement() = result;
        const bool wasActive = self().doc().activeElement() == bodyElement;
        cur.elements().erase(cur.elements().begin() + bi);
        if (!wasActive && cur.elementIndex(self().doc().activeElement()) >= 0) cur.activeElement() = self().doc().activeElement();
        total.replaced = true;
    }
    reportProgress(cancel, int(solids.size()), int(solids.size()));
    if (cancelled(cancel)) return Error("API_CANCELLED");
    return ReconstructPrepared{std::move(cur), std::move(total), self().revision()};
}

Status ReconstructApi::remapBodyMateRefs(doc::Document& d, const std::string& bodyId, const std::string& result, double tol, int& remapped,
                                  std::vector<std::pair<std::string, std::string>>& lost, std::vector<std::string>& lostKinds,
                                  const Cancel* cancel) const {
    struct Hit {
        size_t element;
        std::string kind, id;
        std::string* ref;
        std::string path, leaf;
    };
    std::vector<Hit> hits;
    auto endsAtBody = [&](size_t ei, const std::string& path) {
        const doc::Element* e = &d.elements()[ei];
        for (size_t from = 0; e;) {
            const size_t slash = path.find('/', from);
            const std::string seg = path.substr(from, slash == std::string::npos ? std::string::npos : slash - from);
            const doc::Instance* in = nullptr;
            for (const auto& x : e->instances()) in = !in && x.id() == seg ? &x : in;
            if (!in || !in->refFile().empty()) return false;
            if (slash == std::string::npos) return in->refElement() == bodyId;
            const int next = d.elementIndex(in->refElement());
            e = next < 0 ? nullptr : &d.elements()[size_t(next)];
            from = slash + 1;
        }
        return false;
    };
    auto consider = [&](size_t ei, const std::string& kind, const std::string& id, std::string& ref) {
        const auto pn = naming::splitPath(ref);
        if (pn.path.empty() || pn.leaf.empty() || !endsAtBody(ei, pn.path)) return;
        hits.push_back({ei, kind, id, &ref, pn.path, pn.leaf});
    };
    for (size_t ei = 0; ei < d.elements().size(); ++ei) {
        auto& el = d.elements()[ei];
        for (auto& m : el.mates())
            for (auto& r : m.refs()) consider(ei, "mate", m.id(), r);
        for (auto& w : el.welds())
            for (const char* key : {"edges", "faces", "points"})
                if (w.contains(key) && w[key].is_array())
                    for (auto& r : w[key])
                        if (r.is_string()) consider(ei, "weld", w.value("id", std::string()), r.get_ref<std::string&>());
        for (auto& pt : el.patterns()) {
            if (pt.def().contains("directions") && pt.def()["directions"].is_array())
                for (auto& dir : pt.def()["directions"])
                    if (dir.contains("ref") && dir["ref"].is_string()) consider(ei, "pattern", pt.id(), dir["ref"].get_ref<std::string&>());
            if (pt.def().contains("axis") && pt.def()["axis"].is_string()) consider(ei, "pattern", pt.id(), pt.def()["axis"].get_ref<std::string&>());
            if (pt.mode() == "feature" && pt.def().contains("feature") && endsAtBody(ei, pt.def()["feature"].value("instance", std::string())))
                hits.push_back({ei, "pattern", pt.id(), nullptr, {}, {}});
        }
    }
    auto loseOnce = [&](const Hit& h) {
        const auto key = std::make_pair(d.elements()[h.element].id(), h.id);
        for (size_t q = 0; q < lost.size(); ++q)
            if (lost[q] == key && lostKinds[q] == h.kind) return;
        lost.push_back(key);
        lostKinds.push_back(h.kind);
    };
    std::map<std::string, regen::StatePtr> states;
    auto stateOf = [&](const std::string& id) -> Result<regen::StatePtr> {
        if (auto it = states.find(id); it != states.end()) return it->second;
        doc::Document x = d;
        const int i = x.elementIndex(id);
        if (i < 0) return regen::StatePtr();
        x.activeElement() = id;
        x.elements()[size_t(i)].rollback() = {doc::Rollback::Kind::End, {}};
        regen::Rebuild rg(self().k_);
        auto r = rg.regenerate(x, self().revision(), cancel, false, &self().links(), self().selfPath());
        if (!r) return Error("API_CANCELLED");
        return states[id] = r->final;
    };
    auto from = stateOf(bodyId);
    if (!from) return from.error();
    std::vector<RemapTarget> to;
    const int ri = d.elementIndex(result);
    const bool assembly = ri >= 0 && d.elements()[size_t(ri)].isAssembly();
    if (assembly) {
        for (const auto& in : d.elements()[size_t(ri)].instances()) {
            auto st = stateOf(in.refElement());
            if (!st) return st.error();
            to.push_back({in.id() + "/", *st, regen::motionOf(in.position(), in.rotation())});
        }
    } else {
        auto st = stateOf(result);
        if (!st) return st.error();
        to.push_back({"", *st, regen::Motion3{}});
    }
    const RemapIndex index = remapIndex(self().k_, to);
    for (const auto& h : hits) {
        if (!h.ref) {
            loseOnce(h);
            continue;
        }
        std::optional<std::string> name;
        if (regen::isConstructionName(h.leaf)) {
            if (!assembly) continue;
        } else if (*from) {
            name = remapName(self().k_, **from, h.leaf, index, tol);
        }
        if (name) {
            *h.ref = h.path + "/" + *name;
            ++remapped;
        } else {
            loseOnce(h);
        }
    }
    if (ri >= 0 && *from) {
        doc::Element::Replacement rec;
        rec.element = bodyId;
        const auto& names = (*from)->names;
        auto add = [&](const auto& list) {
            for (const auto& e : list) {
                if (cancelled(cancel)) return;
                if (auto n = remapName(self().k_, **from, e.full, index, tol)) rec.names[e.full] = *n;
            }
        };
        add(names.faces);
        add(names.edges);
        add(names.vertices);
        if (cancelled(cancel)) return Error("API_CANCELLED");
        d.elements()[size_t(ri)].replacements().push_back(std::move(rec));
    }
    return okStatus();
}

Result<ReconstructReport> ReconstructApi::applyReconstruct(ReconstructPrepared prepared) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (self().ctx()) return Error("API_SKETCH_OPEN").with("id", *self().ctx());
    if (prepared.revision != self().revision()) return Error("API_STALE");
    if (prepared.unchanged) return std::move(prepared.report);
    if (auto s = self().commit(std::move(prepared.document), "undo.reconstruct", prepared.report.element); !s) return s.error();
    return std::move(prepared.report);
}

HostView::HostView(Session& s) : s_(s), host_(s), k_(host_.kernel()) {}

const doc::Document& HostView::doc() const {
    auto d = host_.document();
    if (held_.empty() || held_.back() != d) held_.push_back(std::move(d));
    return *held_.back();
}

uint64_t HostView::revision() const {
    return host_.revision();
}

std::optional<std::string> HostView::ctx() const {
    return host_.editContext().sketch;
}

std::string HostView::selfPath() const {
    return host_.selfPath();
}

const regen::LinkMap& HostView::links() const {
    return host_.links();
}

Status HostView::checkNoDrag() const {
    return host_.checkNoDrag();
}

Status HostView::commit(doc::Document nd, const std::string& labelKey, const std::string& subject) {
    return host_.commit(std::move(nd), labelKey, {.subject = subject});
}

}
