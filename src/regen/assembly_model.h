// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_json/json.h"
#include "base_geom/math.h"
#include "base_json/json.h"
#include "drive/curve.h"
#include "kernel/operation_params.h"
#include "regen/regen_export.h"

#include <Eigen/Core>
#include <Eigen/Geometry>

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::regen {

struct PartState;

struct Motion3 {
    Eigen::Matrix3d R = Eigen::Matrix3d::Identity();
    Vec3 t = Vec3::Zero();
    Point3 apply(const Point3& p) const { return R * p + t; }
    Vec3 applyDir(const Vec3& v) const { return R * v; }
    Motion3 operator*(const Motion3& o) const { return {R * o.R, R * o.t + t}; }
};
CONSTRUE_REGEN_API Motion3 motionOf(const std::array<double, 3>& position, const std::array<double, 4>& quaternion);

struct LinkedDoc {
    std::shared_ptr<const void> keep;
    const void* doc = nullptr;
    std::optional<Error> error;
};
using LinkMap = std::map<std::string, LinkedDoc>;
CONSTRUE_REGEN_API std::string linkPath(const std::string& dir, const std::string& ref);
CONSTRUE_REGEN_API std::string linkKey(const LinkMap* links, const std::string& ownerFile, const std::string& ref);
CONSTRUE_REGEN_API std::string libraryLinkKey(const std::string& ownerFile, const std::string& ref);
CONSTRUE_REGEN_API std::string parentDir(const std::string& path);

}
namespace construe::kernel {
struct GeometryEvaluator;
}
namespace construe::regen {

struct SketchCurve3 {
    std::shared_ptr<const kernel::GeometryEvaluator> eval;
    Motion3 place;
    std::vector<Point3> polyline;
};

struct MateFreeform {
    std::shared_ptr<const kernel::GeometryEvaluator> eval;
    Motion3 place;
};

struct GearEntry;

struct MatePrimitive {
    enum class Kind { Plane, Axis, Line, Point } kind = Kind::Point;
    Vec3 p = Vec3::Zero();
    Vec3 w = Vec3::UnitZ();
    double r = 0;
    int teeth = 0;
    std::shared_ptr<const GearEntry> gear;
    enum class Surface { None, Cylinder, Cone, Sphere, Torus, Revolution, Circle, Freeform, FreeCurve } surface = Surface::None;
    double R = 0;
    double rho = 0;
    double alpha = 0;
    bool convex = true;
    std::shared_ptr<const MateFreeform> freeform;
    bool frame = false;
    Vec3 x = Vec3::UnitX();
};

struct SystemMate {
    std::string id;
    std::string type;
    std::array<std::string, 2> leaf;
    std::array<MatePrimitive, 2> prim;
    double value = 0;
    bool hasThird = false;
    std::string leafThird;
    MatePrimitive primThird;
    std::array<std::string, 2> refModes{"axis", "axis"};
    int side = 0;
    bool nonParallel = false;
    std::string contact;
    bool noRotation = false;
    std::string angleBranch;
    std::string kind;
    Json limits;
    bool flip = false;
    bool ratioGiven = false;
    std::optional<std::array<double, 2>> angles;
};

struct AssemblyState;

struct InstanceEntry {
    std::string path;
    std::string instance;
    std::string name;
    std::string element;
    std::string file;
    std::string kind;
    int depth = 0;
    Motion3 world;
    bool fixed = false, hidden = false, transparent = false, suppressed = false;
    std::optional<Error> error;
    std::optional<Error> warning;
    std::shared_ptr<const PartState> state;
    uint64_t stateKey = 0;
    int freeDof = -1;
    std::string connection;
    std::string frame;
    std::string pattern;
    std::string drive;
    std::string copyOf;
    bool mirrored = false;
    std::shared_ptr<const AssemblyState> flex;
    bool formChanged = false;
    std::shared_ptr<const std::map<std::string, std::map<std::string, std::vector<std::string>>>> sketchEntities;
    std::shared_ptr<const std::map<std::string, std::map<std::string, SketchCurve3>>> sketchCurves;
};

struct DriveWheel {
    std::string ref;
    std::string path;
    std::string side = "outer", role = "driven";
    Point3 center = Point3::Zero();
    Vec3 axis = Vec3::UnitZ();
    double radius = 0;
    int teeth = 0;
    double wrap = 0;
    double ratio = 1;
};

struct DriveEntry {
    std::string kind;
    Plane plane;
    std::vector<DriveWheel> wheels;
    std::vector<drive::Seg> path;
    double pathLength = 0;
    double length = 0;
    int links = 0;
    int multiplicity = 0;
    double pitch = 0;
    std::string standard, section;
    double sag = 0;
    std::vector<Point3> rollers;
    struct Link {
        std::string id, element, file;
        bool outer = false;
        Motion3 world;
    };
    std::vector<Link> linkPlaces;
    std::shared_ptr<const PartState> body;
    double volume = 0, mass = 0;
    Json report;
};

struct PatternStatus {
    std::string id;
    std::optional<Error> error;
    int children = 0;
};

struct KinematicPair {
    std::string mate;
    std::string type;
    std::string kind;
    std::array<std::string, 2> link;
    std::array<MatePrimitive::Kind, 2> primKind{MatePrimitive::Kind::Point, MatePrimitive::Kind::Point};
    std::array<Point3, 2> point{Point3::Zero(), Point3::Zero()};
    std::array<Vec3, 2> dir{Vec3::UnitZ(), Vec3::UnitZ()};
    std::array<double, 2> radius{0, 0};
    std::array<int, 2> teeth{0, 0};
    std::array<std::string, 2> form;
};

struct MateStatus {
    std::string id;
    std::optional<Error> error;
    std::optional<Error> warning;
    std::string name;
    std::map<std::string, double> coordinates;
    std::vector<std::string> atLimit;
};

struct DatumSketch {
    Plane frame;
    std::map<std::string, Point3> points;
    std::map<std::string, std::pair<Point3, Point3>> lines;
    std::map<std::string, std::pair<Point3, double>> circles;
    std::map<std::string, Vec3> normals;
    std::map<std::string, SketchCurve3> curves;
};

struct AssemblyDatum {
    enum class Kind { Plane, Axis, Sketch, Point, Csys } kind = Kind::Plane;
    std::string node;
    std::string id;
    std::string name;
    Plane plane;
    Point3 point = Point3::Zero();
    Vec3 dir = Vec3::UnitZ();
    std::vector<std::vector<Point3>> polylines;
    DatumSketch entities;
};

struct CONSTRUE_REGEN_API AssemblyState {
    std::vector<InstanceEntry> instances;
    std::vector<MateStatus> mates;
    std::vector<MateStatus> nestedMates;
    int dof = 0;
    std::map<std::string, Plane> datumPlanes;
    std::map<std::string, std::pair<Point3, Vec3>> datumAxes;
    std::map<std::string, Plane> datumCsys;
    std::map<std::string, Point3> datumPoints;
    std::map<std::string, DatumSketch> datumSketches;
    std::vector<PatternStatus> patterns;
    bool exploded = false, explodedAuto = false;
    bool explodedNew = false;
    std::vector<std::string> explodedSuppressed;
    std::map<std::string, std::string> explodedFollow;
    std::map<std::string, Motion3> explodedMove;
    std::vector<std::string> flexUnits;
    std::vector<SystemMate> systemMates;
    std::vector<KinematicPair> kinematicPairs;
    std::map<std::string, std::map<std::string, double>> nestedCoordinates;
    std::vector<AssemblyDatum> datums;
    std::shared_ptr<const AssemblyState> assembled;
    const PatternStatus* patternStatus(const std::string& id) const;
    const MateStatus* mate(const std::string& id) const;
    const InstanceEntry* find(const std::string& path) const;
    Motion3 explodedMoveOf(const std::string& path) const;
};
using AssemblyPtr = std::shared_ptr<const AssemblyState>;

CONSTRUE_REGEN_API std::string topInstanceOf(const std::string& path);
CONSTRUE_REGEN_API std::vector<std::string> refSelfAndAncestors(const std::string& path);
CONSTRUE_REGEN_API std::string refParent(const std::string& path);

inline kernel::Motion toKernel(const Motion3& m) {
    kernel::Motion k;
    for (int i = 0; i < 9; ++i) k.r[size_t(i)] = m.R(i / 3, i % 3);
    k.t = m.t;
    return k;
}

inline Eigen::Matrix3d rotationOf(const kernel::Motion& m) {
    Eigen::Matrix3d R;
    R << m.r[0], m.r[1], m.r[2], m.r[3], m.r[4], m.r[5], m.r[6], m.r[7], m.r[8];
    return R;
}

inline Motion3 fromKernel(const kernel::Motion& m) { return {rotationOf(m), m.t}; }

inline Motion3 inverse(const Motion3& m) { return {m.R.transpose(), -(m.R.transpose() * m.t)}; }

inline Point3 applyMotion(const kernel::Motion& m, const Point3& p) { return rotationOf(m) * p + m.t; }

inline void extendPlaced(BBox3& out, const BBox3& local, const Motion3& place) {
    if (local.isEmpty()) return;
    for (int c = 0; c < 8; ++c) out.extend(Point3(place.apply(local.corner(BBox3::CornerType(c)))));
}
inline void extendPlaced(BBox3& out, const BBox3& local, const kernel::Motion& place) {
    if (local.isEmpty()) return;
    const Eigen::Matrix3d R = rotationOf(place);
    for (int c = 0; c < 8; ++c) out.extend(Point3(R * local.corner(BBox3::CornerType(c)) + place.t));
}

struct DerivedName {
    enum class Kind { None, Axis, Center, Apex };
    Kind kind = Kind::None;
    std::string base;
};

CONSTRUE_REGEN_API DerivedName parseDerivedName(const std::string& leaf);

struct AssemblyRef {
    enum class Kind {
        Own,
        Part,
        Nested,
        Invalid
    };
    Kind kind = Kind::Invalid;
    std::string path;
    std::string leaf;
    const InstanceEntry* entry = nullptr;
    bool construction = false;
    DerivedName derived;
};

CONSTRUE_REGEN_API AssemblyRef parseAssemblyRef(const AssemblyState& st, const std::string& ref);

CONSTRUE_REGEN_API std::string refTopInstance(const std::string& ref);

struct FrameMemberRef {
    std::string frame, path, leaf;
};
CONSTRUE_REGEN_API std::optional<FrameMemberRef> parseFrameMemberRef(const std::string& ref);

CONSTRUE_REGEN_API bool isConstructionName(const std::string& name);

}
