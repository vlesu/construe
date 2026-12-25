// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <string_view>

#include <cstddef>
#include <vector>

namespace construe::app {

enum class Mode { Part, PickPlane, FeatureEdit, Sketch, ExportStl, Import, Settings, Properties, Section, Mate, Weld, Interference, Annotation, Library, LibrarySave, Solution, SolutionRecord, InstancePattern, Repair, Freeform, Mold };
inline constexpr Mode ALL_MODES[] = {Mode::Part, Mode::PickPlane, Mode::FeatureEdit, Mode::Sketch, Mode::ExportStl, Mode::Import, Mode::Settings, Mode::Properties, Mode::Section, Mode::Mate, Mode::Weld, Mode::Interference, Mode::Annotation, Mode::Library, Mode::LibrarySave, Mode::Solution, Mode::SolutionRecord, Mode::InstancePattern, Mode::Repair, Mode::Freeform, Mode::Mold};

enum class ConfirmAction {
    None,
    ExitSketch, CancelSketch, SketchEscape,
    AcceptFeature, CancelFeature,
    AcceptExport, AcceptImport, AcceptSettings, AcceptSection, AcceptAnnotation, AcceptMate, AcceptWeld,
    AcceptInstancePattern, AcceptLibrary, AcceptLibrarySave, AcceptSolution, AcceptSolutionRecord,
    RepairDone, RepairRevert,
    FreeformDone,
    ToPart,
    ToPartRebuild,
};
struct ModeConfirm {
    ConfirmAction accept = ConfirmAction::None;
    ConfirmAction cancel = ConfirmAction::None;
    ConfirmAction escape = ConfirmAction::None;
};
ModeConfirm modeConfirm(Mode m);

struct ConfirmTips {
    std::string_view ok;
    std::string_view cancel;
};
ConfirmTips confirmTips(Mode m, bool candidatePending);

struct ModeTraits {
    bool documentCommands = true;
    bool undo = true;
    bool panel = false;
    bool rightPanel = false;
    bool treeCommands = false;
    bool takesPicks = false;
};
ModeTraits modeTraits(Mode m);

struct ModeLayout {
    int ribbonTab = 0;
    bool sketchCommands = false;
    bool partCommands = false;
    bool propsVisible = false;
    bool treeCommands = false;
    bool sketchTool = false;
    bool planesVisible = true;
    bool axesVisible = false;
    bool keepSelection = false;
    bool confirmOk = false;
    bool confirmCancel = false;
    bool pickPlaneHint = false;
    bool rightPanel = false;
};

ModeLayout modeLayout(Mode m, bool revolvePanel);

enum RibbonTab { RIBBON_TAB_PART = 0, RIBBON_TAB_SKETCH = 1, RIBBON_TAB_ASSEMBLY = 2, RIBBON_TAB_DRAWING = 3, RIBBON_TAB_ANALYSIS = 4, RIBBON_TAB_MACHINING = 5, RIBBON_TAB_MOTION = 6, RIBBON_TAB_MOLD = 7 };
enum class RibbonElement { Part, Assembly, Drawing, Machining, Other, Mold };
int ribbonTabForMode(Mode m, RibbonElement e, bool study = false, bool motion = false);
int ribbonTabAfterModeChange(int previousModeTab, int modeTab, int current, bool autoSwitch);

enum class PartReturn {
    None,
    FeatureApplied,
    FeatureCancelled,
    Other,
};
PartReturn partReturn(Mode from, Mode to, bool documentChanged);

std::vector<int> openPanelSizes(std::vector<int> sizes, size_t index, int minWidth, size_t from);

}
