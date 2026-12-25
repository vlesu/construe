// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/resolve_ref.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

#include "base_error/log.h"
#include "kernel/kernel_geometry.h"
#include "kernel/surface_axis.h"
#include "sketch/loop_polyline.h"
#include "kernel/kernel_fwd.h"
#include "regen/regen.h"

namespace construe::regen {

Error RefResolution::error(const std::string& name) const {
    Error e(fate == naming::RefFate::Lost ? "REGEN_REF_LOST" : "REGEN_REF_AMBIGUOUS");
    e.with("ids", std::vector<std::string>{name});
    if (fate == naming::RefFate::Lost && rr.error) {
        e.with("detail", rr.error->code);
        for (const char* k : {"position", "expected", "actual"})
            if (auto it = rr.error->params.find(k); it != rr.error->params.end()) e.params[k] = it->second;
    } else if (fate == naming::RefFate::Ambiguous && rr.entities.size() > 1) {
        e.with("detail", std::string("candidates")).with("n", double(rr.entities.size()));
    }
    return e;
}

void dropRefCause(Error& e) {
    for (const char* k : {"detail", "position", "expected", "actual", "n"}) e.params.erase(k);
}

bool partsOnOneSurface(const kernel::Kernel& k, const PartState& state, const std::vector<naming::EntityRef>& parts,
                       SplitPolicy policy) {
    using Kind = kernel::SurfaceInfo::Kind;
    if (parts.empty()) return false;
    auto surf = [&](const naming::EntityRef& e) {
        const auto& fe = state.names.faces.at(size_t(e.index));
        kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(state.bodies.at(size_t(fe.body)).shape, fe.face);
        si.dir = si.dir.normalized();
        return si;
    };
    const kernel::SurfaceInfo first = surf(parts.front());
    const bool planeOnly = policy == SplitPolicy::Coplanar;
    if (first.kind != Kind::Plane && (planeOnly || !kernel::hasRevolutionAxis(first))) return false;
    for (const auto& e : parts) {
        const kernel::SurfaceInfo si = surf(e);
        if (si.kind != first.kind || si.otherKind != first.otherKind || si.dir.cross(first.dir).norm() > NAMING_SPLIT_TOL) return false;
        const Vec3 d = si.point - first.point;
        if (first.kind == Kind::Plane) {
            if (si.dir.dot(first.dir) <= 0 || std::abs(d.dot(first.dir)) > NAMING_SPLIT_TOL) return false;
        } else {
            if ((d - first.dir * d.dot(first.dir)).norm() > NAMING_SPLIT_TOL) return false;
            if (first.kind == Kind::Cylinder && std::abs(si.radius - first.radius) > NAMING_SPLIT_TOL) return false;
            if (first.kind == Kind::Torus && (d.norm() > NAMING_SPLIT_TOL || std::abs(si.radius - first.radius) > NAMING_SPLIT_TOL ||
                                              std::abs(si.minorRadius - first.minorRadius) > NAMING_SPLIT_TOL))
                return false;
        }
    }
    return true;
}

namespace {

thread_local const Json* tlsHints = nullptr;
thread_local const doc::Feature* tlsFeature = nullptr;

std::string entityName(const PartState& state, const naming::EntityRef& e) {
    const auto i = size_t(e.index);
    switch (e.kind) {
        case naming::EntityKind::Face: return i < state.names.faces.size() ? state.names.faces[i].full : std::string();
        case naming::EntityKind::Edge: return i < state.names.edges.size() ? state.names.edges[i].full : std::string();
        default: return i < state.names.vertices.size() ? state.names.vertices[i].full : std::string();
    }
}

void logRemapped(const PartState& state, const std::string& name, const naming::ResolveResult& rr) {
    const doc::Feature* f = tlsFeature;
    if (!f || rr.status != naming::ResolveStatus::Remapped || rr.merged || rr.ordinal || rr.geometric) return;
    std::string now;
    for (const auto& e : rr.entities) now += (now.empty() ? "" : ", ") + entityName(state, e);
    log::write(log::Level::Debug, "naming: reference remapped: " + name + " (feature " + f->id() + " \"" + f->name() + "\") -> " + now);
}

const char* surfaceType(kernel::SurfaceInfo::Kind k) {
    using K = kernel::SurfaceInfo::Kind;
    switch (k) {
        case K::Plane: return "plane";
        case K::Cylinder: return "cylinder";
        case K::Cone: return "cone";
        case K::Sphere: return "sphere";
        case K::Torus: return "torus";
        case K::Other: return "other";
    }
    return "other";
}

double rounded(double x) {
    const double r = std::round(x / NAMING_HINT_ROUND) * NAMING_HINT_ROUND;
    return r == 0 ? 0.0 : r;
}

Json vec(const Vec3& v) { return Json::array({rounded(v.x()), rounded(v.y()), rounded(v.z())}); }

std::optional<Vec3> vecOf(const Json& j, const char* key) {
    if (!j.contains(key)) return std::nullopt;
    const Json& a = j[key];
    if (!a.is_array() || a.size() != 3) return std::nullopt;
    for (const auto& x : a)
        if (!x.is_number()) return std::nullopt;
    return Vec3(a[0].get<double>(), a[1].get<double>(), a[2].get<double>());
}

double sinBetween(const Vec3& a, const Vec3& b) { return a.normalized().cross(b.normalized()).norm(); }

double toLine(const Point3& p, const Point3& o, const Vec3& d) {
    const Vec3 v = p - o;
    return (v - d * v.dot(d)).norm();
}

bool sameCarrier(const RefHint& c, const RefHint& h) {
    const double T = NAMING_HINT_TOL;
    if (c.kind != h.kind || c.type != h.type) return false;
    if (h.kind == naming::EntityKind::Vertex) return (c.point - h.point).norm() <= T;
    const auto par = [&] { return c.dir && h.dir && sinBetween(*c.dir, *h.dir) <= T; };
    const auto same = [&](const std::optional<Point3>& a, const std::optional<Point3>& b) { return a && b && (*a - *b).norm() <= T; };
    const auto sameR = [&] { return c.radius && h.radius && std::abs(*c.radius - *h.radius) <= T; };
    const std::string& t = h.type;
    if (t == "plane") return par() && c.dir->dot(*h.dir) > 0 && h.origin && std::abs((c.point - *h.origin).dot(h.dir->normalized())) <= T;
    if (t == "cylinder") return par() && c.origin && h.origin && toLine(*c.origin, *h.origin, h.dir->normalized()) <= T && sameR();
    if (t == "cone") return par() && same(c.origin, h.origin);
    if (t == "sphere") return same(c.origin, h.origin) && sameR();
    if (t == "torus") return par() && same(c.origin, h.origin) && sameR();
    if (t == "line") return par() && h.origin && toLine(c.point, *h.origin, h.dir->normalized()) <= T;
    if (t == "circle") return par() && same(c.origin, h.origin) && sameR();
    return (c.point - h.point).norm() <= T && std::abs(c.measure - h.measure) <= T * std::max(1.0, h.measure);
}

double score(const RefHint& c, const RefHint& h) {
    const double d = (c.point - h.point).norm();
    if (h.kind == naming::EntityKind::Vertex) return d;
    const double M = std::max(h.measure, NAMING_HINT_TOL);
    const double L = h.kind == naming::EntityKind::Face ? std::sqrt(M) : M;
    return d / L + std::abs(c.measure - h.measure) / M;
}

}

std::string regionHintKey(const std::string& sketchId, const std::string& regionId) { return sketchId + "/" + regionId; }

Json regionHintJson(const sketch::Region& r) {
    return Json{{"kind", "region"},
                     {"point", Json::array({rounded(r.interiorPoint.x()), rounded(r.interiorPoint.y()), 0.0})},
                     {"measure", rounded(r.area)}};
}

namespace {

bool insidePolygon(const std::vector<Point2>& poly, const Point2& p) {
    bool in = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const Point2& a = poly[i];
        const Point2& b = poly[j];
        if ((a.y() > p.y()) != (b.y() > p.y()) && p.x() < (b.x() - a.x()) * (p.y() - a.y()) / (b.y() - a.y()) + a.x()) in = !in;
    }
    return in;
}

}

