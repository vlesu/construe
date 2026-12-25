// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "regen/results.h"
#include "regen/part_model.h"
#include "regen/rebuild.h"

#include "app_widgets/delete_source_api.h"
#include "app_widgets/pick_target.h"
#include "base_error/error.h"
#include "doc/types.h"
#include "base_json/json.h"

#include <QMetaObject>
#include <QtCore/qnamespace.h>
#include <QObject>
#include <QColor>
#include <QRect>
#include <QString>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

class QDialog;
class QLineEdit;
class QMenu;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;
class QWidget;

namespace construe::api {
class Session;
}

namespace construe::api {
class Session;
}

namespace construe::app {

class PanelModel;
class CommandPanel;
class DeleteSource;
class Session;
class ViewportTool;
struct TreeNodeOps;
struct TreeNodeRef;

struct FeatureTreeRole {
    enum : int { IdRole = Qt::UserRole + 1, KindRole, ElementRole, RefRole, SearchRole };
};

inline constexpr int FEATURE_TREE_STATUS_COLUMN = 1;

CONSTRUE_APP_FEATURES_API bool isTreeViewKey(int physicalKey, Qt::KeyboardModifiers modifiers);

enum class TreeElementKind { Part, Body, Assembly, Drawing, Specification };

using FeatureTreeAvailability = std::function<bool(const QString& command, TreeElementKind subject)>;
using FeatureTreeMenuHook = std::function<void(QMenu& menu, const QString& kind, const std::string& id)>;
enum class FeatureTreeSelectionCause { Replace, Add, Restore };
struct TreeRowSource {
    const doc::Element* element = nullptr;
    std::function<std::string(const std::string& body, const std::string& face)> faceBase;
    std::function<std::pair<std::string, std::string>(const std::string& body, const std::string& edge)> edgeFaceBases;
    std::function<bool(const std::string& id)> hasRow;
};

enum class TreeRowHighlight {
    None,
    Object,
    Sketch,
    FeatureGeometry,
    InstanceFaces,
    MateRefs,
    Weld,
    SectionPlane,
};

struct TreeHighlight {
    std::string id;
    QString kind;
    bool messages = false;
};

CONSTRUE_APP_FEATURES_API std::string treeRowOf(const PickTarget& t, const TreeRowSource& src);

CONSTRUE_APP_FEATURES_API bool doubleClickOpensRow(const PickTarget& t);

CONSTRUE_APP_FEATURES_API TreeRowHighlight treeRowHighlightOf(const QString& kind, const doc::Feature* f = nullptr);

CONSTRUE_APP_FEATURES_API TreeHighlight treeHighlightOf(const std::string& hovered, const QString& hoveredKind, const std::pair<std::string, QString>& pinned);

struct MultiSuppressItems {
    bool suppress = false, unsuppress = false;
};

CONSTRUE_APP_FEATURES_API MultiSuppressItems multiSuppressItems(const std::vector<bool>& suppressed);

CONSTRUE_APP_FEATURES_API std::string faceCreator(const doc::Element& el, const std::string& base);

CONSTRUE_APP_FEATURES_API std::vector<std::string> nestedSketches(const doc::Feature& f);

CONSTRUE_APP_FEATURES_API regen::FeatureResult shownFeatureStatus(const doc::Element& el, const std::string& id, const regen::FeatureResult& r);

}

