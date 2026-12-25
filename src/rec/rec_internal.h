// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "rec/recognize.h"
#include "base_geom/constants.h"
#include "kernel/history.h"
#include "kernel/kernel_fwd.h"
#include "kernel/profile.h"
#include "kernel/queries.h"
#include "kernel/shape.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace construe::rec::detail {

struct Topo {
    const kernel::Kernel& k;
    kernel::Shape s;
    kernel::CanonicalTopology ct;
    std::vector<kernel::SurfaceInfo> surf;
    std::vector<std::vector<int>> faceLE;
    std::vector<kernel::CurveInfo> curve;
    std::vector<bool> seam;

    Topo(const kernel::Kernel& kk, const kernel::Shape& sh);
    int faces() const { return int(surf.size()); }
    int other(int le, int f) const {
        const auto [a, b] = ct.logicalEdges[size_t(le)].faces;
        return a == f ? b : a;
    }
    Point3 edgePoint(int le) const;
    bool smooth(int le) const;
    EdgeKey key(int le) const;
    bool ruledAlong(int f, const Vec3& d) const;
};

std::vector<Point3> facePoints(const kernel::Kernel& k, const kernel::Shape& s, const std::vector<int>& faces);

bool levelsFor(const Topo& t, const Vec3& d, std::vector<double>& lv, std::vector<int>* tilted = nullptr);

inline bool parallel(const Vec3& a, const Vec3& b, double tol = REC_ANGLE_TOL) { return a.normalized().cross(b.normalized()).norm() <= tol; }
inline bool perpendicular(const Vec3& a, const Vec3& b, double tol = REC_ANGLE_TOL) { return std::abs(a.normalized().dot(b.normalized())) <= tol; }
inline double distToLine(const Point3& p, const Point3& o, const Vec3& a) { return (p - o).cross(a.normalized()).norm(); }
double& bodyTolerance();
inline double axisTol() { return std::max(REC_LIN_TOL * 10, REC_AXIS_TOL_FACTOR * bodyTolerance()); }
inline double radiusTol() { return std::max(REC_LIN_TOL, bodyTolerance()); }
inline bool coaxial(const Point3& o1, const Vec3& a1, const Point3& o2, const Vec3& a2) {
    return parallel(a1, a2) && distToLine(o2, o1, a1) <= axisTol();
}
inline bool coneOnAxis(const Point3& o, const Vec3& a, const Point3& apex, const Vec3& dir) {
    return a.normalized().cross(dir.normalized()).norm() <= REC_CONE_ANGLE_TOL && distToLine(apex, o, a) <= REC_CONE_AXIS_TOL;
}
inline bool revolutionAxis(const kernel::SurfaceInfo& si, Point3& o, Vec3& a) {
    using K = kernel::SurfaceInfo::Kind;
    if (si.kind == K::Cylinder || si.kind == K::Cone || si.kind == K::Torus || (si.kind == K::Other && si.otherKind == "revolution")) {
        o = si.point;
        a = si.dir.normalized();
        return true;
    }
    return false;
}
inline bool samePiece(const kernel::SurfaceInfo& a, const kernel::SurfaceInfo& b) {
    using K = kernel::SurfaceInfo::Kind;
    if (a.kind != b.kind) return false;
    if (a.kind == K::Plane) return parallel(a.dir, b.dir) && std::abs((b.point - a.point).dot(a.dir.normalized())) <= axisTol();
    if (a.kind == K::Cylinder || a.kind == K::Cone)
        return coaxial(a.point, a.dir, b.point, b.dir) && std::abs(b.radius - a.radius) <= radiusTol() &&
               std::abs(b.halfAngle - a.halfAngle) <= 1e-9 && b.convex == a.convex &&
               (a.kind != K::Cone || (b.point - a.point).norm() <= axisTol());
    if (a.kind == K::Torus)
        return parallel(a.dir, b.dir) && (b.point - a.point).norm() <= axisTol() &&
               std::abs(b.radius - a.radius) <= radiusTol() &&
               std::abs(b.minorRadius - a.minorRadius) <= radiusTol() && b.convex == a.convex;
    if (a.kind == K::Sphere)
        return (b.point - a.point).norm() <= axisTol() && std::abs(b.radius - a.radius) <= radiusTol();
    return false;
}
bool concaveEdge(const Topo& t, int le);
Plane planeFrom(const Point3& o, const Vec3& n);
inline std::vector<Point2> curveEnds(const kernel::Curve2& c) {
    using C2 = kernel::Curve2::Kind;
    if (c.kind == C2::Line || c.kind == C2::Spline) return {c.p1, c.p2};
    if (c.kind == C2::Arc) return {c.start, c.end};
    return {};
}
bool sameCurve(const kernel::Curve2& a, const kernel::Curve2& b, double tol);

