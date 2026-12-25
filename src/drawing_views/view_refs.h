// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_views/drawing_views_export.h"
#include "drawing_views/flat_view.h"
#include "drawing_views/sheet_views.h"

#include "base_error/error.h"
#include "base_geom/geom2.h"
#include "base_json/json.h"
#include "doc/types.h"
#include "kernel/queries.h"
#include "regen/part_model.h"

#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::drawing {

namespace contract {
inline constexpr double DIM_EPS = 1e-6;
inline constexpr double DIM_PARALLEL_TOL = 1e-9;
}
using namespace contract;

inline constexpr double DIM_FACE_TOL = 1e-5;
inline constexpr double DIM_CURVE_DEFLECTION = 0.01;

namespace detail {

struct AnnotationFace {
    int entry = 0;
    Point3 anchor = Point3::Zero();
    Vec3 normal = Vec3::UnitZ();
    kernel::SurfaceInfo surface;
};
CONSTRUE_DRAWING_VIEWS_API std::optional<AnnotationFace> resolveAnnotationFace(const kernel::Kernel& k, const regen::PartState& s, const std::string& faceName);

}

namespace dimdetail {

CONSTRUE_DRAWING_VIEWS_API Error badRefs(const char* detail);

struct RefGeom {
    enum class Kind { Point, Segment, Circle, Arc, Curve };
    Kind kind = Kind::Point;
    Point2 a{0, 0}, b{0, 0};
    Point2 center{0, 0};
    double radius = 0, start = 0, end = 0;
    Point3 p1 = Point3::Zero(), p2 = Point3::Zero();
    Vec3 dir3 = Vec3::Zero();
    double depth = 0, depthMin = 0;
    int edgeEntry = -1;
    int faceEntry = -1;
    int vertexEntry = -1;
    bool edgeOn = false;
    double edgeOnRadius = 0;
    double cylRadius = 0;
    double halfWidth = 0;
    int side = 0;
    std::string gear;
    bool meridian = false;
    std::string arc;
    kernel::CurveSet set;
    int body = -1;
    Vec3 axis3 = Vec3::Zero();
    bool pointLike() const { return kind == Kind::Point || kind == Kind::Circle || kind == Kind::Arc; }
    Point2 point() const { return kind == Kind::Point ? a : center; }
};

struct SketchFit {
    std::vector<doc::SheetDimension> forms;
    const Json* fit = nullptr;
    std::optional<Json> resolved;
    const Json& tolerance() const { return resolved ? *resolved : *fit; }
};
using SketchFits = std::vector<SketchFit>;
SketchFits sketchFits(const doc::Document& md, const doc::Element& el, const regen::PartState& st, const kernel::Kernel& k);
using FitCache = std::map<std::string, std::shared_ptr<const SketchFits>>;

struct Ctx {
    const ViewMapping& vp;
    const regen::PartState& st;
    const kernel::Kernel& k;
    const doc::Element* annotated = nullptr;
    const doc::Document* md = nullptr;
    FitCache* fits = nullptr;
    bool iso = false;
    bool horizontalAngles = false;
    bool chamferC = false;
    bool referenceStar = false;
    bool allReference = false;
    bool arcSignAbove = false;
    bool ordinateLine = false;
    bool holeCount = false;
    bool threadLeader = false;
    bool zoneShelf = false;
    bool patternTotal = false;
    bool facePlane = false;
    std::optional<std::pair<Point2, double>> clip = std::nullopt;
    const doc::Sheet* sheet = nullptr;
    std::string viewId = {};
    const doc::Element* modelElement = nullptr;
    const std::vector<FlatBend>* bends = nullptr;
    Point2 T(const Point2& q) const { return vp.toSheet(q); }
    Result<RefGeom> (*constructionRef)(const Ctx& c, const std::string& id) = nullptr;
};

CONSTRUE_DRAWING_VIEWS_API Result<RefGeom> edgeGeom(const Ctx& c, int index);
CONSTRUE_DRAWING_VIEWS_API Result<RefGeom> faceLineGeom(const Ctx& c, int faceIndex, bool cut, int side);
struct AxisSurface {
    bool cone = false;
    Point3 A = Point3::Zero();
    Vec3 a = Vec3::UnitZ();
    double radius = 0, halfAngle = 0, t0 = 0, t1 = 0, phi = 0;
    int first = -1;
};
CONSTRUE_DRAWING_VIEWS_API std::optional<AxisSurface> axisSurface(const Ctx& c, int faceIndex);
CONSTRUE_DRAWING_VIEWS_API Result<RefGeom> axisGeom(const Ctx& c, int faceIndex, bool center);
CONSTRUE_DRAWING_VIEWS_API std::optional<AxisSurface> edgeAxis(const Ctx& c, int edgeEntry);
CONSTRUE_DRAWING_VIEWS_API Result<RefGeom> edgeAxisGeom(const Ctx& c, int edgeEntry, bool center);
CONSTRUE_DRAWING_VIEWS_API Result<RefGeom> refGeom(const Ctx& c, const doc::DimensionRef& r);
CONSTRUE_DRAWING_VIEWS_API Result<Point3> curveExtreme(const Ctx& c, const RefGeom& g, const Vec3& D);
CONSTRUE_DRAWING_VIEWS_API Result<std::vector<std::vector<Point3>>> curvePolylines(const Ctx& c, const RefGeom& g);

Result<RefGeom> bendRefGeom(const Ctx& c, const std::string& name);

using geom2::angleOf;
using geom2::cross2;
inline Point2 dirOf(double a) { return Point2(std::cos(a), std::sin(a)); }
inline bool arcContains(double a0, double a1, double x) { return geom2::ccwSweep(a0, x) <= geom2::ccwSweepPositive(a0, a1); }

}
}
