// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app/app_data.h"
#include "app/app_model.h"
#include "app_widgets/app_settings_api.h"
#include "app_service/windows.h"
#include "app_widgets/initial_setup.h"
#include "app_widgets/busy_indicator_api.h"
#include "app/conflict_panel.h"
#include "app_features/plates_dialog_api.h"
#include "app_features/develop_dialog_api.h"
#include "app_features/shell_sheets_dialog_api.h"
#include "app/context_bar.h"
#include "app_drawing/panels.h"
#include "app_cam/machining_mode.h"
#include "app_library/library_api.h"
#include "app_library/solutions_api.h"
#include "app_features/command_panel.h"
#include "app/command_search.h"
#include "app/last_command.h"
#include "app_service/key_map.h"
#include "app_widgets/delete_source_api.h"
#include "app/mode_layout.h"
#include "app/command_availability.h"
#include "app_widgets/theme.h"
#include "app_sketch/underlay_panel.h"
#include "app_sketch/vector_import_panel.h"
#include "app/toast_host.h"
#include "app/command_feedback.h"
#include "app/window_layout.h"
#include "app/window_placement.h"
#include "app_widgets/panel_float_api.h"
#include "app_features/feature_dims_api.h"
#include "app_features/feature_panel_api.h"
#include "app_features/feature_panel_frame_api.h"
#include "app_features/feature_panel_sheet_api.h"
#include "app_features/properties_panel_api.h"
#include "app_features/section_panel_api.h"
#include "app/unfold_state.h"
#include "app_features/pmi_panel_api.h"
#include "app_view/annotations.h"
#include "app_assembly/instance_pattern_panel_api.h"
#include "app_assembly/mate_panel_api.h"
#include "app_assembly/mate_logic_api.h"
#include "app_features/measure_panel_api.h"
#include "app_widgets/pick_cycle.h"
#include "app_assembly/weld_panel_api.h"
#include "app_assembly/elastic_table_api.h"
#include "app_features/repair_panel_api.h"
#include "app_features/freeform_panel_api.h"
#include "app_features/freeform_tool_api.h"
#include "app_features/feature_panel_sheet_ops_api.h"
#include "app_features/feature_panel_sketch3d_api.h"
#include "app_sketch/sketch3d.h"
#include "app_features/feature_tree_api.h"
#include "app_sketch/editor.h"
#include "app_features/variables_panel_api.h"
#include "app_view/scene.h"
#include "app_view/selection_hint.h"
#include "app_view/view.h"
#include "app_drawing/sheet_canvas.h"
#include "drawing_annotate/specs.h"
#include "app_drawing/sheet_objects.h"
#include "api/features_types.h"
#include "api/geometry_types.h"
#include "io_sheet/sheet_files.h"

#include <QActionGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QListWidget>
#include <QMenu>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLineF>

#include <functional>
#include "app/main_window_access.h"
#include "api/core.h"
#include "library/standards.h"

#include <QMainWindow>
#include <QPointer>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QRadioButton>
#include <QSplitter>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>

#include <map>
#include <set>
#include <memory>
#include <optional>
#include <string>

class QCheckBox;
class QDockWidget;
class QFormLayout;
class QHBoxLayout;
class QVBoxLayout;

namespace construe::api {
class Session;
struct ReconstructOptions;
struct ReconstructReport;
struct Interference;
struct MoldViolation;
}

namespace construe::app_agent {
class WindowDocument;
}

namespace construe::app_agent {
class AgentSettings;
}

namespace construe::app_assembly {
class MotionStudyPanel;
}

namespace construe::app {

class ChoiceBox;

std::string mateRefOf(const PickTarget& t, const doc::Element& el);

class PartTool;
class ChangesEditor;

void openFeatureDimensionEdit(app_features::FeatureDimensionEdit& e, const FeatureLengthDim& d, const QRectF& under);

class MainWindow : public MainWindowAccess, public SelectionView {
    Q_OBJECT
public:
    using AnnotationPanel = app_features::AnnotationPanel;
    using CoilPanel = app_features::CoilPanel;
    using CsysPanel = app_features::CsysPanel;
    using DevelopDialog = app_features::DevelopDialog;
    using DraftPanel = app_features::DraftPanel;
    using EdgePanel = app_features::EdgePanel;
    using ExtrudePanel = app_features::ExtrudePanel;
    using FeaturePanel = app_features::FeaturePanel;
    using FeatureTree = app_features::FeatureTree;
    using FramePanel = app_features::FramePanel;
    using FreeformEditPanel = app_features::FreeformEditPanel;
    using FreeformPanel = app_features::FreeformPanel;
    using FreeformTool = app_features::FreeformTool;
    using GearPanel = app_features::GearPanel;
    using HolePanel = app_features::HolePanel;
    using InstancePatternPanel = app_assembly::InstancePatternPanel;
    using LoftPanel = app_features::LoftPanel;
    using MatePanel = app_assembly::MatePanel;
    using MeasurePanel = app_features::MeasurePanel;
    using ParamPanel = app_features::ParamPanel;
    using PatternPanel = app_features::PatternPanel;
    using PlatesDialog = app_features::PlatesDialog;
    using PointPanel = app_features::PointPanel;
    using PropertiesPanel = app_features::PropertiesPanel;
    using RefGeomPanel = app_features::RefGeomPanel;
    using RepairPanel = app_features::RepairPanel;
    using RevolvePanel = app_features::RevolvePanel;
    using RibPanel = app_features::RibPanel;
    using MoldPanel = app_features::MoldPanel;
    using SectionPanel = app_features::SectionPanel;
    using SheetBendPanel = app_features::SheetBendPanel;
    using SheetCornerPanel = app_features::SheetCornerPanel;
    using SheetCutPanel = app_features::SheetCutPanel;
    using SheetFlangePanel = app_features::SheetFlangePanel;
    using SheetFormPanel = app_features::SheetFormPanel;
    using SheetMeasurePanel = app_features::SheetMeasurePanel;
    using SheetMetalPanel = app_features::SheetMetalPanel;
    using SheetPanel = app_features::SheetPanel;
    using SheetWallPanel = app_features::SheetWallPanel;
    using ShellPanel = app_features::ShellPanel;
    using ShellSheetsDialog = app_features::ShellSheetsDialog;
    using Sketch3dPanel = app_features::Sketch3dPanel;
    using SweepPanel = app_features::SweepPanel;
    using TabSlotPanel = app_features::TabSlotPanel;
    using ThreadPanel = app_features::ThreadPanel;
    using VariablesPanel = app_features::VariablesPanel;
    using WeldPanel = app_assembly::WeldPanel;
    using SketchEditor = app_sketch::SketchEditor;
    using Sketch3dTool = app_sketch::Sketch3dTool;
    using UnderlayPanel = app_sketch::UnderlayPanel;

    explicit MainWindow(bool testMode = false, QWidget* parent = nullptr);
    ~MainWindow() override;

