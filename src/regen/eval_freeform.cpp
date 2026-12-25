// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel/kernel_build.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_healing.h"
#include "kernel/kernel_topology.h"
#include "regen/eval_common.h"
#include "regen/freeform_record.h"

#include <algorithm>
#include <limits>

namespace construe::regen::detail {

namespace {

constexpr int FREEFORM_SOLVE_LEVEL = 3;
constexpr int CURVE_SAMPLES = 256;

enum class TargetKind { Point, Curve, Plane, Unknown };

TargetKind targetKind(const PartState& in, const Json& t) {
    if (!t.is_object()) return TargetKind::Unknown;
    if (t.contains("sketchPoint") || t.contains("vertex") || t.contains("cageNode") || t.contains("curvePoint")) return TargetKind::Point;
    if (t.contains("sketchCurve") || t.contains("edge")) return TargetKind::Curve;
    if (t.contains("face") || t.contains("csys")) return TargetKind::Plane;
    if (t.contains("datum") && t["datum"].is_string())
        return t["datum"].get<std::string>().rfind("plane:", 0) == 0 ? TargetKind::Plane : TargetKind::Point;
    if (t.contains("feature") && t["feature"].is_string()) {
        const std::string id = t["feature"].get<std::string>();
        if (in.points.count(id)) return TargetKind::Point;
        if (in.planes.count(id)) return TargetKind::Plane;
        if (in.curves.count(id)) return TargetKind::Curve;
    }
    return TargetKind::Unknown;
}

std::pair<Point3, double> closestOnCurve(const CurveFn& f, const Point3& p) {
    auto dist = [&](double s, Point3& q) {
        Vec3 a, b;
        if (!f.eval(s, q, a, b)) return std::numeric_limits<double>::infinity();
        return (q - p).squaredNorm();
    };
    const double h = (f.s1 - f.s0) / CURVE_SAMPLES;
    double best = std::numeric_limits<double>::infinity(), bs = f.s0;
    Point3 q;
    for (int i = 0; i <= CURVE_SAMPLES; ++i) {
        const double s = f.s0 + i * h, d = dist(s, q);
        if (d < best) best = d, bs = s;
    }
    double lo = std::max(f.s0, bs - h), hi = std::min(f.s1, bs + h);
    const double g = (std::sqrt(5.0) - 1) / 2;
    for (int it = 0; it < 80 && hi - lo > 1e-14 * std::max(1.0, std::abs(hi)); ++it) {
        const double a = hi - g * (hi - lo), b = lo + g * (hi - lo);
        if (dist(a, q) < dist(b, q)) hi = b;
        else lo = a;
    }
    const double s = (lo + hi) / 2;
    dist(s, q);
    return {q, s};
}

std::optional<freeform::TargetGeom> resolveQuiet(Ctx& c, const PartState& in, const Json& t, const std::string& sub) {
    const size_t mark = c.messages.size();
    std::optional<freeform::TargetGeom> out;
    try {
        switch (targetKind(in, t)) {
            case TargetKind::Point:
                if (auto p = refPoint(c, in, t, sub)) {
                    freeform::TargetGeom g;
                    g.kind = freeform::TargetGeom::Kind::Point;
                    g.point = *p;
                    out = g;
                }
                break;
            case TargetKind::Plane:
                if (auto pl = refPlane(c, in, t, sub)) {
                    freeform::TargetGeom g;
                    g.kind = freeform::TargetGeom::Kind::Plane;
                    g.planePoint = pl->origin;
                    g.planeNormal = pl->normal.normalized();
                    out = g;
                }
                break;
            case TargetKind::Curve:
                if (auto f = curveFn(c, in, t, sub)) {
                    freeform::TargetGeom g;
                    g.kind = freeform::TargetGeom::Kind::Curve;
                    g.closest = [f = *f](const Point3& p) { return closestOnCurve(f, p); };
                    out = g;
                }
                break;
            case TargetKind::Unknown:
                break;
        }
    } catch (const std::exception&) {
        out.reset();
    }
    if (c.messages.size() > mark) {
        bool err = false;
        for (size_t i = mark; i < c.messages.size(); ++i) err = err || c.messages[i].error;
        c.messages.resize(mark);
        if (err) out.reset();
    }
    return out;
}

}

EvalPtr evalFreeform(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const Json& d = c.f.pattern()->def();
    const std::string operation = d.value("operation", std::string("new"));
    const FreeformRecord rec = readFreeform(d);
    ToolBuild tool;
    auto failed = [&] { return commitTool(c, input, st, operation, tool, cancelledOut); };

    const auto tol = c.field(d.value("tolerance", std::string("0.01 mm")), expr::LENGTH, "/tolerance");
    if (!tol) return failed();
    if (*tol <= 0) {
        c.badValue("tolerance", *tol, "/tolerance");
        return failed();
    }
    if (int(rec.cage.cells.size()) > freeform::FREEFORM_MAX_CELLS) {
        c.error(Error("FREEFORM_TOO_MANY_CELLS").with("max", double(freeform::FREEFORM_MAX_CELLS)));
        return failed();
    }
    if (auto s = freeform::validateCage(rec.cage); !s) {
        c.error(s.error());
        return failed();
    }

    std::vector<Plane> planes;
    for (size_t i = 0; i < rec.planes.size(); ++i) {
        auto pl = freeformPlane(c.k, *input, rec.planes[i]);
        if (!pl) {
            c.error(pl.error(), "/symmetry/" + std::to_string(i) + "/plane");
            return failed();
        }
        planes.push_back(*pl);
    }
    const std::vector<freeform::Mirror> mirrors = mirrorsOf(rec, planes);
    if (auto s = freeform::checkPlanes(mirrors); !s) {
        c.error(s.error(), "/symmetry");
        return failed();
    }

    FreeformEntry entry;
    std::vector<freeform::Binding> bindings;
    for (size_t i = 0; i < rec.bindings.size(); ++i) {
        const Json& bj = rec.bindings[i];
        freeform::Binding b = bindingOf(bj);
        if (auto s = freeform::checkBinding(rec.cage, b); !s) {
            c.error(s.error(), "/bindings/" + std::to_string(i));
            return failed();
        }
        b.target = resolveQuiet(c, *input, bj.value("target", Json()), "/bindings/" + std::to_string(i) + "/target");
        if (b.target) {
            const auto k = b.target->kind;
            const bool fits = b.kind == freeform::Binding::Kind::Node ||
                              (b.kind == freeform::Binding::Kind::SurfacePoint && k == freeform::TargetGeom::Kind::Point) ||
                              (b.kind == freeform::Binding::Kind::Edge && k == freeform::TargetGeom::Kind::Curve) ||
                              (b.kind == freeform::Binding::Kind::Flat && k == freeform::TargetGeom::Kind::Plane);
            if (!fits) {
                c.error(Error("FREEFORM_BAD_BINDING").with("binding", b.name).with("kind", "target"), "/bindings/" + std::to_string(i) + "/target");
                return failed();
            }
        } else {
            c.warning(Error("FREEFORM_SUPPORT_LOST").with("binding", b.name), "/bindings/" + std::to_string(i));
        }
        entry.bindings[b.id] = b.target ? "ok" : "lost";
        bindings.push_back(std::move(b));
    }

    const freeform::Cage sym = freeform::symmetrize(rec.cage, mirrors);
    auto solved = freeform::solveBindings(sym, mirrors, bindings, FREEFORM_SOLVE_LEVEL);
    if (!solved) {
        c.error(solved.error());
        return failed();
    }
    const std::set<freeform::Edge> sharp = freeform::sharpEdges(*solved, bindings);
    auto conv = freeform::convert(*solved, sharp, *tol);
    if (conv && conv->level != FREEFORM_SOLVE_LEVEL) {
        bool surfacePoints = false;
        for (const auto& b : bindings) surfacePoints = surfacePoints || (b.kind == freeform::Binding::Kind::SurfacePoint && b.target);
        if (surfacePoints) {
            solved = freeform::solveBindings(sym, mirrors, bindings, conv->level);
            if (!solved) {
                c.error(solved.error());
                return failed();
            }
            conv = freeform::convert(*solved, sharp, *tol, conv->level);
        }
    }
    if (!conv) {
        c.error(conv.error());
        return failed();
    }
    if (conv->deviation > *tol) c.warning(Error("FREEFORM_TOL_NOT_MET").with("deviation", conv->deviation));
    if (cancelled(c.cancel)) return cancelledResult(cancelledOut);

    kernel::SolidSpec spec;
    std::map<std::string, int, freeform::IdLess> vix;
    for (const auto& [id, p] : conv->vertices) {
        vix[id] = int(spec.vertices.size());
        spec.vertices.push_back(p);
    }
    std::map<freeform::Edge, int> eix;
    for (const auto& e : conv->edges) {
        kernel::EdgeSpec es;
        es.curve.kind = kernel::CurveSpec::Kind::BSpline;
        es.curve.degree = e.curve.degree;
        es.curve.knots = e.curve.knots;
        es.curve.poles = e.curve.poles;
        es.v1 = vix.at(e.nodes.first);
        es.v2 = vix.at(e.nodes.second);
        eix[e.nodes] = int(spec.edges.size());
        spec.edges.push_back(std::move(es));
    }
    for (const auto& fg : conv->faces) {
        kernel::SurfaceSpec ss;
        ss.kind = kernel::SurfaceInfo::Kind::Other;
        ss.spline = {fg.surface.degree, fg.surface.degree, fg.surface.n, fg.surface.n, fg.surface.knots, fg.surface.knots, fg.surface.poles};
        kernel::FaceSpec fs;
        fs.surface = int(spec.surfaces.size());
        spec.surfaces.push_back(std::move(ss));
        std::vector<kernel::LoopEdge> loop;
        for (int k = 0; k < 4; ++k) {
            const std::string& a = fg.side.nodes[size_t(k)];
            const std::string& b = fg.side.nodes[size_t((k + 1) % 4)];
            const freeform::Edge e = freeform::edgeOf(a, b);
            loop.push_back({eix.at(e), e.first != a});
        }
        fs.loops.push_back(std::move(loop));
        fs.inside = fg.inside;
        fs.outward = fg.outward;
        spec.faces.push_back(std::move(fs));
    }
    auto body = kernel::build(c.k).solidFromFaces(spec, c.cancel);
    if (!body && body.error().code == "KERNEL_CANCELLED") return cancelledResult(cancelledOut);
    std::vector<std::string> allCells;
    for (const auto& [id, cell] : solved->cells) allCells.push_back(id);
    auto buildFailed = [&] {
        std::vector<std::string> bad = freeform::badCells(*solved);
        c.error(Error("FREEFORM_BUILD_FAILED").with("cells", bad.empty() ? allCells : bad));
        return failed();
    };
    if (!body) return buildFailed();
    const kernel::Counts counts = kernel::topology(c.k).counts(*body);
    if (counts.solids != 1 || counts.faces > int(conv->faces.size()) || !kernel::healing(c.k).checkValidity(*body).valid)
        return buildFailed();

    std::vector<std::string> bases(size_t(counts.faces));
    for (size_t i = 0; i < conv->faces.size(); ++i) {
        double best = std::numeric_limits<double>::infinity();
        int bk = 0;
        for (int k = 0; k < counts.faces; ++k) {
            const double dd = kernel::geometry(c.k).distanceToFace(*body, k, conv->faces[i].inside);
            if (dd < best) best = dd, bk = k;
        }
        if (!bases[size_t(bk)].empty()) continue;
        const std::string& key = conv->faces[i].side.key;
        const auto nm = rec.faceNames.find(key);
        bases[size_t(bk)] = c.f.id() + ".cell(" + (nm != rec.faceNames.end() ? nm->second : key) + ")";
    }
    for (const auto& b : bases)
        if (b.empty()) return buildFailed();
    tool.shape = *body;
    tool.bases = std::move(bases);
    tool.ok = true;

    for (const auto& [kind, w] : conv->seams.worst) {
        const bool over = kind == "ordinary"        ? (w.g1 > freeform::FREEFORM_G1_TOL || !w.g2ok)
                          : kind == "extraordinary" ? w.g1 > freeform::FREEFORM_G1_TOL
                                                    : false;
        if (over) c.warning(Error("FREEFORM_SEAM").with("kind", kind).with("g1", w.g1).with("g2", w.g2));
    }

    for (const auto& [id, p] : solved->nodes) entry.nodes[id] = p;
    for (const auto& s : freeform::outerSides(*solved)) {
        entry.sides.push_back({s.key, s.nodes});
        const auto nm = rec.faceNames.find(s.key);
        entry.faceNames[s.key] = nm != rec.faceNames.end() ? nm->second : s.key;
    }
    for (const auto& e : sharp) entry.sharp.push_back(e);
    for (const auto& [id, p] : solved->nodes) {
        const auto o = freeform::orbit(mirrors, id);
        if (!o.empty() && *std::min_element(o.begin(), o.end(), freeform::IdLess()) != id) entry.mirrored.push_back(id);
    }
    for (const auto& [kind, w] : conv->seams.worst) entry.seams[kind] = {w.g1, w.g2};
    entry.level = conv->level;
    const std::string fid = c.f.id();
    CommitOptions opt;
    opt.onCommitted = [st, fid, entry] { st->freeforms[fid] = entry; };
    return commitTool(c, input, st, operation, tool, cancelledOut, opt);
}

}
