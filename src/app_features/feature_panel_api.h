// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "api/features_types.h"
#include "app_widgets/captions.h"
#include "app_widgets/check_list.h"
#include "app_widgets/choice_box.h"
#include "app_features/command_panel.h"
#include "app_widgets/dimension_field_api.h"
#include "app_widgets/expr_field_api.h"
#include "app_widgets/messages.h"
#include "app_widgets/selection_field_api.h"
#include "app_widgets/selection_field_widget_api.h"
#include "app_widgets/selection_items_api.h"
#include "app_widgets/pick_target.h"
#include "app_features/feature_panel_access.h"
#include "app_features/length_manipulator.h"
#include "doc/types.h"
#include "base_json/json.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "gear/involute.h"

#include <QMetaObject>
#include <QObject>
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
class QToolButton;
class QTreeWidget;
class QWidget;

namespace construe::app_widgets {
class DimensionField;
class SelectionField;
}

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

struct FeaturePanelCarry {
    std::optional<std::string> editing;
    QString title;
    std::string sketch;
    std::optional<std::vector<std::string>> regions;
    std::string operation;
};
struct FeaturePanelTreePick {
    std::optional<PickTarget> target;
    std::string feature;
};
struct SketchPreselection {
    std::optional<std::string> sketch;
    std::optional<PickTarget> base;
};

struct PanelPreselection {
    std::vector<PickTarget> taken;
    bool contextDropped = false;
};

CONSTRUE_APP_FEATURES_API std::optional<PickTarget> treeRowTarget(const doc::Element& el, const QString& kind, const std::string& id, bool featureAsPlane);

CONSTRUE_APP_FEATURES_API bool aboveInTree(const doc::Element& el, const std::string& id, const std::optional<std::string>& editing);

CONSTRUE_APP_FEATURES_API std::string pickFeature(const PickTarget& t);

CONSTRUE_APP_FEATURES_API SketchPreselection preselectSketch(const doc::Element& el, const std::vector<std::string>& treeFeatures, const std::set<PickTarget>& view,
                                   const std::optional<std::string>& treePlane, const std::function<std::optional<std::string>()>& aboveMarker);

inline constexpr double MANIP_BLEND_MIN_MM = 0.01;

CONSTRUE_APP_FEATURES_API std::optional<PickTarget> selectionBase(const std::set<PickTarget>& view, const std::optional<std::string>& treePlane);

CONSTRUE_APP_FEATURES_API std::optional<bool> paramMessage(const std::vector<regen::Message>& messages, const std::string& param);

CONSTRUE_APP_FEATURES_API std::optional<std::string> errorParamPath(const Error& e);

CONSTRUE_APP_FEATURES_API bool isContextObject(const PickTarget& t);

}

