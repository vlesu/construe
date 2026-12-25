// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/math.h"

#include <QMainWindow>
#include <QList>
#include <QLocale>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class QAction;
class QListWidget;
class QMenu;
class QPushButton;
class QToolButton;
class QWidget;

namespace construe::api {
struct LostReference;
struct SelectionPreview;
}

namespace construe::regen {
struct Motion3;
}

namespace construe::app_service {
class AboutWindow;
class DocumentSettingsPanel;
class ExchangeReportWindow;
class HelpWindow;
class InitialSetupWindow;
class RecReportWindow;
class ReportWindow;
class SettingsWindow;
class UpdateWindow;
}

namespace construe::app_widgets {
class AppSettings;
class PanelFloat;
class SelectionField;
}

namespace construe::app_assembly {
class InstancePatternPanel;
class MatePanel;
class WeldPanel;
}

namespace construe::app_drawing {
class ConstructionObjects;
class DimensionObjects;
class ExportPanel;
class ImportPanel;
class MarkObjects;
class SheetCanvas;
class TableObjects;
class TextObjects;
}

namespace construe::app_features {
class AnnotationPanel;
class DevelopDialog;
class FeatureTree;
class FramePanel;
class InstancePatternPanel;
class MatePanel;
class MeasurePanel;
class PlatesDialog;
class PropertiesPanel;
class RepairPanel;
class SectionPanel;
class SheetBendPanel;
class SheetCornerPanel;
class SheetCutPanel;
class SheetFlangePanel;
class SheetFormPanel;
class SheetMeasurePanel;
class SheetMetalPanel;
class SheetWallPanel;
class StudyPanel;
class ShellSheetsDialog;
class VariablesPanel;
class WeldPanel;
}

namespace construe::app_sketch {
class SketchEditor;
class UnderlayPanel;
class VectorImportPanel;
}

namespace construe::app_library {
class LibraryPanel;
class LibrarySavePanel;
class SolutionRecorder;
class SolutionWizard;
}

namespace construe::app {

class CoilPanelAccess;
class DraftPanelAccess;
class EdgePanelAccess;
class ExtrudePanelAccess;
class FeaturePanelAccess;
class GearPanelAccess;
class HolePanelAccess;
class LoftPanelAccess;
class PatternPanelAccess;
class RefGeomPanelAccess;
class RevolvePanelAccess;
class RibPanelAccess;
class ShellPanelAccess;
class SweepPanelAccess;
class TabSlotPanelAccess;
class ThreadPanelAccess;
class AnnotationLayer;
class AppModel;
class AppSettings;
class CommandSearch;
class ConflictPanel;
class ContextBar;
class KeyMap;
enum class Mode;
enum class SelectionFilter;
class PartTool;
struct PickTarget;
class ToastHost;
struct ToastView;
class View;
struct WindowPlacement;

class MainWindowAccess : public QMainWindow {
public:
    using QMainWindow::QMainWindow;

    struct SheetPick {
        std::string kind;
        std::string id;
        bool operator==(const SheetPick&) const = default;
    };

