// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/section_cut.h"
#include "regen/looks.h"

#include "base_geom/geom2.h"
#include "base_ids/ids.h"
#include "base_geom/tolerance.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_tessellation.h"
#include "kernel/kernel_topology.h"
#include "kernel/profile_build.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "regen/motion.h"
#include "regen/naming.h"
#include "sketch/loop_polyline.h"
#include "sketch/sketch.h"
#include "kernel/kernel_fwd.h"
#include "regen/regen.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>

namespace construe::regen {

SectionModel SectionModel::ofPart(const PartState& st) { return {&st, nullptr, nullptr}; }

SectionModel SectionModel::ofAssembly(const AssemblyState& a, const PartState* v) { return {nullptr, &a, v}; }

using Json = construe::Json;

namespace {

Error sectionError(const char* code) { return Error(code); }

kernel::Profile polygonProfile(const Plane& pl, const std::vector<Point2>& pts) {
    std::vector<Point3> world;
    world.reserve(pts.size());
    for (const Point2& q : pts) world.push_back(pl.toWorld(q));
    return kernel::polygonProfile(pl, world, 0);
}

bool simplePolygon(const std::vector<Point2>& pts) {
    const size_t n = pts.size();
    for (size_t i = 0; i < n; ++i)
        for (size_t j = i + 1; j < n; ++j) {
            if (j == i + 1 || (i == 0 && j == n - 1)) continue;
            if (geom2::segmentsCross(pts[i], pts[(i + 1) % n], pts[j], pts[(j + 1) % n])) return false;
        }
    return true;
}

Result<kernel::Shape> extrudeTool(const kernel::Kernel& k, const kernel::Profile& p, const kernel::Extent& e) {
    auto r = kernel::build(k).extrude(p, e, false);
    if (!r) return Error("SECTION_FAILED").with("details", r.error().code);
    return r->shape;
}

Result<kernel::Shape> halfSpaceRegion(const kernel::Kernel& k, const Plane& pl, const SectionFrame& fr) {
    const double L = fr.L;
    const Point2 c = fr.all.isEmpty() ? Point2::Zero() : pl.toLocal(Point3(fr.all.center()));
    const std::vector<Point2> sq{c + Point2(-L, -L), c + Point2(L, -L), c + Point2(L, L), c + Point2(-L, L)};
    return extrudeTool(k, polygonProfile(pl, sq), kernel::Extent{kernel::Extent::Kind::Blind, L, {}});
}

Result<Plane> facePlane(const kernel::Kernel& k, const kernel::Shape& body, int face, const Motion3& place, const std::string& ref) {
    if (kernel::geometry(k).faceSurface(body, face).kind != kernel::SurfaceInfo::Kind::Plane) return sectionError("SECTION_BAD_REF").with("ref", ref);
    const Point3 c = kernel::measure(k).faceCentroid(body, face);
    Plane pl;
    pl.origin = place.apply(c);
    pl.normal = place.applyDir(kernel::geometry(k).faceNormalAt(body, face, c)).normalized();
    pl.x = pl.normal.unitOrthogonal();
    pl.y = pl.normal.cross(pl.x);
    return pl;
}

struct ChainElement {
    std::string id;
    Point2 a, b;
    bool arc = false;
    Point2 c{0, 0};
    double r = 0;
};
struct ChainStep {
    int el;
    bool reversed;
};

struct SketchArea {
    Plane frame;
    std::vector<const sketch::Region*> regions;
    std::vector<ChainElement> lines;
    std::vector<ChainStep> order;
    std::vector<Point2> poly;
    bool ccw = true;
    Point2 A{0, 0}, B{0, 0}, C{0, 0}, D{0, 0};
};

constexpr int ARC_SAMPLES = 24;

double arcSweep(const ChainElement& e) {
    return geom2::ccwSweepPositive(geom2::angleOf(Point2(e.a - e.c)), geom2::angleOf(Point2(e.b - e.c)));
}

std::vector<Point2> chainPoints(const SketchArea& ar, const ChainStep& st, int samples) {
    const ChainElement& e = ar.lines[size_t(st.el)];
    std::vector<Point2> out;
    if (!e.arc) {
        out = {e.a, e.b};
    } else {
        const double a0 = geom2::angleOf(Point2(e.a - e.c)), sw = arcSweep(e);
        for (int i = 0; i <= samples; ++i) {
            const double t = a0 + sw * double(i) / samples;
            out.push_back(e.c + e.r * Point2(std::cos(t), std::sin(t)));
        }
    }
    if (st.reversed) std::reverse(out.begin(), out.end());
    return out;
}

Result<SketchArea> sketchArea(const PartState& st, const doc::Document& d, const doc::Section& s, double L) {
    const auto& el = d.active();
    const auto f = el.find(s.sketch);
    if (!f) return sectionError("SECTION_REF_NOT_FOUND").with("ref", s.sketch);
    const auto* data = f->sketchData();
    if (!data) return sectionError("SECTION_BAD_REF").with("ref", s.sketch);
    auto se = st.sketches.find(s.sketch);
    if (se == st.sketches.end()) return sectionError("SECTION_REF_NOT_FOUND").with("ref", s.sketch);
    SketchArea ar;
    ar.frame = se->second.frame;
    for (const auto& r : se->second.result.profiles.regions)
        if (r.depth % 2 == 0) ar.regions.push_back(&r);
    if (!ar.regions.empty()) return ar;
    const auto& pts = se->second.result.state.points;
    auto bad = [&] { return sectionError("SECTION_BAD_SKETCH").with("sketch", s.sketch); };
    auto& lines = ar.lines;
    for (const auto& e : data->entities) {
        if (e.construction) continue;
        if (e.type == sketch::EntityType::Line) {
            auto pa = pts.find(e.p1), pb = pts.find(e.p2);
            if (pa == pts.end() || pb == pts.end()) return bad();
            lines.push_back({e.id, pa->second, pb->second});
        } else if (e.type == sketch::EntityType::Arc) {
            auto pc = pts.find(e.center), pa = pts.find(e.start), pb = pts.find(e.end);
            if (pc == pts.end() || pa == pts.end() || pb == pts.end()) return bad();
            const double r = (pa->second - pc->second).norm();
            if (!(r > LINEAR_TOL)) return bad();
            lines.push_back({e.id, pa->second, pb->second, true, pc->second, r});
        } else if (e.type == sketch::EntityType::Circle || sketch::isEllipseType(e.type) || sketch::isSplineType(e.type)) {
            return bad();
        }
    }
    if (lines.empty()) return bad();
    std::vector<Point2> nodes;
    auto nodeOf = [&](const Point2& p) {
        for (size_t i = 0; i < nodes.size(); ++i)
            if ((nodes[i] - p).norm() <= LINEAR_TOL) return int(i);
        nodes.push_back(p);
        return int(nodes.size() - 1);
    };
    std::vector<std::pair<int, int>> ends;
    for (const auto& l : lines) ends.push_back({nodeOf(l.a), nodeOf(l.b)});
    std::map<int, std::vector<int>> at;
    for (size_t i = 0; i < ends.size(); ++i) {
        if (ends[i].first == ends[i].second) return bad();
        at[ends[i].first].push_back(int(i)), at[ends[i].second].push_back(int(i));
    }
    std::vector<int> freeNodes;
    for (const auto& [n, ls] : at) {
        if (ls.size() > 2) return bad();
        if (ls.size() == 1) freeNodes.push_back(n);
    }
    if (freeNodes.size() != 2) return bad();
    const int la = at[freeNodes[0]].front(), lb = at[freeNodes[1]].front();
    int startNode = freeNodes[0];
    if (la == lb) startNode = ends[la].first;
    else if (compareIds(lines[lb].id, lines[la].id) < 0) startNode = freeNodes[1];
    auto& order = ar.order;
    std::vector<bool> used(lines.size(), false);
    int cur = startNode;
    for (size_t step = 0; step < lines.size(); ++step) {
        int next = -1;
        for (int li : at[cur])
            if (!used[li]) next = li;
        if (next < 0) return bad();
        used[next] = true;
        const bool rev = ends[next].first != cur;
        order.push_back({next, rev});
        cur = rev ? ends[next].first : ends[next].second;
    }
    if (std::count(used.begin(), used.end(), false) > 0) return bad();
    auto tangent = [&](const ChainStep& st, bool atEnd) -> Point2 {
        const ChainElement& e = lines[size_t(st.el)];
        const bool natEnd = atEnd != st.reversed;
        Point2 t;
        if (!e.arc) {
            t = (e.b - e.a).normalized();
        } else {
            const Point2 q = (natEnd ? e.b : e.a) - e.c;
            t = Point2(-q.y(), q.x()).normalized();
        }
        return st.reversed ? Point2(-t) : t;
    };
    std::vector<Point2> chain;
    for (const auto& st : order) {
        const auto ps = chainPoints(ar, st, ARC_SAMPLES);
        for (size_t i = chain.empty() ? 0 : 1; i < ps.size(); ++i) chain.push_back(ps[i]);
    }
    const Point2 u0 = tangent(order.front(), false), uk = tangent(order.back(), true);
    const double side = s.flip ? -1.0 : 1.0;
    auto left = [&](const Point2& u) -> Point2 { return Point2(-u.y(), u.x()) * side; };
    ar.A = chain.front() - L * u0;
    ar.B = chain.back() + L * uk;
    ar.C = ar.B + L * left(uk);
    ar.D = ar.A + L * left(u0);
    ar.poly = {ar.A};
    for (const auto& p : chain) ar.poly.push_back(p);
    ar.poly.insert(ar.poly.end(), {ar.B, ar.C, ar.D});
    if (!simplePolygon(ar.poly)) return bad();
    ar.ccw = geom2::signedArea(ar.poly) >= 0;
    return ar;
}

Result<kernel::Shape> sketchRegion(const kernel::Kernel& k, const PartState& st, const doc::Document& d, const doc::Section& s,
                                   const SectionFrame& fr) {
    const double L = fr.L;
    auto area = sketchArea(st, d, s, L);
    if (!area) return area.error();
    const SketchArea& ar = *area;
    const Plane& frame = ar.frame;
    if (!ar.regions.empty()) {
        std::optional<kernel::Shape> contour;
        for (const auto* r : ar.regions) {
            auto prism = extrudeTool(k, toKernelProfile(*r, frame), kernel::Extent{kernel::Extent::Kind::Symmetric, 2 * L, {}});
            if (!prism) return prism.error();
            if (!contour) {
                contour = *prism;
                continue;
            }
            auto u = kernel::booleans(k).boolean(kernel::BoolKind::Union, *contour, *prism);
            if (!u) return Error("SECTION_FAILED").with("details", u.error().code);
            contour = u->shape;
        }
        if (!s.flip) return *contour;
        const Point2 c = fr.all.isEmpty() ? Point2::Zero() : frame.toLocal(Point3(fr.all.center()));
        const std::vector<Point2> sq{c + Point2(-L, -L), c + Point2(L, -L), c + Point2(L, L), c + Point2(-L, L)};
        auto box = extrudeTool(k, polygonProfile(frame, sq), kernel::Extent{kernel::Extent::Kind::Symmetric, 2 * L, {}});
        if (!box) return box.error();
        auto out = kernel::booleans(k).boolean(kernel::BoolKind::Subtract, *box, *contour);
        if (!out) return Error("SECTION_FAILED").with("details", out.error().code);
        return out->shape;
    }
    if (std::none_of(ar.lines.begin(), ar.lines.end(), [](const ChainElement& e) { return e.arc; })) {
        std::vector<Point2> poly = ar.poly;
        if (!ar.ccw) std::reverse(poly.begin(), poly.end());
        return extrudeTool(k, polygonProfile(frame, poly), kernel::Extent{kernel::Extent::Kind::Symmetric, 2 * L, {}});
    }
    kernel::Profile prof;
    prof.plane = frame;
    int sid = 0;
    auto line3 = [&](const Point2& a, const Point2& b) {
        kernel::Segment3 g;
        g.id = "s" + std::to_string(sid++);
        g.kind = kernel::Segment3::Kind::Line;
        g.p1 = frame.toWorld(a);
        g.p2 = frame.toWorld(b);
        prof.outer.segments.push_back(g);
    };
    const Point2 chainStart = chainPoints(ar, ar.order.front(), 1).front(), chainEnd = chainPoints(ar, ar.order.back(), 1).back();
    line3(ar.A, chainStart);
    for (const auto& st : ar.order) {
        const ChainElement& e = ar.lines[size_t(st.el)];
        if (!e.arc) {
            const auto ps = chainPoints(ar, st, 1);
            line3(ps.front(), ps.back());
            continue;
        }
        kernel::Segment3 g;
        g.id = "s" + std::to_string(sid++);
        g.kind = kernel::Segment3::Kind::Arc;
        g.center = frame.toWorld(e.c);
        g.radius = e.r;
        g.start = frame.toWorld(e.a);
        g.end = frame.toWorld(e.b);
        g.reversed = st.reversed;
        prof.outer.segments.push_back(g);
    }
    line3(chainEnd, ar.B);
    line3(ar.B, ar.C);
    line3(ar.C, ar.D);
    line3(ar.D, ar.A);
    if (!ar.ccw) {
        auto& sg = prof.outer.segments;
        std::reverse(sg.begin(), sg.end());
        for (auto& g : sg)
            if (g.kind == kernel::Segment3::Kind::Line) std::swap(g.p1, g.p2);
            else g.reversed = !g.reversed;
    }
    return extrudeTool(k, prof, kernel::Extent{kernel::Extent::Kind::Symmetric, 2 * L, {}});
}

double polygonBoundaryDistance(const std::vector<Point2>& poly, const Point2& q) {
    double best = std::numeric_limits<double>::infinity();
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const Point2 a = poly[j], ab = poly[i] - a;
        const double l2 = ab.squaredNorm();
        const double t = l2 > 0 ? std::clamp((q - a).dot(ab) / l2, 0.0, 1.0) : 0.0;
        best = std::min(best, (q - (a + t * ab)).norm());
    }
    return best;
}

bool sketchAreaCuts(const SketchArea& ar, bool flip, const Point2& q, double eps) {
    constexpr double SECTION_POINT_CHORD = 1e-3;
    if (!ar.regions.empty()) {
        bool in = false;
        for (const auto* r : ar.regions) {
            const auto outer = sketch::loopPolyline(r->outer, SECTION_POINT_CHORD);
            if (polygonBoundaryDistance(outer, q) <= eps) return false;
            bool inRegion = geom2::pointInPolygon(outer, q);
            for (const auto& h : r->holes) {
                const auto hole = sketch::loopPolyline(h, SECTION_POINT_CHORD);
                if (polygonBoundaryDistance(hole, q) <= eps) return false;
                if (geom2::pointInPolygon(hole, q)) inRegion = false;
            }
            in = in || inRegion;
        }
        return in != flip;
    }
    std::vector<Point2> poly{ar.A};
    for (const auto& st : ar.order) {
        const ChainElement& e = ar.lines[size_t(st.el)];
        const int n = e.arc ? std::max(1, int(std::ceil(arcSweep(e) / (2 * std::acos(std::max(-1.0, 1 - SECTION_POINT_CHORD / e.r))))))
                            : 1;
        const auto ps = chainPoints(ar, st, n);
        for (size_t i = poly.size() == 1 ? 0 : 1; i < ps.size(); ++i) poly.push_back(ps[i]);
    }
    poly.insert(poly.end(), {ar.B, ar.C, ar.D});
    return polygonBoundaryDistance(poly, q) > eps && geom2::pointInPolygon(poly, q);
}
}