namespace construe::app_features {

class CONSTRUE_APP_FEATURES_API FeatureTree {
public:
    virtual ~FeatureTree();
    virtual QTreeWidget* treeWidget() = 0;
    virtual app::DeleteSource* deleteSource() = 0;
    virtual void rebuild(const std::optional<std::string>& editing = std::nullopt) = 0;
    virtual QTreeWidgetItem* itemById(const std::string& id) const = 0;
    virtual std::vector<std::string> selectedIds(const QString& kind) const = 0;
    virtual std::optional<std::string> selectedFeature() const = 0;
    virtual std::optional<std::string> selectedAnnotation() const = 0;
    virtual std::optional<std::string> selectedInstance() const = 0;
    virtual void setFaceFeature(const std::string& id) = 0;
    virtual void setHoverFeature(const std::string& id) = 0;
    virtual bool dragging() const = 0;
    virtual void setCommandsEnabled(bool on) = 0;
    virtual void setElementSwitchBlocked(bool on) = 0;
    virtual void setAvailability(app::FeatureTreeAvailability f) = 0;
    virtual void setMenuHook(app::FeatureTreeMenuHook f) = 0;
    virtual void setReorderEnabled(bool on) = 0;
    virtual void setPartConstructionShown(bool on) = 0;
    virtual void deleteSelectedFeatures() = 0;
    virtual void toggleSuppressSelected() = 0;
    virtual std::vector<std::string> selectedFeatureIds() const = 0;
    virtual void renameSelected() = 0;
    virtual app::FeatureTreeSelectionCause selectionCause() const = 0;
    virtual void keepFirstPlaneAndFeature() = 0;
    virtual void activateNode(QTreeWidgetItem* it) = 0;
    virtual void addPart(bool sheet = false) = 0;
    virtual const std::set<std::string>& pinnedPlanes() const = 0;
    virtual QString search() const = 0;
    virtual void resetViewState() = 0;
    virtual std::vector<std::string> shownSketches() const = 0;
    virtual const std::set<std::string>& hiddenAnnotations() const = 0;
    virtual std::vector<std::string> shownBases() const = 0;
    virtual const std::set<std::string>& hiddenRefs() const = 0;
    virtual QMetaObject::Connection onPropertiesRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onRecognizeRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onCopyRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onPasteRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onEditFeature(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onRepairRequested(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onFreeformReassignRequested(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onEditSection(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onEditAnnotation(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onSheetSelected(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onViewSelected(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onViewMenuRequested(QObject* receiver, std::function<void(const QString&, const QPoint&)> slot) = 0;
    virtual QMetaObject::Connection onOpenInstance(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onEditInContext(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onInstanceProperties(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onEditMate(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onEditWeld(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onEditInstancePattern(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onDrawingPanelRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onAddAssemblyRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onConvertPartRequested(QObject* receiver, std::function<void(const QString&, bool)> slot) = 0;
    virtual QMetaObject::Connection onShellSheetsRequested(QObject* receiver, std::function<void(const QString&, const QString&)> slot) = 0;
    virtual QMetaObject::Connection onPlatesRequested(QObject* receiver, std::function<void(const QString&, const QString&)> slot) = 0;
    virtual QMetaObject::Connection onDevelopRequested(QObject* receiver, std::function<void(const QString&, const QString&)> slot) = 0;
    virtual QMetaObject::Connection onDevelopInstancesRequested(QObject* receiver, std::function<void(const QStringList&)> slot) = 0;
    virtual QMetaObject::Connection onUpdateGeneratedRequested(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onEditSketch(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onSketchOnPlane(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onViewKeyPressed(QObject* receiver, std::function<void(QKeyEvent*)> slot) = 0;
    virtual QMetaObject::Connection onNormalToRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onExportInCsysRequested(QObject* receiver, std::function<void(const QString&, bool)> slot) = 0;
    virtual QMetaObject::Connection onFrameWeldsRequested(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onSolidFromSurfaceRequested(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onSketchFromCurveRequested(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onExtrudeSketch(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onRevolveSketch(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onOriginHiddenChanged(QObject* receiver, std::function<void(bool)> slot) = 0;
    virtual QMetaObject::Connection onUndoableDone(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onFeaturesDeleted(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onMessage(QObject* receiver, std::function<void(const QString&, bool)> slot) = 0;
    virtual QMetaObject::Connection onCommandFailed(QObject* receiver, std::function<void(const construe::Error&, const QString&)> slot) = 0;
    virtual QMetaObject::Connection onSelectionPicked(QObject* receiver, std::function<void(const QPoint&)> slot) = 0;
    virtual QMetaObject::Connection onPlaneHovered(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onFeatureHovered(QObject* receiver, std::function<void(const QString&, const QString&)> slot) = 0;
    virtual QMetaObject::Connection onPinnedPlanesChanged(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onVisibilityChanged(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onBaseVisibilityChanged(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onRefVisibilityChanged(QObject* receiver, std::function<void()> slot) = 0;
};

CONSTRUE_APP_FEATURES_API FeatureTree* createFeatureTree(app::PanelModel& model, QWidget* parent = nullptr);
CONSTRUE_APP_FEATURES_API QMetaObject::Connection onSolidFromSurfaceOpRequested(FeatureTree& tree, QObject* receiver,
                                                                                std::function<void(const QString&, const QString&)> slot);

CONSTRUE_APP_FEATURES_API QRect featureTreeRollbackBarRect(const FeatureTree& t);
CONSTRUE_APP_FEATURES_API int featureTreeGapYStart(const FeatureTree& t);
CONSTRUE_APP_FEATURES_API int featureTreeGapYEnd(const FeatureTree& t);
CONSTRUE_APP_FEATURES_API std::optional<int> featureTreeGapYAfter(const FeatureTree& t, const QString& featureName);
CONSTRUE_APP_FEATURES_API std::optional<int> featureTreeGapYBefore(const FeatureTree& t, const QString& featureName);
CONSTRUE_APP_FEATURES_API std::string featureTreeHoverFeature(const FeatureTree& t);
CONSTRUE_APP_FEATURES_API std::string featureTreeFaceFeature(const FeatureTree& t);
CONSTRUE_APP_FEATURES_API bool featureTreeSketchShown(const FeatureTree& t, const std::string& id);
CONSTRUE_APP_FEATURES_API void featureTreeHideReference(FeatureTree& t);
CONSTRUE_APP_FEATURES_API void setFeatureTreeTestMode(FeatureTree& t, bool on);
CONSTRUE_APP_FEATURES_API bool featureTreeRollbackBarShown(const FeatureTree& t);
CONSTRUE_APP_FEATURES_API QColor featureTreeRollbackBarColor(const FeatureTree& t);
CONSTRUE_APP_FEATURES_API std::set<QString> featureTreeSelectionKeys(const FeatureTree& t);

}
