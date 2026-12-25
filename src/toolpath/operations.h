// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "toolpath/toolpath_export.h"

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "toolpath/moves.h"
#include "toolpath/tool_shape.h"

#include <array>
#include <vector>

namespace construe::toolpath {

using Loop = std::vector<Point2>;

CONSTRUE_TOOLPATH_API std::vector<Loop> offsetLoops(const std::vector<Loop>& loops, double delta);
CONSTRUE_TOOLPATH_API std::vector<Loop> subtractLoops(const std::vector<Loop>& a, const std::vector<Loop>& b);
CONSTRUE_TOOLPATH_API std::vector<Loop> unionLoops(const std::vector<Loop>& a);
CONSTRUE_TOOLPATH_API double regionArea(const std::vector<Loop>& loops);

struct Motion2 {
    double clearance = 10;
    double retract = 2;
    double feed = 500;
    double plunge = 200;
};

CONSTRUE_TOOLPATH_API std::vector<double> depthLevels(double zTop, double zBottom, double stepdown);

CONSTRUE_TOOLPATH_API Toolpath facing(const BBox2& area, double zTop, double zBottom, double stepdown, double toolDiameter,
                                      double stepover, const Motion2& m);

struct ContourParams {
    double offset = 5;
    bool machineCompensation = false;
    bool outside = true;
    double zTop = 0, zBottom = -5, stepdown = 2;
    double leadRadius = 2;
    double finish = 0;
};
CONSTRUE_TOOLPATH_API Toolpath contour(const std::vector<Loop>& loops, const ContourParams& c, const Motion2& m);

struct PocketParams {
    double toolRadius = 5;
    double stepover = 2.5;
    bool spiral = true;
    double zTop = 0, zBottom = -5, stepdown = 2;
    double wallStock = 0, floorStock = 0;
    double rampRadius = 0;
    bool outsideIn = false;
};
CONSTRUE_TOOLPATH_API Toolpath pocket(const std::vector<Loop>& region, const PocketParams& p, const Motion2& m);

struct Hole {
    Point2 at = Point2::Zero();
    double top = 0;
    double depth = 10;
};
CONSTRUE_TOOLPATH_API std::vector<size_t> holeOrder(const std::vector<Hole>& holes, const Point2& start);
CONSTRUE_TOOLPATH_API Toolpath drilling(const std::vector<Hole>& holes, const DrillCycle& cycle, const Point2& start, const Motion2& m);

struct EdgeChain {
    std::vector<Point3> points;
    bool closed = false;
    Vec2 outward = Vec2::Zero();
};
CONSTRUE_TOOLPATH_API Toolpath chamfer(const std::vector<EdgeChain>& edges, double width, const ToolShape& tool, const Motion2& m);

struct Mesh {
    std::vector<Point3> vertices;
    std::vector<std::array<int, 3>> triangles;
};
CONSTRUE_TOOLPATH_API Result<Mesh> meshOf(const kernel::Kernel& k, const kernel::Shape& s, double chord, const Cancel* cancel = nullptr);
CONSTRUE_TOOLPATH_API double dropCutter(const Mesh& mesh, const ToolShape& tool, const Point2& xy, double zFloor);

CONSTRUE_TOOLPATH_API Result<std::vector<Loop>> sliceRegions(const kernel::Kernel& k, const kernel::Shape& s, double z, double chord);

struct RoughParams {
    double toolRadius = 5, stepover = 3, stepdown = 2, stock = 0.3;
    double zTop = 0, zBottom = -10;
};
CONSTRUE_TOOLPATH_API Result<Toolpath> rough3d(const kernel::Kernel& k, const kernel::Shape& part, const std::vector<Loop>& stockRegion,
                                               const RoughParams& p, const Motion2& m, const Cancel* cancel = nullptr);

CONSTRUE_TOOLPATH_API Toolpath finishParallel(const Mesh& mesh, const ToolShape& tool, const BBox2& area, double stepover, double step,
                                              bool alongY, double zFloor, const Motion2& m, const Cancel* cancel = nullptr);

CONSTRUE_TOOLPATH_API Result<Toolpath> finishLevels(const kernel::Kernel& k, const kernel::Shape& part, double toolRadius, double zTop,
                                                    double zBottom, double stepdown, const Motion2& m, const Cancel* cancel = nullptr);

struct TurnProfile {
    std::vector<Point2> outer;
    std::vector<Point2> bore;
    double zMin = 0, zMax = 0;
};
CONSTRUE_TOOLPATH_API Result<TurnProfile> turnProfile(const kernel::Kernel& k, const kernel::Shape& s, const Point3& origin, const Vec3& axis,
                                                      double chord);

struct TurnParams {
    double stockRadius = 25;
    double zFront = 2;
    double depthOfCut = 1.5;
    double stock = 0.3;
    double noseRadius = 0.4;
    double clearance = 2;
    double feed = 0.2;
};
CONSTRUE_TOOLPATH_API Toolpath turnFace(const TurnParams& t);
CONSTRUE_TOOLPATH_API Toolpath turnRough(const TurnProfile& prof, const TurnParams& t, bool internal);
CONSTRUE_TOOLPATH_API Toolpath turnFinish(const TurnProfile& prof, const TurnParams& t, bool internal);
CONSTRUE_TOOLPATH_API Toolpath turnGroove(double z0, double z1, double top, double bottom, double width, const TurnParams& t);
CONSTRUE_TOOLPATH_API Toolpath turnThread(double z0, double z1, double majorRadius, double pitch, double depth, int passes, bool internal,
                                          const TurnParams& t);
CONSTRUE_TOOLPATH_API Toolpath turnDrill(double depth, double peck, const TurnParams& t);

}