    bool isIdle() const override;
    QString idleReport() const override;
    bool onlyUiTimersPendingForTest() const override;
    bool fastForwardUiTimerForTest() override;
    std::optional<std::pair<QPointF, QPointF>> manipulatorScreen() const override;
    LengthManipulatorSource* lengthSource() const;
    void resetForTest() override;
    void setTestGeometryForTest(const QRect& geometry) override { testGeometry_ = geometry; }
    QRect testGeometryForTest() const override { return testGeometry_; }
    QList<int> sidePanelSizesForTest() const override;
    void placeOnScreen(const QRect& available) override;
    WindowPlacement placement(const QRect& available) const override;
    void setPerspective(bool on);
    bool restorePlacement(const std::vector<QRect>& screens, const QRect& primary);
    void restoreSeparateWindows(const std::vector<QRect>& screens, const QRect& primary) override;
    void saveWindowPlacement();
    void saveSeparateWindowPlacement(QWidget* window);
    void openFromCommandLine(const QStringList& arguments) override;
    void openFromSystem(const QString& path);
    void requestOpen(const QString& path, bool ask);
    AppModel& model() override { return *model_; }
    View* viewport() const override { return view_; }
    app_drawing::SheetCanvas* drawingView() const override { return drawingView_; }
    bool drawingActive() const override;
    const std::string& currentSheet() const override { return currentSheet_; }
    void selectSheet(const std::string& sheetId);
    std::string selectedView() const override;
    std::vector<std::string> contextViews() const;
    std::vector<api::Json> shownSections() const;
    app_drawing::SheetCanvas* specView() const override { return specView_; }
    bool specificationActive() const override;
    app_drawing::DimensionObjects* dimensionTool() const override { return dims_; }
    app_drawing::TextObjects* sheetTextTool() const override { return texts_; }
    app_drawing::TableObjects* sheetTableTool() const override { return tables_; }
    app_drawing::MarkObjects* sheetMarkTool() const override { return marks_; }
    app_drawing::ConstructionObjects* constructionTool() const override { return cons_; }
    void setTestPrintTarget(const QString& pdfPath) override { testPrintTarget_ = pdfPath; }
    template <class P>
    static auto accessOf(P* p) -> decltype(p->access()) { return p ? p->access() : nullptr; }
    FeatureTree* tree() const override { return tree_; }
    SketchEditor* sketchEditor() const override { return sketch_.get(); }
    ExtrudePanelAccess* extrudePanel() const override { return accessOf(extrude_); }
    RevolvePanelAccess* revolvePanel() const override { return accessOf(revolve_); }
    CoilPanelAccess* coilPanel() const override { return accessOf(coil_); }
    const std::string& hoveredSketch() const override { return hoverSketch_; }
    EdgePanelAccess* filletPanel() const override { return accessOf(fillet_); }
    UnderlayPanel* underlayPanel() const override { return underlay_; }
    app_sketch::VectorImportPanel* vectorImportPanel() const override { return vectorImport_; }
    EdgePanelAccess* chamferPanel() const override { return accessOf(chamfer_); }
    RefGeomPanelAccess* refPlanePanel() const override { return accessOf(refPlane_); }
    PatternPanelAccess* patternPanel() const override { return accessOf(pattern_); }
    PatternPanelAccess* mirrorPanel() const override { return accessOf(mirror_); }
    ShellPanelAccess* shellPanel() const override { return accessOf(shell_); }
    DraftPanelAccess* draftPanel() const override { return accessOf(draft_); }
    SweepPanelAccess* sweepPanel() const override { return accessOf(sweep_); }
    LoftPanelAccess* loftPanel() const override { return accessOf(loft_); }
    HolePanelAccess* holePanel() const override { return accessOf(hole_); }
    FramePanel* framePanel() const override { return frame_; }
    ThreadPanelAccess* threadPanel() const override { return accessOf(thread_); }
    GearPanelAccess* gearPanel() const override { return accessOf(gear_); }
    RibPanelAccess* ribPanel() const override { return accessOf(rib_); }
    TabSlotPanelAccess* tabSlotPanel() const override { return accessOf(tabSlot_); }
    QPushButton* interferenceTabSlotButton() const override { return interferenceTabSlot_; }
    RefGeomPanelAccess* refAxisPanel() const override { return accessOf(refAxis_); }
    FeaturePanelAccess* csysPanel() const override { return accessOf(csys_); }
    FeaturePanelAccess* pointPanel() const override { return accessOf(point_); }
    FeaturePanelAccess* sketch3dPanel() const override { return accessOf(sketch3d_); }
    FeaturePanelAccess* paramCurvePanel() const override { return accessOf(paramCurve_); }
    FeaturePanelAccess* paramSurfacePanel() const override { return accessOf(paramSurface_); }
    SheetMetalPanel* sheetMetalPanel() const override { return sheetMetal_; }
    SheetWallPanel* sheetWallPanel() const override { return sheetWall_; }
    SheetFlangePanel* sheetFlangePanel() const override { return sheetFlange_; }
    SheetBendPanel* sheetBendPanel() const override { return sheetBend_; }
    SheetCornerPanel* sheetCornerPanel() const override { return sheetCorner_; }
    SheetFormPanel* sheetFormPanel() const override { return sheetForm_; }
    QMenu* viewSpaceMenu() const override { return viewSpaceMenu_; }
    SheetCutPanel* sheetCutPanel() const override { return sheetCut_; }
    bool unfolded() const override { return unfold_.shown(api::core(model_->session()).document().document->active().id()); }
    bool showsFlat() const override;
    FeaturePanelAccess* activePanel() const override { return accessOf(panel_); }
    VariablesPanel* variablesPanel() const override { return variables_; }
    QToolButton* ribbonButton(const QString& name) const override;
    QAction* toolVariant(const QString& name) const override;
    QToolButton* confirmOkButton() const override { return confirmOk_; }
    app_drawing::ExportPanel* exportPanel() const override { return exportPanel_; }
    app_drawing::ImportPanel* importPanel() const override { return importPanel_; }
    app_library::LibraryPanel* libraryPanel() const override { return libraryPanel_; }
    app_library::LibrarySavePanel* librarySavePanel() const override { return librarySavePanel_; }
    app_library::SolutionWizard* solutionWizard() const override { return solutionWizard_; }
    app_library::SolutionRecorder* solutionRecorder() const override { return solutionRecorder_; }
    app_service::DocumentSettingsPanel* settingsPanel() const override { return settingsPanel_; }
    app_widgets::AppSettings& appSettings() override { return *appSettings_; }
    const KeyMap& keyMap() const override { return keyMap_; }
    app_service::SettingsWindow* appSettingsWindow() const override { return appSettingsWindow_; }
    void showAppSettings(int section = -1);
    void showAppSetting(const QString& key);
    bool startInitialSetup(QLocale::Territory territory, int contentVersion = initialSetupContentVersion()) override;
    app_service::InitialSetupWindow* initialSetupWindow() const override {
        return initialSetupWidget_ ? initialSetup_ : nullptr;
    }
    void cmdResetLayout();
    LayoutParts layoutParts();
    app_widgets::PanelFloat* treeFloat() const override { return treeFloat_; }
    app_widgets::PanelFloat* propertiesFloat() const override { return propsFloat_; }
    app_widgets::PanelFloat* variablesFloat() const override { return varsFloat_; }
    void restoreFloatingPanels(const std::vector<QRect>& screens, const QRect& primary);
    ConflictPanel* conflictPanel() const override { return conflictPanel_; }
    ShellSheetsDialog* shellSheetsDialog() const override { return shellSheets_; }
    PlatesDialog* platesDialog() const override { return plates_; }
    DevelopDialog* developDialog() const override { return develop_; }
    Mode mode() const override { return mode_; }
    QString dofText() const override;
    QStringList toasts() const override;
    QStringList toastHistory() const override;
    std::vector<ToastView> toastViews() const override;
    const CommandFeedback& feedback() const { return *feedback_; }
    ToastHost* toastHost() const override { return toasts_; }
    bool testMode() const { return testMode_; }
    void setDataDirForTest(const QString& dir) override { dataDir_ = dir; }
    void setRegenCacheDirForTest(const QString& dir) override { api::core(model_->session()).setRegenCacheDir(dir.toStdString()); }
    void autosaveNow() override;
    void checkRecovery() override;
    int recoveryWindow() const override { return recoveryWindow_; }
    QString versionsDir() const override { return dataDir_.isEmpty() ? QString() : dataDir_ + "/" + VERSIONS_DIR; }
    void pruneOldVersions() override;
    int autosaveIntervalForTest() const override { return autosave_ ? autosave_->interval() : 0; }
    void checkCrashReport() override;
    app_service::ReportWindow* reportWindow() const override { return reportWindow_; }
    app_service::AboutWindow* aboutWindow() const override { return aboutWindow_; }
    app_service::HelpWindow* helpWindow() const override { return helpWindow_; }
    void openCommandSearch(bool atCursor);
    CommandSearch* commandSearch() const override { return search_; }
    std::vector<SearchEntry> commandSearchEntries() const;
    const QStringList& recentCommands() const { return recentCommands_; }
    void runCommandObject(const QString& object);
    const LastCommand& lastCommand() const { return lastCommand_; }
    void repeatLastCommand();
    bool lastCommandRunnable(QString* why = nullptr) const;
    const std::string& treeHighlight() const override { return treePinned_.first; }
    void clearTreeHighlight();
    void refreshCommandTexts() override;
    void setViewAnalysis(ViewAnalysis a);
    void contextHelp();
    QString contextHelpCommand() const override;
    QWidget* busyBar() const override {
        auto* b = busy_->bar();
        return b ? b->widget() : nullptr;
    }
    int busyShownCount() const override { return busy_->shownCount(); }
    int busyIdlePolls() const override { return busy_->idlePolls(); }
    std::vector<app_service::HelpCommand> helpCommands() const;
    app_service::ExchangeReportWindow* fcstdReportWindow() const override { return fcstdReport_; }
    app_service::RecReportWindow* recReportWindow() const override { return recReport_; }
    bool hasRecReport(const std::string& element) const override { return recReports_.count(element) > 0; }
    void openRecReport(const std::string& element);
    void autoCheckUpdates() override;
    QString startApiServer(const QString& dir) override;
    void cmdCheckUpdates();
    app_service::UpdateWindow* updateWindow() const override { return updateWindow_; }
    bool updateExitRequested() const override { return updateExitRequested_; }

