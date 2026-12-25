// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"
#include "app_features/feature_panel_frame_api.h"
#include "app_service/settings.h"
#include "app_service/windows.h"
#include "app_widgets/command_registry.h"
#include "app/action_tracker.h"
#include "app_agent/access.h"
#include "app_agent/settings.h"
#include "app_widgets/session_log_api.h"
#include "app_assembly/weld_panel_api.h"

#include "app/document_hub.h"
#include "app/file_open_events.h"
#include "app_view/gl_setup.h"

#include "app/part_tool.h"
#include "api_sketch/sketch_ops.h"
#include "api/core.h"
#include "api_assembly/assembly_state.h"
#include "api_elements/elements.h"
#include "api_exchange_mesh/mesh.h"
#include "api_features/features.h"
#include "api_geometry/geometry.h"
#include "api_library/catalogs.h"
#include "api_links/links.h"
#include "api_sheet/sheet_metal.h"
#include "api_sketch/sketch.h"
#include "app_view/scene.h"

#include "app_service/constraint_commands.h"
#include "app_widgets/hotkeys_table.h"
#include "app_widgets/icons.h"
#include "app_widgets/keys.h"
#include "app_assembly/mate_logic_api.h"
#include "app_widgets/messages.h"
#include "app_widgets/panel_header_api.h"
#include "app_widgets/theme.h"

#include <QApplication>
#include <QGuiApplication>
#include <QSettings>
#include <QStyleHints>
#include <QStandardPaths>
#include <QTimer>

#include "app/app_data.h"
#include "app_widgets/portable.h"
#include <QActionGroup>
#include <QCloseEvent>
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
#include <QTabBar>
#include <QTableWidget>

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <numbers>
#include <set>
#include <tuple>