SectionFrame sectionFrame(const kernel::Kernel& k, const PartState& st) {
    SectionFrame f;
    f.all.setEmpty();
    for (const auto& b : st.bodies) f.all.extend(kernel::measure(k).bbox(b.shape));
    f.L = f.all.isEmpty() ? 100.0 : 2 * f.all.diagonal().norm() + 10;
    return f;
}

SectionFrame sectionFrame(const kernel::Kernel& k, const AssemblyState& st) {
    SectionFrame f;
    f.all.setEmpty();
    for (const auto& e : st.instances)
        if (e.state)
            for (const auto& b : e.state->bodies) extendPlaced(f.all, kernel::measure(k).bbox(b.shape), e.world);
    f.L = f.all.isEmpty() ? 100.0 : 2 * f.all.diagonal().norm() + 10;
    return f;
}

SectionFrame sectionFrame(const kernel::Kernel& k, const SectionModel& m) {
    if (m.assembly) return sectionFrame(k, *m.assembly);
    if (m.part) return sectionFrame(k, *m.part);
    return {};
}

Result<Plane> sectionPlaneFromRef(const kernel::Kernel& k, const SectionModel& m, const doc::Document& d, const doc::Section& s) {
    if (!s.plane) return sectionError("SECTION_BAD_REF").with("ref", std::string(m.assembly ? "sketch" : "plane"));
    const Json& ref = *s.plane;
    Plane pl;
    if (ref.contains("datum")) {
        auto p = sketch::datumPlane(ref["datum"].get<std::string>());
        if (!p) return sectionError("SECTION_REF_NOT_FOUND").with("ref", ref["datum"].get<std::string>());
        pl = *p;
    } else if (ref.contains("face")) {
        const std::string r = ref["face"].get<std::string>();
        Result<Plane> fp = sectionError("SECTION_REF_NOT_FOUND").with("ref", r);
        if (m.assembly) {
            const naming::PathName pn = naming::splitPath(r);
            const auto* e = pn.path.empty() ? nullptr : m.assembly->find(pn.path);
            if (!e || !e->state) return fp;
            const auto rf = naming::resolvedIndices(pn.leaf, naming::EntityKind::Face, e->state->names, false);
            if (rf.empty()) return fp;
            const auto& fe = e->state->names.faces.at(size_t(rf.front()));
            fp = facePlane(k, e->state->bodies.at(size_t(fe.body)).shape, fe.face, e->world, r);
        } else if (m.part) {
            const auto rf = naming::resolvedIndices(r, naming::EntityKind::Face, m.part->names, false);
            if (rf.empty()) return fp;
            const auto& fe = m.part->names.faces.at(size_t(rf.front()));
            fp = facePlane(k, m.part->bodies.at(size_t(fe.body)).shape, fe.face, Motion3{}, r);
        }
        if (!fp) return fp.error();
        pl = *fp;
    } else {
        const std::string id = ref.value("feature", std::string());
        const PartState* ps = m.assembly ? m.virtualState : m.part;
        if (!ps || !ps->planes.count(id)) return sectionError("SECTION_REF_NOT_FOUND").with("ref", id);
        pl = ps->planes.at(id);
    }
    const auto vars = documentVariables(d);
    auto off = expr::evaluateField(s.offset, expr::LENGTH, vars.env(), documentUnits(d));
    if (!off) return off.error();
    pl.origin += off->value * pl.normal;
    if (s.flip) {
        pl.normal = -pl.normal;
        pl.y = -pl.y;
    }
    return pl;
}

