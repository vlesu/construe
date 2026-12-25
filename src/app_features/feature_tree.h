// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/feature_tree_api.h"
#include "app_widgets/delete_source_api.h"

#include "app_widgets/pick_target.h"
#include "app_widgets/busy_indicator_api.h"
#include "api/core.h"
#include "api_sheet/sheet_metal.h"
#include "base_error/error.h"
#include "doc/types.h"
#include "base_json/json.h"

#include <QTreeWidget>

namespace construe::api {
class Session;
}

class QLineEdit;
class QToolButton;

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

class QMenu;

namespace construe::app {

struct TreeNodeRef;

class PanelModel;
struct TreeNodeOps;

class FeatureTree : public QTreeWidget, public DeleteSource {
    Q_OBJECT
public:
    using SelectionCause = FeatureTreeSelectionCause;
    using MenuHook = FeatureTreeMenuHook;
    using Availability = FeatureTreeAvailability;
    enum Role { IdRole = FeatureTreeRole::IdRole, KindRole, ElementRole, RefRole, SearchRole };
    static constexpr int STATUS_COLUMN = FEATURE_TREE_STATUS_COLUMN;

    explicit FeatureTree(PanelModel& model, QWidget* parent = nullptr);

    void rebuild(const std::optional<std::string>& editing = std::nullopt);
    QTreeWidgetItem* itemByName(const QString& name) const;
    QTreeWidgetItem* itemById(const std::string& id) const;
    QTreeWidgetItem* activeElementItem() const;
    std::optional<std::string> selectedId(const QString& kind) const;
    std::vector<std::string> selectedIds(const QString& kind) const;
    std::optional<std::string> selectedFeature() const { return selectedId("feature"); }
    std::optional<std::string> selectedPlane() const { return selectedId("plane"); }
    std::optional<std::string> selectedAxis() const { return selectedId("axis"); }
    std::optional<std::string> selectedElement() const { return selectedId("element"); }
    std::optional<std::string> selectedSection() const { return selectedId("section"); }
    std::optional<std::string> selectedAnnotation() const { return selectedId("annotation"); }
    std::optional<std::string> selectedInstance() const { return selectedId("instance"); }
    std::optional<std::string> selectedMate() const { return selectedId("mate"); }
    std::optional<std::string> selectedWeld() const { return selectedId("weld"); }
    std::optional<std::string> selectedInstancePattern() const { return selectedId("instancePattern"); }
    QRect rollbackBarRect() const;
    bool rollbackBarShown() const { return hasRollbackBar(); }
    QColor rollbackBarColor() const;
    void setFaceFeature(const std::string& id);
    void setHoverFeature(const std::string& id);
    const std::string& hoverFeature() const { return hoverFeature_; }
    const std::string& faceFeature() const { return faceFeature_; }
    bool dragging() const { return draggingBar_ || draggingRow_ || draggingInstance_ || draggingElement_; }
    std::optional<int> gapYAfter(const QString& featureName) const;
    int gapYStart() const;
    int gapYEnd() const;
    void setCommandsEnabled(bool on) { commandsEnabled_ = on; }
    void setElementSwitchBlocked(bool on) { elementSwitchBlocked_ = on; }
    bool openSketchKept(const std::string& id);
    bool rollbackKept(const doc::Rollback& rb);
    enum class DependentsChoice { WithDependents, OnlySelected, Cancel };
    DependentsChoice askDeleteDependents(const std::vector<TreeNodeRef>& deps, size_t removed);
    static std::vector<TreeNodeRef> driveWheelInstances(const doc::Element& el, const std::vector<TreeNodeRef>& removed);
    DependentsChoice askDeleteDriveWheels(size_t wheels);
    void setAvailability(Availability f) { available_ = std::move(f); }
    void setMenuHook(MenuHook f) { menuHook_ = std::move(f); }
    void setReorderEnabled(bool on) { reorderEnabled_ = on; }
    void setPartConstructionShown(bool on) {
        if (on == partConstruction_) return;
        partConstruction_ = on;
        rebuild();
    }
    std::optional<int> gapYBefore(const QString& featureName) const;
    void deleteSelectedFeatures();
    bool canDelete() const override { return commandsEnabled_ && !selectedItems().isEmpty(); }
    void deleteSelection() override { deleteSelectedFeatures(); }
    void toggleSuppressSelected();
    void setSelectedSuppressed(bool on);
    void addSuppressWithDependents(QMenu& menu, const std::vector<std::string>& ids, bool suppress, bool unsuppress);
    std::vector<std::string> selectedFeatureIds() const { return selectedIds("feature"); }
    void renameSelected();
    void renameNode(const QString& key);
    SelectionCause selectionCause() const { return selCause_; }
    std::set<QString> selectionKeys() const;
    void keepFirstPlaneAndFeature();
    void activateNode(QTreeWidgetItem* it);
    void addPart(bool sheet = false);
signals:
    void propertiesRequested();
    void recognizeRequested();
    void copyRequested();
    void pasteRequested();
public:
    const std::set<std::string>& pinnedPlanes() const { return pinnedPlanes_; }
    void setBasisPinned(const std::string& id, bool pinned);
    bool originHidden() const { return originHidden_; }
    void setSearch(const QString& query);
    QString search() const { return query_; }
    QLineEdit* searchField() const { return searchField_; }
    bool testMode = false;
    int collapseAll();
    QToolButton* collapseButton() const { return collapseButton_; }
    void resetViewState();
    std::vector<std::string> shownSketches() const;
    bool sketchShown(const std::string& id) const;
    void setSketchShown(const std::string& id, bool shown);
    const std::set<std::string>& hiddenAnnotations() const { return hiddenAnnotations_; }
    void setAnnotationHidden(const std::string& id, bool hidden);
    std::vector<std::string> shownBases() const;
    void setBaseShown(const std::string& id, bool shown);
    const std::set<std::string>& hiddenRefs() const { return hiddenRefs_; }
    void setRefHidden(const std::string& id, bool hidden);
    void hideReferenceGeometry();

signals:
    void editFeature(const QString& id);
    void repairRequested(const QString& id);
    void freeformReassignRequested(const QString& row);
    void editSection(const QString& id);
    void editAnnotation(const QString& id);
    void sheetSelected(const QString& id);
    void viewSelected(const QString& id);
    void viewMenuRequested(const QString& id, const QPoint& globalPos);
    void openInstance(const QString& instanceId);
    void editInContext(const QString& instanceId);
    void instanceProperties(const QString& instanceId);
    void editMate(const QString& id);
    void editWeld(const QString& id);
    void editInstancePattern(const QString& id);
    void drawingPanelRequested();
    void addAssemblyRequested();
    void convertPartRequested(const QString& id, bool toSheet);
    void shellSheetsRequested(const QString& source, const QString& assembly);
    void platesRequested(const QString& source, const QString& assembly);
    void developRequested(const QString& source, const QString& assembly);
    void developInstancesRequested(const QStringList& instances);
    void updateGeneratedRequested(const QString& assembly);
    void editSketch(const QString& id);
    void sketchOnPlane(const QString& planeId);
    void viewKeyPressed(QKeyEvent* e);
    void normalToRequested();
    void exportInCsysRequested(const QString& csys, bool step);
    void frameWeldsRequested(const QString& frame);
    void solidFromSurfaceRequested(const QString& surface);
    void solidFromSurfaceOpRequested(const QString& surface, const QString& operation);
    void sketchFromCurveRequested(const QString& curve);
    void extrudeSketch(const QString& sketchId);
    void revolveSketch(const QString& sketchId);
    void originHiddenChanged(bool hidden);
    void axisClicked(const QString& axisId);
    void undoableDone(const QString& text);
    void featuresDeleted(const QString& text);
    void message(const QString& text, bool error);
    void commandFailed(const construe::Error& e, const QString& text = QString());
    void selectionPicked(const QPoint& at);
    void planeHovered(const QString& planeId);
    void featureHovered(const QString& featureId, const QString& kind);
    void pinnedPlanesChanged();
    void visibilityChanged();
    void baseVisibilityChanged();
    void refVisibilityChanged();

protected:
    void paintEvent(QPaintEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    bool event(QEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;

private:
    void pinEye(QTreeWidgetItem* it, const char* kind) const;
    bool writeVisible(const std::string& id, bool shown);
    void syncVisibility();
    void folderToggled(QTreeWidgetItem* it, bool collapsed);
    bool dropIntoFolder(QTreeWidgetItem* dragged, const QPoint& at);
    void addCutPlanItem(QMenu& menu, const std::vector<std::string>& elements, const std::string& file,
                        const std::function<QAction*(QAction*, const char*, std::optional<TreeElementKind>)>& rule);
    QLineEdit* searchField_ = nullptr;
    QToolButton* collapseButton_ = nullptr;
    QString query_;
    void createSearchField();
    void applySearch();
    void placeSearchField();
    void openRenameField(QTreeWidgetItem* it, const TreeNodeOps* ops);
    SelectionCause selCause_ = SelectionCause::Replace;
    std::string lastActive_;
    std::vector<std::pair<QTreeWidgetItem*, std::string>> rows() const;
    int bottomOf(QTreeWidgetItem* it) const;
    int barY() const;
    bool hasRollbackBar() const;
    std::vector<QTreeWidgetItem*> elementSiblings() const;
    int elementGapY(const std::vector<QTreeWidgetItem*>& sib, int gap) const;
    int elementGapAt(const std::vector<QTreeWidgetItem*>& sib, int y) const;
    void sendElementMove(const std::vector<QTreeWidgetItem*>& sib, int gap);
    struct ElementSlot {
        int y = 0;
        std::string group, before;
        QRect onto;
    };
    QTreeWidgetItem* pressedNode() const;
    bool pressNested() const;
    std::vector<ElementSlot> elementSlots() const;
    static int elementSlotAt(const std::vector<ElementSlot>& places, int y);
    void sendElementPlace(const ElementSlot& slot);
    int gapIndexAt(int y) const;
    int gapY(int gap) const;
    void sendRollbackForGap(int gap);
    std::vector<std::string> rowBlock(QTreeWidgetItem* row) const;
    void sendMoveForGap(int gap);
    std::vector<QTreeWidgetItem*> instanceRows() const;
    int instanceGapY(int gap) const;
    int instanceGapAt(int y) const;
    std::optional<std::pair<std::string, Status>> instanceDropAt(int gap) const;
    bool activateElementOf(QTreeWidgetItem* it);
    void forSelected(const QString& kind, const char* undoKey, const std::function<Status(const std::string&)>& f);
    bool addShowHide(QMenu& menu, QTreeWidgetItem* it);
    QString nodeCaption(QTreeWidgetItem* it) const;
    void openItem(QTreeWidgetItem* it);
    static QString expandKey(const QTreeWidgetItem* it);

    const std::map<std::string, api_sheet::WeldInfo>& weldInfos();
    PanelModel& model_;
    std::optional<std::string> lastEditing_;
    api::SessionPtr weldMirror_;
    std::optional<Result<std::vector<api_sheet::WeldInfo>>> weldFound_;
    std::unique_ptr<app_widgets::BusyTask> weldTask_;
    std::map<std::string, api_sheet::WeldInfo> weldInfos_;
    std::optional<std::pair<uint64_t, const void*>> weldInfosOf_;
    bool draggingBar_ = false;
    int dragY_ = 0;
    Availability available_;
    MenuHook menuHook_;
    bool commandsEnabled_ = true;
    bool elementSwitchBlocked_ = false;
    std::string hoverFeature_;
    std::string faceFeature_;
    bool reorderEnabled_ = true;
    QTreeWidgetItem* pressRow_ = nullptr;
    QPoint pressPos_;
    bool draggingRow_ = false;
    std::string pressInstance_;
    bool draggingInstance_ = false;
    std::string pressElement_;
    bool draggingElement_ = false;
    bool pressGroup_ = false;
    bool partConstruction_ = false;
    std::set<QString> expanded_, collapsed_;
    std::set<std::string> pinnedPlanes_;
    bool originHidden_ = false;
    std::set<std::string> shownBases_;
    std::map<std::string, bool> sketchShown_;
    std::set<std::string> hiddenAnnotations_;
    std::set<std::string> hiddenRefs_;
};

}