namespace construe::app {

namespace {

class CurrentPageStack : public QStackedWidget {
public:
    CurrentPageStack() {
        connect(this, &QStackedWidget::currentChanged, this, [this] { updateGeometry(); });
    }
    QSize sizeHint() const override { return currentWidget() ? currentWidget()->sizeHint() : QStackedWidget::sizeHint(); }
    QSize minimumSizeHint() const override {
        return currentWidget() ? currentWidget()->minimumSizeHint() : QStackedWidget::minimumSizeHint();
    }
};

class RibbonTabBar : public QTabBar {
public:
    QSize tabSizeHint(int i) const override {
        QSize s = QTabBar::tabSizeHint(i);
        s.setHeight(std::max(s.height(), RIBBON_TAB_MIN_H));
        return s;
    }
};

class RibbonTabs : public QTabWidget {
public:
    RibbonTabs() { setTabBar(new RibbonTabBar); }
};

}

std::vector<app_service::HelpCommand> MainWindow::helpCommands() const {
    std::vector<app_service::HelpCommand> out;
    std::set<QString> seen;
    QString group;
    auto add = [&](const QString& object, const QString& label, const QString& tip, const QObject* iconSource) {
        if (object.isEmpty() || !seen.insert(object).second) return;
        out.push_back({object.toStdString(), (label.isEmpty() ? tip : label).toStdString(), tip.toStdString(), group.toStdString(),
                       iconSource});
    };
    std::vector<std::pair<QWidget*, QString>> pages{{ribbon_->cornerWidget(Qt::TopLeftCorner), QString::fromUtf8(txt("ui.main.aboveTheRibbonLeft"))},
                                                    {ribbon_->cornerWidget(Qt::TopRightCorner), QString::fromUtf8(txt("ui.main.aboveTheRibbonRight"))}};
    for (int i = 0; i < ribbon_->count(); ++i) pages.push_back({ribbon_->widget(i), ribbon_->tabText(i).remove('&')});
    for (const auto& [p, name] : pages) {
        if (!p) continue;
        group = name;
        for (QToolButton* b : p->findChildren<QToolButton*>()) {
            if (!b->objectName().startsWith("ribbon_")) continue;
            add(b->objectName(), b->text(), b->toolTip(), b);
            if (b->menu())
                for (QAction* a : b->menu()->actions())
                    if (!a->isSeparator()) add(a->objectName(), a->text().remove('&'), a->toolTip(), a);
        }
    }
    return out;
}

void MainWindow::buildUi() {
    auto* central = new QWidget;
    auto* v = new QVBoxLayout(central);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    ribbon_ = new RibbonTabs;
    ribbon_->setObjectName("ribbon");
    ribbon_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    ribbon_->setMinimumHeight(RIBBON_MIN_H);
    v->addWidget(ribbon_);
    auto* split = new QSplitter(Qt::Horizontal);
    split_ = split;
    left_ = new QSplitter(Qt::Vertical);
    tree_ = app_features::createFeatureTree(*model_);
    app_features::setFeatureTreeTestMode(*tree_, testMode_);
    tree_->setMenuHook([this](QMenu& m, const QString& kind, const std::string& id) { extendTreeMenu(m, kind, id); });
    tree_->treeWidget()->viewport()->installEventFilter(this);
    props_ = new CurrentPageStack;
    props_->setObjectName("propertiesStack");
    extrude_ = app_features::createExtrudePanel(*model_);
    props_->addWidget(extrude_->commandPanel());
    revolve_ = app_features::createRevolvePanel(*model_);
    props_->addWidget(revolve_->commandPanel());
    coil_ = app_features::createCoilPanel(*model_);
    props_->addWidget(coil_->commandPanel());
    fillet_ = app_features::createEdgePanel(*model_, true);
    props_->addWidget(fillet_->commandPanel());
    chamfer_ = app_features::createEdgePanel(*model_, false);
    props_->addWidget(chamfer_->commandPanel());
    refPlane_ = app_features::createRefGeomPanel(*model_, true);
    props_->addWidget(refPlane_->commandPanel());
    refAxis_ = app_features::createRefGeomPanel(*model_, false);
    props_->addWidget(refAxis_->commandPanel());
    csys_ = app_features::createCsysPanel(*model_);
    props_->addWidget(csys_->commandPanel());
    point_ = app_features::createPointPanel(*model_);
    props_->addWidget(point_->commandPanel());
    sketch3d_ = app_features::createSketch3dPanel(*model_);
    props_->addWidget(sketch3d_->commandPanel());
    paramCurve_ = app_features::createParamPanel(*model_, false);
    props_->addWidget(paramCurve_->commandPanel());
    paramSurface_ = app_features::createParamPanel(*model_, true);
    props_->addWidget(paramSurface_->commandPanel());
    pattern_ = app_features::createPatternPanel(*model_);
    props_->addWidget(pattern_->commandPanel());
    mirror_ = app_features::createPatternPanel(*model_, true);
    props_->addWidget(mirror_->commandPanel());
    shell_ = app_features::createShellPanel(*model_);
    props_->addWidget(shell_->commandPanel());
    draft_ = app_features::createDraftPanel(*model_);
    props_->addWidget(draft_->commandPanel());
    sweep_ = app_features::createSweepPanel(*model_);
    props_->addWidget(sweep_->commandPanel());
    loft_ = app_features::createLoftPanel(*model_);
    props_->addWidget(loft_->commandPanel());
    hole_ = app_features::createHolePanel(*model_);
    props_->addWidget(hole_->commandPanel());
    frame_ = app_features::createFramePanel(*model_);
    props_->addWidget(frame_->commandPanel());
    thread_ = app_features::createThreadPanel(*model_);
    props_->addWidget(thread_->commandPanel());
    gear_ = app_features::createGearPanel(*model_);
    props_->addWidget(gear_->commandPanel());
    pulley_ = app_features::createPulleyGroovePanel(*model_);
    props_->addWidget(pulley_->commandPanel());
    rib_ = app_features::createRibPanel(*model_);
    props_->addWidget(rib_->commandPanel());
    buildMoldPanels();
    thicken_ = app_features::createThickenPanel(*model_);
    props_->addWidget(thicken_->commandPanel());
    surfaceTrim_ = app_features::createSurfaceTrimPanel(*model_);
    props_->addWidget(surfaceTrim_->commandPanel());
    freeform_ = app_features::createFreeformPanel(*model_);
    props_->addWidget(freeform_->commandPanel());
    freeformEdit_ = app_features::createFreeformEditPanel(model_->session());
    props_->addWidget(freeformEdit_->commandPanel());
    freeformEdit_->onDoneRequested(this, [this] { freeformDone(); });
    freeformEdit_->onAddCellRequested(this, [this] { freeformAddCell(); });
    freeformEdit_->onRemoveCellRequested(this, [this] { freeformRemoveCell(); });
    freeformEdit_->onCreaseRequested(this, [this] { freeformCrease(); });
    freeformEdit_->onBindRequested(this, [this] { freeformBind(); });
    freeformEdit_->onReassignRequested(this, [this] { freeformReassign(); });
    freeformEdit_->onUnbindRequested(this, [this] { freeformUnbind(); });
    freeformEdit_->onSelectionChanged(this, [this] {
        if (mode_ == Mode::Freeform) setPrompt(waitHint());
    });
    tabSlot_ = app_features::createTabSlotPanel(*model_);
    props_->addWidget(tabSlot_->commandPanel());
    sheetMetal_ = app_features::createSheetMetalPanel(*model_);
    props_->addWidget(sheetMetal_->commandPanel());
    sheetWall_ = app_features::createSheetWallPanel(*model_);
    props_->addWidget(sheetWall_->commandPanel());
    sheetFlange_ = app_features::createSheetFlangePanel(*model_);
    props_->addWidget(sheetFlange_->commandPanel());
    sheetBend_ = app_features::createSheetBendPanel(*model_);
    props_->addWidget(sheetBend_->commandPanel());
    sheetCut_ = app_features::createSheetCutPanel(*model_);
    props_->addWidget(sheetCut_->commandPanel());
    sheetCorner_ = app_features::createSheetCornerPanel(*model_);
    props_->addWidget(sheetCorner_->commandPanel());
    sheetForm_ = app_features::createSheetFormPanel(*model_);
    props_->addWidget(sheetForm_->commandPanel());
    propertiesPanel_ = app_features::createPropertiesPanel(*model_);
    props_->addWidget(propertiesPanel_->widget());
    section_ = app_features::createSectionPanel(*model_);
    props_->addWidget(section_->commandPanel());
    annotation_ = app_features::createAnnotationPanel();
    annotation_->setFaceLabeler([this](const std::string& f) { return topoCaption(model_->session(), f, false); });
    props_->addWidget(annotation_->commandPanel());
    mate_ = app_assembly::createMatePanel(*model_);
    mate_->setRefLabeler([this](const std::string& r) { return mateRefLabel(r); });
    mate_->onChanged(this, [this] { mateChanged(); });
    mate_->onConstructionToggled(this, [this](bool) {
        updateSketchPicks();
        rebuildScene();
    });
    mate_->onNextRequested(this, [this] { acceptMate(true); });
    app_assembly::setMateRockSink(*mate_, [this](const std::map<std::string, regen::Motion3>& p) {
        matePreview_.clear();
        for (const auto& [path, m] : p)
            if (path.find('/') == std::string::npos) matePreview_[path] = m;
        rebuildScene();
    });
    props_->addWidget(mate_->commandPanel());
    weld_ = app_assembly::createWeldPanel(*model_);
    weld_->setRefLabeler([this](const std::string& r) { return mateRefLabel(r); });
    props_->addWidget(weld_->commandPanel());
    repair_ = app_features::createRepairPanel();
    repair_->onApplyRequested(this, [this] { repairApply(); });
    repair_->onSkipRequested(this, [this] { repairSkip(); });
    repair_->onDoneRequested(this, [this] { repairDone(); });
    repair_->onRevertRequested(this, [this] { repairRevert(); });
    repair_->slotTree()->onChanged(this, [this] { syncPanelSelection(); });
    props_->addWidget(repair_->commandPanel());
    instancePattern_ = app_assembly::createInstancePatternPanel(*model_);
    instancePattern_->setLabeler([this](const std::string& r) { return instancePatternLabel(r); });
    instancePattern_->setFeatureLister([this](const std::string& path) { return partPatternFeatures(path); });
    instancePattern_->setSketchLister([this] {
        std::vector<std::pair<std::string, QString>> out;
        const auto d = api::core(model_->session()).document().document;
        for (const auto& f : d->active().features())
            if (f->sketchData() && !f->suppressed()) out.push_back({f->id(), QString::fromStdString(f->name())});
        return out;
    });
    props_->addWidget(instancePattern_->commandPanel());
    section_->commandPanel()->setPicker([this](const PickTarget& t, const std::optional<QVector3D>&) { return pickedInSection(t); });
    annotation_->commandPanel()->setPicker([this](const PickTarget& t, const std::optional<QVector3D>& at) { return pickedInAnnotation(t, at); });
    mate_->commandPanel()->setPicker([this](const PickTarget& t, const std::optional<QVector3D>&) { return pickedInMate(t); });
    weld_->commandPanel()->setPicker([this](const PickTarget& t, const std::optional<QVector3D>& at) { return pickedInWeld(t, at); });
    instancePattern_->commandPanel()->setPicker([this](const PickTarget& t, const std::optional<QVector3D>&) { return pickedInInstancePattern(t); });
    auto panelChanged = [this] {
        syncPanelSelection();
        if (CommandPanel* p = commandPanel(); p && (!panel_ || p != panel_->commandPanel())) p->refreshAccept();
        updateAvailability();
    };
    section_->onChanged(this, panelChanged);
    annotation_->onChanged(this, panelChanged);
    mate_->onChanged(this, panelChanged);
    weld_->onChanged(this, panelChanged);
    instancePattern_->onChanged(this, panelChanged);
    section_->onAccepted(this, [this] { confirmAccept(); });
    section_->onCancelled(this, [this] { confirmReject(); });
    annotation_->onAccepted(this, [this] { confirmAccept(); });
    annotation_->onCancelled(this, [this] { confirmReject(); });
    mate_->onAccepted(this, [this] { confirmAccept(); });
    mate_->onCancelled(this, [this] { confirmReject(); });
    weld_->onAccepted(this, [this] { confirmAccept(); });
    weld_->onCancelled(this, [this] { confirmReject(); });
    instancePattern_->onAccepted(this, [this] { confirmAccept(); });
    instancePattern_->onCancelled(this, [this] { confirmReject(); });
    interferencePanel_ = new QWidget;
    interferencePanel_->setObjectName("interferencePanel");
    {
        auto* col = new QVBoxLayout(interferencePanel_);
        auto* head = app_widgets::createPanelHeader(txt("ui.common.interference"), "interferenceClose");
        head->onCloseRequested(this, [this] {
            if (mode_ == Mode::Interference) confirmAccept();
        });
        col->addWidget(head->widget());
        interferenceList_ = new QListWidget;
        interferenceList_->setObjectName("interferenceList");
        interferenceList_->setProperty("retranslateItems", true);
        col->addWidget(interferenceList_);
        interferenceTabSlot_ = new QPushButton(txt("ui.tabSlot.make"));
        interferenceTabSlot_->setObjectName("interferenceTabSlot");
        interferenceTabSlot_->setToolTip(txt("ui.tabSlot.makeTip"));
        interferenceTabSlot_->hide();
        col->addWidget(interferenceTabSlot_);
        connect(interferenceTabSlot_, &QPushButton::clicked, this, [this] { cmdMakeTabSlot(); });
    }
    props_->addWidget(interferencePanel_);
    connect(interferenceList_, &QListWidget::currentRowChanged, this, [this](int row) {
        highlight_.clear();
        if (row >= 0 && row < int(interferences_.size())) highlight_ = {interferences_[size_t(row)].a, interferences_[size_t(row)].b};
        updateTabSlotOffer(row);
        rebuildScene();
    });
    clearancePanel_ = new QWidget;
    clearancePanel_->setObjectName("clearancePanel");
    {
        auto* col = new QVBoxLayout(clearancePanel_);
        auto* head = app_widgets::createPanelHeader(txt("ui.clearance.title"), "clearanceClose");
        head->onCloseRequested(this, [this] {
            if (mode_ == Mode::Interference) confirmAccept();
        });
        col->addWidget(head->widget());
        auto* form = new QFormLayout;
        clearanceGap_ = new QLineEdit(QStringLiteral("1"));
        clearanceGap_->setObjectName("clearanceGap");
        form->addRow(txt("ui.clearance.gap"), clearanceGap_);
        col->addLayout(form);
        connect(clearanceGap_, &QLineEdit::editingFinished, this, [this] {
            if (mode_ == Mode::Interference && clearanceShown_) runClearances();
        });
        clearanceList_ = new QListWidget;
        clearanceList_->setObjectName("clearanceList");
        clearanceList_->setProperty("retranslateItems", true);
        col->addWidget(clearanceList_);
        clearanceNone_ = new QLabel;
        clearanceNone_->setObjectName("clearanceNone");
        clearanceNone_->setWordWrap(true);
        clearanceNone_->hide();
        col->addWidget(clearanceNone_);
    }
    props_->addWidget(clearancePanel_);
    connect(clearanceList_, &QListWidget::currentRowChanged, this, [this](int) {
        highlight_.clear();
        const int row = clearanceList_->currentRow();
        if (row >= 0 && row < int(clearances_.size())) highlight_ = {clearances_[size_t(row)].a, clearances_[size_t(row)].b};
        rebuildScene();
    });
    section_->onChanged(this, [this] { sectionChanged(); });
    propertiesPanel_->onAccepted(this, [this] { setMode(Mode::Part); });
    tree_->onPropertiesRequested(this, [this] { cmdProperties(); });
    tree_->onRecognizeRequested(this, [this] { cmdReconstruct(); });
    tree_->onCopyRequested(this, [this] {
        if (commandAvailable("actionCopyElements", availabilityState())) copyElementToClipboard({});
    });
    tree_->onPasteRequested(this, [this] {
        if (commandAvailable("actionPasteElements", availabilityState())) pasteElementFromClipboard();
    });
    propertiesPanel_->onMessage(this, [this](const QString& t, bool err) { showToast(t, err); });
    propertiesPanel_->onCommandFailed(this, [this](const Error& e, const QString& t) { feedback_->fail(e, FailDetails().saying(t)); });
    panel_ = extrude_;
    exportPanel_ = app_drawing::createExportPanel(model_->session());
    exportPanel_->setDone([this] { acceptExport(); }, [this] { setMode(Mode::Part); });
    props_->addWidget(exportPanel_->widget());
    importPanel_ = app_drawing::createImportPanel();
    importPanel_->setDone([this] { acceptImport(); }, [this] { setMode(Mode::Part); });
    props_->addWidget(importPanel_->widget());
    libraryPanel_ = app_library::createLibraryPanel(model_->session());
    libraryPanel_->onAccepted(this, [this] { acceptLibrary(); });
    libraryPanel_->onInsertRequested(this, [this] { insertLibraryPlain(); });
    libraryPanel_->onCancelled(this, [this] { setMode(Mode::Part); });
    libraryPanel_->onSelectionChanged(this, [this] { updateAvailability(); });
    libraryPanel_->onSeatRequested(this, [this] { acceptSeat(); });
    libraryPanel_->onReplaceRequested(this, [this] { acceptLibraryReplace(); });
    libraryPanel_->onSeatFacesChanged(this, [this] { syncPanelSelection(); });
    libraryPanel_->setRefLabeler([this](const std::string& r) { return mateRefLabel(r); });
    libraryPanel_->onRefreshRequested(this, [this] {
        api_library::of(model_->session()).refreshLibrary();
        libraryPanel_->reload();
    });
    solutionWizard_ = app_library::createSolutionWizard(model_->session());
    solutionWizard_->onAccepted(this, [this] { acceptSolution(); });
    solutionWizard_->onCancelled(this, [this] { setMode(Mode::Part); });
    solutionWizard_->onChanged(this, [this] {
        updateAvailability();
        syncPanelSelection();
        if (mode_ == Mode::Solution) setPrompt(solutionWizard_->hint());
    });
    solutionWizard_->onSameHolesRequested(this, [this] { solutionSameHoles(); });
    solutionWizard_->setRefLabeler([this](const std::string& r) { return mateRefLabel(r); });
    solutionDock_ = new QWidget;
    solutionDock_->setObjectName("solutionDock");
    {
        auto* dl = new QVBoxLayout(solutionDock_);
        dl->setContentsMargins(0, 0, 0, 0);
        dl->addWidget(solutionWizard_->commandPanel());
        dl->addWidget(libraryPanel_->commandPanel());
        libraryPanel_->commandPanel()->hide();
    }
    solutionDock_->setMinimumWidth(RIGHT_PANEL_W);
    solutionDock_->hide();
    solutionRecorder_ = app_library::createSolutionRecorder(model_->session());
    solutionRecorder_->onAccepted(this, [this] { acceptSolutionRecord(); });
    solutionRecorder_->onOpenSaved(this, [this](const QString& id) { openSavedSolution(id); });
    solutionRecorder_->onCancelled(this, [this] { setMode(Mode::Part); });
    solutionRecorder_->onChanged(this, [this] {
        updateAvailability();
        syncPanelSelection();
    });
    solutionRecorder_->setRefLabeler([this](const std::string& r) { return mateRefLabel(r); });
    props_->addWidget(solutionRecorder_->commandPanel());
    solutionWizard_->commandPanel()->setPicker([this](const PickTarget& t, const std::optional<QVector3D>& at) { return pickedInSolution(t, at); });
    solutionRecorder_->commandPanel()->setPicker([this](const PickTarget& t, const std::optional<QVector3D>& at) { return pickedInSolution(t, at); });
    libraryPanel_->commandPanel()->setPicker([this](const PickTarget& t, const std::optional<QVector3D>&) { return pickedInLibrary(t); });
    repair_->commandPanel()->setPicker([this](const PickTarget& t, const std::optional<QVector3D>&) { return pickedInRepair(t); });
    freeformEdit_->commandPanel()->setPicker([this](const PickTarget& t, const std::optional<QVector3D>& at) { return pickedInFreeform(t, at); });
    librarySavePanel_ = app_library::createLibrarySavePanel(model_->session());
    librarySavePanel_->onAccepted(this, [this] { acceptLibrarySave(); });
    librarySavePanel_->onCancelled(this, [this] { setMode(Mode::Part); });
    props_->addWidget(librarySavePanel_->widget());
    settingsPanel_ = app_service::createDocumentSettingsPanel();
    settingsPanel_->setDone([this] { acceptSettings(); }, [this] { setMode(Mode::Part); });
    props_->addWidget(settingsPanel_->widget());
    left_->addWidget(tree_->treeWidget());
    left_->addWidget(props_);
    props_->hide();
    view_ = createView();
    view_->setAnimationMs(testMode_ ? 0 : ANIM_VIEW_MS);
    view_->setSurfacePick([this] { return mode_ == Mode::FeatureEdit && panel_ && panel_->picksSurfaces(); });
    variables_ = app_features::createVariablesPanel(*model_);
    variables_->setTestMode(testMode_);
    app_features::setParamPanelTestMode(*paramCurve_, testMode_), app_features::setParamPanelTestMode(*paramSurface_, testMode_);
    variables_->widget()->setFixedWidth(RIGHT_PANEL_W);
    variables_->widget()->hide();
    split->addWidget(left_);
    tree_->onSheetSelected(this, [this](const QString& id) { selectSheet(id.toStdString()); });
    tree_->onViewSelected(this, [this](const QString& id) {
        const auto d = api::core(model_->session()).document().document;
        for (const auto& sh : d->active().sheets())
            if (sh.viewIndex(id.toStdString()) >= 0 && sh.id() != currentSheet_) selectSheet(sh.id());
        selectView(id.toStdString());
    });
    tree_->onNormalToRequested(this, [this] { cmdNormalTo(); });
    app_features::onSolidFromSurfaceOpRequested(*tree_, this, [this](const QString& sf, const QString& op) {
        if (mode_ != Mode::Part) return;
        auto r = api_features::of(model_->session()).addFeature({{"type", "solidFromSurface"}, {"surface", sf.toStdString()}, {"operation", op.toStdString()}});
        if (!r) feedback_->fail(r.error());
        tree_->rebuild();
    });
    tree_->onSketchFromCurveRequested(this, [this](const QString& cv) {
        if (mode_ != Mode::Part) return;
        auto r = api_sketch::of(model_->session()).sketchFromCurve(cv.toStdString());
        if (!r) return feedback_->fail(r.error());
        editSketch(*r);
    });
    tree_->onFrameWeldsRequested(this, [this](const QString& f) { cmdFrameWelds(f.toStdString()); });
    tree_->onExportInCsysRequested(this, [this](const QString& cs, bool step) {
        if (step) return cmdExportStep(cs.toStdString());
        cmdExportStl();
        if (mode_ == Mode::ExportStl) exportPanel_->setCsys(cs.toStdString());
    });
    tree_->onViewKeyPressed(this, [this](QKeyEvent* e) {
        QWidget* target = center_ ? center_->currentWidget() : nullptr;
        if (!target) return;
        QKeyEvent copy(e->type(), e->key(), e->modifiers(), e->nativeScanCode(), e->nativeVirtualKey(), e->nativeModifiers(), e->text());
        QApplication::sendEvent(target, &copy);
    });
    tree_->onExtrudeSketch(this, [this](const QString&) { cmdExtrude(); });
    tree_->onRevolveSketch(this, [this](const QString&) { cmdRevolve(); });
    tree_->onOriginHiddenChanged(this, [this](bool h) { view_->setOriginHidden(h); });
    tree_->onViewMenuRequested(this,
            [this](const QString& id, const QPoint& global) { showViewMenu(id.toStdString(), global); });
    center_ = new QStackedWidget;
    center_->addWidget(view_);
    center_->addWidget(buildDrawingPage());
    center_->addWidget(buildSpecPage());
    setupDeleteSources();
    split->addWidget(center_);
    split->addWidget(variables_->widget());
    split->addWidget(solutionDock_);
    split->setStretchFactor(1, 1);
    split->setSizes({LEFT_PANEL_W, 1000, RIGHT_PANEL_W, RIGHT_PANEL_W});
    left_->setMinimumWidth(LEFT_PANEL_MIN_W);
    installLeftPanelLimit(split, this);
    v->addWidget(split, 1);
    setupPanelFloats();
    setCentralWidget(central);
    for (const char* k : {"view/mouseProfile", "view/invertWheel", "fonts/textFont", "fonts/directories", "drawing/fontGost", "drawing/fontIso",
                          "compute/threads"})
        applySetting(k);
    applyDecimalSeparator(false);
    applySheetFileOptions();
    applyThemeSetting(false);
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
        if (appSettings_->value("ui/theme").toString() == "system") applyThemeSetting();
    });
    applyLibraryDirectories();
    libraryPanel_->setStandards(app_library::standardFilterOf(appSettings_->libraryStandards()));
    appSettings_->onChanged(this, [this](const QString& key) { applySetting(key); });
    appSettingsWindow_ = app_service::createSettingsWindow(*appSettings_, testMode_, this);
    appSettingsWindow_->widget()->hide();
    appSettingsWindow_->setAvailabilitySource(libraryAvailabilitySource());
    agentSettings_ = app_agent::createAgentSettings(testMode_);
    appSettingsWindow_->setAgentsPage(agentSettings_->widget(), [this] { agentSettings_->refresh(); });
    liveWindows().push_back(this);
    app_service::setSettingLinkOpener([this](const std::string& key) { showAppSetting(QString::fromStdString(key)); }, this);
    reportWindow_ = app_service::createReportWindow(
        *appSettings_,
        {this,
         [this] {
             const auto p = api::core(model_->session()).path();
             const QString path = p ? QFileInfo(QString::fromStdString(*p)).absoluteFilePath() : QString();
             const QString name = p ? QFileInfo(path).fileName() : QString("document.construe");
             return app_service::ReportDocument{name.toStdString(), api::core(model_->session()).documentText(), path.toStdString()};
         },
         [](const std::string& dataDir, long long pid) -> std::optional<app_service::RecoveryCopy> {
             const QString copy = newestRecoveryCopy(QString::fromStdString(dataDir), qint64(pid));
             if (copy.isEmpty()) return std::nullopt;
             const auto original = recoveryOriginal(copy);
             return app_service::RecoveryCopy{copy.toStdString(), original ? original->toStdString() : std::string()};
         }},
        testMode_, this);
    reportWindow_->widget()->hide();
    aboutWindow_ = app_service::createAboutWindow(this);
    helpWindow_ = app_service::createHelpWindow(this, [this] { return helpCommands(); });
    aboutWindow_->widget()->hide();
    updateWindow_ = app_service::createUpdateWindow(this);
    updateWindow_->widget()->hide();
    for (QWidget* sw : {helpWindow_->widget(), aboutWindow_->widget(), appSettingsWindow_->widget(), reportWindow_->widget(),
                        updateWindow_->widget()})
        registerSeparateWindow(sw);
    appSettingsWindow_->setResetLayout([this] { cmdResetLayout(); });
    updateWindow_->setInstallReady([this](const std::string& p) { installUpdate(QString::fromStdString(p)); });
    updateWindow_->setRestartRequested(
        [this](const std::string& p) { finishUpdate(app_service::UpdateAction::RestartAppImage, QString::fromStdString(p)); });
    reportWindow_->setSent([this](const std::string& id) { showToast(text("ui.report.sent", {{"id", QString::fromStdString(id)}})); });
    reportWindow_->setSavedZip(
        [this](const std::string& p) { showToast(text("ui.report.savedZip", {{"path", QString::fromStdString(p)}})); });
    app_service::setFailureNotice(*reportWindow_, [this](const std::string& t) { showToast(QString::fromStdString(t)); });
    if (!testMode_) dataDir_ = storageLayout().dataDir;
    if (!dataDir_.isEmpty()) applySetting("fonts/directories");
    new FileOpenEvents([this](const QString& p) { openFromSystem(p); }, this);
    setAcceptDrops(true);
    if (!testMode_) setRegenCacheDirForTest(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/regen");
    buildMenus();
    buildRibbon();
    search_ = new CommandSearch(this);
    connect(search_, &CommandSearch::chosen, this, [this](const QString& object) { runCommandObject(object); });
    {
        auto* a = new QAction(this);
        a->setObjectName("actionCommandSearch");
        if (const CommandSpec* c = commandSpec("actionCommandSearch")) {
            a->setText(commandTitle(*c));
            a->setShortcuts(windowKeys(commandShortcuts(*c)));
            a->setProperty("keyAction", true);
        }
        a->setShortcutContext(Qt::WindowShortcut);
        connect(a, &QAction::triggered, this, [this] { openCommandSearch(false); });
        addAction(a);
    }
    {
        auto* a = new QAction(this);
        a->setObjectName("actionContextHelp");
        if (const CommandSpec* c = commandSpec("actionContextHelp")) {
            a->setText(commandTitle(*c));
            a->setShortcuts(commandShortcuts(*c));
            a->setProperty("keyAction", true);
        }
        a->setShortcutContext(Qt::WindowShortcut);
        connect(a, &QAction::triggered, this, [this] { contextHelp(); });
        addAction(a);
        auto* sa = new QAction(appSettingsWindow_->widget());
        sa->setObjectName("actionContextHelpSettings");
        sa->setShortcuts(a->shortcuts());
        sa->setShortcutContext(Qt::WindowShortcut);
        connect(sa, &QAction::triggered, this, [this] {
            if (const CommandSpec* c = commandSpec("actionAppSettings")) helpWindow_->openGuideSection(c->help);
        });
        appSettingsWindow_->widget()->addAction(sa);
    }
    {
        auto* a = new QAction(this);
        a->setObjectName("actionRefineSelection");
        if (const CommandSpec* c = commandSpec("actionRefineSelection")) {
            a->setText(commandTitle(*c));
            a->setShortcuts(commandShortcuts(*c));
            a->setProperty("keyAction", true);
        }
        a->setShortcutContext(Qt::WindowShortcut);
        connect(a, &QAction::triggered, this, [this] { refineSelection(); });
        addAction(a);
    }
    hookRecentCommands();
    applyKeyMap();
    installKeyRouter();
    if (ActionTracker* t = ActionTracker::install()) t->trackTree(this);
    autosave_ = new QTimer(this);
    autosave_->setInterval(appSettings_->autosaveIntervalMs());
    connect(autosave_, &QTimer::timeout, this, [this] { autosaveNow(); });
    autosave_->start();
    if (!testMode_) QTimer::singleShot(0, this, [this] {
        pruneOldVersions();
        checkRecovery();
        checkCrashReport();
    });
    if (!testMode_ || app_service::updateUrlOverridden())
        QTimer::singleShot(app_service::updateStartDelayMs(), this, [this] { autoCheckUpdates(); });

    exitIsolation_ = new QToolButton(view_);
    exitIsolation_->setObjectName("exitIsolation");
    exitIsolation_->setText(txt("ui.view.exitIsolation"));
    exitIsolation_->setVisible(false);
    connect(exitIsolation_, &QToolButton::clicked, this, [this] { exitIsolation(); });
    confirmOk_ = new QToolButton(view_);
    confirmOk_->setObjectName("confirmOk");
    confirmOk_->setText(QString::fromUtf8("✓"));
    confirmOk_->setFixedSize(CONFIRM_CORNER_BTN_PX, CONFIRM_CORNER_BTN_PX);
    confirmOk_->setStyleSheet(QString("color: white; background: %1; font-weight: bold;").arg(COLOR_OK.color.name()));
    confirmOk_->installEventFilter(this);
    confirmCancel_ = new QToolButton(view_);
    confirmCancel_->setObjectName("confirmCancel");
    confirmCancel_->setText(QString::fromUtf8("✗"));
    confirmCancel_->setFixedSize(CONFIRM_CORNER_BTN_PX, CONFIRM_CORNER_BTN_PX);
    confirmCancel_->setStyleSheet(QString("color: white; background: %1; font-weight: bold;").arg(COLOR_CANCEL.color.name()));
    auto* normal = new QToolButton(view_);
    normal->setObjectName("ribbon_normalTo");
    normal->setIcon(commandIcon("normalTo"));
    normal->setIconSize(QSize(RIBBON_ICON_PX, RIBBON_ICON_PX));
    if (const CommandSpec* c = commandSpec("ribbon_normalTo")) {
        normal->setText(commandTitle(*c));
        normal->setToolTip(commandTooltip(*c));
    }
    normal->setFixedSize(CONFIRM_CORNER_BTN_PX, CONFIRM_CORNER_BTN_PX);
    connect(normal, &QToolButton::clicked, this, [this] { cmdNormalTo(); });
    buttons_["normalTo"] = normal;
    connect(confirmOk_, &QToolButton::clicked, this, [this] { confirmAccept(); });
    connect(confirmCancel_, &QToolButton::clicked, this, [this] { confirmReject(); });
    conflictPanel_ = new ConflictPanel(model_->session(), view_);
    connect(conflictPanel_, &ConflictPanel::undoRequested, this, [this] { cmdUndo(); });
    connect(conflictPanel_, &ConflictPanel::commandFailed, this, [this](const Error& e, const QString& t) { feedback_->fail(e, FailDetails().saying(t)); });
    connect(conflictPanel_, &ConflictPanel::constraintHovered, this, [this](const std::string& id) {
        if (mode_ == Mode::Sketch) sketch_->setPanelHover(id);
    });
    toasts_ = new ToastHost(center_);
    toasts_->setAnimationMs(testMode_ ? 0 : ANIM_TOAST_MS);
    watchShownDialogs();
    setShownMessageCloser(this, [this](int id) {
        if (id == repairShownId_ && mode_ == Mode::Repair) {
            repairDone();
            return true;
        }
        return toasts_ && toasts_->dismissShown(id);
    });
    connect(center_, &QStackedWidget::currentChanged, toasts_, [this] { toasts_->raise(); });
    busy_ = app_widgets::createBusyIndicator(central, [this] {
        return model_->regenPending() || model_->previewPending() || exportPending_ || model_->savePending() || scenePending() ||
               (agentDoc_ && app_agent::runningOn(agentDoc_->id()));
    });
    ctx_ = new ContextBar(this);
    connect(ctx_, &ContextBar::triggered, this, &MainWindow::runContextCommand);
    connect(ctx_, &ContextBar::hovered, this, [this](const QString& c) {
        if (!sketch_) return;
        if (c.startsWith("constraint_") && mode() == Mode::Sketch) sketch_->previewConstraint(c.mid(int(sizeof("constraint_")) - 1).toStdString());
        else sketch_->clearConstraintPreview();
    });
    ctxTimer_.setSingleShot(true);
    ctxTimer_.setInterval(CONTEXT_BAR_DELAY_MS);
    connect(&ctxTimer_, &QTimer::timeout, this, [this] {
        std::vector<QString> cmds;
        for (const QString& c : contextCommands(contextSelection())) {
            const bool ok = c == "sketch"    ? commandEnabled("ribbon_sketch") || commandEnabled("ribbon_asmSketch")
                            : c == "extrude" ? commandEnabled("ribbon_extrude")
                            : c == "revolve" ? commandEnabled("ribbon_revolve")
                            : c == "normalTo" ? commandEnabled("ribbon_normalTo")
                            : c == "pmiFit"   ? commandEnabled("tool_pmiRoughness")
                            : c == "fillet"   ? commandEnabled("ribbon_fillet")
                            : c == "chamfer"  ? commandEnabled("ribbon_chamfer")
                                              : true;
            if (ok) cmds.push_back(c);
        }
        ctx_->showAt(cmds, ctxPos_);
    });

    statusHint_ = new QLabel;
    statusHint_->setObjectName("statusHint");
    statusDof_ = new QLabel;
    statusDof_->setObjectName("statusDof");
    statusCoords_ = new QLabel;
    statusCoords_->setObjectName("statusCoords");
    statusSelected_ = new QLabel;
    statusSelected_->setObjectName("statusSelected");
    statusUnits_ = new QLabel(txt("ui.main.mm"));
    statusUnits_->setObjectName("statusUnits");
    statusRegen_ = new QLabel;
    statusBar()->addWidget(statusHint_, 1);
    sketchToolPanel_ = new QWidget;
    sketchToolPanel_->setObjectName("sketchToolPanel");
    {
        auto* tl = new QVBoxLayout(sketchToolPanel_);
        sketchToolTitle_ = new QLabel;
        sketchToolTitle_->setObjectName("sketchToolTitle");
        QFont bold = sketchToolTitle_->font();
        bold.setBold(true);
        sketchToolTitle_->setFont(bold);
        tl->addWidget(sketchToolTitle_);
        auto* form = sketchToolForm_ = new QFormLayout;
        polygonSides_ = new QSpinBox;
        polygonSides_->setObjectName("polygonSides");
        polygonSides_->setRange(3, 40);
        polygonSides_->setValue(6);
        connect(polygonSides_, &QSpinBox::valueChanged, this, [this](int n) { sketch_->setPolygonSides(n); });
        form->addRow(txt("ui.primitive.sides"), polygonSides_);
        starRays_ = new QSpinBox;
        starRays_->setObjectName("starRays");
        starRays_->setRange(3, 40);
        starRays_->setValue(5);
        connect(starRays_, &QSpinBox::valueChanged, this, [this](int n) { sketch_->setStarRays(n); });
        form->addRow(txt("ui.primitive.rays"), starRays_);
        tl->addLayout(form);
        tl->addStretch(1);
    }
    props_->addWidget(sketchToolPanel_);
    statusBar()->addPermanentWidget(statusCoords_);
    statusBar()->addPermanentWidget(statusDof_);
    statusBar()->addPermanentWidget(statusSelected_);
    statusBar()->addPermanentWidget(statusUnits_);
    statusBar()->addPermanentWidget(statusRegen_);
    statusAgents_ = new QToolButton;
    statusAgents_->setObjectName("statusAgents");
    statusAgents_->setAutoRaise(true);
    statusAgents_->hide();
    connect(statusAgents_, &QToolButton::clicked, this, &MainWindow::showAgentsList);
    statusBar()->addPermanentWidget(statusAgents_);
    exportCancel_ = new QToolButton;
    exportCancel_->setObjectName("exportJobCancel");
    exportCancel_->setText(txt("ui.export.cancel"));
    exportCancel_->setToolTip(txt("ui.export.cancelTip"));
    exportCancel_->setAutoRaise(true);
    exportCancel_->hide();
    connect(exportCancel_, &QToolButton::clicked, this, [this] {
        if (!exportId_.isEmpty()) (void)api_exchange_mesh::of(model_->session()).cancelExport(exportId_.toStdString());
    });
    statusBar()->addPermanentWidget(exportCancel_);
    statusBar()->setFixedHeight(STATUSBAR_H);

    sketch_ = app_sketch::createSketchEditor(model_->session(), *view_);
    sketch_->setCommandCheck([this](const QString& name) { return commandEnabled(name); });
    partTool_ = std::make_unique<PartTool>(*this);
    view_->setTool(partTool_.get());
    FreeformToolHost freeformHost;
    freeformHost.view = [this] { return view_; };
    freeformHost.nodeClicked = [this](const std::string& n, bool add) { freeformNodeClicked(n, add); };
    freeformHost.dragged = [this](const std::string& n, const QVector3D& p) { freeformDragged(n, p); };
    freeformHost.released = [this](const std::string& n, const QVector3D& p) { freeformReleased(n, p); };
    freeformHost.cancelled = [this] { freeformCancelled(); };
    freeformTool_ = app_features::createFreeformTool(*partTool_, std::move(freeformHost));
    Sketch3dTool::Host sketch3dHost;
    sketch3dHost.view = [this] { return view_; };
    sketch3dHost.sketch = [this] { return app_features::sketch3dPanelView(*sketch3d_); };
    sketch3dHost.vertexAt = [this](const PickTarget& t) -> std::optional<QVector3D> {
        const auto info = api_geometry::of(model_->session()).topologyInfo(t.name, sketch3d_->selectionState());
        if (!info || !info->position) return std::nullopt;
        return QVector3D(float(info->position->x()), float(info->position->y()), float(info->position->z()));
    };
    sketch3dHost.placed = [this](const Sketch3dPlace& p) {
        sketch3d_->place(p);
        setPrompt(sketch3d_->commandPanel()->prompt());
    };
    sketch3dHost.finished = [this] {
        sketch3d_->finishChain();
        setPrompt(sketch3d_->commandPanel()->prompt());
    };
    sketch3dTool_ = app_sketch::createSketch3dTool(*partTool_, std::move(sketch3dHost));
    sketch_->onStatusChanged(this, [this] { updateStatus(); });
    sketch_->onStatusChanged(this, [this] {
        const bool want = mode_ == Mode::Sketch && sketch_->tool() == SketchEditor::Tool::Project;
        if (want != projectPicks_) {
            projectPicks_ = want;
            updateSketchPicks();
        }
    });
    sketch_->onEscapeBottom(this, [this] { sketchEscapeBottom(); });
    sketch_->onHint(this, [this](const QString& t) { setPrompt(t); });
    sketch_->onToolHintEnded(this, [this](const QString& t) {
        if (statusHint_->text() == t) setPrompt({});
    });
    sketch_->onCommandFailed(this, [this](const Error& e, const QString& t) { feedback_->fail(e, FailDetails().saying(t)); });
    sketch_->onNotice(this, [this](const QString& t, bool undoable) {
        if (undoable) feedback_->done(t);
        else showToast(t);
    });
    sketch_->onMadeDriven(this, [this](const QString& t, const QString& cid) {
        showToast(t, false, {{text("action.makeDriving"), [this, cid] {
                                  auto r = api_sketch::of(model_->session()).sketchUpdate(Json::array({{{"id", cid.toStdString()}, {"driving", true}}}));
                                  if (!r) feedback_->fail(r.error());
                              }}});
    });
    sketch_->onYieldedAuto(this, [this](const QString& t, const QString& cid, const std::vector<Json>&) {
        showToast(t, false, {{text("action.makeDriven"), [this, cid] {
                                  auto& s = model_->session();
                                  api::core(s).beginGroup("undo.group.dimension");
                                  auto r = api_sketch::of(s).sketchUpdate(Json::array({{{"id", cid.toStdString()}, {"driving", false}}}));
                                  api::core(s).endGroup();
                                  if (!r) feedback_->fail(r.error());
                              }}});
    });
    connect(view_, &View::selectionChanged, this, &MainWindow::updateAvailability);
    connect(view_, &View::hoverChanged, this, &MainWindow::syncHoverFeature);
    connect(view_, &View::hoverChanged, this, &MainWindow::updateSelectionGhost);
    connect(view_, &View::cameraChanged, this, [this] { updateCursorCoords(lastViewCursor_); });
    connect(view_, &View::cameraChanged, this, [this] { resetPickCycle(); });
    connect(view_, &View::bodiesSet, this, [this] { resetPickCycle(); });
    connect(view_, &View::selectionChanged, this, [this] { traceAction(selectionTraceText(view_->selection())); });
    connect(view_, &View::selectionChanged, this, &MainWindow::syncFaceFeature);
    connect(tree_->treeWidget(), &QTreeWidget::itemSelectionChanged, this, &MainWindow::updateAvailability);
    tree_->setAvailability([this](const QString& command, ElementKind subject) {
        AvailabilityState st = availabilityState();
        st.subjectKind = subject;
        return commandAvailable(command.toStdString(), st);
    });
    tree_->onEditSketch(this, [this](const QString& id) { editSketch(id.toStdString()); });
    tree_->onEditFeature(this, [this](const QString& id) { editFeature(id.toStdString()); });
    tree_->onRepairRequested(this, [this](const QString& id) { startRepair(id.toStdString()); });
    tree_->onFreeformReassignRequested(this, [this](const QString& row) { freeformBindingRow(row.toStdString(), true); });
    tree_->onEditSection(this, [this](const QString& id) { editSection(id.toStdString()); });
    tree_->onEditAnnotation(this, [this](const QString& id) { editAnnotation(id.toStdString()); });
    tree_->onOpenInstance(this, [this](const QString& id) { openInstanceFromAssembly(id.toStdString()); });
    tree_->onEditInContext(this, [this](const QString& id) { editInstanceInContext(id.toStdString()); });
    tree_->onInstanceProperties(this, [this](const QString& id) {
        if (mode_ != Mode::Part || !assemblyActive()) return;
        propertiesPanel_->setInstance(id.toStdString());
        setMode(Mode::Properties);
    });
    propertiesPanel_->onShowStudy(this, [this](const QString& id) {
        setMode(Mode::Part);
        openStudy(id.toStdString(), true);
    });
    propertiesPanel_->onOpenInstance(this, [this](const QString& id) {
        setMode(Mode::Part);
        openInstanceFromAssembly(id.toStdString());
    });
    tree_->onEditMate(this, [this](const QString& id) { editMate(id.toStdString()); });
    tree_->onEditWeld(this, [this](const QString& id) { editWeld(id.toStdString()); });
    tree_->onEditInstancePattern(this, [this](const QString& id) { editInstancePattern(id.toStdString()); });
    tree_->onDrawingPanelRequested(this, [this] { showDrawingPanel(true, true); });
    connect(&DocumentHub::instance(), &DocumentHub::saved, this, [this] { checkLinks(); });
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState st) {
        if (st == Qt::ApplicationActive) checkLinks();
    });
    tree_->onAddAssemblyRequested(this, [this] {
        if (auto r = api_elements::of(model_->session()).addElement("assembly"); !r) feedback_->fail(r.error());
    });
    tree_->onSketchOnPlane(this, [this](const QString& id) { createSketchOn(id.toStdString()); });
    tree_->onMessage(this, [this](const QString& t, bool err) { showToast(t, err); });
    tree_->onCommandFailed(this, [this](const Error& e, const QString& t) { feedback_->fail(e, FailDetails().saying(t)); });
    tree_->onPlaneHovered(this, [this](const QString& id) {
        std::set<std::string> shown = tree_->pinnedPlanes();
        if (!id.isEmpty()) shown.insert(id.toStdString());
        view_->setShownPlanes(shown);
    });
    tree_->onFeatureHovered(this, [this](const QString& id, const QString& kind) { treeFeatureHovered(id.toStdString(), kind); });
    connect(tree_->treeWidget(), &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* it, int) {
        const QString hk = it ? it->data(0, FeatureTreeRole::KindRole).toString() : QString();
        const bool plain = hk == "feature" || hk == "axis" || hk == "origin" || hk == "plane";
        if (it && treeRowHighlightOf(hk) != TreeRowHighlight::None)
            pinTreeHighlight(it->data(0, FeatureTreeRole::IdRole).toString().toStdString(), plain ? QString() : hk);
        else clearTreeHighlight();
    });
    tree_->onPinnedPlanesChanged(this, [this] { view_->setShownPlanes(tree_->pinnedPlanes()); });
    tree_->onBaseVisibilityChanged(this, [this] { rebuildScene(); });
    tree_->onRefVisibilityChanged(this, [this] { rebuildScene(); });
    tree_->onVisibilityChanged(this, [this] {
        updateSketchPicks();
        updateRegions();
        refreshAnnotations();
    });
    tree_->onConvertPartRequested(this, [this](const QString& id, bool toSheet) { cmdConvertPart(id.toStdString(), toSheet); });
    shellSheets_ = app_features::createShellSheetsDialog(model_->session(), this);
    tree_->onShellSheetsRequested(this,
            [this](const QString& src, const QString& a) { app_features::openShellSheetsDialog(*shellSheets_, src.toStdString(), a.toStdString()); });
    shellSheets_->onCommandFailed(this, [this](const Error& e, const QString& t) { feedback_->fail(e, FailDetails().saying(t)); });
    shellSheets_->onDone(this, [this](const QString&) { feedback_->done(text("ui.shellSheets.done")); });
    plates_ = app_features::createPlatesDialog(model_->session(), this);
    tree_->onPlatesRequested(this, [this](const QString& src, const QString& a) { app_features::openPlatesDialog(*plates_, src.toStdString(), a.toStdString()); });
    plates_->onCommandFailed(this, [this](const Error& e, const QString& t) { feedback_->fail(e, FailDetails().saying(t)); });
    plates_->onDone(this, [this](const QString&) { feedback_->done(text("ui.plates.done")); });
    develop_ = app_features::createDevelopDialog(model_->session(), this);
    tree_->onDevelopRequested(this, [this](const QString& src, const QString& a) {
        app_features::openDevelopDialog(*develop_, src.toStdString(), a.toStdString());
        syncDevelopPicks();
    });
    tree_->onDevelopInstancesRequested(this, [this](const QStringList& ids) {
        std::vector<std::string> v;
        for (const auto& x : ids) v.push_back(x.toStdString());
        develop_->openForInstances(v);
    });
    connect(view_, &View::selectionChanged, this, &MainWindow::syncDevelopPicks);
    develop_->onCommandFailed(this, [this](const Error& e, const QString& t) { feedback_->fail(e, FailDetails().saying(t)); });
    develop_->onDone(this, [this](const QString&) { feedback_->done(text("ui.develop.done")); });
    tree_->onUpdateGeneratedRequested(this, [this](const QString& a) {
        auto keysOf = [this, &a] {
            std::set<std::string> out;
            const auto d = api::core(model_->session()).document().document;
            const int i = d->elementIndex(a.toStdString());
            if (i >= 0 && d->elements()[size_t(i)].generated() && d->elements()[size_t(i)].generated()->contains("keys"))
                for (auto it = (*d->elements()[size_t(i)].generated())["keys"].begin(); it != (*d->elements()[size_t(i)].generated())["keys"].end(); ++it)
                    out.insert(it.key());
            return out;
        };
        const auto before = keysOf();
        if (auto r = api_sheet::of(model_->session()).updateGenerated(a.toStdString()); !r) {
            feedback_->fail(r.error(), FailDetails());
            return;
        }
        const auto after = keysOf();
        int removed = 0;
        for (const auto& k : before) removed += after.count(k) == 0;
        feedback_->done(removed ? text("ui.generated.updatedRemoved", {{"n", QString::number(removed)}}) : text("ui.shellSheets.done"));
    });
    tree_->onFeaturesDeleted(this, [this](const QString& t) { pendingDelete_ = {t, featureErrors_}; });
    tree_->onUndoableDone(this, [this](const QString& t) { feedback_->done(t); });
    connect(tree_->treeWidget(), &QTreeWidget::itemSelectionChanged, view_, [this] { view_->update(); });
    connect(tree_->treeWidget(), &QTreeWidget::itemSelectionChanged, this, [this] { treeSheetObjectPicked(); });
    connect(tree_->treeWidget(), &QTreeWidget::itemSelectionChanged, this, [this] {
        const FeatureTreeSelectionCause cause = tree_->selectionCause();
        if (mode_ == Mode::Section) {
            if (cause == FeatureTreeSelectionCause::Restore) return;
            for (auto* it : tree_->treeWidget()->selectedItems()) {
                const auto t = treeTarget(it->data(0, FeatureTreeRole::KindRole).toString(), it->data(0, FeatureTreeRole::IdRole).toString().toStdString(), false);
                if (t && t->kind == PickTarget::Kind::Plane) pickedInPanel(*t, std::nullopt);
            }
            return;
        }
        if (mode_ != Mode::Part) return;
        std::set<PickTarget> sel;
        if (cause != FeatureTreeSelectionCause::Replace)
            for (const auto& t : view_->selection())
                if (!treeMirrored(t)) sel.insert(t);
        for (auto* it : tree_->treeWidget()->selectedItems()) {
            const QString kind = it->data(0, FeatureTreeRole::KindRole).toString();
            const std::string id = it->data(0, FeatureTreeRole::IdRole).toString().toStdString();
            if (kind == "origin") sel.insert({PickTarget::Kind::Origin, {}, id});
            else if (const auto t = treeTarget(kind, id, false)) sel.insert(*t);
            else if (kind == "weld") sel.insert({PickTarget::Kind::Weld, {}, id});
            else if (kind == "subinstance")
                if (const auto a = api_assembly::of(model_->session()).assembly())
                    if (const auto* e = a->find(id); e && !e->frame.empty() && e->state)
                        for (const auto& fc : e->state->names.faces)
                            if (fc.body >= 0 && size_t(fc.body) < e->state->bodies.size())
                                sel.insert({PickTarget::Kind::Face, e->path + "/" + e->state->bodies[size_t(fc.body)].id, fc.full});
        }
        view_->setSelection(sel);
    });
    variables_->onMessage(this, [this](const QString& t, bool err) { showToast(t, err); });
    variables_->onCommandFailed(this, [this](const Error& e, const QString& t) { feedback_->fail(e, FailDetails().saying(t)); });
    variables_->onUndoableDone(this, [this](const QString& t) { feedback_->done(t); });
    for (FeaturePanel* p : featurePanels()) {
        p->onAccepted(this, [this] { acceptFeature(); });
        p->onCancelled(this, [this] { cancelFeature(); });
        p->onPreviewRequested(this, [this] { requestPreview(); });
    }
    loft_->onPreviewRequested(this, [this] { updateSketchPicks(); });
    refPlane_->onPreviewRequested(this, [this] { updateSketchPicks(); });
    sweep_->onPathKindChosen(this, [this](bool b) { switchSweepPath(b); });
    coil_->onPathKindChosen(this, [this](bool b) { switchSweepPath(b); });
    connect(tree_->treeWidget(), &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* it) {
        usedTreePlane_.clear();
        if (mode_ == Mode::FeatureEdit && it &&
            pickedInTreeFeatureEdit(it->data(0, FeatureTreeRole::KindRole).toString(), it->data(0, FeatureTreeRole::IdRole).toString().toStdString()))
            return;
        if (mode_ == Mode::Repair && it) {
            const auto t = repairTreeTarget(it->data(0, FeatureTreeRole::KindRole).toString(), it->data(0, FeatureTreeRole::IdRole).toString().toStdString());
            if (t) pickedInPanel(*t, std::nullopt);
            else setPrompt(repair_->commandPanel()->needed());
            return;
        }
        if (mode_ == Mode::Freeform && it) {
            const QString kind = it->data(0, FeatureTreeRole::KindRole).toString();
            const std::string id = it->data(0, FeatureTreeRole::IdRole).toString().toStdString();
            if (kind == "freeformBinding") freeformBindingRow(id, false);
            else if (const auto t = treeTarget(kind, id, false)) pickedInPanel(*t, std::nullopt);
            return;
        }
        if (mode_ == Mode::Mate && it) {
            const QString kind = it->data(0, FeatureTreeRole::KindRole).toString();
            const std::string id = it->data(0, FeatureTreeRole::IdRole).toString().toStdString();
            if (kind == "partPlane" || kind == "partAxis" || kind == "partOrigin") {
                const auto [path, name] = splitPartConstructionId(id);
                const PickTarget::Kind k = kind == "partPlane" ? PickTarget::Kind::Plane : kind == "partAxis" ? PickTarget::Kind::Axis : PickTarget::Kind::Origin;
                if (!path.empty()) pickedInPanel({k, path, name}, std::nullopt);
            }
            if (const auto t = treeTarget(kind, id, true)) pickedInPanel(*t, std::nullopt);
            return;
        }
        if (mode_ == Mode::InstancePattern && it) {
            const QString kind = it->data(0, FeatureTreeRole::KindRole).toString();
            const std::string id = it->data(0, FeatureTreeRole::IdRole).toString().toStdString();
            if (kind == "instance") instancePattern_->setSource(id);
            else if (kind == "instancePattern" && instancePattern_->activeField() == InstancePatternField::Source &&
                     id != instancePattern_->editing().value_or(std::string()))
                instancePattern_->setSource(id);
            else if (kind != "origin")
                if (const auto t = treeTarget(kind, id, true)) pickedInPanel(*t, std::nullopt);
            return;
        }
        if (mode_ == Mode::PickPlane && it && sketchSelection().hasSet()) {
            const QString kind = it->data(0, FeatureTreeRole::KindRole).toString();
            const std::string id = it->data(0, FeatureTreeRole::IdRole).toString().toStdString();
            if (const auto t = treeTarget(kind, id, true)) pickedInPickPlane(*t, true);
            return;
        }
        if (mode_ != Mode::FeatureEdit || !it) return;
        if (it->data(0, FeatureTreeRole::KindRole).toString() == "plane" &&
            startBaseSketch({PickTarget::Kind::Plane, {}, it->data(0, FeatureTreeRole::IdRole).toString().toStdString()}))
            return;
        if (it->data(0, FeatureTreeRole::KindRole).toString() != "feature") return;
        const std::string id = it->data(0, FeatureTreeRole::IdRole).toString().toStdString();
        const auto f = api::core(model_->session()).document().document->active().find(id);
        if (f && f->type() == doc::FeatureType::Plane && startBaseSketch({PickTarget::Kind::Plane, {}, id})) return;
        if (f && f->type() == doc::FeatureType::Sketch3d && panel_ == sweep_ && !panel_->access()->editing() && sweep_->pathActive()) {
            sweep_->setSketch(id);
            return;
        }
        if (f && f->sketchData() && !panel_->access()->editing()) {
            panel_->setSketch(id);
            if (dynamic_cast<RevolvePanel*>(panel_)) updateSketchPicks();
        }
    });
    connect(view_, &View::cameraChanged, this, [this] {
        placeOverlays();
        if (std::abs(view_->camera().mmPerPx() - sceneMmPerPx_) > 1e-12 * std::max(1e-12, sceneMmPerPx_)) retessTimer_.start();
    });
    placeOverlays();
}

