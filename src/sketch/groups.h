// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/sketch_export.h"

#include "base_geom/math.h"
#include "sketch/data.h"

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::sketch {

inline constexpr int PATTERN_MAX_INSTANCES = 1000;
inline constexpr double PATTERN_FULL_TOL = 1e-9;
inline constexpr double PATTERN_COUNT_TOL = 1e-9;

struct GroupItem {
    std::string role;
    std::optional<Entity> entity;
    std::optional<Constraint> constraint;
};

struct LinearPattern {
    int count1 = 1, count2 = 1;
    double step1 = 0, angle1 = 0, step2 = 0, angle2 = 0;
    std::string line;
    std::string line2;
};
struct CONSTRUE_SKETCH_API CircularPattern {
    std::string center = "origin";
    int count = 2;
    double angle = 0;
    double step() const;
};

CONSTRUE_SKETCH_API std::optional<std::pair<Point2, Point2>> patternAxisSegment(const SketchData& s, const std::string& id);
CONSTRUE_SKETCH_API std::optional<Point2> patternCenterPoint(const SketchData& s, const std::string& id);

CONSTRUE_SKETCH_API std::vector<GroupItem> linearPatternItems(const SketchData& s, const std::vector<std::string>& sources, const LinearPattern& p);
CONSTRUE_SKETCH_API std::vector<GroupItem> circularPatternItems(const SketchData& s, const std::vector<std::string>& sources, const CircularPattern& p);

CONSTRUE_SKETCH_API SketchData applyGroupItems(SketchData s, Group group, const std::vector<GroupItem>& items,
                           const std::function<std::string(bool entity)>& allocate);
CONSTRUE_SKETCH_API SketchData removeGroup(SketchData s, const std::string& groupId, bool keepMembers);
CONSTRUE_SKETCH_API std::vector<std::string> ownedPoints(const Entity& e);

}
