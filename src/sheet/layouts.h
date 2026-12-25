// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "sheet/model.h"
#include "sheet/sheet_export.h"

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::sheet {

enum class JointMethod { TabSlot, Butt, Weld, Flange };
enum class SlotRelief { None, Dogbone };
struct TabSpec {
    double length = SHEET_TAB_LENGTH;
    int count = 0;
    double pitch = SHEET_TAB_PITCH;
    double offset = -1;
    double height = 0;
    double clearance = SHEET_TAB_CLEARANCE;
    double overhang = 0;
    SlotRelief relief = SlotRelief::None;
    double reliefDiameter = 0;
};
struct BoltFlangeSpec {
    double width = SHEET_BOLT_FLANGE_WIDTH;
    bool outside = false;
    double d = SHEET_BOLT_D;
    double holeDiameter = 0;
    int count = 0;
    double pitch = SHEET_BOLT_PITCH;
    double offset = -1;
    double gap = SHEET_BOLT_CORNER_GAP;
};
struct JointOverride {
    std::optional<bool> bend;
    std::optional<JointMethod> method;
    std::string top;
};
struct ShellParams {
    std::optional<double> thickness;
    double radius = -1;
    double kFactor = SHEET_DEFAULT_K;
    JointMethod method = JointMethod::TabSlot;
    bool allJoints = false;
    std::optional<std::pair<double, double>> sheetSize;
    TabSpec tab;
    BoltFlangeSpec flange;
    std::map<std::string, JointOverride> joints;
    std::map<std::string, bool> layout;
    std::vector<std::string> roots;
    bool tabSlotFeatures = false;
};
struct ShellWall {
    std::string key, tag;
    int faceA = -1, faceB = -1;
    double area = 0;
};
struct ShellJoint {
    std::string key;
    int w1 = -1, w2 = -1;
    bool bend = false;
    JointMethod method = JointMethod::TabSlot;
    int top = -1;
    double length = 0;
    int tabs = 0;
    bool tabFeature = false;
    std::string topFace, lowerFace;
    int holes = 0;
    double flangeFrom = 0, flangeTo = 0;
    Point3 lineStart = Point3::Zero();
    Vec3 lineDir = Vec3::UnitX();
    std::vector<Point3> boltPoints;
    std::string headFace, nutFace;
};
struct ShellPart {
    std::string key;
    std::vector<int> walls;
    Model model;
};
struct ShellLayout {
    double thickness = 0;
    std::vector<ShellWall> walls;
    std::vector<ShellJoint> joints;
    std::vector<ShellPart> parts;
    std::vector<Error> warnings;
};
CONSTRUE_SHEET_API Result<ShellLayout> shellSheets(const kernel::Kernel& k, const kernel::Shape& S, const std::vector<std::string>& bases,
                                const ShellParams& params, const Cancel* cancel = nullptr);

struct TabSlotSpec {
    TabSpec tab;
    double thicknessClearance = -1;
    double gap = 0;
};
struct TabSlotZone {
    int tabPart = 0;
    int tabPiece = -1, slotPiece = -1;
    Point3 origin = Point3::Zero();
    Vec3 dir = Vec3::UnitX();
    double u0 = 0, u1 = 0;
    int tabs = 0;
    std::vector<PieceOp> tabOps, slotOps;
    std::vector<Error> warnings;
};
CONSTRUE_SHEET_API std::vector<TabSlotZone> tabSlotJoints(const Model& A, const Transform3& MA, const Model& B, const Transform3& MB,
                                       const TabSlotSpec& spec, const std::string& label);
struct TabSlotWall {
    Piece piece;
    Transform3 fold = Transform3::Identity();
    double thickness = 0;
    int index = -1;
    int body = -1, face = -1;
};
CONSTRUE_SHEET_API std::vector<TabSlotWall> modelWalls(const Model& m);
CONSTRUE_SHEET_API Result<std::vector<TabSlotWall>> solidWalls(const kernel::Kernel& k, const kernel::Shape& S);
CONSTRUE_SHEET_API std::vector<TabSlotZone> tabSlotJointsOf(const std::vector<TabSlotWall>& A, const Transform3& MA,
                                                            const std::vector<TabSlotWall>& B, const Transform3& MB,
                                                            const TabSlotSpec& spec, const std::string& label);

enum class PlateStart { Plane, Center };
struct WaffleParams {
    double pitch = 0;
    double gap = 0;
};
enum class PlateContour { Middle, Largest, Smallest };
struct PlatesParams {
    Plane plane;
    double thickness = 0;
    PlateStart start = PlateStart::Plane;
    PlateContour contour = PlateContour::Middle;
    bool externalCuts = true;
    std::optional<WaffleParams> waffle;
};
struct PlatePart {
    std::string key;
    int layer = 0;
    Model model;
    double area = 0;
    int slotCount = 0;
};
struct PlateCut {
    Loop loop;
    int fromLayer = 0, toLayer = 0;
    double z0 = 0, z1 = 0;
    std::vector<std::string> keys;
};
struct PlatesLayout {
    double thickness = 0;
    int layers = 0;
    std::vector<PlatePart> parts;
    std::vector<PlateCut> cuts;
    std::vector<Error> warnings;
    Vec3 x = Vec3::UnitX(), y = Vec3::UnitY(), z = Vec3::UnitZ();
    Point3 origin = Point3::Zero();
};
CONSTRUE_SHEET_API Result<PlatesLayout> platesByPlane(const kernel::Kernel& k, const kernel::Shape& S, const PlatesParams& params,
                                   const Cancel* cancel = nullptr);

struct PatternMark {
    Point2 at = Point2::Zero();
    std::string edge;
    int angle = 0;
};
enum class DevelopSide { Inward, Outward, Middle };
struct ElbowParams {
    int links = 0;
    double tol = 1;
    double seamAngle = 0;
    bool alternate = true;
    double overlap = 0;
};
struct DevelopParams {
    double thickness = 0;
    double kFactor = SHEET_DEFAULT_K;
    DevelopSide side = DevelopSide::Inward;
    std::optional<std::vector<int>> open;
    std::optional<double> seam;
    std::optional<Point3> seamAt;
    int parts = 1;
    double maxWidth = 0, seamAllowance = 0, gap = 0;
    bool marks = false;
    std::optional<ElbowParams> elbow;
};
struct DevelopPart {
    std::string key;
    int face = -1;
    bool roll = false;
    bool ruled = false;
    double maxStrain = 0;
    Model model;
    double area = 0;
    int part = 0, parts = 1;
    int link = -1, links = 0;
    std::vector<PatternMark> marks;
};
struct DevelopLayout {
    double thickness = 0;
    std::vector<DevelopPart> parts;
    std::vector<int> open;
    std::vector<Error> warnings;
};
CONSTRUE_SHEET_API Result<DevelopLayout> developSheets(const kernel::Kernel& k, const kernel::Shape& S, const std::vector<std::string>& bases,
                                    const DevelopParams& params, const Cancel* cancel = nullptr);

struct FaceDevelopment {
    kernel::DevelopMap map;
    Region region;
};
CONSTRUE_SHEET_API Result<FaceDevelopment> developFace(const kernel::Kernel& k, const kernel::Shape& s, int face, double t,
                                    std::optional<double> seam = std::nullopt, double span = 0);

struct RuledFaceDevelopment {
    Model model;
    double area = 0, maxStrain = 0;
    bool around = false;
};
CONSTRUE_SHEET_API Result<RuledFaceDevelopment> developRuledFace(const kernel::Kernel& k, const kernel::Shape& s, int face, double lo,
                                              const Params& params, std::optional<Point3> seamAt = std::nullopt,
                                              const Cancel* cancel = nullptr);

CONSTRUE_SHEET_API Model developedModel(const kernel::DevelopMap& map, const Region& region, const Params& params);

struct GoreDevelopment {
    int count = 0;
    double deviation = 0, stretch = 0, area = 0;
    Region gore;
    std::vector<Region> gores;
    std::vector<double> areas;
    std::string method = "revolution";
    int split = 0;
};
CONSTRUE_SHEET_API Result<GoreDevelopment> developGores(const kernel::Kernel& k, const kernel::Shape& s, int face, double t, double tol);
struct PatternOptions {
    double seam = 0, overlap = 0, gap = 0, maxWidth = 0, seamAngle = 0;
    bool marks = false, alternate = true;
};
struct ElbowDevelopment {
    int links = 0, pieces = 0;
    double cutAngle = 0, deviation = 0, rb = 0, rn = 0, theta = 0;
    std::vector<Region> patterns;
    std::vector<double> areas;
    std::vector<int> patternLink;
    std::vector<std::vector<PatternMark>> marks;
    std::vector<kernel::DevelopMap> maps;
};
CONSTRUE_SHEET_API Result<ElbowDevelopment> segmentedElbow(const kernel::Kernel& k, const kernel::Shape& s, int face, double t, int n, double tol,
                                        const PatternOptions& options = {});
struct CONSTRUE_SHEET_API ElbowSpine {
    Point3 center = Point3::Zero();
    Vec3 axis = Vec3::UnitZ(), xRef = Vec3::UnitX();
    double rb = 0, start = 0, theta = 0, r0 = 0, r1 = 0;
    double radiusAt(double psi) const;
};
CONSTRUE_SHEET_API Result<ElbowSpine> conicalElbowSpine(const kernel::Kernel& k, const kernel::Shape& s, int face);
CONSTRUE_SHEET_API Result<ElbowDevelopment> conicalElbow(const kernel::Kernel& k, const kernel::Shape& s, int face, double t, int n, double tol,
                                      const PatternOptions& options = {});

}