Result<kernel::Shape> sectionRegion(const kernel::Kernel& k, const SectionModel& m, const doc::Document& d, const doc::Section& s,
                                    const SectionFrame& fr) {
    if (!s.plane) {
        const PartState* ps = m.assembly ? m.virtualState : m.part;
        if (ps) return sketchRegion(k, *ps, d, s, fr);
    }
    auto pl = sectionPlaneFromRef(k, m, d, s);
    if (!pl) return pl.error();
    return halfSpaceRegion(k, *pl, fr);
}

Result<bool> sectionCutsPoint(const kernel::Kernel& k, const SectionModel& m, const doc::Document& d, const doc::Section& s,
                              const SectionFrame& fr, const Point3& p, double eps) {
    if (!s.plane) {
        const PartState* ps = m.assembly ? m.virtualState : m.part;
        if (!ps) return sectionError("SECTION_REF_NOT_FOUND").with("ref", s.sketch);
        auto area = sketchArea(*ps, d, s, fr.L);
        if (!area) return area.error();
        return sketchAreaCuts(*area, s.flip, area->frame.toLocal(p), eps);
    }
    auto pl = sectionPlaneFromRef(k, m, d, s);
    if (!pl) return pl.error();
    return (p - pl->origin).dot(pl->normal) > eps;
}

