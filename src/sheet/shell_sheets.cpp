// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sheet/sheet.h"
#include "sheet/topo_internal.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_projection.h"
#include "kernel/kernel_topology.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <limits>
#include <map>
#include <numbers>
#include <set>

namespace construe::sheet {

namespace {

using SK = kernel::SurfaceInfo::Kind;
using namespace detail;

constexpr double PI_ = std::numbers::pi;

Error splitError(const std::string& what, int face = -1) {
    Error e("SHEET_SPLIT");
    e.with("detail", what);
    if (face >= 0) e.with("face", double(face));
    return e;
}

uint32_t fnv1a32(const std::string& s) {
    uint32_t h = 2166136261u;
    for (unsigned char c : s) h = (h ^ c) * 16777619u;
    return h;
}
std::string hex8(uint32_t v) {
    std::string out(8, 'a');
    for (int i = 7; i >= 0; --i, v >>= 4) out[size_t(i)] = char('a' + (v & 15u));
    return out;
}

Point2 xy(const Vec3& p) { return {p.x(), p.y()}; }
Vec2 rot90(const Vec2& v) { return {-v.y(), v.x()}; }

struct Wall {
    int A = -1, B = -1;
    std::string key, tag;
    double area = 0;
    Vec3 nA = Vec3::UnitZ();
};

struct JointSide {
    std::vector<int> edges;
    int other = -1;
};

struct Joint {
    int w1 = -1, w2 = -1;
    std::string key;
    double length = 0;
    std::map<int, JointSide> sideOf;
    int fillet = -1;
    int stem = -1;
    double turn = 0;
};
struct Fillet {
    int inner = -1, outer = -1;
    int w1 = -1, w2 = -1;
    double rIn = 0;
};

class Splitter {
public:
    Splitter(const kernel::Kernel& k, const kernel::Shape& S, const std::vector<std::string>& bases, const ShellParams& prm,
             const Cancel* cancel)
        : k_(k), S_(S), bases_(bases), prm_(prm), cancel_(cancel), t_(k, S) {}

    Result<ShellLayout> run();

private:
    const kernel::Kernel& k_;
    const kernel::Shape& S_;
    const std::vector<std::string>& bases_;
    const ShellParams& prm_;
    const Cancel* cancel_;
    Topo t_;
    double T_ = 0, r_ = 0;
    Params params_;
    std::vector<Wall> walls_;
    std::vector<int> wallOf_;
    std::vector<Joint> joints_;
    std::vector<Fillet> fillets_;
    std::vector<int> filletOf_;
    std::vector<std::vector<int>> jointsOf_;
    std::vector<int> top_;
    std::vector<JointMethod> method_;
    std::vector<Error> warnings_;

    std::string baseOf(int f) const {
        return size_t(f) < bases_.size() && !bases_[size_t(f)].empty() ? bases_[size_t(f)] : "face(" + std::to_string(f + 1) + ")";
    }
    std::string segLabel(int f) const { return "s" + hex8(fnv1a32(baseOf(f))); }
    Vec3 normal(int f) const { return Vec3(t_.surf[size_t(f)].dir.normalized()); }
    int neighbourOf(int j, int w) const { return joints_[size_t(j)].w1 == w ? joints_[size_t(j)].w2 : joints_[size_t(j)].w1; }

    Status findWalls();
    bool coplanarFaces(int f, int g) const {
        return normal(f).dot(normal(g)) > 1 - SHEET_REC_ANGLE && std::abs(normal(f).dot(t_.surf[size_t(g)].point - t_.surf[size_t(f)].point)) <= SHEET_REC_TOL;
    }
    Status findJoints();
    Result<Region> contour(int face, const Transform3& F) const;

    struct Line {
        Point2 o = Point2::Zero();
        Vec2 dir = Vec2::UnitX(), out = Vec2::UnitY();
        double wa = 0, wb = 0;
        double nearS = 0, farS = 0;
        double lo = 0, hi = 0;
        double near0 = 0, nearT = 0;
        bool aFar = true;
    };
    Result<Line> jointLine(int j, int w, int sideA, const Transform3& F) const;

    double boundary(const Line& L, int j, int w, bool bend) const {
        if (bend) return -(T_ + r_) * std::tan(joints_[size_t(j)].turn / 2);
        if (method_[size_t(j)] == JointMethod::Flange) {
            if (top_[size_t(j)] == w) return prm_.flange.outside ? L.farS - r_ : L.nearS - (T_ + r_);
            return prm_.flange.outside ? L.nearS - r_ : L.farS;
        }
        if (top_[size_t(j)] == w) return L.nearS;
        return L.farS + (method_[size_t(j)] == JointMethod::TabSlot ? prm_.tab.overhang : 0);
    }
    void applyStrip(Piece& p, const Line& L, double b, const std::string& lab) const;

