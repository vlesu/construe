// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app/mode_layout.h"
#include "app_features/feature_tree_api.h"
#include "doc/types.h"

#include <string>
#include <string_view>
#include <vector>

namespace construe::regen {
struct AssemblyState;
}

namespace construe::app {

using ElementKind = TreeElementKind;

struct AvailabilityState {
    Mode mode = Mode::Part;
    ElementKind kind = ElementKind::Part;
    bool view3d = true;
    bool hasBody = false;
    bool hasPatternable = false;
    bool hasMold = false;
    bool moldAssembly = false;
    bool sheetParams = false;
    bool sheetBody = false;
    bool sheetPart = false;
    int instances = 0;
    int interferenceMembers = 0;
    bool hasSheetView = false;
    bool hasAssemblyView = false;
    bool partsListPossible = false;
    bool hasPath = false;
    bool hasLinks = false;
    bool hasLibraryParts = false;
    bool canUndo = false, canRedo = false;
    bool canUndoAgent = false;
    bool planeSelected = false;
    bool normalToTarget = false;
    bool sketchHasEntities = false;
    int sketchWeak = 0;
    bool sketchGroupSelected = false;
    bool sketchCurveSelected = false;
    bool otherSketch = false;
    bool bodyTopology = false;
    bool confirmAcceptable = true;
    bool exportPending = false;
    bool deletable = false;
    bool copyable = false;
    bool pasteable = false;
    bool lastCommandRunnable = false;
    ElementKind subjectKind = ElementKind::Part;
};

struct CommandRule {
    std::string_view name;
    std::string_view condition;
    bool (*available)(const AvailabilityState&);
    std::string_view whyKey = {};
};

int assemblyInstanceCount(const doc::Element& el, const regen::AssemblyState* published);

const std::vector<CommandRule>& commandRules();
const CommandRule* commandRule(std::string_view objectName);
bool commandAvailable(std::string_view objectName, const AvailabilityState& s);

const std::vector<std::string_view>& partRibbonLayout(bool sheet);
const std::vector<const char*>& partKindTreeItems(bool sheetPart);
bool sheetRibbon(const AvailabilityState& s);
bool sketchOnFlat(const doc::Document& d, const std::string& sketch);

}