namespace {

bool excludesPath(const doc::Section& s, const std::string& path) {
    for (size_t end = path.find('/');; end = path.find('/', end + 1)) {
        const std::string prefix = path.substr(0, end);
        if (std::find(s.exclude.begin(), s.exclude.end(), prefix) != s.exclude.end()) return true;
        if (end == std::string::npos) return false;
    }
}

}

bool sectionCuts(const doc::Section& s, const std::string& path) { return sectionCutsEntry(s, path, nullptr); }

bool sectionCutsEntry(const doc::Section& s, const std::string& path, const AssemblyState* a) {
    if (s.hidden || (!s.plane && s.sketch.empty())) return false;
    if (path.empty()) return true;
    std::string p = path;
    for (int guard = 0; guard < 64; ++guard) {
        if (excludesPath(s, p)) return false;
        if (!a) return true;
        std::vector<size_t> ends{p.size()};
        for (size_t i = p.size(); i-- > 0;)
            if (p[i] == '/') ends.push_back(i);
        std::string next;
        for (size_t end : ends)
            if (const InstanceEntry* e = a->find(p.substr(0, end)); e && !e->copyOf.empty()) {
                next = e->copyOf + p.substr(end);
                break;
            }
        if (next.empty() || next == p) return true;
        p = next;
    }
    return true;
}

