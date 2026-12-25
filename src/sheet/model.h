// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/math.h"
#include "base_geom/spline.h"
#include "kernel/develop.h"
#include "kernel/profile.h"
#include "kernel/queries.h"
#include "kernel/shape.h"
#include "sheet/sheet_export.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace construe::sheet {

inline constexpr double SHEET_DEFAULT_K = 0.44;
inline constexpr double SHEET_DEFAULT_GAP = 0.5;
inline constexpr double SHEET_MIN_THICKNESS = 1e-3;
inline constexpr double SHEET_MIN_LENGTH = 1e-3;
inline constexpr double SHEET_MIN_BA = 1e-3;
inline constexpr double SHEET_ANGLE_TOL = 1e-6;
inline constexpr double SHEET_MATCH_TOL = 1e-5;
inline constexpr double SHEET_MARK_LENGTH = 5;
inline constexpr double SHEET_AREA_REL_TOL = 1e-6;
inline constexpr double SHEET_OVERLAP_TOL = 1e-3;
inline constexpr int SHEET_TAB_PROBE = 8;
inline constexpr double SHEET_REC_TOL = 1e-4;
inline constexpr double SHEET_REC_MATCH = 1e-6;
inline constexpr double SHEET_TAB_LENGTH = 20;
inline constexpr double SHEET_TAB_PITCH = 100;
inline constexpr double SHEET_TAB_CLEARANCE = 0.1;
inline constexpr double SHEET_BOLT_FLANGE_WIDTH = 20;
inline constexpr double SHEET_BOLT_D = 5;
inline constexpr double SHEET_BOLT_PITCH = 50;
inline constexpr double SHEET_BOLT_CORNER_GAP = 0.5;

enum class Position { Inside, Outside, Edge };
enum class Side { Inside, Outside, Mid };

struct Perforation {
    bool on = false;
    double slot = 0, bridge = 0;
};
struct BendRelief {
    bool on = true;
    double width = 0;
    bool straight = true;  double depth = -1;
    bool bottom = false;   double bottomRadius = 0;
    bool edge = false;     double edgeRadius = 0;
};
struct EdgeRelief {
    bool on = false;
    double width = 0;
    bool overrun = true;   double gap = -1;
    bool inner = false;    double innerRadius = 0;
    bool edge = false;     double edgeRadius = 0;
};
struct NeighbourTrim {
    bool on = false;
    double gap = -1;
};
struct Params {
    double thickness = 0;
    double radius = 0;
    double kFactor = SHEET_DEFAULT_K;
    BendRelief relief;
    EdgeRelief edge;
    NeighbourTrim trim;
    Perforation perf;
};

struct Seg {
    enum class Kind { Line, Arc, Circle, Spline };
    Kind kind = Kind::Line;
    Point2 a = Point2::Zero(), b = Point2::Zero();
    Point2 c = Point2::Zero();
    double r = 0;
    bool rev = false;
    std::string label;
    spline::Curve curve;
};
using Loop = std::vector<Seg>;
struct Region {
    Loop outer;
    std::vector<Loop> holes;
};

struct PieceOp {
    enum class Kind { Subtract, Intersect, Add, Bevel };
    Kind kind = Kind::Subtract;
    Region region;
    std::vector<Region> minus;
};

struct RuledSections {
    Point3 ca = Point3::Zero(), cb = Point3::Zero();
    Vec3 normal = Vec3::UnitZ(), xRef = Vec3::UnitX();
    double ra = 0, rb = 0;
    std::vector<Point3> pa, pb;
    std::vector<Vec3> nk;
    bool open = false;
};

struct Piece {
    enum class Kind { Wall, Bend, Roll, Ruled };
    Kind kind = Kind::Wall;
    std::string feature;
    int parent = -1;
    Region region;
    std::vector<PieceOp> ops;
    std::string faceA, faceB;
    Point2 origin = Point2::Zero();
    Vec2 axis = Vec2::UnitY(), out = Vec2::UnitX();
    double w0 = 0, w1 = 0, ba = 0, angle = 0, radius = 0;
    bool up = true;
    std::string faceIn, faceOut, faceL, faceR, faceS, faceE;
    std::optional<Perforation> perf;
    std::optional<EdgeRelief> edge;
    std::optional<NeighbourTrim> trim;
    std::string perfSlot, perfEdge;
    int steps = 1;
    double radius2 = -1;
    kernel::DevelopMap roll;
    RuledSections ruled;
};

struct Cut {
    Region region;
    std::string feature;
    int wall = -1;
    bool byTool = false;
};

