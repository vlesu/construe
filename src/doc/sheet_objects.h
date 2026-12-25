// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_ids/ids.h"
#include "base_json/json.h"

#include <array>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::doc {

struct DimensionRef {
    std::string kind = "edge";
    std::string name;
    int side = 0;
    std::string arc{};
    std::string name2{};
    std::optional<double> at{};
    bool operator==(const DimensionRef&) const = default;
};

struct DocumentChange {
    std::string number;
    std::string sheet;
    std::string document;
    std::string date;
    std::string zone;
    std::string changed, replaced, added, cancelled, total, incoming;
    std::string description, approver;
    bool operator==(const DocumentChange&) const = default;
};

struct SheetDimension {
    std::string id;
    std::string kind = "linear";
    std::string orientation;
    std::string view;
    std::vector<DimensionRef> refs;
    double offset = 0;
    double angle = 0;
    std::optional<std::array<int, 2>> sector;
    std::optional<std::string> prefix, text, suffix;
    std::optional<std::string> tolerance;
    bool brk = false;
    bool exact = false;
    bool bisector = false;
    bool shelf = false;
    bool reference = false;
    std::optional<std::string> arrows;
    std::optional<std::string> terminator;
    std::optional<std::string> place;
    std::optional<double> textShift;
    bool plainSteps = false;
    bool jog = false;
    bool stagger = false;
    std::optional<std::string> holeSign;
    bool commonShelf = false;
    bool referenceTolerance = false;
    bool notToScale = false;
    std::optional<std::string> limit;
    std::optional<std::string> sign;
    std::optional<Json> fit;
    std::optional<Json> source;
    bool operator==(const SheetDimension&) const = default;
};

struct SheetMark {
    std::string id;
    std::string kind = "annotation";
    std::string view;
    std::string source;
    std::optional<std::array<double, 2>> position;
    std::optional<std::array<double, 2>> target;
    std::vector<std::string> group;
    std::vector<int> counts;
    std::string text;
    bool forbidden = false;
    std::string direction;
    bool local = false;
    std::optional<Json> def;
    bool operator==(const SheetMark&) const = default;
};

struct DismissedMark {
    std::string kind;
    std::string model;
    std::string source;
    bool operator==(const DismissedMark&) const = default;
};

struct ConstructionPoint {
    std::array<double, 2> xy{0, 0};
    std::string bind;
    std::string name;
    std::optional<double> at;
    int side = 0;
    std::optional<double> angle;
    std::string name2;
    bool operator==(const ConstructionPoint&) const = default;
};

struct SheetConstruction {
    std::string id;
    std::string kind = "line";
    std::string view;
    std::vector<ConstructionPoint> points;
    std::optional<double> radius;
    std::string line;
    bool operator==(const SheetConstruction&) const = default;
};

}