std::vector<doc::Section> activeSections(const std::vector<doc::Section>& all, const std::string& path) {
    return activeSectionsForEntry(all, path, nullptr);
}

std::vector<doc::Section> activeSectionsForEntry(const std::vector<doc::Section>& all, const std::string& path, const AssemblyState* a) {
    std::vector<doc::Section> out;
    for (const auto& s : all)
        if (sectionCutsEntry(s, path, a)) out.push_back(s);
    return out;
}

std::optional<kernel::Shape> commonCutAway(const kernel::Kernel& k, const std::vector<kernel::Shape>& regions) {
    if (regions.empty()) return std::nullopt;
    kernel::Shape r = regions.front();
    for (size_t i = 1; i < regions.size(); ++i)
        if (auto x = kernel::booleans(k).boolean(kernel::BoolKind::Intersect, r, regions[i])) r = x->shape;
    if (kernel::topology(k).counts(r).faces == 0) return std::nullopt;
    return r;
}

TracedCut traceCutFaces(const kernel::Kernel& k, const kernel::Shape& body, const std::vector<kernel::Shape>& regions) {
    TracedCut out;
    out.shape = body;
    out.origin.resize(size_t(kernel::topology(k).counts(body).faces));
    for (size_t i = 0; i < out.origin.size(); ++i) out.origin[i] = int(i);
    for (size_t ti = 0; ti < regions.size(); ++ti) {
        auto r = kernel::booleans(k).boolean(kernel::BoolKind::Subtract, out.shape, regions[ti]);
        if (!r) {
            out.failed.push_back(int(ti));
            continue;
        }
        std::vector<int> next(r->history.faceOrigins.size(), -1);
        for (size_t i = 0; i < next.size(); ++i)
            for (const auto& o : r->history.faceOrigins[i])
                if (o.kind == kernel::Origin::Kind::FromFace && o.input.operand == 0) {
                    next[i] = o.input.face >= 0 && size_t(o.input.face) < out.origin.size() ? out.origin[size_t(o.input.face)] : -1;
                    break;
                }
        out.shape = r->shape;
        out.origin = std::move(next);
    }
    return out;
}