struct ToolCut {
    kernel::Shape shape;
    std::vector<std::string> bases;
    std::string feature;
};

struct HoleForm {
    enum class Kind { Counterbore, Countersink };
    int wall = -1;
    Point2 at = Point2::Zero();
    bool fromB = true;
    Kind kind = Kind::Counterbore;
    double rHole = 0, rTop = 0, depth = 0;
    std::string feature;
    std::string side, bottom, inner;
};

struct FormTool {
    enum class Kind { Dimple, FlangedHole, Bead, Louver, Custom };
    Kind kind = Kind::Dimple;
    double diameter = 0, topDiameter = -1 , height = 0, length = 0, width = 0;
    std::string brep;
    int base = 0;
    std::vector<int> open;
};
struct Form {
    int wall = -1;
    Point2 at = Point2::Zero();
    double angle = 0;
    bool up = true;
    FormTool tool;
    std::string feature, label;
};
struct Corner {
    enum class Kind { Fillet, Chamfer };
    int piece = -1;
    Point2 at = Point2::Zero();
    Kind kind = Kind::Fillet;
    double size = 0, size2 = 0, angle = 0;
    bool flip = false;
    Vec2 ref = Vec2::UnitX();
    std::string label, edge, feature;
};

struct EdgeOnWall {
    int piece = -1;
    bool onB = false;
    Point2 q1 = Point2::Zero(), q2 = Point2::Zero();
    Vec2 out = Vec2::UnitX();
    std::string name;
};
enum class Hem { None, Closed, Open, Teardrop, Rolled };
struct FlangeSpec {
    double length = 0, angle = 0, radius = 0, offsetStart = 0, offsetEnd = 0, gap = SHEET_DEFAULT_GAP;
    Position position = Position::Inside;
    bool reverse = false;
    BendRelief relief;
    Hem hem = Hem::None;
    double radius2 = -1;
};
struct FlangeRec {
    std::string feature;
    FlangeSpec spec;
    std::vector<EdgeOnWall> edges;
};

struct Model {
    Params params;
    Transform3 root = Transform3::Identity();
    std::vector<Piece> pieces;
    std::vector<Cut> cuts;
    std::vector<Corner> corners;
    std::vector<FlangeRec> flanges;
    std::vector<HoleForm> holeForms;
    std::vector<Form> forms;
    std::vector<ToolCut> toolCuts;
};

struct BendLine {
    Point2 a = Point2::Zero(), b = Point2::Zero();
    bool up = true;
    double angle = 0, radius = 0;
    std::string feature;
    int steps = 1;
};

struct FormMark {
    std::vector<kernel::Curve2> curves;
    Point2 at = Point2::Zero();
    std::string kind, feature;
};

struct FlatPattern {
    std::vector<kernel::Curve2> curves;
    std::vector<BendLine> bends;
    double area = 0;
    std::vector<FormMark> marks;
};

CONSTRUE_SHEET_API double bendAllowance(double angle, double radius, const Params& p);
CONSTRUE_SHEET_API double setback(Position pos, double angle, double radius, double thickness);
CONSTRUE_SHEET_API Transform3 fold(const Model& m, int piece);
enum class PieceMap { Plane, Cylinder, Cone, Roll };
CONSTRUE_SHEET_API PieceMap pieceMap(const Piece& p);
CONSTRUE_SHEET_API Region bendRect(const Point2& origin, const Vec2& axis, const Vec2& out, double w0, double w1, double s0, double s1,
                const std::string& atS0, const std::string& atS1, const std::string& atW0, const std::string& atW1);
CONSTRUE_SHEET_API std::optional<Region> regionFromProfile(const kernel::Profile& p, const Transform3& toFlat,
                                        const std::function<std::string(const std::string&)>& label);
CONSTRUE_SHEET_API bool insideRegion(const Region& r, const Point2& p, double tol);
CONSTRUE_SHEET_API std::string nearestLabel(const Region& r, const Point2& p);
CONSTRUE_SHEET_API bool insidePiece(const Piece& piece, const Point2& p, double tol);
CONSTRUE_SHEET_API void relabelModel(Model& m, const std::function<std::string(const std::string&)>& fn);
CONSTRUE_SHEET_API Plane flatSketchPlane(const Model& m);
CONSTRUE_SHEET_API std::vector<BendLine> bendLines(const Model& m);
struct BendLineGroup {
    int line = 0;
    int zone = -1;
    bool main = true;
};
CONSTRUE_SHEET_API std::vector<BendLineGroup> bendLineGroups(const Model& m);

}
