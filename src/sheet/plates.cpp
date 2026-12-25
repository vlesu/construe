// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sheet/sheet.h"
#include "sheet/topo_internal.h"

#include "base_geom/spline.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_projection.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_topology.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace construe::sheet {

using namespace detail;

namespace {

Error platesError(const char* detail) { return Error("SHEET_PLATES").with("detail", std::string(detail)); }

Point2 samplePoint(const Loop& l) { return l[0].kind == Seg::Kind::Circle ? Point2(l[0].c + Vec2(l[0].r, 0)) : startOf(l[0]); }
bool loopInside(const Loop& inner, const Loop& outer) {
    Region r;
    r.outer = outer;
    return insideRegion(r, samplePoint(inner), 0);
}
constexpr double PLATES_FLAT_TOL = 1e-3;
double absArea(const Loop& l) {
    if (l.size() == 1 && l[0].kind == Seg::Kind::Circle) return std::numbers::pi * l[0].r * l[0].r;
    auto cross = [](const Point2& p, const Point2& q) { return p.x() * q.y() - q.x() * p.y(); };
    double A = 0;
    for (const auto& g : l) {
        if (g.kind == Seg::Kind::Spline) {
            const spline::Flat fl = spline::expand(g.curve);
            std::vector<Point2> q;
            for (double t : spline::flattenParams(fl, PLATES_FLAT_TOL)) q.push_back(spline::eval(fl, t));
            if (g.rev) std::reverse(q.begin(), q.end());
            for (size_t i = 0; i + 1 < q.size(); ++i) A += cross(q[i], q[i + 1]) / 2;
            continue;
        }
        A += cross(startOf(g), endOf(g)) / 2;
        if (g.kind == Seg::Kind::Arc) {
            const double a0 = std::atan2(g.a.y() - g.c.y(), g.a.x() - g.c.x());
            double th = std::atan2(g.b.y() - g.c.y(), g.b.x() - g.c.x()) - a0;
            while (th <= 0) th += 2 * std::numbers::pi;
            const double seg = g.r * g.r / 2 * (th - std::sin(th));
            A += g.rev ? -seg : seg;
        }
    }
    return std::abs(A);
}

std::pair<double, double> loopKey(const Loop& l) {
    const Point2 p = samplePoint(l);
    return {std::round(p.x() / SHEET_REC_TOL), std::round(p.y() / SHEET_REC_TOL)};
}

struct Frame {
    Vec3 x, y, z;
    Point3 o;
};
Frame frameOf(const Plane& pl) {
    Frame f;
    f.z = pl.normal.normalized();
    f.x = pl.x - pl.x.dot(f.z) * f.z;
    if (f.x.norm() < 1e-9) f.x = f.z.unitOrthogonal();
    f.x.normalize();
    f.y = f.z.cross(f.x);
    f.o = pl.origin;
    return f;
}

Result<std::vector<Region>> sectionRegions(const kernel::Kernel& k, const kernel::Shape& S, const Plane& P) {
    auto cs = kernel::projection(k).planeSection(S, P, true);
    if (!cs) return cs.error();
    std::vector<Seg> segs;
    for (const auto& c : *cs) {
        Seg s;
        switch (c.kind) {
            case kernel::Curve2::Kind::Line: s.kind = Seg::Kind::Line, s.a = c.p1, s.b = c.p2; break;
            case kernel::Curve2::Kind::Arc: s.kind = Seg::Kind::Arc, s.a = c.start, s.b = c.end, s.c = c.center, s.r = c.radius; break;
            case kernel::Curve2::Kind::Circle: s.kind = Seg::Kind::Circle, s.c = c.center, s.r = c.radius; break;
            case kernel::Curve2::Kind::Spline: s.kind = Seg::Kind::Spline, s.a = c.p1, s.b = c.p2, s.curve = c.spline; break;
            default: continue;
        }
        segs.push_back(s);
    }
    std::vector<Region> regions;
    if (segs.empty()) return regions;
    auto loops = chainLoops(segs);
    if (!loops) return platesError("section");
    for (auto& l : *loops) normalizeLoop(l);
    const size_t nl = loops->size();
    std::vector<int> depth(nl, 0);
    for (size_t i = 0; i < nl; ++i)
        for (size_t j = 0; j < nl; ++j)
            if (i != j && absArea((*loops)[j]) > absArea((*loops)[i]) && loopInside((*loops)[i], (*loops)[j])) ++depth[i];
    std::vector<size_t> outerOf(nl, size_t(-1));
    for (size_t i = 0; i < nl; ++i)
        if (depth[i] % 2 == 0) outerOf[i] = regions.size(), regions.push_back({(*loops)[i], {}});
    for (size_t i = 0; i < nl; ++i) {
        if (depth[i] % 2 == 0) continue;
        size_t best = size_t(-1);
        for (size_t j = 0; j < nl; ++j)
            if (depth[j] == depth[i] - 1 && loopInside((*loops)[i], (*loops)[j]) &&
                (best == size_t(-1) || absArea((*loops)[j]) < absArea((*loops)[best])))
                best = j;
        if (best != size_t(-1)) regions[outerOf[best]].holes.push_back((*loops)[i]);
    }
    std::sort(regions.begin(), regions.end(), [&](const Region& a, const Region& b) { return loopKey(a.outer) < loopKey(b.outer); });
    for (auto& r : regions) std::sort(r.holes.begin(), r.holes.end(), [&](const Loop& a, const Loop& b) { return loopKey(a) < loopKey(b); });
    return regions;
}

bool sameLoop(const Loop& a, const Loop& b) {
    if (a.size() != b.size()) return false;
    auto near = [](const Point2& p, const Point2& q) { return (p - q).norm() <= SHEET_REC_TOL; };
    auto same = [&](const Seg& s, const Seg& t) {
        if (s.kind != t.kind || s.kind == Seg::Kind::Spline) return false;
        if (s.kind == Seg::Kind::Line) return (near(s.a, t.a) && near(s.b, t.b)) || (near(s.a, t.b) && near(s.b, t.a));
        if (!near(s.c, t.c) || std::abs(s.r - t.r) > SHEET_REC_TOL) return false;
        return s.kind == Seg::Kind::Circle || (near(s.a, t.a) && near(s.b, t.b));
    };
    std::vector<bool> used(b.size(), false);
    for (const auto& s : a) {
        bool found = false;
        for (size_t j = 0; j < b.size() && !found; ++j)
            if (!used[j] && same(s, b[j])) used[j] = found = true;
        if (!found) return false;
    }
    return true;
}

PlatePart plateOf(Region r, const Frame& f, double z0, double T, std::string key, int layer) {
    int seg = 0;
    for (auto& s : r.outer) s.label = "s" + std::to_string(++seg);
    for (auto& h : r.holes)
        for (auto& s : h) s.label = "s" + std::to_string(++seg);
    PlatePart part;
    part.layer = layer;
    part.key = std::move(key);
    part.area = absArea(r.outer);
    for (const auto& h : r.holes) part.area -= absArea(h);
    Model& m = part.model;
    m.params.thickness = T;
    m.root = Transform3::Identity();
    m.root.linear().col(0) = f.x, m.root.linear().col(1) = f.y, m.root.linear().col(2) = f.z;
    m.root.translation() = f.o + z0 * f.z;
    Piece w;
    w.kind = Piece::Kind::Wall;
    w.region = std::move(r);
    w.faceA = "a", w.faceB = "b";
    m.pieces.push_back(std::move(w));
    return part;
}

bool sameRegions(const std::vector<Region>& a, const std::vector<Region>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].holes.size() != b[i].holes.size() || !sameLoop(a[i].outer, b[i].outer)) return false;
        for (size_t j = 0; j < a[i].holes.size(); ++j)
            if (!sameLoop(a[i].holes[j], b[i].holes[j])) return false;
    }
    return true;
}