    void cmdNew();
    void cmdOpen();
    bool cmdSave();
    bool cmdSaveAs();
    bool waitSaved();
    void offerRestartAfterKernelFault();
    QStringList restartPaths() const override;
    void cmdUndo();
    void cmdDeleteSelection();
    DeleteSource* deleteSource() const;
    void setupDeleteSources();
    std::unique_ptr<DeleteSource> sheetDelete_, specDelete_;
    void deleteSelectedViews();
    void moveSheetObjects(const std::vector<std::string>& views, const Point2& delta);
    void updateUndoState();
    AvailabilityState availabilityState() const;
    void updateAvailability();
    bool commandEnabled(const QString& objectName) const override { return commandAvailable(objectName.toStdString(), availabilityState()); }
    void cmdRedo();
    void cmdSketch();
    void cmdExtrude();
    void cmdRevolve();
    void cmdEdgeFeature(bool fillet);
    void cmdSheetRoundAll();
    void pickedInFeatureEdit(const PickTarget& t);
    bool isContextPick(const PickTarget& t) const;
    PanelPreselection featurePreselection(FeaturePanel& p, bool clicksOrder = false) const;
    std::vector<FeaturePanel*> featurePanels() const;
    std::string instancePatternMode() const;
    void contextPreselectionHint(const PanelPreselection& pre);
    bool pickedInTreeFeatureEdit(const QString& kind, const std::string& id);
    bool refusedBelow(const std::string& feature);
    std::optional<PickTarget> treeTarget(const QString& kind, const std::string& id, bool featureAsPlane) const;
    std::optional<PickTarget> treeReference() const;
    std::optional<std::string> treeSelectedPlane() const;
    SketchPreselection sketchPreselection(const std::function<std::optional<std::string>()>& aboveMarker) const;
    void setPrompt(const QString& t);
private slots:
    void showRejected(const QString& error) { setPrompt(error); }
public:
    bool startBaseSketch(const PickTarget& t);
    bool baseSetClick(const PickTarget& t);
    void openBaseSketch(const Json& plane, const std::vector<Json>& aux);
    std::optional<PickTarget> selectedBase() const;
    bool holePointClick(const PickTarget& t);
    void faceClickedInProperties(const PickTarget& t);
    void setDisplayStyle(DisplayStyle s);
    PropertiesPanel* propertiesPanel() const override { return propertiesPanel_; }
    void cmdProperties();
    void cmdConvertPart(const std::string& id, bool toSheet);
    void cmdSection();
    void cmdMeasure();
    void cmdStudy();
    void cmdStudyResult();
    void syncStudyResultButton();
    void openStudy(const std::string& id, bool results);
    bool fillTreeStudyMenu(QMenu& menu, const QString& kind, const std::string& id);
    void studyMaterial(const QString& element);
    bool assemblyActive() const override;
    void editPartInContext(const std::string& partId);
    void exitPartContext();
    const std::string& contextPart() const { return contextPart_; }
    void editInstanceInContext(const std::string& instanceId);
    PickTarget assemblyPick(PickTarget t) const;
    bool instanceDragBegin(const std::string& instance, const QPoint& press = {});
    void instanceDragUpdate(const QPoint& delta, bool rotate);
    void instanceDragEnd();
    void instanceDragCancel();
    std::optional<std::string> freeManipInstance() const override;
    std::string matedInstance() const;
    void noteInstanceClick(const std::set<PickTarget>& before, const PickTarget& t, bool add);
    bool movableInstance(const std::string& id) const;
    std::optional<QPointF> freeManipulatorScreen() const override;
    struct MateHandle {
        PickTarget target;
        int kind = 0;
        QVector3D at, point, dir;
    };
    std::vector<MateHandle> mateFaceHandles(const PickTarget& face, const QPoint& pos) const;
    bool freeManipBegin(const QPoint& press);
    void freeManipUpdate(const QPoint& pos);
    void freeManipEnd();
    void freeManipCancel();
    std::vector<std::string> freeManipGroup() const override;
    void boxSelectInstances(const QRectF& box, bool window, bool add, const QPoint& release);
    std::optional<QRectF> selectionBox() const override;
    void openInstanceFromAssembly(const std::string& instanceId);
    void cmdMate();
    void editMate(const std::string& id);
    void acceptMate(bool next = false);
    CommandPanel::PickOutcome pickedInMate(const PickTarget& t);
    const std::map<std::string, regen::Motion3>& matePreview() const override { return matePreview_; }
    MatePanel* matePanel() const override { return mate_; }
    const std::string& mateSeries() const override { return mateSeries_; }
    void cmdWeld();
    void editWeld(const std::string& id);
    void cmdFrameWelds(const std::string& frame);
    void acceptWeld();
    void startFrameWelds(const std::string& frame, const api::Json& def);
    void finishFrameWelds(const std::string& frame, const api::Json& def, uint64_t revision);
    bool frameWeldsPending() const { return frameWeldsTask_ && !frameWeldsTask_->ended(); }
    CommandPanel::PickOutcome pickedInWeld(const PickTarget& t, const std::optional<QVector3D>& at);
    std::vector<std::pair<size_t, Point3>> frameWeldNodes_;
    WeldPanel* weldPanel() const override { return weld_; }
    void startRepairFromToast();
    bool repairReachable() const;
    void startRepair(const std::string& feature = {});
    void deleteLostSheetObjects(const std::string& sheet);
    CommandPanel::PickOutcome pickedInRepair(const PickTarget& t);
    std::optional<PickTarget> repairTreeTarget(const QString& kind, const std::string& id) const;
    RepairPanel* repairPanel() const override { return repair_; }
    void cmdFreeform();
    void acceptFreeform();
    void startFreeform(const std::string& id, const std::string& binding = {});
    void freeformDone();
    void freeformRefresh();
    void freeformNodeClicked(const std::string& node, bool add);
    std::map<std::string, QVector3D> freeformOrbit(const std::string& node, const QVector3D& at) const;
    void freeformDragged(const std::string& node, const QVector3D& at);
    void freeformReleased(const std::string& node, const QVector3D& at);
    void freeformCancelled();
    CommandPanel::PickOutcome pickedInFreeform(const PickTarget& t, const std::optional<QVector3D>& at);
    void freeformAddCell();
    void freeformRemoveCell();
    void freeformCrease();
    void freeformBind();
    void freeformReassign();
    void freeformUnbind();
    void freeformBindingRow(const std::string& row, bool reassign);
    FreeformPanel* freeform_ = nullptr;
    FreeformEditPanel* freeformEdit_ = nullptr;
    std::unique_ptr<FreeformTool> freeformTool_;
    std::unique_ptr<Sketch3dTool> sketch3dTool_;
    std::string freeformId_;
    std::set<std::pair<std::string, std::string>> freeformSharp_;
    std::vector<DrawBody> freeformBodies_;
    uint64_t freeformPreviewSerial_ = 0;
    const std::vector<api::LostReference>& lostReferences() const override { return lostAll_; }
    void cmdInstancePattern();
    void editInstancePattern(const std::string& id);
    void acceptInstancePattern();
    CommandPanel::PickOutcome pickedInInstancePattern(const PickTarget& t);
    InstancePatternPanel* instancePatternPanel() const override { return instancePattern_; }
    void cmdExploded();
    void cmdExplodeReset();
    void rebuildExplodedMenu();
    void cmdExplodedViewAdd();
    void cmdExplodedViewDelete();
    void cmdExplodeLines();
    void syncExplodeLines();
    void setExplodeAnimationMs(int ms) override { explodeAnimMs_ = ms; }
    void setExplodeClockForTest(std::function<qint64()> clock) override { explodeClock_ = std::move(clock); }
    const std::vector<std::map<std::string, regen::Motion3>>& explodeFrames() const override { return explodeFrames_; }
    bool explodeAnimating() const override { return explodePending_ || !explodeShown_.empty(); }
    void cmdInterference();
    void showInterferences(uint64_t revision);
    bool interferencePending() const { return interferenceTask_ && !interferenceTask_->ended(); }
    void cmdMakeTabSlot();
    void updateTabSlotOffer(int row);
    QListWidget* interferenceList() const override { return interferenceList_; }
    void cmdClearance();
    void runClearances();
    void showClearances(uint64_t revision, double gap);
    bool clearancePending() const { return clearanceTask_ && !clearanceTask_->ended(); }
    void insertFromFile();
    void copyElementToClipboard(const std::string& elementId);
    std::vector<std::string> copyTargets(const std::string& clickedId) const;
    void pasteElementFromClipboard();
    void localizeInstance(const std::string& instanceId, bool withFiles = false);
    void localizeView(const std::string& viewId);
    void packElements(const std::string& clickedId);
    void packIds(const std::vector<std::string>& ids, const QString& defaultName);
    void chooseReplacement(const std::string& subjectId, bool view);
    void extendTreeMenu(QMenu& menu, const QString& kind, const std::string& id);
    void openLibrary();
    void acceptLibrary();
    void insertLibraryPlain();
    void acceptSeat();
    void openLibraryReplace(const std::string& instance);
    void acceptLibraryReplace();
    CommandPanel::PickOutcome pickedInLibrary(const PickTarget& t);
    void openLibrarySave();
    void acceptLibrarySave();
    void cmdUpdateFromLibrary();
    void applyLibraryDirectories();
    QString userLibraryDirectory() const;
    void cmdSolution();
    void openSolutionWizard(const std::string& feature);
    void acceptSolution();
    void openSolutionRecorder();
    void acceptSolutionRecord();
    void openSavedSolution(const QString& id);
    QString waitHint() const;
    CommandPanel::PickOutcome pickedInSolution(const PickTarget& t, const std::optional<QVector3D>& at);
    void solutionSameHoles();
    void checkLinks();
    static MainWindow* windowFor(const QString& path);
    void openElementInThisWindow(const std::string& elementId);
    void editSection(const std::string& id);
    void acceptSection();
    CommandPanel::PickOutcome pickedInSection(const PickTarget& t);
    SectionPanel* sectionPanel() const override { return section_; }
    PartTool* partTool() const override { return partTool_.get(); }
    MeasurePanel* measurePanel() const override { return measure_; }
    SheetMeasurePanel* sheetMeasurePanel() const override { return sheetMeasure_; }
    void cmdAnnotation(const std::string& type);
    bool editHoleOfWall(const std::string& face);
    void cmdRestRoughness();
    void editAnnotation(const std::string& id);
    void selectAnnotationFromView(const std::string& id);
    void annotationMenuFromView(const std::string& id, const QPoint& global);
    bool annotationDragEnd(const std::string& id, bool byAnchor, const QPoint& at);
    void acceptAnnotation();
    CommandPanel::PickOutcome pickedInAnnotation(const PickTarget& t, const std::optional<QVector3D>& at = std::nullopt);
    CommandPanel* commandPanel() const;
    void pickedInPanel(const PickTarget& t, const std::optional<QVector3D>& at);
    void setPickModifiers(Qt::KeyboardModifiers m) { pickModifiers_ = m; }
    AnnotationPanel* annotationPanel() const override { return annotation_; }
    AnnotationLayer& annotationOverlay() override { return *overlay_; }
    bool annotationsShown() const override;
    std::string selectedAnnotation() const;
    void cmdExitSketch();
    void cmdCancelSketch();
    void sketchEscapeBottom();
    void cmdExportStl();
    void acceptFlatExport();
    void acceptIgesExport();
    void cmdExportStep(const std::string& csys = {});
    void cmdImportStep();
    void cmdImportIges();
    void cmdImportMesh();
    void cmdImportFcstd();
    void cmdExportFcstd(bool activeOnly);
    void openFcstdPath(const QString& path);
    Result<api::ReconstructReport> runReconstruct(const std::string& body, const api::ReconstructOptions& options);
    std::vector<app::ToastAction> keepRecReport(const api::ReconstructReport& r);
    void highlightRecFaces(const std::string& part, const std::vector<std::string>& faces);
    void cmdReconstruct();
    void beginImport(const QString& path, bool mesh);
    void acceptImport();
    app_drawing::ExportPanel::Kind exportKind_ = app_drawing::ExportPanel::Kind::Stl;
    void cmdNormalTo();
    void setSelectionFilter(SelectionFilter f) override;
    PickTarget cycledPick(const QPoint& pos, Qt::KeyboardModifiers mods, const PickTarget& first);
    void notePickApplied();
    void resetPickCycle();
    std::optional<PickTarget> cyclePrevious() const { return cyclePrev_; }
    std::vector<PickTarget> clickCandidates(const QPoint& pos) const override;
    std::vector<PickTarget> orderedCandidates(const QPoint& pos, const PickTarget& first) const override;
    bool tabPickKey(QKeyEvent* k);
    std::optional<PickTarget> takeTabPick(const QPoint& pos);
    void dropTabPick();
    bool sheetTabPickKey(QKeyEvent* k);
    void dropSheetTabPick();
    bool tabPicking() const override { return tabPick_.has_value(); }
    bool tabPickAt(const QPoint& p) const {
        return tabPick_ && (p - tabPick_->pos).manhattanLength() <= PICK_CYCLE_SAME_POINT_PX;
    }
    bool edgeChainClick(const QPoint& pos, Qt::KeyboardModifiers mods);
    bool openViewObjectRow(const QPoint& pos);
    void showPickOtherMenu(const QPoint& pos, const QPoint& global, bool ask = true);
    void refineSelection(QWidget* target = nullptr);
    void pickChosenCandidate(const PickTarget& t, const QPoint& pos);
    void selectInstanceLevel(const std::string& path);
    std::vector<SheetPick> sheetCandidates(const Point2& at) const override;
    std::optional<SheetPick> currentSheetPick() const override;
    void selectSheetPick(const SheetPick& p);
    QString sheetPickCaption(const SheetPick& p) const override;
    SelectionFilter selectionFilter() const override { return selFilter_; }
    std::optional<construe::Plane> normalToPlane() const;
    void standardViewFit(StandardView v);
    void editSketch(const std::string& id);
    void editFeature(const std::string& id);
    void createSketchOn(const std::string& planeId);
    bool createSketchOnFace(const PickTarget& face);
    bool startSketchSet(const std::optional<std::string>& treePlane);
    void escape();
    void runConfirm(ConfirmAction a);
    void confirmAccept() { runConfirm(modeConfirm(mode_).accept); }
    void confirmReject() { runConfirm(modeConfirm(mode_).cancel); }
    SelectionHint* selectionBubble();
    app_widgets::SelectionField& sketchSelection();
    const app_widgets::SelectionField* activeSelection() const override { return selField_; }
    const api::SelectionPreview* selectionGhost() const override { return ghost_ ? &*ghost_ : nullptr; }
    void updateSelectionGhost();
    void setActiveSelection(app_widgets::SelectionField* f);
    void updateSelectionUi();
    const api::SelectionPreview* selectionPreview(bool* pending = nullptr) const override;
    void selectionYes();
    void selectionNext(int step);
    void selectionReset();
    bool selectionEscape();
    bool selectionKey(QKeyEvent* k);
    void pickedInPickPlane(const PickTarget& t, bool ctrl);
    void noteViewClick(const QPoint& at);
    bool sketchPicksActive() const;
    void updateSketchPicks();
    bool projectPicks_ = false;
    using ToastAction = app::ToastAction;
    void showToast(const QString& text, bool error = false, std::vector<ToastAction> actions = {});
    void showToast(const QString& text, ToastKind kind, std::vector<ToastAction> actions = {}, const QString& title = {});
    ToastState toastState() const;
    void viewSelectionPicked(const QPoint& atInView);
    ContextBar* contextBar() const override { return ctx_; }
    bool treeMirrored(const PickTarget& t) const;
    void resetSelectionForNewDocument();
    void dropGoneFromViewSelection();
    uint64_t panelRevision_ = 0;

protected:
    void closeEvent(QCloseEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dropEvent(QDropEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    void buildUi();
    void buildMenus();
    void buildRibbon();
    QWidget* buildPartRibbon();
    QWidget* buildSketchRibbon();
    void buildAssemblyRibbon();
    void buildDrawingRibbon();
    void buildMoldRibbon();
    void buildMoldPanels();
    void cmdDraftAnalysis();
    void cmdMoldFeature(doc::FeatureType kind);
    void cmdAssembleMold();
    void cmdMoldOpening();
    void cmdMoldCheck();
    void cmdMoldDrawing();
    void runDraftAnalysis();
    void applyMoldPosition(double open, double eject);
    void runMoldCheck();
    void showMoldPosition(double open, double eject);
    void showMoldCheck();
    void retranslateMold();
    void moldViolationChosen(int row);
    RibbonElement ribbonElement() const;
    void buildAnalysisRibbon();
    void buildMachiningRibbon();
    void buildMotionRibbon();
    void buildQuickAccess();
    void buildViewCorner();
    struct RibbonVariant {
        QString name;
        std::function<void()> fn;
    };
    QToolButton* addRibbonButton(QWidget* page, QHBoxLayout* l, const QString& name, std::function<void()> fn);
    QAction* addRibbonMenuItem(QToolButton* b, const QString& menuName, const QString& name, std::function<void()> fn);
    void addRibbonGroup(QWidget* page, QHBoxLayout* l, const QString& name, const std::vector<RibbonVariant>& vs);
    void arrangePartRibbon(bool sheet);
    void setMode(Mode m);
    void onDocumentChanged();
    void openUnderlayPanel();
    void openVectorImportPanel();
    void cmdImportVectors();
    void onRegenerated();
    void logRegenerationMessages();
    std::set<QString> loggedRegenMessages_;
    void rebuildScene();
    void applyScene(SceneContent scene, const api::PartResultPtr& pr);
    bool scenePending() const { return sceneTask_ && !sceneTask_->ended(); }
    SceneRequest sceneRequest() const;
    void updateRegions();
    void updateTitle();
    void updateStatus();
    static const std::vector<QString>& sketchToolButtonNames();
    void syncSketchToolButtons();
    void updateConflictPanel();
    void dofClicked();
    void placeOverlays();
    bool confirmDiscard();
    bool saveForRestart(QString& saved);
    void requestPreview();
    void startFeature(FeaturePanel* panel);
    void cmdCsys();
    void cmdPoint();
    void cmdSketch3d();
    void cmdParam(bool surface);
    void acceptFeature();
    void cancelFeature();
    void acceptExport();
    bool exportAsShown() const;
    void cmdDocumentSettings();
    void acceptSettings();
    void updateUnitsStatus();
    void applySetting(const QString& key);
    QString settingLanguage() const;
    void applyLanguage();
    void applyDecimalSeparator(bool refresh = true);
    void applySheetFileOptions();
    void applyThemeSetting(bool refresh = true);
    void syncModeWithContext();
    enum class PickSource { View, Tree };
    void scheduleContextBar(const QPoint& atInWindow, PickSource source);
    ContextSelection contextSelection() const;
    std::optional<std::string> viewSelectedSketch() const;
    void showFeatureInTree(const std::string& id);
    void runContextCommand(const QString& command);

    bool testMode_;
    QString dataDir_;
    int recoveryWindow_ = 0;
    QTimer* autosave_ = nullptr;
    uint64_t autosavedRevision_ = 0;
    QString newVersionsFolder_;
    QMenu* recentMenu_ = nullptr;
    void rebuildRecentMenu();
    void openPath(const QString& path);
    Status openDocumentFile(const QString& path);
    void noteFileUsed(const QString& path);
    void dropRecovery();
    void restoreRecovery(const Recovery& rec);
    uint64_t partialTessWarnedRevision_ = 0;
    std::unique_ptr<AppModel> model_;
    View* view_ = nullptr;
    FeatureTree* tree_ = nullptr;
    ExtrudePanel* extrude_ = nullptr;
    RevolvePanel* revolve_ = nullptr;
    CoilPanel* coil_ = nullptr;
    EdgePanel* fillet_ = nullptr;
    EdgePanel* chamfer_ = nullptr;
    RefGeomPanel* refPlane_ = nullptr;
    RefGeomPanel* refAxis_ = nullptr;
    CsysPanel* csys_ = nullptr;
    PointPanel* point_ = nullptr;
    Sketch3dPanel* sketch3d_ = nullptr;
    ParamPanel* paramCurve_ = nullptr;
    ParamPanel* paramSurface_ = nullptr;
    PatternPanel* pattern_ = nullptr;
    PatternPanel* mirror_ = nullptr;
    ShellPanel* shell_ = nullptr;
    DraftPanel* draft_ = nullptr;
    SweepPanel* sweep_ = nullptr;
    LoftPanel* loft_ = nullptr;
    HolePanel* hole_ = nullptr;
    FramePanel* frame_ = nullptr;
    ThreadPanel* thread_ = nullptr;
    GearPanel* gear_ = nullptr;
    GearPanel* pulley_ = nullptr;
    RibPanel* rib_ = nullptr;
    FeaturePanel* thicken_ = nullptr;
    FeaturePanel* surfaceTrim_ = nullptr;
    TabSlotPanel* tabSlot_ = nullptr;
    SheetMetalPanel* sheetMetal_ = nullptr;
    SheetWallPanel* sheetWall_ = nullptr;
    SheetFlangePanel* sheetFlange_ = nullptr;
    SheetBendPanel* sheetBend_ = nullptr;
    SheetCornerPanel* sheetCorner_ = nullptr;
    SheetFormPanel* sheetForm_ = nullptr;
    QMenu* viewSpaceMenu_ = nullptr;
    void showSpaceViewMenu(const QPoint& globalPos);
    std::set<std::string> isolated_;
    std::string isolatedElement_;
    QToolButton* exitIsolation_ = nullptr;
    void isolate(std::set<std::string> set);
    void exitIsolation();
    std::set<std::string> viewIsolationSet() const;
    void pruneIsolation(const api::PartResultPtr& pr);
    SheetCutPanel* sheetCut_ = nullptr;
    UnfoldState unfold_;
    PropertiesPanel* propertiesPanel_ = nullptr;
    SectionPanel* section_ = nullptr;
    MeasurePanel* measure_ = nullptr;
    std::string measureElement_;
    app_features::StudyPanel* study_ = nullptr;
    app_assembly::MotionStudyPanel* motion_ = nullptr;
    std::map<std::string, regen::Motion3> motionShown_;
    void cmdMotionNew();
    void openMotion(const std::string& id);
    void closeMotion();
    bool motionOpen() const;
    void cmdMotionRock();
    void cmdMotionExtremes();
    bool fillTreeMotionMenu(QMenu& menu, const QString& kind, const std::string& id);
    SheetMeasurePanel* sheetMeasure_ = nullptr;
    std::string sheetMeasureElement_;
    void cmdDrawingMeasure();
    void refreshSheetMeasure();
    AnnotationPanel* annotation_ = nullptr;
    std::unique_ptr<AnnotationLayer> overlay_ = createAnnotationLayer();
    void refreshAnnotations();
    std::string dragInstance_;
    regen::Motion3 dragStart_, dragMotion_;
    std::map<std::string, regen::Motion3> dragSolved_;
    std::string manipNested_;
    std::string pullInstance_;
    Vec3 pullGrab_ = Vec3::Zero(), pullStart_ = Vec3::Zero();
    QPoint pullPress_;
    enum class PullGrip { Free, Arrow, Ring };
    PullGrip pullGrip_ = PullGrip::Free;
    QPointF pullAxis_;
    regen::Motion3 pullWorld0_;
    struct RingTurn {
        QPointF centre, last;
        double acc = 0;
        bool valid = false;
        void start(const QPointF& c, const QPointF& press) {
            centre = c;
            last = press;
            acc = 0;
            valid = QLineF(c, press).length() >= 1;
        }
        double update(const QPointF& cur) {
            if (QLineF(centre, cur).length() < 1) return acc;
            if (valid) acc += screenTurnAngle(centre, last, cur);
            valid = true;
            last = cur;
            return acc;
        }
    };
    RingTurn pullTurn_;
    double pullTurnApplied_ = 0;
    std::map<std::string, regen::Motion3> pullGroup0_;
    Vec3 pullGroupCentre_ = Vec3::Zero();
    bool groupManipBegin(const QPoint& press);
    void groupManipUpdate(const QPoint& pos);
    std::string contextPart_, contextAssembly_;
    std::map<std::string, regen::Motion3> committedMotions_;
    uint64_t committedRevision_ = 0;
    MatePanel* mate_ = nullptr;
    std::map<std::string, regen::Motion3> matePreview_;
    void mateChanged();
    void updateMateMeaning(std::optional<int> removedDof);
    void updateMateSettings();
    std::vector<QString> mateReadings() const;
    QString unsupportedPairText(const api::Json& def);
    void commitInstancePlacements(const std::map<std::string, regen::Motion3>& moved);
    std::map<std::string, regen::Motion3> explodeFrom_, explodeTo_, explodeShown_;
    bool explodePending_ = false;
    int explodeAnimMs_ = ANIM_EXPLODE_MS;
    QTimer* explodeTimer_ = nullptr;
    QMenu* explodedMenu_ = nullptr;
    qint64 explodeStartMs_ = 0;
    std::function<qint64()> explodeClock_;
    qint64 explodeNowMs() const;
    std::vector<std::map<std::string, regen::Motion3>> explodeFrames_;
    void beginExplodeTransition();
    void explodeTick();
    void startExplodeAnimation();
    std::string mateSeries_;
    QString mateRefLabel(const std::string& ref) const;
    std::optional<PickTarget> pickTargetOfRef(const std::string& ref) const;
    void startMateSeries(const std::string& instance);
    void checkMateSeries();
    void leftMate();
    InstancePatternPanel* instancePattern_ = nullptr;
    QString instancePatternLabel(const std::string& ref) const;
    std::vector<std::pair<std::string, QString>> partPatternFeatures(const std::string& instancePath) const;
    void syncExplodedButton();
    WeldPanel* weld_ = nullptr;
    RepairPanel* repair_ = nullptr;
    std::vector<api::LostReference> lostAll_;
    int repairShownId_ = 0;
    bool agentLost_ = false;
    std::set<std::pair<std::string, std::string>> lostSeen_;
    std::map<std::string, size_t> repairUndoPoints_;
    uint64_t undoRevision_ = 0;
    std::set<std::string> lostObjectsDeleted_;
    std::set<std::string> repairSkipped_;
    std::set<std::string> updateLostReferences();
    void repairNext();
    void repairApply();
    void repairSkip();
    void repairDone();
    void repairRevert();
    std::vector<DrawBody> repairGhosts() const;
    std::vector<DrawWeld> faceWeldLines_;
    void updateWeldLines();
    QWidget* interferencePanel_ = nullptr;
    QListWidget* interferenceList_ = nullptr;
    QPushButton* interferenceTabSlot_ = nullptr;
    std::vector<api::Interference> interferences_;
    bool clearanceShown_ = false;
    QWidget* clearancePanel_ = nullptr;
    QLineEdit* clearanceGap_ = nullptr;
    QListWidget* clearanceList_ = nullptr;
    QLabel* clearanceNone_ = nullptr;
    std::vector<api::Clearance> clearances_;
    std::set<std::string> highlight_;
    std::map<doc::FeatureType, MoldPanel*> moldPanels_;
    QWidget* draftPanel_ = nullptr;
    QComboBox* draftDir_ = nullptr;
    QCheckBox* draftReverse_ = nullptr;
    QLineEdit* draftAngle_ = nullptr;
    QListWidget* draftLegend_ = nullptr;
    QListWidget* draftUndercuts_ = nullptr;
    std::map<std::string, QColor> draftColors_;
    QWidget* openingPanel_ = nullptr;
    QSlider* openingSlider_ = nullptr;
    QLabel* openingValue_ = nullptr;
    QListWidget* moldCheckList_ = nullptr;
    std::vector<api::MoldViolation> moldViolations_;
    double moldOpenStroke_ = 0, moldEjectStroke_ = 0;
    double moldOpen_ = 0, moldEject_ = 0;
    bool moldChecked_ = false;
    Point3 dragCenter_ = Point3::Zero();
    QMenu* insertMenu_ = nullptr;
    QStringList notifiedLinks_;
    void updateElementKindUi();
    void followRibbonMode();
    void applyRibbonTabs();
    void showRibbonTabsMenu(const QPoint& globalPos);
    void applyFilterKeys();
    void applyKeyMap();
    bool routeKey(QObject* o, QKeyEvent* k);
    void installKeyRouter();
    KeyMap keyMap_;
    bool keyTextsAssigned_ = false;
    bool routingKey_ = false;
    void updateFilterButton();
    void updateSelectedStatus();
    void updateCursorCoords(const std::optional<QPointF>& viewPos);
    void rebuildInsertMenu();
    QStackedWidget* center_ = nullptr;
    QWidget* drawingPage_ = nullptr;
    app_drawing::SheetCanvas* drawingView_ = nullptr;
    QComboBox* sheetFormat_ = nullptr;
    ChoiceBox* sheetOrientation_ = nullptr;
    QComboBox* sheetScale_ = nullptr;
    ChoiceBox* drawingStandard_ = nullptr;
    ChoiceBox* drawingProjection_ = nullptr;
    QCheckBox* drawingSameWelds_ = nullptr;
    QCheckBox* drawingWeldStandard_ = nullptr;
    QCheckBox* drawingWeldMass_ = nullptr;
    QCheckBox* drawingBlackNarrow_ = nullptr;
    QCheckBox* drawingHatchEdges_ = nullptr;
    QCheckBox* drawingWeldedSeparate_ = nullptr;
    QCheckBox* drawingCutSubassemblies_ = nullptr;
    QCheckBox* drawingBearingsFull_ = nullptr;
    QCheckBox* drawingWeldsInNotes_ = nullptr;
    QCheckBox* drawingWeldsUnnumbered_ = nullptr;
    QCheckBox* drawingThreadToStop_ = nullptr;
    QCheckBox* drawingZones_ = nullptr;
    ChoiceBox* drawingBinding_ = nullptr;
    void applyDrawingField(const char* field, const QString& value);
    void applyDrawingFlag(const char* field, bool off);
    std::string currentSheet_;
    QWidget* buildDrawingPage();
    void refreshDrawing();
    void applySheetField(const char* field, const QString& value);
    QWidget* titleBlockPanel_ = nullptr;
    QLabel* titleBlockHeader_ = nullptr;
    QLabel* drawingPanelTitle_ = nullptr;
    app_drawing::TitleBlockForm* titleBlockForm_ = nullptr;
    ChangesEditor* changesEditor_ = nullptr;
    void refreshChangesTable();
    void applyChanges(const Json& changes, ChangesEditor* editor);
    enum class DrawingPanelContent { Drawing, View, Dimension, Text, Mark, MarkEdit, Construction, Table };
    DrawingPanelContent drawingPanelContent() const;
    void updateDrawingPanels();
    void hostSheetAnnotation(bool on);
    QWidget* drawingPanelHead_ = nullptr;
    QWidget* markBar_ = nullptr;
    QLabel* markInfo_ = nullptr;
    QPushButton* markEditBtn_ = nullptr;
    QPushButton* markDeleteBtn_ = nullptr;
    QLineEdit* markText_ = nullptr;
    QCheckBox* markForbidden_ = nullptr;
    QVBoxLayout* sheetAnnotationSlot_ = nullptr;
    void refreshMarkBar();
    QWidget* buildTitleBlockPanel();
    void refreshTitleBlockPanel();
    void applyTitleBlockField(const std::string& key, const QString& text);
    void cmdExportSheet(exchange::SheetFileFormat format);
    void cmdCutTableCsv(const std::string& tableId);
    void cmdSpecCsv();
    void updateExportActions();
    enum class DrawingTool {
        None, PlaceBase, PickParent, PlaceProjected,
        PickSectionParent, SectionStart, SectionEnd, PlaceSection,
        PickDetailParent, DetailCenter, DetailRadius, PlaceDetail,
        PlaceThree,
        PickMarkFace,
        PickBalloonFace,
        PickSignFace,
        PickMassCenterView,
        PickHoleFace,
        SectionStep,
        PickLocalParent, LocalContour, LocalDepth,
        PickBreakParent, BreakStart, BreakEnd,
        PickAuxParent, AuxRef, PlaceAux,
        PickFlatMark
    };
    DrawingTool drawingTool_ = DrawingTool::None;
    std::string placeModel_;
    std::string placeFile_;
    void placeViewFromFile(DrawingTool tool);
    std::string placeParent_;
    std::string flatMarkView_;
    void askHalfExtra(const std::string& viewId, double mm);
    Point2 toolPt1_{0, 0}, toolPt2_{0, 0};
    void cmdSectionView(bool detail);
    void cmdDrawingSelect();
    void cmdDimensionGroup(const std::string& kind);
    void sectionToolClick(const Point2& at);
    void cmdSteppedSection();
    void cmdBrokenSection();
    bool brokenInput_ = false;
    void cmdLocalSection();
    void cmdViewBreak();
    void cmdAuxView();
    void cmdLocalView();
    bool clipInput_ = false;
    std::string auxFace_, auxEdge_;
    void addViewBreak(const Point2& a, const Point2& b);
    bool drawingEnter();
    Point2 steppedPoint(const Point2& at) const;
    void addLocalSection(double offset);
    bool steppedInput_ = false;
    std::vector<Point2> toolPts_;
    struct SectionSnap {
        std::string kind;
        std::string name;
        Point2 at{0, 0};
        Point2 a{0, 0}, b{0, 0};
        double param = 0.5;
        api::Json bind{};
        std::vector<std::string> hints{};
        std::vector<std::pair<Point2, Point2>> guides{};
    };
    std::optional<SectionSnap> sectionSnapAt(const Point2& at, bool infer = true);
    SectionSnap steppedSnap(const Point2& at);
    std::vector<std::pair<Point2, api::Json>> enteredPoints() const;
    void showSectionSnap(const std::optional<SectionSnap>& s, const Point2& cursor, std::vector<drawing::Primitive>& o);
    std::vector<api::Json> toolBinds_;
public:
    std::string sectionHoverKind() const override { return sectionHover_ ? sectionHover_->kind : std::string(); }
private:
    std::optional<SectionSnap> sectionHover_, sectionSnap1_, sectionSnap2_;
    std::string sectionEntsView_;
    std::vector<drawing::ViewEntity> sectionEnts_;
    void updateToolOverlay(const Point2& cursor);
    QMenu* baseViewMenu_ = nullptr;
    QMenu* threeViewsMenu_ = nullptr;
    void cmdModelDimensions();
    void cmdDrawingMark(const std::string& type);
    void startDrawingMark(const std::string& view, const std::string& face);
    bool sheetMarkEditable(const std::string& id, QString* why) const;
    bool editSheetMarkId(const std::string& id);
    bool editSelectedSheetMark();
    void cmdDrawingRestRoughness();
    void placeAllBalloons(const std::string& viewId, bool grouped = false);
    bool drawingRest_ = false;
    std::string markType_;
    std::string markView_;
    std::string markEdit_;
    bool markLocal_ = false;
    std::vector<std::string> drawingDatumLetters(const std::string& view) const;
    void cmdPlaceBalloons();
    void cmdModelMarks();
    QWidget* viewBar_ = nullptr;
    void showDrawingPanel(bool on, bool drawingSettings = false);
    QWidget* drawingProps_ = nullptr;
    app_drawing::CutNestPanel* cutNest_ = nullptr;
    QComboBox* viewOrientation_ = nullptr;
    QComboBox* viewScale_ = nullptr;
    void rebuildBaseViewMenu();
    void cmdProjectedView();
    void setDrawingTool(DrawingTool t);
    void sheetClicked(const Point2& at);
    void selectView(const std::string& viewId);
    void viewDragged(const std::string& viewId, const Point2& delta);
    void cutItemDragged(const std::string& viewId, const std::string& key, const Point2& delta);
    void showViewMenu(const std::string& viewId, const QPoint& globalPos, const std::function<void(QMenu&)>& extra = {});
    bool sheetPressCycle(const Point2& at, const QPoint& pos, Qt::KeyboardModifiers mods);
    void showSheetPickOther(const Point2& at, const QPoint& global);
    void sheetFacePicked(const std::pair<std::string, std::string>& f, const std::optional<Point2>& target = std::nullopt);
    void applyViewField(const std::string& viewId, const api::Json& def);
    std::vector<std::string> viewTargets(const std::string& viewId) const;
    void applyViewFields(const std::vector<std::string>& ids, const api::Json& def);
    app_drawing::DimensionObjects* dims_ = nullptr;
    app_drawing::TextObjects* texts_ = nullptr;
    app_drawing::TableObjects* tables_ = nullptr;
    app_drawing::MarkObjects* marks_ = nullptr;
    app_drawing::ConstructionObjects* cons_ = nullptr;
    std::vector<app_drawing::SheetObjects*> sheetObjects_;
    void dropSheetSelection(const app_drawing::SheetObjects* keep = nullptr);
    app_drawing::SheetObjects* sheetObjectTool(const std::string& kind) const;
    void queueTreeSheetSync();
    void syncTreeSheetSelection();
    void treeSheetObjectPicked();
    bool fillTreeSheetObjectMenu(QMenu& menu, const QString& kind, const std::string& id);
    std::string sheetOfObject(const std::string& id) const;
    bool treeSheetSyncQueued_ = false;
    bool treeSheetSyncing_ = false;
    QComboBox* viewSource_ = nullptr;
    QComboBox* viewPlane_ = nullptr;
    ChoiceBox* viewDisplay_ = nullptr;
    ChoiceBox* viewFlat_ = nullptr;
    ChoiceBox* viewExploded_ = nullptr;
    QComboBox* viewExplodedView_ = nullptr;
    QCheckBox* viewFrameScheme_ = nullptr;
    QCheckBox* viewKinematicScheme_ = nullptr;
    QCheckBox* viewSimplified_ = nullptr;
    QWidget* viewInstances_ = nullptr;
    QComboBox* viewExtremeMate_ = nullptr;
    QLineEdit* viewExtremeValue_ = nullptr;
    ChoiceBox* viewCutQuantity_ = nullptr;
    QLabel* viewCutSkipped_ = nullptr;
    QWidget* viewCutAddSheets_ = nullptr;
    void refreshCutAssemblyRows();
    QWidget* viewSections_ = nullptr;
    QLineEdit* viewLetter_ = nullptr;
    QLineEdit* viewLocalDepth_ = nullptr;
    void refreshViewExtras(const doc::Document& d, const doc::DrawingView& v);
    struct ViewPlanePick {
        std::string drawing, sheet, view;
    };
    std::optional<ViewPlanePick> viewPlanePick_;
    void startViewPlanePick();
    void finishViewPlanePick(const std::optional<api::Json>& def);
public:
    bool viewPlanePicking() const override { return viewPlanePick_.has_value(); }
private:
    Qt::KeyboardModifiers pickModifiers_ = Qt::NoModifier;
    enum class PickPurpose { Pdf, Print, Dxf, Svg };
    PickPurpose pickPurpose_ = PickPurpose::Pdf;
    QFrame* drawingPickPanel_ = nullptr;
    QHBoxLayout* drawingRow_ = nullptr;
    QLabel* drawingPickTitle_ = nullptr;
    CheckList* drawingPickList_ = nullptr;
    QPushButton* drawingPickOk_ = nullptr;
    QWidget* buildDrawingPickPanel();
    void showDrawingPick(PickPurpose purpose);
    void fillDrawingPick(const std::set<std::string>* keepChecked);
    void refreshDrawingPick();
    void closeDrawingPick();
    bool titleBlockBeforePick_ = false;
    void acceptDrawingPick();
    std::vector<std::string> pickedDrawings() const;
    void cmdPrint();
    void printDrawings(const std::vector<std::string>& drawings);
    QString testPrintTarget_;
    bool drawingEscape();
    QWidget* specPage_ = nullptr;
    app_drawing::SheetCanvas* specView_ = nullptr;
    QLabel* specHeader_ = nullptr;
    QLabel* specErrors_ = nullptr;
    QTableWidget* specRows_ = nullptr;
    QComboBox* specSection_ = nullptr;
    QComboBox* specLanguage_ = nullptr;
    QComboBox* specStandard_ = nullptr;
    QCheckBox* specChangeLog_ = nullptr;
    QToolButton* specDeleteRow_ = nullptr;
    app_drawing::TitleBlockForm* specTitleForm_ = nullptr;
    ChangesEditor* specChanges_ = nullptr;
    std::vector<drawing::SpecItem> specItems_;
    bool specFilling_ = false;
    QWidget* buildSpecPage();
    void refreshSpecification();
    void cmdDrawingBalloon();
    void cmdDrawingSign(const std::string& kind);
    std::string signKind_;
    void cmdHoleCallout();
    void cmdPartsList();
    void specCellEdited(int row, int column, const QString& text);
    void applySpecTitleField(const std::string& key, const QString& text);
    void specAddRow();
    void specDeleteRow();
    bool specRowDeletable() const;
    void sectionChanged();
    QActionGroup* styleActions_ = nullptr;
    QActionGroup* filterActions_ = nullptr;
    SelectionFilter selFilter_ = SelectionFilter::All;
    PickCycle<PickTarget> cycle_;
    PickCycle<SheetPick> sheetCycle_;
    PickCycle<std::pair<std::string, std::string>> faceCycle_;
    std::optional<PickTarget> cyclePrev_;
    struct TabPick {
        QPoint pos;
        std::vector<PickTarget> cands;
        int index = 0;
    };
    std::optional<TabPick> tabPick_;
    struct SheetTabPick {
        QPoint pos;
        std::vector<SheetPick> cands;
        int index = 0;
    };
    std::optional<SheetTabPick> sheetTab_;
    std::set<PickTarget> cycleSelection_;
    QString candidateCaption(const PickTarget& t) const;
    QTimer* filterBlink_ = nullptr;
    bool filterBlinkOn_ = false;
    void cmdThread();
    void cmdGear();
    void cmdPulleyGroove();
    void cmdAsmDrive(const std::optional<std::string>& editing = std::nullopt);
    void switchSweepPath(bool helix);
    void treeFeatureHovered(const std::string& id, const QString& kind = {});
    std::vector<std::vector<QVector3D>> sectionOutline(const std::string& id) const;
    std::set<PickTarget> featureGeometry(const std::string& id) const;
    void updateErrorPlaces();
    std::vector<std::vector<QVector3D>> errorLines(const Error& e, const api::ErrorPlace& place) const;
    void updateSheetErrorPlace(const std::string& id, const QString& kind);
    std::vector<std::vector<QVector3D>> previewPlace_;
    std::vector<std::vector<QVector3D>> treePlace_;
    PickTarget withBody(PickTarget t) const;
    void hoverSelectionItem(const SelectionItem* item) override;
    void centerOnSelectionItem(const SelectionItem& item) override;
    std::set<PickTarget> selectionItemTargets(const SelectionItem& item) const;
    SelectionView* prevSelectionView_ = nullptr;
    static std::vector<MainWindow*>& liveWindows() {
        static std::vector<MainWindow*> v;
        return v;
    }
    void syncFaceFeature();
    void syncDevelopPicks();
    void syncHoverFeature();
    std::string treeRowOfView(const PickTarget& t) const;
    std::string hoverSketch_;
    void cmdHole();
    void cmdFrame();
    void cmdLoft();
    void cmdDraft();
    void cmdShell();
    void cmdSheetOp(FeaturePanel* panel);
    void cmdSheetMetal();
    void cmdSheetCorner();
    void cmdSheetFlange(bool hem = false);
    void cmdSheetJog();
    void cmdSheetUnfold();
    void syncUnfoldButton();
    void cmdSheetLoft();
    void cmdSheetFlatCut();
    void cmdPattern(PatternPanel* panel, const std::string& mode);
    void cmdRefGeom(bool plane, const std::string& mode);
    void syncPanelSelection();
    std::optional<PickTarget> panelRefTarget(const CommandPanel& p, const std::string& ref) const;
    FeaturePanel* panel_ = nullptr;
    FeaturePanel* basePanel_ = nullptr;
    std::string baseSketch_;
    std::string usedTreePlane_;
    std::string newSketch_;
    std::optional<std::string> newSketchPlane_;
    std::optional<PickTarget> newSketchFace_;
    void resumeAfterBaseSketch(const std::string& closedSketch);
    VariablesPanel* variables_ = nullptr;
    app_drawing::ExportPanel* exportPanel_ = nullptr;
    app_drawing::ImportPanel* importPanel_ = nullptr;
    app_library::LibraryPanel* libraryPanel_ = nullptr;
    std::vector<std::string> replaceGroup_;
    app_library::LibrarySavePanel* librarySavePanel_ = nullptr;
    app_library::SolutionWizard* solutionWizard_ = nullptr;
    QWidget* solutionDock_ = nullptr;
    app_library::SolutionRecorder* solutionRecorder_ = nullptr;
    QString importPath_;
    bool importMesh_ = false;
    app_service::DocumentSettingsPanel* settingsPanel_ = nullptr;
    UnderlayPanel* underlay_ = nullptr;
    app_sketch::VectorImportPanel* vectorImport_ = nullptr;
    bool importAfterSketch_ = false;
    app_widgets::AppSettings* appSettings_ = nullptr;
    QString shownLanguage_;
    QChar shownSeparator_;
    app_service::SettingsWindow* appSettingsWindow_ = nullptr;
    app_agent::AgentSettings* agentSettings_ = nullptr;
    app_service::InitialSetupWindow* initialSetup_ = nullptr;
    QPointer<QWidget> initialSetupWidget_;
    void resetNewDocumentUnits();
    std::function<std::vector<library::SystemAvailability>()> libraryAvailabilitySource();
    app_service::ReportWindow* reportWindow_ = nullptr;
    app_service::AboutWindow* aboutWindow_ = nullptr;
    app_service::HelpWindow* helpWindow_ = nullptr;
    app_service::UpdateWindow* updateWindow_ = nullptr;
    void buildAgentsMenu(QMenu* file);
    void connectHarness(int harness);
    void copyAgentSettings();
    void undoAgentEdits();
    bool enableAgents();
    QStringList bridgeCommands() const;
    void rememberBridgeCommand(const QString& program);
    void refreshHarnessSettings();
    static constexpr int BRIDGE_COMMANDS_KEPT = 8;
    void updateAgentIndicator();
    void showAgentsList();
    QToolButton* statusAgents_ = nullptr;
    std::unique_ptr<app_agent::WindowDocument> agentDoc_;
    bool updateExitRequested_ = false;
    bool closeConfirmed_ = false;
    bool startSave(const std::optional<QString>& path);
    void saveEnded(const QString& file, const Status& st);
    bool lastSaveOk_ = true;
    void installUpdate(const QString& path);
    void finishUpdate(app_service::UpdateAction action, const QString& path);
    app_service::ExchangeReportWindow* fcstdReport_ = nullptr;
    app_service::RecReportWindow* recReport_ = nullptr;
    std::map<std::string, std::shared_ptr<const api::ReconstructReport>> recReports_;
    std::optional<std::pair<std::string, std::vector<std::string>>> pendingRecFaces_;
    QStackedWidget* props_ = nullptr;
    QSplitter* left_ = nullptr;
    app_cam::MachiningMode* cam_ = nullptr;
    QDockWidget* camDock_ = nullptr;
    QSplitter* split_ = nullptr;
    QRect testGeometry_;
    void restoreTestGeometry();
    void openSidePanel(QWidget* panel, int minWidth);
    void registerSeparateWindow(QWidget* window);
    void restoreSeparateWindow(QWidget* window, const std::vector<QRect>& screens, const QRect& primary);
    std::vector<SeparateWindow> separateWindows_;
    app_widgets::PanelFloat* treeFloat_ = nullptr;
    app_widgets::PanelFloat* propsFloat_ = nullptr;
    app_widgets::PanelFloat* varsFloat_ = nullptr;
    void setupPanelFloats();
    void syncLeftHost();
    QAction* perspectiveAction_ = nullptr;
    QAction* forcesAction_ = nullptr;
    app_assembly::ElasticTable* elasticTable_ = nullptr;
    void cmdElasticElements();
    QTabWidget* ribbon_ = nullptr;
    int ribbonModeTab_ = -1;
    QToolButton* confirmOk_ = nullptr;
    QToolButton* confirmCancel_ = nullptr;
    ToastHost* toasts_ = nullptr;
    std::unique_ptr<CommandFeedback> feedback_;
    app_widgets::BusyIndicator* busy_ = nullptr;
    ConflictPanel* conflictPanel_ = nullptr;
    ShellSheetsDialog* shellSheets_ = nullptr;
    PlatesDialog* plates_ = nullptr;
    DevelopDialog* develop_ = nullptr;
    ContextBar* ctx_ = nullptr;
    QTimer ctxTimer_;
    QTimer retessTimer_;
    QTimer sectionsPollTimer_;
    bool sectionsPending_ = false;
    double sceneMmPerPx_ = 0;
    QPoint ctxPos_;
    PickSource ctxSource_ = PickSource::View;
    QLabel* statusHint_ = nullptr;
    SelectionHint* selBubble_ = nullptr;
    app_widgets::SelectionField* selField_ = nullptr;
    std::unique_ptr<app_widgets::SelectionField> sketchSel_;
    std::optional<api::SelectionPreview> ghost_;
    std::unique_ptr<app_widgets::SelectionField> baseSel_;
    std::map<std::string, PickTarget> basePickTargets_;
    std::map<std::string, PickTarget> sketchPickTargets_;
    QPoint selAt_;
    QLabel* statusDof_ = nullptr;
    QLabel* statusCoords_ = nullptr;
    QLabel* statusSelected_ = nullptr;
    std::optional<QPointF> lastSheetCursor_;
    std::optional<QPointF> lastViewCursor_;
    QLabel* statusUnits_ = nullptr;
    QLabel* statusRegen_ = nullptr;
    std::map<QString, QToolButton*> buttons_;
    CommandSearch* search_ = nullptr;
    QActionGroup* analysisActions_ = nullptr;
    bool partAnnotations_ = false;
    QStringList recentCommands_;
    LastCommand lastCommand_;
    std::pair<std::string, QString> treePinned_;
    void pinTreeHighlight(const std::string& id, const QString& kind);
    QPointer<QToolButton> hoveredCommand_;
    void noteRecentCommand(const QString& object);
    void hookRecentCommands();
    QHBoxLayout* partRibbon_ = nullptr;
    bool partRibbonSheet_ = false;
    std::map<QString, QAction*> toolVariants_;
    std::vector<std::function<void()>> groupDefaults_;
    QSpinBox* polygonSides_ = nullptr;
    QSpinBox* starRays_ = nullptr;
    QWidget* sketchToolPanel_ = nullptr;
    QLabel* sketchToolTitle_ = nullptr;
    QFormLayout* sketchToolForm_ = nullptr;
    std::unique_ptr<SketchEditor> sketch_;
    std::unique_ptr<PartTool> partTool_;
    Mode mode_ = Mode::Part;
    QString previewId_;
    bool previewValid_ = false;
    uint64_t sceneRevision_ = 0;
    api::SessionPtr sceneMirror_;
    std::unique_ptr<app_widgets::BusyTask> sceneTask_;
    api::SessionPtr interferenceMirror_;
    std::optional<Result<std::vector<api::Interference>>> interferenceFound_;
    std::unique_ptr<app_widgets::BusyTask> interferenceTask_;
    api::SessionPtr clearanceMirror_;
    std::optional<Result<std::vector<api::Clearance>>> clearanceFound_;
    std::unique_ptr<app_widgets::BusyTask> clearanceTask_;
    api::SessionPtr frameWeldsMirror_;
    std::optional<Result<size_t>> frameWeldsFound_;
    std::unique_ptr<app_widgets::BusyTask> frameWeldsTask_;
    SceneContent sceneBuilt_;
    bool sceneAgain_ = false;
    QString sceneKey_;
    QTimer regenIndicator_;
    bool exportPending_ = false;
    QString exportId_;
    QToolButton* exportCancel_ = nullptr;
    void showExportCancel(const QString& id);
    std::set<std::string> featureErrors_;
    std::optional<std::pair<QString, std::set<std::string>>> pendingDelete_;
};

}