    virtual app_service::AboutWindow* aboutWindow() const = 0;
    virtual FeaturePanelAccess* activePanel() const = 0;
    virtual const app_widgets::SelectionField* activeSelection() const = 0;
    virtual AnnotationLayer& annotationOverlay() = 0;
    virtual app_features::AnnotationPanel* annotationPanel() const = 0;
    virtual bool annotationsShown() const = 0;
    virtual app_widgets::AppSettings& appSettings() = 0;
    virtual app_service::SettingsWindow* appSettingsWindow() const = 0;
    virtual QString startApiServer(const QString& dir) = 0;
    virtual bool assemblyActive() const = 0;
    virtual void autoCheckUpdates() = 0;
    virtual int autosaveIntervalForTest() const = 0;
    virtual void autosaveNow() = 0;
    virtual QWidget* busyBar() const = 0;
    virtual int busyIdlePolls() const = 0;
    virtual int busyShownCount() const = 0;
    virtual EdgePanelAccess* chamferPanel() const = 0;
    virtual void checkCrashReport() = 0;
    virtual void checkRecovery() = 0;
    virtual std::vector<PickTarget> clickCandidates(const QPoint& pos) const = 0;
    virtual CoilPanelAccess* coilPanel() const = 0;
    virtual bool commandEnabled(const QString& objectName) const = 0;
    virtual CommandSearch* commandSearch() const = 0;
    virtual QToolButton* confirmOkButton() const = 0;
    virtual ConflictPanel* conflictPanel() const = 0;
    virtual app_drawing::ConstructionObjects* constructionTool() const = 0;
    virtual ContextBar* contextBar() const = 0;
    virtual QString contextHelpCommand() const = 0;
    virtual FeaturePanelAccess* csysPanel() const = 0;
    virtual const std::string& currentSheet() const = 0;
    virtual std::optional<SheetPick> currentSheetPick() const = 0;
    virtual app_features::DevelopDialog* developDialog() const = 0;
    virtual app_drawing::DimensionObjects* dimensionTool() const = 0;
    virtual QString dofText() const = 0;
    virtual DraftPanelAccess* draftPanel() const = 0;
    virtual bool drawingActive() const = 0;
    virtual app_drawing::SheetCanvas* drawingView() const = 0;
    virtual bool explodeAnimating() const = 0;
    virtual const std::vector<std::map<std::string, regen::Motion3>>& explodeFrames() const = 0;
    virtual app_drawing::ExportPanel* exportPanel() const = 0;
    virtual ExtrudePanelAccess* extrudePanel() const = 0;
    virtual bool fastForwardUiTimerForTest() = 0;
    virtual app_service::ExchangeReportWindow* fcstdReportWindow() const = 0;
    virtual EdgePanelAccess* filletPanel() const = 0;
    virtual app_features::FramePanel* framePanel() const = 0;
    virtual std::vector<std::string> freeManipGroup() const = 0;
    virtual std::optional<std::string> freeManipInstance() const = 0;
    virtual std::optional<QPointF> freeManipulatorScreen() const = 0;
    virtual GearPanelAccess* gearPanel() const = 0;
    virtual bool hasRecReport(const std::string& element) const = 0;
    virtual app_service::HelpWindow* helpWindow() const = 0;
    virtual HolePanelAccess* holePanel() const = 0;
    virtual const std::string& hoveredSketch() const = 0;
    virtual QString idleReport() const = 0;
    virtual app_drawing::ImportPanel* importPanel() const = 0;
    virtual app_service::InitialSetupWindow* initialSetupWindow() const = 0;
    virtual app_assembly::InstancePatternPanel* instancePatternPanel() const = 0;
    virtual QListWidget* interferenceList() const = 0;
    virtual QPushButton* interferenceTabSlotButton() const = 0;
    virtual bool isIdle() const = 0;
    virtual const KeyMap& keyMap() const = 0;
    virtual app_library::LibraryPanel* libraryPanel() const = 0;
    virtual app_library::LibrarySavePanel* librarySavePanel() const = 0;
    virtual LoftPanelAccess* loftPanel() const = 0;
    virtual const std::vector<api::LostReference>& lostReferences() const = 0;
    virtual std::optional<std::pair<QPointF, QPointF>> manipulatorScreen() const = 0;
    virtual app_assembly::MatePanel* matePanel() const = 0;
    virtual const std::map<std::string, regen::Motion3>& matePreview() const = 0;
    virtual const std::string& mateSeries() const = 0;
    virtual app_features::MeasurePanel* measurePanel() const = 0;
    virtual PatternPanelAccess* mirrorPanel() const = 0;
    virtual Mode mode() const = 0;
    virtual AppModel& model() = 0;
    virtual bool onlyUiTimersPendingForTest() const = 0;
    virtual void openFromCommandLine(const QStringList& arguments) = 0;
    virtual std::vector<PickTarget> orderedCandidates(const QPoint& pos, const PickTarget& first) const = 0;
    virtual FeaturePanelAccess* paramCurvePanel() const = 0;
    virtual FeaturePanelAccess* paramSurfacePanel() const = 0;
    virtual PartTool* partTool() const = 0;
    virtual PatternPanelAccess* patternPanel() const = 0;
    virtual void placeOnScreen(const QRect& available) = 0;
    virtual WindowPlacement placement(const QRect& available) const = 0;
    virtual app_features::PlatesDialog* platesDialog() const = 0;
    virtual FeaturePanelAccess* pointPanel() const = 0;
    virtual FeaturePanelAccess* sketch3dPanel() const = 0;
    virtual app_widgets::PanelFloat* propertiesFloat() const = 0;
    virtual app_features::PropertiesPanel* propertiesPanel() const = 0;
    virtual void pruneOldVersions() = 0;
    virtual app_service::RecReportWindow* recReportWindow() const = 0;
    virtual int recoveryWindow() const = 0;
    virtual RefGeomPanelAccess* refAxisPanel() const = 0;
    virtual RefGeomPanelAccess* refPlanePanel() const = 0;
    virtual void refreshCommandTexts() = 0;
    virtual app_features::RepairPanel* repairPanel() const = 0;
    virtual app_service::ReportWindow* reportWindow() const = 0;
    virtual void resetForTest() = 0;
    virtual void restoreSeparateWindows(const std::vector<QRect>& screens, const QRect& primary) = 0;
    virtual QStringList restartPaths() const = 0;
    virtual RevolvePanelAccess* revolvePanel() const = 0;
    virtual RibPanelAccess* ribPanel() const = 0;
    virtual QToolButton* ribbonButton(const QString& name) const = 0;
    virtual std::string sectionHoverKind() const = 0;
    virtual app_features::SectionPanel* sectionPanel() const = 0;
    virtual std::string selectedView() const = 0;
    virtual std::optional<QRectF> selectionBox() const = 0;
    virtual SelectionFilter selectionFilter() const = 0;
    virtual const api::SelectionPreview* selectionGhost() const = 0;
    virtual const api::SelectionPreview* selectionPreview(bool* pending = nullptr) const = 0;
    virtual void setDataDirForTest(const QString& dir) = 0;
    virtual void setExplodeAnimationMs(int ms) = 0;
    virtual void setExplodeClockForTest(std::function<qint64()> clock) = 0;
    virtual void setRegenCacheDirForTest(const QString& dir) = 0;
    virtual void setSelectionFilter(SelectionFilter f) = 0;
    virtual void setTestGeometryForTest(const QRect& geometry) = 0;
    virtual void setTestPrintTarget(const QString& pdfPath) = 0;
    virtual app_service::DocumentSettingsPanel* settingsPanel() const = 0;
    virtual app_features::SheetBendPanel* sheetBendPanel() const = 0;
    virtual std::vector<SheetPick> sheetCandidates(const Point2& at) const = 0;
    virtual app_features::SheetCornerPanel* sheetCornerPanel() const = 0;
    virtual app_features::SheetCutPanel* sheetCutPanel() const = 0;
    virtual app_features::SheetFlangePanel* sheetFlangePanel() const = 0;
    virtual app_features::SheetFormPanel* sheetFormPanel() const = 0;
    virtual app_drawing::MarkObjects* sheetMarkTool() const = 0;
    virtual app_features::SheetMeasurePanel* sheetMeasurePanel() const = 0;
    virtual app_features::SheetMetalPanel* sheetMetalPanel() const = 0;
    virtual QString sheetPickCaption(const SheetPick& p) const = 0;
    virtual app_drawing::TableObjects* sheetTableTool() const = 0;
    virtual app_drawing::TextObjects* sheetTextTool() const = 0;
    virtual app_features::SheetWallPanel* sheetWallPanel() const = 0;
    virtual ShellPanelAccess* shellPanel() const = 0;
    virtual app_features::ShellSheetsDialog* shellSheetsDialog() const = 0;
    virtual bool showsFlat() const = 0;
    virtual QList<int> sidePanelSizesForTest() const = 0;
    virtual app_sketch::SketchEditor* sketchEditor() const = 0;
    virtual app_library::SolutionRecorder* solutionRecorder() const = 0;
    virtual app_library::SolutionWizard* solutionWizard() const = 0;
    virtual app_drawing::SheetCanvas* specView() const = 0;
    virtual bool specificationActive() const = 0;
    virtual bool startInitialSetup(QLocale::Territory territory, int contentVersion) = 0;
    virtual SweepPanelAccess* sweepPanel() const = 0;
    virtual bool tabPicking() const = 0;
    virtual TabSlotPanelAccess* tabSlotPanel() const = 0;
    virtual QRect testGeometryForTest() const = 0;
    virtual ThreadPanelAccess* threadPanel() const = 0;
    virtual QStringList toastHistory() const = 0;
    virtual ToastHost* toastHost() const = 0;
    virtual std::vector<ToastView> toastViews() const = 0;
    virtual QStringList toasts() const = 0;
    virtual QAction* toolVariant(const QString& name) const = 0;
    virtual app_features::FeatureTree* tree() const = 0;
    virtual app_widgets::PanelFloat* treeFloat() const = 0;
    virtual const std::string& treeHighlight() const = 0;
    virtual app_sketch::UnderlayPanel* underlayPanel() const = 0;
    virtual app_sketch::VectorImportPanel* vectorImportPanel() const = 0;
    virtual bool unfolded() const = 0;
    virtual bool updateExitRequested() const = 0;
    virtual app_service::UpdateWindow* updateWindow() const = 0;
    virtual app_widgets::PanelFloat* variablesFloat() const = 0;
    virtual app_features::VariablesPanel* variablesPanel() const = 0;
    virtual QString versionsDir() const = 0;
    virtual bool viewPlanePicking() const = 0;
    virtual QMenu* viewSpaceMenu() const = 0;
    virtual View* viewport() const = 0;
    virtual app_assembly::WeldPanel* weldPanel() const = 0;
};

std::vector<MainWindowAccess::SheetPick> sheetPickOrder(const std::vector<std::pair<std::string, std::vector<std::string>>>& toolObjects,
                                                        const std::vector<std::string>& views);

}