void flattenArcs(Loop& l) {
    for (auto& g : l) {
        if (g.kind != Seg::Kind::Arc) continue;
        const double a0 = std::atan2(g.a.y() - g.c.y(), g.a.x() - g.c.x()), a1 = std::atan2(g.b.y() - g.c.y(), g.b.x() - g.c.x());
        const double sweep = std::fmod(a1 - a0 + 4 * std::numbers::pi, 2 * std::numbers::pi);
        if (!(sweep < std::numbers::pi)) continue;
        const double chord = (g.b - g.a).norm();
        const double sag = g.r - std::sqrt(std::max(0.0, g.r * g.r - chord * chord / 4));
        if (sag <= PLATES_FLAT_TOL) g.kind = Seg::Kind::Line, g.c = Point2(0, 0), g.r = 0;
    }
}

constexpr double PLATES_SLICE_INSET = 1e-6;

Result<std::vector<Region>> slabRegions(const kernel::Kernel& k, const kernel::Shape& S, const Frame& pf, double z0, double z1,
                                        double lo, double hi, PlateContour contour, const Cancel* cancel) {
    auto sectionAt = [&](double z) {
        Plane P;
        P.origin = pf.o + z * pf.z, P.x = pf.x, P.y = pf.y, P.normal = pf.z;
        return sectionRegions(k, S, P);
    };
    const double a = std::max(z0, lo) + PLATES_SLICE_INSET, b = std::min(z1, hi) - PLATES_SLICE_INSET;
    if (contour == PlateContour::Middle || !(a < b)) return sectionAt((z0 + z1) / 2);
    std::vector<std::vector<Region>> sets;
    for (double z : {a, (a + b) / 2, b}) {
        auto rs = sectionAt(z);
        if (!rs) return rs.error();
        sets.push_back(std::move(*rs));
    }
    if (sameRegions(sets[0], sets[1]) && sameRegions(sets[1], sets[2])) return std::move(sets[1]);
    const bool largest = contour == PlateContour::Largest;
    if (!largest && std::any_of(sets.begin(), sets.end(), [](const auto& rs) { return rs.empty(); })) return std::vector<Region>{};
    auto prism = [&](const std::vector<Region>& rs) -> Result<std::optional<kernel::Shape>> {
        std::optional<kernel::Shape> out;
        for (Region r : rs) {
            flattenArcs(r.outer);
            for (auto& h : r.holes) flattenArcs(h);
            const PlatePart part = plateOf(std::move(r), pf, z0, z1 - z0, "", 0);
            auto built = buildPieces(k, part.model, false, nullptr, cancel);
            if (!built) return built.error();
            for (const auto& bp : *built) {
                if (!out) {
                    out = bp.shape;
                    continue;
                }
                auto u = kernel::booleans(k).boolean(kernel::BoolKind::Union, *out, bp.shape, cancel);
                if (!u) return u.error();
                out = u->shape;
            }
        }
        return out;
    };
    std::optional<kernel::Shape> acc;
    for (const auto& rs : sets) {
        auto pr = prism(rs);
        if (!pr) return pr.error();
        if (!*pr) continue;
        if (!acc) {
            acc = **pr;
            continue;
        }
        auto r = kernel::booleans(k).boolean(largest ? kernel::BoolKind::Union : kernel::BoolKind::Intersect, *acc, **pr, cancel);
        if (!r) return r.error();
        acc = r->shape;
    }
    if (!acc) return std::vector<Region>{};
    Plane P;
    P.origin = pf.o + (z0 + z1) / 2 * pf.z, P.x = pf.x, P.y = pf.y, P.normal = pf.z;
    return sectionRegions(k, *acc, P);
}