namespace construe::app_features {

class CONSTRUE_APP_FEATURES_API FeaturePanel {
public:
    virtual ~FeaturePanel();
    virtual app::CommandPanel* commandPanel() = 0;
    virtual app::FeaturePanelAccess* access() = 0;
    virtual void beginNew(const std::optional<std::string>& sketch) = 0;
    virtual void beginEdit(const std::string& featureId) = 0;
    virtual Json fullDefinition() const = 0;
    virtual bool tolerancesValid() const = 0;
    virtual QString toleranceError() const = 0;
    virtual std::vector<Json> aux() const = 0;
    virtual app_widgets::SelectionField* lastField() = 0;
    virtual void selectionChanged() = 0;
    virtual api::StateRef selectionState() const = 0;
    virtual void setSketch(const std::string& sketchId) = 0;
    virtual bool wantsBaseSketch() const = 0;
    virtual bool pick(const app::PickTarget& a0) = 0;
    virtual bool takesContextPick(const app::PickTarget& a0) const = 0;
    virtual app::CommandPanel::PickOutcome pickTree(const app::FeaturePanelTreePick& a0) = 0;
    virtual bool picksRegions() const = 0;
    virtual bool picksSurfaces() const = 0;
    virtual bool picksSketchCurves() const = 0;
    virtual void toggleRegion(const std::string& sketchId, const std::string& regionId) = 0;
    virtual void retranslateTitle(const QString& from, const QString& to) = 0;
    virtual const std::optional<std::vector<std::string>>& regions() const = 0;
    virtual app::FeaturePanelCarry carry() const = 0;
    virtual void adopt(const app::FeaturePanelCarry& c) = 0;
    virtual void clearEditing() = 0;
    virtual bool previewTimerActive() const = 0;
    virtual QTimer* previewTimerForTest() = 0;
    virtual std::string operation() const = 0;
    virtual void setPreviewMessage(const QString& text, bool error) = 0;
    virtual void markPreviewFields(const std::vector<regen::Message>& messages) = 0;
    virtual bool messageHovered() const = 0;
    virtual std::vector<std::string> targets() const = 0;
    virtual QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onPreviewRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onMessageHoverChanged(QObject* receiver, std::function<void()> slot) = 0;
};

CONSTRUE_APP_FEATURES_API app::PanelPreselection panelPreselection(const std::vector<app::PickTarget>& pre, FeaturePanel& panel,
                                                                   bool partInContext);

class CONSTRUE_APP_FEATURES_API ExtrudePanel : public FeaturePanel {
public:
    virtual ~ExtrudePanel();
    virtual app::LengthManipulatorSource* manipulator() = 0;
    virtual app::ExtrudePanelAccess* access() = 0;
    virtual bool symmetric() const = 0;
};

CONSTRUE_APP_FEATURES_API ExtrudePanel* createExtrudePanel(app::PanelModel& model, QWidget* parent = nullptr);

CONSTRUE_APP_FEATURES_API bool extrudeUpToMode(ExtrudePanel& p);

class CONSTRUE_APP_FEATURES_API RevolvePanel : public FeaturePanel {
public:
    virtual ~RevolvePanel();
    virtual app::LengthManipulatorSource* manipulator() = 0;
    virtual app::RevolvePanelAccess* access() = 0;
};

CONSTRUE_APP_FEATURES_API RevolvePanel* createRevolvePanel(app::PanelModel& model, QWidget* parent = nullptr);

CONSTRUE_APP_FEATURES_API std::optional<std::pair<Point3, Vec3>> revolveAxisWorld(RevolvePanel& p);

CONSTRUE_APP_FEATURES_API app::ChoiceBox* revolveAngleTypeBox(RevolvePanel& p);

CONSTRUE_APP_FEATURES_API void setRevolveAxisDatum(RevolvePanel& p, const std::string& axis);

class CONSTRUE_APP_FEATURES_API CoilPanel : public RevolvePanel {
public:
    virtual ~CoilPanel();
    virtual app::CoilPanelAccess* access() = 0;
    virtual QMetaObject::Connection onPathKindChosen(QObject* receiver, std::function<void(bool)> slot) = 0;
};

CONSTRUE_APP_FEATURES_API CoilPanel* createCoilPanel(app::PanelModel& model, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API EdgePanel : public FeaturePanel {
public:
    virtual ~EdgePanel();
    virtual app::LengthManipulatorSource* manipulator() = 0;
    virtual app::EdgePanelAccess* access() = 0;
    virtual void setEdges(const std::vector<std::string>& edges) = 0;
    virtual void setFaces(const std::vector<std::string>& faces) = 0;
    virtual void toggleEdge(const std::string& name) = 0;
    virtual void toggleFace(const std::string& name) = 0;
    virtual bool autoRound() const = 0;
    virtual void previewResult(const api::PreviewResult& r) = 0;
};

CONSTRUE_APP_FEATURES_API EdgePanel* createEdgePanel(app::PanelModel& model, bool fillet, QWidget* parent = nullptr);

CONSTRUE_APP_FEATURES_API std::optional<std::string> edgeManipulatorEdge(EdgePanel& p);

class CONSTRUE_APP_FEATURES_API RefGeomPanel : public FeaturePanel {
public:
    virtual ~RefGeomPanel();
    virtual app::LengthManipulatorSource* manipulator() = 0;
    virtual app::RefGeomPanelAccess* access() = 0;
    virtual void startNewMode(const std::string& mode) = 0;
    virtual void startNewFrom(const Json& def) = 0;
    virtual void setOffsetText(const QString& t) = 0;
};

CONSTRUE_APP_FEATURES_API RefGeomPanel* createRefGeomPanel(app::PanelModel& model, bool plane, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API CsysPanel : public FeaturePanel {
public:
    virtual ~CsysPanel();
    virtual void setMode(const std::string& mode) = 0;
};

CONSTRUE_APP_FEATURES_API CsysPanel* createCsysPanel(app::PanelModel& model, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API PointPanel : public FeaturePanel {
public:
    virtual ~PointPanel();
    virtual void setMode(const std::string& mode) = 0;
};

CONSTRUE_APP_FEATURES_API PointPanel* createPointPanel(app::PanelModel& model, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API ParamPanel : public FeaturePanel {
public:
    virtual ~ParamPanel();
    virtual bool surface() const = 0;
};

CONSTRUE_APP_FEATURES_API ParamPanel* createParamPanel(app::PanelModel& model, bool surface, QWidget* parent = nullptr);

CONSTRUE_APP_FEATURES_API void setParamPanelTestMode(ParamPanel& p, bool on);

class CONSTRUE_APP_FEATURES_API SweepPanel : public FeaturePanel {
public:
    virtual ~SweepPanel();
    virtual app::SweepPanelAccess* access() = 0;
    virtual void toggleEdge(const std::string& name) = 0;
    virtual bool pathActive() const = 0;
    virtual QMetaObject::Connection onPathKindChosen(QObject* receiver, std::function<void(bool)> slot) = 0;
};

CONSTRUE_APP_FEATURES_API SweepPanel* createSweepPanel(app::PanelModel& model, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API ThreadPanel : public FeaturePanel {
public:
    virtual ~ThreadPanel();
    virtual app::ThreadPanelAccess* access() = 0;
    virtual void setFace(const std::string& name, const std::string& body) = 0;
};

CONSTRUE_APP_FEATURES_API ThreadPanel* createThreadPanel(app::PanelModel& model, QWidget* parent = nullptr);

CONSTRUE_APP_FEATURES_API QToolButton* threadReverseButton(ThreadPanel& p);

CONSTRUE_APP_FEATURES_API bool threadReverseMatters(ThreadPanel& p);

class CONSTRUE_APP_FEATURES_API RibPanel : public FeaturePanel {
public:
    virtual ~RibPanel();
    virtual app::RibPanelAccess* access() = 0;
};

CONSTRUE_APP_FEATURES_API RibPanel* createRibPanel(app::PanelModel& model, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API MoldPanel : public FeaturePanel {
public:
    virtual ~MoldPanel();
};

CONSTRUE_APP_FEATURES_API MoldPanel* createMoldPanel(app::PanelModel& model, doc::FeatureType kind, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API TabSlotPanel : public FeaturePanel {
public:
    virtual ~TabSlotPanel();
    virtual app::TabSlotPanelAccess* access() = 0;
};

CONSTRUE_APP_FEATURES_API TabSlotPanel* createTabSlotPanel(app::PanelModel& model, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API GearPanel : public FeaturePanel {
public:
    virtual ~GearPanel();
    virtual app::GearPanelAccess* access() = 0;
    virtual void setFace(const std::string& name) = 0;
    virtual std::optional<gear::Params> params() const = 0;
    static long suggestedTeeth(double D, double m, double x, bool internal, bool add, double ha = 1, double c = 0.25);
};

CONSTRUE_APP_FEATURES_API GearPanel* createGearPanel(app::PanelModel& model, QWidget* parent = nullptr);
CONSTRUE_APP_FEATURES_API GearPanel* createPulleyGroovePanel(app::PanelModel& model, QWidget* parent = nullptr);

CONSTRUE_APP_FEATURES_API QToolButton* gearReverseButton(GearPanel& p);

CONSTRUE_APP_FEATURES_API bool gearReverseMatters(GearPanel& p);

class CONSTRUE_APP_FEATURES_API HolePanel : public FeaturePanel {
public:
    virtual ~HolePanel();
    virtual app::LengthManipulatorSource* manipulator() = 0;
    virtual app::HolePanelAccess* access() = 0;
    virtual void setDefaultCut(const std::string& c) = 0;
};

CONSTRUE_APP_FEATURES_API HolePanel* createHolePanel(app::PanelModel& model, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API LoftPanel : public FeaturePanel {
public:
    virtual ~LoftPanel();
    virtual app::LoftPanelAccess* access() = 0;
    virtual std::string guide() const = 0;
};

CONSTRUE_APP_FEATURES_API LoftPanel* createLoftPanel(app::PanelModel& model, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API ShellPanel : public FeaturePanel {
public:
    virtual ~ShellPanel();
    virtual app::LengthManipulatorSource* manipulator() = 0;
    virtual app::ShellPanelAccess* access() = 0;
    virtual void setFaces(const std::vector<std::string>& faces) = 0;
    virtual void toggleFace(const std::string& name) = 0;
};

CONSTRUE_APP_FEATURES_API ShellPanel* createShellPanel(app::PanelModel& model, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API DraftPanel : public FeaturePanel {
public:
    virtual ~DraftPanel();
    virtual app::DraftPanelAccess* access() = 0;
    virtual void activateFaces() = 0;
};

CONSTRUE_APP_FEATURES_API DraftPanel* createDraftPanel(app::PanelModel& model, QWidget* parent = nullptr);

class CONSTRUE_APP_FEATURES_API PatternPanel : public FeaturePanel {
public:
    virtual ~PatternPanel();
    virtual app::LengthManipulatorSource* manipulator() = 0;
    virtual app::PatternPanelAccess* access() = 0;
    virtual bool isMirror() const = 0;
    virtual void startNewMode(const std::string& mode) = 0;
    virtual bool toggleFeature(const std::string& featureId) = 0;
};

CONSTRUE_APP_FEATURES_API PatternPanel* createPatternPanel(app::PanelModel& model, bool mirror = false, QWidget* parent = nullptr);

CONSTRUE_APP_FEATURES_API std::vector<app_widgets::DimensionField*> featurePanelDimensionFields(const app::CommandPanel& p);
CONSTRUE_APP_FEATURES_API std::vector<std::pair<std::string, QWidget*>> featurePanelParamFields(const app::CommandPanel& p);

}
