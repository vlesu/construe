// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"
#include "app_features/appearance_block_api.h"
#include "app_features/feature_panel_frame_api.h"
#include "app_service/settings.h"
#include "app_service/windows.h"
#include "app_widgets/decimal_input.h"
#include "app_drawing/sheet_output.h"

#include "app/document_hub.h"

#include "app/part_tool.h"
#include "api/core.h"
#include "api_drawing/presentation.h"
#include "api_elements/elements.h"
#include "api_drawing/drawings.h"
#include "api_exchange_brep/brep.h"
#include "api_exchange_mesh/mesh.h"
#include "api_sheet/sheet_metal.h"
#include "api_features/features.h"
#include "api_geometry/geometry.h"
#include "api_library/catalogs.h"
#include "api_local/local_session.h"
#include "api_sheet/sheet_metal.h"
#include "api_sketch/sketch.h"
#include "api_variables/variables.h"
#include "api_sketch/sketch_ops.h"
#include "app_view/scene.h"

#include "app_service/constraint_commands.h"
#include "app_widgets/hotkeys_table.h"
#include "app_assembly/drive_dialog_api.h"
#include "app_widgets/icons.h"
#include "app_widgets/keys.h"
#include "app_widgets/messages.h"
#include "app_widgets/retranslate.h"
#include "app_widgets/theme.h"

#include <QLocale>
#include <QApplication>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

#include "app/app_data.h"
#include "font/font.h"
#include "kernel/queries.h"
#include "library/standards.h"
#include <QActionGroup>
#include <QCloseEvent>
#include <QCheckBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QHeaderView>
#include <QTableWidget>

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <numbers>
#include <tuple>