constexpr double PLATES_ARC_STEP = std::numbers::pi / 720;
std::vector<Point2> polyline(const Loop& l) {
    std::vector<Point2> pts;
    for (const auto& s : l) {
        std::vector<Point2> q;
        if (s.kind == Seg::Kind::Line) q = {s.a, s.b};
        else if (s.kind == Seg::Kind::Circle || s.kind == Seg::Kind::Arc) {
            double a0 = 0, sweep = 2 * std::numbers::pi;
            if (s.kind == Seg::Kind::Arc) {
                a0 = std::atan2(s.a.y() - s.c.y(), s.a.x() - s.c.x());
                const double a1 = std::atan2(s.b.y() - s.c.y(), s.b.x() - s.c.x());
                sweep = std::fmod(a1 - a0 + 4 * std::numbers::pi, 2 * std::numbers::pi);
                if (sweep <= 1e-12) sweep = 2 * std::numbers::pi;
            }
            const int n = std::max(1, int(std::ceil(sweep / PLATES_ARC_STEP)));
            for (int i = 0; i <= n; ++i) {
                const double t = a0 + sweep * i / n;
                q.push_back(s.c + s.r * Vec2(std::cos(t), std::sin(t)));
            }
        } else {
            const spline::Flat fl = spline::expand(s.curve);
            for (double t : spline::flattenParams(fl, PLATES_FLAT_TOL)) q.push_back(spline::eval(fl, t));
        }
        if (s.rev) std::reverse(q.begin(), q.end());
        pts.insert(pts.end(), q.begin(), q.end());
    }
    return pts;
}

