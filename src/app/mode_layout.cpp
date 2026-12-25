// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/mode_layout.h"

#include <algorithm>

namespace construe::app {

ConfirmTips confirmTips(Mode m, bool candidatePending) {
    const ModeConfirm c = modeConfirm(m);
    ConfirmTips t;
    if (m == Mode::Sketch) t = {"ui.confirm.exitSketchTip", "ui.confirm.cancelSketchTip"};
    else if (c.accept == ConfirmAction::ToPart || c.accept == ConfirmAction::ToPartRebuild) t = {"ui.confirm.closeTip", {}};
    else t = {"ui.confirm.okTip", "ui.feature.cancelEsc"};
    if (candidatePending && c.accept != ConfirmAction::None) t.ok = "ui.sel.okWait";
    if (c.accept == ConfirmAction::None) t.ok = {};
    if (c.cancel == ConfirmAction::None) t.cancel = {};
    return t;
}

ModeConfirm modeConfirm(Mode m) {
    using A = ConfirmAction;
    switch (m) {
        case Mode::Part: return {};
        case Mode::PickPlane: return {A::None, A::None, A::ToPart};
        case Mode::Sketch: return {A::ExitSketch, A::CancelSketch, A::SketchEscape};
        case Mode::FeatureEdit: return {A::AcceptFeature, A::CancelFeature, A::CancelFeature};
        case Mode::ExportStl: return {A::AcceptExport, A::ToPart, A::ToPart};
        case Mode::Import: return {A::AcceptImport, A::ToPart, A::ToPart};
        case Mode::Settings: return {A::AcceptSettings, A::ToPart, A::ToPart};
        case Mode::Properties: return {A::ToPart, A::None, A::ToPart};
        case Mode::Section: return {A::AcceptSection, A::ToPartRebuild, A::ToPartRebuild};
        case Mode::Mate: return {A::AcceptMate, A::ToPart, A::ToPart};
        case Mode::Weld: return {A::AcceptWeld, A::ToPart, A::ToPart};
        case Mode::Interference: return {A::ToPartRebuild, A::None, A::ToPartRebuild};
        case Mode::Annotation: return {A::AcceptAnnotation, A::ToPart, A::ToPart};
        case Mode::Library: return {A::AcceptLibrary, A::ToPart, A::ToPart};
        case Mode::LibrarySave: return {A::AcceptLibrarySave, A::ToPart, A::ToPart};
        case Mode::Solution: return {A::AcceptSolution, A::ToPart, A::ToPart};
        case Mode::SolutionRecord: return {A::AcceptSolutionRecord, A::ToPart, A::ToPart};
        case Mode::InstancePattern: return {A::AcceptInstancePattern, A::ToPart, A::ToPart};
        case Mode::Repair: return {A::RepairDone, A::RepairRevert, A::RepairDone};
        case Mode::Freeform: return {A::FreeformDone, A::None, A::FreeformDone};
        case Mode::Mold: return {A::ToPartRebuild, A::None, A::ToPartRebuild};
    }
    return {};
}

ModeTraits modeTraits(Mode m) {
    switch (m) {
        case Mode::Part: return {true, true, false, false, true, false};
        case Mode::PickPlane: return {true, true, false, false, false, true};
        case Mode::FeatureEdit: return {false, false, true, false, false, true};
        case Mode::Sketch: return {true, true, false, false, true, false};
        case Mode::ExportStl: return {false, false, true, false, false, false};
        case Mode::Import: return {false, false, true, false, false, false};
        case Mode::Settings: return {false, false, true, false, false, false};
        case Mode::Properties: return {true, true, true, false, false, true};
        case Mode::Section: return {false, false, true, false, false, true};
        case Mode::Mate: return {false, false, true, false, false, true};
        case Mode::Weld: return {false, false, true, false, false, true};
        case Mode::Interference: return {false, false, true, false, false, false};
        case Mode::Annotation: return {false, false, true, false, false, true};
        case Mode::Library: return {false, false, false, true, false, true};
        case Mode::LibrarySave: return {false, false, true, false, false, false};
        case Mode::Solution: return {false, false, false, true, false, true};
        case Mode::SolutionRecord: return {false, false, true, false, false, true};
        case Mode::InstancePattern: return {false, false, true, false, false, true};
        case Mode::Repair: return {false, false, true, false, false, true};
        case Mode::Freeform: return {true, true, true, false, false, true};
        case Mode::Mold: return {false, false, true, false, false, false};
    }
    return {};
}

ModeLayout modeLayout(Mode m, bool revolvePanel) {
    ModeLayout l;
    const bool sketch = m == Mode::Sketch;
    l.ribbonTab = sketch ? 1 : 0;
    l.sketchCommands = sketch;
    l.partCommands = m == Mode::Part;
    const ModeTraits t = modeTraits(m);
    l.propsVisible = t.panel;
    l.rightPanel = t.rightPanel;
    l.treeCommands = t.treeCommands;
    l.sketchTool = sketch;
    l.planesVisible = !sketch;
    l.axesVisible = m == Mode::FeatureEdit && revolvePanel;
    l.keepSelection = m == Mode::Part || m == Mode::Properties;
    const ModeConfirm c = modeConfirm(m);
    l.confirmOk = c.accept != ConfirmAction::None;
    l.confirmCancel = c.cancel != ConfirmAction::None;
    l.pickPlaneHint = m == Mode::PickPlane;
    return l;
}

int ribbonTabForMode(Mode m, RibbonElement e, bool study, bool motion) {
    if (m == Mode::Sketch) return RIBBON_TAB_SKETCH;
    if (study && m == Mode::Part) return RIBBON_TAB_ANALYSIS;
    if (motion && m == Mode::Part) return RIBBON_TAB_MOTION;
    switch (e) {
        case RibbonElement::Assembly: return RIBBON_TAB_ASSEMBLY;
        case RibbonElement::Drawing: return RIBBON_TAB_DRAWING;
        case RibbonElement::Machining: return RIBBON_TAB_MACHINING;
        case RibbonElement::Mold: return RIBBON_TAB_MOLD;
        default: return RIBBON_TAB_PART;
    }
}

int ribbonTabAfterModeChange(int previousModeTab, int modeTab, int current, bool autoSwitch) {
    if (!autoSwitch || previousModeTab == modeTab) return current;
    return modeTab;
}

std::vector<int> openPanelSizes(std::vector<int> sizes, size_t index, int minWidth, size_t from) {
    if (index >= sizes.size() || from >= sizes.size() || index == from || sizes[index] >= minWidth) return sizes;
    const int need = minWidth - sizes[index];
    sizes[index] = minWidth;
    sizes[from] = std::max(0, sizes[from] - need);
    return sizes;
}

PartReturn partReturn(Mode from, Mode to, bool documentChanged) {
    if (from == to || to != Mode::Part) return PartReturn::None;
    if (from == Mode::FeatureEdit) return documentChanged ? PartReturn::FeatureApplied : PartReturn::FeatureCancelled;
    return PartReturn::Other;
}

}