namespace construe::app {

void MainWindow::cmdThread() {
    if (mode_ != Mode::Part) return;
    const PanelPreselection pre = featurePreselection(*thread_);
    previewId_.clear();
    previewValid_ = false;
    panel_ = thread_;
    setMode(Mode::FeatureEdit);
    thread_->beginNew(std::nullopt);
    for (const auto& t : pre.taken)
        if (t.kind == PickTarget::Kind::Face) thread_->setFace(t.name, t.body);
    syncPanelSelection();
    contextPreselectionHint(pre);
}

void MainWindow::cmdGear() {
    if (mode_ != Mode::Part) return;
    const PanelPreselection pre = featurePreselection(*gear_);
    previewId_.clear();
    previewValid_ = false;
    panel_ = gear_;
    setMode(Mode::FeatureEdit);
    gear_->beginNew(std::nullopt);
    for (const auto& t : pre.taken)
        if (t.kind == PickTarget::Kind::Face) gear_->setFace(t.name);
    syncPanelSelection();
    contextPreselectionHint(pre);
}

void MainWindow::cmdPulleyGroove() {
    if (mode_ != Mode::Part) return;
    const PanelPreselection pre = featurePreselection(*pulley_);
    previewId_.clear();
    previewValid_ = false;
    panel_ = pulley_;
    setMode(Mode::FeatureEdit);
    pulley_->beginNew(std::nullopt);
    for (const auto& t : pre.taken)
        if (t.kind == PickTarget::Kind::Face) pulley_->setFace(t.name);
    syncPanelSelection();
    contextPreselectionHint(pre);
}

void MainWindow::cmdAsmDrive(const std::optional<std::string>& editing) {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    std::vector<std::string> shafts;
    const auto doc = api::core(model_->session()).document().document;
    for (const auto& t : view_->selection())
        if (t.kind == PickTarget::Kind::Face)
            if (auto r = mateRefOf(t, doc->active()); !r.empty()) shafts.push_back(r);
    if (!editing && shafts.size() < 2) {
        feedback_->fail(Error("API_INVALID_ARGUMENT").with("name", std::string("shafts")));
        return;
    }
    QDialog* d = app_assembly::createDriveDialog(model_->session(), shafts, editing, this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->show();
}

void MainWindow::cmdHole() {
    if (mode_ != Mode::Part) return;
    const SketchPreselection pre = sketchPreselection([this] { return model_->freeSketchAboveMarker(AppModel::SketchUse::HolePoints); });
    const std::optional<std::string> sk = pre.sketch;
    const std::optional<PickTarget> base = pre.base;
    previewId_.clear();
    previewValid_ = false;
    panel_ = hole_;
    hole_->setDefaultCut(appSettings_->connectionCut());
    setMode(Mode::FeatureEdit);
    hole_->beginNew(sk);
    if (base) startBaseSketch(*base);
}

void MainWindow::cmdFrame() {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    const std::set<PickTarget> pre = view_->selection();
    previewId_.clear();
    previewValid_ = false;
    panel_ = frame_;
    setMode(Mode::FeatureEdit);
    view_->setSelection({});
    frame_->beginNew(std::nullopt);
    updateSketchPicks();
    for (const auto& t : pre)
        if (t.kind == PickTarget::Kind::SketchEntity) frame_->pick(t);
    syncPanelSelection();
}

void MainWindow::cmdLoft() {
    if (mode_ != Mode::Part) return;
    std::vector<std::string> pre;
    const auto d = api::core(model_->session()).document().document;
    for (const auto& f : d->active().features())
        for (auto* it : tree_->treeWidget()->selectedItems())
            if (f->sketchData() && it->data(0, FeatureTreeRole::IdRole).toString().toStdString() == f->id()) pre.push_back(f->id());
    std::optional<PickTarget> base;
    if (pre.empty()) {
        const SketchPreselection one = sketchPreselection(nullptr);
        if (one.sketch) pre.push_back(*one.sketch);
        base = one.base;
    }
    previewId_.clear();
    previewValid_ = false;
    panel_ = loft_;
    setMode(Mode::FeatureEdit);
    loft_->beginNew(std::nullopt);
    for (const auto& id : pre) loft_->setSketch(id);
    updateRegions();
    if (base) startBaseSketch(*base);
}

void MainWindow::cmdDraft() {
    if (mode_ != Mode::Part) return;
    const PanelPreselection pre = featurePreselection(*draft_);
    previewId_.clear();
    previewValid_ = false;
    panel_ = draft_;
    setMode(Mode::FeatureEdit);
    draft_->beginNew(std::nullopt);
    if (auto pl = treeSelectedPlane()) draft_->pick({PickTarget::Kind::Plane, {}, *pl});
    bool anyFace = false;
    for (const auto& t : pre.taken) anyFace = anyFace || t.kind == PickTarget::Kind::Face;
    if (anyFace) draft_->activateFaces();
    for (const auto& t : pre.taken)
        if (t.kind == PickTarget::Kind::Face) draft_->pick(t);
    syncPanelSelection();
    contextPreselectionHint(pre);
}

void MainWindow::cmdSheetMetal() {
    if (mode_ != Mode::Part) return;
    const auto d = api::core(model_->session()).document().document;
    if (!availabilityState().sheetPart && d->active().kind() == "part") {
        cmdConvertPart(d->active().id(), true);
        return;
    }
    for (const auto& f : d->active().features())
        if (f->type() == doc::FeatureType::SheetMetal) {
            editFeature(f->id());
            return;
        }
    previewId_.clear();
    previewValid_ = false;
    panel_ = sheetMetal_;
    setMode(Mode::FeatureEdit);
    sheetMetal_->beginNew(std::nullopt);
}

void MainWindow::cmdSheetJog() {
    if (mode_ != Mode::Part) return;
    sheetBend_->setJogMode(true);
    startFeature(sheetBend_);
}

void MainWindow::cmdSheetCorner() {
    if (mode_ != Mode::Part) return;
    std::vector<std::string> faces;
    const PanelPreselection pre = featurePreselection(*sheetCorner_);
    for (const auto& t : pre.taken)
        if (t.kind == PickTarget::Kind::Face) faces.push_back(t.name);
    previewId_.clear();
    previewValid_ = false;
    panel_ = sheetCorner_;
    setMode(Mode::FeatureEdit);
    sheetCorner_->beginNew(std::nullopt);
    sheetCorner_->setFaces(faces);
    syncPanelSelection();
    contextPreselectionHint(pre);
}

void MainWindow::cmdSheetFlange(bool hem) {
    if (mode_ != Mode::Part) return;
    sheetFlange_->setHemMode(hem);
    std::vector<std::string> edges;
    const PanelPreselection pre = featurePreselection(*sheetFlange_);
    for (const auto& t : pre.taken)
        if (t.kind == PickTarget::Kind::Edge) edges.push_back(t.name);
    previewId_.clear();
    previewValid_ = false;
    panel_ = sheetFlange_;
    setMode(Mode::FeatureEdit);
    sheetFlange_->beginNew(std::nullopt);
    sheetFlange_->setEdges(edges);
    syncPanelSelection();
    contextPreselectionHint(pre);
}

void MainWindow::cmdSheetUnfold() {
    if (mode_ != Mode::Part) return;
    unfold_.toggle(api::core(model_->session()).document().document->active().id());
    syncUnfoldButton();
    rebuildScene();
}

void MainWindow::syncUnfoldButton() {
    if (QToolButton* b = ribbonButton("sheetUnfold")) {
        b->setChecked(unfolded());
        b->setToolTip(unfolded() ? txt("ui.main.foldShowTheFoldedPart") : txt("ui.main.unfoldShowTheSheetMetal"));
    }
}

void MainWindow::cmdSheetLoft() {
    if (mode_ != Mode::Part) return;
    std::vector<std::string> sketches;
    const auto d = api::core(model_->session()).document().document;
    for (const auto& id : tree_->selectedFeatureIds())
        if (const auto f = d->active().find(id); f && f->sketchData()) sketches.push_back(id);
    if (sketches.size() != 2) {
        feedback_->fail(Error("SHEET_LOFT").with("detail", std::string("sketches")));
        return;
    }
    auto r = api_features::of(model_->session()).addFeature(Json{{"type", "sheetWall"}, {"sketch", sketches[0]}, {"profiles", "all"}, {"loft", sketches[1]}});
    if (!r) feedback_->fail(r.error());
}

void MainWindow::cmdSheetFlatCut() {
    if (mode_ != Mode::Part) return;
    previewId_.clear();
    previewValid_ = false;
    panel_ = sheetCut_;
    setMode(Mode::FeatureEdit);
    view_->setSelection({});
    sheetCut_->beginNew(std::nullopt);
    openBaseSketch(Json{{"sheetFlat", true}}, {});
}

void MainWindow::cmdShell() {
    if (mode_ != Mode::Part) return;
    std::vector<std::string> faces;
    const PanelPreselection pre = featurePreselection(*shell_);
    for (const auto& t : pre.taken)
        if (t.kind == PickTarget::Kind::Face) faces.push_back(t.name);
    previewId_.clear();
    previewValid_ = false;
    panel_ = shell_;
    setMode(Mode::FeatureEdit);
    shell_->beginNew(std::nullopt);
    shell_->setFaces(faces);
    syncPanelSelection();
    contextPreselectionHint(pre);
}

void MainWindow::cmdSheetOp(FeaturePanel* panel) {
    if (mode_ != Mode::Part) return;
    const PanelPreselection pre = featurePreselection(*panel);
    previewId_.clear();
    previewValid_ = false;
    panel_ = panel;
    setMode(Mode::FeatureEdit);
    panel->beginNew(std::nullopt);
    for (const auto& t : pre.taken) panel->pick(t);
    syncPanelSelection();
    contextPreselectionHint(pre);
}

void MainWindow::cmdPattern(PatternPanel* panel, const std::string& mode) {
    if (mode_ != Mode::Part) return;
    const std::set<PickTarget> pre = view_->selection();
    PanelPreselection preOrder = featurePreselection(*panel, true);
    std::vector<std::string> preFeatures;
    for (auto* it : tree_->treeWidget()->selectedItems()) {
        const QString kind = it->data(0, FeatureTreeRole::KindRole).toString();
        const std::string id = it->data(0, FeatureTreeRole::IdRole).toString().toStdString();
        if (kind == "feature" && !treeTarget(kind, id, false)) preFeatures.push_back(id);
    }
    {
        const auto d = api::core(model_->session()).document().document;
        std::erase_if(preFeatures, [&](const std::string& id) { return !aboveInTree(d->active(), id, std::nullopt); });
        std::erase_if(preOrder.taken, [&](const PickTarget& t) { return !aboveInTree(d->active(), pickFeature(t), std::nullopt); });
    }
    previewId_.clear();
    previewValid_ = false;
    panel_ = panel;
    setMode(Mode::FeatureEdit);
    panel->startNewMode(mode);
    for (const auto& id : preFeatures) panel->toggleFeature(id);
    for (const auto& t : preOrder.taken) panel->pick(t);
    if (auto pl = treeSelectedPlane(); pl && panel->isMirror() && pre.empty()) panel->pick({PickTarget::Kind::Plane, {}, *pl});
    syncPanelSelection();
    contextPreselectionHint(preOrder);
}

std::optional<PickTarget> MainWindow::selectedBase() const { return sketchPreselection(nullptr).base; }

SketchPreselection MainWindow::sketchPreselection(const std::function<std::optional<std::string>()>& aboveMarker) const {
    std::optional<std::string> plane = treeSelectedPlane();
    if (plane && *plane == usedTreePlane_) plane.reset();
    std::set<PickTarget> view;
    for (const auto& t : view_->selection())
        if (!(t.kind == PickTarget::Kind::Plane && t.name == usedTreePlane_)) view.insert(t);
    const auto d = api::core(model_->session()).document().document;
    return preselectSketch(d->active(), tree_->selectedIds("feature"), view, plane, aboveMarker);
}

void MainWindow::cmdCsys() {
    if (mode_ != Mode::Part) return;
    const PanelPreselection pre = featurePreselection(*csys_);
    previewId_.clear();
    previewValid_ = false;
    panel_ = csys_;
    setMode(Mode::FeatureEdit);
    csys_->beginNew(std::nullopt);
    for (const auto& t : pre.taken) csys_->pick(assemblyPick(t));
    syncPanelSelection();
    contextPreselectionHint(pre);
}

void MainWindow::cmdPoint() {
    if (mode_ != Mode::Part) return;
    const std::set<PickTarget> pre = view_->selection();
    previewId_.clear();
    previewValid_ = false;
    panel_ = point_;
    setMode(Mode::FeatureEdit);
    point_->beginNew(std::nullopt);
    for (const auto& t : pre) point_->pick(assemblyPick(t));
    syncPanelSelection();
}

void MainWindow::cmdSketch3d() {
    if (mode_ != Mode::Part) return;
    previewId_.clear();
    previewValid_ = false;
    panel_ = sketch3d_;
    setMode(Mode::FeatureEdit);
    sketch3d_->beginNew(std::nullopt);
    setPrompt(sketch3d_->commandPanel()->prompt());
}

void MainWindow::cmdParam(bool surface) {
    if (mode_ != Mode::Part) return;
    ParamPanel* p = surface ? paramSurface_ : paramCurve_;
    const PanelPreselection pre = featurePreselection(*p);
    previewId_.clear();
    previewValid_ = false;
    panel_ = p;
    setMode(Mode::FeatureEdit);
    p->beginNew(std::nullopt);
    for (const auto& t : pre.taken) p->pick(assemblyPick(t));
    syncPanelSelection();
    contextPreselectionHint(pre);
}

void MainWindow::startFeature(FeaturePanel* panel) {
    if (mode_ != Mode::Part) return;
    const auto use = panel == rib_ ? AppModel::SketchUse::Curves : AppModel::SketchUse::Regions;
    const SketchPreselection pre = sketchPreselection([this, use] { return model_->freeSketchAboveMarker(use); });
    std::optional<std::string> sk = pre.sketch;
    std::optional<PickTarget> base = pre.base;
    std::vector<std::pair<std::string, std::string>> preRegions;
    for (const auto& t : view_->selection())
        if (t.kind == PickTarget::Kind::Region) preRegions.push_back({t.body, t.name});
    previewId_.clear();
    previewValid_ = false;
    panel_ = panel;
    setMode(Mode::FeatureEdit);
    view_->setSelection({});
    if (!preRegions.empty()) {
        panel->beginNew(preRegions.front().first);
        for (const auto& [skId, rid] : preRegions)
            if (skId == preRegions.front().first) panel->toggleRegion(skId, rid);
    } else {
        panel->beginNew(sk);
    }
    updateRegions();
    if (dynamic_cast<RevolvePanel*>(panel)) updateSketchPicks();
    if (preRegions.empty() && base && !startBaseSketch(*base)) setPrompt(text("ui.status.needSketchOrBase"));
}

void MainWindow::switchSweepPath(bool helix) {
    FeaturePanel* to = helix ? static_cast<FeaturePanel*>(coil_) : static_cast<FeaturePanel*>(sweep_);
    if (mode_ != Mode::FeatureEdit || panel_ == to || (panel_ != sweep_ && panel_ != coil_)) return;
    const FeaturePanelCarry c = panel_->carry();
    previewId_.clear();
    previewValid_ = false;
    panel_ = to;
    setMode(Mode::FeatureEdit);
    to->adopt(c);
    updateRegions();
    updateSketchPicks();
    syncPanelSelection();
}

void MainWindow::editFeature(const std::string& id) {
    if (mode_ != Mode::Part) return;
    const auto f = api::core(model_->session()).document().document->active().find(id);
    if (!f || f->sketchData() || f->type() == doc::FeatureType::Import) return;
    if (f->type() == doc::FeatureType::Connection) return openSolutionWizard(id);
    if (f->type() == doc::FeatureType::Drive) return cmdAsmDrive(id);
    if (f->type() == doc::FeatureType::SolidFromSurface) return;
    if (f->type() == doc::FeatureType::Freeform) return startFreeform(id);
    if (f->type() == doc::FeatureType::ConnectionCut) {
        if (auto s = api_features::of(model_->session()).updateFeature(id, Json::object()); !s) feedback_->fail(s.error());
        return;
    }
    previewId_.clear();
    previewValid_ = false;
    if (f->extrude()) panel_ = extrude_;
    else if (f->revolve()) panel_ = revolve_;
    else if (f->type() == doc::FeatureType::Csys) panel_ = csys_;
    else if (f->type() == doc::FeatureType::Point) panel_ = point_;
    else if (f->type() == doc::FeatureType::Sketch3d) panel_ = sketch3d_;
    else if (f->type() == doc::FeatureType::ParamCurve) panel_ = paramCurve_;
    else if (f->type() == doc::FeatureType::ParamSurface) panel_ = paramSurface_;
    else if (f->refGeom()) panel_ = f->type() == doc::FeatureType::Plane ? refPlane_ : refAxis_;
    else if (f->type() == doc::FeatureType::Mirror) panel_ = mirror_;
    else if (f->type() == doc::FeatureType::Shell) panel_ = shell_;
    else if (f->type() == doc::FeatureType::Thicken) panel_ = thicken_;
    else if (f->type() == doc::FeatureType::SurfaceTrim) panel_ = surfaceTrim_;
    else if (f->type() == doc::FeatureType::Draft) panel_ = draft_;
    else if (doc::isHelicalSweep(*f)) panel_ = coil_;
    else if (f->type() == doc::FeatureType::Sweep) panel_ = sweep_;
    else if (f->type() == doc::FeatureType::Loft) panel_ = loft_;
    else if (f->type() == doc::FeatureType::Hole) panel_ = hole_;
    else if (f->type() == doc::FeatureType::Frame) panel_ = frame_;
    else if (f->type() == doc::FeatureType::Thread) panel_ = thread_;
    else if (f->type() == doc::FeatureType::Gear || f->type() == doc::FeatureType::Sprocket) panel_ = gear_;
    else if (f->type() == doc::FeatureType::PulleyGroove) panel_ = pulley_;
    else if (f->type() == doc::FeatureType::Rib) panel_ = rib_;
    else if (f->type() == doc::FeatureType::TabSlot) panel_ = tabSlot_;
    else if (f->type() == doc::FeatureType::SheetMetal) panel_ = sheetMetal_;
    else if (f->type() == doc::FeatureType::SheetWall) panel_ = sheetWall_;
    else if (f->type() == doc::FeatureType::SheetFlange) panel_ = sheetFlange_;
    else if (f->type() == doc::FeatureType::SheetBend) panel_ = sheetBend_;
    else if (f->type() == doc::FeatureType::SheetCut) panel_ = sheetCut_;
    else if (f->type() == doc::FeatureType::SheetCorner) panel_ = sheetCorner_;
    else if (f->type() == doc::FeatureType::SheetForm) panel_ = sheetForm_;
    else if (const auto mp = moldPanels_.find(f->type()); mp != moldPanels_.end()) panel_ = mp->second;
    else if (f->pattern()) panel_ = pattern_;
    else panel_ = f->type() == doc::FeatureType::Fillet ? fillet_ : chamfer_;
    setMode(Mode::FeatureEdit);
    panel_->beginEdit(id);
    if (dynamic_cast<RevolvePanel*>(panel_) || panel_ == frame_) updateSketchPicks();
    syncPanelSelection();
    tree_->rebuild(id);
}

void MainWindow::requestPreview() {
    if (mode_ != Mode::FeatureEdit || !panel_->access()->canAccept()) return;
    if (panel_ == freeform_) return;
    auto r = api_features::of(model_->session()).previewFeature(panel_->fullDefinition(), panel_->access()->editing(), panel_->aux());
    if (!r) {
        panel_->setPreviewMessage(errorText(r.error()), true);
        previewPlace_.clear();
        updateErrorPlaces();
        return;
    }
    previewId_ = QString::fromStdString(*r);
    previewValid_ = false;
    model_->notePreviewRequested(previewId_);
}

void MainWindow::acceptFeature() {
    if (mode_ != Mode::FeatureEdit || !panel_->access()->canAccept()) return;
    if (panel_ == freeform_) return acceptFreeform();
    if (!panel_->tolerancesValid()) {
        showToast(panel_->toleranceError(), true);
        return;
    }
    auto& s = model_->session();
    Status st = okStatus();
    const auto editing = panel_->access()->editing();
    api::core(s).beginGroup(featureUndoGroup(panel_->fullDefinition()));
    if (editing) {
        const Json def = panel_->fullDefinition();
        const auto oldDef = api_features::of(s).featureDefinition(*editing);
        if (!oldDef || *oldDef != def || !panel_->aux().empty()) st = api_features::of(s).updateFeature(*editing, def, panel_->aux());
    } else {
        auto r = api_features::of(s).addFeature(panel_->fullDefinition(), panel_->aux());
        if (!r) st = r.error();
    }
    api::core(s).endGroup();
    if (!st) {
        panel_->setPreviewMessage(errorText(st.error()), true);
        previewPlace_.clear();
        updateErrorPlaces();
        return;
    }
    if (panel_ == fillet_ && fillet_->autoRound()) appSettings_->setRecord("sheet/roundAllRadius", QString::fromStdString(fillet_->access()->sizeField()->expression()));
    api_features::of(s).cancelPreview();
    model_->notePreviewCancelled();
    previewId_.clear();
    previewValid_ = false;
    setMode(Mode::Part);
    tree_->rebuild();
}

void MainWindow::cmdSheetRoundAll() {
    if (mode_ != Mode::Part) return;
    const QString radius = appSettings_->record("sheet/roundAllRadius");
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const auto r = api_sheet::of(model_->session()).sheetRoundAll(radius.toStdString());
    QApplication::restoreOverrideCursor();
    if (!feedback_->report(r)) return;
    tree_->rebuild(r->feature);
    const auto held = api::core(model_->session()).document().document;
    const auto f = held->active().find(r->feature);
    const QString name = f ? QString::fromStdString(f->name()) : QString();
    if (r->created && f && f->edgeFeature()) appSettings_->setRecord("sheet/roundAllRadius", QString::fromStdString(f->edgeFeature()->size()));
    if (!r->changed) {
        showToast(text("ui.sheet.roundAllNothing", {{"name", name}}));
        return;
    }
    if (!r->broken.empty()) {
        QStringList features;
        for (const auto& b : r->broken)
            if (const auto bf = held->active().find(b.feature); bf && !features.contains(QString::fromStdString(bf->name())))
                features << QString::fromStdString(bf->name());
        showToast(text("ui.sheet.roundAllBroken", {{"name", name}, {"features", features.join(", ")}}), ToastKind::Warning);
        editFeature(r->feature);
        return;
    }
    const QString count = QString::number(r->added.size());
    feedback_->done(text(r->created ? "ui.sheet.roundAllCreated" : "ui.sheet.roundAllUpdated", {{"name", name}, {"count", count}}));
}

void MainWindow::cancelFeature() {
    api_features::of(model_->session()).cancelPreview();
    model_->notePreviewCancelled();
    previewId_.clear();
    previewValid_ = false;
    setMode(Mode::Part);
    tree_->rebuild();
}

void MainWindow::showAppSettings(int section) { appSettingsWindow_->showSection(section); }
void MainWindow::showAppSetting(const QString& key) { appSettingsWindow_->showSetting(key.toStdString()); }

bool MainWindow::startInitialSetup(QLocale::Territory territory, int contentVersion) {
    if (initialSetupWidget_) return true;
    if (!initialSetupNeeded(*appSettings_, contentVersion)) {
        resetNewDocumentUnits();
        return false;
    }
    applyInitialSetupValues(*appSettings_, initialSetupValues(*appSettings_, territory));
    initialSetup_ = app_service::createInitialSetupWindow(*appSettings_, this);
    initialSetupWidget_ = initialSetup_->widget();
    initialSetup_->setAvailabilitySource(libraryAvailabilitySource());
    initialSetup_->setClosed([this, contentVersion] {
        recordInitialSetupDone(*appSettings_, contentVersion);
        resetNewDocumentUnits();
        if (initialSetupWidget_) initialSetupWidget_->deleteLater();
    });
    initialSetupWidget_->show();
    initialSetupWidget_->raise();
    initialSetupWidget_->activateWindow();
    return true;
}

std::function<std::vector<library::SystemAvailability>()> MainWindow::libraryAvailabilitySource() {
    return [this] {
        const auto cat = api_library::of(model_->session()).libraryCatalog();
        return cat ? app_library::librarySystemAvailability(*cat) : std::vector<library::SystemAvailability>{};
    };
}

void MainWindow::resetNewDocumentUnits() {
    auto& s = model_->session();
    const std::string unit = effectiveLengthUnit(*appSettings_).toStdString();
    const auto held = api::core(s).document().document;
    if (api::core(s).path() || api::core(s).document().modified || !held || held->lengthUnit() == unit) return;
    api::core(s).newDocument(unit);
}

void MainWindow::applySetting(const QString& key) {
    if (key == "view/mouseProfile")
        view_->setMouseProfile(appSettings_->mouseProfile() == "rightButton" ? View::MouseProfile::RightButton
                                                                            : View::MouseProfile::MiddleButton);
    else if (key.startsWith("keys/selFilter")) {
        applyFilterKeys();
        applyKeyMap();
    } else if (key == "keys/commands")
        applyKeyMap();
    else if (key == "view/hiddenRibbonTabs" || key == "view/autoSwitchPanels")
        applyRibbonTabs();
    else if (key == "view/invertWheel") {
        view_->setInvertWheel(appSettings_->invertWheel());
        for (auto* dv : {drawingView_, specView_})
            if (dv) dv->setInvertWheel(appSettings_->invertWheel());
    }
    else if (key == "view/displayStyle") {
        const auto s = styleFromName(appSettings_->displayStyle().toStdString());
        if (s && styleActions_ && view_->displayStyle() != *s) setDisplayStyle(*s);
    } else if (key == "fonts/textFont")
        api_drawing::Presentation::setPreferredFont(appSettings_->textFont().toStdString());
    else if (key == "drawing/fontGost" || key == "drawing/fontIso") {
        const auto s = key == "drawing/fontIso" ? font::DrawingStandard::Iso : font::DrawingStandard::Gost;
        api_drawing::Presentation::setPreferredDrawingFont(s, appSettings_->value(key).toString().toStdString());
        if (center_ && model_ && drawingActive()) refreshDrawing();
    } else if (key == "library/userDirectory" || key == "library/directories") {
        applyLibraryDirectories();
    } else if (LIBRARY_STANDARD_KEYS.contains(key)) {
        libraryPanel_->setStandards(app_library::standardFilterOf(appSettings_->libraryStandards()));
    } else if (key == "ui/language") {
        applyLanguage();
    } else if (key == "ui/decimalSeparator") {
        applyDecimalSeparator();
    } else if (key == "ui/theme") {
        applyThemeSetting();
    } else if (key == "autosave/intervalMinutes") {
        if (autosave_) autosave_->start(appSettings_->autosaveIntervalMs());
    } else if (key == "export/pdfCompress" || key == "export/dxfBinary" || key == "export/textLayer" || key == "export/dxfPaperSpace" ||
               key == "save/embedGeometry") {
        applySheetFileOptions();
    } else if (key == "fonts/directories") {
        api_drawing::Presentation::setFontDirectories(fontLibraryDirectories(dataDir_, appSettings_->fontDirectories(), systemFontDirectories()));
    } else if (key == "compute/threads") {
        api_local::setComputeThreads(appSettings_->computeThreads());
    }
}

void MainWindow::applySheetFileOptions() {
    api_drawing::drawingsOf(model_->session()).setSheetFileOptions({appSettings_->value("export/pdfCompress").toBool(), appSettings_->value("export/dxfBinary").toBool(),
                                           appSettings_->value("export/textLayer").toBool(), appSettings_->value("export/dxfPaperSpace").toBool()});
    api::core(model_->session()).setEmbedGeometryCache(appSettings_->value("save/embedGeometry").toBool());
}

void MainWindow::applyDecimalSeparator(bool refresh) {
    const QChar sep = separatorForSetting(appSettings_->value("ui/decimalSeparator").toString(), language());
    const bool changed = shownSeparator_ != sep;
    shownSeparator_ = sep;
    api_drawing::Presentation::setDecimalSeparator(sep.toLatin1());
    app_drawing::applyCutLabelFormat(model_->session());
    reapplyDecimalInputs();
    if (!refresh || !changed) return;
    if (tree_) tree_->rebuild(mode_ == Mode::FeatureEdit ? panel_->access()->editing() : std::nullopt);
    if (center_ && drawingActive()) refreshDrawing();
    else rebuildScene();
}

QString MainWindow::settingLanguage() const {
    const QStringList system = testMode_ ? QStringList{"ru"} : QLocale::system().uiLanguages();
    return resolveLanguage(appSettings_->value("ui/language").toString(), system);
}

void MainWindow::applyLanguage() {
    const QString from = shownLanguage_, to = settingLanguage();
    if (from == to) return;
    const bool switching = language() != to;
    if (switching && !setLanguage(to)) return;
    shownLanguage_ = to;
    applyDecimalSeparator(false);
    if (switching) retranslateWidgets(from, to);
    for (FeaturePanel* p : featurePanels()) p->retranslateTitle(from, to);
    api_drawing::of(model_->session()).setDrawingNameTemplate(text("ui.drawing.autoName", {{"name", QStringLiteral("{name}")}}).toStdString());
    api_drawing::of(model_->session()).setCutPlanNameTemplate(text("ui.drawing.cutPlanName", {{"name", QStringLiteral("{name}")}}).toStdString());
    app_drawing::applyCutLabelFormat(model_->session());
    applyFlatLabelFormat(model_->session());
    applyNameBases();
    api_library::of(model_->session()).setLibraryLanguage(to.toStdString());
    app_features::refreshAppearanceBlocks(*this);
    if (mode_ == Mode::Library) libraryPanel_->retranslate();
    if (mode_ == Mode::Solution) solutionWizard_->retranslate();
    if (mode_ == Mode::SolutionRecord) solutionRecorder_->retranslate();
    if (mode_ == Mode::Weld) weld_->retranslate();
    if (mode_ == Mode::Properties) propertiesPanel_->refresh();
    retranslateMold();
    if (mode_ == Mode::Repair) {
        repair_->retranslate();
        syncPanelSelection();
        setPrompt(repair_->slotTree()->places().hint());
    }
    helpWindow_->setLanguage(to.toStdString());
    onDocumentChanged();
    rebuildScene();
    updateUnitsStatus();
}

void MainWindow::cmdDocumentSettings() {
    if (mode_ != Mode::Part) return;
    setMode(Mode::Settings);
}

void MainWindow::acceptSettings() {
    const auto d = api::core(model_->session()).document().document;
    const std::string lu = settingsPanel_->lengthUnit();
    const std::string au = settingsPanel_->angleUnit();
    const auto grid = settingsPanel_->gridStepMm();
    setMode(Mode::Part);
    if (grid && std::abs(*grid - d->sketchGridStep().value_or(doc::SKETCH_GRID_DEFAULT_MM)) > 1e-12)
        if (auto g = api_sketch::of(model_->session()).setSketchGridStep(*grid); !g) feedback_->fail(g.error());
    if (lu == d->lengthUnit() && au == d->angleUnit()) return;
    auto r = api_variables::of(model_->session()).setUnits(lu, au);
    if (!r) feedback_->fail(r.error());
}

void MainWindow::updateUnitsStatus() {
    const auto d = api::core(model_->session()).document().document;
    statusUnits_->setText(QString::fromStdString(app_service::unitsStatusText(d->lengthUnit(), d->angleUnit())));
}

std::optional<construe::Plane> MainWindow::normalToPlane() const {
    auto& s = model_->session();
    if (mode_ == Mode::Sketch) {
        if (const auto st = sketch_->state()) return st->frame;
        return std::nullopt;
    }
    auto refPlane = [&](const std::string& id) -> std::optional<construe::Plane> {
        if (auto p = api_geometry::Geometry::datumPlane(id)) return p;
        for (const auto& pd : view_->planes())
            if (pd.id == id) return pd.frame;
        return std::nullopt;
    };
    auto sketchPlane = [&](const std::string& id) -> std::optional<construe::Plane> {
        const auto f = api::core(s).document().document->active().find(id);
        if (!f || !f->sketchData()) return std::nullopt;
        if (const auto st = api_sketch::of(s).sketchState(id)) return st->frame;
        return std::nullopt;
    };
    if (auto p = treeSelectedPlane()) return refPlane(*p);
    if (auto id = tree_->selectedFeature()) {
        const auto f = api::core(s).document().document->active().find(*id);
        if (f && f->sketchData()) return sketchPlane(*id);
    }
    for (const auto& t : view_->selection()) {
        if (t.kind == PickTarget::Kind::Plane)
            if (auto p = refPlane(t.name)) return p;
        if (t.kind == PickTarget::Kind::Face) {
            const PickTarget a = assemblyPick(t);
            const auto ti = api_geometry::of(s).topologyInfo(a.name, api::StateRef::final());
            if (!ti || !ti->surface || ti->surface->kind != kernel::SurfaceInfo::Kind::Plane) continue;
            construe::Plane fr;
            fr.origin = ti->surface->point;
            fr.normal = ti->surface->dir.normalized();
            Vec3 up = std::abs(fr.normal.y()) > 0.99 ? Vec3(0, 0, fr.normal.y() > 0 ? -1 : 1) : Vec3::UnitY();
            fr.y = (up - fr.normal * up.dot(fr.normal)).normalized();
            fr.x = fr.y.cross(fr.normal);
            return fr;
        }
        if (t.kind == PickTarget::Kind::SketchEntity || t.kind == PickTarget::Kind::Region)
            if (auto p = sketchPlane(t.body)) return p;
    }
    return std::nullopt;
}

void MainWindow::cmdNormalTo() {
    const std::optional<construe::Plane> pl = normalToPlane();
    if (!pl) {
        setPrompt(text("ui.status.pickPlane"));
        return;
    }
    Camera c = view_->targetCamera();
    const QVector3D n(float(pl->normal.x()), float(pl->normal.y()), float(pl->normal.z()));
    if (QVector3D::dotProduct(c.direction, -n) > std::cos(qDegreesToRadians(NORMAL_TO_REPEAT_TOL_DEG))) c.setNormalTo(-n, QVector3D(float(pl->y.x()), float(pl->y.y()), float(pl->y.z())));
    else c.setNormalTo(n, QVector3D(float(pl->y.x()), float(pl->y.y()), float(pl->y.z())));
    view_->animateTo(c);
}

void MainWindow::cmdExportStep(const std::string& csys) {
    if (mode_ != Mode::Part || exportPending_) return;
    QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
    const std::string active = api::core(model_->session()).document().document->active().id();
    const QString suggested = QString::fromStdString(api_exchange_mesh::of(model_->session()).exportFileName(active)) + ".step";
    QString path = QFileDialog::getSaveFileName(this, txt("ui.main.exportStep"), suggested, "STEP (*.step *.stp)", nullptr, opt);
    if (path.isEmpty()) return;
    if (!path.endsWith(".step", Qt::CaseInsensitive) && !path.endsWith(".stp", Qt::CaseInsensitive)) path += ".step";
    auto r = api_exchange_brep::of(model_->session()).exportStep(path.toStdString(), std::nullopt, csys);
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    setProperty("exportPath", path);
    exportPending_ = true;
    model_->noteExportStarted();
    statusRegen_->setText(text("ui.export.running"));
    showExportCancel(QString::fromStdString(*r));
    updateAvailability();
}

void MainWindow::cmdImportStep() {
    if (mode_ != Mode::Part) return;
    QFileDialog::Options opt = testMode_ ? QFileDialog::DontUseNativeDialog : QFileDialog::Options();
    const QString path = QFileDialog::getOpenFileName(this, txt("ui.main.importStep"), QString(), "STEP (*.step *.stp)", nullptr, opt);
    if (path.isEmpty()) return;
    beginImport(path, false);
}

void MainWindow::cmdImportIges() {
    if (mode_ != Mode::Part) return;
    QFileDialog::Options opt = testMode_ ? QFileDialog::DontUseNativeDialog : QFileDialog::Options();
    const QString path = QFileDialog::getOpenFileName(this, txt("ui.main.importIges"), QString(), "IGES (*.igs *.iges)", nullptr, opt);
    if (path.isEmpty()) return;
    beginImport(path, false);
}

void MainWindow::cmdImportMesh() {
    if (mode_ != Mode::Part) return;
    QFileDialog::Options opt = testMode_ ? QFileDialog::DontUseNativeDialog : QFileDialog::Options();
    const QString path = QFileDialog::getOpenFileName(this, txt("ui.main.importMesh"), QString(), txt("ui.main.meshesStl3mfStlStl"), nullptr, opt);
    if (path.isEmpty()) return;
    beginImport(path, true);
}

void MainWindow::cmdReconstruct() {
    if (mode_ != Mode::Part) return;
    const auto d = api::core(model_->session()).document().document;
    if (!d->active().isBody()) return;
    auto r = runReconstruct(d->active().id(), {.roundTolerance = appSettings_->roundTolerance(), .healTolerance = appSettings_->healTolerance(),
                                             .replace = true, .productSeconds = appSettings_->recognizeProductSeconds(),
                                             .bodySeconds = appSettings_->recognizeBodySeconds(), .keepPartial = true});
    if (!r) {
        feedback_->fail(r.error(), FailDetails().in(d.get()));
        return;
    }
    const auto nd = api::core(model_->session()).document().document;
    const int i = nd->elementIndex(r->element);
    const QString name = i >= 0 ? QString::fromStdString(nd->elements()[size_t(i)].name()) : QString();
    QString healNote;
    if (r->heal) {
        auto mm = [](double v) { return QString::number(v, 'g', 3); };
        healNote = r->heal->healed ? " " + text("ui.reconstruct.healed", {{"before", mm(r->heal->toleranceBefore)}, {"after", mm(r->heal->toleranceAfter)}})
                                   : " " + text("ui.reconstruct.healFailed", {{"tol", mm(r->heal->toleranceBefore)}, {"heal", mm(appSettings_->healTolerance())}});
    }
    if (std::any_of(r->notes.begin(), r->notes.end(), [](const auto& n) { return n.first == "limit"; }))
        healNote += " " + text("ui.reconstruct.limit");
    if (!r->lostRefs.empty()) healNote += " " + text("ui.reconstruct.matesLost", {{"count", QString::number(r->lostRefs.size())}});
    if (!r->assembly.empty()) {
        const int ai = nd->elementIndex(r->assembly);
        const QString asmName = ai >= 0 ? QString::fromStdString(nd->elements()[size_t(ai)].name()) : name;
        int full = 0, partial = 0, importOnly = 0;
        for (const auto& p : r->parts) (p.level == "full" ? full : p.level == "partial" ? partial : importOnly)++;
        showToast(text("ui.reconstruct.multi", {{"count", QString::number(r->parts.size())}, {"full", QString::number(full)},
                                                {"partial", QString::number(partial)}, {"importOnly", QString::number(importOnly)},
                                                {"instances", QString::number(r->instances)}, {"name", asmName}}) +
                      healNote,
                  false, keepRecReport(*r));
        return;
    }
    showToast(text(("ui.reconstruct." + r->level).c_str(), {{"name", name}}) + healNote, false, keepRecReport(*r));
}

std::vector<ToastAction> MainWindow::keepRecReport(const api::ReconstructReport& r) {
    auto kept = std::make_shared<const api::ReconstructReport>(r);
    const std::string key = r.assembly.empty() ? r.element : r.assembly;
    recReports_[key] = kept;
    if (!r.assembly.empty())
        for (const auto& p : r.parts) recReports_[p.element] = kept;
    return {{text("ui.recReport.details"), [this, key] { openRecReport(key); }}};
}

void MainWindow::openRecReport(const std::string& element) {
    const auto it = recReports_.find(element);
    if (it == recReports_.end()) return;
    const auto r = it->second;
    const auto d = api::core(model_->session()).document().document;
    auto elementName = [d](const std::string& id) {
        const int i = d->elementIndex(id);
        return i >= 0 ? QString::fromStdString(d->elements()[size_t(i)].name()) : QString();
    };
    auto featureName = [d](const std::string& part, const std::string& fid) {
        const int i = d->elementIndex(part);
        if (i < 0) return QString();
        const auto f = d->elements()[size_t(i)].find(fid);
        return f ? QString::fromStdString(f->name()) : QString();
    };
    const std::string key = r->assembly.empty() ? r->element : r->assembly;
    QString name = elementName(key);
    if (name.isEmpty()) name = QString::fromStdString(key);
    if (!recReport_) {
        recReport_ = app_service::createRecReportWindow(this);
        registerSeparateWindow(recReport_->widget());
        recReport_->setPartRequested([this](const std::string& part) {
            if (mode_ != Mode::Part) return;
            if (auto s = api_elements::of(model_->session()).setActiveElement(part); !s) feedback_->fail(s.error());
        });
        recReport_->setFacesRequested(
            [this](const std::string& part, const std::vector<std::string>& faces) { highlightRecFaces(part, faces); });
    }
    recReport_->open(
        text("ui.recReport.title", {{"name", name}}).toStdString(), *r,
        [&featureName](const std::string& part, const std::string& fid) { return featureName(part, fid).toStdString(); },
        [&elementName](const std::string& id) { return elementName(id).toStdString(); });
}

void MainWindow::highlightRecFaces(const std::string& part, const std::vector<std::string>& faces) {
    if (mode_ != Mode::Part) return;
    const auto d = api::core(model_->session()).document().document;
    if (d->elementIndex(part) < 0) return;
    if (d->activeElement() != part) {
        pendingRecFaces_ = std::make_pair(part, faces);
        if (auto s = api_elements::of(model_->session()).setActiveElement(part); !s) {
            pendingRecFaces_.reset();
            feedback_->fail(s.error());
        }
        return;
    }
    std::set<PickTarget> sel;
    for (const auto& f : faces) sel.insert(withBody(PickTarget{PickTarget::Kind::Face, {}, f}));
    view_->setSelection(sel);
    view_->update();
}

void MainWindow::cmdExportStl() {
    if (mode_ != Mode::Part || exportPending_) return;
    exportKind_ = app_drawing::ExportPanel::Kind::Stl;
    setMode(Mode::ExportStl);
}

bool MainWindow::exportAsShown() const {
    const auto* c = exportPanel_->widget()->findChild<QCheckBox*>("exportAsShown");
    return c && c->isVisibleTo(exportPanel_->widget()) && c->isChecked();
}

void MainWindow::acceptExport() {
    if (exportPanel_->flat()) return acceptFlatExport();
    if (exportPanel_->iges()) return acceptIgesExport();
    const auto o = exportPanel_->meshOptions();
    if (!o) return;
    QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
    const QString suggested = QString::fromStdString(api_exchange_mesh::of(model_->session()).exportFileName(o->element));
    struct FileKind {
        const char* ext;
        QString title, filter;
    };
    const FileKind fk = o->fileFormat == exchange::MeshFileFormat::ThreeMf ? FileKind{".3mf", txt("ui.common.export3mf"), "3MF (*.3mf)"}
                        : o->fileFormat == exchange::MeshFileFormat::Obj   ? FileKind{".obj", txt("ui.export.titleObj"), "OBJ (*.obj)"}
                        : o->fileFormat == exchange::MeshFileFormat::Gltf  ? FileKind{".glb", txt("ui.export.titleGltf"), "glTF (*.glb)"}
                                                                     : FileKind{".stl", txt("ui.common.exportStl"), "STL (*.stl)"};
    const QString ext = fk.ext;
    QString path;
    if (o->perPart) {
        path = QFileDialog::getExistingDirectory(this, txt("ui.main.exportStlFolder"), QString(), opt | QFileDialog::ShowDirsOnly);
        if (path.isEmpty()) return;
    } else {
        path = QFileDialog::getSaveFileName(this, fk.title, suggested + ext, fk.filter, nullptr, opt);
        if (path.isEmpty()) return;
        if (!path.endsWith(ext, Qt::CaseInsensitive)) path += ext;
    }
    auto r = exportAsShown() ? api_exchange_mesh::of(model_->session()).exportMeshesAsShown(path.toStdString(), *o)
                             : api_exchange_mesh::of(model_->session()).exportMeshes(path.toStdString(), *o);
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    setProperty("exportPath", path);
    exportPending_ = true;
    model_->noteExportStarted();
    statusRegen_->setText(text("ui.export.running"));
    showExportCancel(QString::fromStdString(*r));
    setMode(Mode::Part);
}

void MainWindow::acceptIgesExport() {
    const auto o = exportPanel_->igesOptions();
    if (!o) return;
    QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
    const QString suggested = QString::fromStdString(api_exchange_mesh::of(model_->session()).exportFileName(o->element));
    QString path = QFileDialog::getSaveFileName(this, txt("ui.export.titleIges"), suggested + ".igs", "IGES (*.igs *.iges)", nullptr, opt);
    if (path.isEmpty()) return;
    if (!path.endsWith(".igs", Qt::CaseInsensitive) && !path.endsWith(".iges", Qt::CaseInsensitive)) path += ".igs";
    auto r = exportAsShown() ? api_exchange_brep::of(model_->session()).exportIgesAsShown(path.toStdString(), *o)
                             : api_exchange_brep::of(model_->session()).exportIges(path.toStdString(), *o);
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    setProperty("exportPath", path);
    exportPending_ = true;
    model_->noteExportStarted();
    statusRegen_->setText(text("ui.export.running"));
    showExportCancel(QString::fromStdString(*r));
    setMode(Mode::Part);
}

void MainWindow::acceptFlatExport() {
    const auto o = exportPanel_->flatOptions();
    if (!o) return;
    QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
    QString path;
    if (o->perPart) {
        path = QFileDialog::getExistingDirectory(this, txt("ui.main.exportFlatPatternDxfFolder"), QString(), opt | QFileDialog::ShowDirsOnly);
        if (path.isEmpty()) return;
    } else {
        const QString suggested = QString::fromStdString(api_exchange_mesh::of(model_->session()).exportFileName(o->element));
        path = QFileDialog::getSaveFileName(this, txt("ui.common.exportFlatPatternDxf"), suggested + ".dxf", "DXF (*.dxf)", nullptr, opt);
        if (path.isEmpty()) return;
        if (!path.endsWith(".dxf", Qt::CaseInsensitive)) path += ".dxf";
    }
    auto r = api_sheet::of(model_->session()).exportFlatDxf(path.toStdString(), *o);
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    setProperty("exportPath", path);
    exportPending_ = true;
    model_->noteExportStarted();
    statusRegen_->setText(text("ui.export.running"));
    showExportCancel(QString::fromStdString(*r));
    setMode(Mode::Part);
}

void MainWindow::escape() {
    if (ctx_->isVisible() || ctxTimer_.isActive()) {
        ctxTimer_.stop();
        ctx_->hide();
        if (!(mode_ == Mode::Sketch && sketch_->dimensionAutoSelected())) return;
    }
    if (selectionEscape()) return;
    if (mode_ == Mode::FeatureEdit && panel_ == sketch3d_ && sketch3d_->chainActive()) {
        sketch3d_->finishChain();
        setPrompt(sketch3d_->commandPanel()->prompt());
        view_->update();
        return;
    }
    if (mode_ != Mode::Part) {
        runConfirm(modeConfirm(mode_).escape);
        return;
    }
    if (drawingEscape()) return;
    if (!isolated_.empty() && !drawingActive()) {
        exitIsolation();
        return;
    }
    view_->setSelection({});
    tree_->treeWidget()->clearSelection();
}

void MainWindow::sketchEscapeBottom() {
    if (mode_ == Mode::Sketch && !api_sketch::of(model_->session()).sketchChanged()) cmdCancelSketch();
}

void MainWindow::runConfirm(ConfirmAction a) {
    switch (a) {
        case ConfirmAction::None: break;
        case ConfirmAction::ExitSketch: cmdExitSketch(); break;
        case ConfirmAction::CancelSketch: cmdCancelSketch(); break;
        case ConfirmAction::SketchEscape:
            if (!sketch_->escape()) sketchEscapeBottom();
            break;
        case ConfirmAction::AcceptFeature: acceptFeature(); break;
        case ConfirmAction::CancelFeature: cancelFeature(); break;
        case ConfirmAction::AcceptExport: acceptExport(); break;
        case ConfirmAction::AcceptImport: acceptImport(); break;
        case ConfirmAction::AcceptSettings: acceptSettings(); break;
        case ConfirmAction::AcceptSection: acceptSection(); break;
        case ConfirmAction::AcceptAnnotation: acceptAnnotation(); break;
        case ConfirmAction::AcceptMate: acceptMate(); break;
        case ConfirmAction::AcceptWeld: acceptWeld(); break;
        case ConfirmAction::AcceptInstancePattern: acceptInstancePattern(); break;
        case ConfirmAction::AcceptLibrary: acceptLibrary(); break;
        case ConfirmAction::AcceptLibrarySave:
            if (auto* ok = librarySavePanel_->widget()->findChild<QPushButton*>("libSaveOk")) ok->click();
            else acceptLibrarySave();
            break;
        case ConfirmAction::AcceptSolution: acceptSolution(); break;
        case ConfirmAction::AcceptSolutionRecord: acceptSolutionRecord(); break;
        case ConfirmAction::RepairDone: repairDone(); break;
        case ConfirmAction::RepairRevert: repairRevert(); break;
        case ConfirmAction::FreeformDone: freeformDone(); break;
        case ConfirmAction::ToPart: setMode(Mode::Part); break;
        case ConfirmAction::ToPartRebuild:
            setMode(Mode::Part);
            rebuildScene();
            break;
    }
}

}