std::vector<std::pair<double, double>> lineIntervals(const Region& r, double c) {
    std::vector<double> vs;
    auto add = [&](const Loop& l) {
        const auto p = polyline(l);
        for (size_t i = 0; i + 1 < p.size(); ++i) {
            const Point2 &a = p[i], &b = p[i + 1];
            if ((a.x() <= c) != (b.x() <= c)) vs.push_back(a.y() + (b.y() - a.y()) * (c - a.x()) / (b.x() - a.x()));
        }
    };
    add(r.outer);
    for (const auto& h : r.holes) add(h);
    std::sort(vs.begin(), vs.end());
    std::vector<std::pair<double, double>> out;
    for (size_t i = 0; i + 1 < vs.size(); i += 2) out.push_back({vs[i], vs[i + 1]});
    return out;
}

Loop rectLoop(double u0, double u1, double v0, double v1, const std::string& label) {
    const Point2 p[4] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
    Loop l;
    for (int i = 0; i < 4; ++i) {
        Seg s;
        s.kind = Seg::Kind::Line, s.a = p[i], s.b = p[(i + 1) % 4], s.label = label + "s" + std::to_string(i + 1);
        l.push_back(s);
    }
    return l;
}

Result<PlatesLayout> waffle(const kernel::Kernel& k, const kernel::Shape& S, const PlatesParams& prm, const Frame& f, const BBox3& box,
                            const Cancel* cancel) {
    const double T = prm.thickness, pitch = prm.waffle->pitch, gap = prm.waffle->gap, eps = SHEET_REC_TOL;
    if (!(pitch > T + gap) || !std::isfinite(pitch)) return platesError("pitch");
    if (!(gap >= 0) || !std::isfinite(gap)) return platesError("gap");
    auto positions = [&](double lo, double hi) {
        std::vector<double> ps;
        if (prm.start == PlateStart::Center) {
            const int n = hi - lo <= T ? 1 : int(std::floor((hi - lo - T) / pitch + eps / pitch)) + 1;
            for (int i = 0; i < n; ++i) ps.push_back((lo + hi) / 2 + (i - (n - 1) / 2.0) * pitch);
        } else {
            for (int i = int(std::ceil((lo + T / 2 - eps) / pitch)); i * pitch <= hi - T / 2 + eps; ++i) ps.push_back(i * pitch);
        }
        return ps;
    };
    const Frame fx = f;
    Frame fy;
    fy.x = -f.z, fy.y = f.y, fy.z = f.x, fy.o = f.o;
    struct Plate {
        Region region;
        double pos;
        int set, index, area;
        std::vector<Loop> slots;
    };
    std::vector<Plate> plates;
    for (int set = 0; set < 2; ++set) {
        const Frame& pf = set == 0 ? fx : fy;
        const auto ps = set == 0 ? positions(box.min().z(), box.max().z()) : positions(box.min().x(), box.max().x());
        int index = 0;
        for (double pos : ps) {
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            ++index;
            const double lo = set == 0 ? box.min().z() : box.min().x(), hi = set == 0 ? box.max().z() : box.max().x();
            auto rs = slabRegions(k, S, pf, pos - T / 2, pos + T / 2, lo, hi, prm.contour, cancel);
            if (!rs) return rs.error();
            int area = 0;
            for (auto& r : *rs) plates.push_back({std::move(r), pos, set, index, ++area, {}});
        }
    }
    const double w = T + gap;
    for (size_t i = 0; i < plates.size(); ++i) {
        if (plates[i].set != 0) continue;
        for (size_t j = 0; j < plates.size(); ++j) {
            if (plates[j].set != 1) continue;
            Plate &A = plates[i], &B = plates[j];
            const auto ia = lineIntervals(A.region, B.pos), ib = lineIntervals(B.region, -A.pos);
            for (const auto& [a0, a1] : ia)
                for (const auto& [b0, b1] : ib) {
                    const double lo = std::max(a0, b0), hi = std::min(a1, b1);
                    if (hi - lo <= eps) continue;
                    const double mid = (lo + hi) / 2;
                    A.slots.push_back(rectLoop(B.pos - w / 2, B.pos + w / 2, mid, hi + T, "t" + std::to_string(A.slots.size() + 1)));
                    B.slots.push_back(rectLoop(-A.pos - w / 2, -A.pos + w / 2, lo - T, mid, "t" + std::to_string(B.slots.size() + 1)));
                }
        }
    }
    PlatesLayout out;
    out.thickness = T;
    out.x = f.x, out.y = f.y, out.z = f.z, out.origin = f.o;
    for (auto& pl : plates) {
        const Frame& pf = pl.set == 0 ? fx : fy;
        const std::string key = std::string(pl.set == 0 ? "X" : "Y") + std::to_string(pl.index) + "." + std::to_string(pl.area);
        PlatePart part = plateOf(std::move(pl.region), pf, pl.pos - T / 2, T, key, pl.index);
        part.slotCount = int(pl.slots.size());
        for (auto& sl : pl.slots) {
            PieceOp op;
            op.kind = PieceOp::Kind::Subtract;
            op.region.outer = std::move(sl);
            part.model.pieces.front().ops.push_back(std::move(op));
        }
        out.parts.push_back(std::move(part));
    }
    out.layers = 0;
    if (out.parts.empty()) return platesError("empty");
    return out;
}

}

