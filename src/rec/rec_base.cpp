// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "rec/rec_internal.h"
#include "kernel/algorithms.h"
#include "kernel/history.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_projection.h"
#include "kernel/kernel_topology.h"
#include "kernel/profile.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <set>

namespace construe::rec::detail {

const std::array<DatumDirection, 3>& datumPlaneNormals() {
    static const std::array<DatumDirection, 3> t = {{{"plane:front", Vec3::UnitZ()}, {"plane:top", Vec3::UnitY()},
                                                     {"plane:right", Vec3::UnitX()}}};
    return t;
}

const std::array<DatumDirection, 3>& datumAxisDirections() {
    static const std::array<DatumDirection, 3> t = {{{"axis:x", Vec3::UnitX()}, {"axis:y", Vec3::UnitY()},
                                                     {"axis:z", Vec3::UnitZ()}}};
    return t;
}

std::vector<Point3> facePoints(const kernel::Kernel& k, const kernel::Shape& s, const std::vector<int>& faces) {
    constexpr size_t REC_NOTE_FACE_POINTS = 9;
    constexpr double REC_NOTE_POINT_MARGIN = 1e-2;
    std::vector<Point3> out;
    for (int f : faces) {
        const Point3 c = kernel::measure(k).faceCentroid(s, f);
        const auto edges = kernel::topology(k).faceEdges(s, f);
        std::vector<Point3> tries{c};
        for (int e : edges)
            if (tries.size() < REC_NOTE_FACE_POINTS) tries.push_back((c + kernel::measure(k).edgeMidpoint(s, e)) / 2);
        for (const Point3& x : tries) {
            const Point3 p = kernel::geometry(k).closestPointOnFace(s, f, x);
            bool inside = true;
            for (int e : edges) inside = inside && kernel::geometry(k).distanceToEdge(s, e, p) > REC_NOTE_POINT_MARGIN;
            if (inside) out.push_back(p);
        }
    }
    return out;
}

using SK = kernel::SurfaceInfo::Kind;
using C2 = kernel::Curve2::Kind;
using CK = kernel::CurveInfo::Kind;

using Curves = std::vector<kernel::Curve2>;

namespace {

kernel::Curve2 splineCurve2(spline::Curve c) {
    kernel::Curve2 out;
    out.kind = C2::Spline;
    out.p1 = c.poles.front();
    out.p2 = c.poles.back();
    out.spline = std::move(c);
    return out;
}

std::optional<Vec2> endTangent(const spline::Curve& c, bool end) {
    const size_t n = c.poles.size();
    for (size_t i = 1; i < n; ++i) {
        const Vec2 d = end ? Vec2(c.poles[n - 1] - c.poles[n - 1 - i]) : Vec2(c.poles[i] - c.poles[0]);
        if (d.norm() > REC_LIN_TOL) return d.normalized();
    }
    return std::nullopt;
}

double angleBetween(const Vec2& u, const Vec2& v) {
    return std::atan2(std::abs(u.x() * v.y() - u.y() * v.x()), u.dot(v));
}

spline::Curve reversedCurve(const spline::Curve& c) {
    spline::Curve r = c;
    std::reverse(r.poles.begin(), r.poles.end());
    std::reverse(r.weights.begin(), r.weights.end());
    const double a = c.knots.front(), b = c.knots.back();
    r.knots.clear();
    for (auto it = c.knots.rbegin(); it != c.knots.rend(); ++it) r.knots.push_back(a + b - *it);
    std::reverse(r.mults.begin(), r.mults.end());
    return r;
}

spline::Curve joinCurves(const spline::Curve& a, const spline::Curve& b) {
    const int p = a.degree;
    spline::Curve r;
    r.degree = p;
    r.poles = a.poles;
    r.poles.insert(r.poles.end(), b.poles.begin() + 1, b.poles.end());
    if (!a.weights.empty() || !b.weights.empty()) {
        std::vector<double> wa = a.weights, wb = b.weights;
        if (wa.empty()) wa.assign(a.poles.size(), 1.0);
        if (wb.empty()) wb.assign(b.poles.size(), 1.0);
        const double scale = wa.back() / wb.front();
        r.weights = wa;
        for (size_t i = 1; i < wb.size(); ++i) r.weights.push_back(wb[i] * scale);
    }
    r.knots = a.knots;
    r.mults = a.mults;
    r.mults.back() = p;
    const double shift = a.knots.back() - b.knots.front();
    for (size_t i = 1; i < b.knots.size(); ++i) {
        r.knots.push_back(b.knots[i] + shift);
        r.mults.push_back(b.mults[i]);
    }
    return r;
}

std::vector<spline::Curve> splitAtKinks(const spline::Curve& c) {
    if (c.periodic || c.knots.size() < 3) return {c};
    std::vector<double> cuts;
    for (size_t i = 1; i + 1 < c.knots.size(); ++i) {
        if (c.mults[i] < c.degree) continue;
        const spline::Flat f = spline::expand(c);
        const spline::Curve left = spline::compress(spline::segment(f, c.knots.front(), c.knots[i]));
        const spline::Curve right = spline::compress(spline::segment(f, c.knots[i], c.knots.back()));
        const auto tl = endTangent(left, true), tr = endTangent(right, false);
        if (tl && tr && angleBetween(*tl, *tr) > REC_SMOOTH_ANGLE) cuts.push_back(c.knots[i]);
    }
    if (cuts.empty()) return {c};
    std::vector<spline::Curve> out;
    const spline::Flat f = spline::expand(c);
    double from = c.knots.front();
    cuts.push_back(c.knots.back());
    for (double t : cuts) {
        out.push_back(spline::compress(spline::segment(f, from, t)));
        from = t;
    }
    return out;
}

}

Curves mergePieces(Curves in) {
    Curves cs;
    for (auto& c : in) {
        if (c.kind != C2::Spline) {
            cs.push_back(std::move(c));
            continue;
        }
        auto pieces = splitAtKinks(c.spline);
        if (pieces.size() == 1) cs.push_back(std::move(c));
        else
            for (auto& q : pieces) cs.push_back(splineCurve2(std::move(q)));
    }
    auto deg = [&](const Point2& p) {
        int n = 0;
        for (const auto& c : cs) {
            if (c.kind == C2::Line) n += ((c.p1 - p).norm() <= REC_LIN_TOL * 10) + ((c.p2 - p).norm() <= REC_LIN_TOL * 10);
            if (c.kind == C2::Arc) n += ((c.start - p).norm() <= REC_LIN_TOL * 10) + ((c.end - p).norm() <= REC_LIN_TOL * 10);
            if (c.kind == C2::Spline) n += ((c.p1 - p).norm() <= REC_LIN_TOL * 10) + ((c.p2 - p).norm() <= REC_LIN_TOL * 10);
        }
        return n;
    };
    for (bool changed = true; changed;) {
        changed = false;
        for (size_t i = 0; i < cs.size() && !changed; ++i)
            for (size_t j = 0; j < cs.size() && !changed; ++j) {
                if (i == j) continue;
                auto& a = cs[i];
                auto& b = cs[j];
                if (a.kind == C2::Line && b.kind == C2::Line) {
                    for (int ea = 0; ea < 2 && !changed; ++ea)
                        for (int eb = 0; eb < 2 && !changed; ++eb) {
                            const Point2 pa = ea ? a.p2 : a.p1, pb = eb ? b.p2 : b.p1;
                            if ((pa - pb).norm() > REC_LIN_TOL * 10 || deg(pa) != 2) continue;
                            const Point2 qa = ea ? a.p1 : a.p2, qb = eb ? b.p1 : b.p2;
                            const Vec2 u = (pa - qa).normalized(), v = (qb - pa).normalized();
                            if (std::abs(u.x() * v.y() - u.y() * v.x()) > 1e-9 || u.dot(v) < 0) continue;
                            a.p1 = qa, a.p2 = qb;
                            cs.erase(cs.begin() + long(j));
                            changed = true;
                        }
                } else if (a.kind == C2::Arc && b.kind == C2::Arc && (a.center - b.center).norm() <= REC_LIN_TOL * 10 &&
                           std::abs(a.radius - b.radius) <= REC_LIN_TOL * 10 && (a.end - b.start).norm() <= REC_LIN_TOL * 10 &&
                           deg(a.end) == 2) {
                    if ((b.end - a.start).norm() <= REC_LIN_TOL * 10) {
                        a.kind = C2::Circle;
                    } else {
                        a.end = b.end;
                    }
                    cs.erase(cs.begin() + long(j));
                    changed = true;
                } else if (a.kind == C2::Spline && b.kind == C2::Spline && a.spline.degree == b.spline.degree && !a.spline.periodic &&
                           !b.spline.periodic) {
                    const double tol = REC_LIN_TOL * 10;
                    auto meets = [&](const Point2& q) { return (q - b.p1).norm() <= tol || (q - b.p2).norm() <= tol; };
                    const bool atEnd = meets(a.p2);
                    if (!atEnd && !meets(a.p1)) continue;
                    const spline::Curve aa = atEnd ? a.spline : reversedCurve(a.spline);
                    const Point2 joint = aa.poles.back();
                    if (deg(joint) != 2) continue;
                    const spline::Curve bb = (joint - b.p1).norm() <= tol ? b.spline : reversedCurve(b.spline);
                    if ((bb.poles.back() - aa.poles.front()).norm() <= tol) continue;
                    const auto ta = endTangent(aa, true), tb = endTangent(bb, false);
                    if (!ta || !tb || angleBetween(*ta, *tb) > REC_SMOOTH_ANGLE) continue;
                    spline::Curve joined = joinCurves(aa, bb);
                    if (!spline::validate(joined).empty()) continue;
                    a = splineCurve2(std::move(joined));
                    cs.erase(cs.begin() + long(j));
                    changed = true;
                }
            }
    }
    return cs;
}

bool levelsFor(const Topo& t, const Vec3& d, std::vector<double>& lv, std::vector<int>* tilted) {
    const bool draft = tilted != nullptr;
    lv.clear();
    if (draft) tilted->clear();
    for (int f = 0; f < t.faces(); ++f) {
        const auto& si = t.surf[size_t(f)];
        if (si.kind == SK::Plane) {
            if (parallel(si.dir, d)) {
                const double z = si.point.dot(d);
                bool seen = false;
                for (double x : lv) seen = seen || std::abs(x - z) <= REC_LIN_TOL * 10;
                if (!seen) lv.push_back(z);
            } else if (!perpendicular(si.dir, d)) {
                if (!draft) return false;
                const double tilt = std::asin(std::min(1.0, std::abs(si.dir.normalized().dot(d.normalized()))));
                if (tilt > REC_DRAFT_MAX) return false;
                tilted->push_back(f);
            }
        } else if (si.kind == SK::Cylinder) {
            if (!parallel(si.dir, d)) return false;
        } else if (draft) {
            if (si.kind == SK::Cone && parallel(si.dir, d) && si.halfAngle > REC_ANGLE_TOL && si.halfAngle <= REC_DRAFT_MAX)
                tilted->push_back(f);
            else
                return false;
        } else if (!t.ruledAlong(f, d)) {
            return false;
        }
    }
    std::sort(lv.begin(), lv.end());
    if (!draft) return lv.size() >= 2;
    if (lv.size() != 2 || tilted->empty()) return false;
    for (int f : *tilted) {
        bool lo = false, hi = false;
        for (int le : t.faceLE[size_t(f)]) {
            const double z = t.edgePoint(le).dot(d);
            lo = lo || std::abs(z - lv[0]) <= REC_LIN_TOL * 10;
            hi = hi || std::abs(z - lv[1]) <= REC_LIN_TOL * 10;
        }
        if (!lo || !hi) return false;
    }
    return true;
}

namespace {

bool sameSet(const Curves& a, const Curves& b) {
    if (a.size() != b.size()) return false;
    for (const auto& x : a) {
        bool f = false;
        for (const auto& y : b) f = f || sameCurve(x, y, REC_LIN_TOL * 10);
        if (!f) return false;
    }
    return true;
}

bool subset(const Curves& a, const Curves& b, Curves& extra) {
    extra.clear();
    for (const auto& x : a) {
        bool f = false;
        for (const auto& y : b) f = f || sameCurve(x, y, REC_LIN_TOL * 10);
        if (!f) return false;
    }
    for (const auto& y : b) {
        bool f = false;
        for (const auto& x : a) f = f || sameCurve(x, y, REC_LIN_TOL * 10);
        if (!f) extra.push_back(y);
    }
    return !extra.empty();
}

Curves remap(const Curves& cs, const Plane& from, const Plane& to) {
    Curves out;
    const bool flip = from.normal.dot(to.normal) < 0;
    auto m = [&](const Point2& p) { return to.toLocal(from.toWorld(p)); };
    for (auto c : cs) {
        c.p = m(c.p), c.p1 = m(c.p1), c.p2 = m(c.p2), c.center = m(c.center);
        const Point2 s = m(c.start), e = m(c.end);
        c.start = flip ? e : s;
        c.end = flip ? s : e;
        out.push_back(c);
    }
    return out;
}

std::optional<Curves> sectionAt(const kernel::Kernel& k, const kernel::Shape& s, const Plane& p) {
    auto r = kernel::projection(k).planeSection(s, p);
    if (!r || r->empty()) return std::nullopt;
    return mergePieces(*r);
}

}

std::optional<Curves> exactSection(const kernel::Kernel& k, const Topo& t, const Plane& p) {
    auto sec = kernel::projection(k).planeSection(t.s, p, true);
    if (!sec || sec->empty()) return std::nullopt;
    Curves exact;
    for (int le = 0; le < int(t.curve.size()); ++le) {
        const auto& ci = t.curve[size_t(le)];
        if (ci.kind == kernel::CurveInfo::Kind::Line && parallel(ci.p2 - ci.p1, p.normal, 1e-6)) continue;
        auto c = kernel::projection(k).projectEdge(t.s, le, p);
        if (c && c->kind == C2::Spline) exact.push_back(*c);
    }
    for (auto& c : *sec) {
        if (c.kind != C2::Spline) continue;
        for (const auto& e : exact)
            if (sameCurve(c, e, REC_MATCH_DIST) ||
                std::min((c.p1 - e.p1).norm() + (c.p2 - e.p2).norm(), (c.p1 - e.p2).norm() + (c.p2 - e.p1).norm()) <= REC_MATCH_DIST * 2) {
                c = e;
                break;
            }
    }
    return mergePieces(*sec);
}

namespace {

Op extrudeOp(const Plane& p, Curves cs, double depth, bool cut, bool reverse) {
    Op op;
    op.kind = Op::Kind::Extrude;
    op.plane = p;
    op.curves = std::move(cs);
    op.depth = depth;
    op.cut = cut;
    op.reverse = reverse;
    return op;
}

std::vector<Vec3> candidateDirs(const Topo& t) {
    std::vector<Vec3> dirs = {Vec3::UnitY(), Vec3::UnitZ(), Vec3::UnitX()};
    for (int f = 0; f < t.faces(); ++f) {
        const auto& si = t.surf[size_t(f)];
        if (si.kind != SK::Plane && si.kind != SK::Cylinder) continue;
        const Vec3 d = canonicalAxis(si.dir);
        bool seen = false;
        for (const auto& x : dirs) seen = seen || parallel(x, d);
        if (!seen) dirs.push_back(d);
    }
    return dirs;
}

std::optional<std::vector<Op>> slabs(const kernel::Kernel& k, const Topo& t, const Vec3& d, const std::vector<double>& lv) {
    const kernel::Shape& s = t.s;
    struct Slab {
        double z0, z1;
        Curves c;
    };
    std::vector<Slab> sl;
    for (size_t i = 0; i + 1 < lv.size(); ++i) {
        const Plane mid = planeFrom(((lv[i] + lv[i + 1]) / 2) * d, d);
        auto c = sectionAt(k, s, mid);
        if (!c) c = exactSection(k, t, mid);
        if (!c) return std::nullopt;
        if (!sl.empty() && sameSet(sl.back().c, *c)) sl.back().z1 = lv[i + 1];
        else sl.push_back({lv[i], lv[i + 1], *c});
    }
    std::vector<Op> cuts;
    for (bool changed = true; changed && sl.size() >= 2;) {
        changed = false;
        Curves extra;
        if (subset(sl[sl.size() - 2].c, sl.back().c, extra)) {
            const double top = sl.back().z1, bnd = sl.back().z0;
            cuts.push_back(extrudeOp(planeFrom(top * d, d), extra, top - bnd, true, true));
            sl[sl.size() - 2].z1 = top;
            sl.pop_back();
            changed = true;
            continue;
        }
        if (subset(sl[1].c, sl[0].c, extra)) {
            const double bot = sl[0].z0, bnd = sl[0].z1;
            const Plane up = planeFrom(bot * d, d), down = planeFrom(bot * d, -d);
            cuts.push_back(extrudeOp(down, remap(extra, up, down), bnd - bot, true, true));
            sl[1].z0 = bot;
            sl.erase(sl.begin());
            changed = true;
        }
    }
    auto build = [&](const std::vector<Slab>& layers, const std::vector<Op>& ribs) {
        std::vector<Op> ops;
        for (const auto& x : layers) ops.push_back(extrudeOp(planeFrom(x.z0 * d, d), x.c, x.z1 - x.z0, false, false));
        for (auto it = cuts.rbegin(); it != cuts.rend(); ++it) ops.push_back(*it);
        ops.insert(ops.end(), ribs.begin(), ribs.end());
        return ops;
    };
    std::vector<Slab> merged = sl;
    std::vector<Op> ribs;
    std::vector<std::pair<Curves, Slab>> ribRegions;
    for (size_t i = 1; i + 1 < merged.size();) {
        Curves extra;
        if (!sameSet(merged[i - 1].c, merged[i + 1].c) || subset(merged[i].c, merged[i - 1].c, extra)) {
            ++i;
            continue;
        }
        const Plane mid = planeFrom(((merged[i].z0 + merged[i].z1) / 2) * d, d);
        Curves open = sectionExtra(merged[i].c, merged[i - 1].c), region = sectionDifference(merged[i].c, merged[i - 1].c);
        const bool simple = !open.empty() && std::all_of(open.begin(), open.end(), [](const kernel::Curve2& c) { return c.kind == C2::Line || c.kind == C2::Arc; });
        std::vector<Point2> ends;
        for (const auto& c : open) {
            const bool line = c.kind == C2::Line;
            for (const Point2& q : {line ? c.p1 : c.start, line ? c.p2 : c.end}) {
                auto it = std::find_if(ends.begin(), ends.end(), [&](const Point2& e) { return (e - q).norm() <= REC_LIN_TOL * 100; });
                if (it != ends.end()) ends.erase(it);
                else ends.push_back(q);
            }
        }
        if (!simple || region.empty() || ends.size() != 2) {
            ++i;
            continue;
        }
        Op rib;
        rib.kind = Op::Kind::Rib;
        rib.plane = mid;
        rib.curves = open;
        rib.depth = merged[i].z1 - merged[i].z0;
        ribs.push_back(rib);
        ribRegions.push_back({region, merged[i]});
        merged[i - 1].z1 = merged[i + 1].z1;
        merged.erase(merged.begin() + long(i), merged.begin() + long(i) + 2);
    }
    if (ribs.empty()) return build(sl, {});
    std::optional<kernel::Shape> body = kernel::Shape();
    for (const auto& op : build(merged, {}))
        if (body) body = applyOp(k, *body, op);
    for (const auto& [region, layer] : ribRegions)
        if (body) body = applyOp(k, *body, extrudeOp(planeFrom(layer.z0 * d, d), region, layer.z1 - layer.z0, false, false));
    if (!body || body->null() || !bodiesMatch(k, s, *body)) return build(sl, {});
    return build(merged, ribs);
}

std::optional<Curves> capOutline(const kernel::Kernel& k, const Topo& t, const Vec3& d, double z, const Plane& P) {
    Curves cs;
    for (int f = 0; f < t.faces(); ++f) {
        const auto& si = t.surf[size_t(f)];
        if (si.kind != SK::Plane || !parallel(si.dir, d) || std::abs(si.point.dot(d) - z) > REC_LIN_TOL * 10) continue;
        for (int le : t.faceLE[size_t(f)]) {
            auto c = kernel::projection(k).projectEdge(t.s, le, P, true);
            if (!c || c->kind == C2::EllipseArc) return std::nullopt;
            cs.push_back(*c);
        }
    }
    if (cs.empty()) return std::nullopt;
    return mergePieces(cs);
}

std::optional<std::vector<Op>> draftExtrude(const kernel::Kernel& k, const Topo& t, const Vec3& d, const std::vector<double>& lv,
                                            const std::vector<int>& tilted) {
    const Plane P0 = planeFrom(lv[0] * d, d);
    auto outline = capOutline(k, t, d, lv[0], P0);
    if (!outline) return std::nullopt;
    std::vector<Op> ops = {extrudeOp(P0, *outline, lv[1] - lv[0], false, false)};
    for (int f : tilted) {
        Point3 at = Point3::Zero();
        bool found = false;
        for (int le : t.faceLE[size_t(f)])
            if (!found && std::abs(t.edgePoint(le).dot(d) - lv[0]) <= REC_LIN_TOL * 10) at = t.edgePoint(le), found = true;
        if (!found) return std::nullopt;
        const Vec3 m = t.surf[size_t(f)].kind == SK::Plane ? Vec3(t.surf[size_t(f)].dir.normalized()) : Vec3(kernel::geometry(k).faceNormalAt(t.s, f, at).normalized());
        const double md = m.dot(d.normalized());
        const bool rev = md < 0;
        const double ang = std::asin(std::min(1.0, std::abs(md)));
        const Vec3 m0 = (m - md * d.normalized()).normalized();
        Op* g = nullptr;
        for (size_t i = 1; i < ops.size(); ++i)
            if (ops[i].reverse == rev && std::abs(ops[i].angle - ang) <= REC_ANGLE_TOL) g = &ops[i];
        if (!g) {
            Op op;
            op.kind = Op::Kind::Draft;
            op.plane = P0;
            op.reverse = rev;
            op.angle = ang;
            ops.push_back(op);
            g = &ops.back();
        }
        g->points.push_back(at);
        g->normals.push_back(m0);
    }
    return ops;
}

std::optional<Op> obliqueSweep(const kernel::Kernel& k, const Topo& t) {
    std::vector<Vec3> normals;
    for (int f = 0; f < t.faces(); ++f) {
        const auto& si = t.surf[size_t(f)];
        if (si.kind != SK::Plane) continue;
        const Vec3 n = canonicalAxis(si.dir);
        bool seen = false;
        for (const auto& x : normals) seen = seen || parallel(x, n);
        if (!seen) normals.push_back(n);
    }
    for (const Vec3& n : normals) {
        std::vector<double> lv;
        for (int f = 0; f < t.faces(); ++f) {
            const auto& si = t.surf[size_t(f)];
            if (si.kind != SK::Plane || !parallel(si.dir, n)) continue;
            const double z = si.point.dot(n);
            if (std::none_of(lv.begin(), lv.end(), [&](double x) { return std::abs(x - z) <= REC_LIN_TOL * 10; })) lv.push_back(z);
        }
        if (lv.size() != 2) continue;
        std::sort(lv.begin(), lv.end());
        std::optional<Vec3> d;
        for (size_t le = 0; le < t.curve.size() && !d; ++le) {
            const auto& c = t.curve[le];
            if (c.kind != kernel::CurveInfo::Kind::Line) continue;
            Vec3 u = c.p2 - c.p1;
            if (u.norm() <= REC_LIN_TOL || parallel(u, n)) continue;
            if (std::abs(std::abs(u.dot(n)) - (lv[1] - lv[0])) > REC_LIN_TOL * 10) continue;
            d = (u.dot(n) > 0 ? u : Vec3(-u)).normalized();
        }
        if (!d) continue;
        bool walls = true;
        for (int f = 0; f < t.faces() && walls; ++f) {
            const auto& si = t.surf[size_t(f)];
            if (si.kind == SK::Plane) walls = parallel(si.dir, n) || std::abs(si.dir.normalized().dot(*d)) <= REC_ANGLE_TOL * 100;
            else if (si.kind == SK::Cylinder) walls = parallel(si.dir, *d);
            else if (si.kind == SK::Other) walls = t.ruledAlong(f, *d);
            else walls = false;
        }
        if (!walls) continue;
        const Plane P0 = planeFrom(lv[0] * n, n);
        auto outline = capOutline(k, t, n, lv[0], P0);
        if (!outline) continue;
        Op op;
        op.kind = Op::Kind::Sweep;
        op.plane = P0;
        op.curves = *outline;
        op.axisDir = *d;
        op.depth = (lv[1] - lv[0]) / d->dot(n);
        auto built = applyOp(k, kernel::Shape(), op);
        if (!built || !bodiesMatch(k, t.s, *built)) continue;
        return op;
    }
    return std::nullopt;
}

std::optional<Op> pipeSweepOp(const kernel::Kernel& k, const Topo& t) {
    std::vector<int> caps, sides;
    for (int f = 0; f < t.faces(); ++f) {
        const auto& si = t.surf[size_t(f)];
        if (si.kind == SK::Plane) caps.push_back(f);
        else if (si.kind == SK::Cylinder || si.kind == SK::Torus) sides.push_back(f);
        else return std::nullopt;
    }
    if (caps.size() != 2 || sides.empty()) return std::nullopt;
    auto tubeRadius = [&](int f) { return t.surf[size_t(f)].kind == SK::Cylinder ? t.surf[size_t(f)].radius : t.surf[size_t(f)].minorRadius; };
    double rOut = 0;
    for (int f : sides) rOut = std::max(rOut, tubeRadius(f));
    if (!std::any_of(sides.begin(), sides.end(), [&](int f) { return t.surf[size_t(f)].kind == SK::Torus; })) return std::nullopt;
    struct Piece {
        Point3 a, b;
        int face;
    };
    std::vector<Piece> pieces;
    for (int f : sides) {
        if (std::abs(tubeRadius(f) - rOut) > REC_LIN_TOL * 100) continue;
        std::vector<Point3> centers;
        for (int le : t.faceLE[size_t(f)]) {
            const auto& c = t.curve[size_t(le)];
            if (c.kind != CK::Circle || std::abs(c.radius - rOut) > REC_LIN_TOL * 100) continue;
            if (std::none_of(centers.begin(), centers.end(), [&](const Point3& q) { return (q - c.center).norm() <= REC_LIN_TOL * 100; }))
                centers.push_back(c.center);
        }
        if (centers.size() != 2) return std::nullopt;
        bool seen = false;
        for (const auto& p : pieces)
            seen = seen || (((p.a - centers[0]).norm() <= REC_LIN_TOL * 100 && (p.b - centers[1]).norm() <= REC_LIN_TOL * 100) ||
                            ((p.a - centers[1]).norm() <= REC_LIN_TOL * 100 && (p.b - centers[0]).norm() <= REC_LIN_TOL * 100));
        if (!seen) pieces.push_back({centers[0], centers[1], f});
    }
    const auto& c0 = t.surf[size_t(caps[0])];
    Point3 at = kernel::measure(k).faceCentroid(t.s, caps[0]);
    const Point3 start = at;
    std::vector<kernel::PathSegment> path;
    std::vector<bool> used(pieces.size(), false);
    for (size_t n = 0; n < pieces.size(); ++n) {
        size_t pick = pieces.size();
        bool fwd = true;
        for (size_t i = 0; i < pieces.size() && pick == pieces.size(); ++i) {
            if (used[i]) continue;
            if ((pieces[i].a - at).norm() <= REC_LIN_TOL * 100) pick = i, fwd = true;
            else if ((pieces[i].b - at).norm() <= REC_LIN_TOL * 100) pick = i, fwd = false;
        }
        if (pick == pieces.size()) return std::nullopt;
        used[pick] = true;
        const Point3 a = fwd ? pieces[pick].a : pieces[pick].b, b = fwd ? pieces[pick].b : pieces[pick].a;
        const auto& si = t.surf[size_t(pieces[pick].face)];
        kernel::PathSegment seg;
        seg.id = "p" + std::to_string(path.size() + 1);
        seg.a = a;
        seg.b = b;
        if (si.kind == SK::Torus) {
            seg.arc = true;
            seg.center = si.point;
            const Vec3 ax = si.dir.normalized();
            seg.axis = (a - si.point).cross(b - si.point).dot(ax) >= 0 ? ax : Vec3(-ax);
        }
        path.push_back(seg);
        at = b;
    }
    if ((kernel::measure(k).faceCentroid(t.s, caps[1]) - at).norm() > REC_LIN_TOL * 100) return std::nullopt;
    Vec3 m = Vec3::Zero();
    for (const auto& s : path)
        if (s.arc && m.isZero()) m = s.axis;
    if (m.isZero()) return std::nullopt;
    bool planar = true;
    for (const auto& s : path)
        planar = planar && std::abs((s.b - start).dot(m)) <= REC_LIN_TOL * 100 && (!s.arc || parallel(s.axis, m));
    const Vec3 t0 = path.front().arc ? Vec3(path.front().axis.normalized().cross(path.front().a - path.front().center).normalized())
                                     : Vec3((path.front().b - path.front().a).normalized());
    if (!parallel(c0.dir, t0)) return std::nullopt;
    const Plane P = planeFrom(start, t0);
    auto outline = capOutline(k, t, t0, start.dot(t0), P);
    if (!outline) outline = capOutline(k, t, -t0, start.dot(-t0), P);
    if (!outline) return std::nullopt;
    Op op;
    op.kind = Op::Kind::Sweep;
    op.plane = P;
    op.curves = *outline;
    if (!planar) {
        for (const auto& s : path) {
            op.points.push_back(s.a);
            op.points.push_back(s.b);
            op.points.push_back(s.arc ? s.center : s.a);
            op.normals.push_back(s.arc ? Vec3(s.axis.normalized()) : Vec3::Zero());
        }
        auto built = applyOp(k, kernel::Shape(), op);
        if (!built || !bodiesMatch(k, t.s, *built)) return std::nullopt;
        return op;
    }
    op.plane2.origin = start;
    op.plane2.normal = m.normalized();
    op.plane2.x = t0;
    op.plane2.y = op.plane2.normal.cross(t0);
    for (const auto& s : path) {
        kernel::Curve2 c;
        if (s.arc) {
            c.kind = kernel::Curve2::Kind::Arc;
            c.center = op.plane2.toLocal(s.center);
            c.radius = (s.a - s.center).norm();
            const bool ccw = s.axis.dot(op.plane2.normal) > 0;
            c.start = op.plane2.toLocal(ccw ? s.a : s.b);
            c.end = op.plane2.toLocal(ccw ? s.b : s.a);
        } else {
            c.kind = kernel::Curve2::Kind::Line;
            c.p1 = op.plane2.toLocal(s.a);
            c.p2 = op.plane2.toLocal(s.b);
        }
        op.curves2.push_back(c);
    }
    auto built = applyOp(k, kernel::Shape(), op);
    if (!built || !bodiesMatch(k, t.s, *built)) return std::nullopt;
    return op;
}

}

std::optional<DraftedCore> undraftCore(const kernel::Kernel& k, const kernel::Shape& core) {
    Topo t(k, core);
    for (const Vec3& d : candidateDirs(t)) {
        std::vector<int> tilted;
        for (int f = 0; f < t.faces(); ++f) {
            const auto& si = t.surf[size_t(f)];
            if (si.kind != SK::Plane) continue;
            const double b = std::asin(std::min(1.0, std::abs(si.dir.normalized().dot(d))));
            if (b > REC_ANGLE_TOL && b <= REC_DRAFT_MAX) tilted.push_back(f);
        }
        if (tilted.empty()) continue;
        std::vector<bool> seen(size_t(t.faces()), false);
        std::set<int> isTilted(tilted.begin(), tilted.end());
        for (int f0 : tilted) {
            if (seen[size_t(f0)]) continue;
            std::vector<int> comp, stack{f0};
            seen[size_t(f0)] = true;
            while (!stack.empty()) {
                const int f = stack.back();
                stack.pop_back();
                comp.push_back(f);
                for (int le : t.faceLE[size_t(f)]) {
                    const int g = t.other(le, f);
                    if (g >= 0 && isTilted.count(g) && !seen[size_t(g)]) seen[size_t(g)] = true, stack.push_back(g);
                }
            }
            std::vector<double> levels;
            for (int f : comp)
                for (int le : t.faceLE[size_t(f)]) {
                    const auto& c = t.curve[size_t(le)];
                    if (c.kind != CK::Line || !perpendicular(c.p2 - c.p1, d, 1e-6)) continue;
                    const double z = c.p1.dot(d);
                    if (std::none_of(levels.begin(), levels.end(), [&](double x) { return std::abs(x - z) <= REC_LIN_TOL * 10; })) levels.push_back(z);
                }
            if (levels.size() != 2) continue;
            std::set<int> compSet(comp.begin(), comp.end());
            auto capAt = [&](double z) {
                for (int f : comp)
                    for (int le : t.faceLE[size_t(f)]) {
                        const auto& c = t.curve[size_t(le)];
                        if (c.kind != CK::Line || std::abs(c.p1.dot(d) - z) > REC_LIN_TOL * 10 || !perpendicular(c.p2 - c.p1, d, 1e-6)) continue;
                        const int g = t.other(le, f);
                        if (g < 0 || compSet.count(g)) continue;
                        for (int ge : t.faceLE[size_t(g)])
                            if (!compSet.count(t.other(ge, g))) return false;
                    }
                return true;
            };
            if (capAt(levels[0]) && !capAt(levels[1])) std::swap(levels[0], levels[1]);
            for (int which = 0; which < 2; ++which) {
                const double zn = levels[size_t(which)], zt = levels[size_t(1 - which)];
                const Plane P = planeFrom(zn * d, d);
                Curves cs;
                bool ok = true;
                for (int f : comp)
                    for (int le : t.faceLE[size_t(f)]) {
                        const auto& c = t.curve[size_t(le)];
                        if (c.kind != CK::Line || !perpendicular(c.p2 - c.p1, d, 1e-6) || std::abs(c.p1.dot(d) - zn) > REC_LIN_TOL * 10) continue;
                        auto pc = kernel::projection(k).projectEdge(t.s, le, P);
                        if (!pc) ok = false;
                        else cs.push_back(*pc);
                    }
                if (!ok || cs.empty()) continue;
                cs = mergePieces(cs);
                const Op prism = extrudeOp(P, cs, std::abs(zt - zn), false, zt < zn);
                auto tool = applyOp(k, kernel::Shape(), prism);
                if (!tool) continue;
                for (const bool add : {true, false}) {
                    auto r = kernel::booleans(k).boolean(add ? kernel::BoolKind::Union : kernel::BoolKind::Subtract, core, *tool);
                    if (!r || kernel::topology(k).counts(r->shape).solids != 1) continue;
                    Op dr;
                    dr.kind = Op::Kind::Draft;
                    const Vec3 pull = zt > zn ? d : Vec3(-d);
                    dr.plane = planeFrom(zn * d, d);
                    dr.reverse = zt < zn;
                    double angle = -1;
                    std::vector<int> faces;
                    Topo u(k, r->shape);
                    for (int f : comp) {
                        const Vec3 m = t.surf[size_t(f)].dir.normalized();
                        const double b = std::asin(std::min(1.0, std::abs(m.dot(d))));
                        if (angle < 0) angle = b;
                        if (std::abs(b - angle) > REC_ANGLE_TOL) ok = false;
                        for (int le : t.faceLE[size_t(f)]) {
                            const auto& c = t.curve[size_t(le)];
                            if (c.kind != CK::Line || std::abs(c.p1.dot(d) - zn) > REC_LIN_TOL * 10 || !perpendicular(c.p2 - c.p1, d, 1e-6)) continue;
                            const Point3 at = (c.p1 + c.p2) / 2;
                            const Vec3 m0 = (m - m.dot(d) * d).normalized();
                            int g = -1;
                            for (int h = 0; h < u.faces() && g < 0; ++h)
                                if (u.surf[size_t(h)].kind == SK::Plane && u.surf[size_t(h)].dir.normalized().dot(m0) > 1 - REC_ANGLE_TOL * 100 &&
                                    kernel::geometry(k).distanceToFace(r->shape, h, at) <= REC_LIN_TOL * 100)
                                    g = h;
                            if (g < 0) ok = false;
                            else if (std::find(faces.begin(), faces.end(), g) == faces.end()) faces.push_back(g), dr.points.push_back(at), dr.normals.push_back(m0);
                            break;
                        }
                    }
                    if (!ok || faces.empty()) {
                        ok = true;
                        continue;
                    }
                    dr.angle = angle;
                    auto back = kernel::build(k).draft(r->shape, faces, zn * d, pull, angle);
                    if (!back || !bodiesMatch(k, core, back->shape)) continue;
                    return DraftedCore{r->shape, dr};
                }
            }
        }
    }
    return std::nullopt;
}

std::optional<Curves> halfProfile(const kernel::Kernel& k, const kernel::Shape& s, const Plane& p) {
    auto sec = kernel::projection(k).planeSection(s, p, true);
    if (!sec || sec->empty()) return std::nullopt;
    const double tol = REC_LIN_TOL * 10;
    Curves half;
    std::vector<double> axisY;
    auto onAxis = [&](const Point2& q) {
        if (std::abs(q.x()) <= tol) axisY.push_back(q.y());
    };
    for (auto c : mergePieces(*sec)) {
        if (c.kind == C2::Line) {
            const bool in1 = c.p1.x() >= -tol, in2 = c.p2.x() >= -tol;
            if (!in1 && !in2) continue;
            if (in1 != in2) {
                const Point2 q = c.p1 + (c.p2 - c.p1) * (c.p1.x() / (c.p1.x() - c.p2.x()));
                (in1 ? c.p2 : c.p1) = Point2(0, q.y());
            }
            if (std::abs(c.p1.x()) <= tol) c.p1.x() = 0;
            if (std::abs(c.p2.x()) <= tol) c.p2.x() = 0;
            if ((c.p2 - c.p1).norm() <= tol) continue;
            if (c.p1.x() == 0 && c.p2.x() == 0) continue;
            onAxis(c.p1), onAxis(c.p2);
            half.push_back(c);
        } else if (c.kind == C2::Spline) {
            if (c.p1.x() < -tol || c.p2.x() < -tol) continue;
            onAxis(c.p1), onAxis(c.p2);
            half.push_back(c);
        } else if (c.kind == C2::Circle || c.kind == C2::Arc) {
            if (std::abs(c.center.x()) <= tol) {
                const double r = c.radius;
                auto ang = [&](const Point2& q) { return std::atan2(q.y() - c.center.y(), q.x() - c.center.x()); };
                double s0 = -PI / 2, s1 = PI / 2;
                if (c.kind == C2::Arc) {
                    double as = ang(c.start), ae = ang(c.end);
                    if (ae <= as) ae += 2 * PI;
                    bool found = false;
                    for (double sh : {-2 * PI, 0.0, 2 * PI}) {
                        const double lo = std::max(as, -PI / 2 + sh), hi = std::min(ae, PI / 2 + sh);
                        if (hi - lo > 1e-9) s0 = lo - sh, s1 = hi - sh, found = true;
                    }
                    if (!found) continue;
                }
                c.kind = C2::Arc;
                c.center.x() = 0;
                c.start = c.center + r * Point2(std::cos(s0), std::sin(s0));
                c.end = c.center + r * Point2(std::cos(s1), std::sin(s1));
                if (std::abs(c.start.x()) <= tol) c.start.x() = 0;
                if (std::abs(c.end.x()) <= tol) c.end.x() = 0;
                onAxis(c.start), onAxis(c.end);
                half.push_back(c);
            } else if (c.center.x() > 0) {
                half.push_back(c);
            }
        }
    }
    std::sort(axisY.begin(), axisY.end());
    std::vector<double> ys;
    for (double y : axisY)
        if (ys.empty() || std::abs(y - ys.back()) > tol) ys.push_back(y);
    if (ys.size() % 2) return std::nullopt;
    for (size_t i = 0; i + 1 < ys.size(); i += 2) {
        kernel::Curve2 l;
        l.kind = C2::Line;
        l.p1 = Point2(0, ys[i]);
        l.p2 = Point2(0, ys[i + 1]);
        half.push_back(l);
    }
    if (half.empty()) return std::nullopt;
    return half;
}

std::optional<kernel::Profile> profileFromCurves(const Plane& p, const Curves& curves) {
    auto seg = [&](kernel::Loop3& loop, const kernel::Curve2& c, bool rev, int& n) {
        kernel::Segment3 sg;
        sg.id = "r" + std::to_string(++n);
        sg.reversed = rev;
        if (c.kind == C2::Line) {
            sg.kind = kernel::Segment3::Kind::Line;
            sg.p1 = p.toWorld(c.p1), sg.p2 = p.toWorld(c.p2);
        } else if (c.kind == C2::Spline) {
            sg.kind = kernel::Segment3::Kind::Spline;
            for (const auto& q : c.spline.poles) sg.poles.push_back(p.toWorld(q));
            sg.weights = c.spline.weights, sg.knots = c.spline.knots, sg.mults = c.spline.mults, sg.degree = c.spline.degree;
        } else if (c.kind == C2::Ellipse) {
            sg.kind = kernel::Segment3::Kind::Ellipse;
            sg.center = p.toWorld(c.center), sg.radius = c.radius, sg.minorRadius = c.minor;
            sg.xDir = (std::cos(c.angle) * p.x + std::sin(c.angle) * p.y).normalized();
        } else {
            sg.kind = c.kind == C2::Arc ? kernel::Segment3::Kind::Arc : kernel::Segment3::Kind::Circle;
            sg.center = p.toWorld(c.center), sg.radius = c.radius;
            sg.start = p.toWorld(c.start), sg.end = p.toWorld(c.end);
        }
        loop.segments.push_back(sg);
    };
    auto ends = [](const kernel::Curve2& c) { return c.kind == C2::Arc ? std::make_pair(c.start, c.end) : std::make_pair(c.p1, c.p2); };
    const double tol = REC_LIN_TOL * 100;
    std::vector<bool> used(curves.size(), false);
    std::vector<kernel::Loop3> loops;
    std::vector<double> sizes;
    int n = 0;
    for (size_t i = 0; i < curves.size(); ++i) {
        const auto& c0 = curves[i];
        if (used[i]) continue;
        if (c0.kind != C2::Line && c0.kind != C2::Arc && c0.kind != C2::Circle && c0.kind != C2::Spline && c0.kind != C2::Ellipse) return std::nullopt;
        used[i] = true;
        kernel::Loop3 loop;
        Eigen::AlignedBox2d box;
        auto grow = [&](const kernel::Curve2& c) {
            if (c.kind == C2::Line) box.extend(c.p1), box.extend(c.p2);
            else if (c.kind == C2::Spline) for (const auto& q : c.spline.poles) box.extend(q);
            else box.extend(Point2(c.center + Point2(c.radius, c.radius))), box.extend(Point2(c.center - Point2(c.radius, c.radius)));
        };
        grow(c0);
        seg(loop, c0, false, n);
        if (c0.kind != C2::Circle && c0.kind != C2::Ellipse) {
            const Point2 first = ends(c0).first;
            Point2 cur = ends(c0).second;
            while ((cur - first).norm() > tol) {
                bool found = false;
                for (size_t j = 0; j < curves.size() && !found; ++j) {
                    if (used[j] || curves[j].kind == C2::Circle || curves[j].kind == C2::Ellipse) continue;
                    if (curves[j].kind != C2::Line && curves[j].kind != C2::Arc && curves[j].kind != C2::Spline) return std::nullopt;
                    const auto [a, b] = ends(curves[j]);
                    if ((a - cur).norm() <= tol) used[j] = found = true, seg(loop, curves[j], false, n), grow(curves[j]), cur = b;
                    else if ((b - cur).norm() <= tol) used[j] = found = true, seg(loop, curves[j], true, n), grow(curves[j]), cur = a;
                }
                if (!found) return std::nullopt;
            }
        }
        loops.push_back(std::move(loop));
        sizes.push_back(box.sizes().prod());
    }
    if (loops.empty()) return std::nullopt;
    size_t outer = 0;
    for (size_t i = 1; i < loops.size(); ++i)
        if (sizes[i] > sizes[outer]) outer = i;
    kernel::Profile pr;
    pr.plane = p;
    pr.outer = loops[outer];
    for (size_t i = 0; i < loops.size(); ++i)
        if (i != outer) pr.holes.push_back(loops[i]);
    return pr;
}

std::optional<kernel::Shape> revolveSolid(const kernel::Kernel& k, const Plane& p, const Curves& curves, const Point3& origin,
                                          const Vec3& dir) {
    auto pr = profileFromCurves(p, curves);
    if (!pr || !pr->holes.empty()) return std::nullopt;
    auto r = kernel::build(k).revolve(*pr, kernel::Axis{origin, dir.normalized()}, kernel::RevolveExtent{});
    if (!r || kernel::topology(k).counts(r->shape).solids != 1) return std::nullopt;
    return r->shape;
}

namespace {

std::optional<std::vector<kernel::Profile>> sideBySide(const kernel::Profile& pr) {
    std::vector<kernel::Loop3> loops{pr.outer};
    loops.insert(loops.end(), pr.holes.begin(), pr.holes.end());
    if (loops.size() < 2) return std::nullopt;
    std::vector<kernel::Profile> out;
    for (const auto& l : loops) {
        kernel::Profile one;
        one.plane = pr.plane;
        one.outer = l;
        if (!kernel::validateProfile(one)) return std::nullopt;
        out.push_back(std::move(one));
    }
    for (size_t i = 0; i < loops.size(); ++i)
        for (size_t j = 0; j < loops.size(); ++j) {
            if (i == j) continue;
            kernel::Profile nested = out[i];
            nested.holes = {loops[j]};
            if (kernel::validateProfile(nested)) return std::nullopt;
        }
    return out;
}

std::optional<kernel::Shape> applyProfile(const kernel::Kernel& k, const kernel::Shape& body, const Op& op, const kernel::Profile& profile);

}

std::optional<kernel::Shape> applyOp(const kernel::Kernel& k, const kernel::Shape& body, const Op& op) {
    auto pr = profileFromCurves(op.plane, op.curves);
    if (!pr) return std::nullopt;
    if (!kernel::validateProfile(*pr)) {
        if (op.kind != Op::Kind::Extrude) return std::nullopt;
        auto parts = sideBySide(*pr);
        if (!parts) return std::nullopt;
        kernel::Shape cur = body;
        for (const auto& part : *parts) {
            auto r = applyProfile(k, cur, op, part);
            if (!r) return std::nullopt;
            cur = *r;
        }
        return cur;
    }
    return applyProfile(k, body, op, *pr);
}

namespace {
std::optional<kernel::Shape> applyProfile(const kernel::Kernel& k, const kernel::Shape& body, const Op& op, const kernel::Profile& profile) {
    const kernel::Profile* pr = &profile;
    Result<kernel::OpResult> tool = Error("KERNEL_INVALID_ARGUMENT");
    if (op.kind == Op::Kind::Revolve) {
        kernel::RevolveExtent ext;
        if (op.sector > 0) ext.kind = kernel::RevolveExtent::Kind::Symmetric, ext.value = op.sector;
        tool = kernel::build(k).revolve(*pr, kernel::Axis{op.axisOrigin, op.axisDir.normalized()}, ext);
    } else if (op.kind == Op::Kind::Extrude) {
        kernel::Extent ext{kernel::Extent::Kind::Blind, op.depth, {}};
        if (op.both || op.through) {
            const auto mp = kernel::mass(k).massProperties(body);
            const double reach = (mp.centroid - op.plane.origin).norm() + std::sqrt(mp.area) * 4 + 10;
            if (op.both) ext = kernel::Extent{kernel::Extent::Kind::Symmetric, reach * 4, {}};
            else ext.depth = reach * 2;
        }
        tool = kernel::build(k).extrude(*pr, ext, op.reverse);
    } else if (op.kind == Op::Kind::Sweep) {
        std::vector<kernel::PathSegment> path;
        for (size_t i = 0; i + 2 < op.points.size() && i / 3 < op.normals.size(); i += 3) {
            kernel::PathSegment seg;
            seg.id = "p" + std::to_string(path.size() + 1);
            seg.a = op.points[i];
            seg.b = op.points[i + 1];
            if (!op.normals[i / 3].isZero()) {
                seg.arc = true;
                seg.center = op.points[i + 2];
                seg.axis = op.normals[i / 3];
            }
            path.push_back(seg);
        }
        if (op.curves2.empty() && op.points.empty()) {
            kernel::PathSegment seg;
            seg.id = "p1";
            seg.a = op.plane.origin;
            seg.b = op.plane.origin + op.depth * op.axisDir.normalized();
            path.push_back(seg);
        }
        Point3 at = op.plane2.origin;
        for (const auto& c : op.curves2) {
            kernel::PathSegment seg;
            seg.id = "p" + std::to_string(path.size() + 1);
            const Point3 a = op.plane2.toWorld(c.kind == kernel::Curve2::Kind::Arc ? c.start : c.p1);
            const Point3 b = op.plane2.toWorld(c.kind == kernel::Curve2::Kind::Arc ? c.end : c.p2);
            const bool fwd = (a - at).norm() <= (b - at).norm();
            seg.a = fwd ? a : b;
            seg.b = fwd ? b : a;
            if (c.kind == kernel::Curve2::Kind::Arc) {
                seg.arc = true;
                seg.center = op.plane2.toWorld(c.center);
                seg.axis = fwd ? op.plane2.normal : Vec3(-op.plane2.normal);
            }
            path.push_back(seg);
            at = seg.b;
        }
        tool = kernel::build(k).pipeSweep(*pr, path);
    } else {
        return std::nullopt;
    }
    if (!tool) return std::nullopt;
    if (body.null()) return tool->shape;
    auto r = kernel::booleans(k).boolean(op.cut ? kernel::BoolKind::Subtract : kernel::BoolKind::Union, body, tool->shape);
    if (!r) return std::nullopt;
    return r->shape;
}
}

namespace {

std::optional<Op> revolveOp(const kernel::Kernel& k, const Topo& t) {
    Point3 o = Point3::Zero();
    Vec3 a = Vec3::Zero();
    bool any = false;
    for (int f = 0; f < t.faces() && !any; ++f)
        if (t.surf[size_t(f)].kind != SK::Cone) any = revolutionAxis(t.surf[size_t(f)], o, a);
    for (int f = 0; f < t.faces() && !any; ++f) any = revolutionAxis(t.surf[size_t(f)], o, a);
    if (!any && t.faces() == 1 && t.surf[0].kind == SK::Sphere) o = t.surf[0].point, a = Vec3::UnitY(), any = true;
    if (!any) return std::nullopt;
    a = canonicalAxis(a);
    std::vector<int> sides;
    for (int f = 0; f < t.faces(); ++f) {
        const auto& si = t.surf[size_t(f)];
        Point3 o2;
        Vec3 a2;
        if (si.kind == SK::Plane) {
            if (perpendicular(si.dir, a) && distToLine(si.point, o, a) <= axisTol()) sides.push_back(f);
            else if (!parallel(si.dir, a)) return std::nullopt;
        } else if (si.kind == SK::Sphere) {
            if (distToLine(si.point, o, a) > axisTol()) return std::nullopt;
        } else if (si.kind == SK::Cone) {
            if (!coneOnAxis(o, a, si.point, si.dir)) return std::nullopt;
        } else if (revolutionAxis(si, o2, a2)) {
            if (!coaxial(o, a, o2, a2)) return std::nullopt;
        } else {
            return std::nullopt;
        }
    }
    const Point3 oAxis = o - o.dot(a) * a;
    Vec3 e = Vec3::UnitX();
    double best = 2;
    for (const Vec3& c : {Vec3(Vec3::UnitX()), Vec3(Vec3::UnitY()), Vec3(Vec3::UnitZ())})
        if (std::abs(c.dot(a)) < best - 1e-12) best = std::abs(c.dot(a)), e = c;
    Plane p;
    p.origin = oAxis;
    p.y = a;
    p.x = (e - e.dot(a) * a).normalized();
    double sector = 0;
    if (!sides.empty()) {
        for (int f = 0; f < t.faces(); ++f) {
            if (std::find(sides.begin(), sides.end(), f) != sides.end()) continue;
            bool reaches = false;
            for (int le : t.faceLE[size_t(f)]) reaches = reaches || std::find(sides.begin(), sides.end(), t.other(le, f)) != sides.end();
            if (!reaches) return std::nullopt;
        }
        std::vector<std::pair<Vec3, Vec3>> ends;
        for (int f : sides) {
            const Point3 c = kernel::geometry(t.k).closestPointOnFace(t.s, f, kernel::measure(t.k).faceCentroid(t.s, f));
            const Vec3 r = (c - oAxis) - (c - oAxis).dot(a) * a;
            if (r.norm() < REC_LIN_TOL) return std::nullopt;
            const Vec3 x = r.normalized();
            bool seen = false;
            for (const auto& q : ends) seen = seen || (q.first - x).norm() <= 1e-6;
            if (!seen) ends.push_back({x, kernel::geometry(t.k).faceNormalAt(t.s, f, c).normalized()});
        }
        if (ends.size() != 2) return std::nullopt;
        if (ends[0].second.dot(a.cross(ends[0].first)) > 0) std::swap(ends[0], ends[1]);
        double th = std::atan2(a.dot(ends[0].first.cross(ends[1].first)), ends[0].first.dot(ends[1].first));
        if (th <= 0) th += 2 * PI;
        sector = th;
        p.x = rotateAbout(ends[0].first, a, th / 2).normalized();
    }
    p.normal = p.x.cross(p.y).normalized();
    auto half = halfProfile(k, t.s, p);
    if (!half) return std::nullopt;
    Op op;
    op.kind = Op::Kind::Revolve;
    op.plane = p;
    op.curves = *half;
    op.axisOrigin = oAxis;
    op.axisDir = a;
    op.sector = sector;
    return op;
}

}

std::optional<Op> revolveBase(const kernel::Kernel& k, const kernel::Shape& s) {
    Topo t(k, s);
    return revolveOp(k, t);
}

std::vector<Op> decomposeBase(const kernel::Kernel& k, const kernel::Shape& core, std::string& kind, std::vector<Note>& notes, bool simple) {
    kind = "none";
    Topo t(k, core);
    const auto dirs = candidateDirs(t);
    std::vector<double> lv;
    if (simple) {
        for (const auto& d : dirs) {
            if (levelsFor(t, d, lv) && lv.size() == 2) {
                auto c = sectionAt(k, core, planeFrom(((lv[0] + lv[1]) / 2) * d, d));
                if (!c) c = capOutline(k, t, d, lv[0], planeFrom(lv[0] * d, d));
                if (!c) continue;
                kind = "extrude";
                return {extrudeOp(planeFrom(lv[0] * d, d), *c, lv[1] - lv[0], false, false)};
            }
            std::vector<int> tilted;
            if (levelsFor(t, d, lv, &tilted))
                if (auto ops = draftExtrude(k, t, d, lv, tilted)) {
                    kind = "extrude";
                    return *ops;
                }
        }
        if (auto r = revolveOp(k, t)) {
            kind = "revolve";
            return {*r};
        }
        if (auto r = obliqueSweep(k, t)) {
            kind = "sweep";
            return {*r};
        }
        if (auto r = pipeSweepOp(k, t)) {
            kind = "sweep";
            return {*r};
        }
        return {};
    }
    std::optional<Vec3> bestD;
    std::vector<double> bestLv;
    for (const auto& d : dirs)
        if (levelsFor(t, d, lv) && (!bestD || lv.size() < bestLv.size())) bestD = d, bestLv = lv;
    if (bestD)
        if (auto ops = slabs(k, t, *bestD, bestLv)) {
            kind = "extrude";
            return *ops;
        }
    std::vector<int> all;
    for (int f = 0; f < t.faces(); ++f) all.push_back(f);
    notes.push_back({"base", "core not decomposed", facePoints(k, core, all)});
    return {};
}

}
