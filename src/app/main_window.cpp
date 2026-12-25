// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"

#include "app/element_clipboard.h"
#include "app_agent/access.h"
#include "app_service/problem_report.h"
#include "app_service/settings.h"
#include "app_service/windows.h"
#include "app_view/part_picture_view.h"
#include "app/kernel_fault_offer.h"
#include "app_widgets/session_log_api.h"
#include "app_widgets/ui_clock.h"

#include "app_widgets/button_tips_api.h"
#include "app_widgets/delete_source_api.h"
#include "app_widgets/panel_float_api.h"
#include "app_widgets/selection_items_api.h"
#include "app_widgets/command_menu.h"
#include "app/document_hub.h"
#include "app_widgets/expr_field_api.h"
#include "app_view/foreground.h"

#include "app/part_tool.h"
#include "app_widgets/selection_field_api.h"
#include "api_sketch/sketch_ops.h"
#include "app_view/scene.h"
#include "app_widgets/pick_cycle.h"
#include "app/status_text.h"
#include "expr/expression.h"

#include "app_service/constraint_commands.h"
#include "app_widgets/hotkeys_table.h"
#include "app_widgets/icons.h"
#include "app_widgets/keys.h"
#include "app_features/measure_panel_api.h"
#include "app_features/study_panel_api.h"
#include "app_assembly/mate_logic_api.h"
#include "app_widgets/messages.h"
#include "app_widgets/retranslate.h"
#include "app_widgets/theme.h"
#include "app_widgets/tolerance_edit_api.h"
#include "app/window_placement.h"

#include <QApplication>
#include <QCheckBox>
#include <QLineEdit>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QPointer>
#include <QTimer>

#include "app/app_data.h"
#include "app_widgets/portable.h"
#include "api/core.h"
#include "api_net/server.h"
#include "api_assembly/assembly_state.h"
#include "api_drawing/drawings.h"
#include "api_elements/elements.h"
#include "api_exchange_mesh/mesh.h"
#include "api_features/features.h"
#include "api_geometry/geometry.h"
#include "api_links/links.h"
#include "api_sections/sections.h"
#include "api_sketch/sketch.h"
#include "api_solutions/commands.h"
#include "kernel/queries.h"
#include <QActionGroup>
#include <QCloseEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QUrl>
#include <QDir>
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
#include <iterator>
#include <numbers>
#include <tuple>

