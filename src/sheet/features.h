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

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::sheet {

CONSTRUE_SHEET_API Status addPlate(Model& m, const kernel::Profile& profile, const Plane& frame, bool reverse, const std::string& feature);

struct ChainCurve {
    std::string id;
    bool arc = false;
    Point2 a = Point2::Zero(), b = Point2::Zero(), c = Point2::Zero();
    double r = 0;
};
struct ChainElem {
    std::string id;
    bool arc = false;
    Point2 a = Point2::Zero(), b = Point2::Zero(), c = Point2::Zero();
    double r = 0, sweep = 0;
};
CONSTRUE_SHEET_API Result<std::vector<ChainElem>> orderChain(const std::vector<ChainCurve>& curves);
CONSTRUE_SHEET_API Status addOpenWall(Model& m, const std::vector<ChainElem>& chain, const Plane& frame, Side side, double width, bool reverse,
                   const std::string& feature);

CONSTRUE_SHEET_API std::optional<EdgeOnWall> edgeOnWall(const Model& m, const std::string& baseA, const std::string& baseB, const Point3& p1,
                                     const Point3& p2, const Vec3& sideNormalA, const Vec3& sideNormalB);
CONSTRUE_SHEET_API Status addFlanges(Model& m, const std::vector<EdgeOnWall>& edges, const FlangeSpec& spec, const std::string& feature);

enum class CornerKind { Overlap, Butt, Miter };
enum class CornerRelief { None, Round, Square, Intersection };
struct CornerSpec {
    CornerKind kind = CornerKind::Overlap;
    int over = 0;
    double gap = SHEET_DEFAULT_GAP;
    double overlap = 1;
    CornerRelief relief = CornerRelief::None;
    double size = 0;
};
CONSTRUE_SHEET_API Status addForm(const kernel::Kernel& k, Model& m, const Form& form, const std::string& pointId, const std::string& holeLabel,
               std::vector<Error>& warnings);
CONSTRUE_SHEET_API std::optional<int> flangeWallOfBase(const Model& m, const std::string& base);
CONSTRUE_SHEET_API Status closeCorner(Model& m, int w1, int w2, const CornerSpec& spec, const std::string& feature,
                   const std::vector<std::string>& names);

CONSTRUE_SHEET_API std::optional<int> wallOnPlane(const Model& m, const Plane& plane, const Point3& probe);
CONSTRUE_SHEET_API std::optional<int> wallUnder(const Model& m, const Vec3& normal, const Point3& probe);
CONSTRUE_SHEET_API std::vector<int> wallsAlong(const Model& m, const Vec3& normal, const Point3& probe, double lo, double hi);
CONSTRUE_SHEET_API void addTab(Model& m, int wall, Region region, const std::string& feature);
CONSTRUE_SHEET_API Status addLineBend(const kernel::Kernel& k, Model& m, int wall, const Point2& q, const Vec2& a, bool fixedLeft, bool up,
                   double angle, double radius, const std::string& feature, int bendNo = 1, double radius2 = -1);
CONSTRUE_SHEET_API Status addJog(const kernel::Kernel& k, Model& m, int wall, const Point2& p1, const Point2& p2, bool fixedLeft, bool up,
              double angle, double radius, double height, std::optional<Position> position, const std::string& feature);
CONSTRUE_SHEET_API void addCut(Model& m, Region region, const std::string& feature, int wall = -1);
struct SectionCut {
    Region region;
    int wall = -1;
    double slope = 0;
};
CONSTRUE_SHEET_API Result<std::vector<SectionCut>> sectionCuts(const kernel::Kernel& k, const Model& m, const kernel::Shape& tool,
                                            const std::function<std::string(const Point3&)>& label, const Cancel* cancel = nullptr,
                                            const std::optional<Vec3>& dir = std::nullopt);
struct CornerAt {
    int piece = -1;
    Point2 at = Point2::Zero();
};
CONSTRUE_SHEET_API std::optional<CornerAt> cornerOfEdge(const Model& m, const Point3& p1, const Point3& p2);
CONSTRUE_SHEET_API Status copyContribution(Model& m, const Model& m0, const std::string& source, const Transform3& X,
                        const std::function<std::string(const std::string&)>& relabel, const std::string& F,
                        const std::string& instance);
CONSTRUE_SHEET_API std::optional<int> wallOfRim(const Model& m, const Vec3& axis, const Point3& facePoint);
CONSTRUE_SHEET_API Result<Model> recognize(const kernel::Kernel& k, const kernel::Shape& S, const std::vector<std::string>& bases, const Params& base,
                        std::optional<double> thicknessField, std::optional<double> radiusField, const std::string& feature);

struct PerfCut {
    Region region;
    int bend = -1;
    bool slot = false;
    bool wall = true;
    bool only = false;
};
struct PerfShort {
    int bend = -1;
    double a = 0, c = 0, minLength = 0;
};
struct PerfLayout {
    std::vector<PerfCut> cuts;
    std::vector<PerfShort> shorts;
};
CONSTRUE_SHEET_API PerfLayout perforate(const Model& m);
struct EndCut {
    Region region;
    int bend = -1;
    std::vector<int> pieces;
};
struct EndReliefs {
    std::vector<EndCut> cuts;
    std::vector<int> needed;
    std::vector<int> neededOther;
    std::map<int, std::array<bool, 2>> nearNeighbour;
};
CONSTRUE_SHEET_API EndReliefs neighbourTrims(const Model& m);

struct LoftEdge {
    bool arc = false;
    Point3 a = Point3::Zero(), b = Point3::Zero();
    Point3 c = Point3::Zero();
    bool ccw = true;
};
struct LoftSection {
    Point3 center = Point3::Zero();
    Vec3 normal = Vec3::UnitZ(), xRef = Vec3::UnitX();
    double radius = 0, angle = 6.283185307179586;
    std::vector<LoftEdge> edges;
    bool open = false;
};
CONSTRUE_SHEET_API Result<Model> loftModel(const kernel::Kernel& k, const LoftSection& a, const LoftSection& b, const Params& params);

}