Result<std::vector<TabSlotWall>> solidWalls(const kernel::Kernel& k, const kernel::Shape& S) {
    std::vector<TabSlotWall> out;
    const int nf = kernel::topology(k).counts(S).faces;
    struct Flat {
        int face;
        Point3 p;
        Vec3 n;
    };
    std::vector<Flat> planes;
    for (int f = 0; f < nf; ++f) {
        const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(S, f);
        if (si.kind != kernel::SurfaceInfo::Kind::Plane) continue;
        planes.push_back({f, si.point, kernel::geometry(k).faceNormalAt(S, f, si.point).normalized()});
    }
    for (size_t i = 0; i < planes.size(); ++i)
        for (size_t j = i + 1; j < planes.size(); ++j) {
            const Flat& F = planes[i];
            const Flat& G = planes[j];
            if (F.n.dot(G.n) > -1 + SHEET_REC_ANGLE) continue;
            const Vec3 z = -F.n;
            const double T = (G.p - F.p).dot(z);
            if (!(T > SHEET_REC_TOL)) continue;
            Vec3 x = Vec3::UnitX();
            for (const Vec3& a : {Vec3::UnitY(), Vec3::UnitZ()})
                if (std::abs(a.dot(z)) < std::abs(x.dot(z)) - 1e-12) x = a;
            x = (x - x.dot(z) * z).normalized();
            const Vec3 y = z.cross(x);
            const Point3 o = F.p.dot(z) * z;
            Plane mid;
            mid.origin = o + (T / 2) * z;
            mid.x = x, mid.y = y, mid.normal = z;
            auto regions = sectionRegions(k, S, mid);
            if (!regions) return regions.error();
            for (auto& r : *regions) {
                double area = absArea(r.outer);
                for (const auto& h : r.holes) area -= absArea(h);
                if (!(area > T * T)) continue;
                int seg = 0;
                for (auto& sg : r.outer) sg.label = "s" + std::to_string(++seg);
                for (auto& h : r.holes)
                    for (auto& sg : h) sg.label = "s" + std::to_string(++seg);
                TabSlotWall w;
                w.piece.kind = Piece::Kind::Wall;
                w.piece.region = std::move(r);
                w.piece.faceA = "a", w.piece.faceB = "b";
                w.fold = Transform3::Identity();
                w.fold.linear().col(0) = x, w.fold.linear().col(1) = y, w.fold.linear().col(2) = z;
                w.fold.translation() = o;
                w.thickness = T;
                w.index = int(out.size());
                w.face = F.face;
                out.push_back(std::move(w));
            }
        }
    return out;
}

Result<Built> regionPrism(const kernel::Kernel& k, const Region& r, const Transform3& fold, double T, const std::string& faceA,
                          const std::string& faceB, const BooleanBases& boolBases, const Cancel* cancel) {
    Model m;
    m.params.thickness = T;
    m.params.radius = T;
    m.root = fold;
    Piece w;
    w.kind = Piece::Kind::Wall;
    w.region = r;
    w.faceA = faceA, w.faceB = faceB;
    m.pieces.push_back(std::move(w));
    auto built = buildPieces(k, m, false, boolBases, cancel);
    if (!built) return built.error();
    if (built->size() != 1) return Error("SHEET_TABSLOT_INVALID").with("detail", std::string("ops"));
    return std::move(built->front());
}