bool regionContains(const sketch::Region& r, const Point2& p) {
    if (!insidePolygon(sketch::loopPolyline(r.outer, sketch::REGION_MIN_CHORD), p)) return false;
    for (const auto& h : r.holes)
        if (insidePolygon(sketch::loopPolyline(h, sketch::REGION_MIN_CHORD), p)) return false;
    return true;
}

const sketch::Region* findRegion(const sketch::ProfileSet& ps, const std::string& sketchId, const std::string& regionId,
                                 bool* geometric) {
    if (geometric) *geometric = false;
    if (const sketch::Region* r = ps.find(regionId)) return r;
    const Json* hints = currentRefHints();
    const std::string key = regionHintKey(sketchId, regionId);
    if (!hints || !hints->is_object() || !hints->contains(key)) return nullptr;
    const Json& h = (*hints)[key];
    const auto pt = vecOf(h, "point");
    if (h.value("kind", std::string()) != "region" || !pt || !h.contains("measure") || !h["measure"].is_number()) return nullptr;
    const double area = h["measure"].get<double>();
    const Point2 p(pt->x(), pt->y());
    const sketch::Region* found = nullptr;
    for (const auto& r : ps.regions) {
        if (std::abs(r.area - area) > NAMING_HINT_TOL * std::max(1.0, area) || !regionContains(r, p)) continue;
        if (found) return nullptr;
        found = &r;
    }
    if (found && geometric) *geometric = true;
    return found;
}