void appendCutFaces(const kernel::Kernel& k, const kernel::Shape& body, const std::vector<bool>& cut, int bodyIndex,
                    std::vector<DrawingCutFace>& out) {
    if (std::find(cut.begin(), cut.end(), true) == cut.end()) return;
    auto tess = kernel::tessellation(k).tessellate(body, {DRAWING_CUT_CHORD, DRAWING_CUT_ANGLE});
    if (!tess) return;
    constexpr double CUT_FACE_BAND_BINS = 2;
    for (const auto& fm : tess->faces) {
        if (fm.face < 0 || size_t(fm.face) >= cut.size() || !cut[size_t(fm.face)]) continue;
        const auto surf = kernel::geometry(k).faceSurface(body, fm.face);
        const bool planar = surf.kind == kernel::SurfaceInfo::Kind::Plane;
        std::map<std::array<float, 3>, uint32_t> weld;
        std::vector<Point3> pts;
        std::vector<Vec3> vnormals;
        std::vector<uint32_t> idx(fm.positions.size() / 3);
        for (size_t v = 0; v < idx.size(); ++v) {
            const std::array<float, 3> p{fm.positions[3 * v], fm.positions[3 * v + 1], fm.positions[3 * v + 2]};
            auto [it, fresh] = weld.emplace(p, uint32_t(pts.size()));
            if (fresh) {
                pts.emplace_back(double(p[0]), double(p[1]), double(p[2]));
                vnormals.push_back(3 * v + 2 < fm.normals.size()
                                       ? Vec3(double(fm.normals[3 * v]), double(fm.normals[3 * v + 1]), double(fm.normals[3 * v + 2]))
                                       : Vec3::Zero());
            }
            idx[v] = it->second;
        }
        struct Tri {
            uint32_t v[3];
        };
        std::vector<Tri> tris;
        for (size_t t = 0; t + 2 < fm.triangles.size(); t += 3)
            tris.push_back({{idx[fm.triangles[t]], idx[fm.triangles[t + 1]], idx[fm.triangles[t + 2]]}});
        auto loopsOf = [&](const std::vector<size_t>& set) {
            std::map<std::pair<uint32_t, uint32_t>, int> uses;
            for (size_t ti : set)
                for (int e = 0; e < 3; ++e) {
                    const uint32_t a = tris[ti].v[e], c = tris[ti].v[(e + 1) % 3];
                    if (a != c) ++uses[{std::min(a, c), std::max(a, c)}];
                }
            std::multimap<uint32_t, uint32_t> next;
            for (size_t ti : set)
                for (int e = 0; e < 3; ++e) {
                    const uint32_t a = tris[ti].v[e], c = tris[ti].v[(e + 1) % 3];
                    if (a != c && uses[{std::min(a, c), std::max(a, c)}] == 1) next.emplace(a, c);
                }
            std::vector<std::vector<Point3>> loops;
            while (!next.empty()) {
                const uint32_t start = next.begin()->first;
                std::vector<Point3> loop;
                uint32_t at = start;
                for (size_t guard = 0; guard <= pts.size(); ++guard) {
                    const auto it = next.find(at);
                    if (it == next.end()) break;
                    loop.push_back(pts[at]);
                    at = it->second;
                    next.erase(it);
                    if (at == start) break;
                }
                if (loop.size() >= 3) loops.push_back(std::move(loop));
            }
            return loops;
        };
        auto emit = [&](const Vec3& normal, std::vector<std::vector<Point3>> loops) {
            if (loops.empty()) return;
            DrawingCutFace cf;
            cf.body = bodyIndex;
            cf.normal = normal;
            cf.loops = std::move(loops);
            auto area = [&](const std::vector<Point3>& l) {
                Vec3 s = Vec3::Zero();
                for (size_t i = 0; i < l.size(); ++i) s += l[i].cross(l[(i + 1) % l.size()]);
                return std::abs(s.dot(cf.normal)) / 2;
            };
            std::sort(cf.loops.begin(), cf.loops.end(), [&](const auto& a, const auto& b) { return area(a) > area(b); });
            out.push_back(std::move(cf));
        };
        std::vector<size_t> all(tris.size());
        for (size_t i = 0; i < all.size(); ++i) all[i] = i;
        if (planar) {
            emit(kernel::geometry(k).faceNormalAt(body, fm.face, kernel::measure(k).faceCentroid(body, fm.face)), loopsOf(all));
            continue;
        }
        std::map<std::array<long, 3>, std::pair<std::vector<size_t>, Vec3>> bands;
        for (size_t ti = 0; ti < tris.size(); ++ti) {
            const Tri& t = tris[ti];
            Vec3 nt = (pts[t.v[1]] - pts[t.v[0]]).cross(pts[t.v[2]] - pts[t.v[0]]);
            const double area2 = nt.norm();
            if (area2 <= 1e-15) continue;
            const Vec3 vn = vnormals[t.v[0]] + vnormals[t.v[1]] + vnormals[t.v[2]];
            const Vec3 u = vn.norm() > 1e-12 ? Vec3(vn.normalized()) : Vec3(nt / area2);
            nt = area2 * u;
            const std::array<long, 3> key{std::lround(u.x() * CUT_FACE_BAND_BINS), std::lround(u.y() * CUT_FACE_BAND_BINS),
                                          std::lround(u.z() * CUT_FACE_BAND_BINS)};
            auto& b = bands.try_emplace(key, std::vector<size_t>{}, Vec3::Zero()).first->second;
            b.first.push_back(ti);
            b.second += nt;
        }
        for (auto& [key, b] : bands)
            if (b.second.norm() > 1e-15) emit(b.second.normalized(), loopsOf(b.first));
    }
}