namespace construe::app {

namespace {

constexpr qint64 RECOVERY_MAX_AGE_DAYS = 7;

const char* const AGENT_OPENED = "construeAgentOpened";
const char* const PERSON_ACTED = "construePersonActed";

class PersonInput : public QObject {
public:
    explicit PersonInput(QWidget* w) : QObject(w), w_(w) {}
    bool eventFilter(QObject* o, QEvent* e) override {
        const auto t = e->type();
        if (t == QEvent::KeyPress || t == QEvent::MouseButtonPress)
            if (auto* wd = qobject_cast<QWidget*>(o); wd && wd->window() == w_) {
                w_->setProperty(PERSON_ACTED, true);
                qApp->removeEventFilter(this);
            }
        return false;
    }

private:
    QWidget* w_;
};

}

MainWindow::MainWindow(bool testMode, QWidget* parent) : MainWindowAccess(parent), testMode_(testMode) {
    static int windows = 0;
    recoveryWindow_ = ++windows;
    if (windows == 1) installKernelFaultOffer();
    setWindowIcon(appIcon());
    appSettings_ = &app_widgets::AppSettings::shared(testMode_);
    setLanguage(settingLanguage());
    shownLanguage_ = language();
    model_ = std::make_unique<AppModel>();
    feedback_ = std::make_unique<CommandFeedback>(CommandFeedback::Hooks{
        [this]() -> const api::Session& { return model_->session(); },
        [this] { return api::core(model_->session()).editContext().sketch.value_or(std::string()); },
        [this](CommandNotice n) {
            showToast(n.text, n.kind, std::move(n.actions), n.title);
            if (!n.place.empty()) toasts_->setPlace(toasts_->lastPosted(), std::move(n.place));
        },
        [this] { cmdUndo(); }});
    buildUi();
    app_widgets::ButtonTips::install();
    connect(model_.get(), &AppModel::documentChanged, this, &MainWindow::onDocumentChanged);
    sketch_->onSelectionPicked(this,
            [this](const QPointF& p) { scheduleContextBar(view_->mapTo(this, p.toPoint()), PickSource::View); });
    tree_->onSelectionPicked(this,
            [this](const QPoint& p) { scheduleContextBar(tree_->treeWidget()->viewport()->mapTo(this, p), PickSource::Tree); });
    connect(model_.get(), &AppModel::regenerated, this, &MainWindow::onRegenerated);
    connect(toasts_, &ToastHost::placesChanged, this, &MainWindow::updateErrorPlaces);
    for (auto* fp : featurePanels()) fp->onMessageHoverChanged(this, [this] { updateErrorPlaces(); });
    connect(model_.get(), &AppModel::previewReady, this, [this](const QString& id, const api::PreviewResult& r) {
        if (id != previewId_) return;
        previewValid_ = r.status != regen::FeatureStatus::Error;
        if (auto* ep = dynamic_cast<EdgePanel*>(panel_)) ep->previewResult(r);
        if (panel_ == sketch3d_)
            if (const auto s3 = api_features::of(model_->session()).sketch3dPreview(id.toStdString())) {
                sketch3d_->previewSolved(s3->status, s3->dof, s3->points);
                view_->update();
            }
        QString msg;
        for (const auto& m : r.messages) msg += errorText(m.e, api::core(model_->session()).document().document.get()) + "\n";
        panel_->setPreviewMessage(msg.trimmed(), r.status == regen::FeatureStatus::Error);
        panel_->markPreviewFields(r.messages);
        previewPlace_.clear();
        if (!r.messages.empty()) {
            auto& ses = model_->session();
            api::ErrorPlace pl;
            if (const auto ed = panel_->access()->editing()) pl = api_features::of(ses).errorPlaceOf(*ed);
            const Json def = panel_->fullDefinition();
            if (def.is_object() && def.contains("sketch") && def["sketch"].is_string()) pl.sketch = def["sketch"].get<std::string>();
            if (def.is_object()) pl.definition = def;
            pl.tool = api::StateRef{api::StateRef::Kind::PreviewTool, id.toStdString()};
            pl.toolFeature.clear();
            for (const auto& m : r.messages)
                for (auto& l : errorLines(m.e, pl)) previewPlace_.push_back(std::move(l));
        }
        updateErrorPlaces();
        rebuildScene();
    });
    connect(model_.get(), &AppModel::exportCancelled, this, [this](const QString&) {
        exportPending_ = false;
        exportId_.clear();
        exportCancel_->hide();
        statusRegen_->clear();
        logSession(LogLevel::Info, "export cancelled: " + QDir::toNativeSeparators(property("exportPath").toString()));
        showToast(text("ui.export.cancelled", {{"file", QFileInfo(property("exportPath").toString()).fileName()}}));
        updateExportActions();
    });
    connect(model_.get(), &AppModel::exportFinished, this, [this](const QString& id, bool ok, const QString& msg) {
        exportPending_ = false;
        exportId_.clear();
        exportCancel_->hide();
        statusRegen_->clear();
        logSession(ok ? LogLevel::Info : LogLevel::Error,
                   QString(ok ? "export done: " : "export failed: ") + QDir::toNativeSeparators(property("exportPath").toString()));
        const QString exported = QFileInfo(property("exportPath").toString()).fileName();
        std::vector<exchange::ReportEntry> skipped;
        if (ok)
            if (const auto r = api_exchange_mesh::of(model_->session()).exportReport(id.toStdString()))
                for (const auto& e : *r)
                    if (e.kind == exchange::ReportKind::Skipped) skipped.push_back(e);
        if (ok && !skipped.empty()) {
            const QString title = text("ui.exportReport.title", {{"file", exported}});
            showToast(text("ui.export.doneSkipped", {{"file", exported}, {"count", QString::number(skipped.size())}}), ToastKind::Warning,
                      {{text("ui.export.report"), [this, title, skipped] {
                          if (!fcstdReport_) {
                              fcstdReport_ = app_service::createExchangeReportWindow(this);
                              registerSeparateWindow(fcstdReport_->widget());
                          }
                          fcstdReport_->open(title.toStdString(), skipped);
                      }}});
        } else if (ok) {
            showToast(text("ui.export.done", {{"file", exported}}));
        } else {
            showToast(msg, ToastKind::Error, {}, exported);
        }
        updateExportActions();
    });
    sectionsPollTimer_.setSingleShot(true);
    sectionsPollTimer_.setInterval(SCENE_SECTIONS_POLL_MS);
    connect(&sectionsPollTimer_, &QTimer::timeout, this, [this] { rebuildScene(); });
    retessTimer_.setSingleShot(true);
    retessTimer_.setInterval(VIEW_RETESS_DEBOUNCE_MS);
    connect(&retessTimer_, &QTimer::timeout, this, [this] {
        if (sceneNeedsRetessellation(view_->bodies(), view_->camera().mmPerPx())) rebuildScene();
    });
    regenIndicator_.setSingleShot(true);
    regenIndicator_.setInterval(REGEN_INDICATOR_DELAY_MS);
    connect(&regenIndicator_, &QTimer::timeout, this, [this] {
        if (model_->regenPending()) statusRegen_->setText(QString::fromUtf8("⟳"));
    });
    explodeAnimMs_ = explodeAnimationStartMs(testMode_);
    if (testMode_) {
        setFixedSize(TEST_WINDOW_W, TEST_WINDOW_H);
    } else {
        const QScreen* screen = QGuiApplication::primaryScreen();
        const QRect primary = screen ? screen->availableGeometry() : QRect(0, 0, WINDOW_DEFAULT_W, WINDOW_DEFAULT_H);
        if (!restorePlacement(availableScreenAreas(), primary)) placeOnScreen(primary);
        QTimer::singleShot(0, this, [this, primary] { restoreFloatingPanels(availableScreenAreas(), primary); });
    }
    qApp->installEventFilter(this);
    prevSelectionView_ = app_widgets::SelectionItems::view();
    app_widgets::SelectionItems::setView(this);
    app_agent::setTestMode(testMode_);
    agentDoc_ = app_agent::createWindowDocument(this, view_, [this]() -> api::Session& { return model_->session(); });
    agentDoc_->setOnClose([this] {
        closeConfirmed_ = true;
        if (!close()) closeConfirmed_ = false;
    });
    agentDoc_->setOnSaved([this] {
        if (const auto p = api::core(model_->session()).path()) {
            noteFileUsed(QString::fromStdString(*p));
            emit DocumentHub::instance().saved(QString::fromStdString(*p));
        }
        updateTitle();
        updateAvailability();
    });
    app_agent::setOpener([testMode = testMode_](const std::optional<std::string>& path) -> Result<app_agent::WindowDocument*> {
        auto* w = new MainWindow(testMode);
        w->setAttribute(Qt::WA_DeleteOnClose);
        w->setProperty(AGENT_OPENED, true);
        qApp->installEventFilter(new PersonInput(w));
        if (path)
            if (auto st = w->openDocumentFile(QString::fromStdString(*path)); !st) {
                app_agent::removeDocument(w->agentDoc_.get());
                delete w;
                return st.error();
            }
        w->show();
        return w->agentDoc_.get();
    });
    app_agent::setQuitter([testMode = testMode_] {
        std::vector<QPointer<MainWindow>> all;
        for (QWidget* t : QApplication::topLevelWidgets())
            if (auto* w = qobject_cast<MainWindow*>(t); w && w->isVisible()) all.emplace_back(w);
        for (const auto& w : all) {
            if (!w) continue;
            w->closeConfirmed_ = true;
            if (!w->close()) w->closeConfirmed_ = false;
        }
        if (!testMode) QCoreApplication::quit();
    });
    app_agent::setReportOpener([w = QPointer<MainWindow>(this)] {
        if (w && w->reportWindow_) w->reportWindow_->openManual(w->dataDir_.toStdString());
    });
    if (appSettings_->record("agents/enabled") == "1" && !app_agent::serverRunning()) {
        refreshHarnessSettings();
        startApiServer(storageLayout().dataDir);
    }
    onDocumentChanged();
    view_->fitAll();
}

QString MainWindow::startApiServer(const QString& dir) {
    std::string error;
    if (!app_agent::startServer(dir.toStdString(), &error)) {
        logSession(LogLevel::Error, "api server: " + QString::fromStdString(error));
        return {};
    }
    return QString::fromStdString(app_agent::connectionFile());
}

MainWindow::~MainWindow() {
    setShownMessageCloser(this, nullptr);
    sceneTask_.reset();
    agentDoc_.reset();
    waitPictureJobs();
    auto& live = liveWindows();
    live.erase(std::remove(live.begin(), live.end(), this), live.end());
    if (app_service::settingLinkOwner() == this) {
        if (live.empty()) app_service::setSettingLinkOpener({});
        else {
            MainWindow* w = live.back();
            app_service::setSettingLinkOpener([w](const std::string& key) { w->showAppSetting(QString::fromStdString(key)); }, w);
        }
    }
    if (app_widgets::SelectionItems::view() == this) app_widgets::SelectionItems::setView(prevSelectionView_);
    qApp->removeEventFilter(this);
    view_->setTool(nullptr);
    if (texts_) delete dynamic_cast<QObject*>(texts_)->parent();
    texts_ = nullptr;
    if (tables_) delete dynamic_cast<QObject*>(tables_)->parent();
    tables_ = nullptr;
}

WindowPlacement MainWindow::placement(const QRect& available) const {
    QMargins frame(WINDOW_FRAME_ALLOWANCE_SIDE, WINDOW_FRAME_ALLOWANCE_TOP, WINDOW_FRAME_ALLOWANCE_SIDE, WINDOW_FRAME_ALLOWANCE_SIDE);
    if (isVisible() && frameGeometry().size() != geometry().size()) {
        const QRect f = frameGeometry(), g = geometry();
        frame = QMargins(g.left() - f.left(), g.top() - f.top(), f.right() - g.right(), f.bottom() - g.bottom());
    }
    return initialWindowPlacement(available, QSize(WINDOW_DEFAULT_W, WINDOW_DEFAULT_H), QSize(WINDOW_MIN_W, WINDOW_MIN_H), frame);
}

void MainWindow::placeOnScreen(const QRect& available) {
    const WindowPlacement p = placement(available);
    setMinimumSize(p.minimum);
    setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    resize(p.size);
    move(p.pos);
    if (p.maximized) setWindowState(windowState() | Qt::WindowMaximized);
}

void MainWindow::setPerspective(bool on) {
    if (perspectiveAction_ && perspectiveAction_->isChecked() != on) {
        perspectiveAction_->setChecked(on);
        return;
    }
    if (view_->perspectiveChosen() != on) traceAction(QString("projection %1").arg(on ? "perspective" : "orthographic"));
    view_->setPerspective(on);
}

void MainWindow::setDisplayStyle(DisplayStyle s) {
    const bool textures = (s == DisplayStyle::Textured) != (view_->displayStyle() == DisplayStyle::Textured);
    view_->setDisplayStyle(s);
    if (textures) rebuildScene();
    const QString n = styleName(s);
    for (QAction* a : styleActions_->actions())
        if (a->objectName() == "actionStyle" + n.left(1).toUpper() + n.mid(1)) a->setChecked(true);
    if (auto* b = buttons_["displayStyle"]) b->setIcon(commandIcon("style_" + n));
    appSettings_->set("view/displayStyle", n);
}

QAction* MainWindow::toolVariant(const QString& name) const {
    auto it = toolVariants_.find(name);
    return it != toolVariants_.end() ? it->second : nullptr;
}

QToolButton* MainWindow::ribbonButton(const QString& name) const {
    auto it = buttons_.find(name);
    return it != buttons_.end() ? it->second : nullptr;
}

void MainWindow::setMode(Mode m) {
    static const char* const modeNames[] = {"Part", "PickPlane", "FeatureEdit", "Sketch", "ExportStl", "Import", "Settings", "Properties", "Section", "Mate",
                                            "Weld", "Interference", "Annotation", "Library", "LibrarySave", "Solution", "SolutionRecord", "InstancePattern", "Repair", "Freeform", "Mold"};
    static_assert(std::size(modeNames) == std::size(ALL_MODES));
    if (m != mode_) traceAction(QString("mode %1").arg(modeNames[int(m)]));
    if (m != mode_ && partTool_) partTool_->closeFeatureDimensionField();
    if (m != Mode::Sketch && underlay_ && underlay_->dialog()->isVisible()) underlay_->dialog()->hide();
    if (m != Mode::Sketch && vectorImport_ && vectorImport_->dialog()->isVisible()) vectorImport_->dialog()->hide();
    if (m == Mode::Part) importAfterSketch_ = false;
    if (mode_ != m)
        if (CommandPanel* p = commandPanel()) {
            p->left();
            if (p->showsPicks() && mode_ != Mode::FeatureEdit) view_->setSelection({});
        }
    const PartReturn partBack = partReturn(mode_, m, api::core(model_->session()).revision() != panelRevision_);
    const bool backToPart = partBack != PartReturn::None;
    const bool fromPanel = mode_ != Mode::Properties;
    if (m == Mode::FeatureEdit && mode_ != m) panelRevision_ = api::core(model_->session()).revision();
    if (mode_ == Mode::Mate && m != Mode::Mate) leftMate();
    if (mode_ == Mode::Repair && m != Mode::Repair && repairShownId_) markShownMessageClosed(std::exchange(repairShownId_, 0));
    if (m == Mode::Repair && mode_ != Mode::Repair) {
        ShownMessage sm;
        sm.channel = "panel";
        sm.level = "warning";
        std::set<std::string> lostIn;
        for (const auto& l : lostAll_) lostIn.insert(l.feature);
        sm.title = txt("ui.repair.title");
        sm.text = text("ui.repair.toast", {{"count", QString::number(lostIn.size())}}).toStdString();
        sm.window = this;
        repairShownId_ = postShownMessage(std::move(sm));
    }
    if (mode_ == Mode::Solution && m != Mode::Solution && api_solutions::of(model_->session()).connectionEditing()) {
        api_solutions::of(model_->session()).setConnectionEditing(std::nullopt);
        model_->noteRecomputeRequested();
    }
    if (mode_ == Mode::Repair && m != Mode::Repair) {
        app_features::clearRepairPanel(*repair_);
    }
    if (mode_ == Mode::Freeform && m != Mode::Freeform) {
        freeformTool_->cancel();
        freeformTool_->setCage({});
        freeformBodies_.clear();
        app_features::clearFreeformEditPanel(*freeformEdit_);
        freeformId_.clear();
    }
    if (mode_ == Mode::Annotation && m != Mode::Annotation) drawingRest_ = false;
    if (mode_ == Mode::PickPlane && m != Mode::PickPlane && viewPlanePick_) {
        const ViewPlanePick p = *viewPlanePick_;
        viewPlanePick_.reset();
        QTimer::singleShot(0, this, [this, p] {
            viewPlanePick_ = p;
            finishViewPlanePick(std::nullopt);
        });
    }
    if (mode_ == Mode::FeatureEdit && m != Mode::FeatureEdit && panel_) panel_->clearEditing();
    if (mode_ != m) {
        resetPickCycle();
        if (sketchSel_) sketchSel_->clear();
        if (baseSel_) baseSel_->clear();
        basePickTargets_.clear();
        selField_ = nullptr;
    }
    mode_ = m;
    view_->setOrthographicForced(m == Mode::Sketch);
    for (QLineEdit* f : findChildren<QLineEdit*>())
        if (f->metaObject()->indexOfSignal("enterRejected(QString)") >= 0)
            connect(f, SIGNAL(enterRejected(QString)), this, SLOT(showRejected(QString)), Qt::UniqueConnection);
    if (m != Mode::Part && tree_) tree_->setFaceFeature({});
    if (m != Mode::Part && tree_) tree_->setHoverFeature({});
    if (m != Mode::Part && measure_ && measure_->widget()->isVisible()) measure_->widget()->hide();
    if (m != Mode::Part && study_ && !study_->study().empty()) study_->close();
    if (m != Mode::Part && m != Mode::Mate && motionOpen()) closeMotion();
    updateSketchPicks();
    updateSelectionUi();
    ctxTimer_.stop();
    ctx_->hide();
    const ModeLayout l = modeLayout(m, dynamic_cast<RevolvePanel*>(panel_) != nullptr);
    view_->setAxesVisible(l.axesVisible);
    followRibbonMode();
    const bool sheetAnnotation = m == Mode::Annotation && drawingActive();
    hostSheetAnnotation(sheetAnnotation);
    props_->setVisible(l.propsVisible && !sheetAnnotation);
    if (m == Mode::Settings) {
        const auto d = api::core(model_->session()).document().document;
        settingsPanel_->load(d->lengthUnit(), d->angleUnit(), d->sketchGridStep().value_or(doc::SKETCH_GRID_DEFAULT_MM));
        props_->setCurrentWidget(settingsPanel_->widget());
    }
    if (m == Mode::FeatureEdit) props_->setCurrentWidget(panel_->commandPanel());
    if (m == Mode::Properties) {
        props_->setCurrentWidget(propertiesPanel_->widget());
        propertiesPanel_->setFace(std::string());
        propertiesPanel_->refresh();
    }
    if (m == Mode::Section) props_->setCurrentWidget(section_->commandPanel());
    if (m == Mode::Annotation && !sheetAnnotation) props_->setCurrentWidget(annotation_->commandPanel());
    if (m == Mode::Mate) props_->setCurrentWidget(mate_->commandPanel());
    tree_->setPartConstructionShown(m == Mode::Mate);
    if (m == Mode::Weld) props_->setCurrentWidget(weld_->commandPanel());
    if (m == Mode::Repair) props_->setCurrentWidget(repair_->commandPanel());
    if (m == Mode::Freeform) props_->setCurrentWidget(freeformEdit_->commandPanel());
    if (m == Mode::InstancePattern) props_->setCurrentWidget(instancePattern_->commandPanel());
    if (m == Mode::Interference) props_->setCurrentWidget(clearanceShown_ ? clearancePanel_ : interferencePanel_);
    if (m != Mode::Interference && !highlight_.empty()) highlight_.clear();
    if (m == Mode::Mold) props_->setCurrentWidget(assemblyActive() ? openingPanel_ : draftPanel_);
    if (m != Mode::Mold) draftColors_.clear();
    if (m == Mode::Import) props_->setCurrentWidget(importPanel_->widget());
    if (m == Mode::LibrarySave) props_->setCurrentWidget(librarySavePanel_->widget());
    solutionWizard_->commandPanel()->setVisible(m != Mode::Library);
    libraryPanel_->commandPanel()->setVisible(m == Mode::Library);
    solutionDock_->setVisible(l.rightPanel);
    if (l.rightPanel) openSidePanel(solutionDock_, RIGHT_PANEL_W);
    if (l.propsVisible && !sheetAnnotation) openSidePanel(left_, LEFT_PANEL_MIN_W);
    if (m == Mode::SolutionRecord) props_->setCurrentWidget(solutionRecorder_->commandPanel());
    if (m == Mode::ExportStl) {
        props_->setCurrentWidget(exportPanel_->widget());
        exportPanel_->setPrinterClearance(appSettings_->printClearance());
        std::vector<std::string> faces;
        const auto d = api::core(model_->session()).document().document;
        if (!d->active().isAssembly())
            for (const auto& t : view_->selection())
                if (t.kind == PickTarget::Kind::Face) faces.push_back(t.name);
        exportPanel_->setSelectedFaces(d->active().id(), faces);
        exportPanel_->reset(exportKind_);
    }
    if (props_->isVisible()) {
        const int h = left_->height();
        left_->setSizes({int(h * (1 - PROPS_HEIGHT_FRACTION)), int(h * PROPS_HEIGHT_FRACTION)});
    }
    tree_->setCommandsEnabled(l.treeCommands);
    tree_->setElementSwitchBlocked(!modeTraits(m).documentCommands);
    tree_->setReorderEnabled(m == Mode::Part);
    view_->setTool(l.sketchTool ? sketch_->viewTool()
                   : m == Mode::Freeform ? freeformTool_->tool()
                   : m == Mode::FeatureEdit && panel_ == sketch3d_ ? sketch3dTool_->viewTool()
                                         : partTool_.get());
    view_->setPlanesVisible(l.planesVisible);
    view_->setHover({});
    if (!l.keepSelection) view_->setSelection({});
    if (partBack == PartReturn::FeatureApplied) tree_->keepFirstPlaneAndFeature();
    if (partBack == PartReturn::FeatureCancelled) view_->setSelection({});
    else if (backToPart) {
        std::set<PickTarget> sel = fromPanel ? std::set<PickTarget>{} : view_->selection();
        for (auto* it : tree_->treeWidget()->selectedItems()) {
            const QString k = it->data(0, FeatureTreeRole::KindRole).toString();
            const std::string id = it->data(0, FeatureTreeRole::IdRole).toString().toStdString();
            if (k == "plane") sel.insert({PickTarget::Kind::Plane, {}, id});
            else if (k == "origin") sel.insert({PickTarget::Kind::Origin, {}, id});
            else if (k == "axis") sel.insert({PickTarget::Kind::Axis, {}, id});
            else if (k == "weld") sel.insert({PickTarget::Kind::Weld, {}, id});
        }
        view_->setSelection(sel);
    }
    if (m != Mode::FeatureEdit) syncPanelSelection();
    setPrompt(waitHint());
    placeOverlays();
    updateStatus();
    updateUndoState();
    updateElementKindUi();
    if (drawingActive()) updateDrawingPanels();
    if (m != Mode::FeatureEdit) previewPlace_.clear();
    updateErrorPlaces();
    rebuildScene();
}

void MainWindow::syncModeWithContext() {
    const auto ctx = api::core(model_->session()).editContext();
    if (ctx.sketch && mode_ == Mode::FeatureEdit) {
        api_sketch::of(model_->session()).exitSketch();
        return;
    }
    if (ctx.sketch && (mode_ != Mode::Sketch || sketch_->feature() != *ctx.sketch)) {
        sketch_->open(*ctx.sketch);
        setMode(Mode::Sketch);
    } else if (!ctx.sketch && mode_ == Mode::Sketch) {
        sketch_->close();
        basePanel_ = nullptr;
        baseSketch_.clear();
        setMode(Mode::Part);
    }
}

void MainWindow::viewSelectionPicked(const QPoint& atInView) {
    usedTreePlane_.clear();
    scheduleContextBar(view_->mapTo(this, atInView), PickSource::View);
}

void MainWindow::scheduleContextBar(const QPoint& atInWindow, PickSource source) {
    ctx_->hide();
    ctxPos_ = atInWindow;
    ctxSource_ = source;
    ctxTimer_.start();
}

ContextSelection MainWindow::contextSelection() const {
    ContextSelection s;
    if (mode_ == Mode::Sketch) {
        const auto& sel = sketch_->selection();
        const auto st = sketch_->state();
        const auto docPtr = api::core(model_->session()).document().document;
        const auto f = docPtr->active().find(sketch_->feature());
        const auto* d = f ? f->sketchData() : nullptr;
        if (sel.empty() || !d || !st) return s;
        if (sel.size() == 1) {
            if (const auto* c = d->findConstraint(*sel.begin())) {
                s.kind = sketch::isDimensionType(c->type) ? ContextSelection::Kind::SketchDimension : ContextSelection::Kind::SketchConstraint;
                s.diametral = sketch_->diametralApplicable(c->id);
                return s;
            }
            if (sketch_->isWeak(*sel.begin()) && sketch_->dimensionConstraint(*sel.begin())) {
                s.kind = ContextSelection::Kind::SketchDimension;
                s.weak = true;
                s.diametral = sketch_->diametralApplicable(*sel.begin());
                return s;
            }
        }
        sketch::SketchData sd = *d;
        sd.projections = st->projections;
        s.kind = ContextSelection::Kind::SketchEntities;
        s.constraints = api::sketchops::applicableConstraints(sd, std::vector<std::string>(sel.begin(), sel.end()));
        return s;
    }
    if (mode_ != Mode::Part) return s;
    if (ctxSource_ == PickSource::Tree) {
        if (const auto id = tree_->selectedFeature()) {
            const auto f = api::core(model_->session()).document().document->active().find(*id);
            s.kind = f && f->sketchData()                      ? ContextSelection::Kind::Sketch
                     : f && f->type() == doc::FeatureType::Plane ? ContextSelection::Kind::RefPlane
                                                               : ContextSelection::Kind::Feature;
        } else if (treeSelectedPlane()) {
            s.kind = ContextSelection::Kind::Plane;
        }
        return s;
    }
    if (measure_ && measure_->widget()->isVisible()) return s;
    if (study_ && !study_->study().empty()) return s;
    auto faceShape = [this](const PickTarget& t) {
        std::string ref = t.name;
        if (assemblyActive()) {
            const auto slash = t.body.rfind('/');
            ref = slash == std::string::npos ? std::string() : t.body.substr(0, slash) + "/" + ref;
        }
        const auto ti = api_geometry::of(model_->session()).topologyInfo(ref, api::StateRef::final());
        if (!ti || !ti->surface) return FaceShape::Other;
        if (ti->surface->kind == kernel::SurfaceInfo::Kind::Plane) return FaceShape::Plane;
        return ti->surface->kind == kernel::SurfaceInfo::Kind::Cylinder ? FaceShape::Cylinder : FaceShape::Other;
    };
    s = viewContextSelection(view_->selection(), faceShape);
    if (s.kind == ContextSelection::Kind::Sketch && !viewSelectedSketch()) s = ContextSelection();
    if (s.kind == ContextSelection::Kind::BodyItems && drawingActive()) s = ContextSelection();
    return s;
}

void MainWindow::showFeatureInTree(const std::string& id) {
    QTreeWidgetItem* it = tree_->itemById(id);
    if (!it) return;
    for (QTreeWidgetItem* p = it->parent(); p; p = p->parent()) p->setExpanded(true);
    tree_->treeWidget()->setCurrentItem(it);
    tree_->treeWidget()->scrollToItem(it);
}

std::optional<std::string> MainWindow::viewSelectedSketch() const {
    if (mode_ != Mode::Part) return std::nullopt;
    const auto sk = curvesSketch(view_->selection());
    if (!sk) return std::nullopt;
    const auto f = api::core(model_->session()).document().document->active().find(*sk);
    return f && f->sketchData() ? sk : std::nullopt;
}

void MainWindow::runContextCommand(const QString& c) {
    ctx_->hide();
    if (c == "sketch") cmdSketch();
    else if (c == "normalTo") cmdNormalTo();
    else if (c == "extrude") cmdExtrude();
    else if (c == "revolve") cmdRevolve();
    else if (c == "pmiFit") cmdAnnotation("fit");
    else if (c == "fillet") cmdEdgeFeature(true);
    else if (c == "chamfer") cmdEdgeFeature(false);
    else if (c == "editSketch") {
        const auto viewSketch = ctxSource_ == PickSource::Tree ? std::nullopt : viewSelectedSketch();
        if (viewSketch) editSketch(*viewSketch);
        else if (const auto id = tree_->selectedFeature()) editSketch(*id);
    } else if (c == "editFeature") {
        if (const auto id = tree_->selectedFeature()) editFeature(*id);
    } else if (c == "suppress") tree_->toggleSuppressSelected();
    else if (c == "rename") tree_->renameSelected();
    else if (c == "delete") {
        if (mode_ == Mode::Sketch) sketch_->deleteSelection();
        else tree_->deleteSelectedFeatures();
    } else if (c.startsWith("constraint_")) sketch_->applyConstraint(c.mid(int(sizeof("constraint_")) - 1).toStdString());
    else if (c == "dimension") sketch_->startDimensionFromSelection();
    else if (c == "construction") sketch_->toggleConstruction();
    else if (c == "editValue" || c == "toggleDriven" || c == "toggleDiametral") {
        const auto& sel = sketch_->selection();
        if (sel.size() != 1) return;
        if (c == "editValue") sketch_->editDimension(*sel.begin());
        else if (c == "toggleDiametral") sketch_->toggleDiametral(*sel.begin());
        else sketch_->toggleDriven(*sel.begin());
    }
}

void MainWindow::onDocumentChanged() {
    app_agent::syncDocuments();
    ctx_->hide();
    if (underlay_ && underlay_->dialog()->isVisible()) underlay_->refresh();
    if (partTool_) partTool_->closeFeatureDimensionField();
    if (mode_ == Mode::PickPlane) selectionReset();
    if (mode_ == Mode::Freeform) freeformRefresh();
    if (!contextPart_.empty() && api::core(model_->session()).document().document->activeElement() != contextPart_) contextPart_.clear(), contextAssembly_.clear();
    updateUndoState();
    updateElementKindUi();
    syncModeWithContext();
    if (mode_ == Mode::Sketch) sketch_->refresh();
    tree_->rebuild(mode_ == Mode::FeatureEdit ? panel_->access()->editing() : std::nullopt);
    variables_->rebuild();
    updateTitle();
    updateStatus();
    updateUnitsStatus();
    regenIndicator_.start();
    if (mode_ == Mode::FeatureEdit && panel_ && panel_->access()->canAccept()) {
        previewValid_ = false;
        requestPreview();
    }
    refreshAnnotations();
    refreshDrawingPick();
}

void MainWindow::logRegenerationMessages() {
    const auto pr = model_->result();
    if (!pr) return;
    std::set<QString> now;
    for (const auto& [id, fr] : pr->featureStatus)
        for (const auto& m : fr.messages)
            now.insert(QString("rebuild %1: %2 %3 — %4")
                           .arg(m.error ? "error" : "warning", QString::fromStdString(id), QString::fromStdString(m.e.code),
                                errorText(m.e, api::core(model_->session()).document().document.get())));
    for (const QString& line : now)
        if (!loggedRegenMessages_.count(line)) logSession(line.startsWith("rebuild error") ? LogLevel::Error : LogLevel::Warning, line);
    auto subject = [](const QString& line) {
        const QStringList w = line.section(':', 1).trimmed().split(' ');
        return w.size() >= 2 ? w[0] + " " + w[1] : QString();
    };
    std::set<QString> still, resolved;
    for (const QString& line : now) still.insert(subject(line));
    for (const QString& line : loggedRegenMessages_)
        if (const QString sub = subject(line); !sub.isEmpty() && !still.count(sub)) resolved.insert("rebuild resolved: " + sub);
    for (const QString& line : resolved) logSession(LogLevel::Info, line);
    loggedRegenMessages_ = std::move(now);
}

void MainWindow::onRegenerated() {
    const BusyScope busy;
    std::optional<FailureAgent> byAgent;
    if (auto pr = model_->result(); pr && pr->revision == api::core(model_->session()).revision())
        byAgent = agentOfRevision(quintptr(&model_->session()), pr->revision);
    if (byAgent) beginAgentCommand(*byAgent);
    struct EndAgent {
        bool on;
        ~EndAgent() {
            if (on) endAgentCommand();
        }
    } const endAgent{byAgent.has_value()};
    logRegenerationMessages();
    if (auto pr = model_->result(); pr && pr->revision >= committedRevision_) committedMotions_.clear();
    statusRegen_->clear();
    tree_->rebuild(mode_ == Mode::FeatureEdit ? panel_->access()->editing() : std::nullopt);
    variables_->rebuild();
    if (mode_ == Mode::Sketch) sketch_->refresh();
    if (mode_ == Mode::Properties) propertiesPanel_->refresh();
    if (drawingActive()) refreshDrawing();
    if (specificationActive()) refreshSpecification();
    checkMateSeries();
    if (mode_ == Mode::Mate && pullInstance_.empty()) mateChanged();
    if (explodePending_) startExplodeAnimation();
    syncExplodeLines();
    refreshAnnotations();
    updateAvailability();
    if (pendingRecFaces_ && api::core(model_->session()).document().document->activeElement() == pendingRecFaces_->first) {
        const auto pending = std::move(*pendingRecFaces_);
        pendingRecFaces_.reset();
        highlightRecFaces(pending.first, pending.second);
    }
    if (mode_ == Mode::Freeform) freeformRefresh();
    const std::set<std::string> silent = updateLostReferences();
    if (auto pr = model_->result()) {
        const auto d = api::core(model_->session()).document().document;
        std::map<std::string, bool> nowError;
        for (const auto& [id, fr] : pr->featureStatus) {
            const bool err = fr.status == regen::FeatureStatus::Error;
            nowError[id] = err;
            if (err && !featureErrors_.count(id) && !fr.messages.empty() && !silent.count(id)) {
                const auto f = d->active().find(id);
                std::vector<ToastAction> acts;
                if (f)
                    for (const char* key : featureErrorActions(f->sketchData() != nullptr)) {
                        if (std::string_view(key) == "action.show") acts.push_back({text(key), [this, id = id] { showFeatureInTree(id); }});
                        else if (f->sketchData()) acts.push_back({text(key), [this, id = id] { if (mode_ == Mode::Part) editSketch(id); }});
                        else acts.push_back({text(key), [this, id = id] { editFeature(id); }});
                    }
                showToast(errorText(fr.messages.front().e, d.get()), ToastKind::Error, std::move(acts),
                          QString::fromStdString(f ? f->name() : id));
                toasts_->setPlace(toasts_->lastPosted(), errorLines(fr.messages.front().e, api_features::of(model_->session()).errorPlaceOf(id)));
                toasts_->markLast(id, d->active().id(), fr.messages.front().e.code);
            }
        }
        for (const auto& id : featureErrors_)
            if (const auto it = nowError.find(id); it == nowError.end() || !it->second) toasts_->dismissFeature(id);
        featureErrors_.clear();
        for (const auto& [id, err] : nowError)
            if (err) featureErrors_.insert(id);
        if (pendingDelete_) {
            int dependents = 0;
            for (const auto& id : featureErrors_) dependents += !pendingDelete_->second.count(id);
            QString t = pendingDelete_->first;
            if (dependents > 0) t += "\n" + text("ui.delete.dependents", {{"count", QString::number(dependents)}});
            pendingDelete_.reset();
            feedback_->done(t);
        }
    }
    rebuildScene();
}

void MainWindow::updateTitle() {
    const auto info = api::core(model_->session()).document();
    const auto p = api::core(model_->session()).path();
    const QString name = p ? QFileInfo(QString::fromStdString(*p)).fileName() : QString(txt("ui.main.untitled"));
    setWindowTitle("construe — " + name + (info.modified ? "*" : ""));
}

QString MainWindow::dofText() const { return statusDof_->text(); }

void MainWindow::updateStatus() {
    syncSketchToolButtons();
    if (QAction* a = toolVariant("showConstraints")) a->setChecked(sketch_->constraintsShown());
    if (QAction* g = toolVariant("sketchGrid")) g->setChecked(sketch_->gridOn());
    if (mode_ == Mode::Sketch) {
        const int sel = (sketch_->selectionHasCurve() ? 1 : 0) | (sketch_->selectionHasGroupMember() ? 2 : 0);
        if (property("sketchSelectionKind").toInt() != sel) {
            setProperty("sketchSelectionKind", sel);
            updateAvailability();
        }
    }
    if (mode_ == Mode::Sketch) {
        const bool polygon = sketch_->tool() == SketchEditor::Tool::Polygon, star = sketch_->tool() == SketchEditor::Tool::Star;
        if (polygon || star) {
            sketchToolTitle_->setText(txt(polygon ? "ui.primitive.nGon" : "ui.common.star"));
            sketchToolForm_->setRowVisible(polygonSides_, polygon);
            sketchToolForm_->setRowVisible(starRays_, star);
            props_->setCurrentWidget(sketchToolPanel_);
            if (!props_->isVisible()) {
                props_->show();
                openSidePanel(left_, LEFT_PANEL_MIN_W);
                const int h = left_->height();
                left_->setSizes({int(h * (1 - PROPS_HEIGHT_FRACTION)), int(h * PROPS_HEIGHT_FRACTION)});
            }
        } else if (props_->isVisible() && props_->currentWidget() == sketchToolPanel_) {
            props_->hide();
        }
    }
    updateSelectedStatus();
    updateCursorCoords(lastViewCursor_);
    if (mode_ == Mode::Sketch) {
        statusDof_->setText(sketch_->dofText());
        statusDof_->setStyleSheet(QString("color: %1;").arg(sketch_->dofColor().name()));
    } else {
        statusDof_->clear();
    }
    updateConflictPanel();
    if (QAction* a = toolVariant("sketchUnlink")) a->setEnabled(commandAvailable("tool_sketchUnlink", availabilityState()));
}

void MainWindow::updateSelectedStatus() {
    if (!statusSelected_ || !view_ || !tree_) return;
    std::vector<std::pair<SelectedKind, int>> n;
    if (drawingActive()) {
        if (!selectedView().empty()) n.push_back({SelectedKind::View, 1});
        if (dims_ && !dims_->selected().empty()) n.push_back({SelectedKind::SheetDimension, 1});
        if (marks_ && !marks_->selected().empty()) n.push_back({SelectedKind::Mark, 1});
        if (texts_ && !texts_->selected().empty()) n.push_back({SelectedKind::SheetText, 1});
        if (cons_ && !cons_->selected().empty()) n.push_back({SelectedKind::Construction, 1});
        if (tables_ && !tables_->selected().empty()) n.push_back({SelectedKind::SheetTable, 1});
    } else if (specificationActive()) {
        if (specRows_ && specRows_->selectionModel()) n.push_back({SelectedKind::Row, int(specRows_->selectionModel()->selectedRows().size())});
    } else if (mode_ == Mode::Sketch && sketch_) {
        const auto held = api::core(model_->session()).document().document;
        const auto f = held->active().find(sketch_->feature());
        const auto* d = f ? f->sketchData() : nullptr;
        for (const auto& id : sketch_->selection()) {
            const auto* c = d ? d->findConstraint(id) : nullptr;
            n.push_back({!c ? SelectedKind::Entity : sketch::isDimensionType(c->type) ? SelectedKind::Dimension : SelectedKind::Constraint, 1});
        }
    } else {
        for (const auto& t : view_->selection()) {
            switch (t.kind) {
                case PickTarget::Kind::Face: n.push_back({SelectedKind::Face, 1}); break;
                case PickTarget::Kind::Edge: n.push_back({SelectedKind::Edge, 1}); break;
                case PickTarget::Kind::Vertex: n.push_back({SelectedKind::Vertex, 1}); break;
                case PickTarget::Kind::Plane: n.push_back({SelectedKind::Plane, 1}); break;
                case PickTarget::Kind::Axis: n.push_back({SelectedKind::Axis, 1}); break;
                case PickTarget::Kind::Origin: n.push_back({SelectedKind::Origin, 1}); break;
                case PickTarget::Kind::Region: n.push_back({SelectedKind::Region, 1}); break;
                case PickTarget::Kind::Weld: n.push_back({SelectedKind::Weld, 1}); break;
                case PickTarget::Kind::SketchEntity: n.push_back({SelectedKind::SketchElement, 1}); break;
                case PickTarget::Kind::None: break;
            }
        }
        const auto held = api::core(model_->session()).document().document;
        std::set<std::string> seen;
        for (QTreeWidgetItem* it : tree_->treeWidget()->selectedItems()) {
            const QString k = it->data(0, FeatureTreeRole::KindRole).toString();
            const std::string id = it->data(0, FeatureTreeRole::IdRole).toString().toStdString();
            if (!seen.insert(k.toStdString() + "\n" + id).second) continue;
            if (k == "feature") {
                const auto f = held->active().find(id);
                const bool isPlane = f && f->type() == doc::FeatureType::Plane && view_->selection().count({PickTarget::Kind::Plane, {}, id});
                if (!isPlane) n.push_back({f && f->sketchData() ? SelectedKind::Sketch : SelectedKind::Feature, 1});
            } else if (k == "instance") n.push_back({SelectedKind::Instance, 1});
            else if (k == "mate") n.push_back({SelectedKind::Mate, 1});
            else if (k == "section") n.push_back({SelectedKind::Section, 1});
            else if (k == "annotation") n.push_back({SelectedKind::Annotation, 1});
            else if (k == "instancePattern") n.push_back({SelectedKind::InstancePattern, 1});
        }
    }
    const QString t = selectedStatusText(n);
    if (statusSelected_->text() != t) statusSelected_->setText(t);
}

void MainWindow::updateCursorCoords(const std::optional<QPointF>& viewPos) {
    if (!statusCoords_) return;
    QString t;
    const auto st = mode_ == Mode::Sketch && sketch_ ? sketch_->state() : std::nullopt;
    if (st && viewPos) {
        const QVector3D dir = view_->camera().direction.normalized();
        const double c = double(dir.x()) * st->frame.normal.x() + double(dir.y()) * st->frame.normal.y() + double(dir.z()) * st->frame.normal.z();
        if (viewAlongNormal(c))
            if (const auto at = sketch_->toLocal(*viewPos)) {
                const std::string name = api::core(model_->session()).document().document->lengthUnit();
                double factor = 1.0;
                for (expr::LengthUnit u : {expr::LengthUnit::mm, expr::LengthUnit::cm, expr::LengthUnit::m, expr::LengthUnit::in, expr::LengthUnit::ft})
                    if (name == expr::lengthUnitName(u)) factor = expr::lengthFactor(u);
                t = cursorCoordsText(at->x(), at->y(), factor);
            }
    }
    if (statusCoords_->text() != t) statusCoords_->setText(t);
}

void MainWindow::dofClicked() {
    const auto st = mode_ == Mode::Sketch ? sketch_->state() : std::nullopt;
    if (!st) return;
    switch (st->result.status) {
        case sketch::SketchStatus::Conflict:
        case sketch::SketchStatus::OverConstrainedRedundant:
            conflictPanel_->openFromIndicator(st, sketch_->feature());
            break;
        case sketch::SketchStatus::NotConverged:
        case sketch::SketchStatus::Error:
            if (!st->result.messages.empty())
                feedback_->fail(st->result.messages.front());
            break;
        default: break;
    }
}

void MainWindow::updateConflictPanel() {
    conflictPanel_->refresh(mode_ == Mode::Sketch ? sketch_->state() : std::nullopt, sketch_->feature());
}

void MainWindow::placeOverlays() {
    const ModeLayout l = modeLayout(mode_, dynamic_cast<RevolvePanel*>(panel_) != nullptr);
    confirmOk_->setVisible(l.confirmOk);
    confirmCancel_->setVisible(l.confirmCancel);
    QToolButton* normal = buttons_["normalTo"];
    normal->setVisible(mode_ == Mode::Sketch);
    const int x = view_->width() - CONFIRM_CORNER_MARGIN_PX - CONFIRM_CORNER_BTN_PX;
    if (!l.confirmCancel) confirmOk_->move(x, CONFIRM_CORNER_MARGIN_PX);
    else {
        confirmCancel_->move(x, CONFIRM_CORNER_MARGIN_PX);
        confirmOk_->move(x - CONFIRM_CORNER_BTN_PX - 4, CONFIRM_CORNER_MARGIN_PX);
    }
    normal->move(confirmOk_->x() - CONFIRM_CORNER_BTN_PX - 4, CONFIRM_CORNER_MARGIN_PX);
    if (exitIsolation_) {
        exitIsolation_->setVisible(!isolated_.empty());
        exitIsolation_->adjustSize();
        exitIsolation_->move(CONFIRM_CORNER_MARGIN_PX, CONFIRM_CORNER_MARGIN_PX);
    }
    toasts_->relayout();
    if (busy_) busy_->relayout();
}

void MainWindow::standardViewFit(StandardView v) {
    Camera c = view_->targetCamera();
    c.setStandard(v);
    view_->animateTo(view_->fitted(c));
}

void MainWindow::showSpaceViewMenu(const QPoint& globalPos) {
    if (drawingActive() || !view_->isVisible()) return;
    for (int i = 1; i <= 8; ++i) {
        const QString src = i <= 7 ? QString("actionMenuView%1").arg(i) : QString("actionNormalTo");
        auto* item = viewSpaceMenu_->findChild<QAction*>(i <= 7 ? QString("spaceView%1").arg(i) : QString("spaceNormalTo"));
        auto* w = findChild<QAction*>(src);
        if (!item || !w) continue;
        item->setText(QString("&%1 %2").arg(i).arg(w->text()));
        item->setEnabled(w->isEnabled());
    }
    if (auto* a = viewSpaceMenu_->findChild<QAction*>("spaceIsolate")) a->setEnabled(!viewIsolationSet().empty());
    if (auto* a = viewSpaceMenu_->findChild<QAction*>("spaceExitIsolation")) a->setEnabled(!isolated_.empty());
    viewSpaceMenu_->popup(globalPos);
}

void MainWindow::openSidePanel(QWidget* panel, int minWidth) {
    if (!split_ || !panel) return;
    const int i = split_->indexOf(panel), from = split_->indexOf(center_);
    if (i < 0 || from < 0 || split_->width() <= 0) return;
    const QList<int> cur = split_->sizes();
    const std::vector<int> want = openPanelSizes(std::vector<int>(cur.begin(), cur.end()), size_t(i), minWidth, size_t(from));
    if (QList<int>(want.begin(), want.end()) != cur) split_->setSizes(QList<int>(want.begin(), want.end()));
}

void MainWindow::resizeEvent(QResizeEvent* e) {
    QMainWindow::resizeEvent(e);
    placeOverlays();
}

void MainWindow::showToast(const QString& t, bool error, std::vector<ToastAction> actions) {
    toasts_->post(t, error, std::move(actions), toastLapseOf(t), toastState());
}

void MainWindow::showToast(const QString& t, ToastKind kind, std::vector<ToastAction> actions, const QString& title) {
    toasts_->post(t, kind, std::move(actions), title, toastLapseOf(t), toastState());
}

ToastState MainWindow::toastState() const {
    ToastState s;
    auto& ses = model_->session();
    s.sketchOpen = api::core(ses).editContext().sketch.has_value();
    if (const auto d = api::core(ses).document().document) s.active = d->active().id();
    s.revision = api::core(ses).revision();
    s.mode = int(mode_);
    s.hasPath = api::core(ses).path().has_value();
    return s;
}

QStringList MainWindow::toasts() const { return toasts_->texts(); }
QStringList MainWindow::toastHistory() const { return toasts_->history(); }
std::vector<ToastView> MainWindow::toastViews() const { return toasts_->shown(); }

SceneRequest MainWindow::sceneRequest() const {
    SceneRequest r;
    r.textured = view_->displayStyle() == DisplayStyle::Textured;
    if (mode_ == Mode::Sketch) {
        r.mode = SceneRequest::Mode::Sketch;
        r.sketch = sketch_->feature();
    } else if (mode_ == Mode::FeatureEdit) {
        r.mode = SceneRequest::Mode::FeatureEdit;
        r.editing = panel_->access()->editing();
        r.operation = panel_->operation();
        if (previewValid_ && !previewId_.isEmpty()) r.preview = previewId_.toStdString();
        if (const auto* pp = dynamic_cast<const PatternPanel*>(panel_)) r.previewPickable = !pp->isMirror();
    } else if (mode_ == Mode::Repair && !repair_->feature().empty() &&
               !api::core(model_->session()).document().document->active().isAssembly() &&
               api::core(model_->session()).document().document->active().indexOf(repair_->feature()) >= 0) {
        r.mode = SceneRequest::Mode::FeatureEdit;
        r.editing = repair_->feature();
    }
    r.profilesPanel = mode_ == Mode::FeatureEdit && panel_ && panel_->picksRegions();
    if (r.profilesPanel) r.panelSketch = panel_->access()->sketch();
    r.mmPerPx = view_->camera().mmPerPx();
    if (auto pr = model_->result()) r.revision = pr->revision;
    r.highlight = highlight_;
    r.partPlanes = mode_ == Mode::Mate;
    if (mode_ == Mode::Mate)
        for (const auto& ref : mate_->refs())
            if (ref.find("/axis(") != std::string::npos || ref.find("/center(") != std::string::npos || ref.find("/apex(") != std::string::npos)
                r.derivedRefs.push_back(ref);
    if (!dragInstance_.empty()) {
        r.dragMotions = dragSolved_;
        if (!r.dragMotions.count(dragInstance_)) r.dragMotions[dragInstance_] = dragMotion_;
        if (auto a = api_assembly::of(model_->session()).assembly()) {
            const auto held = api::core(model_->session()).document().document;
            if (held->active().isAssembly()) r.stretch = app_assembly::flexStretch(held->active(), *a, r.dragMotions);
        }
    } else if (!pullInstance_.empty() || !pullGroup0_.empty()) {
        r.dragMotions = dragSolved_;
    } else if (!committedMotions_.empty()) {
        r.dragMotions = committedMotions_;
    } else if (!motionShown_.empty()) {
        r.dragMotions = motionShown_;
    } else if (mode_ == Mode::Mate && !matePreview_.empty()) {
        r.dragMotions = matePreview_;
    } else if (!explodeShown_.empty()) {
        r.dragMotions = explodeShown_;
    }
    if (!r.dragMotions.empty())
        if (const auto a = api_assembly::of(model_->session()).assembly(); a && a->exploded)
            for (const auto& [f, att] : a->explodedFollow) {
                const auto it = r.dragMotions.find(att);
                const auto* ae = a->find(att);
                const auto* fe = a->find(f);
                if (r.dragMotions.count(f) || it == r.dragMotions.end() || !ae || !fe) continue;
                r.dragMotions[f] = it->second * regen::Motion3{ae->world.R.transpose(), -(ae->world.R.transpose() * ae->world.t)} * fe->world;
            }
    r.sections = shownSections();
    r.shownSketches = tree_->shownSketches();
    if (!hoverSketch_.empty() && std::find(r.shownSketches->begin(), r.shownSketches->end(), hoverSketch_) == r.shownSketches->end())
        r.shownSketches->push_back(hoverSketch_);
    r.shownBases = tree_->shownBases();
    r.unfolded = showsFlat();
    return r;
}

bool MainWindow::showsFlat() const {
    if (mode_ == Mode::Part) return unfolded();
    if (mode_ != Mode::Sketch) return false;
    const auto& ec = api::core(model_->session()).editContext();
    return ec.sketch && sketchOnFlat(*api::core(model_->session()).document().document, *ec.sketch);
}

void MainWindow::rebuildScene() {
    if (scenePending()) {
        sceneAgain_ = true;
        return;
    }
    const BusyScope busy;
    auto pr = model_->result();
    if (!pr) {
        sectionsPending_ = false;
        return;
    }
    sceneMmPerPx_ = view_->camera().mmPerPx();
    updateSketchPicks();
    auto request = sceneRequest();
    if (!sceneMirror_) sceneMirror_ = api::core(model_->session()).mirror();
    else api::core(*sceneMirror_).mirrorOf(model_->session());
    sceneAgain_ = false;
    sceneTask_ = app_widgets::createBusyTask([this, request] {
                                                const auto colors = themeReading();
                                                sceneBuilt_ = buildScene(*sceneMirror_, request);
                                            }, "sceneBuild",
                                            api_net::UI_BLOCK_LIMIT_MS, this, [this, pr] {
                                                applyScene(std::move(sceneBuilt_), pr);
                                                if (sceneAgain_) rebuildScene();
                                            });
    if (sceneTask_->ended()) applyScene(std::move(sceneBuilt_), pr);
}

void MainWindow::applyScene(SceneContent scene, const api::PartResultPtr& pr) {
    const BusyScope busy;
    sectionsPending_ = scene.sectionsPending;
    if (sectionsPending_) sectionsPollTimer_.start();
    view_->setPlaneHalf(scene.planeHalf);
    const bool allRefs = mode_ == Mode::FeatureEdit && (dynamic_cast<RefGeomPanel*>(panel_) != nullptr || dynamic_cast<PatternPanel*>(panel_) != nullptr);
    if (!allRefs) {
        const auto& hidden = tree_->hiddenRefs();
        auto isHidden = [&](const auto& x) { return hidden.count(x.id) > 0; };
        scene.refAxes.erase(std::remove_if(scene.refAxes.begin(), scene.refAxes.end(), isHidden), scene.refAxes.end());
        scene.refPoints.erase(std::remove_if(scene.refPoints.begin(), scene.refPoints.end(), isHidden), scene.refPoints.end());
        auto& na = scene.nested.axes;
        na.erase(std::remove_if(na.begin(), na.end(), isHidden), na.end());
    }
    view_->setReferenceGeometry(std::move(scene.refPlanes), std::move(scene.refAxes), allRefs);
    view_->setNestedReference(std::move(scene.nested));
    view_->setCsys(std::move(scene.csys));
    view_->setRefPoints(std::move(scene.refPoints));
    view_->setParamCurves(std::move(scene.curves));
    view_->setForceLabels(forcesAction_ && forcesAction_->isChecked() && pr && pr->assembly ? forceLabels(*pr->assembly)
                                                                                         : std::vector<DrawForceLabel>{});
    if (elasticTable_ && elasticTable_->widget()->isVisible()) elasticTable_->refresh();
    if (scene.failedFaces > 0 && partialTessWarnedRevision_ != pr->revision) {
        partialTessWarnedRevision_ = pr->revision;
        showToast(errorText(Error("KERNEL_TESSELLATION_PARTIAL").with("actual", double(scene.failedFaces))), ToastKind::Warning);
    }
    pruneIsolation(pr);
    isolateScene(scene, isolated_);
    if (cam_ && cam_->active()) scene.bodies = cam_->bodies();
    if (mode_ == Mode::Repair)
        for (auto& g : repairGhosts()) scene.bodies.push_back(std::move(g));
    if (mode_ == Mode::Mold && !draftColors_.empty()) overlayFaceColors(scene, draftColors_);
    if (study_ && !study_->resultBodies().empty()) scene.bodies = study_->resultBodies();
    view_->setBodies(std::move(scene.bodies));
    faceWeldLines_ = std::move(scene.weldLines);
    updateWeldLines();
    if (mode_ == Mode::Interference && clearanceShown_)
        if (const int row = clearanceList_->currentRow(); row >= 0 && row < int(clearances_.size())) {
            const auto& x = clearances_[size_t(row)];
            DrawOverlap line;
            line.lines.push_back({QVector3D(float(x.pa.x()), float(x.pa.y()), float(x.pa.z())), QVector3D(float(x.pb.x()), float(x.pb.y()), float(x.pb.z()))});
            scene.overlaps.push_back(std::move(line));
        }
    view_->setSheetOverlaps(std::move(scene.overlaps));
    sceneRevision_ = pr->revision;
    updateRegions();
    if (pr->revision == api::core(model_->session()).revision()) dropGoneFromViewSelection();
}

void MainWindow::isolate(std::set<std::string> set) {
    if (set.empty()) return;
    isolated_ = std::move(set);
    isolatedElement_ = api::core(model_->session()).activeElement();
    placeOverlays();
    rebuildScene();
}

void MainWindow::exitIsolation() {
    if (isolated_.empty()) return;
    isolated_.clear();
    isolatedElement_.clear();
    placeOverlays();
    rebuildScene();
}

std::set<std::string> MainWindow::viewIsolationSet() const {
    std::set<std::string> out;
    const auto d = api::core(model_->session()).document().document;
    const bool assembly = d && d->active().isAssembly();
    for (const auto& t : view_->selection()) {
        if (assembly && isInstanceLevel(t)) {
            out.insert(t.body);
        } else if (t.kind == PickTarget::Kind::Face || t.kind == PickTarget::Kind::Edge || t.kind == PickTarget::Kind::Vertex) {
            if (t.body.empty()) continue;
            if (!assembly) out.insert(t.body);
            else if (const auto sl = t.body.rfind('/'); sl != std::string::npos) out.insert(t.body.substr(0, sl));
        }
    }
    return out;
}

void MainWindow::pruneIsolation(const api::PartResultPtr& pr) {
    if (isolated_.empty()) return;
    auto& s = model_->session();
    if (api::core(s).activeElement() != isolatedElement_) {
        isolated_.clear();
        isolatedElement_.clear();
        placeOverlays();
        return;
    }
    const auto d = api::core(s).document().document;
    std::set<std::string> kept;
    if (d->active().isAssembly()) {
        const auto a = api_assembly::of(s).assembly();
        for (const auto& x : isolated_)
            if (a && a->find(x)) kept.insert(x);
    } else if (pr && pr->final) {
        for (const auto& x : isolated_)
            for (const auto& b : pr->final->bodies)
                if (b.id == x) kept.insert(x);
    } else {
        kept = isolated_;
    }
    if (kept.size() == isolated_.size()) return;
    isolated_ = std::move(kept);
    if (isolated_.empty()) isolatedElement_.clear();
    placeOverlays();
}

std::string MainWindow::treeRowOfView(const PickTarget& t) const {
    const auto d = api::core(model_->session()).document().document;
    const auto pr = model_->result();
    const regen::PartState* fin = pr && pr->final ? pr->final.get() : nullptr;
    TreeRowSource src;
    src.element = &d->active();
    src.faceBase = [fin](const std::string& body, const std::string& face) -> std::string {
        if (fin)
            for (const auto& fc : fin->names.faces)
                if (fc.full == face && fin->bodies.at(size_t(fc.body)).id == body) return fc.base;
        return {};
    };
    src.edgeFaceBases = [fin](const std::string& body, const std::string& edge) -> std::pair<std::string, std::string> {
        if (fin)
            for (const auto& e : fin->names.edges)
                if (e.full == edge && fin->bodies.at(size_t(e.body)).id == body)
                    return {fin->names.faces.at(size_t(e.f1)).base, fin->names.faces.at(size_t(e.f2)).base};
        return {};
    };
    src.hasRow = [this](const std::string& id) { return tree_->itemById(id) != nullptr; };
    return treeRowOf(t, src);
}

void MainWindow::syncHoverFeature() {
    tree_->setHoverFeature(mode_ == Mode::Part ? treeRowOfView(view_->hover()) : std::string());
}

void MainWindow::syncDevelopPicks() {
    if (!develop_ || !develop_->dialog()->isVisible() || !develop_->picksInView()) return;
    std::vector<std::string> faces;
    std::string seam;
    for (const auto& t : view_->selectionOrder()) {
        if (t.kind == PickTarget::Kind::Face) faces.push_back(t.name);
        if (t.kind == PickTarget::Kind::Edge || t.kind == PickTarget::Kind::Vertex) seam = t.name;
    }
    develop_->setPickedFaces(faces);
    develop_->setPickedSeam(seam);
}

void MainWindow::syncFaceFeature() {
    std::string row;
    if (mode_ == Mode::Part)
        for (const auto& t : view_->selectionOrder()) {
            if (treeMirrored(t)) {
                if (QTreeWidgetItem* it = tree_->itemById(t.name)) {
                    for (auto* p = it->parent(); p; p = p->parent()) p->setExpanded(true);
                    tree_->treeWidget()->scrollToItem(it);
                }
                continue;
            }
            if (row = treeRowOfView(t); !row.empty()) break;
        }
    tree_->setFaceFeature(row);
}

void MainWindow::treeFeatureHovered(const std::string& id0, const QString& kind0) {
    const TreeHighlight shown = treeHighlightOf(id0, kind0, treePinned_);
    const std::string& id = shown.id;
    const QString& kind = shown.kind;
    std::set<PickTarget> targets;
    std::vector<std::vector<QVector3D>> lines;
    std::string sketch;
    const auto f = id.empty() || !kind.isEmpty() ? nullptr : api::core(model_->session()).document().document->active().find(id);
    if (kind == "partPlane" || kind == "partAxis" || kind == "partOrigin") {
        const auto [path, name] = splitPartConstructionId(id);
        const PickTarget::Kind k = kind == "partPlane" ? PickTarget::Kind::Plane : kind == "partAxis" ? PickTarget::Kind::Axis : PickTarget::Kind::Origin;
        if (!path.empty()) targets.insert({k, path, name});
    } else if (id == "origin") targets.insert({PickTarget::Kind::Origin, {}, "origin"});
    else if (csysPartOf(id)) targets.insert(*pickTargetOf(id));
    else if (id.rfind("axis:", 0) == 0 || (f && f->type() == doc::FeatureType::Axis)) targets.insert({PickTarget::Kind::Axis, {}, id});
    else if (id.rfind("plane:", 0) == 0 || (f && f->type() == doc::FeatureType::Plane)) targets.insert({PickTarget::Kind::Plane, {}, id});
    else if (f && f->sketchData()) {
        if (!(mode_ == Mode::Sketch && sketch_ && sketch_->feature() == id)) sketch = id;
    } else if (f) {
        targets = featureGeometry(id);
    } else if (!id.empty()) {
        switch (treeRowHighlightOf(kind)) {
            case TreeRowHighlight::InstanceFaces: targets = instanceFaces(*view_, id); break;
            case TreeRowHighlight::MateRefs: {
                const auto held = api::core(model_->session()).document().document;
                for (const auto& m : held->active().mates())
                    if (m.id() == id)
                        for (const auto& r : m.refs())
                            if (auto t = pickTargetOfRef(r)) targets.insert(*t);
                break;
            }
            case TreeRowHighlight::Weld: targets.insert({PickTarget::Kind::Weld, {}, id}); break;
            case TreeRowHighlight::SectionPlane: lines = sectionOutline(id); break;
            default: break;
        }
    }
    view_->setTreeHover(targets);
    if (!sketch.empty()) lines = sketchWorldPolylines(model_->session(), sketch);
    view_->setTreeHoverLines(std::move(lines));
    if (sketch != hoverSketch_) {
        hoverSketch_ = sketch;
        updateRegions();
    }
    treePlace_.clear();
    if (f && shown.messages)
        if (const auto pr = model_->result()) {
            auto it = pr->featureStatus.find(id);
            if (it != pr->featureStatus.end() &&
                (it->second.status == regen::FeatureStatus::Error || it->second.status == regen::FeatureStatus::Warning)) {
                const api::ErrorPlace pl = api_features::of(model_->session()).errorPlaceOf(id);
                for (const auto& m : it->second.messages)
                    for (auto& l : errorLines(m.e, pl)) treePlace_.push_back(std::move(l));
            }
        }
    if (shown.messages && kind == "mate")
        if (const auto a = api_assembly::of(model_->session()).assembly())
            if (const auto* ms = a->mate(id); ms && (ms->error || ms->warning)) {
                const auto held = api::core(model_->session()).document().document;
                for (const auto& m : held->active().mates())
                    if (m.id() == id)
                        for (const auto& r : m.refs())
                            if (const auto t = pickTargetOfRef(r))
                                for (auto& l : view_->targetPlaceLines(*t)) treePlace_.push_back(std::move(l));
            }
    updateSheetErrorPlace(shown.messages && (kind == "view" || kind == "dimension") ? id : std::string(), kind);
    updateErrorPlaces();
}

std::vector<std::vector<QVector3D>> MainWindow::errorLines(const Error& e, const api::ErrorPlace& place) const {
    std::vector<std::vector<QVector3D>> out;
    for (const auto& l : api_features::of(model_->session()).errorPlace(e, place)) {
        std::vector<QVector3D> q;
        q.reserve(l.size());
        for (const auto& p : l) q.emplace_back(float(p.x()), float(p.y()), float(p.z()));
        out.push_back(std::move(q));
    }
    return out;
}

void MainWindow::updateErrorPlaces() {
    std::vector<DrawErrorPlace> all = toasts_ ? toasts_->places() : std::vector<DrawErrorPlace>{};
    if (mode_ == Mode::FeatureEdit && panel_ && panel_->access()->messageShown() && !previewPlace_.empty())
        all.push_back({previewPlace_, panel_->messageHovered()});
    if (!treePlace_.empty()) all.push_back({treePlace_, true});
    if (view_) view_->setErrorPlaces(std::move(all));
}

std::set<PickTarget> MainWindow::featureGeometry(const std::string& id) const {
    std::set<PickTarget> targets;
    auto pr = model_->result();
    if (!pr || !pr->final || id.empty()) return targets;
    const std::string key = id + ".";
    auto own = [&](const std::string& full) {
        for (size_t p = full.find(key); p != std::string::npos; p = full.find(key, p + 1))
            if (p == 0 || !std::isalnum(static_cast<unsigned char>(full[p - 1]))) return true;
        return false;
    };
    const auto& names = pr->final->names;
    for (const auto& fc : names.faces)
        if (own(fc.base)) targets.insert({PickTarget::Kind::Face, pr->final->bodies.at(size_t(fc.body)).id, fc.full});
    for (const auto& e : names.edges) {
        const auto& a = names.faces.at(size_t(e.f1));
        const auto& b = names.faces.at(size_t(e.f2));
        if (own(a.base) && own(b.base)) targets.insert({PickTarget::Kind::Edge, pr->final->bodies.at(size_t(e.body)).id, e.full});
    }
    return targets;
}

std::vector<std::vector<QVector3D>> MainWindow::sectionOutline(const std::string& id) const {
    std::vector<std::vector<QVector3D>> out;
    const auto& s = model_->session();
    for (const auto& si : api_sections::of(s).sections()) {
        if (si.id != id) continue;
        if (const auto pl = api_sections::of(s).sectionPlane(si.def, api::StateRef::final())) {
            BBox3 all;
            all.setEmpty();
            if (auto infos = api_geometry::of(s).bodies(api::StateRef::final()))
                for (const auto& b : *infos) all.extend(b.bbox);
            const Point2 c = pl->toLocal(all.isEmpty() ? Point3::Zero() : Point3(all.center()));
            const double h = view_->planeHalf();
            std::vector<QVector3D> sq;
            for (const auto& [u, v] : {std::pair{-1.0, -1.0}, {1.0, -1.0}, {1.0, 1.0}, {-1.0, 1.0}, {-1.0, -1.0}}) {
                const Point3 p = pl->toWorld(Point2(c.x() + u * h, c.y() + v * h));
                sq.emplace_back(float(p.x()), float(p.y()), float(p.z()));
            }
            out.push_back(std::move(sq));
        }
        if (const std::string sk = si.def.value("sketch", std::string()); !sk.empty())
            for (auto& l : sketchWorldPolylines(s, sk)) out.push_back(std::move(l));
    }
    return out;
}

void MainWindow::updateRegions() {
    const SceneRequest req = sceneRequest();
    view_->setRegions(sceneRegions(model_->session(), req), req.profilesPanel);
    if (req.profilesPanel) {
        std::set<PickTarget> sel;
        for (const auto& t : view_->selection())
            if (t.kind != PickTarget::Kind::Region) sel.insert(t);
        if (panel_->regions())
            for (const auto& rid : *panel_->regions()) sel.insert({PickTarget::Kind::Region, panel_->access()->sketch(), rid});
        view_->setSelection(sel);
    }
}

bool MainWindow::confirmDiscard() {
    if (!api::core(model_->session()).document().modified) return true;
    const auto p = api::core(model_->session()).path();
    const QString name = p ? QFileInfo(QString::fromStdString(*p)).fileName() : QString(txt("ui.main.untitled"));
    QMessageBox box(QMessageBox::Question, "construe", text("ui.file.unsaved.question", {{"file", name}}),
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    box.button(QMessageBox::Save)->setText(txt("ui.common.save"));
    box.button(QMessageBox::Discard)->setText(txt("ui.main.donTSave"));
    box.button(QMessageBox::Cancel)->setText(txt("ui.common.cancel"));
    box.setDefaultButton(QMessageBox::Save);
    const int r = box.exec();
    if (r == QMessageBox::Cancel) return false;
    if (r == QMessageBox::Save) return cmdSave() && waitSaved();
    return true;
}

void MainWindow::cmdNew() {
    if (!modeTraits(mode_).documentCommands) return;
    if (!confirmDiscard()) return;
    sketch_->close();
    setMode(Mode::Part);
    api::core(model_->session()).newDocument(effectiveLengthUnit(*appSettings_).toStdString());
    tree_->resetViewState();
    resetSelectionForNewDocument();
    dropRecovery();
    newVersionsFolder_.clear();
    Camera c = view_->camera();
    c.setStandard(StandardView::Iso);
    view_->setCamera(c);
    view_->fitAll();
}

void MainWindow::cmdOpen() {
    if (!modeTraits(mode_).documentCommands) return;
    if (!confirmDiscard()) return;
    QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
    const QString path = QFileDialog::getOpenFileName(this, txt("ui.common.open"), {}, txt("ui.main.documentsConstrueFcstdConstrueDocument"),
                                                      nullptr, opt);
    if (path.isEmpty()) return;
    requestOpen(path, false);
}

void MainWindow::requestOpen(const QString& path, bool ask) {
    if (MainWindow* open = windowFor(path); open && open != this) {
        bringToFront(open);
        return;
    }
    switch (openKindOf(path)) {
        case OpenKind::Unknown: showToast(text("ui.file.unknownType", {{"file", QFileInfo(path).fileName()}}), true); return;
        case OpenKind::ImportSolid:
        case OpenKind::ImportMesh:
            if (mode_ != Mode::Part) return;
            beginImport(path, openKindOf(path) == OpenKind::ImportMesh);
            return;
        case OpenKind::Document:
        case OpenKind::Fcstd:
            if (!modeTraits(mode_).documentCommands) return;
            if (ask && !confirmDiscard()) return;
            openPath(path);
            return;
    }
}

void MainWindow::dragEnterEvent(QDragEnterEvent* e) {
    for (const QUrl& u : e->mimeData()->urls())
        if (u.isLocalFile()) {
            e->acceptProposedAction();
            return;
        }
}

void MainWindow::dropEvent(QDropEvent* e) {
    for (const QUrl& u : e->mimeData()->urls())
        if (u.isLocalFile()) {
            e->acceptProposedAction();
            const QString path = u.toLocalFile();
            QTimer::singleShot(0, this, [this, path] { requestOpen(path, true); });
            return;
        }
}

void MainWindow::openPath(const QString& path) {
    if (path.endsWith(".fcstd", Qt::CaseInsensitive)) return openFcstdPath(path);
    if (isAutosaveVersion(versionsDir(), path)) {
        std::optional<std::string> linksFrom;
        if (const auto original = versionOriginal(versionsDir(), path)) linksFrom = original->toStdString();
        auto s = api::core(model_->session()).openRecovery(path.toStdString(), std::nullopt, linksFrom);
        if (!s) {
            feedback_->fail(s.error(), FailDetails().onFile(path).titled(QFileInfo(path).fileName()));
            return;
        }
        dropRecovery();
        newVersionsFolder_.clear();
        tree_->resetViewState();
        resetSelectionForNewDocument();
        sketch_->close();
        setMode(Mode::Part);
        view_->fitAll();
        updateTitle();
        return;
    }
    if (auto s = openDocumentFile(path); !s) {
        feedback_->fail(s.error(), FailDetails().onFile(path).titled(QFileInfo(path).fileName()));
        if (!dataDir_.isEmpty() && s.error().code == "IO_READ") saveRecent(dataDir_, removeRecent(loadRecent(dataDir_), path));
    }
}

Status MainWindow::openDocumentFile(const QString& path) {
    auto s = api::core(model_->session()).openDocument(path.toStdString());
    if (!s) return s;
    tree_->resetViewState();
    resetSelectionForNewDocument();
    noteFileUsed(path);
    newVersionsFolder_.clear();
    if (!dataDir_.isEmpty())
        touchVersions(versionsDir(), versionsFolderForPath(path), path, QDateTime::currentDateTime());
    logSession(LogLevel::Info, "file opened: " + QDir::toNativeSeparators(path));
    sketch_->close();
    setMode(Mode::Part);
    view_->fitAll();
    if (const auto& renamed = api::core(model_->session()).renamedOnOpen(); !renamed.empty()) {
        QStringList names;
        for (const auto& [from, to] : renamed) names << QString::fromStdString(from) + " → " + QString::fromStdString(to);
        showToast(text("ui.variable.renamedOnOpen", {{"names", names.join(", ")}}), ToastKind::Info, {}, QFileInfo(path).fileName());
    }
    return okStatus();
}

void MainWindow::openFromCommandLine(const QStringList& arguments) {
    const QString path = commandLineDocument(arguments);
    if (!path.isEmpty()) requestOpen(path, false);
}

void MainWindow::openFromSystem(const QString& path) {
    if (!testMode_) bringToFront(this);
    requestOpen(path, true);
}

void MainWindow::noteFileUsed(const QString& path) {
    dropRecovery();
    if (dataDir_.isEmpty()) return;
    saveRecent(dataDir_, addRecent(loadRecent(dataDir_), path));
}

void MainWindow::dropRecovery() {
    if (dataDir_.isEmpty()) return;
    removeRecovery(dataDir_, QCoreApplication::applicationPid(), recoveryWindow_);
    autosavedRevision_ = 0;
}

void MainWindow::rebuildRecentMenu() {
    recentMenu_->clear();
    const QStringList list = dataDir_.isEmpty() ? QStringList() : loadRecent(dataDir_);
    if (list.isEmpty()) {
        QAction* none = recentMenu_->addAction(text("ui.recent.empty"));
        none->setObjectName("recentEmpty");
        none->setEnabled(false);
        none->setMenuRole(QAction::NoRole);
        return;
    }
    for (int i = 0; i < list.size(); ++i) {
        const QString p = list[i];
        QAction* a = recentMenu_->addAction(QFileInfo(p).fileName(), this, [this, p] {
            requestOpen(p, true);
        });
        a->setObjectName(QString("recent_%1").arg(i));
        a->setMenuRole(QAction::NoRole);
        a->setToolTip(p);
        if (ribbon_) a->setEnabled(commandEnabled(a->objectName()));
    }
}

void MainWindow::autosaveNow() {
    if (dataDir_.isEmpty()) return;
    const auto info = api::core(model_->session()).document();
    if (!info.modified) return;
    if (property(AGENT_OPENED).toBool() && !property(PERSON_ACTED).toBool()) return;
    if (info.revision == autosavedRevision_) return;
    const auto path = api::core(model_->session()).path();
    const std::optional<QString> original = path ? std::optional<QString>(QString::fromStdString(*path)) : std::nullopt;
    const QDateTime now = QDateTime::currentDateTime();
    const QByteArray textNow = QByteArray::fromStdString(api::core(model_->session()).documentText());
    if (writeRecovery(dataDir_, QCoreApplication::applicationPid(), recoveryWindow_, textNow, original, now)) autosavedRevision_ = info.revision;
    QString folder, base = "untitled";
    if (original) {
        folder = versionsFolderForPath(*original);
        base = QFileInfo(*original).completeBaseName();
    } else {
        if (newVersionsFolder_.isEmpty()) newVersionsFolder_ = versionsFolderForNew(versionsDir(), now);
        folder = newVersionsFolder_;
    }
    if (writeVersion(versionsDir(), folder, base, textNow, original, now, appSettings_->autosaveVersions()).isEmpty())
        logSession(LogLevel::Warning, "autosave version not written: " + QDir::toNativeSeparators(versionsDir() + "/" + folder));
}

void MainWindow::pruneOldVersions() {
    if (dataDir_.isEmpty()) return;
    for (const QString& f : removeStaleVersions(versionsDir(), QDateTime::currentDateTime(), VERSIONS_KEEP_DAYS))
        logSession(LogLevel::Info, "autosave versions removed (unused " + QString::number(VERSIONS_KEEP_DAYS) + " days): " + f);
}

void MainWindow::checkCrashReport() {
    reportWindow_->openFailureReport(dataDir_.toStdString());
}

void MainWindow::autoCheckUpdates() {
    updateWindow_->checkIfDue(*appSettings_);
}

void MainWindow::cmdCheckUpdates() {
    updateWindow_->checkNow(*appSettings_);
}

void MainWindow::installUpdate(const QString& path) {
    finishUpdate(app_service::installAction().value_or(app_service::UpdateAction::RunInstaller), path);
}

void MainWindow::finishUpdate(app_service::UpdateAction action, const QString& path) {
    std::vector<QPointer<MainWindow>> all{this};
    for (QWidget* t : QApplication::topLevelWidgets())
        if (auto* w = qobject_cast<MainWindow*>(t); w && w != this && w->isVisible()) all.emplace_back(w);
    for (const auto& w : all) {
        if (!w) continue;
        if (w != this) {
            w->raise();
            w->activateWindow();
        }
        if (!w->confirmDiscard()) {
            updateWindow_->installNotStarted(text("ui.update.installCancelled").toStdString());
            return;
        }
    }
    const QString shown = QDir::toNativeSeparators(path);
    switch (app_service::runUpdateAction(action, path.toStdString())) {
        case app_service::LaunchResult::Unsupported:
            updateWindow_->installNotStarted(text("ui.update.windowsOnly", {{"path", shown}}).toStdString());
            return;
        case app_service::LaunchResult::Failed:
            updateWindow_->installNotStarted(
                text(action == app_service::UpdateAction::OpenDiskImage ? "ui.update.openFailed" : "ui.update.launchFailed", {{"path", shown}})
                    .toStdString());
            return;
        case app_service::LaunchResult::Launched: break;
    }
    if (testMode_) {
        updateExitRequested_ = true;
        return;
    }
    for (const auto& w : all) {
        if (!w) continue;
        w->closeConfirmed_ = true;
        if (!w->close()) w->closeConfirmed_ = false;
    }
}

void MainWindow::checkRecovery() {
    if (dataDir_.isEmpty()) return;
    const qint64 own = QCoreApplication::applicationPid();
    const std::vector<Recovery> copies = findRecoveries(dataDir_, own);
    if (copies.empty()) return;
    const QString dir = dataDir_;
    auto restoreOf = [this, dir, own](qint64 pid, int window) {
        for (const Recovery& r : findRecoveries(dir, own))
            if (r.pid == pid && r.window == window) {
                restoreRecovery(r);
                return;
            }
    };
    std::vector<ToastAction> actions;
    if (copies.size() == 1) {
        const Recovery& rec = copies.front();
        const QString file = rec.original ? QFileInfo(*rec.original).fileName() : text("ui.recovery.newDocument");
        const qint64 pid = rec.pid;
        const int window = rec.window;
        actions.push_back({txt("ui.main.restore"), [restoreOf, pid, window] { restoreOf(pid, window); }});
        actions.push_back({txt("ui.common.delete"), [dir, pid, window] { removeRecovery(dir, pid, window); }});
        showToast(text("ui.recovery.found", {{"file", file}, {"time", rec.savedAt.toString("dd.MM.yyyy HH:mm")}}), ToastKind::Info,
                  std::move(actions));
        return;
    }
    actions.push_back({txt("ui.recovery.show"), [this, dir, own, restoreOf] {
                           auto* list = app_service::createRecoveryListWindow(this);
                           const QDateTime now = QDateTime::currentDateTime();
                           for (const Recovery& r : findRecoveries(dir, own)) {
                               app_service::RecoveryEntry e;
                               e.document = (r.original ? QFileInfo(*r.original).fileName() : text("ui.recovery.newDocument")).toStdString();
                               e.path = r.original ? r.original->toStdString() : std::string();
                               e.time = r.savedAt.toString("dd.MM.yyyy HH:mm").toStdString();
                               e.size = QFileInfo(r.copyPath).size();
                               e.old = r.savedAt.daysTo(now) > RECOVERY_MAX_AGE_DAYS;
                               e.pid = r.pid;
                               e.window = r.window;
                               list->addEntry(e);
                           }
                           list->setRestore([restoreOf](long long pid, int window) { restoreOf(pid, window); });
                           list->setRemove([dir](long long pid, int window) { removeRecovery(dir, pid, window); });
                           list->setRemoveAll([dir, own] {
                               for (const Recovery& r : findRecoveries(dir, own)) removeRecovery(dir, r.pid, r.window);
                           });
                           list->widget()->show();
                       }});
    showToast(text("ui.recovery.foundMany", {{"count", QString::number(copies.size())}}), ToastKind::Info, std::move(actions));
}

void MainWindow::restoreRecovery(const Recovery& rec) {
    const auto info = api::core(model_->session()).document();
    if (info.modified || api::core(model_->session()).path()) {
        auto* w = new MainWindow(testMode_);
        w->setAttribute(Qt::WA_DeleteOnClose);
        w->dataDir_ = dataDir_;
        w->show();
        w->restoreRecovery(rec);
        return;
    }
    const QString file = rec.original ? QFileInfo(*rec.original).fileName() : text("ui.recovery.newDocument");
    const std::optional<std::string> orig = rec.original ? std::optional<std::string>(rec.original->toStdString()) : std::nullopt;
    auto s = api::core(model_->session()).openRecovery(rec.copyPath.toStdString(), orig);
    if (!s) {
        feedback_->fail(s.error(), FailDetails().onFile(rec.copyPath).titled(file));
        return;
    }
    removeRecovery(dataDir_, rec.pid, rec.window);
    newVersionsFolder_.clear();
    tree_->resetViewState();
    resetSelectionForNewDocument();
    sketch_->close();
    setMode(Mode::Part);
    view_->fitAll();
    updateTitle();
    raise();
    activateWindow();
}

bool MainWindow::cmdSave() {
    if (!api::core(model_->session()).path()) return cmdSaveAs();
    return startSave(std::nullopt);
}

bool MainWindow::cmdSaveAs() {
    QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
    QString path = QFileDialog::getSaveFileName(this, txt("ui.main.saveAs"), {}, txt("ui.common.construeDocumentConstrue"), nullptr, opt);
    if (path.isEmpty()) return false;
    if (!path.endsWith(".construe", Qt::CaseInsensitive)) path += ".construe";
    return startSave(path);
}

bool MainWindow::startSave(const std::optional<QString>& path) {
    QPointer<MainWindow> self(this);
    auto target = std::make_shared<QString>();
    auto s = model_->startSave(path ? std::optional<std::string>(path->toStdString()) : std::nullopt, [self, target](const Status& st) {
        if (self) self->saveEnded(*target, st);
    });
    if (!s) {
        const QString file = path ? *path : QString::fromStdString(api::core(model_->session()).path().value_or(std::string()));
        feedback_->fail(s.error(), FailDetails().onFile(file).titled(QFileInfo(file).fileName()).saying(errorText(s.error(), nullptr, file) + " " + text("ui.file.notSaved")));
        return false;
    }
    *target = QString::fromStdString(api::core(model_->session()).path().value_or(std::string()));
    updateTitle();
    updateAvailability();
    return true;
}

void MainWindow::saveEnded(const QString& file, const Status& st) {
    lastSaveOk_ = st.ok();
    if (!st) {
        feedback_->fail(st.error(), FailDetails().onFile(file).titled(QFileInfo(file).fileName()).saying(errorText(st.error(), nullptr, file) + " " + text("ui.file.notSaved")));
    } else {
        noteFileUsed(file);
        logSession(LogLevel::Info, "file saved: " + QDir::toNativeSeparators(file));
        emit DocumentHub::instance().saved(file);
    }
    updateTitle();
    updateAvailability();
}

bool MainWindow::waitSaved() {
    while (model_->savePending())
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents | QEventLoop::WaitForMoreEvents);
    return lastSaveOk_;
}

void MainWindow::updateUndoState() {
    const auto u = api::core(model_->session()).undoLabel(), r = api::core(model_->session()).redoLabel();
    const QString ut = u ? txt("ui.main.undo") + undoActionText(u->key, u->params) : QString(txt("ui.common.undo")),
                  rt = r ? txt("ui.main.redo") + undoActionText(r->key, r->params) : QString(txt("ui.common.redo"));
    if (auto* a = findChild<QAction*>("actionUndo")) a->setText(ut);
    if (auto* a = findChild<QAction*>("actionRedo")) a->setText(rt);
    if (auto* b = ribbonButton("undo")) b->setToolTip(ut + " (Ctrl+Z)");
    if (auto* b = ribbonButton("redo")) b->setToolTip(rt + " (Ctrl+Y)");
}

static ElementKind elementKindOf(const doc::Element& e) {
    if (e.isAssembly()) return ElementKind::Assembly;
    if (e.isDrawing()) return ElementKind::Drawing;
    if (e.isSpecification()) return ElementKind::Specification;
    if (e.isBody()) return ElementKind::Body;
    return ElementKind::Part;
}

AvailabilityState MainWindow::availabilityState() const {
    AvailabilityState s;
    s.mode = mode_;
    s.lastCommandRunnable = lastCommandRunnable();
    auto& session = model_->session();
    const auto docPtr = api::core(session).document().document;
    const doc::Element& a = docPtr->active();
    s.kind = elementKindOf(a);
    s.subjectKind = s.kind;
    s.view3d = s.kind != ElementKind::Drawing && s.kind != ElementKind::Specification;
    const auto pr = model_->result();
    if (s.kind == ElementKind::Part || s.kind == ElementKind::Body) s.hasBody = pr && pr->final && !pr->final->bodies.empty();
    if (s.kind == ElementKind::Part && pr && pr->final && pr->final->sheet) {
        s.sheetParams = true;
        s.sheetBody = !pr->final->sheet->body.empty();
    }
    s.sheetPart = s.kind == ElementKind::Part && (a.sheetMetal() ? *a.sheetMetal() : (a.isSheetPart() || s.sheetParams));
    if (a.rollback().kind != doc::Rollback::Kind::Start)
        for (const auto& f : a.features()) {
            using T = doc::FeatureType;
            if (!f->suppressed() && api_features::Features::isToolFeature(f->type()) && f->type() != T::Pattern && f->type() != T::Mirror) s.hasPatternable = true;
            if (a.rollback().kind == doc::Rollback::Kind::After && f->id() == a.rollback().feature) break;
        }
    if (s.kind == ElementKind::Part)
        for (const auto& f : a.features())
            if (f->type() == doc::FeatureType::Mold && !f->suppressed()) s.hasMold = true;
    if (s.kind == ElementKind::Assembly)
        for (const auto& v : docPtr->variables())
            if (v.name == "openStroke") s.moldAssembly = true;
    if (s.kind == ElementKind::Assembly) {
        const auto published = api_assembly::of(session).assembly();
        s.instances = assemblyInstanceCount(a, published.get());
    } else {
        s.instances = int(a.instances().size());
    }
    if (s.kind == ElementKind::Assembly) s.interferenceMembers = int(api_assembly::of(session).interferenceMembers().size());
    if (s.kind == ElementKind::Drawing) {
        const int si = a.sheetIndex(currentSheet_);
        s.hasSheetView = si >= 0 && !a.sheets()[size_t(si)].views().empty();
        s.hasAssemblyView = api_drawing::drawingsOf(session).sheetHasAssemblyView(currentSheet_);
        s.partsListPossible = api_drawing::drawingsOf(session).sheetPartsListPossible(currentSheet_);
    }
    s.hasPath = api::core(session).path().has_value();
    s.hasLinks = !api_links::of(session).linkedFiles().empty();
    s.hasLibraryParts = !api::core(session).document().document->libraryParts().empty() || !api::core(session).document().document->solutions().empty();
    const bool sketchField = mode_ == Mode::Sketch && sketch_ && sketch_->inlineEditOpen();
    s.canUndo = !sketchField && api::core(session).undoLabel().has_value();
    s.canUndoAgent = agentDoc_ && app_agent::canUndoAgent(agentDoc_->id());
    s.canRedo = !sketchField && api::core(session).redoLabel().has_value();
    s.planeSelected = treeSelectedPlane().has_value();
    if (view_)
        for (const auto& t : view_->selection()) s.planeSelected = s.planeSelected || t.kind == PickTarget::Kind::Plane;
    s.normalToTarget = view_ && tree_ && mode_ == Mode::Part && normalToPlane().has_value();
    if (mode_ == Mode::Sketch && sketch_) {
        const int idx = a.indexOf(sketch_->feature());
        const auto f = a.find(sketch_->feature());
        if (const auto* d = f ? f->sketchData() : nullptr)
            for (const auto& e : d->entities) s.sketchHasEntities = s.sketchHasEntities || e.type != sketch::EntityType::Projected;
        if (const auto st = sketch_->state()) s.sketchWeak = int(st->weak.size());
        s.sketchGroupSelected = sketch_->selectionHasGroupMember();
        s.sketchCurveSelected = sketch_->selectionHasCurve();
        for (int i = 0; i < idx; ++i)
            if (a.features()[size_t(i)]->sketchData() && !a.features()[size_t(i)]->suppressed()) s.otherSketch = true;
        if (s.kind == ElementKind::Assembly) s.bodyTopology = s.instances > 0;
        else if (a.context()) s.bodyTopology = true;
        else if (pr && idx > 0) {
            const auto it = pr->after.find(a.features()[size_t(idx - 1)]->id());
            s.bodyTopology = it != pr->after.end() && it->second && !it->second->bodies.empty();
        }
    }
    if (mode_ == Mode::Sketch && sketch_) s.deletable = !sketch_->selection().empty();
    else if (mode_ == Mode::Part) {
        const DeleteSource* src = deleteSource();
        s.deletable = src && src->canDelete();
    }
    s.copyable = mode_ == Mode::Part && !copyTargets({}).empty();
    s.pasteable = mode_ == Mode::Part && ElementClipboard::get().has_value();
    s.exportPending = exportPending_;
    if (mode_ == Mode::FeatureEdit && panel_) {
        auto* ok = panel_->commandPanel()->findChild<QPushButton*>("okButton");
        s.confirmAcceptable = ok ? ok->isEnabled() : panel_->access()->canAccept();
    } else if (const CommandPanel* p = commandPanel()) {
        s.confirmAcceptable = p->canAccept();
    } else if (mode_ == Mode::Import) {
        s.confirmAcceptable = true;
    } else if (mode_ == Mode::ExportStl && exportPanel_) {
        auto* ok = exportPanel_->widget()->findChild<QPushButton*>("exportOk");
        s.confirmAcceptable = !ok || ok->isEnabled();
    }
    return s;
}

void MainWindow::updateAvailability() {
    if (!ribbon_ || !confirmOk_) return;
    updateFilterButton();
    if (toasts_) toasts_->recheck(toastState());
    const AvailabilityState s = availabilityState();
    if (unfold_.settle(api::core(model_->session()).document().document->active().id(), s.mode == Mode::Part, s.sheetBody)) {
        syncUnfoldButton();
    }
    if (sheetRibbon(s) != partRibbonSheet_) arrangePartRibbon(sheetRibbon(s));
    for (QToolButton* b : findChildren<QToolButton*>()) {
        const QString n = b->objectName();
        if (n.startsWith("ribbon_") || n == "confirmOk" || n == "confirmCancel") b->setEnabled(commandAvailable(n.toStdString(), s));
    }
    for (QAction* a : findChildren<QAction*>()) {
        const QString n = a->objectName();
        if (n.isEmpty()) continue;
        if (const CommandRule* r = commandRule(n.toStdString())) a->setEnabled(r->available(s));
    }
    const ConfirmTips tips = confirmTips(mode_, mode_ == Mode::FeatureEdit && panel_ && panel_->access()->selectionPending());
    confirmOk_->setToolTip(tips.ok.empty() ? QString() : text(std::string(tips.ok)));
    if (const CommandPanel* p = commandPanel(); p && !confirmOk_->isEnabled()) confirmOk_->setToolTip(p->notAcceptTip());
    confirmCancel_->setToolTip(tips.cancel.empty() ? QString() : text(std::string(tips.cancel)));
    if (QToolButton* b = ribbonButton("sheetMetal")) {
        if (s.sheetPart || s.kind != ElementKind::Part) {
            b->setText(txt("ui.ribbon.sheetParams"));
            b->setToolTip(b->text() + QString::fromUtf8(" — ") + txt("ui.ribbon.sheetParamsTip"));
        } else {
            b->setText(txt("ui.ribbon.convertToSheet"));
            const auto pr = model_->result();
            const qulonglong rev = pr ? qulonglong(pr->revision) + 1 : 0;
            if (b->property("sheetCheckRev").toULongLong() != rev || !b->property("sheetCheckRev").isValid() ||
                b->property("sheetCheckLang").toString() != language()) {
                const auto st = api_elements::of(model_->session()).sheetConvertCheck();
                const auto held = api::core(model_->session()).document().document;
                b->setProperty("sheetCheckRev", rev);
                b->setProperty("sheetCheckLang", language());
                b->setProperty("sheetCheckOk", st.ok());
                b->setProperty("sheetCheckWhy", st.ok() ? QString() : errorText(st.error(), held.get()));
            }
            const bool ok = b->property("sheetCheckOk").toBool();
            b->setEnabled(b->isEnabled() && ok);
            b->setToolTip(b->text() + QString::fromUtf8(" — ") +
                          (ok ? QString(txt("ui.ribbon.convertToSheetTip")) : b->property("sheetCheckWhy").toString()));
        }
    }
    auto why = [&](QObject* o, const QString& name, auto setTip, auto getTip, bool enabled) {
        const CommandRule* r = commandRule(name.toStdString());
        if (!r || r->whyKey.empty()) return;
        if (!o->property("baseToolTip").isValid()) o->setProperty("baseToolTip", getTip()), o->setProperty("baseToolTipLang", language());
        if (const QString was = o->property("baseToolTipLang").toString(); was != language()) {
            o->setProperty("baseToolTip", retranslatedText(o->property("baseToolTip").toString(), was, language()));
            o->setProperty("baseToolTipLang", language());
        }
        const QString base = o->property("baseToolTip").toString();
        setTip(enabled ? base : base + QString::fromUtf8(" — ") + text(std::string(r->whyKey)));
    };
    for (QToolButton* b : findChildren<QToolButton*>())
        why(b, b->objectName(), [b](const QString& t) { b->setToolTip(t); }, [b] { return b->toolTip(); }, b->isEnabled());
    for (QAction* a : findChildren<QAction*>())
        if (!a->objectName().isEmpty())
            why(a, a->objectName(), [a](const QString& t) { a->setToolTip(t); }, [a] { return a->text(); }, a->isEnabled());
    for (const char* n : {"insertFromFile", "baseViewFromFile", "threeViewsFromFile"})
        for (QAction* a : findChildren<QAction*>(n)) setFromFileHint(a, s.hasPath);
}

void MainWindow::cmdUndo() {
    if (!modeTraits(mode_).documentCommands) return;
    if (mode_ == Mode::Sketch && sketch_->inlineEditOpen()) return;
    if (mode_ == Mode::Sketch) sketch_->dropPending();
    auto s = api::core(model_->session()).undo();
    if (!s) setPrompt(errorText(s.error()));
    else undoRevision_ = api::core(model_->session()).revision();
}

DeleteSource* MainWindow::deleteSource() const {
    if (mode_ != Mode::Part) return nullptr;
    QWidget* focus = QApplication::focusWidget();
    auto inside = [focus](QWidget* w) { return w && focus && (focus == w || w->isAncestorOf(focus)); };
    if (variables_ && variables_->widget()->isVisible() && inside(variables_->table())) return variables_->deleteSource();
    if (inside(tree_->treeWidget())) return tree_->deleteSource();
    if (specRows_ && specRows_->isVisible() && inside(specRows_)) return specDelete_.get();
    if (drawingView_ && drawingView_->widget()->isVisible() && (inside(drawingView_->widget()) || elementKindOf(api::core(model_->session()).document().document->active()) == ElementKind::Drawing))
        return sheetDelete_.get();
    return tree_->deleteSource();
}

void MainWindow::cmdDeleteSelection() {
    if (mode_ == Mode::Sketch) {
        if (!sketch_->inlineEditOpen()) sketch_->deleteSelection();
        return;
    }
    if (DeleteSource* src = deleteSource()) runDelete(*src, [this](const QString& why) { setPrompt(why); });
}

namespace {
class DeleteActionsSource final : public DeleteSource {
public:
    explicit DeleteActionsSource(std::unique_ptr<app_widgets::DeleteActions> actions) : actions_(std::move(actions)) {}
    bool canDelete() const override { return actions_->canDelete(); }
    void deleteSelection() override { actions_->deleteSelection(); }
    QString deleteRefusal() const override { return actions_->deleteRefusal(); }

private:
    std::unique_ptr<app_widgets::DeleteActions> actions_;
};
}

void MainWindow::setupDeleteSources() {
    sheetDelete_ = std::make_unique<DeleteActionsSource>(app_widgets::createDeleteActions(
        [this] {
            if (!drawingView_ || !drawingActive()) return false;
            for (const app_drawing::SheetObjects* t : sheetObjects_)
                if (!t->selected().empty()) return !t->placing();
            return !drawingView_->selectedViews().empty();
        },
        [this] {
            if (app_drawing::sheetSelectionSize(sheetObjects_, *drawingView_) >= 2 && !app_drawing::selectedSheetObjects(sheetObjects_).empty()) {
                const auto r = app_drawing::deleteSheetSelection(model_->session(), sheetObjects_, drawingView_->selectedViews());
                if (r.error) feedback_->fail(*r.error);
                else feedback_->done(text("ui.delete.doneMany", {{"count", QString::number(r.done)}}));
                refreshDrawing();
                return;
            }
            for (app_drawing::SheetObjects* t : sheetObjects_)
                if (!t->selected().empty()) {
                    t->key(Qt::Key_Delete);
                    return;
                }
            deleteSelectedViews();
        }));
    if (drawingView_)
        drawingView_->setDeleteActions({[this] { return sheetDelete_->canDelete(); }, [this] { sheetDelete_->deleteSelection(); },
                                        [this] { return sheetDelete_->deleteRefusal().toStdString(); }});
    auto rowSelected = [this] {
        if (!specRows_) return false;
        const int r = specRows_->currentRow();
        return r >= 0 && r < int(specItems_.size()) && specRows_->selectionModel()->hasSelection();
    };
    specDelete_ = std::make_unique<DeleteActionsSource>(app_widgets::createDeleteActions(
        [this] { return specRowDeletable(); }, [this] { specDeleteRow(); },
        [this, rowSelected] { return rowSelected() && !specRowDeletable() ? text("ui.spec.autoRowNoDelete") : QString(); }));
    if (specRows_) bindDeleteKey(specRows_, specDelete_.get(), [this](const QString& why) { setPrompt(why); });
}

void MainWindow::deleteSelectedViews() {
    auto& s = model_->session();
    const auto before = api::core(s).document().document;
    std::vector<std::string> ids = drawingView_->selectedViews();
    if (ids.empty()) return;
    QString name;
    for (const auto& el : before->elements())
        for (const auto& sh : el.sheets())
            for (const auto& v : sh.views())
                if (v.id() == ids.front()) name = QString::fromStdString(v.name());
    api::core(s).beginGroup("undo.deleteView");
    int deleted = 0;
    Status last = okStatus();
    for (const auto& id : ids) {
        if (auto r = api_drawing::drawingsOf(s).deleteView(id); r) ++deleted;
        else last = r;
    }
    api::core(s).endGroup();
    if (!deleted) {
        if (!last) feedback_->fail(last.error(), FailDetails().in(before.get()));
        return;
    }
    const QString done = deleted == 1 ? text("ui.delete.done", {{"name", name.isEmpty() ? QString::fromStdString(ids.front()) : name}})
                                      : text("ui.delete.doneMany", {{"count", QString::number(deleted)}});
    feedback_->done(done);
}

void MainWindow::cmdRedo() {
    if (!modeTraits(mode_).documentCommands) return;
    if (mode_ == Mode::Sketch && sketch_->inlineEditOpen()) return;
    if (mode_ == Mode::Sketch) sketch_->dropPending();
    auto s = api::core(model_->session()).redo();
    if (!s) setPrompt(errorText(s.error()));
    else undoRevision_ = api::core(model_->session()).revision();
}

void MainWindow::createSketchOn(const std::string& planeId) {
    if (mode_ != Mode::Part && mode_ != Mode::PickPlane) return;
    const Json plane = planeRefOf(planeId);
    if (viewPlanePick_ && mode_ == Mode::PickPlane) {
        finishViewPlanePick(Json{{"plane", plane}});
        return;
    }
    auto r = api_sketch::of(model_->session()).createSketch(plane);
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    usedTreePlane_ = planeId;
    editSketch(*r);
    newSketch_ = *r;
    newSketchPlane_ = planeId, newSketchFace_.reset();
}

void MainWindow::cmdSketch() {
    if (mode_ != Mode::Part) return;
    std::optional<std::string> plane = treeSelectedPlane();
    const std::optional<std::string> treePlane = plane;
    std::optional<std::string> face;
    for (const auto& s : view_->selection()) {
        if (!plane && s.kind == PickTarget::Kind::Plane) plane = s.name;
        if (s.kind == PickTarget::Kind::Face) face = s.name;
    }
    if (!plane && !face)
        if (const auto sk = sketchPreselection(nullptr).sketch) {
            const std::string id = *sk;
            editSketch(id);
            return;
        }
    if (startSketchSet(treePlane)) return;
    if (face && !plane) {
        const auto sel = view_->selection();
        for (const auto& s : sel)
            if (s.kind == PickTarget::Kind::Face) {
                createSketchOnFace(s);
                break;
            }
        return;
    }
    if (plane) createSketchOn(*plane);
    else setMode(Mode::PickPlane);
}

bool MainWindow::startSketchSet(const std::optional<std::string>& treePlane) {
    std::vector<PickTarget> pre;
    for (const auto& t : view_->selection())
        if (!pickRef(assemblyPick(t)).empty()) pre.push_back(t);
    if (treePlane && *treePlane != usedTreePlane_ && std::none_of(pre.begin(), pre.end(), [&](const PickTarget& t) { return t.name == *treePlane; }))
        pre.insert(pre.begin(), PickTarget{PickTarget::Kind::Plane, {}, *treePlane});
    if (pre.empty() || pre.size() > api::SEL_MAX_PICKS) return false;
    if (pre.size() == 1) {
        const PickTarget& t = pre.front();
        if (t.kind == PickTarget::Kind::Plane) return false;
        if (t.kind == PickTarget::Kind::Face) {
            const auto info = api_geometry::of(model_->session()).topologyInfo(assemblyPick(t).name, api::StateRef::final());
            if (info && info->surface && info->surface->kind == kernel::SurfaceInfo::Kind::Plane) return false;
        }
    }
    setMode(Mode::PickPlane);
    if (const auto at = view_->screenPosOf(pre.back())) selAt_ = *at;
    for (const auto& t : pre) pickedInPickPlane(t, true);
    return true;
}

bool MainWindow::createSketchOnFace(const PickTarget& t) {
    if (mode_ != Mode::Part && mode_ != Mode::PickPlane) return false;
    const std::string face = assemblyPick(t).name;
    auto info = api_geometry::of(model_->session()).topologyInfo(face, api::StateRef::final());
    if (!info || !info->surface || info->surface->kind != kernel::SurfaceInfo::Kind::Plane) {
        setPrompt(text("ui.status.pickPlane"));
        return false;
    }
    if (viewPlanePick_ && mode_ == Mode::PickPlane) {
        finishViewPlanePick(Json{{"plane", {{"face", face}}}});
        return true;
    }
    auto r = api_sketch::of(model_->session()).createSketch(Json{{"face", face}});
    if (!r) {
        feedback_->fail(r.error());
        return false;
    }
    view_->setSelection({});
    if (auto pl = treeSelectedPlane()) usedTreePlane_ = *pl;
    editSketch(*r);
    newSketch_ = *r;
    newSketchPlane_.reset(), newSketchFace_ = t;
    return true;
}

void MainWindow::editSketch(const std::string& id) {
    if (!modeTraits(mode_).documentCommands) return;
    if (mode_ == Mode::Sketch && sketch_->feature() != id) {
        cmdExitSketch();
        if (mode_ == Mode::Sketch || !modeTraits(mode_).documentCommands) return;
        if (!api::core(model_->session()).document().document->active().find(id)) return;
    }
    if (!api::core(model_->session()).editContext().sketch || *api::core(model_->session()).editContext().sketch != id) {
        auto s = api_sketch::of(model_->session()).enterSketch(id);
        if (!s) {
            feedback_->fail(s.error());
            return;
        }
    }
    QVector3D partMin, partMax;
    const bool hasPart = view_->sceneBounds(partMin, partMax);
    sketch_->open(id);
    setMode(Mode::Sketch);
    tree_->rebuild(id);
    if (auto st = sketch_->state()) {
        Camera c = view_->targetCamera();
        const auto& f = st->frame;
        c.setNormalTo(QVector3D(float(f.normal.x()), float(f.normal.y()), float(f.normal.z())),
                      QVector3D(float(f.y.x()), float(f.y.y()), float(f.y.z())));
        if (const auto box = sketch_->localBounds()) {
            QVector3D mn(1e30f, 1e30f, 1e30f), mx(-1e30f, -1e30f, -1e30f);
            for (const Point2& q : {box->first, Point2(box->second.x(), box->first.y()), box->second, Point2(box->first.x(), box->second.y())}) {
                const Point3 w = f.toWorld(q);
                const QVector3D v(float(w.x()), float(w.y()), float(w.z()));
                mn = QVector3D(std::min(mn.x(), v.x()), std::min(mn.y(), v.y()), std::min(mn.z(), v.z()));
                mx = QVector3D(std::max(mx.x(), v.x()), std::max(mx.y(), v.y()), std::max(mx.z(), v.z()));
            }
            if (hasPart) {
                mn = QVector3D(std::min(mn.x(), partMin.x()), std::min(mn.y(), partMin.y()), std::min(mn.z(), partMin.z()));
                mx = QVector3D(std::max(mx.x(), partMax.x()), std::max(mx.y(), partMax.y()), std::max(mx.z(), partMax.z()));
            }
            c.fit(mn, mx);
        } else {
            const Point3 cc(c.center.x(), c.center.y(), c.center.z());
            const Point2 lc = f.toLocal(cc);
            const Point3 pc = f.toWorld(lc);
            c.center = QVector3D(float(pc.x()), float(pc.y()), float(pc.z()));
        }
        view_->animateTo(c);
    }
    if (importAfterSketch_) {
        importAfterSketch_ = false;
        QTimer::singleShot(0, this, &MainWindow::openVectorImportPanel);
    }
}

void MainWindow::cmdExitSketch() {
    if (mode_ != Mode::Sketch) return;
    const std::string closed = sketch_->feature();
    if (!sketch_->leaveTools(true)) return;
    api_sketch::of(model_->session()).exitSketch();
    sketch_->close();
    if (closed == newSketch_) {
        const auto f = api::core(model_->session()).document().document->active().find(closed);
        const auto* d = f ? f->sketchData() : nullptr;
        if (d && d->entities.empty() && d->constraints.empty() && d->groups.empty()) api_features::of(model_->session()).deleteFeature(closed);
    }
    newSketch_.clear();
    setMode(Mode::Part);
    tree_->rebuild();
    resumeAfterBaseSketch(closed);
}

void MainWindow::cmdCancelSketch() {
    if (mode_ != Mode::Sketch) return;
    const std::string closed = sketch_->feature();
    const bool isNew = closed == newSketch_;
    sketch_->leaveTools(false);
    auto& s = model_->session();
    api::core(s).beginGroup("undo.group.sketchCancel");
    if (auto r = api_sketch::of(s).sketchCancel(); !r) feedback_->fail(r.error());
    bool deleted = false;
    if (isNew) {
        const auto f = api::core(s).document().document->active().find(closed);
        const auto* d = f ? f->sketchData() : nullptr;
        if (d && d->entities.empty() && d->constraints.empty() && d->groups.empty()) deleted = api_features::of(s).deleteFeature(closed).ok();
    }
    api::core(s).endGroup();
    if (api::core(s).editContext().sketch) api_sketch::of(s).exitSketch();
    sketch_->close();
    newSketch_.clear();
    setMode(Mode::Part);
    tree_->rebuild();
    resumeAfterBaseSketch(closed);
    if (deleted) {
        if (newSketchPlane_)
            if (auto* it = tree_->itemById(*newSketchPlane_)) tree_->treeWidget()->setCurrentItem(it);
        if (newSketchFace_) view_->setSelection({*newSketchFace_});
    }
    newSketchPlane_.reset(), newSketchFace_.reset();
}

void MainWindow::cmdExtrude() { startFeature(extrude_); }
void MainWindow::cmdRevolve() { startFeature(revolve_); }

void MainWindow::cmdEdgeFeature(bool fillet) {
    if (mode_ != Mode::Part) return;
    std::vector<std::string> edges, faces;
    EdgePanel* p = fillet ? fillet_ : chamfer_;
    const PanelPreselection pre = featurePreselection(*p);
    for (const auto& t : pre.taken)
        if (t.kind == PickTarget::Kind::Edge) edges.push_back(t.name);
        else if (t.kind == PickTarget::Kind::Face) faces.push_back(t.name);
    previewId_.clear();
    previewValid_ = false;
    panel_ = p;
    setMode(Mode::FeatureEdit);
    p->beginNew(std::nullopt);
    p->setEdges(edges);
    if (!faces.empty()) p->setFaces(faces);
    syncPanelSelection();
    contextPreselectionHint(pre);
}

void MainWindow::cmdConvertPart(const std::string& id, bool toSheet) {
    QString name;
    {
        const auto held = api::core(model_->session()).document().document;
        if (const int i = held->elementIndex(id); i >= 0) name = QString::fromStdString(held->elements()[size_t(i)].name());
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const auto r = api_elements::of(model_->session()).convertPart(id, toSheet ? "sheet" : "part");
    QApplication::restoreOverrideCursor();
    if (!r) {
        const auto held = api::core(model_->session()).document().document;
        feedback_->fail(r.error(), FailDetails().in(held.get()));
        if (const auto* face = r.error().stringParam("name"))
            if (auto pr = model_->result(); pr && pr->final)
                for (const auto& fe : pr->final->names.faces)
                    if (fe.full == *face) view_->setSelection({{PickTarget::Kind::Face, pr->final->bodies.at(size_t(fe.body)).id, *face}});
        return;
    }
    feedback_->done(text(toSheet ? "ui.convert.toSheet" : "ui.convert.toPart", {{"name", name}}));
}

bool MainWindow::startBaseSketch(const PickTarget& t) {
    if (mode_ != Mode::FeatureEdit || !panel_->wantsBaseSketch()) return false;
    if (t.kind != PickTarget::Kind::Plane && t.kind != PickTarget::Kind::Face) return false;
    if (baseSel_ && baseSel_->hasSet()) return false;
    Json plane;
    if (t.kind == PickTarget::Kind::Plane) {
        plane = planeRefOf(t.name);
    } else {
        const std::string face = assemblyPick(t).name;
        auto info = api_geometry::of(model_->session()).topologyInfo(face, api::StateRef::final());
        if (!info || !info->surface || info->surface->kind != kernel::SurfaceInfo::Kind::Plane) return false;
        plane = Json{{"face", face}};
    }
    openBaseSketch(plane, {});
    return true;
}

bool MainWindow::baseSetClick(const PickTarget& t) {
    if (mode_ != Mode::FeatureEdit || !panel_ || !panel_->wantsBaseSketch()) return false;
    const PickTarget a = assemblyPick(t);
    const std::string ref = pickRef(a);
    if (ref.empty()) return false;
    if (!baseSel_) {
        baseSel_ = app_widgets::createSelectionField(model_->session(), "plane");
        baseSel_->setAlwaysConfirm(true);
    }
    const auto outcome = baseSel_->click(ref, api::StateRef::final());
    if (outcome == app_widgets::SelectionField::Outcome::Rejected) {
        if (!baseSel_->hasSet()) return false;
        setPrompt(baseSel_->hint());
        return true;
    }
    basePickTargets_[ref] = t;
    std::set<PickTarget> sel;
    for (const auto& r : baseSel_->picks())
        if (auto it = basePickTargets_.find(r); it != basePickTargets_.end()) sel.insert(withBody(it->second));
    view_->setSelection(sel);
    setActiveSelection(baseSel_.get());
    return true;
}

void MainWindow::openBaseSketch(const Json& plane, const std::vector<Json>& aux) {
    FeaturePanel* panel = panel_;
    if (baseSel_) baseSel_->clear();
    if (selField_ == baseSel_.get()) selField_ = nullptr;
    basePickTargets_.clear();
    api_features::of(model_->session()).cancelPreview();
    model_->notePreviewCancelled();
    previewId_.clear();
    previewValid_ = false;
    setMode(Mode::Part);
    auto r = api_sketch::of(model_->session()).createSketch(plane, aux);
    if (!r) {
        feedback_->fail(r.error());
        panel_ = panel;
        setMode(Mode::FeatureEdit);
        return;
    }
    basePanel_ = panel;
    baseSketch_ = *r;
    newSketch_ = *r;
    newSketchPlane_.reset(), newSketchFace_.reset();
    view_->setSelection({});
    if (auto pl = treeSelectedPlane()) usedTreePlane_ = *pl;
    editSketch(*r);
}

void MainWindow::resumeAfterBaseSketch(const std::string& closedSketch) {
    if (!basePanel_) return;
    FeaturePanel* panel = basePanel_;
    const std::string sk = baseSketch_;
    basePanel_ = nullptr;
    baseSketch_.clear();
    if (sk != closedSketch || !api::core(model_->session()).document().document->active().find(sk)) return;
    panel_ = panel;
    previewId_.clear();
    previewValid_ = false;
    setMode(Mode::FeatureEdit);
    panel_->setSketch(sk);
    updateRegions();
    updateSketchPicks();
    syncPanelSelection();
}

bool MainWindow::holePointClick(const PickTarget& t) {
    if (mode_ != Mode::FeatureEdit || panel_ != hole_ || panel_->access()->editing() || !assemblyActive()) return false;
    if (t.kind != PickTarget::Kind::Face || t.body.empty()) return false;
    const std::string face = assemblyPick(t).name;
    auto info = api_geometry::of(model_->session()).topologyInfo(face, api::StateRef::final());
    if (!info || !info->surface || info->surface->kind != kernel::SurfaceInfo::Kind::Plane) {
        setPrompt(text("ui.status.needSketchOrBase"));
        return true;
    }
    const auto at = view_->pointUnder(selAt_);
    if (!at) return true;
    api_features::of(model_->session()).cancelPreview();
    model_->notePreviewCancelled();
    previewId_.clear();
    previewValid_ = false;
    const std::string current = hole_->access()->sketch();
    auto r = api_sketch::of(model_->session()).placeFacePoint(current.empty() ? std::nullopt : std::optional<std::string>(current), face,
                                              {at->x(), at->y(), at->z()});
    if (!r) {
        feedback_->fail(r.error());
        return true;
    }
    hole_->setSketch(*r);
    updateRegions();
    return true;
}

void MainWindow::pickedInFeatureEdit(const PickTarget& t) {
    if (refusedBelow(pickFeature(t))) return;
    if (holePointClick(t)) return;
    if (startBaseSketch(t)) return;
    if (isContextPick(t) && !panel_->takesContextPick(t)) {
        setPrompt(text("ui.context.notInField"));
        return;
    }
    if (baseSel_ && baseSel_->hasSet() && baseSetClick(t)) return;
    const bool taken = t.kind != PickTarget::Kind::None && panel_->pick(assemblyPick(t));
    if (!taken && baseSetClick(t)) return;
    if (!taken) setPrompt(panel_->access()->needed());
    syncPanelSelection();
    if (panel_->picksRegions()) updateRegions();
    if (dynamic_cast<RevolvePanel*>(panel_)) updateSketchPicks();
    setActiveSelection(panel_->lastField());
    if (taken && !(selField_ && selField_->pending())) setPrompt(waitHint());
}

std::optional<PickTarget> MainWindow::treeTarget(const QString& kind, const std::string& id, bool featureAsPlane) const {
    const auto d = api::core(model_->session()).document().document;
    return treeRowTarget(d->active(), kind, id, featureAsPlane);
}

std::optional<PickTarget> MainWindow::treeReference() const {
    if (!tree_) return std::nullopt;
    for (auto* it : tree_->treeWidget()->selectedItems()) {
        const auto t = treeTarget(it->data(0, FeatureTreeRole::KindRole).toString(), it->data(0, FeatureTreeRole::IdRole).toString().toStdString(), false);
        if (t && (t->kind == PickTarget::Kind::Plane || t->kind == PickTarget::Kind::Axis)) return t;
    }
    return std::nullopt;
}

std::optional<std::string> MainWindow::treeSelectedPlane() const {
    const auto t = treeReference();
    return t && t->kind == PickTarget::Kind::Plane ? std::optional<std::string>(t->name) : std::nullopt;
}

bool MainWindow::refusedBelow(const std::string& feature) {
    if (feature.empty() || !panel_) return false;
    const auto d = api::core(model_->session()).document().document;
    if (aboveInTree(d->active(), feature, panel_->access()->editing())) return false;
    setPrompt(txt("ui.main.onlyAboveInTree"));
    return true;
}

bool MainWindow::pickedInTreeFeatureEdit(const QString& kind, const std::string& id) {
    if (refusedBelow(id)) return true;
    FeaturePanelTreePick p{treeTarget(kind, id, false), kind == "feature" ? id : std::string()};
    const auto outcome = panel_->pickTree(p);
    if (outcome == CommandPanel::PickOutcome::NotTaken) return false;
    if (outcome == CommandPanel::PickOutcome::Refused) setPrompt(panel_->access()->neededInTree());
    syncPanelSelection();
    if (panel_->lastField()) setActiveSelection(panel_->lastField());
    if (outcome == CommandPanel::PickOutcome::Taken && !(selField_ && selField_->pending())) setPrompt(waitHint());
    return true;
}

void MainWindow::setPrompt(const QString& t) {
    if (statusHint_) statusHint_->setText(t);
}

QString MainWindow::waitHint() const {
    switch (mode_) {
        case Mode::PickPlane: return text("ui.status.pickPlane");
        case Mode::Sketch: return sketch_ ? app_sketch::sketchToolHint(sketch_->tool()) : QString();
        case Mode::Section: return section_->commandPanel()->prompt();
        case Mode::Mate: return mate_->commandPanel()->prompt();
        case Mode::Weld: return weld_->commandPanel()->prompt();
        case Mode::Annotation: return annotation_->commandPanel()->prompt();
        case Mode::InstancePattern: return instancePattern_->commandPanel()->prompt();
        case Mode::Solution:
        case Mode::SolutionRecord:
        case Mode::Library:
        case Mode::Repair:
        case Mode::Freeform: return commandPanel() ? commandPanel()->prompt() : QString();
        case Mode::Properties: return assemblyActive() ? QString() : text("ui.wait.faceColor");
        case Mode::FeatureEdit: break;
        default: return {};
    }
    if (selField_ && !selField_->hint().isEmpty()) return selField_->hint();
    return panel_ ? panel_->commandPanel()->prompt() : text("ui.wait.feature");
}

CommandPanel* MainWindow::commandPanel() const {
    switch (mode_) {
        case Mode::FeatureEdit: return panel_ ? panel_->commandPanel() : nullptr;
        case Mode::Section: return section_->commandPanel();
        case Mode::Annotation: return drawingActive() ? nullptr : annotation_->commandPanel();
        case Mode::Mate: return mate_->commandPanel();
        case Mode::Weld: return weld_->commandPanel();
        case Mode::InstancePattern: return instancePattern_->commandPanel();
        case Mode::Solution: return solutionWizard_->commandPanel();
        case Mode::SolutionRecord: return solutionRecorder_->commandPanel();
        case Mode::Library: return libraryPanel_->commandPanel();
        case Mode::Repair: return repair_->commandPanel();
        case Mode::Freeform: return freeformEdit_->commandPanel();
        default: return nullptr;
    }
}

bool MainWindow::isContextPick(const PickTarget& t) const {
    if (assemblyActive() || !model_->doc()->active().context()) return false;
    return isContextObject(t);
}

PanelPreselection MainWindow::featurePreselection(FeaturePanel& p, bool clicksOrder) const {
    std::vector<PickTarget> pre;
    if (clicksOrder) pre = view_->selectionOrder();
    else {
        const std::set<PickTarget> sel = view_->selection();
        pre.assign(sel.begin(), sel.end());
    }
    return panelPreselection(pre, p, !assemblyActive() && model_->doc()->active().context());
}

void MainWindow::contextPreselectionHint(const PanelPreselection& pre) {
    if (pre.contextDropped) setPrompt(text("ui.context.notInField"));
}

void MainWindow::pickedInPanel(const PickTarget& t, const std::optional<QVector3D>& at) {
    CommandPanel* p = commandPanel();
    if (!p) return;
    if (isContextPick(t)) {
        setPrompt(text("ui.context.notInField"));
        return;
    }
    const auto r = t.kind == PickTarget::Kind::None ? CommandPanel::PickOutcome::Refused : p->pickView(t, at);
    if (r == CommandPanel::PickOutcome::NotTaken) return;
    setPrompt(r == CommandPanel::PickOutcome::Refused ? p->needed() : waitHint());
    syncPanelSelection();
    p->refreshAccept();
    updateAvailability();
}

std::optional<PickTarget> MainWindow::panelRefTarget(const CommandPanel& p, const std::string& ref) const {
    if (auto t = p.rememberedTarget(ref)) return t;
    if (auto t = pickTargetOfRef(ref)) return t;
    const PickTarget f = withBody(PickTarget{PickTarget::Kind::Face, {}, ref});
    if (!f.body.empty()) return f;
    return std::nullopt;
}

void MainWindow::syncPanelSelection() {
    const CommandPanel* p = commandPanel();
    if (!p || !p->showsPicks()) return;
    std::set<PickTarget> sel;
    for (const PickTarget& t : p->selectedTargets()) sel.insert(withBody(t));
    for (const std::string& ref : p->selectedRefs())
        if (auto t = panelRefTarget(*p, ref)) sel.insert(*t);
    view_->setSelection(sel);
}

PickTarget MainWindow::withBody(PickTarget t) const {
    if (auto pr = model_->result(); pr && pr->final && t.body.empty()) {
        const auto& nt = pr->final->names;
        if (t.kind == PickTarget::Kind::Face)
            for (const auto& e : nt.faces) if (e.full == t.name) t.body = pr->final->bodies.at(e.body).id;
        if (t.kind == PickTarget::Kind::Edge)
            for (const auto& e : nt.edges) if (e.full == t.name) t.body = pr->final->bodies.at(e.body).id;
        if (t.kind == PickTarget::Kind::Vertex)
            for (const auto& e : nt.vertices) if (e.full == t.name) t.body = pr->final->bodies.at(e.body).id;
    }
    return t;
}

void MainWindow::cmdRefGeom(bool plane, const std::string& mode) {
    if (mode_ != Mode::Part) return;
    const std::set<PickTarget> pre = view_->selection();
    RefGeomPanel* p = plane ? refPlane_ : refAxis_;
    std::vector<PickTarget> picks;
    for (const auto& t : view_->selectionOrder()) picks.push_back(assemblyPick(t));
    std::stable_partition(picks.begin(), picks.end(),
                          [](const PickTarget& t) { return t.kind == PickTarget::Kind::Plane || t.kind == PickTarget::Kind::Face; });
    std::string m = mode;
    std::optional<api::Json> through;
    if (plane && mode == "offset" && (picks.size() == 2 || picks.size() == 3)) {
        std::vector<std::string> refs;
        for (const auto& t : picks) refs.push_back(pickRef(t));
        const auto r = api_geometry::of(model_->session()).selectionCandidates("plane", refs, api::StateRef::final());
        if (r && r->status == "candidates" && !r->candidates.empty()) {
            const auto& c = r->candidates.front();
            const bool to = !c.aux.empty() && c.aux.front().value("mode", std::string()) == "offset" && c.aux.front().contains("to");
            const bool parallel = c.rule == "П3";
            if (picks.size() == 2 && (to || parallel)) m = "offsetTo";
            else if (!c.aux.empty() && c.aux.front().contains("mode")) through = c.aux.front();
        }
    }
    previewId_.clear();
    previewValid_ = false;
    panel_ = p;
    setMode(Mode::FeatureEdit);
    if (through) p->startNewFrom(*through);
    if (through && !p->access()->canAccept()) through.reset();
    if (!through) {
        p->startNewMode(m);
        for (const auto& t : picks) p->pick(t);
        if (plane && m == "offset" && picks.size() == 1 && picks.front().kind == PickTarget::Kind::Face) p->setOffsetText("0");
    }
    if (auto ref = treeReference(); ref && pre.empty()) p->pick(*ref);
    updateSketchPicks();
    syncPanelSelection();
    if (p->lastField()) {
        if (!picks.empty())
            if (const auto at = view_->screenPosOf(withBody(picks.back()))) selAt_ = *at;
        setActiveSelection(p->lastField());
    }
}

void MainWindow::cmdProperties() {
    if (mode_ != Mode::Part) return;
    propertiesPanel_->setInstance({});
    setMode(Mode::Properties);
}

void MainWindow::faceClickedInProperties(const PickTarget& t) {
    if (t.kind == PickTarget::Kind::Face) view_->setSelection({t});
    else view_->setSelection({});
    propertiesPanel_->setFace(t.kind == PickTarget::Kind::Face ? t.name : std::string());
}

bool MainWindow::eventFilter(QObject* o, QEvent* e) {
    if (tree_ && o == tree_->treeWidget()->viewport() && e->type() == QEvent::MouseButtonDblClick) {
        auto* me = static_cast<QMouseEvent*>(e);
        if (auto* it = tree_->treeWidget()->itemAt(me->position().toPoint()); it && it->data(0, FeatureTreeRole::KindRole).toString() == "study") {
            openStudy(it->data(0, FeatureTreeRole::IdRole).toString().toStdString(), false);
            return true;
        }
    }
    if (study_ && o == study_->widget() && e->type() == QEvent::Hide) QTimer::singleShot(0, this, [this] { followRibbonMode(); });
    if (drawingView_ && o == drawingView_->widget() && (e->type() == QEvent::MouseButtonRelease || e->type() == QEvent::KeyRelease))
        queueTreeSheetSync();
    if (e->type() == QEvent::Hide && o && o->isWidgetType() && static_cast<QWidget*>(o)->isWindow())
        for (const SeparateWindow& w : separateWindows_)
            if (w.window == o) saveSeparateWindowPlacement(w.window);
    if (e->type() == QEvent::Hide && o && o->isWidgetType())
        for (app_widgets::PanelFloat* f : {treeFloat_, propsFloat_, varsFloat_})
            if (f && f->window()->widget() == o) saveSeparateWindowPlacement(f->window()->widget());
    if ((e->type() == QEvent::ShowToParent || e->type() == QEvent::HideToParent) && o && (o == tree_->treeWidget() || o == props_) && left_)
        syncLeftHost();
    if (e->type() == QEvent::HideToParent && o == props_ && view_ && center_ && center_->currentWidget() == view_) {
        QWidget* f = QApplication::focusWidget();
        if ((!f || (ribbon_ && ribbon_->isAncestorOf(f))) && isActiveWindow()) view_->setFocus(Qt::OtherFocusReason);
    }
    if (e->type() == QEvent::Paint && o && (o == view_ || (drawingView_ && o == drawingView_->widget()) || (specView_ && o == specView_->widget()) || (specRows_ && o == specRows_->viewport())))
        updateSelectedStatus();
    if (o == view_ && e->type() == QEvent::MouseMove) updateCursorCoords(lastViewCursor_ = static_cast<QMouseEvent*>(e)->position());
    if (o == view_ && e->type() == QEvent::Leave) updateCursorCoords(lastViewCursor_ = std::nullopt);
    if (o == view_ && tabPicking() && (e->type() == QEvent::Leave ||
        (e->type() == QEvent::MouseMove && lastViewCursor_ && !tabPickAt(lastViewCursor_->toPoint()))))
        dropTabPick();
    if (drawingView_ && o == drawingView_->widget() && e->type() == QEvent::MouseMove) lastSheetCursor_ = static_cast<QMouseEvent*>(e)->position();
    if (drawingView_ && o == drawingView_->widget() && e->type() == QEvent::Leave) lastSheetCursor_.reset();
    if (sheetTab_ && drawingView_ && o == drawingView_->widget() &&
        (e->type() == QEvent::Leave || (e->type() == QEvent::MouseMove && lastSheetCursor_ &&
                                        (lastSheetCursor_->toPoint() - sheetTab_->pos).manhattanLength() > PICK_CYCLE_SAME_POINT_PX)))
        dropSheetTabPick();
    if (ctx_ && ctx_->isVisible()) {
        if (e->type() == QEvent::MouseMove) ctx_->updateFade(mapFromGlobal(static_cast<QMouseEvent*>(e)->globalPosition().toPoint()));
        if (e->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape && isActiveWindow()) {
            ctx_->hide();
            if (!(mode_ == Mode::Sketch && sketch_->dimensionAutoSelected())) return true;
        }
    }
    if (o == statusDof_ && e->type() == QEvent::MouseButtonPress && static_cast<QMouseEvent*>(e)->button() == Qt::LeftButton) {
        dofClicked();
        return true;
    }
    if (o == statusUnits_ && e->type() == QEvent::MouseButtonPress && static_cast<QMouseEvent*>(e)->button() == Qt::LeftButton) {
        if (commandEnabled("statusUnits")) cmdDocumentSettings();
        return true;
    }
    if (o == confirmOk_ && e->type() == QEvent::MouseButtonPress && !confirmOk_->isEnabled())
        if (CommandPanel* p = commandPanel()) p->touchAllFields();
    if (e->type() == QEvent::ToolTipChange && confirmOk_ && !confirmOk_->isEnabled() &&
        (o->objectName() == "okButton" || o->objectName() == "exportOk") && !static_cast<QWidget*>(o)->isEnabled() &&
        static_cast<QWidget*>(o)->isVisible())
        confirmOk_->setToolTip(static_cast<QWidget*>(o)->toolTip());
    if (e->type() == QEvent::EnabledChange && confirmOk_ && (o->objectName() == "okButton" || o->objectName() == "exportOk")) {
        confirmOk_->setEnabled(commandEnabled("confirmOk"));
        if (mode_ == Mode::FeatureEdit && panel_ && o == panel_->commandPanel()->findChild<QPushButton*>("okButton")) {
            const ConfirmTips tips = confirmTips(mode_, panel_->access()->selectionPending());
            confirmOk_->setToolTip(!confirmOk_->isEnabled() ? panel_->commandPanel()->notAcceptTip()
                                                            : tips.ok.empty() ? QString() : text(std::string(tips.ok)));
        }
    }
    if (o == view_ && e->type() == QEvent::MouseButtonRelease && !treePinned_.first.empty()) {
        auto* me = static_cast<QMouseEvent*>(e);
        if (me->button() == Qt::LeftButton && view_->pickAt(me->position().toPoint()).kind == PickTarget::Kind::None) clearTreeHighlight();
    }
    if (e->type() == QEvent::KeyPress) {
        auto* k = static_cast<QKeyEvent*>(e);
        QWidget* focus = QApplication::focusWidget();
        bool inText = isTextField(focus);
        if (auto* x = dynamic_cast<app_widgets::ExprField*>(focus); x && k->key() == Qt::Key_Escape && x->escapeReverts() && !x->changedSinceFocus())
            inText = false;
        const Qt::KeyboardModifiers m0 = k->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier);
        if (!QApplication::activeModalWidget() && !QApplication::activePopupWidget() && m0 == Qt::NoModifier) {
            if (physicalKey(k) == Qt::Key_S && (o == view_ || o == tree_->treeWidget())) {
                openCommandSearch(true);
                return true;
            }
            if (physicalKey(k) == Qt::Key_G && (o == view_ || (drawingView_ && o == drawingView_->widget()))) {
                refineSelection(static_cast<QWidget*>(o));
                return true;
            }
        }
        if (!isActiveWindow() || QApplication::activeModalWidget() || QApplication::activePopupWidget())
            return QMainWindow::eventFilter(o, e);
        const Qt::KeyboardModifiers m = k->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier);
        if (o == view_ && selectionKey(k)) return true;
        if (o == view_ && tabPickKey(k)) return true;
        if (k->key() == Qt::Key_Escape && o == view_ && tabPicking()) {
            dropTabPick();
            return true;
        }
        if (drawingView_ && o == drawingView_->widget() && sheetTabPickKey(k)) return true;
        if (k->key() == Qt::Key_Escape && drawingView_ && o == drawingView_->widget() && sheetTab_) {
            dropSheetTabPick();
            return true;
        }
        if ((k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter) && !inText && o == focus && drawingEnter()) return true;
        if (k->key() == Qt::Key_Escape && o == tree_->treeWidget() && tree_->dragging()) return false;
        if (k->key() == Qt::Key_Escape && o == view_ && partTool_ && partTool_->dragging()) return false;
        if (k->key() == Qt::Key_Escape && o == view_ && mode_ == Mode::Freeform && freeformTool_->armed()) return false;
        if (k->key() == Qt::Key_Escape && !inText && o == focus) {
            if (mode_ == Mode::Sketch && focus == view_) return false;
            escape();
            return true;
        }
        if (o == view_ && !inText && m == Qt::NoModifier && mode_ == Mode::Part && isDeleteKey(k) && tree_->selectedAnnotation()) {
            cmdDeleteSelection();
            return true;
        }
        if (!inText && o == focus && m == Qt::ShiftModifier && mode_ == Mode::Part) {
            auto enabled = [this](const char* n) {
                QToolButton* b = ribbonButton(n);
                const bool on = b && b->isEnabled();
                if (on) noteRecentCommand(QString("ribbon_") + n);
                return on;
            };
            if (physicalKey(k) == Qt::Key_S) {
                if (enabled("sketch") || enabled("asmSketch")) cmdSketch();
                return true;
            }
            if (physicalKey(k) == Qt::Key_E) {
                if (enabled("extrude")) cmdExtrude();
                return true;
            }
            if (physicalKey(k) == Qt::Key_W) {
                if (enabled("revolve")) cmdRevolve();
                return true;
            }
            if (physicalKey(k) == Qt::Key_F) {
                if (enabled("fillet")) cmdEdgeFeature(true);
                return true;
            }
            if (physicalKey(k) == Qt::Key_C) {
                if (enabled("chamfer")) cmdEdgeFeature(false);
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(o, e);
}

void MainWindow::pinTreeHighlight(const std::string& id, const QString& kind) {
    treePinned_ = {id, kind};
    treeFeatureHovered(id, kind);
}

void MainWindow::clearTreeHighlight() {
    if (treePinned_.first.empty()) return;
    treePinned_ = {};
    treeFeatureHovered({}, {});
}

void MainWindow::closeEvent(QCloseEvent* e) {
    if (!testMode_ && !closeConfirmed_ && !confirmDiscard()) {
        e->ignore();
        return;
    }
    if (model_->savePending() && !waitSaved()) {
        e->ignore();
        return;
    }
    dropRecovery();
    e->accept();
    saveWindowPlacement();
    for (const SeparateWindow& w : separateWindows_)
        if (w.window && w.window->isVisible()) saveSeparateWindowPlacement(w.window);
    for (app_widgets::PanelFloat* f : {treeFloat_, propsFloat_, varsFloat_})
        if (f && f->window()->widget()->isVisible()) saveSeparateWindowPlacement(f->window()->widget());
}

bool MainWindow::isIdle() const {
    if (model_->regenPending() || model_->previewPending() || exportPending_ || model_->savePending()) return false;
    if (panel_->previewTimerActive()) return false;
    if (sceneRevision_ != api::core(model_->session()).revision()) return false;
    if (scenePending()) return false;
    if (interferencePending()) return false;
    if (clearancePending()) return false;
    if (frameWeldsPending()) return false;
    if (app_widgets::busyTasksRunning()) return false;
    if (view_->isVisible() && !view_->frameUpToDate()) return false;
    if (view_->isAnimating()) return false;
    if (sketch_->isWiggling()) return false;
    if (ctxTimer_.isActive()) return false;
    if (solutionWizard_ && solutionWizard_->checkPending()) return false;
    if (retessTimer_.isActive()) return false;
    if (sectionsPending_) return false;
    if (app_widgets::ExprField::anyCheckPending()) return false;
    return true;
}

void MainWindow::resetForTest() {
    for (app_widgets::PanelFloat* f : {treeFloat_, propsFloat_, varsFloat_})
        if (f) {
            f->setFloating(false);
            f->setWindowRect({});
        }
    closeOtherTopLevelWindows(this);
    restoreTestGeometry();
    explodeAnimMs_ = 0;
    explodeClock_ = {};
    featureErrors_.clear();
    pendingDelete_.reset();
    lostAll_.clear();
    lostSeen_.clear();
    repairUndoPoints_.clear();
    lostObjectsDeleted_.clear();
    basePanel_ = nullptr;
    baseSketch_.clear();
    sketch_->close();
    api_features::of(model_->session()).cancelPreview();
    model_->notePreviewCancelled();
    previewId_.clear();
    previewValid_ = false;
    setMode(Mode::Part);
    setRegenCacheDirForTest({});
    api::core(model_->session()).newDocument();
    currentSheet_.clear();
    drawingView_->setSelectedView({});
    sheetCycle_.reset();
    faceCycle_.reset();
    newVersionsFolder_.clear();
    tree_->resetViewState();
    variables_->widget()->hide();
    libraryPanel_->clearSearch();
    toasts_->clear();
    helpWindow_->widget()->hide();
    {
        LayoutParts windowsOnly;
        windowsOnly.owner = this;
        windowsOnly.windows = separateWindows_;
        applyLayout(windowsOnly, defaultLayout(windowsOnly));
    }
    model_->setResultDelayForTest(0);
    UiClock::setManualForTest(false);
    model_->setResultHoldForTest(false);
    showDrawingPanel(true);
    if (auto* b = buttons_["showUndimensioned"]) b->setChecked(false);
    if (dims_) dims_->setShowUndimensioned(false);
    if (texts_) texts_->escape(), texts_->setPlacing(false);
    if (tables_) tables_->escape(), tables_->setPlacing(false);
    if (cons_) cons_->escape(), cons_->setPlacing({});
    if (drawingPickPanel_) drawingPickPanel_->hide();
    if (auto* cb = findChild<QCheckBox*>("mateConstruction")) cb->setChecked(false);
    testPrintTarget_.clear();
    sketch_->setConstraintsShown(true);
    for (const auto& showFirst : groupDefaults_) showFirst();
    appSettings_->resetToDefaults();
    applySheetFileOptions();
    setPerspective(false);
    setSelectionFilter(SelectionFilter::All);
    resetPickCycle();
    appSettingsWindow_->widget()->hide();
    appSettingsWindow_->resetView();
    reportWindow_->widget()->hide();
    updateWindow_->widget()->close();
    updateWindow_->setDownloadDirForTest({});
    updateWindow_->setSaveDirForTest({});
    updateExitRequested_ = false;
    resetKernelFaultOfferForTest();
    setDisplayStyle(DisplayStyle::ShadedEdges);
    setViewAnalysis(ViewAnalysis::None);
    treePinned_ = {};
    recentCommands_.clear();
    if (search_) search_->hide();
    view_->setSelection({});
    tree_->treeWidget()->clearSelection();
    treeFeatureHovered({});
    view_->setShownPlanes(tree_->pinnedPlanes());
    view_->setAnimationMs(0);
    view_->setBodies({});
    view_->setPlaneHalf(PLANE_MIN_HALF_MM);
    Camera c = view_->camera();
    c.setStandard(StandardView::Iso);
    view_->setCamera(c);
    view_->fitAll();
}

QList<int> MainWindow::sidePanelSizesForTest() const { return split_ ? split_->sizes() : QList<int>{}; }

void MainWindow::restoreTestGeometry() {
    if (windowState() & (Qt::WindowMaximized | Qt::WindowFullScreen | Qt::WindowMinimized)) setWindowState(Qt::WindowNoState);
    if (testGeometry_.isValid()) {
        if (size() != testGeometry_.size()) setFixedSize(testGeometry_.size());
        if (geometry().topLeft() != testGeometry_.topLeft()) move(pos() + (testGeometry_.topLeft() - geometry().topLeft()));
    }
    if (layout()) layout()->activate();
    if (!split_ || split_->count() != 4) return;
    const QList<int> cur = split_->sizes();
    int total = 0;
    for (int i = 0; i < cur.size(); ++i)
        if (split_->widget(i)->isVisibleTo(this)) total += cur[i];
    std::array<bool, 4> visible{};
    for (int i = 0; i < 4; ++i) visible[size_t(i)] = split_->widget(i)->isVisibleTo(this);
    const std::vector<int> d = defaultWindowSplitSizes(total, visible);
    const QList<int> want(d.begin(), d.end());
    if (want != cur) split_->setSizes(want);
}

LengthManipulatorSource* MainWindow::lengthSource() const {
    return dynamic_cast<LengthManipulatorSource*>(commandPanel());
}

std::optional<std::pair<QPointF, QPointF>> MainWindow::manipulatorScreen() const {
    const LengthManipulatorSource* src = lengthSource();
    const auto ax = src ? src->manipulatorAxis() : std::nullopt;
    if (!ax) return std::nullopt;
    const Camera& cam = view_->camera();
    const Point3 tip = ax->base + ax->dir * (MANIP_ARROW_PX * cam.mmPerPx());
    auto Q = [](const Point3& p) { return QVector3D(float(p.x()), float(p.y()), float(p.z())); };
    const QPointF a = cam.project(Q(ax->base)), b = cam.project(Q(tip));
    if (std::hypot(b.x() - a.x(), b.y() - a.y()) < 6) return std::nullopt;
    return std::make_pair(a, b);
}

bool MainWindow::onlyUiTimersPendingForTest() const {
    if (model_->regenPending() || model_->previewPending() || exportPending_) return false;
    if (sceneRevision_ != api::core(model_->session()).revision()) return false;
    if (view_->isVisible() && !view_->frameUpToDate()) return false;
    if (view_->isAnimating()) return false;
    if (solutionWizard_ && solutionWizard_->checkPending()) return false;
    if (QApplication::activeModalWidget()) return false;
    return panel_->previewTimerActive() || ctxTimer_.isActive() || retessTimer_.isActive() || app_widgets::ExprField::anyCheckPending();
}

bool MainWindow::fastForwardUiTimerForTest() {
    std::vector<QTimer*> timers = app_widgets::ExprField::pendingCheckTimersForTest();
    for (QTimer* t : {panel_->previewTimerForTest(), &ctxTimer_, &retessTimer_})
        if (t->isActive()) timers.push_back(t);
    QTimer* first = nullptr;
    for (QTimer* t : timers)
        if (!first || t->remainingTime() < first->remainingTime()) first = t;
    if (!first) return false;
    QTimerEvent ev(first->id());
    QCoreApplication::sendEvent(first, &ev);
    return true;
}

QString MainWindow::idleReport() const {
    QStringList r;
    if (model_->regenPending()) r << QString("regenPending(rev=%1, applied=%2)").arg(api::core(model_->session()).revision()).arg(model_->result() ? model_->result()->revision : 0);
    if (model_->previewPending()) r << "previewPending";
    if (exportPending_) r << "exportPending";
    if (panel_->previewTimerActive()) r << "previewTimer";
    if (sceneRevision_ != api::core(model_->session()).revision()) r << QString("sceneRevision=%1").arg(sceneRevision_);
    if (scenePending()) r << "sceneBuilding";
    if (interferencePending()) r << "interferenceCheck";
    if (clearancePending()) r << "clearanceCheck";
    if (frameWeldsPending()) r << "frameWelds";
    if (app_widgets::busyTasksRunning()) r << "busyTasks";
    if (view_->isVisible() && !view_->frameUpToDate()) r << QString("frameNotPainted(frame=%1, visible=%2, %3)").arg(view_->frameNumber()).arg(view_->isVisible()).arg(view_->frameState());
    if (view_->isAnimating()) r << "cameraAnimating";
    if (ctxTimer_.isActive()) r << "contextBarTimer";
    if (retessTimer_.isActive()) r << "retessTimer";
    if (sectionsPending_) r << QString("sectionsPending(timer=%1)").arg(sectionsPollTimer_.isActive());
    if (app_widgets::ExprField::anyCheckPending()) r << "exprCheckTimer";
    return r.join(", ");
}

void MainWindow::openUnderlayPanel() {
    if (mode_ != Mode::Sketch || !sketch_->isOpen()) return;
    if (!underlay_) {
        underlay_ = app_sketch::createUnderlayPanel(model_->session(), *sketch_, testMode_, this);
        underlay_->onNotice(this, [this](const QString& t) { showToast(t); });
        underlay_->onFailed(this, [this](const Error& e) { feedback_->fail(e); });
    }
    underlay_->refresh();
    underlay_->dialog()->show();
    underlay_->dialog()->raise();
    if (!api::core(model_->session()).document().document->active().find(sketch_->feature())->sketchData()->underlay) {
        QTimer::singleShot(0, underlay_->dialog(), [p = QPointer<QDialog>(underlay_->dialog())] {
            if (p && p->isVisible()) QMetaObject::invokeMethod(p->findChild<QPushButton*>("underlayOpen"), "click");
        });
    }
}

void MainWindow::openVectorImportPanel() {
    if (mode_ != Mode::Sketch || !sketch_->isOpen()) return;
    if (!vectorImport_) {
        vectorImport_ = app_sketch::createVectorImportPanel(model_->session(), *sketch_, testMode_, this);
        vectorImport_->onNotice(this, [this](const QString& t) { showToast(t); });
        vectorImport_->onFailed(this, [this](const Error& e) { feedback_->fail(e); });
    }
    vectorImport_->dialog()->show();
    vectorImport_->dialog()->raise();
    QTimer::singleShot(0, vectorImport_->dialog(), [p = QPointer<QDialog>(vectorImport_->dialog())] {
        if (p && p->isVisible()) QMetaObject::invokeMethod(p->findChild<QPushButton*>("vectorImportOpen"), "click");
    });
}

void MainWindow::cmdImportVectors() {
    if (mode_ != Mode::Part) return;
    importAfterSketch_ = true;
    cmdSketch();
    if (mode_ != Mode::Sketch && mode_ != Mode::PickPlane) importAfterSketch_ = false;
}

}