    struct Tree {
        int root = -1;
        std::vector<std::pair<int, int>> bends;
    };
    struct Built {
        Model model;
        std::map<int, int> pieceOf;
        std::map<int, int> sideAOf;
        std::map<int, Transform3> foldOf;
    };
    Result<Built> buildPart(const Tree& tr, const std::set<int>& bendSet) const;
    bool flatOk(const Model& m) const;
    void addTabs(std::vector<ShellPart>& parts, std::vector<Built>& built, std::vector<ShellJoint>& out) const;
    Status addFlanges(const std::vector<ShellPart>& parts, std::vector<Built>& built, std::vector<ShellJoint>& out);
};

Status Splitter::findWalls() {
    const int nf = t_.faces();
    for (int f = 0; f < nf; ++f)
        if (t_.surf[size_t(f)].kind != SK::Plane && t_.surf[size_t(f)].kind != SK::Cylinder) return splitError("surface", f);
    std::vector<double> area(size_t(nf), 0);
    std::vector<Point3> point(static_cast<size_t>(nf));
    for (int f = 0; f < nf; ++f) {
        area[size_t(f)] = kernel::measure(k_).faceArea(S_, f);
        point[size_t(f)] = kernel::geometry(k_).closestPointOnFace(S_, f, kernel::measure(k_).faceCentroid(S_, f));
    }
    auto isPlane = [&](int f) { return t_.surf[size_t(f)].kind == SK::Plane; };
    std::vector<int> partner(size_t(nf), -1);
    std::vector<double> thick(size_t(nf), 0);
    for (int P = 0; P < nf; ++P) {
        if (!isPlane(P)) continue;
        const Vec3 n = normal(P);
        double best = std::numeric_limits<double>::infinity();
        for (int Q = 0; Q < nf; ++Q) {
            if (Q == P || !isPlane(Q) || normal(Q).dot(n) > -1 + SHEET_REC_ANGLE) continue;
            const double d = n.dot(point[size_t(P)] - t_.surf[size_t(Q)].point);
            if (d <= SHEET_REC_TOL || d >= best) continue;
            if (kernel::geometry(k_).distanceToFace(S_, Q, point[size_t(P)] - d * n) <= SHEET_REC_TOL) best = d, partner[size_t(P)] = Q;
        }
        if (partner[size_t(P)] >= 0) thick[size_t(P)] = best;
    }
    int big = -1, bigAny = -1;
    for (int f = 0; f < nf; ++f) {
        if (!isPlane(f)) continue;
        if (bigAny < 0 || area[size_t(f)] > area[size_t(bigAny)]) bigAny = f;
        if (partner[size_t(f)] >= 0 && (big < 0 || area[size_t(f)] > area[size_t(big)])) big = f;
    }
    if (big < 0) return splitError("thickness", bigAny);
    {
        double bestArea = -1;
        for (int f = 0; f < nf; ++f) {
            if (partner[size_t(f)] < 0) continue;
            double sum = 0;
            for (int g = 0; g < nf; ++g)
                if (partner[size_t(g)] >= 0 && std::abs(thick[size_t(g)] - thick[size_t(f)]) <= SHEET_REC_TOL) sum += area[size_t(g)];
            if (sum > bestArea + SHEET_REC_TOL || (std::abs(sum - bestArea) <= SHEET_REC_TOL && area[size_t(f)] > area[size_t(big)]))
                bestArea = sum, big = f;
        }
    }
    T_ = thick[size_t(big)];
    if (prm_.thickness && std::abs(*prm_.thickness - T_) > SHEET_REC_TOL) {
        Error e = splitError("thickness", big);
        e.with("actual", T_);
        return e;
    }
    wallOf_.assign(size_t(nf), -1);
    for (int f = 0; f < nf; ++f) {
        const int q = partner[size_t(f)];
        if (q < 0 || q < f || partner[size_t(q)] != f || std::abs(thick[size_t(f)] - T_) > SHEET_REC_TOL ||
            std::abs(thick[size_t(q)] - T_) > SHEET_REC_TOL)
            continue;
        Wall w;
        const bool fBigger = area[size_t(f)] >= area[size_t(q)];
        w.A = fBigger ? f : q, w.B = fBigger ? q : f;
        w.area = area[size_t(w.A)];
        w.nA = normal(w.A);
        w.key = std::min(baseOf(f), baseOf(q));
        w.tag = "w" + hex8(fnv1a32(w.key));
        wallOf_[size_t(f)] = wallOf_[size_t(q)] = int(walls_.size());
        walls_.push_back(w);
    }
    auto coplanar = [&](int f, int g) {
        return parallelDirs(normal(f), normal(g)) && normal(f).dot(normal(g)) > 0 &&
               std::abs(normal(f).dot(t_.surf[size_t(g)].point - t_.surf[size_t(f)].point)) <= SHEET_REC_TOL;
    };
    for (int q = 0; q < nf; ++q) {
        if (!isPlane(q) || wallOf_[size_t(q)] >= 0) continue;
        std::vector<int> group;
        for (int f = 0; f < nf; ++f)
            if (f != q && partner[size_t(f)] == q && wallOf_[size_t(f)] < 0 && std::abs(thick[size_t(f)] - T_) <= SHEET_REC_TOL &&
                (group.empty() || coplanar(f, group.front())))
                group.push_back(f);
        if (group.empty() || (partner[size_t(q)] >= 0 && std::abs(thick[size_t(q)] - T_) <= SHEET_REC_TOL &&
                              std::find(group.begin(), group.end(), partner[size_t(q)]) == group.end()))
            continue;
        int b = group.front();
        for (int f : group)
            if (area[size_t(f)] > area[size_t(b)]) b = f;
        Wall w;
        const bool qBigger = area[size_t(q)] >= area[size_t(b)];
        w.A = qBigger ? q : b, w.B = qBigger ? b : q;
        w.area = area[size_t(w.A)];
        w.nA = normal(w.A);
        w.key = std::min(baseOf(q), baseOf(b));
        w.tag = "w" + hex8(fnv1a32(w.key));
        wallOf_[size_t(q)] = int(walls_.size());
        for (int f : group) wallOf_[size_t(f)] = int(walls_.size());
        walls_.push_back(w);
    }
    for (int f = 0; f < nf; ++f) {
        const int q = partner[size_t(f)];
        if (!isPlane(f) || wallOf_[size_t(f)] >= 0 || q < 0 || wallOf_[size_t(q)] < 0) continue;
        const Wall& W = walls_[size_t(wallOf_[size_t(q)])];
        const int other = W.A == q ? W.B : W.B == q ? W.A : -1;
        if (other >= 0 && coplanar(f, other) && std::abs(thick[size_t(f)] - T_) <= SHEET_REC_TOL) wallOf_[size_t(f)] = wallOf_[size_t(q)];
    }
    if (walls_.empty()) return splitError("thickness", big);
    auto isSide = [&](int f) { return wallOf_[size_t(f)] >= 0; };
    for (int f = 0; f < nf; ++f) {
        if (isSide(f)) continue;
        if (isPlane(f)) {
            for (int g : t_.neighbours[size_t(f)])
                if (isSide(g) && !perpendicularDirs(normal(f), normal(g))) return splitError("face", f);
        } else {
            bool any = false, across = false;
            for (int g : t_.neighbours[size_t(f)])
                if (isSide(g)) {
                    if (parallelDirs(t_.surf[size_t(f)].dir, normal(g))) any = true;
                    else if (perpendicularDirs(t_.surf[size_t(f)].dir, normal(g))) across = true;
                    else return splitError("surface", f);
                }
            if (!any && !across) return splitError("surface", f);
        }
    }
    filletOf_.assign(size_t(nf), -1);
    std::vector<int> cands;
    for (int f = 0; f < nf; ++f) {
        if (isPlane(f) || isSide(f)) continue;
        bool across = false;
        for (int g : t_.neighbours[size_t(f)]) across = across || (isSide(g) && perpendicularDirs(t_.surf[size_t(f)].dir, normal(g)));
        if (across) cands.push_back(f);
    }
    auto wallsNear = [&](int f) {
        std::set<int> ws;
        for (int g : t_.neighbours[size_t(f)])
            if (isSide(g) && perpendicularDirs(t_.surf[size_t(f)].dir, normal(g))) ws.insert(wallOf_[size_t(g)]);
        return ws;
    };
    for (int f : cands) {
        if (filletOf_[size_t(f)] >= 0) continue;
        const auto& sf = t_.surf[size_t(f)];
        const auto wf = wallsNear(f);
        if (wf.size() != 2) return splitError("surface", f);
        int pair = -1;
        for (int g : cands) {
            if (g == f || filletOf_[size_t(g)] >= 0) continue;
            const auto& sg = t_.surf[size_t(g)];
            const Vec3 d = sg.point - sf.point;
            if (!parallelDirs(sf.dir, sg.dir) || (d - d.dot(sf.dir.normalized()) * sf.dir.normalized()).norm() > SHEET_REC_TOL) continue;
            if (std::abs(std::abs(sf.radius - sg.radius) - T_) > SHEET_REC_TOL || wallsNear(g) != wf) continue;
            pair = g;
            break;
        }
        if (pair < 0) return splitError("surface", f);
        Fillet fl;
        fl.inner = t_.surf[size_t(f)].radius < t_.surf[size_t(pair)].radius ? f : pair;
        fl.outer = fl.inner == f ? pair : f;
        fl.rIn = t_.surf[size_t(fl.inner)].radius;
        fl.w1 = *wf.begin(), fl.w2 = *wf.rbegin();
        filletOf_[size_t(f)] = filletOf_[size_t(pair)] = int(fillets_.size());
        fillets_.push_back(fl);
    }
    std::vector<int> order(walls_.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = int(i);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return walls_[size_t(a)].key < walls_[size_t(b)].key; });
    std::vector<Wall> sorted;
    std::vector<int> newIdx(walls_.size());
    for (size_t i = 0; i < order.size(); ++i) newIdx[size_t(order[i])] = int(i), sorted.push_back(walls_[size_t(order[i])]);
    walls_ = std::move(sorted);
    for (auto& w : wallOf_)
        if (w >= 0) w = newIdx[size_t(w)];
    for (auto& fl : fillets_) {
        fl.w1 = newIdx[size_t(fl.w1)], fl.w2 = newIdx[size_t(fl.w2)];
        if (fl.w1 > fl.w2) std::swap(fl.w1, fl.w2);
    }
    for (size_t i = 1; i < walls_.size(); ++i)
        if (walls_[i].key == walls_[i - 1].key) walls_[i].key += "#" + std::to_string(i), walls_[i].tag = "w" + hex8(fnv1a32(walls_[i].key));
    params_.thickness = T_;
    params_.kFactor = prm_.kFactor;
    r_ = prm_.radius >= 0 ? prm_.radius : T_;
    params_.radius = r_;
    params_.relief.on = false;
    return okStatus();
}

Status Splitter::findJoints() {
    std::map<std::pair<int, int>, int> byPair;
    for (size_t le = 0; le < t_.ct.logicalEdges.size(); ++le) {
        const auto [a, b] = t_.ct.logicalEdges[le].faces;
        if (a == b) continue;
        const int wa = wallOf_[size_t(a)], wb = wallOf_[size_t(b)];
        if (wa < 0 || wb < 0 || wa == wb) continue;
        const auto key = std::minmax(wa, wb);
        auto it = byPair.find(key);
        if (it == byPair.end()) {
            Joint j;
            j.w1 = key.first, j.w2 = key.second;
            j.key = walls_[size_t(j.w1)].key + "|" + walls_[size_t(j.w2)].key;
            if (parallelDirs(walls_[size_t(j.w1)].nA, walls_[size_t(j.w2)].nA)) return splitError("angle", walls_[size_t(j.w1)].A);
            it = byPair.emplace(key, int(joints_.size())).first;
            joints_.push_back(j);
        }
        Joint& j = joints_[size_t(it->second)];
        j.length = std::max(j.length, kernel::measure(k_).edgeLength(S_, int(le)));
        for (const auto& [f, o] : {std::pair{a, b}, std::pair{b, a}}) {
            auto& sd = j.sideOf[f];
            sd.edges.push_back(int(le));
            if (sd.other < 0) sd.other = o;
        }
    }
    for (auto& j : joints_) {
        std::set<int> others1, others2, sides1, sides2;
        for (const auto& [f, sd] : j.sideOf) {
            (wallOf_[size_t(f)] == j.w1 ? others1 : others2).insert(sd.other);
            (wallOf_[size_t(f)] == j.w1 ? sides1 : sides2).insert(f);
        }
        auto onePlane = [&](const std::set<int>& fs) {
            for (int f : fs)
                if (!coplanarFaces(f, *fs.begin())) return false;
            return true;
        };
        auto planes = [&](const std::set<int>& fs) {
            std::vector<int> ps;
            for (int f : fs)
                if (std::none_of(ps.begin(), ps.end(), [&](int g) { return coplanarFaces(f, g); })) ps.push_back(f);
            return ps.size();
        };
        const bool tee1 = onePlane(sides1), tee2 = onePlane(sides2);
        if (!tee1 && !tee2 && planes(sides1) == 2 && planes(sides2) == 2 && planes(others1) == 2 && planes(others2) == 2) continue;
        if (tee2 && !tee1 && sides1.size() == 2) j.stem = j.w1;
        else if (tee1 && !tee2 && sides2.size() == 2) j.stem = j.w2;
        else return splitError("joint", walls_[size_t(j.w1)].A);
    }
    for (size_t fi = 0; fi < fillets_.size(); ++fi) {
        const Fillet& fl = fillets_[fi];
        Joint j;
        j.w1 = fl.w1, j.w2 = fl.w2, j.fillet = int(fi);
        j.key = walls_[size_t(j.w1)].key + "|" + walls_[size_t(j.w2)].key;
        for (size_t le = 0; le < t_.ct.logicalEdges.size(); ++le) {
            const auto [a, b] = t_.ct.logicalEdges[le].faces;
            for (const auto& [f, c] : {std::pair{a, b}, std::pair{b, a}}) {
                if ((wallOf_[size_t(f)] != fl.w1 && wallOf_[size_t(f)] != fl.w2) || (c != fl.inner && c != fl.outer)) continue;
                auto& sd = j.sideOf[f];
                sd.edges.push_back(int(le)), sd.other = c;
                j.length = std::max(j.length, kernel::measure(k_).edgeLength(S_, int(le)));
            }
        }
        if (j.sideOf.size() != 4) return splitError("surface", fl.inner);
        joints_.push_back(j);
    }
    for (auto& j : joints_) {
        j.turn = PI_ / 2;
        for (const auto& [f, sd] : j.sideOf) {
            if (j.fillet >= 0) {
                if (sd.other != fillets_[size_t(j.fillet)].outer) continue;
                for (const auto& [g, sg] : j.sideOf)
                    if (g != f && sg.other == sd.other && wallOf_[size_t(g)] != wallOf_[size_t(f)])
                        j.turn = std::acos(std::clamp(normal(f).dot(normal(g)), -1.0, 1.0));
                break;
            }
            if (t_.surf[size_t(sd.other)].kind != SK::Plane) continue;
            j.turn = std::acos(std::clamp(normal(f).dot(normal(sd.other)), -1.0, 1.0));
            break;
        }
    }
    std::sort(joints_.begin(), joints_.end(), [](const Joint& a, const Joint& b) { return a.key < b.key; });
    jointsOf_.assign(walls_.size(), {});
    for (size_t j = 0; j < joints_.size(); ++j) jointsOf_[size_t(joints_[j].w1)].push_back(int(j)), jointsOf_[size_t(joints_[j].w2)].push_back(int(j));
    top_.assign(joints_.size(), -1);
    method_.assign(joints_.size(), prm_.method);
    for (size_t j = 0; j < joints_.size(); ++j) {
        const Joint& J = joints_[j];
        const Wall &a = walls_[size_t(J.w1)], &b = walls_[size_t(J.w2)];
        int top = std::abs(a.area - b.area) <= SHEET_REC_TOL * std::max(1.0, a.area) ? J.w1 : a.area > b.area ? J.w1 : J.w2;
        if (auto it = prm_.joints.find(J.key); it != prm_.joints.end()) {
            if (it->second.top == a.key) top = J.w1;
            else if (it->second.top == b.key) top = J.w2;
            if (it->second.method) method_[j] = *it->second.method;
        }
        if (J.stem >= 0) top = J.stem;
        if (J.fillet >= 0 && method_[j] != JointMethod::Weld) method_[j] = JointMethod::Butt;
        if (method_[j] == JointMethod::Flange && std::abs(J.turn - PI_ / 2) > SHEET_REC_ANGLE) method_[j] = JointMethod::Butt;
        top_[j] = top;
    }
    return okStatus();
}

Result<Region> Splitter::contour(int A, const Transform3& F) const {
    const Plane P = planeOf(F);
    std::vector<Seg> segs;
    for (int le : t_.faceLE[size_t(A)]) {
        auto c = kernel::projection(k_).projectEdge(S_, le, P);
        if (!c) return splitError("surface", A);
        Seg s;
        s.label = segLabel(t_.other(le, A));
        switch (c->kind) {
            case kernel::Curve2::Kind::Line: s.kind = Seg::Kind::Line, s.a = c->p1, s.b = c->p2; break;
            case kernel::Curve2::Kind::Arc: s.kind = Seg::Kind::Arc, s.a = c->start, s.b = c->end, s.c = c->center, s.r = c->radius; break;
            case kernel::Curve2::Kind::Circle: s.kind = Seg::Kind::Circle, s.c = c->center, s.r = c->radius; break;
            default: return splitError("surface", A);
        }
        segs.push_back(s);
    }
    auto loops = chainLoops(segs);
    if (!loops || loops->empty()) return splitError("surface", A);
    size_t outer = 0;
    for (size_t i = 1; i < loops->size(); ++i)
        if (loopArea((*loops)[i]) > loopArea((*loops)[outer])) outer = i;
    Region r;
    r.outer = (*loops)[outer];
    normalizeLoop(r.outer);
    for (size_t i = 0; i < loops->size(); ++i)
        if (i != outer) r.holes.push_back((*loops)[i]), normalizeLoop(r.holes.back());
    std::sort(r.holes.begin(), r.holes.end(), [](const Loop& a, const Loop& b) {
        const Point2 pa = a[0].kind == Seg::Kind::Circle ? a[0].c : startOf(a[0]), pb = b[0].kind == Seg::Kind::Circle ? b[0].c : startOf(b[0]);
        return pa.x() != pb.x() ? pa.x() < pb.x() : pa.y() < pb.y();
    });
    return r;
}

Result<Splitter::Line> Splitter::jointLine(int j, int w, int sideA, const Transform3& F) const {
    const Joint& J = joints_[size_t(j)];
    auto it = J.sideOf.find(sideA);
    if (it == J.sideOf.end()) {
        for (auto x = J.sideOf.begin(); x != J.sideOf.end(); ++x)
            if (wallOf_[size_t(x->first)] == w) {
                it = x;
                break;
            }
    }
    if (it == J.sideOf.end()) return splitError("joint", sideA);
    const Transform3 Fi = F.inverse();
    Line L;
    bool first = true;
    Point2 a0, a1;
    for (int le : it->second.edges) {
        const auto c = kernel::geometry(k_).edgeCurve(S_, le);
        if (c.kind != kernel::CurveInfo::Kind::Line) return splitError("joint", sideA);
        const Point2 p = xy(Fi * c.p1), q = xy(Fi * c.p2);
        if (first) {
            a0 = p, a1 = q, first = false;
            L.o = p;
            L.dir = (q - p).normalized();
        }
        for (const Point2& x : {p, q}) {
            const double w0 = (x - L.o).dot(L.dir);
            if (w0 < (a0 - L.o).dot(L.dir)) a0 = x;
            if (w0 > (a1 - L.o).dot(L.dir)) a1 = x;
        }
    }
    if (L.dir.x() < -SHEET_REC_ANGLE || (std::abs(L.dir.x()) <= SHEET_REC_ANGLE && L.dir.y() < 0)) {
        L.dir = -L.dir;
        std::swap(a0, a1);
    }
    L.o = a0;
    L.wa = 0, L.wb = (a1 - L.o).dot(L.dir);
    L.out = Vec2(L.dir.y(), -L.dir.x());
    const Vec3 g = Fi * kernel::measure(k_).faceCentroid(S_, sideA);
    if ((xy(g) - L.o).dot(L.out) > 0) L.out = -L.out;
    const int X = it->second.other;
    const int N = neighbourOf(j, w);
    const int Y = walls_[size_t(N)].A == X ? walls_[size_t(N)].B : walls_[size_t(N)].A;
    const Vec3 o3(L.o.x(), L.o.y(), 0), out3(L.out.x(), L.out.y(), 0);
    auto offset = [&](int f, double z) {
        if (t_.surf[size_t(f)].kind != SK::Plane) return 0.0;
        const Vec3 nf = Fi.linear() * normal(f), pf = Fi * t_.surf[size_t(f)].point;
        const double d = out3.dot(nf);
        return std::abs(d) < 1e-12 ? 0.0 : (pf - o3 - Vec3(0, 0, z)).dot(nf) / d;
    };
    const double sY = offset(Y, 0), sYT = offset(Y, T_), sXT = offset(X, T_);
    L.aFar = sY < 0;
    L.nearS = L.aFar ? std::min(sY, sYT) : std::min(0.0, sXT);
    L.farS = L.aFar ? std::min(0.0, sXT) : std::min(sY, sYT);
    L.lo = std::min({0.0, sXT, sY, sYT}), L.hi = std::max({0.0, sXT, sY, sYT});
    L.near0 = L.aFar ? sY : 0.0, L.nearT = L.aFar ? sYT : sXT;
    return L;
}

void Splitter::applyStrip(Piece& p, const Line& L, double b, const std::string& lab) const {
    const double tol = SHEET_REC_TOL;
    if (b < -tol) {
        PieceOp op;
        op.kind = PieceOp::Kind::Subtract;
        op.region = rect(L.o, L.dir, L.out, L.wa - T_, L.wb + T_, b, std::max(0.0, L.farS) + T_, lab, lab, lab, lab);
        p.ops.push_back(std::move(op));
    } else if (b > tol) {
        PieceOp op;
        op.kind = PieceOp::Kind::Add;
        op.region = rect(L.o, L.dir, L.out, L.wa, L.wb, 0, b, lab, lab, lab + "l", lab + "r");
        p.ops.push_back(std::move(op));
    }
}

Result<Splitter::Built> Splitter::buildPart(const Tree& tr, const std::set<int>& bendSet) const {
    Built out;
    Model& m = out.model;
    m.params = params_;
    const Wall& W0 = walls_[size_t(tr.root)];
    {
        const Vec3 z = -W0.nA;
        auto vs = t_.vertices(W0.A);
        std::sort(vs.begin(), vs.end(), [](const Point3& a, const Point3& b) {
            if (a.x() != b.x()) return a.x() < b.x();
            if (a.y() != b.y()) return a.y() < b.y();
            return a.z() < b.z();
        });
        Vec3 x = Vec3::Zero();
        double longest = 0;
        for (int le : t_.faceLE[size_t(W0.A)]) {
            const auto c = kernel::geometry(k_).edgeCurve(S_, le);
            if (c.kind != kernel::CurveInfo::Kind::Line) continue;
            const double len = (c.p2 - c.p1).norm();
            if (len > longest + SHEET_REC_TOL) longest = len, x = (c.p2 - c.p1) / len;
        }
        if (longest == 0) {
            double least = 2;
            for (const Vec3& a : {Vec3::UnitX(), Vec3::UnitY(), Vec3::UnitZ()})
                if (std::abs(a.dot(z)) < least) least = std::abs(a.dot(z)), x = a;
        }
        x = (x - x.dot(z) * z).normalized();
        {
            int big = 0;
            for (int i = 1; i < 3; ++i)
                if (std::abs(x[i]) > std::abs(x[big]) + SHEET_REC_ANGLE) big = i;
            if (x[big] < 0) x = -x;
        }
        m.root = Transform3::Identity();
        m.root.linear().col(0) = x;
        m.root.linear().col(1) = z.cross(x);
        m.root.linear().col(2) = z;
        m.root.translation() = vs.empty() ? Point3::Zero() : vs.front();
    }
    auto wallPiece = [&](int w, int A, int parent) -> Result<Piece> {
        Piece p;
        p.kind = Piece::Kind::Wall;
        p.parent = parent;
        p.faceA = walls_[size_t(w)].tag + "a";
        p.faceB = walls_[size_t(w)].tag + "b";
        (void)A;
        return p;
    };
    auto strips = [&](Piece& p, int w, int A, const Transform3& F) -> Status {
        std::set<int> cutBy;
        const size_t first = p.ops.size();
        for (int j : jointsOf_[size_t(w)]) {
            const Joint& J = joints_[size_t(j)];
            if (J.fillet >= 0 || (J.stem >= 0 && J.stem != w)) continue;
            auto L = jointLine(j, w, A, F);
            if (!L) return L.error();
            const bool bend = bendSet.count(j) > 0;
            double bd = boundary(*L, j, w, bend);
            const std::string lab = walls_[size_t(w)].tag + "j" + walls_[size_t(neighbourOf(j, w))].tag;
            if (!bend && top_[size_t(j)] == w && method_[size_t(j)] != JointMethod::Flange && std::abs(L->near0 - L->nearT) > SHEET_REC_TOL)
                bd -= SHEET_TOOL_MARGIN;
            if (bd < -SHEET_REC_TOL) cutBy.insert(neighbourOf(j, w));
            applyStrip(p, *L, bd, lab);
        }
        for (const Fillet& fl : fillets_) {
            if (fl.w1 == w || fl.w2 == w || !cutBy.count(fl.w1) || !cutBy.count(fl.w2)) continue;
            const std::string lo = segLabel(fl.outer);
            for (const Seg& s : p.region.outer) {
                if (s.kind != Seg::Kind::Arc || s.label != lo) continue;
                const double R = s.r + T_, ri = std::max(0.0, s.r - T_);
                auto at = [&](const Point2& q, double r) -> Point2 { return s.c + (q - s.c).normalized() * r; };
                const std::string lab = walls_[size_t(w)].tag + "c" + lo;
                auto arc = [&](double r, bool rev) {
                    Seg g;
                    g.kind = Seg::Kind::Arc, g.a = at(s.a, r), g.b = at(s.b, r), g.c = s.c, g.r = r, g.rev = rev, g.label = lab;
                    return g;
                };
                PieceOp op;
                op.kind = PieceOp::Kind::Subtract;
                op.region.outer = ri > 0 ? Loop{arc(R, false), lineSeg(at(s.b, R), at(s.b, ri), lab), arc(ri, true), lineSeg(at(s.a, ri), at(s.a, R), lab)}
                                         : Loop{arc(R, false), lineSeg(at(s.b, R), s.c, lab), lineSeg(s.c, at(s.a, R), lab)};
                p.ops.insert(p.ops.begin() + std::ptrdiff_t(first), std::move(op));
            }
        }
        return okStatus();
    };
    {
        auto p = wallPiece(tr.root, W0.A, -1);
        auto rg = contour(W0.A, m.root);
        if (!rg) return rg.error();
        p->region = std::move(*rg);
        if (auto st = strips(*p, tr.root, W0.A, m.root); !st) return st.error();
        m.pieces.push_back(std::move(*p));
        out.pieceOf[tr.root] = 0, out.sideAOf[tr.root] = W0.A, out.foldOf[tr.root] = m.root;
    }
    for (const auto& [j, C] : tr.bends) {
        const int P = neighbourOf(j, C);
        const int pp = out.pieceOf.at(P), pA = out.sideAOf.at(P);
        const Transform3 FP = out.foldOf.at(P);
        auto LP = jointLine(j, P, pA, FP);
        if (!LP) return LP.error();
        const Joint& J = joints_[size_t(j)];
        Piece bp;
        bp.kind = Piece::Kind::Bend;
        bp.parent = pp;
        bp.out = LP->out;
        bp.axis = rot90(bp.out);
        bp.angle = J.turn;
        if (J.fillet >= 0) {
            const Fillet& fl = fillets_[size_t(J.fillet)];
            const auto sd = J.sideOf.find(pA);
            if (sd == J.sideOf.end()) return splitError("joint", pA);
            bp.origin = LP->o, bp.radius = fl.rIn, bp.up = sd->second.other == fl.outer;
        } else {
            if (!LP->aFar) return splitError("joint", pA);
            bp.origin = LP->o - (T_ + r_) * std::tan(J.turn / 2) * LP->out;
            bp.radius = r_, bp.up = true;
        }
        bp.ba = bendAllowance(bp.angle, bp.radius, params_);
        const std::string bt = "b" + walls_[size_t(P)].tag + walls_[size_t(C)].tag;
        bp.faceIn = bt + "i", bp.faceOut = bt + "o", bp.faceL = bt + "l", bp.faceR = bt + "r", bp.faceS = bt + "s", bp.faceE = bt + "e";
        m.pieces.push_back(bp);
        const int bpi = int(m.pieces.size()) - 1;
        auto cp = wallPiece(C, -1, bpi);
        m.pieces.push_back(std::move(*cp));
        const int ci = int(m.pieces.size()) - 1;
        const Transform3 FC = fold(m, ci), FCi = FC.inverse();
        auto onLevel = [&](int f, double level) {
            for (const Point3& v : t_.vertices(f))
                if (std::abs((FCi * v).z() - level) > SHEET_REC_TOL) return false;
            return true;
        };
        int A = walls_[size_t(C)].A, B = walls_[size_t(C)].B;
        if (!(onLevel(A, 0) && onLevel(B, T_))) std::swap(A, B);
        if (!(onLevel(A, 0) && onLevel(B, T_))) return splitError("joint", walls_[size_t(C)].A);
        auto rg = contour(A, FC);
        if (!rg) return rg.error();
        Piece& cpr = m.pieces[size_t(ci)];
        cpr.faceA = walls_[size_t(C)].tag + (A == walls_[size_t(C)].A ? "a" : "b");
        cpr.faceB = walls_[size_t(C)].tag + (A == walls_[size_t(C)].A ? "b" : "a");
        cpr.region = std::move(*rg);
        if (auto st = strips(cpr, C, A, FC); !st) return st.error();
        out.pieceOf[C] = ci, out.sideAOf[C] = A, out.foldOf[C] = FC;
        const double eps = SHEET_REC_TOL * 10;
        const auto ivP = longestInside(m.pieces[size_t(pp)], bp.origin - eps * bp.out, bp.axis);
        const auto ivC = longestInside(m.pieces[size_t(ci)], bp.origin + (bp.ba + eps) * bp.out, bp.axis);
        if (!ivP || !ivC) return splitError("joint", pA);
        const double w0 = std::max(ivP->first, ivC->first), w1 = std::min(ivP->second, ivC->second);
        if (w1 - w0 <= SHEET_MIN_LENGTH) return splitError("joint", pA);
        Piece& b = m.pieces[size_t(bpi)];
        b.w0 = w0, b.w1 = w1;
        b.region = bendRect(b.origin, b.axis, b.out, w0, w1, 0, b.ba, b.faceS, b.faceE, b.faceL, b.faceR);
    }
    for (const auto& [w, pi] : std::map<int, int>(out.pieceOf)) {
        for (int j : jointsOf_[size_t(w)]) {
            const Joint& J = joints_[size_t(j)];
            if (J.fillet < 0 || bendSet.count(j)) continue;
            const Fillet& fl = fillets_[size_t(J.fillet)];
            const int A = out.sideAOf.at(w);
            auto L = jointLine(j, w, A, out.foldOf.at(w));
            if (!L) return L.error();
            const auto sd = J.sideOf.find(A);
            if (sd == J.sideOf.end()) return splitError("joint", A);
            Piece hb;
            hb.kind = Piece::Kind::Bend;
            hb.parent = pi;
            hb.out = L->out, hb.axis = rot90(hb.out), hb.origin = L->o;
            hb.angle = J.turn / 2, hb.radius = fl.rIn, hb.up = sd->second.other == fl.outer;
            hb.ba = bendAllowance(hb.angle, hb.radius, params_);
            const std::string ht = "h" + walls_[size_t(w)].tag + walls_[size_t(neighbourOf(j, w))].tag;
            hb.faceIn = ht + "i", hb.faceOut = ht + "o", hb.faceL = ht + "l", hb.faceR = ht + "r", hb.faceS = ht + "s", hb.faceE = ht + "e";
            const auto iv = longestInside(m.pieces[size_t(pi)], hb.origin - SHEET_REC_TOL * 10 * hb.out, hb.axis);
            if (!iv || iv->second - iv->first <= SHEET_MIN_LENGTH) return splitError("joint", A);
            hb.w0 = iv->first, hb.w1 = iv->second;
            hb.region = bendRect(hb.origin, hb.axis, hb.out, hb.w0, hb.w1, 0, hb.ba, hb.faceS, hb.faceE, hb.faceL, hb.faceR);
            m.pieces.push_back(std::move(hb));
        }
    }
    return out;
}

bool Splitter::flatOk(const Model& m) const {
    const BooleanBases noBases = [&](const kernel::OpResult& r, const std::vector<std::vector<std::string>>&) {
        return std::vector<std::string>(size_t(kernel::topology(k_).counts(r.shape).faces));
    };
    auto pieces = buildPieces(k_, m, true, noBases, cancel_, nullptr, false);
    if (!pieces || pieces->empty()) return false;
    double sum = 0;
    kernel::Shape u;
    for (auto& p : *pieces) {
        sum += p.volume;
        if (u.null()) {
            u = p.shape;
            continue;
        }
        auto r = kernel::booleans(k_).boolean(kernel::BoolKind::Union, u, p.shape, cancel_);
        if (!r) return false;
        u = r->shape;
    }
    if (sum - kernel::mass(k_).volume(u) > SHEET_OVERLAP_TOL * T_) return false;
    if (prm_.sheetSize) {
        const Transform3 Ri = m.root.inverse();
        double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
        for (const auto& p : *pieces) {
            const int nv = kernel::topology(k_).counts(p.shape).vertices;
            for (int v = 0; v < nv; ++v) {
                const Vec3 q = Ri * kernel::measure(k_).vertexPoint(p.shape, v);
                x0 = std::min(x0, q.x()), x1 = std::max(x1, q.x()), y0 = std::min(y0, q.y()), y1 = std::max(y1, q.y());
            }
        }
        const double a = std::min(x1 - x0, y1 - y0), b = std::max(x1 - x0, y1 - y0);
        const auto [sa, sb] = std::minmax(prm_.sheetSize->first, prm_.sheetSize->second);
        if (a > sa + SHEET_REC_TOL || b > sb + SHEET_REC_TOL) return false;
    }
    return true;
}

void Splitter::addTabs(std::vector<ShellPart>& parts, std::vector<Built>& built, std::vector<ShellJoint>& out) const {
    std::map<int, int> partOf;
    for (size_t pi = 0; pi < parts.size(); ++pi)
        for (int w : parts[pi].walls) partOf[w] = int(pi);
    const TabSpec& ts = prm_.tab;
    const double a = ts.length, c = ts.clearance, e = ts.offset < 0 ? a : ts.offset;
    const double d = ts.reliefDiameter > 0 ? ts.reliefDiameter : T_ / 2;
    for (size_t j = 0; j < joints_.size(); ++j) {
        ShellJoint& sj = out[j];
        if (sj.bend || sj.method != JointMethod::TabSlot) continue;
        const int P = top_[j], N = neighbourOf(int(j), P);
        Built& bP = built[size_t(partOf.at(P))];
        Built& bN = built[size_t(partOf.at(N))];
        const int pp = bP.pieceOf.at(P), np = bN.pieceOf.at(N);
        const bool byFeature = prm_.tabSlotFeatures && partOf.at(P) != partOf.at(N);
        sj.tabFeature = byFeature;
        const Transform3 FP = bP.foldOf.at(P), FN = bN.foldOf.at(N);
        auto LP = jointLine(int(j), P, bP.sideAOf.at(P), FP);
        auto LN = jointLine(int(j), N, bN.sideAOf.at(N), FN);
        if (!LP || !LN) continue;
        const Point3 O = FP * Vec3(LP->o.x(), LP->o.y(), 0);
        const Vec3 D = (FP.linear() * Vec3(LP->dir.x(), LP->dir.y(), 0)).normalized();
        auto paramOfWorld = [&](const Point3& q) { return (q - O).dot(D); };
        auto flatOn = [&](const Transform3& F, const Point3& q) { return xy(F.inverse() * q); };
        const double eps = SHEET_REC_TOL * 10;
        const Point2 oP = LP->o + (LP->nearS - eps) * LP->out;
        const auto ivP = longestInside(bP.model.pieces[size_t(pp)], oP, LP->dir);
        const Point2 oN = LN->o + (LN->farS - T_ / 2) * LN->out;
        const auto ivN = longestInside(bN.model.pieces[size_t(np)], oN, LN->dir);
        if (!ivP || !ivN) continue;
        auto worldP = [&](double w) { return Point3(FP * Vec3((oP + w * LP->dir).x(), (oP + w * LP->dir).y(), 0)); };
        auto worldN = [&](double w) { return Point3(FN * Vec3((oN + w * LN->dir).x(), (oN + w * LN->dir).y(), 0)); };
        double p0 = paramOfWorld(worldP(ivP->first)), p1 = paramOfWorld(worldP(ivP->second));
        double n0 = paramOfWorld(worldN(ivN->first)), n1 = paramOfWorld(worldN(ivN->second));
        if (p0 > p1) std::swap(p0, p1);
        if (n0 > n1) std::swap(n0, n1);
        const double u0 = std::max(p0, n0), u1 = std::min(p1, n1), L = u1 - u0;
        std::vector<double> starts;
        if (L < a + 2 * e) {
            if (L >= a + 2 * c) starts.push_back(u0 + (L - a) / 2);
        } else {
            int n = ts.count > 0 ? ts.count : std::max(1, int(std::floor((L - 2 * e - a) / ts.pitch + 1e-9)) + 1);
            while (n > 1 && (L - 2 * e - a) / (n - 1) < a + 3 * c + SHEET_MIN_LENGTH) --n;
            if (n == 1) starts.push_back(u0 + (L - a) / 2);
            else
                for (int i = 0; i < n; ++i) starts.push_back(u0 + e + i * (L - 2 * e - a) / (n - 1));
        }
        if (starts.empty()) {
            const_cast<Splitter*>(this)->warnings_.push_back(Error("SHEET_TAB_SHORT").with("name", joints_[j].key).with("actual", L));
            continue;
        }
        const std::string tP = walls_[size_t(P)].tag, tN = walls_[size_t(N)].tag;
        auto alongP = [&](double u) { return flatOn(FP, O + u * D); };
        auto alongN = [&](double u) { return flatOn(FN, O + u * D); };
        bool skipped = false;
        for (size_t i = 0; i < starts.size(); ++i) {
            const double t = starts[i];
            const Point2 pa = alongP(t), pb = alongP(t + a);
            const double wa = (pa - LP->o).dot(LP->dir), wb = (pb - LP->o).dot(LP->dir);
            const double qa = (alongN(t - c) - LN->o).dot(LN->dir), qb = (alongN(t + a + c) - LN->o).dot(LN->dir);
            const double qlo = std::min(qa, qb), qhi = std::max(qa, qb), wlo = std::min(wa, wb), whi = std::max(wa, wb);
            const Piece& PP = bP.model.pieces[size_t(pp)];
            const Piece& NP = bN.model.pieces[size_t(np)];
            bool ok = true;
            for (double w : {wlo, (wlo + whi) / 2, whi})
                ok = ok && insidePiece(PP, LP->o + w * LP->dir + (LP->nearS - eps) * LP->out, -SHEET_MATCH_TOL);
            for (double q : {qlo, (qlo + qhi) / 2, qhi})
                ok = ok && insidePiece(NP, LN->o + q * LN->dir + (LN->farS - T_ / 2) * LN->out, -SHEET_MATCH_TOL);
            if (!ok) {
                skipped = true;
                continue;
            }
            if (byFeature) {
                ++sj.tabs;
                continue;
            }
            const std::string ti = tP + tN + "t", ui = tN + tP + "u", no = std::to_string(i + 1);
            addTab(bP.model, pp,
                   rect(LP->o, LP->dir, LP->out, wlo, whi, LP->nearS, LP->farS + ts.height, ti + "s" + no, ti + "e" + no, ti + "l" + no, ti + "r" + no), "");
            PieceOp slot;
            slot.kind = PieceOp::Kind::Subtract;
            const double s0 = LN->lo - c / 2, s1 = LN->hi + c / 2;
            slot.region = rect(LN->o, LN->dir, LN->out, qlo, qhi, s0, s1, ui + "s" + no, ui + "e" + no, ui + "l" + no, ui + "r" + no);
            Piece& NPm = bN.model.pieces[size_t(np)];
            if (ts.relief == SlotRelief::Dogbone) {
                const Point2 ctr = LN->o + ((qlo + qhi) / 2) * LN->dir + ((s0 + s1) / 2) * LN->out;
                int k = 0;
                for (double q : {qlo, qhi})
                    for (double s : {s0, s1}) {
                        const Point2 corner = LN->o + q * LN->dir + s * LN->out;
                        ++k;
                        if (!insidePiece(NPm, corner, -SHEET_MATCH_TOL)) continue;
                        const Vec2 u = (corner - ctr).normalized();
                        PieceOp rel;
                        rel.kind = PieceOp::Kind::Subtract;
                        rel.region = circleRegion(corner + (d / 2 - SHEET_TOOL_MARGIN) * u, d / 2, ui + "d" + no + "_" + std::to_string(k));
                        NPm.ops.push_back(std::move(rel));
                    }
            }
            NPm.ops.push_back(std::move(slot));
            ++sj.tabs;
        }
        if (skipped) const_cast<Splitter*>(this)->warnings_.push_back(Error("SHEET_TAB_SKIPPED").with("name", joints_[j].key));
    }
}

Status Splitter::addFlanges(const std::vector<ShellPart>& parts, std::vector<Built>& built, std::vector<ShellJoint>& out) {
    std::map<int, int> partOf;
    for (size_t pi = 0; pi < parts.size(); ++pi)
        for (int w : parts[pi].walls) partOf[w] = int(pi);
    std::map<std::pair<int, int>, int> jointOf;
    for (size_t j = 0; j < joints_.size(); ++j) jointOf[{joints_[j].w1, joints_[j].w2}] = int(j);
    auto jointBetween = [&](int a, int b) {
        auto it = jointOf.find(std::minmax(a, b));
        return it == jointOf.end() ? -1 : it->second;
    };
    auto isFlange = [&](int j) { return j >= 0 && !out[size_t(j)].bend && method_[size_t(j)] == JointMethod::Flange; };
    const BoltFlangeSpec& fs = prm_.flange;
    const double dh = fs.holeDiameter > 0 ? fs.holeDiameter : fs.d + 0.5;
    const double e = fs.offset < 0 ? 2 * dh : fs.offset;
    const double flat = fs.width - T_ - r_;
    const double yc = T_ + r_ + flat / 2;
    const double eps = SHEET_REC_TOL * 10;
    for (size_t j = 0; j < joints_.size(); ++j) {
        ShellJoint& sj = out[j];
        if (!isFlange(int(j))) continue;
        if (flat < 2 * dh - SHEET_REC_TOL) return Error("SHEET_SPLIT").with("detail", std::string("flange")).with("name", joints_[j].key);
        const int P = top_[j], N = neighbourOf(int(j), P);
        Built& bP = built[size_t(partOf.at(P))];
        Built& bN = built[size_t(partOf.at(N))];
        const int pp = bP.pieceOf.at(P), np = bN.pieceOf.at(N);
        const bool byFeature = prm_.tabSlotFeatures && partOf.at(P) != partOf.at(N);
        sj.tabFeature = byFeature;
        const Transform3 FP = bP.foldOf.at(P), FN = bN.foldOf.at(N);
        auto LP = jointLine(int(j), P, bP.sideAOf.at(P), FP);
        auto LN = jointLine(int(j), N, bN.sideAOf.at(N), FN);
        if (!LP) return LP.error();
        if (!LN) return LN.error();
        const double L0 = boundary(*LP, int(j), P, false);
        const Point3 O = FP * Vec3(LP->o.x(), LP->o.y(), 0);
        const Vec3 D = (FP.linear() * Vec3(LP->dir.x(), LP->dir.y(), 0)).normalized();
        auto param = [&](const Point3& q) { return (q - O).dot(D); };
        auto flatOn = [&](const Transform3& F, const Point3& q) { return xy(F.inverse() * q); };
        const Point2 oP = LP->o + (L0 - eps) * LP->out;
        const Point2 oN = LN->o + (LN->farS - yc) * LN->out;
        const auto ivP = longestInside(bP.model.pieces[size_t(pp)], oP, LP->dir);
        const auto ivN = longestInside(bN.model.pieces[size_t(np)], oN, LN->dir);
        if (!ivP || !ivN) {
            warnings_.push_back(Error("SHEET_FLANGE_SHORT").with("name", joints_[j].key).with("actual", 0.0));
            continue;
        }
        auto worldOf = [](const Transform3& F, const Point2& p) { return Point3(F * Vec3(p.x(), p.y(), 0)); };
        double p0 = param(worldOf(FP, oP + ivP->first * LP->dir)), p1 = param(worldOf(FP, oP + ivP->second * LP->dir));
        double n0 = param(worldOf(FN, oN + ivN->first * LN->dir)), n1 = param(worldOf(FN, oN + ivN->second * LN->dir));
        if (p0 > p1) std::swap(p0, p1);
        if (n0 > n1) std::swap(n0, n1);
        double u0 = std::max(p0, n0), u1 = std::min(p1, n1);
        const double mid0 = (u0 + u1) / 2;
        for (int Z = 0; Z < int(walls_.size()); ++Z) {
            if (Z == P || Z == N) continue;
            const int jPZ = jointBetween(P, Z), jNZ = jointBetween(N, Z);
            if (jPZ < 0 || jNZ < 0) continue;
            const Wall& W = walls_[size_t(Z)];
            if (!parallelDirs(normal(W.A), D)) continue;
            const double ta = param(t_.surf[size_t(W.A)].point), tb = param(t_.surf[size_t(W.B)].point);
            double extra = 0;
            if ((isFlange(jPZ) && top_[size_t(jPZ)] == P) || (isFlange(jNZ) && top_[size_t(jNZ)] == N)) extra = std::max(extra, T_ + r_);
            if (out[size_t(jPZ)].bend || out[size_t(jNZ)].bend) extra = std::max(extra, r_);
            if (isFlange(jNZ) && top_[size_t(jNZ)] == Z && joints_[j].key > joints_[size_t(jNZ)].key) extra = std::max(extra, fs.width - T_);
            const double sz = fs.gap + extra;
            if (std::min(ta, tb) >= mid0) u1 = std::min(u1, std::min(ta, tb) - sz);
            else if (std::max(ta, tb) <= mid0) u0 = std::max(u0, std::max(ta, tb) + sz);
        }
        sj.lineStart = O, sj.lineDir = D;
        sj.flangeFrom = u0, sj.flangeTo = u1;
        if (u1 - u0 < SHEET_MIN_LENGTH) {
            warnings_.push_back(Error("SHEET_FLANGE_SHORT").with("name", joints_[j].key).with("actual", std::max(0.0, u1 - u0)));
            continue;
        }
        const std::string tP = walls_[size_t(P)].tag, tN = walls_[size_t(N)].tag;
        Piece bp;
        bp.kind = Piece::Kind::Bend;
        bp.parent = pp;
        bp.out = LP->out;
        bp.axis = rot90(bp.out);
        bp.origin = LP->o + L0 * LP->out;
        bp.angle = PI_ / 2, bp.radius = r_, bp.up = LP->aFar;
        bp.ba = bendAllowance(bp.angle, r_, params_);
        auto wOf = [&](double u) { return (flatOn(FP, O + u * D) - bp.origin).dot(bp.axis); };
        const double w0 = std::min(wOf(u0), wOf(u1)), w1 = std::max(wOf(u0), wOf(u1));
        const std::string bt = "fb" + tP + tN, ft = "f" + tP + tN;
        bp.faceIn = bt + "i", bp.faceOut = bt + "o", bp.faceL = bt + "l", bp.faceR = bt + "r", bp.faceS = bt + "s", bp.faceE = bt + "e";
        bp.w0 = w0, bp.w1 = w1;
        bp.region = bendRect(bp.origin, bp.axis, bp.out, w0, w1, 0, bp.ba, bp.faceS, bp.faceE, bp.faceL, bp.faceR);
        Model& mP = bP.model;
        mP.pieces.push_back(bp);
        const int bpi = int(mP.pieces.size()) - 1;
        Piece fl;
        fl.kind = Piece::Kind::Wall;
        fl.parent = bpi;
        fl.faceA = ft + "a", fl.faceB = ft + "b";
        fl.region = rect(bp.origin, bp.axis, bp.out, w0, w1, bp.ba, bp.ba + flat, ft + "s", ft + "e", ft + "l", ft + "r");
        mP.pieces.push_back(std::move(fl));
        const int fi = int(mP.pieces.size()) - 1;
        const Wall& WN = walls_[size_t(N)];
        const Point3 gP = kernel::measure(k_).faceCentroid(S_, walls_[size_t(P)].A);
        const double da = std::abs(normal(WN.A).dot(gP - t_.surf[size_t(WN.A)].point));
        const double db = std::abs(normal(WN.B).dot(gP - t_.surf[size_t(WN.B)].point));
        const int nearN = da <= db ? WN.A : WN.B;
        const int contactN = fs.outside ? (nearN == WN.A ? WN.B : WN.A) : nearN;
        const int freeN = contactN == WN.A ? WN.B : WN.A;
        const bool innerIsA = !LP->aFar;
        const bool contactIsA = fs.outside ? innerIsA : !innerIsA;
        sj.headFace = ft + (contactIsA ? "b" : "a");
        sj.nutFace = tN + (freeN == WN.A ? "a" : "b");
        const double L = u1 - u0;
        std::vector<double> at;
        int n = fs.count > 0 ? fs.count : std::max(1, int(std::floor((L - 2 * e) / fs.pitch + 1e-9)) + 1);
        if (L < 2 * e || n == 1) at.push_back(u0 + L / 2);
        else
            for (int i = 0; i < n; ++i) at.push_back(u0 + e + i * (L - 2 * e) / (n - 1));
        const Vec3 nC = normal(contactN);
        const Point3 pC = t_.surf[size_t(contactN)].point;
        bool skipped = false;
        for (size_t i = 0; i < at.size(); ++i) {
            const double u = at[i];
            const Point2 cF = bp.origin + wOf(u) * bp.axis + (bp.ba + flat / 2) * bp.out;
            const double q = (flatOn(FN, O + u * D) - LN->o).dot(LN->dir);
            const Point2 cN = LN->o + q * LN->dir + (LN->farS - yc) * LN->out;
            auto inside = [&](const Piece& pc, const Point2& c) {
                for (const Vec2& dv : {Vec2(0, 0), Vec2(1, 0), Vec2(-1, 0), Vec2(0, 1), Vec2(0, -1)})
                    if (!insidePiece(pc, c + (dh / 2) * dv, -SHEET_MATCH_TOL)) return false;
                return true;
            };
            if (!inside(mP.pieces[size_t(fi)], cF) || !inside(bN.model.pieces[size_t(np)], cN)) {
                skipped = true;
                continue;
            }
            const std::string no = std::to_string(i + 1);
            PieceOp hf;
            hf.kind = PieceOp::Kind::Subtract;
            hf.region = circleRegion(cF, dh / 2, ft + "h" + no);
            mP.pieces[size_t(fi)].ops.push_back(std::move(hf));
            PieceOp hn;
            hn.kind = PieceOp::Kind::Subtract;
            hn.region = circleRegion(cN, dh / 2, tN + tP + "h" + no);
            bN.model.pieces[size_t(np)].ops.push_back(std::move(hn));
            const Point3 w = worldOf(FN, cN);
            const Point3 foot = w - (w - pC).dot(nC) * nC;
            sj.boltPoints.push_back(foot + T_ * nC);
            ++sj.holes;
        }
        if (skipped) warnings_.push_back(Error("SHEET_FLANGE_HOLE_SKIPPED").with("name", joints_[j].key));
    }
    return okStatus();
}

Result<ShellLayout> Splitter::run() {
    if (auto st = findWalls(); !st) return st.error();
    if (auto st = findJoints(); !st) return st.error();
    const int nw = int(walls_.size());
    std::vector<int> order(static_cast<size_t>(nw));
    for (int i = 0; i < nw; ++i) order[size_t(i)] = i;
    std::set<std::string> prevRoots(prm_.roots.begin(), prm_.roots.end());
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        const bool ra = prevRoots.count(walls_[size_t(a)].key) > 0, rb = prevRoots.count(walls_[size_t(b)].key) > 0;
        if (ra != rb) return ra;
        if (std::abs(walls_[size_t(a)].area - walls_[size_t(b)].area) > SHEET_REC_TOL * std::max(1.0, walls_[size_t(a)].area))
            return walls_[size_t(a)].area > walls_[size_t(b)].area;
        return walls_[size_t(a)].key < walls_[size_t(b)].key;
    });
    std::vector<int> partOfWall(static_cast<size_t>(nw), -1);
    std::set<int> bendSet;
    std::vector<Tree> trees;
    std::vector<Built> built;
    auto allowedBend = [&](int j, bool& forced) {
        forced = false;
        const std::string& key = joints_[size_t(j)].key;
        if (joints_[size_t(j)].stem >= 0) return false;
        if (auto it = prm_.joints.find(key); it != prm_.joints.end() && it->second.bend) {
            forced = *it->second.bend;
            if (!*it->second.bend) return false;
        }
        if (prm_.allJoints && !forced) return false;
        if (!forced)
            if (auto it = prm_.layout.find(key); it != prm_.layout.end() && !it->second) return false;
        return true;
    };
    for (int root : order) {
        if (partOfWall[size_t(root)] >= 0) continue;
        if (cancelled(cancel_)) return Error("KERNEL_CANCELLED");
        const int pi = int(trees.size());
        Tree tr;
        tr.root = root;
        partOfWall[size_t(root)] = pi;
        auto cur = buildPart(tr, bendSet);
        if (!cur) return cur.error();
        std::deque<int> queue = {root};
        while (!queue.empty()) {
            const int W = queue.front();
            queue.pop_front();
            std::vector<int> js = jointsOf_[size_t(W)];
            std::sort(js.begin(), js.end());
            for (int j : js) {
                const int C = neighbourOf(j, W);
                if (partOfWall[size_t(C)] >= 0) continue;
                bool forced = false;
                if (!allowedBend(j, forced)) continue;
                (void)forced;
                Tree t2 = tr;
                t2.bends.push_back({j, C});
                std::set<int> b2 = bendSet;
                b2.insert(j);
                auto cand = buildPart(t2, b2);
                if (cand && flatOk(cand->model)) {
                    tr = std::move(t2);
                    bendSet = std::move(b2);
                    cur = std::move(cand);
                    partOfWall[size_t(C)] = pi;
                    queue.push_back(C);
                }
            }
        }
        trees.push_back(tr);
        built.push_back(std::move(*cur));
    }
    for (size_t j = 0; j < joints_.size(); ++j) {
        if (bendSet.count(int(j))) continue;
        auto it = prm_.joints.find(joints_[j].key);
        if (it != prm_.joints.end() && it->second.bend && *it->second.bend)
            warnings_.push_back(Error("SHEET_SPLIT_BEND").with("name", joints_[j].key));
    }
    for (size_t pi = 0; pi < trees.size(); ++pi) {
        auto b = buildPart(trees[pi], bendSet);
        if (!b) return b.error();
        built[pi] = std::move(*b);
    }
    ShellLayout out;
    out.thickness = T_;
    for (const auto& w : walls_) out.walls.push_back({w.key, w.tag, w.A, w.B, w.area});
    for (size_t j = 0; j < joints_.size(); ++j) {
        ShellJoint sj;
        sj.key = joints_[j].key;
        sj.w1 = joints_[j].w1, sj.w2 = joints_[j].w2;
        sj.bend = bendSet.count(int(j)) > 0;
        sj.method = method_[j];
        sj.top = sj.bend ? -1 : top_[j];
        sj.length = joints_[j].length;
        if (!sj.bend) {
            const int P = top_[j], N = neighbourOf(int(j), P);
            auto nearFace = [&](int w, int other) {
                const Wall& W = walls_[size_t(w)];
                const Point3 g = kernel::measure(k_).faceCentroid(S_, walls_[size_t(other)].A);
                const double da = std::abs(normal(W.A).dot(g - t_.surf[size_t(W.A)].point));
                const double db = std::abs(normal(W.B).dot(g - t_.surf[size_t(W.B)].point));
                return W.tag + (da <= db ? "a" : "b");
            };
            sj.topFace = nearFace(P, N);
            sj.lowerFace = nearFace(N, P);
            if (joints_[j].fillet >= 0) {
                sj.topFace = "h" + walls_[size_t(P)].tag + walls_[size_t(N)].tag + "e";
                sj.lowerFace = "h" + walls_[size_t(N)].tag + walls_[size_t(P)].tag + "e";
            }
        }
        out.joints.push_back(sj);
    }
    for (size_t pi = 0; pi < trees.size(); ++pi) {
        ShellPart p;
        p.key = walls_[size_t(trees[pi].root)].key;
        p.walls.push_back(trees[pi].root);
        for (const auto& [j, C] : trees[pi].bends) p.walls.push_back(C);
        out.parts.push_back(std::move(p));
    }
    addTabs(out.parts, built, out.joints);
    if (auto st = addFlanges(out.parts, built, out.joints); !st) return st.error();
    for (size_t pi = 0; pi < built.size(); ++pi) out.parts[pi].model = std::move(built[pi].model);
    {
        std::map<std::pair<int, int>, int> jointOf;
        for (size_t j = 0; j < joints_.size(); ++j) jointOf[{joints_[j].w1, joints_[j].w2}] = int(j);
        auto jt = [&](int a, int b) {
            auto it = jointOf.find(std::minmax(a, b));
            return it == jointOf.end() ? -1 : it->second;
        };
        for (int a = 0; a < nw; ++a)
            for (int b = a + 1; b < nw; ++b)
                for (int c = b + 1; c < nw; ++c) {
                    const int ab = jt(a, b), bc = jt(b, c), ac = jt(a, c);
                    if (ab < 0 || bc < 0 || ac < 0 || bendSet.count(ab) || bendSet.count(bc) || bendSet.count(ac)) continue;
                    auto lowerBoth = [&](int w, int j1, int j2) { return top_[size_t(j1)] != w && top_[size_t(j2)] != w; };
                    if (lowerBoth(a, ab, ac) || lowerBoth(b, ab, bc) || lowerBoth(c, bc, ac)) continue;
                    out.warnings.push_back(Error("SHEET_SPLIT_CORNER").with("name", joints_[size_t(std::min({ab, bc, ac}))].key));
                }
    }
    out.warnings.insert(out.warnings.begin(), warnings_.begin(), warnings_.end());
    return out;
}

}

Result<ShellLayout> shellSheets(const kernel::Kernel& k, const kernel::Shape& S, const std::vector<std::string>& bases,
                                const ShellParams& params, const Cancel* cancel) {
    Splitter sp(k, S, bases, params, cancel);
    return sp.run();
}

void relabelModel(Model& m, const std::function<std::string(const std::string&)>& fn) {
    auto region = [&](Region& r) {
        for (auto& s : r.outer) s.label = fn(s.label);
        for (auto& h : r.holes)
            for (auto& s : h) s.label = fn(s.label);
    };
    for (auto& p : m.pieces) {
        region(p.region);
        for (auto& op : p.ops) {
            region(op.region);
            for (auto& mr : op.minus) region(mr);
        }
        for (std::string* s : {&p.faceA, &p.faceB, &p.faceIn, &p.faceOut, &p.faceL, &p.faceR, &p.faceS, &p.faceE})
            if (!s->empty()) *s = fn(*s);
    }
    for (auto& c : m.cuts) region(c.region);
}

}