const Json* currentRefHints() { return tlsHints; }
const doc::Feature* currentRefFeature() { return tlsFeature; }

struct RefHintsScope::Impl {
    const Json* prevHints = nullptr;
    const doc::Feature* prevFeature = nullptr;
};
RefHintsScope::RefHintsScope(const Json* hints, const doc::Feature* feature)
    : impl_(std::make_unique<Impl>(Impl{tlsHints, tlsFeature})) {
    tlsHints = hints;
    tlsFeature = feature;
}
RefHintsScope::~RefHintsScope() {
    tlsHints = impl_->prevHints;
    tlsFeature = impl_->prevFeature;
}

RefHint refHint(const kernel::Kernel& k, const PartState& state, const naming::EntityRef& e) {
    RefHint h;
    h.kind = e.kind;
    if (e.kind == naming::EntityKind::Face) {
        const auto& fe = state.names.faces.at(size_t(e.index));
        h.point = fe.key;
        h.measure = fe.measure;
        const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(state.bodies.at(size_t(fe.body)).shape, fe.face);
        h.type = surfaceType(si.kind);
        using K = kernel::SurfaceInfo::Kind;
        if (si.kind != K::Other) h.origin = si.point;
        if (si.kind != K::Other && si.kind != K::Sphere) h.dir = si.dir.normalized();
        if (si.kind == K::Cylinder || si.kind == K::Sphere || si.kind == K::Torus) h.radius = si.radius;
    } else if (e.kind == naming::EntityKind::Edge) {
        const auto& ee = state.names.edges.at(size_t(e.index));
        h.point = ee.key;
        h.measure = ee.measure;
        const kernel::CurveInfo ci = kernel::geometry(k).edgeCurve(state.bodies.at(size_t(ee.body)).shape, ee.logical);
        using K = kernel::CurveInfo::Kind;
        h.type = ci.kind == K::Line ? "line" : ci.kind == K::Circle ? "circle" : "other";
        if (ci.kind == K::Line && (ci.p2 - ci.p1).norm() > 0) h.origin = ci.p1, h.dir = (ci.p2 - ci.p1).normalized();
        if (ci.kind == K::Circle) h.origin = ci.center, h.dir = ci.axis.normalized(), h.radius = ci.radius;
        if (ci.kind == K::Line && !h.dir) h.type = "other";
    } else {
        h.point = state.names.vertices.at(size_t(e.index)).key;
    }
    return h;
}

Json hintToJson(const RefHint& h) {
    Json j = Json::object();
    j["kind"] = h.kind == naming::EntityKind::Face ? "face" : h.kind == naming::EntityKind::Edge ? "edge" : "vertex";
    if (!h.type.empty()) j["type"] = h.type;
    j["point"] = vec(h.point);
    if (h.kind != naming::EntityKind::Vertex) j["measure"] = rounded(h.measure);
    if (h.origin) j["origin"] = vec(*h.origin);
    if (h.dir) j["dir"] = vec(*h.dir);
    if (h.radius) j["radius"] = rounded(*h.radius);
    return j;
}