void MainWindow::buildMenus() {
    auto cmdItem = [this](QMenu* menu, const QString& object, auto fn) {
        const CommandSpec* c = commandSpec(object.toStdString());
        auto* a = new QAction(c ? commandTitle(*c) : object, this);
        a->setObjectName(object);
        a->setMenuRole(QAction::NoRole);
        if (menu) menu->addAction(a);
        connect(a, &QAction::triggered, this, fn);
        return a;
    };
    auto withKeys = [](QAction* a) {
        if (const CommandSpec* c = commandSpec(a->objectName().toStdString())) a->setShortcuts(commandShortcuts(*c));
        a->setProperty("keyAction", true);
        return a;
    };
    QMenu* file = menuBar()->addMenu(txt("ui.common.file"));
    withKeys(cmdItem(file, "actionNew", &MainWindow::cmdNew));
    withKeys(cmdItem(file, "actionOpen", &MainWindow::cmdOpen));
    recentMenu_ = file->addMenu(txt("ui.main.recentFiles"));
    recentMenu_->setObjectName("menuRecent");
    connect(recentMenu_, &QMenu::aboutToShow, this, [this] { rebuildRecentMenu(); });
    rebuildRecentMenu();
    withKeys(cmdItem(file, "actionSave", [this] { cmdSave(); }));
    withKeys(cmdItem(file, "actionSaveAs", [this] { cmdSaveAs(); }));
    cmdItem(file, "actionSaveAsLibrary", [this] { openLibrarySave(); });
    cmdItem(file, "actionRecordSolution", [this] { openSolutionRecorder(); });
    cmdItem(file, "actionRefreshLinks", [this] {
        notifiedLinks_.clear();
        if (auto r = api_links::of(model_->session()).refreshLinks(); !r) feedback_->fail(r.error());
        else model_->noteRecomputeRequested();
    });
    cmdItem(file, "actionLibraryUpdate", [this] { cmdUpdateFromLibrary(); });
    QMenu* exp = file->addMenu(txt("ui.common.export"));
    exp->setObjectName("menuExport");
    cmdItem(exp, "actionExportStl", &MainWindow::cmdExportStl);
    auto panelExport = [this](app_drawing::ExportPanel::Kind kind) {
        if (mode_ != Mode::Part || exportPending_) return;
        exportKind_ = kind;
        setMode(Mode::ExportStl);
    };
    cmdItem(exp, "actionExport3mf", [panelExport] { panelExport(app_drawing::ExportPanel::Kind::ThreeMf); });
    cmdItem(exp, "actionExportObj", [panelExport] { panelExport(app_drawing::ExportPanel::Kind::Obj); });
    cmdItem(exp, "actionExportGltf", [panelExport] { panelExport(app_drawing::ExportPanel::Kind::Gltf); });
    cmdItem(exp, "actionExportFlatDxf", [panelExport] { panelExport(app_drawing::ExportPanel::Kind::FlatDxf); });
    cmdItem(exp, "actionExportStep", [this] { cmdExportStep(); });
    cmdItem(exp, "actionExportIges", [panelExport] { panelExport(app_drawing::ExportPanel::Kind::Iges); });
    cmdItem(exp, "actionExportFcstd", [this] { cmdExportFcstd(false); });
    cmdItem(exp, "actionExportFcstdActive", [this] { cmdExportFcstd(true); });
    cmdItem(exp, "actionExportPdf", [this] {
        if (drawingActive() || specificationActive()) showDrawingPick(PickPurpose::Pdf);
        else cmdExportSheet(exchange::SheetFileFormat::Pdf);
    });
    cmdItem(exp, "actionPrint", [this] { cmdPrint(); });
    cmdItem(exp, "actionExportSvg", [this] {
        if (drawingActive()) showDrawingPick(PickPurpose::Svg);
        else cmdExportSheet(exchange::SheetFileFormat::Svg);
    });
    cmdItem(exp, "actionExportDxf", [this] {
        if (drawingActive()) showDrawingPick(PickPurpose::Dxf);
        else cmdExportSheet(exchange::SheetFileFormat::Dxf);
    });
    QMenu* imp = file->addMenu(txt("ui.common.import"));
    imp->setObjectName("menuImport");
    cmdItem(imp, "actionImportStep", [this] { cmdImportStep(); });
    cmdItem(imp, "actionImportIges", [this] { cmdImportIges(); });
    cmdItem(imp, "actionImportMesh", [this] { cmdImportMesh(); });
    cmdItem(imp, "actionImportFcstd", [this] { cmdImportFcstd(); });
    buildAgentsMenu(file);
    file->addSeparator();
    cmdItem(file, "actionDocumentSettings", &MainWindow::cmdDocumentSettings);
    QAction* appSettings = cmdItem(file, "actionAppSettings", [this] { showAppSettings(); });
    file->addSeparator();
    QAction* exitAction = cmdItem(file, "actionExit", &QWidget::close);
    QMenu* edit = menuBar()->addMenu(txt("ui.main.edit"));
    edit->setObjectName("menuEdit");
    withKeys(cmdItem(edit, "actionUndo", &MainWindow::cmdUndo));
    withKeys(cmdItem(edit, "actionRedo", &MainWindow::cmdRedo));
    edit->addSeparator();
    QAction* rebuild = cmdItem(edit, "actionRebuild", [this] {
        if (api::core(model_->session()).rebuild()) model_->noteRecomputeRequested();
    });
    withKeys(rebuild);
    cmdItem(edit, "actionRecognize", &MainWindow::cmdReconstruct);
    edit->addSeparator();
    withKeys(cmdItem(edit, "actionDelete", &MainWindow::cmdDeleteSelection))->setShortcutContext(Qt::WidgetShortcut);
    withKeys(cmdItem(edit, "actionCopyElements", [this] { copyElementToClipboard({}); }))->setShortcutContext(Qt::WidgetShortcut);
    withKeys(cmdItem(edit, "actionPasteElements", [this] { pasteElementFromClipboard(); }))->setShortcutContext(Qt::WidgetShortcut);
    withKeys(cmdItem(edit, "actionSelectAll", [this] {
        if (mode_ == Mode::Part && drawingActive()) drawingView_->selectAllViews();
        else sketch_->selectAll();
    }))->setShortcutContext(Qt::WidgetShortcut);
    connect(edit, &QMenu::aboutToShow, this, &MainWindow::updateAvailability);
    connect(edit, &QMenu::aboutToShow, this, &MainWindow::updateUndoState);
    const StandardView views[] = {StandardView::Front, StandardView::Back, StandardView::Left, StandardView::Right,
                                  StandardView::Top,   StandardView::Bottom, StandardView::Iso};
    int k = 1;
    for (const StandardView sv : views) {
        addAction(withKeys(cmdItem(nullptr, QString("actionMenuView%1").arg(k++), [this, sv] { standardViewFit(sv); })));
    }
    addAction(withKeys(cmdItem(nullptr, "actionNormalTo", [this] { cmdNormalTo(); })));
    viewSpaceMenu_ = new QMenu(this);
    viewSpaceMenu_->setObjectName("viewSpaceMenu");
    for (int i = 1; i <= 8; ++i) {
        const QString src = i <= 7 ? QString("actionMenuView%1").arg(i) : QString("actionNormalTo");
        auto* a = viewSpaceMenu_->addAction(QString(), this, [this, src] {
            if (auto* w = findChild<QAction*>(src)) w->trigger();
        });
        a->setObjectName(i <= 7 ? QString("spaceView%1").arg(i) : QString("spaceNormalTo"));
    }
    viewSpaceMenu_->addSeparator();
    viewSpaceMenu_->addAction(txt("ui.ribbon.fit"), this, [this] { view_->fitAll(true); })->setObjectName("spaceFit");
    viewSpaceMenu_->addSeparator();
    viewSpaceMenu_->addAction(txt("ui.view.isolate"), this, [this] { isolate(viewIsolationSet()); })->setObjectName("spaceIsolate");
    viewSpaceMenu_->addAction(txt("ui.view.exitIsolation"), this, [this] { exitIsolation(); })->setObjectName("spaceExitIsolation");
    connect(view_, &View::viewMenuRequested, this, &MainWindow::showSpaceViewMenu);
    connect(view_, &View::repeatRequested, this, &MainWindow::repeatLastCommand);
    QMenu* viewMenu = menuBar()->addMenu(txt("ui.common.view"));
    viewMenu->setObjectName("menuView");
    cmdItem(viewMenu, "actionResetLayout", [this] { cmdResetLayout(); });
    cmdItem(viewMenu, "actionHideReference", [this] { app_features::featureTreeHideReference(*tree_); });
    viewMenu->addSeparator();
    for (auto [object, f] : {std::pair{"actionFloatTree", treeFloat_}, std::pair{"actionFloatProperties", propsFloat_},
                             std::pair{"actionFloatVariables", varsFloat_}}) {
        app_widgets::PanelFloat* pf = f;
        QAction* a = cmdItem(viewMenu, object, [pf](bool on) { pf->setFloating(on); });
        a->setCheckable(true);
        a->setChecked(pf->isFloating());
        pf->onFloatingChanged(a, [a](bool on) { a->setChecked(on); });
    }
    QMenu* help = menuBar()->addMenu(txt("ui.common.help"));
    cmdItem(help, "actionHelp", [this] { helpWindow_->open(); });
    QAction* about = cmdItem(help, "actionAbout", [this] {
        const QString& r = view_->glRenderer();
        aboutWindow_->open(aboutGlText(r, QString::fromLatin1(glAutoSoftwareVersion())).toStdString());
    });
    cmdItem(help, "actionHotkeys", [this] { helpWindow_->open("hotkeys"); });
    cmdItem(help, "actionReportProblem", [this] { reportWindow_->openManual(dataDir_.toStdString()); });
    cmdItem(help, "actionCheckUpdates", [this] { cmdCheckUpdates(); });
    for (QAction* a : menuBar()->findChildren<QAction*>()) a->setMenuRole(QAction::NoRole);
    about->setMenuRole(QAction::AboutRole);
    appSettings->setMenuRole(QAction::PreferencesRole);
    exitAction->setMenuRole(QAction::QuitRole);
    for (const char* keys : {"Ctrl+Return", "Ctrl+Enter"}) {
        auto* ctrlEnter = new QShortcut(QKeySequence(keys), this);
        connect(ctrlEnter, &QShortcut::activated, this, [this] {
            if (modeConfirm(mode_).accept != ConfirmAction::None && commandEnabled("confirmOk")) confirmAccept();
        });
    }
}

void MainWindow::showExportCancel(const QString& id) {
    exportId_ = id;
    exportCancel_->show();
}

std::vector<MainWindow::FeaturePanel*> MainWindow::featurePanels() const {
    return {extrude_, revolve_, coil_, fillet_, chamfer_, refPlane_,
            refAxis_, csys_, point_, sketch3d_, paramCurve_, paramSurface_,
            pattern_, mirror_, shell_, draft_, sweep_, loft_,
            hole_, frame_, thread_, gear_, pulley_, rib_, tabSlot_,
            freeform_, sheetMetal_, sheetWall_, sheetFlange_, sheetBend_, sheetCut_,
            sheetCorner_, sheetForm_, thicken_, surfaceTrim_,
            moldPanels_.at(doc::FeatureType::PartingLine), moldPanels_.at(doc::FeatureType::Mold), moldPanels_.at(doc::FeatureType::MoldSide),
            moldPanels_.at(doc::FeatureType::MoldInsert), moldPanels_.at(doc::FeatureType::MoldFeed)};
}

void openFeatureDimensionEdit(app_features::FeatureDimensionEdit& e, const FeatureLengthDim& d, const QRectF& under) {
    e.open(d, under);
}

}