struct Budget {
    int removals = 0;
    bool exhausted = false;
    const Cancel* cancel = nullptr;
};
Budget& budget();
bool spendRemoval();
inline bool stopped() { return budget().exhausted || cancelled(budget().cancel); }
std::optional<kernel::OpResult> removeChecked(const kernel::Kernel& k, const kernel::Shape& s, const std::vector<int>& faces);
std::vector<kernel::Curve2> sectionDifference(const std::vector<kernel::Curve2>& a, const std::vector<kernel::Curve2>& b);
std::vector<kernel::Curve2> sectionExtra(const std::vector<kernel::Curve2>& a, const std::vector<kernel::Curve2>& b);
kernel::Shape removeRevolvedHoles(const kernel::Kernel& k, kernel::Shape s, std::vector<Op>& ops);
std::vector<kernel::Curve2> mergePieces(std::vector<kernel::Curve2> cs);
kernel::Curve2 splineAsPrimitive(kernel::Curve2 c);
std::optional<std::vector<kernel::Curve2>> exactSection(const kernel::Kernel& k, const Topo& t, const Plane& p);

std::vector<Op> decomposeBase(const kernel::Kernel& k, const kernel::Shape& core, std::string& kind, std::vector<Note>& notes, bool simple);
std::optional<kernel::Shape> applyOp(const kernel::Kernel& k, const kernel::Shape& body, const Op& op);
std::optional<Op> revolveBase(const kernel::Kernel& k, const kernel::Shape& s);
std::optional<std::vector<kernel::Curve2>> halfProfile(const kernel::Kernel& k, const kernel::Shape& s, const Plane& p);
std::optional<kernel::Profile> profileFromCurves(const Plane& p, const std::vector<kernel::Curve2>& curves);
std::optional<kernel::Shape> revolveSolid(const kernel::Kernel& k, const Plane& p, const std::vector<kernel::Curve2>& curves,
                                          const Point3& origin, const Vec3& dir);

struct RevolveCuts {
    kernel::Shape restored;
    Op revolve;
    std::vector<std::pair<Op, kernel::Shape>> cuts;
    Point3 axisOrigin = Point3::Zero();
    Vec3 axisDir = Vec3::UnitY();
};
std::optional<RevolveCuts> removeRevolveCuts(const kernel::Kernel& k, const kernel::Shape& core, std::vector<Note>& notes);
std::optional<RevolveCuts> revolveCutsBySection(const kernel::Kernel& k, const kernel::Shape& core, std::vector<Note>& notes);
std::vector<std::pair<std::vector<Op>, kernel::Shape>> groupRevolveCuts(const RevolveCuts& rc);

std::vector<EdgeKey> edgeKeys(const Topo& t, const std::vector<int>& les);