Result<PlatesLayout> platesByPlane(const kernel::Kernel& k, const kernel::Shape& S, const PlatesParams& prm, const Cancel* cancel) {
    const double T = prm.thickness;
    if (!(T >= SHEET_MIN_THICKNESS)) return platesError("thickness");
    const Frame f = frameOf(prm.plane);
    const Vec3 &x = f.x, &y = f.y, &z = f.z;
    const Point3 o = f.o;
    kernel::Motion mo;
    for (int c = 0; c < 3; ++c) mo.r[size_t(c)] = x[c], mo.r[size_t(3 + c)] = y[c], mo.r[size_t(6 + c)] = z[c];
    mo.t = -Vec3(x.dot(o), y.dot(o), z.dot(o));
    auto turned = kernel::build(k).transform(S, mo);
    if (!turned) return turned.error();
    const BBox3 box = kernel::measure(k).bbox(turned->shape);
    if (box.isEmpty()) return platesError("empty");
    if (prm.waffle) return waffle(k, S, prm, f, box, cancel);
    const double zmin = box.min().z(), zmax = box.max().z(), eps = SHEET_REC_TOL;
    std::vector<std::pair<int, double>> layers;
    if (prm.start == PlateStart::Plane) {
        const int k0 = int(std::floor(zmin / T + eps / T)), k1 = int(std::ceil(zmax / T - eps / T));
        for (int i = k0; i < k1; ++i) layers.push_back({i + 1, i * T});
    } else {
        const int n = std::max(1, int(std::ceil((zmax - zmin) / T - eps / T)));
        const double b = (zmin + zmax) / 2 - n * T / 2;
        for (int i = 0; i < n; ++i) layers.push_back({i + 1, b + i * T});
    }
    PlatesLayout out;
    out.thickness = T;
    out.layers = int(layers.size());
    out.x = x, out.y = y, out.z = z, out.origin = o;
    std::vector<std::vector<Region>> regs;
    for (const auto& [no, z0] : layers) {
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        if (z0 < zmin - eps || z0 + T > zmax + eps) out.warnings.push_back(Error("SHEET_PLATES_PARTIAL").with("layer", double(no)));
        auto rs = slabRegions(k, S, f, z0, z0 + T, zmin, zmax, prm.contour, cancel);
        if (!rs) return rs.error();
        regs.push_back(std::move(*rs));
    }
    auto keyOf = [&](size_t li, size_t ri) { return "L" + std::to_string(layers[li].first) + "." + std::to_string(ri + 1); };
    if (prm.externalCuts) {
        std::vector<std::vector<std::vector<bool>>> taken(regs.size());
        for (size_t li = 0; li < regs.size(); ++li) {
            taken[li].resize(regs[li].size());
            for (size_t ri = 0; ri < regs[li].size(); ++ri) taken[li][ri].assign(regs[li][ri].holes.size(), false);
        }
        for (size_t li = 0; li + 1 < regs.size(); ++li)
            for (size_t ri = 0; ri < regs[li].size(); ++ri)
                for (size_t hi = 0; hi < regs[li][ri].holes.size(); ++hi) {
                    if (taken[li][ri][hi]) continue;
                    const Loop& h = regs[li][ri].holes[hi];
                    std::vector<std::array<size_t, 3>> chain = {{li, ri, hi}};
                    for (size_t lj = li + 1; lj < regs.size(); ++lj) {
                        bool found = false;
                        for (size_t rj = 0; rj < regs[lj].size() && !found; ++rj)
                            for (size_t hj = 0; hj < regs[lj][rj].holes.size() && !found; ++hj)
                                if (!taken[lj][rj][hj] && sameLoop(h, regs[lj][rj].holes[hj])) chain.push_back({lj, rj, hj}), found = true;
                        if (!found) break;
                    }
                    if (chain.size() < 2) continue;
                    PlateCut cut;
                    cut.loop = h;
                    for (auto& s : cut.loop) s.label.clear();
                    cut.fromLayer = layers[chain.front()[0]].first, cut.toLayer = layers[chain.back()[0]].first;
                    cut.z0 = layers[chain.front()[0]].second, cut.z1 = layers[chain.back()[0]].second + T;
                    for (const auto& [l, r, hh] : chain) taken[l][r][hh] = true, cut.keys.push_back(keyOf(l, r));
                    out.cuts.push_back(std::move(cut));
                }
        for (size_t li = 0; li < regs.size(); ++li)
            for (size_t ri = 0; ri < regs[li].size(); ++ri) {
                auto& hs = regs[li][ri].holes;
                std::vector<Loop> kept;
                for (size_t hi = 0; hi < hs.size(); ++hi)
                    if (!taken[li][ri][hi]) kept.push_back(std::move(hs[hi]));
                hs = std::move(kept);
            }
    }
    for (size_t li = 0; li < regs.size(); ++li)
        for (size_t ri = 0; ri < regs[li].size(); ++ri)
            out.parts.push_back(plateOf(std::move(regs[li][ri]), f, layers[li].second, T, keyOf(li, ri), layers[li].first));
    if (out.parts.empty()) return platesError("empty");
    return out;
}

}
