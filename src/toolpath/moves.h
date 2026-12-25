// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "toolpath/toolpath_export.h"

#include "base_geom/math.h"

#include <string>
#include <vector>

namespace construe::toolpath {

enum class MoveKind { Rapid, Feed, ArcCw, ArcCcw, Cycle, ToolChange, Spindle, Coolant, Rotary, Comment };

enum class MoveRole { Cut, Approach, Retract, Link };

struct DrillCycle {
    enum class Kind { Simple, Dwell, Peck, ChipBreak, Tap };
    Kind kind = Kind::Simple;
    double bottom = 0;
    double retract = 0;
    double peck = 0;
    double dwell = 0;
    double pitch = 0;
    bool leftHand = false;
};

struct Move {
    MoveKind kind = MoveKind::Rapid;
    MoveRole role = MoveRole::Link;
    Point3 to = Point3::Zero();
    Point3 center = Point3::Zero();
    bool planeXZ = false;
    double feed = 0;
    bool feedPerRev = false;
    int compensation = 0;
    DrillCycle cycle;
    int tool = 0;
    double spindle = 0;
    bool css = false;
    double spindleMax = 0;
    bool clockwise = true;
    std::string coolant;
    double angle = 0;
    std::string text;
};

struct Toolpath {
    std::vector<Move> moves;
};

struct Motion {
    double rapid = 10000;
    double feedMax = 10000;
    double toolChange = 5;
    double rpmForPerRev = 1000;
};

struct PathStats {
    double cutLength = 0;
    double rapidLength = 0;
    double time = 0;
    int toolChanges = 0;
};

CONSTRUE_TOOLPATH_API PathStats pathStats(const Toolpath& p, const Point3& start, const Motion& m);

struct TravelIssue {
    size_t move = 0;
    int axis = 0;
    double value = 0;
};

CONSTRUE_TOOLPATH_API std::vector<TravelIssue> checkTravel(const Toolpath& p, const BBox3& travel, const Vec3& offset);

struct Segment {
    Point3 a = Point3::Zero(), b = Point3::Zero();
    bool rapid = false;
    MoveRole role = MoveRole::Link;
    size_t move = 0;
};

CONSTRUE_TOOLPATH_API std::vector<Segment> expand(const Toolpath& p, const Point3& start, double chord);

}