struct BlendFace {
    int face = 0;
    double size = 0;
    int g1 = -1, g2 = -1;
    int rail1 = -1, rail2 = -1;
};
std::vector<BlendFace> blendFaces(const Topo& t);
std::optional<kernel::Shape> fillBlends(const Topo& t, const std::vector<BlendFace>& faces, double* expected = nullptr);
std::optional<double> chamferSize(const Topo& t, const BlendFace& b);
std::optional<std::pair<kernel::Shape, Op>> sharpenStep(const Topo& t, const std::vector<BlendFace>& faces, bool chamfer, double size, bool chains = false);
struct Step {
    std::vector<Op> ops;
    kernel::Shape before;
};
struct Peel {
    kernel::Shape core;
    std::vector<std::pair<Op, kernel::Shape>> texts;
    std::vector<Step> steps;
    std::vector<Op> holes;
    kernel::Shape beforeHoles;
    std::optional<std::pair<Op, kernel::Shape>> loft;
};
struct RibbonPiece {
    int face = -1, g1 = -1, g2 = -1;
    std::vector<int> side1, side2;
    bool smooth = false;
};
std::vector<RibbonPiece> ribbonPieces(const Topo& t);
kernel::Shape removeRibbons(const kernel::Kernel& k, kernel::Shape s, std::vector<Step>& steps, std::vector<Note>& notes);
Peel peelBody(const kernel::Kernel& k, const kernel::Shape& body, std::vector<Note>& notes);
struct CoreSplit {
    kernel::Shape core;
    std::vector<Op> base;
    std::string kind = "none";
    std::vector<std::pair<std::vector<Op>, kernel::Shape>> cutBlocks;
    bool layered = false;
};
CoreSplit splitCore(const kernel::Kernel& k, const kernel::Shape& core, std::vector<Note>& notes);
struct ShellBase {
    kernel::Shape solid;
    Op op;
};
std::optional<ShellBase> shellBase(const kernel::Kernel& k, const kernel::Shape& core);
struct DraftedCore {
    kernel::Shape body;
    Op op;
};
std::optional<DraftedCore> undraftCore(const kernel::Kernel& k, const kernel::Shape& core);
struct RibRemoval {
    kernel::Shape rest;
    Op op;
};
std::optional<RibRemoval> removeRib(const kernel::Kernel& k, const kernel::Shape& core);

struct SearchLevel {
    Peel peel;
    std::vector<Op> ops;
    kernel::Shape restored;
};
struct SearchResult {
    std::vector<SearchLevel> levels;
    CoreSplit core;
    std::vector<Note> notes;
};
double planCost(const Peel& peel, const std::vector<Op>& base);
void tracePlan(const kernel::Kernel& k, const Plan& plan);
bool needsSearch(const CoreSplit& split);
struct SearchStats {
    long work = 0;
    long solvedAt = -1;
    long lastExpansion = -1;
    int expanded = 0;
};
std::optional<SearchResult> searchHistory(const kernel::Kernel& k, const Peel& root, const CoreSplit& split, std::vector<Note>& notes,
                                          SearchStats* stats = nullptr);

struct TextRemoval {
    kernel::Shape restored;
    Op op;
};
std::optional<TextRemoval> removeText(const kernel::Kernel& k, const kernel::Shape& body, std::vector<Note>& notes);
struct LoftRemoval {
    kernel::Shape restored;
    Op op;
};
std::optional<LoftRemoval> removeLoft(const kernel::Kernel& k, const kernel::Shape& body, std::vector<Note>& notes);
std::optional<Op> loftBase(const kernel::Kernel& k, const kernel::Shape& core);
std::optional<Op::Text> fitText(const std::vector<kernel::Curve2>& curves);
std::vector<Op::Text> fitTextRows(const std::vector<kernel::Curve2>& curves);
bool curvedLettering(const std::vector<kernel::Curve2>& curves);

struct Motion {
    bool rotate = false;
    double angle = 0;
    Vec3 shift = Vec3::Zero();
};
struct PatternFit {
    size_t seed = 0;
    bool circular = false;
    Point3 origin = Point3::Zero();
    Vec3 axis = Vec3::UnitY();
    int count = 0;
    std::vector<Op::Direction> linear;
    std::vector<Motion> motion;
};
inline bool lexLess3(const Point3& a, const Point3& b) {
    for (int i = 0; i < 3; ++i)
        if (std::abs(a[i] - b[i]) > REC_LIN_TOL * 10) return a[i] < b[i];
    return false;
}
std::optional<PatternFit> fitPattern(const std::vector<Point3>& pts, const Vec3& n);
std::vector<Op> splitPatterns(const std::vector<Op>& block);
std::vector<Op> copiesOfOperations(const std::vector<Op>& block);
void mergeLevelOps(Plan& plan);
struct DatumDirection {
    const char* id;
    Vec3 dir;
};
const std::array<DatumDirection, 3>& datumPlaneNormals();
const std::array<DatumDirection, 3>& datumAxisDirections();
inline Point3 reflect(const Point3& p, const Vec3& n) { return p - 2 * p.dot(n) * n; }
inline Vec3 rotateAbout(const Vec3& v, const Vec3& ax, double th) {
    return v * std::cos(th) + ax.cross(v) * std::sin(th) + ax * ax.dot(v) * (1 - std::cos(th));
}

}
