// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "freeform/freeform_export.h"

#include "base_error/error.h"
#include "base_geom/math.h"

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::freeform {

inline constexpr int FREEFORM_MAX_CELLS = 2000;
inline constexpr int FREEFORM_MAX_DIVISIONS = 20;
inline constexpr int FREEFORM_MAX_LEVEL = 5;
inline constexpr int FREEFORM_PREVIEW_LEVEL = 2;
inline constexpr double FREEFORM_SYMMETRY_TOL = 1e-6;
inline constexpr double FREEFORM_PLANE_ANGLE_TOL = 1e-6;
inline constexpr double FREEFORM_G1_TOL = 0.5;
inline constexpr double FREEFORM_G2_REL = 0.1;
inline constexpr double FREEFORM_G2_ABS = 1e-3;

struct CONSTRUE_FREEFORM_API IdLess {
    bool operator()(const std::string& a, const std::string& b) const;
};
using Edge = std::pair<std::string, std::string>;
CONSTRUE_FREEFORM_API Edge edgeOf(const std::string& a, const std::string& b);

struct Cage {
    std::map<std::string, Point3, IdLess> nodes;
    std::map<std::string, std::array<std::string, 8>, IdLess> cells;
    std::set<Edge> creases;
};

CONSTRUE_FREEFORM_API const std::array<int, 4>& sideCorners(int s);

struct Side {
    std::string key;
    std::string cell;
    int side = 0;
    std::array<std::string, 4> nodes;
};
CONSTRUE_FREEFORM_API std::vector<Side> outerSides(const Cage& cage);
CONSTRUE_FREEFORM_API Status validateCage(const Cage& cage);

CONSTRUE_FREEFORM_API Result<Cage> boxCage(const Point3& origin, const Vec3& x, const Vec3& y, double a, double b, double c, int nx, int ny, int nz);

struct Mirror {
    Point3 point = Point3::Zero();
    Vec3 normal = Vec3::UnitX();
    std::map<std::string, std::string, IdLess> pairs;
};

CONSTRUE_FREEFORM_API Result<std::pair<Cage, Mirror>> enableSymmetry(const Cage& cage, const std::vector<Mirror>& others, const Point3& point,
                                               const Vec3& normal);
CONSTRUE_FREEFORM_API Status checkPlanes(const std::vector<Mirror>& mirrors);
CONSTRUE_FREEFORM_API Cage symmetrize(const Cage& cage, const std::vector<Mirror>& mirrors);
CONSTRUE_FREEFORM_API std::vector<std::string> orbit(const std::vector<Mirror>& mirrors, const std::string& node);

CONSTRUE_FREEFORM_API Result<Cage> moveNodes(const Cage& cage, const std::vector<Mirror>& mirrors, const std::map<std::string, Point3, IdLess>& moves);
CONSTRUE_FREEFORM_API Cage previewMoves(const Cage& cage, const std::vector<Mirror>& mirrors, const std::map<std::string, Point3, IdLess>& moves);

struct AddCellResult {
    Cage cage;
    std::vector<Mirror> mirrors;
    std::map<std::string, std::string> faceNames;
    std::vector<std::string> newCells;
    int next = 0;
};
CONSTRUE_FREEFORM_API Result<AddCellResult> addCell(const Cage& cage, const std::vector<Mirror>& mirrors, const std::map<std::string, std::string>& faceNames,
                              const std::string& side, double depth, int next);

struct RemoveCellResult {
    Cage cage;
    std::vector<Mirror> mirrors;
    std::map<std::string, std::string> faceNames;
    std::vector<std::string> removedNodes;
};
CONSTRUE_FREEFORM_API Result<RemoveCellResult> removeCell(const Cage& cage, const std::vector<Mirror>& mirrors,
                                    const std::map<std::string, std::string>& faceNames, const std::string& cell);

struct TargetGeom {
    enum class Kind { Point, Curve, Plane };
    Kind kind = Kind::Point;
    Point3 point = Point3::Zero();
    Point3 planePoint = Point3::Zero();
    Vec3 planeNormal = Vec3::UnitZ();
    std::function<std::pair<Point3, double>(const Point3& p)> closest;
};

struct Binding {
    enum class Kind { Node, SurfacePoint, Edge, Flat };
    std::string id, name;
    Kind kind = Kind::Node;
    std::vector<std::string> nodes;
    std::string side;
    double u = 0.5, v = 0.5;
    bool fold = false;
    std::optional<TargetGeom> target;
};

CONSTRUE_FREEFORM_API std::set<Edge> sharpEdges(const Cage& cage, const std::vector<Binding>& bindings);
CONSTRUE_FREEFORM_API Status checkBinding(const Cage& cage, const Binding& b);
CONSTRUE_FREEFORM_API Result<Cage> solveBindings(const Cage& cage, const std::vector<Mirror>& mirrors, const std::vector<Binding>& bindings, int level);

struct Curve {
    int degree = 3;
    std::vector<double> knots;
    std::vector<Point3> poles;
};
struct Surface {
    int degree = 3;
    std::vector<double> knots;
    int n = 0;
    std::vector<Point3> poles;
};

struct FaceGeom {
    Side side;
    Surface surface;
    Point3 inside = Point3::Zero();
    Vec3 outward = Vec3::UnitZ();
};
struct EdgeGeom {
    Edge nodes;
    Curve curve;
    bool sharp = false;
};
struct SeamWorst {
    double g1 = 0;
    double g2 = 0;
    bool g2ok = true;
};
struct SeamReport {
    std::map<std::string, SeamWorst> worst;
    std::vector<std::pair<Edge, std::string>> kinds;
};
struct Conversion {
    int level = 2;
    double deviation = 0;
    std::map<std::string, Point3, IdLess> vertices;
    std::vector<FaceGeom> faces;
    std::vector<EdgeGeom> edges;
    SeamReport seams;
};
CONSTRUE_FREEFORM_API Result<Conversion> convert(const Cage& cage, const std::set<Edge>& sharp, double tolerance, int fixedLevel = 0);
CONSTRUE_FREEFORM_API std::vector<std::string> badCells(const Cage& cage);

CONSTRUE_FREEFORM_API Point3 surfacePoint(const Cage& cage, const std::set<Edge>& sharp, const std::string& key, double u, double v, int level);

struct PreviewMesh {
    std::vector<Point3> vertices;
    std::vector<Vec3> normals;
    std::vector<std::array<int, 3>> triangles;
};
CONSTRUE_FREEFORM_API PreviewMesh previewMesh(const Cage& cage, const std::set<Edge>& sharp, int level);

struct SidePick {
    std::string side;
    double u = 0, v = 0, distance = 0;
};
CONSTRUE_FREEFORM_API std::optional<SidePick> pickSide(const Conversion& conv, const Point3& p);

}