void cutDrawingModel(const kernel::Kernel& k, const doc::Document& pd, const PartResult& pr, const std::vector<std::string>& ids,
                     DrawingModel& m) {
    const doc::Element& el = pd.active();
    SectionModel sm;
    if (pr.assembly) sm = SectionModel::ofAssembly(*pr.assembly, pr.final.get());
    else if (pr.final) sm = SectionModel::ofPart(*pr.final);
    else return;
    const SectionFrame fr = sectionFrame(k, sm);
    std::vector<std::optional<kernel::Shape>> tools;
    std::vector<const doc::Section*> secs;
    for (const auto& id : ids)
        for (const auto& s : el.sections())
            if (s.id == id) {
                auto t = sectionRegion(k, sm, pd, s, fr);
                tools.push_back(t ? std::optional<kernel::Shape>(*t) : std::nullopt), secs.push_back(&s);
                break;
            }
    std::map<std::vector<bool>, std::optional<kernel::Shape>> regions;
    auto regionFor = [&](const std::string& top) -> const std::optional<kernel::Shape>& {
        std::vector<bool> use(tools.size(), false);
        std::vector<kernel::Shape> used;
        for (size_t i = 0; i < tools.size(); ++i) {
            doc::Section probe = *secs[i];
            probe.hidden = false;
            use[i] = tools[i] && (top.empty() || sectionCutsEntry(probe, top, pr.assembly.get()));
        }
        auto it = regions.find(use);
        if (it != regions.end()) return it->second;
        for (size_t i = 0; i < tools.size(); ++i)
            if (use[i]) used.push_back(*tools[i]);
        return regions.emplace(use, commonCutAway(k, used)).first->second;
    };
    const kernel::Motion identity;
    DrawingModel out;
    std::shared_ptr<appearance::Looks> outLooks;
    for (size_t i = 0; i < m.bodies.size(); ++i) {
        const std::string top = i < m.bodyInstances.size() ? m.bodyInstances[i] : std::string();
        const auto& region = regionFor(top);
        kernel::PlacedShape b = m.bodies[i];
        std::vector<int> origin;
        if (region) {
            if (b.motion.r != identity.r || b.motion.t != identity.t) {
                auto moved = kernel::build(k).transform(b.shape, b.motion);
                if (moved) b = {moved->shape, identity};
            }
            const bool placed = b.motion.r != identity.r || b.motion.t != identity.t;
            std::vector<bool> cut(size_t(kernel::topology(k).counts(b.shape).faces), false);
            if (!placed) {
                const TracedCut tc = traceCutFaces(k, b.shape, {*region});
                if (tc.failed.empty()) {
                    b.shape = tc.shape;
                    cut.assign(tc.origin.size(), false);
                    for (size_t f = 0; f < tc.origin.size(); ++f) cut[f] = tc.origin[f] < 0;
                    origin = tc.origin;
                }
            }
            if (kernel::topology(k).counts(b.shape).faces == 0) continue;
            appendCutFaces(k, b.shape, cut, int(out.bodies.size()), m.cutFaces);
        }
        out.bodies.push_back(b);
        if (m.looks && i < m.looks->bodies.size()) {
            if (!outLooks) outLooks = std::make_shared<appearance::Looks>(), outLooks->images = m.looks->images;
            appearance::BodyLook bl = m.looks->bodies[i];
            if (!origin.empty()) {
                std::map<int, std::string> names;
                for (size_t f = 0; f < origin.size(); ++f)
                    if (auto it = bl.faceNames.find(origin[f]); origin[f] >= 0 && it != bl.faceNames.end()) names[int(f)] = it->second;
                bl.faceNames = std::move(names);
            }
            outLooks->bodies.resize(out.bodies.size() - 1);
            outLooks->bodies.push_back(std::move(bl));
        }
        out.colors.push_back(i < m.colors.size() ? m.colors[i] : std::string());
        out.hatches.push_back(i < m.hatches.size() ? m.hatches[i] : std::string());
        out.bodyInstances.push_back(top);
        out.partKeys.push_back(i < m.partKeys.size() ? m.partKeys[i] : std::string());
    }
    if (m.state && !ids.empty()) {
        const PartState& st = *m.state;
        auto cs = std::make_shared<PartState>(st);
        cs->bodies.clear();
        cs->names = naming::NameTable{};
        std::vector<std::pair<std::string, std::vector<Body>>> groups;
        bool changed = false;
        for (const auto& b : st.bodies) {
            const size_t slash = b.id.rfind('/');
            const std::string path = slash == std::string::npos ? std::string() : b.id.substr(0, slash);
            const std::string top = path.empty() ? std::string() : path.substr(0, path.find('/'));
            const auto& region = regionFor(top);
            std::optional<Body> cutBody;
            if (region) {
                const TracedCut tc = traceCutFaces(k, b.shape, {*region});
                if (tc.failed.empty()) {
                    changed = true;
                    if (kernel::topology(k).counts(tc.shape).faces == 0) continue;
                    cutBody = Body{b.id, tc.shape, naming::sectionCutBases(ids.front(), b.bases, tc.origin)};
                }
            }
            Body nb = cutBody ? std::move(*cutBody) : b;
            auto g = std::find_if(groups.begin(), groups.end(), [&](const auto& x) { return x.first == path; });
            if (g == groups.end()) g = groups.emplace(groups.end(), path, std::vector<Body>{});
            g->second.push_back(std::move(nb));
        }
        if (changed) {
            for (auto& [path, bodies] : groups) {
                std::vector<naming::NamedBody> named;
                for (const auto& b : bodies) named.push_back({path.empty() ? b.id : b.id.substr(path.size() + 1), b.shape, b.bases});
                naming::NameTable t = naming::computeNames(k, named);
                if (path.empty()) {
                    const int body0 = int(cs->bodies.size()), face0 = int(cs->names.faces.size());
                    for (auto f : t.faces) {
                        f.body += body0;
                        cs->names.byName[f.full] = {naming::EntityKind::Face, int(cs->names.faces.size())};
                        cs->names.faces.push_back(f);
                    }
                    for (auto e : t.edges) {
                        e.body += body0, e.f1 += face0, e.f2 += face0;
                        cs->names.byName[e.full] = {naming::EntityKind::Edge, int(cs->names.edges.size())};
                        cs->names.edges.push_back(e);
                    }
                    for (auto v : t.vertices) {
                        v.body += body0;
                        for (auto& fi : v.faces) fi += face0;
                        cs->names.byName[v.full] = {naming::EntityKind::Vertex, int(cs->names.vertices.size())};
                        cs->names.vertices.push_back(v);
                    }
                    for (auto& w : t.warnings) cs->names.warnings.push_back(w);
                    for (auto& b : bodies) cs->bodies.push_back(std::move(b));
                } else {
                    PartState part;
                    for (auto& b : bodies) part.bodies.push_back({b.id.substr(path.size() + 1), b.shape, b.bases});
                    part.names = std::move(t);
                    appendInstanceState(k, *cs, path, part, Motion3{});
                }
            }
            m.state = cs;
        }
    }
    m.bodies = std::move(out.bodies);
    m.colors = std::move(out.colors);
    if (m.looks) m.looks = outLooks;
    m.hatches = std::move(out.hatches);
    m.bodyInstances = std::move(out.bodyInstances);
    if (!m.partKeys.empty()) m.partKeys = std::move(out.partKeys);
}

}