std::optional<RefHint> hintFromJson(const Json& j) {
    if (!j.is_object() || !j.contains("kind") || !j["kind"].is_string()) return std::nullopt;
    RefHint h;
    const std::string kind = j["kind"].get<std::string>();
    if (kind == "face") h.kind = naming::EntityKind::Face;
    else if (kind == "edge") h.kind = naming::EntityKind::Edge;
    else if (kind == "vertex") h.kind = naming::EntityKind::Vertex;
    else return std::nullopt;
    if (j.contains("type") && j["type"].is_string()) h.type = j["type"].get<std::string>();
    const auto p = vecOf(j, "point");
    if (!p) return std::nullopt;
    h.point = *p;
    if (j.contains("measure") && j["measure"].is_number()) h.measure = j["measure"].get<double>();
    h.origin = vecOf(j, "origin");
    if (const auto d = vecOf(j, "dir"); d && d->norm() > 0) h.dir = d->normalized();
    if (j.contains("radius") && j["radius"].is_number()) h.radius = j["radius"].get<double>();
    return h;
}

std::optional<naming::EntityRef> matchHint(const kernel::Kernel& k, const PartState& state, const RefHint& h,
                                           const std::vector<naming::EntityRef>& candidates) {
    std::vector<std::pair<double, naming::EntityRef>> passed;
    for (const auto& e : candidates) {
        if (e.kind != h.kind) continue;
        const RefHint c = refHint(k, state, e);
        if (sameCarrier(c, h)) passed.push_back({score(c, h), e});
    }
    if (passed.empty()) return std::nullopt;
    std::stable_sort(passed.begin(), passed.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    const double best = passed.front().first;
    if (best > NAMING_HINT_MAX_SCORE) return std::nullopt;
    if (passed.size() > 1 && passed[1].first <= best + NAMING_HINT_MARGIN) return std::nullopt;
    return passed.front().second;
}

namespace {

naming::ResolveResult resolveGeometric(const kernel::Kernel& k, const PartState& state, const std::string& name,
                                       const naming::ParsedName& p) {
    naming::ResolveResult r;
    r.set = true;
    const std::string& d = p.parts[0];
    Vec3 dir = Vec3::Zero();
    dir[d[1] - 'x'] = d[0] == '-' ? -1.0 : 1.0;
    naming::ResolveResult sub = resolveName(k, state, p.parts[1], p.kind);
    if (sub.error) {
        r.error = sub.error;
        return r;
    }
    if (sub.status == naming::ResolveStatus::Lost || sub.status == naming::ResolveStatus::Ambiguous) return r;
    r.merged = sub.merged;
    r.ordinal = sub.ordinal;
    std::vector<std::pair<naming::EntityRef, RefHint>> items;
    for (const auto& e : sub.entities) items.push_back({e, refHint(k, state, e)});
    if (p.set == "top") {
        double best = -std::numeric_limits<double>::infinity();
        for (const auto& [e, h] : items) best = std::max(best, h.point.dot(dir));
        for (const auto& [e, h] : items)
            if (h.point.dot(dir) >= best - NAMING_GEO_TOL) r.entities.push_back(e);
    } else if (p.set == "along") {
        for (const auto& [e, h] : items) {
            const bool shape = e.kind == naming::EntityKind::Edge ? h.type == "line" : (h.type == "cylinder" || h.type == "cone");
            if (shape && h.dir && h.dir->cross(dir).norm() <= NAMING_GEO_TOL) r.entities.push_back(e);
        }
    } else {
        for (const auto& [e, h] : items)
            if (h.type == "plane" && h.dir && h.dir->cross(dir).norm() <= NAMING_GEO_TOL && h.dir->dot(dir) > 0) r.entities.push_back(e);
    }
    r.status = r.entities.empty() ? naming::ResolveStatus::Lost : naming::ResolveStatus::Exact;
    if (r.entities.empty()) r.merged = r.ordinal = false;
    (void)name;
    return r;
}

}

naming::ResolveResult resolveName(const kernel::Kernel& k, const PartState& state, const std::string& name, naming::EntityKind kind) {
    if (!naming::hasPath(name))
        if (const auto p = naming::parse(name); p && naming::isGeometricQuery(*p)) {
            if (p->kind != kind) return naming::resolve(name, kind, state.names);
            return resolveGeometric(k, state, name, *p);
        } else if (p && p->set == "edges" && kind == naming::EntityKind::Edge && !p->parts.empty()) {
            const auto inner = naming::parse(p->parts.front());
            if (inner && !inner->set.empty()) {
                const naming::ResolveResult faces = resolveName(k, state, p->parts.front(), naming::EntityKind::Face);
                if (faces.error || faces.status == naming::ResolveStatus::Lost) {
                    naming::ResolveResult r;
                    r.set = true;
                    r.error = faces.error;
                    return r;
                }
                std::set<int> fs;
                for (const auto& e : faces.entities) fs.insert(e.index);
                naming::ResolveResult r;
                r.set = true;
                r.merged = faces.merged, r.ordinal = faces.ordinal;
                for (size_t i = 0; i < state.names.edges.size(); ++i)
                    if (fs.count(state.names.edges[i].f1) || fs.count(state.names.edges[i].f2)) r.entities.push_back({naming::EntityKind::Edge, int(i)});
                r.status = r.entities.empty() ? naming::ResolveStatus::Lost : naming::ResolveStatus::Exact;
                return r;
            }
        }
    return naming::resolve(name, kind, state.names);
}

Result<naming::EntityRef> resolveOneEntity(const kernel::Kernel& k, const PartState& state, const std::string& name,
                                           std::optional<naming::EntityKind> kind) {
    auto notFound = [&] { return Error("API_NOT_FOUND").with("id", name); };
    if (const auto it = state.names.byName.find(name); it != state.names.byName.end()) {
        if (kind && it->second.kind != *kind) return notFound();
        return it->second;
    }
    if (!kind) {
        const auto p = naming::parse(name);
        if (!p) return notFound();
        kind = p->kind;
    }
    const naming::ResolveResult r = resolveName(k, state, name, *kind);
    if (r.error || r.entities.empty() || r.status == naming::ResolveStatus::Lost) return notFound();
    if (r.entities.size() > 1)
        return Error("API_INVALID_ARGUMENT").with("value", name).with("detail", std::string("one entity expected")).with("count", double(r.entities.size()));
    return r.entities.front();
}

RefResolution resolveRef(const kernel::Kernel& k, const PartState& state, const std::string& name, naming::EntityKind kind,
                         SplitPolicy policy) {
    RefResolution out;
    out.rr = resolveName(k, state, name, kind);
    const auto st = out.rr.status;
    if (!out.rr.error && (st == naming::ResolveStatus::Lost || st == naming::ResolveStatus::Ambiguous) && !out.rr.set &&
        !naming::hasPath(name))
        if (const Json* hints = currentRefHints(); hints && hints->is_object() && hints->contains(name))
            if (const auto h = hintFromJson((*hints)[name]); h && h->kind == kind) {
                std::vector<naming::EntityRef> cand = out.rr.entities;
                if (st == naming::ResolveStatus::Lost) {
                    cand.clear();
                    const size_t n = kind == naming::EntityKind::Face ? state.names.faces.size()
                                     : kind == naming::EntityKind::Edge ? state.names.edges.size()
                                                                        : state.names.vertices.size();
                    for (size_t i = 0; i < n; ++i) cand.push_back({kind, int(i)});
                }
                if (const auto e = matchHint(k, state, *h, cand)) {
                    out.rr.status = naming::ResolveStatus::Remapped;
                    out.rr.entities = {*e};
                    out.rr.merged = out.rr.ordinal = false;
                    out.rr.geometric = true;
                }
            }
    const bool split = out.rr.status == naming::ResolveStatus::Split;
    const bool several = split || (out.rr.set && out.rr.entities.size() > 1);
    out.fate = naming::refFate(out.rr, policy != SplitPolicy::None);
    if (out.fate != naming::RefFate::Resolved) return out;
    if (several && (policy == SplitPolicy::Coplanar || policy == SplitPolicy::SameSurface) &&
        (kind != naming::EntityKind::Face || !partsOnOneSurface(k, state, out.rr.entities, policy))) {
        out.fate = naming::RefFate::Ambiguous;
        return out;
    }
    if (policy == SplitPolicy::All) out.entities = out.rr.entities;
    else out.entities = {out.rr.entities.front()};
    if (split)
        out.warnings.push_back({false, Error("NAMING_REF_SPLIT").with("name", name).with("actual", double(out.rr.entities.size()))});
    referenceWarnings(out.rr, name, out.warnings);
    logRemapped(state, name, out.rr);
    return out;
}

}
