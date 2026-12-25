// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/appearance_block_api.h"
#include "app_features/develop_dialog_api.h"
#include "app_features/feature_dims_api.h"
#include "app_features/feature_panel_api.h"
#include "app_features/feature_panel_frame_api.h"
#include "app_features/feature_panel_sheet_api.h"
#include "app_features/feature_panel_sketch3d_api.h"
#include "app_features/feature_tree_api.h"
#include "app_features/freeform_panel_api.h"
#include "app_features/freeform_tool_api.h"
#include "app_features/measure_panel_api.h"
#include "app_features/plates_dialog_api.h"
#include "app_features/pmi_panel_api.h"
#include "app_features/properties_panel_api.h"
#include "app_features/repair_panel_api.h"
#include "app_features/section_panel_api.h"
#include "app_features/shell_sheets_dialog_api.h"
#include "app_features/slot_tree_api.h"
#include "app_features/variables_panel_api.h"
#include "gear/involute.h"

#include <QObject>

#include <memory>
#include <type_traits>
#include <utility>

namespace construe::app_features::detail {

template <class A, class T>
A* adapt(T* impl) {
    auto* a = new A(impl);
    QObject::connect(impl, &QObject::destroyed, [a] { delete a; });
    return a;
}

template <class I, class T>
class FeaturePanelFwd : public I {
public:
    explicit FeaturePanelFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().commandPanel()) commandPanel() override { return this->impl_; }
    decltype(std::declval<I&>().access()) access() override { return this->impl_; }
    void beginNew(const std::optional<std::string>& sketch) override { return this->impl_->beginNew(sketch); }
    void beginEdit(const std::string& featureId) override { return this->impl_->beginEdit(featureId); }
    Json fullDefinition() const override { return this->impl_->fullDefinition(); }
    bool tolerancesValid() const override { return this->impl_->tolerancesValid(); }
    QString toleranceError() const override { return this->impl_->toleranceError(); }
    std::vector<Json> aux() const override { return this->impl_->aux(); }
    app_widgets::SelectionField* lastField() override { return this->impl_->lastField(); }
    void selectionChanged() override { return this->impl_->selectionChanged(); }
    api::StateRef selectionState() const override { return this->impl_->selectionState(); }
    void setSketch(const std::string& sketchId) override { return this->impl_->setSketch(sketchId); }
    bool wantsBaseSketch() const override { return this->impl_->wantsBaseSketch(); }
    bool pick(const app::PickTarget& a0) override { return this->impl_->pick(a0); }
    bool takesContextPick(const app::PickTarget& a0) const override { return this->impl_->takesContextPick(a0); }
    app::CommandPanel::PickOutcome pickTree(const app::FeaturePanelTreePick& a0) override { return this->impl_->pickTree(a0); }
    bool picksRegions() const override { return this->impl_->picksRegions(); }
    bool picksSurfaces() const override { return this->impl_->picksSurfaces(); }
    bool picksSketchCurves() const override { return this->impl_->picksSketchCurves(); }
    void toggleRegion(const std::string& sketchId, const std::string& regionId) override { return this->impl_->toggleRegion(sketchId, regionId); }
    void retranslateTitle(const QString& from, const QString& to) override { return this->impl_->retranslateTitle(from, to); }
    const std::optional<std::vector<std::string>>& regions() const override { return this->impl_->regions(); }
    app::FeaturePanelCarry carry() const override { return this->impl_->carry(); }
    void adopt(const app::FeaturePanelCarry& c) override { return this->impl_->adopt(c); }
    void clearEditing() override { return this->impl_->clearEditing(); }
    bool previewTimerActive() const override { return this->impl_->previewTimerActive(); }
    QTimer* previewTimerForTest() override { return this->impl_->previewTimerForTest(); }
    std::string operation() const override { return this->impl_->operation(); }
    void setPreviewMessage(const QString& text, bool error) override { return this->impl_->setPreviewMessage(text, error); }
    void markPreviewFields(const std::vector<regen::Message>& messages) override { return this->impl_->markPreviewFields(messages); }
    bool messageHovered() const override { return this->impl_->messageHovered(); }
    std::vector<std::string> targets() const override { return this->impl_->targets(); }
    QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::accepted, receiver, std::move(slot));
    }
    QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::cancelled, receiver, std::move(slot));
    }
    QMetaObject::Connection onPreviewRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::previewRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onMessageHoverChanged(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::messageHoverChanged, receiver, std::move(slot));
    }

protected:
    T* impl_;
};

template <class I, class T>
class ExtrudePanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    decltype(std::declval<I&>().manipulator()) manipulator() override { return this->impl_; }
    decltype(std::declval<I&>().access()) access() override { return this->impl_; }
    bool symmetric() const override { return this->impl_->symmetric(); }
};

template <class I, class T>
class RevolvePanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    decltype(std::declval<I&>().manipulator()) manipulator() override { return this->impl_; }
    decltype(std::declval<I&>().access()) access() override { return this->impl_; }
};

template <class I, class T>
class CoilPanelFwd : public RevolvePanelFwd<I, T> {
public:
    using RevolvePanelFwd<I, T>::RevolvePanelFwd;
    decltype(std::declval<I&>().access()) access() override { return this->impl_; }
    QMetaObject::Connection onPathKindChosen(QObject* receiver, std::function<void(bool)> slot) override {
        return QObject::connect(this->impl_, &T::pathKindChosen, receiver, std::move(slot));
    }
};

template <class I, class T>
class EdgePanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    decltype(std::declval<I&>().manipulator()) manipulator() override { return this->impl_; }
    decltype(std::declval<I&>().access()) access() override { return this->impl_; }
    void setEdges(const std::vector<std::string>& edges) override { return this->impl_->setEdges(edges); }
    void setFaces(const std::vector<std::string>& faces) override { return this->impl_->setFaces(faces); }
    void toggleEdge(const std::string& name) override { return this->impl_->toggleEdge(name); }
    void toggleFace(const std::string& name) override { return this->impl_->toggleFace(name); }
    bool autoRound() const override { return this->impl_->autoRound(); }
    void previewResult(const api::PreviewResult& r) override { return this->impl_->previewResult(r); }
};

template <class I, class T>
class RefGeomPanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    decltype(std::declval<I&>().manipulator()) manipulator() override { return this->impl_; }
    decltype(std::declval<I&>().access()) access() override { return this->impl_; }
    void startNewMode(const std::string& mode) override { return this->impl_->startNewMode(mode); }
    void startNewFrom(const Json& def) override { return this->impl_->startNewFrom(def); }
    void setOffsetText(const QString& t) override { return this->impl_->setOffsetText(t); }
};

template <class I, class T>
class CsysPanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    void setMode(const std::string& mode) override { return this->impl_->setMode(mode); }
};

template <class I, class T>
class PointPanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    void setMode(const std::string& mode) override { return this->impl_->setMode(mode); }
};

template <class I, class T>
class ParamPanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    bool surface() const override { return this->impl_->surface(); }
};

template <class I, class T>
class SweepPanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    decltype(std::declval<I&>().access()) access() override { return this->impl_; }
    void toggleEdge(const std::string& name) override { return this->impl_->toggleEdge(name); }
    bool pathActive() const override { return this->impl_->pathActive(); }
    QMetaObject::Connection onPathKindChosen(QObject* receiver, std::function<void(bool)> slot) override {
        return QObject::connect(this->impl_, &T::pathKindChosen, receiver, std::move(slot));
    }
};

template <class I, class T>
class ThreadPanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    decltype(std::declval<I&>().access()) access() override { return this->impl_; }
    void setFace(const std::string& name, const std::string& body) override { return this->impl_->setFace(name, body); }
};

template <class I, class T>
class RibPanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    decltype(std::declval<I&>().access()) access() override { return this->impl_; }
};

template <class I, class T>
class TabSlotPanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    decltype(std::declval<I&>().access()) access() override { return this->impl_; }
};

template <class I, class T>
class GearPanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    decltype(std::declval<I&>().access()) access() override { return this->impl_; }
    void setFace(const std::string& name) override { return this->impl_->setFace(name); }
    std::optional<gear::Params> params() const override { return this->impl_->params(); }
};

template <class I, class T>
class HolePanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    decltype(std::declval<I&>().manipulator()) manipulator() override { return this->impl_; }
    decltype(std::declval<I&>().access()) access() override { return this->impl_; }
    void setDefaultCut(const std::string& c) override { return this->impl_->setDefaultCut(c); }
};

template <class I, class T>
class LoftPanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    decltype(std::declval<I&>().access()) access() override { return this->impl_; }
    std::string guide() const override { return this->impl_->guide(); }
};

template <class I, class T>
class ShellPanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    decltype(std::declval<I&>().manipulator()) manipulator() override { return this->impl_; }
    decltype(std::declval<I&>().access()) access() override { return this->impl_; }
    void setFaces(const std::vector<std::string>& faces) override { return this->impl_->setFaces(faces); }
    void toggleFace(const std::string& name) override { return this->impl_->toggleFace(name); }
};

template <class I, class T>
class DraftPanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    decltype(std::declval<I&>().access()) access() override { return this->impl_; }
    void activateFaces() override { return this->impl_->activateFaces(); }
};

template <class I, class T>
class PatternPanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    decltype(std::declval<I&>().manipulator()) manipulator() override { return this->impl_; }
    decltype(std::declval<I&>().access()) access() override { return this->impl_; }
    bool isMirror() const override { return this->impl_->isMirror(); }
    void startNewMode(const std::string& mode) override { return this->impl_->startNewMode(mode); }
    bool toggleFeature(const std::string& featureId) override { return this->impl_->toggleFeature(featureId); }
};

template <class I, class T>
class FramePanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    std::vector<std::string> skeletonSketches() const override { return this->impl_->skeletonSketches(); }
    const std::vector<app::FramePanelGroup>& groups() const override { return this->impl_->groups(); }
    Json plates() const override { return this->impl_->plates(); }
    const std::string& currentSheet() const override { return this->impl_->currentSheet(); }
};

template <class I, class T>
class SheetPanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
};

template <class I, class T>
class SheetMetalPanelFwd : public SheetPanelFwd<I, T> {
public:
    using SheetPanelFwd<I, T>::SheetPanelFwd;
};

template <class I, class T>
class SheetWallPanelFwd : public SheetPanelFwd<I, T> {
public:
    using SheetPanelFwd<I, T>::SheetPanelFwd;
};

template <class I, class T>
class SheetCornerPanelFwd : public SheetPanelFwd<I, T> {
public:
    using SheetPanelFwd<I, T>::SheetPanelFwd;
    void setFaces(const std::vector<std::string>& faces) override { return this->impl_->setFaces(faces); }
    const std::vector<std::string>& faces() const override { return this->impl_->faces(); }
};

template <class I, class T>
class SheetFlangePanelFwd : public SheetPanelFwd<I, T> {
public:
    using SheetPanelFwd<I, T>::SheetPanelFwd;
    decltype(std::declval<I&>().manipulator()) manipulator() override { return this->impl_; }
    void setEdges(const std::vector<std::string>& edges) override { return this->impl_->setEdges(edges); }
    const std::vector<std::string>& edges() const override { return this->impl_->edges(); }
    void setHemMode(bool on) override { return this->impl_->setHemMode(on); }
    bool hemMode() const override { return this->impl_->hemMode(); }
};

template <class I, class T>
class SheetBendPanelFwd : public SheetPanelFwd<I, T> {
public:
    using SheetPanelFwd<I, T>::SheetPanelFwd;
    void setJogMode(bool on) override { return this->impl_->setJogMode(on); }
    bool jogMode() const override { return this->impl_->jogMode(); }
};

template <class I, class T>
class SheetFormPanelFwd : public SheetPanelFwd<I, T> {
public:
    using SheetPanelFwd<I, T>::SheetPanelFwd;
};

template <class I, class T>
class SheetCutPanelFwd : public SheetPanelFwd<I, T> {
public:
    using SheetPanelFwd<I, T>::SheetPanelFwd;
};

template <class I, class T>
class Sketch3dPanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
    void place(const app::Sketch3dPlace& p) override { return this->impl_->place(p); }
    void finishChain() override { return this->impl_->finishChain(); }
    bool chainActive() const override { return this->impl_->chainActive(); }
    void previewSolved(sketch::SketchStatus status, int dof, const std::map<std::string, Point3>& points) override { return this->impl_->previewSolved(status, dof, points); }
    std::string tool() const override { return this->impl_->tool(); }
    void setTool(const std::string& t) override { return this->impl_->setTool(t); }
    bool apply(const std::string& command) override { return this->impl_->apply(command); }
    QListWidget* items() const override { return this->impl_->items(); }
    const Json& entities() const override { return this->impl_->entities(); }
    const Json& constraints() const override { return this->impl_->constraints(); }
};

template <class I, class T>
class FeatureTreeFwd : public I {
public:
    explicit FeatureTreeFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().treeWidget()) treeWidget() override { return this->impl_; }
    decltype(std::declval<I&>().deleteSource()) deleteSource() override { return this->impl_; }
    void rebuild(const std::optional<std::string>& editing) override { return this->impl_->rebuild(editing); }
    QTreeWidgetItem* itemById(const std::string& id) const override { return this->impl_->itemById(id); }
    std::vector<std::string> selectedIds(const QString& kind) const override { return this->impl_->selectedIds(kind); }
    std::optional<std::string> selectedFeature() const override { return this->impl_->selectedFeature(); }
    std::optional<std::string> selectedAnnotation() const override { return this->impl_->selectedAnnotation(); }
    std::optional<std::string> selectedInstance() const override { return this->impl_->selectedInstance(); }
    void setFaceFeature(const std::string& id) override { return this->impl_->setFaceFeature(id); }
    void setHoverFeature(const std::string& id) override { return this->impl_->setHoverFeature(id); }
    bool dragging() const override { return this->impl_->dragging(); }
    void setCommandsEnabled(bool on) override { return this->impl_->setCommandsEnabled(on); }
    void setElementSwitchBlocked(bool on) override { return this->impl_->setElementSwitchBlocked(on); }
    void setAvailability(app::FeatureTreeAvailability f) override { return this->impl_->setAvailability(f); }
    void setMenuHook(app::FeatureTreeMenuHook f) override { return this->impl_->setMenuHook(f); }
    void setReorderEnabled(bool on) override { return this->impl_->setReorderEnabled(on); }
    void setPartConstructionShown(bool on) override { return this->impl_->setPartConstructionShown(on); }
    void deleteSelectedFeatures() override { return this->impl_->deleteSelectedFeatures(); }
    void toggleSuppressSelected() override { return this->impl_->toggleSuppressSelected(); }
    std::vector<std::string> selectedFeatureIds() const override { return this->impl_->selectedFeatureIds(); }
    void renameSelected() override { return this->impl_->renameSelected(); }
    app::FeatureTreeSelectionCause selectionCause() const override { return this->impl_->selectionCause(); }
    void keepFirstPlaneAndFeature() override { return this->impl_->keepFirstPlaneAndFeature(); }
    void activateNode(QTreeWidgetItem* it) override { return this->impl_->activateNode(it); }
    void addPart(bool sheet) override { return this->impl_->addPart(sheet); }
    const std::set<std::string>& pinnedPlanes() const override { return this->impl_->pinnedPlanes(); }
    QString search() const override { return this->impl_->search(); }
    void resetViewState() override { return this->impl_->resetViewState(); }
    std::vector<std::string> shownSketches() const override { return this->impl_->shownSketches(); }
    const std::set<std::string>& hiddenAnnotations() const override { return this->impl_->hiddenAnnotations(); }
    std::vector<std::string> shownBases() const override { return this->impl_->shownBases(); }
    const std::set<std::string>& hiddenRefs() const override { return this->impl_->hiddenRefs(); }
    QMetaObject::Connection onPropertiesRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::propertiesRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onRecognizeRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::recognizeRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onCopyRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::copyRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onPasteRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::pasteRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onEditFeature(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::editFeature, receiver, std::move(slot));
    }
    QMetaObject::Connection onRepairRequested(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::repairRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onFreeformReassignRequested(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::freeformReassignRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onEditSection(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::editSection, receiver, std::move(slot));
    }
    QMetaObject::Connection onEditAnnotation(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::editAnnotation, receiver, std::move(slot));
    }
    QMetaObject::Connection onSheetSelected(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::sheetSelected, receiver, std::move(slot));
    }
    QMetaObject::Connection onViewSelected(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::viewSelected, receiver, std::move(slot));
    }
    QMetaObject::Connection onViewMenuRequested(QObject* receiver, std::function<void(const QString&, const QPoint&)> slot) override {
        return QObject::connect(this->impl_, &T::viewMenuRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onOpenInstance(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::openInstance, receiver, std::move(slot));
    }
    QMetaObject::Connection onEditInContext(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::editInContext, receiver, std::move(slot));
    }
    QMetaObject::Connection onInstanceProperties(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::instanceProperties, receiver, std::move(slot));
    }
    QMetaObject::Connection onEditMate(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::editMate, receiver, std::move(slot));
    }
    QMetaObject::Connection onEditWeld(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::editWeld, receiver, std::move(slot));
    }
    QMetaObject::Connection onEditInstancePattern(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::editInstancePattern, receiver, std::move(slot));
    }
    QMetaObject::Connection onDrawingPanelRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::drawingPanelRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onAddAssemblyRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::addAssemblyRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onConvertPartRequested(QObject* receiver, std::function<void(const QString&, bool)> slot) override {
        return QObject::connect(this->impl_, &T::convertPartRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onShellSheetsRequested(QObject* receiver, std::function<void(const QString&, const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::shellSheetsRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onPlatesRequested(QObject* receiver, std::function<void(const QString&, const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::platesRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onDevelopRequested(QObject* receiver, std::function<void(const QString&, const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::developRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onDevelopInstancesRequested(QObject* receiver, std::function<void(const QStringList&)> slot) override {
        return QObject::connect(this->impl_, &T::developInstancesRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onUpdateGeneratedRequested(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::updateGeneratedRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onEditSketch(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::editSketch, receiver, std::move(slot));
    }
    QMetaObject::Connection onSketchOnPlane(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::sketchOnPlane, receiver, std::move(slot));
    }
    QMetaObject::Connection onViewKeyPressed(QObject* receiver, std::function<void(QKeyEvent*)> slot) override {
        return QObject::connect(this->impl_, &T::viewKeyPressed, receiver, std::move(slot));
    }
    QMetaObject::Connection onNormalToRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::normalToRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onExportInCsysRequested(QObject* receiver, std::function<void(const QString&, bool)> slot) override {
        return QObject::connect(this->impl_, &T::exportInCsysRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onFrameWeldsRequested(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::frameWeldsRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onSolidFromSurfaceRequested(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::solidFromSurfaceRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onSketchFromCurveRequested(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::sketchFromCurveRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onExtrudeSketch(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::extrudeSketch, receiver, std::move(slot));
    }
    QMetaObject::Connection onRevolveSketch(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::revolveSketch, receiver, std::move(slot));
    }
    QMetaObject::Connection onOriginHiddenChanged(QObject* receiver, std::function<void(bool)> slot) override {
        return QObject::connect(this->impl_, &T::originHiddenChanged, receiver, std::move(slot));
    }
    QMetaObject::Connection onUndoableDone(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::undoableDone, receiver, std::move(slot));
    }
    QMetaObject::Connection onFeaturesDeleted(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::featuresDeleted, receiver, std::move(slot));
    }
    QMetaObject::Connection onMessage(QObject* receiver, std::function<void(const QString&, bool)> slot) override {
        return QObject::connect(this->impl_, &T::message, receiver, std::move(slot));
    }
    QMetaObject::Connection onCommandFailed(QObject* receiver, std::function<void(const construe::Error&, const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::commandFailed, receiver, std::move(slot));
    }
    QMetaObject::Connection onSelectionPicked(QObject* receiver, std::function<void(const QPoint&)> slot) override {
        return QObject::connect(this->impl_, &T::selectionPicked, receiver, std::move(slot));
    }
    QMetaObject::Connection onPlaneHovered(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::planeHovered, receiver, std::move(slot));
    }
    QMetaObject::Connection onFeatureHovered(QObject* receiver, std::function<void(const QString&, const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::featureHovered, receiver, std::move(slot));
    }
    QMetaObject::Connection onPinnedPlanesChanged(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::pinnedPlanesChanged, receiver, std::move(slot));
    }
    QMetaObject::Connection onVisibilityChanged(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::visibilityChanged, receiver, std::move(slot));
    }
    QMetaObject::Connection onBaseVisibilityChanged(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::baseVisibilityChanged, receiver, std::move(slot));
    }
    QMetaObject::Connection onRefVisibilityChanged(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::refVisibilityChanged, receiver, std::move(slot));
    }

protected:
    T* impl_;
};

template <class I, class T>
class FreeformPanelFwd : public FeaturePanelFwd<I, T> {
public:
    using FeaturePanelFwd<I, T>::FeaturePanelFwd;
};

template <class I, class T>
class FreeformEditPanelFwd : public I {
public:
    explicit FreeformEditPanelFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().commandPanel()) commandPanel() override { return this->impl_; }
    const std::string& feature() const override { return this->impl_->feature(); }
    void setNodes(std::vector<std::string> nodes) override { return this->impl_->setNodes(nodes); }
    const std::vector<std::string>& nodes() const override { return this->impl_->nodes(); }
    void setSide(std::optional<app::FreeformSidePick> side, const app::PickTarget& face) override { return this->impl_->setSide(side, face); }
    const std::optional<app::FreeformSidePick>& side() const override { return this->impl_->side(); }
    void setTarget(std::optional<Json> target, const app::PickTarget& t, const QString& caption) override { return this->impl_->setTarget(target, t, caption); }
    const std::optional<Json>& target() const override { return this->impl_->target(); }
    void setBindings(const std::vector<app::FreeformBindingRow>& rows) override { return this->impl_->setBindings(rows); }
    void selectBinding(const std::string& id) override { return this->impl_->selectBinding(id); }
    std::optional<std::string> selectedBinding() const override { return this->impl_->selectedBinding(); }
    QString kind() const override { return this->impl_->kind(); }
    bool fold() const override { return this->impl_->fold(); }
    std::optional<double> depthMm() const override { return this->impl_->depthMm(); }
    bool canBind() const override { return this->impl_->canBind(); }
    QMetaObject::Connection onDoneRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::doneRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onAddCellRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::addCellRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onRemoveCellRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::removeCellRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onCreaseRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::creaseRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onBindRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::bindRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onReassignRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::reassignRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onUnbindRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::unbindRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onSelectionChanged(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::selectionChanged, receiver, std::move(slot));
    }

protected:
    T* impl_;
};

template <class I, class T>
class FreeformToolFwd : public I {
public:
    explicit FreeformToolFwd(std::unique_ptr<T> impl) : own_(std::move(impl)), impl_(own_.get()) {}
    explicit FreeformToolFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().tool()) tool() override { return this->impl_; }
    void setCage(app::FreeformCageView cage) override { return this->impl_->setCage(cage); }
    const app::FreeformCageView& cage() const override { return this->impl_->cage(); }
    void setShownPositions(std::map<std::string, QVector3D> moved) override { return this->impl_->setShownPositions(moved); }
    void setSelectedNodes(std::vector<std::string> nodes) override { return this->impl_->setSelectedNodes(nodes); }
    const std::vector<std::string>& selectedNodes() const override { return this->impl_->selectedNodes(); }
    bool dragging() const override { return this->impl_->dragging(); }
    bool armed() const override { return this->impl_->armed(); }
    void cancel() override { return this->impl_->cancel(); }
    bool mousePress(QMouseEvent* e) override { return this->impl_->mousePress(e); }
    bool mouseMove(QMouseEvent* e) override { return this->impl_->mouseMove(e); }
    bool mouseRelease(QMouseEvent* e) override { return this->impl_->mouseRelease(e); }
    bool mouseDoubleClick(QMouseEvent* e) override { return this->impl_->mouseDoubleClick(e); }
    bool keyPress(QKeyEvent* e) override { return this->impl_->keyPress(e); }
    void paint(QPainter& p) override { return this->impl_->paint(p); }
    QString toolTipAt(const QPoint& p) const override { return this->impl_->toolTipAt(p); }
    void leave() override { return this->impl_->leave(); }

protected:
    std::unique_ptr<T> own_;
    T* impl_;
};

template <class I, class T>
class MeasurePanelFwd : public I {
public:
    explicit MeasurePanelFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().widget()) widget() override { return this->impl_; }
    void refresh() override { return this->impl_->refresh(); }

protected:
    T* impl_;
};

template <class I, class T>
class SheetMeasurePanelFwd : public I {
public:
    explicit SheetMeasurePanelFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().widget()) widget() override { return this->impl_; }
    void showFor(const std::string& sheetId, const std::string& viewId, const std::vector<doc::DimensionRef>& refs) override { return this->impl_->showFor(sheetId, viewId, refs); }
    QToolButton* closeButton() const override { return this->impl_->closeButton(); }

protected:
    T* impl_;
};

template <class I, class T>
class PlatesDialogFwd : public I {
public:
    explicit PlatesDialogFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().dialog()) dialog() override { return this->impl_; }
    Json params() const override { return this->impl_->params(); }
    QMetaObject::Connection onCommandFailed(QObject* receiver, std::function<void(const construe::Error&, const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::commandFailed, receiver, std::move(slot));
    }
    QMetaObject::Connection onDone(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::done, receiver, std::move(slot));
    }

protected:
    T* impl_;
};

template <class I, class T>
class DevelopDialogFwd : public I {
public:
    explicit DevelopDialogFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().dialog()) dialog() override { return this->impl_; }
    void openForInstances(const std::vector<std::string>& instances) override { return this->impl_->openForInstances(instances); }
    void setPickedFaces(const std::vector<std::string>& faces) override { return this->impl_->setPickedFaces(faces); }
    void setPickedSeam(const std::string& name) override { return this->impl_->setPickedSeam(name); }
    bool picksInView() const override { return this->impl_->picksInView(); }
    Json params() const override { return this->impl_->params(); }
    QMetaObject::Connection onCommandFailed(QObject* receiver, std::function<void(const construe::Error&, const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::commandFailed, receiver, std::move(slot));
    }
    QMetaObject::Connection onDone(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::done, receiver, std::move(slot));
    }

protected:
    T* impl_;
};

template <class I, class T>
class ShellSheetsDialogFwd : public I {
public:
    explicit ShellSheetsDialogFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().dialog()) dialog() override { return this->impl_; }
    Json params() const override { return this->impl_->params(); }
    const Json& layout() const override { return this->impl_->layout(); }
    QMetaObject::Connection onCommandFailed(QObject* receiver, std::function<void(const construe::Error&, const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::commandFailed, receiver, std::move(slot));
    }
    QMetaObject::Connection onDone(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::done, receiver, std::move(slot));
    }

protected:
    T* impl_;
};

template <class I, class T>
class AnnotationPanelFwd : public I {
public:
    explicit AnnotationPanelFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().commandPanel()) commandPanel() override { return this->impl_; }
    void setFaceLabeler(std::function<QString (const std::string&)> f) override { return this->impl_->setFaceLabeler(f); }
    void start(const std::string& type, const std::optional<std::string>& editing, const Json& def, const std::vector<std::string>& letters, const QString& subject) override { return this->impl_->start(type, editing, def, letters, subject); }
    const std::string& type() const override { return this->impl_->type(); }
    const std::optional<std::string>& editing() const override { return this->impl_->editing(); }
    bool hasSubject() const override { return this->impl_->hasSubject(); }
    bool restMode() const override { return this->impl_->restMode(); }
    void setFace(const std::string& face, const std::optional<std::array<double, 3>>& at) override { return this->impl_->setFace(face, at); }
    bool toggleMoreFace(const std::string& face) override { return this->impl_->toggleMoreFace(face); }
    bool takesFace() const override { return this->impl_->takesFace(); }
    app_widgets::ToleranceEditor* toleranceEditor() const override { return this->impl_->toleranceEditor(); }
    std::optional<Json> definition(QString* error) const override { return this->impl_->definition(error); }
    void setStatus(const QString& error) override { return this->impl_->setStatus(error); }
    void setDrawingLocal(bool shown, bool checked, bool enabled) override { return this->impl_->setDrawingLocal(shown, checked, enabled); }
    bool drawingLocal() const override { return this->impl_->drawingLocal(); }
    QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::accepted, receiver, std::move(slot));
    }
    QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::cancelled, receiver, std::move(slot));
    }
    QMetaObject::Connection onChanged(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::changed, receiver, std::move(slot));
    }

protected:
    T* impl_;
};

template <class I, class T>
class PropertiesPanelFwd : public I {
public:
    explicit PropertiesPanelFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().widget()) widget() override { return this->impl_; }
    void refresh() override { return this->impl_->refresh(); }
    void setFace(const std::string& face) override { return this->impl_->setFace(face); }
    void setInstance(const std::string& instance) override { return this->impl_->setInstance(instance); }
    const std::string& instance() const override { return this->impl_->instance(); }
    QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::accepted, receiver, std::move(slot));
    }
    QMetaObject::Connection onMessage(QObject* receiver, std::function<void(const QString&, bool)> slot) override {
        return QObject::connect(this->impl_, &T::message, receiver, std::move(slot));
    }
    QMetaObject::Connection onCommandFailed(QObject* receiver, std::function<void(const construe::Error&, const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::commandFailed, receiver, std::move(slot));
    }
    QMetaObject::Connection onOpenInstance(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::openInstance, receiver, std::move(slot));
    }
    QMetaObject::Connection onShowStudy(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::showStudy, receiver, std::move(slot));
    }

protected:
    T* impl_;
};

template <class I, class T>
class AppearanceBlockFwd : public I {
public:
    explicit AppearanceBlockFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().widget()) widget() override { return this->impl_; }
    void setTarget(const api_appearance::AppearanceTarget& t) override { return this->impl_->setTarget(t); }
    const api_appearance::AppearanceTarget& target() const override { return this->impl_->target(); }
    void refresh() override { return this->impl_->refresh(); }
    void openEditor() override { return this->impl_->openEditor(); }
    QMetaObject::Connection onCommandFailed(QObject* receiver, std::function<void(const Error&)> slot) override {
        return QObject::connect(this->impl_, &T::commandFailed, receiver, std::move(slot));
    }

protected:
    T* impl_;
};

template <class I, class T>
class SlotSetFwd : public I {
public:
    explicit SlotSetFwd(std::unique_ptr<T> impl) : own_(std::move(impl)), impl_(own_.get()) {}
    explicit SlotSetFwd(T* impl) : impl_(impl) {}
    const std::vector<app::SlotSpec>& specs() const override { return this->impl_->specs(); }
    int count() const override { return this->impl_->count(); }
    int current() const override { return this->impl_->current(); }
    void setCurrent(int slot) override { return this->impl_->setCurrent(slot); }
    int indexOf(const std::string& id) const override { return this->impl_->indexOf(id); }
    int target(const app::SlotObject& obj) const override { return this->impl_->target(obj); }
    app::SlotOutcome click(const app::SlotObject& obj) override { return this->impl_->click(obj); }
    void remove(int slot, int index) override { return this->impl_->remove(slot, index); }
    void setObjects(int slot, std::vector<app::SlotObject> objs) override { return this->impl_->setObjects(slot, objs); }
    void retitle(const std::vector<app::SlotSpec>& specs) override { return this->impl_->retitle(specs); }
    bool complete() const override { return this->impl_->complete(); }
    bool missing(int slot) const override { return this->impl_->missing(slot); }
    QString hint() const override { return this->impl_->hint(); }
    const std::vector<app::SlotObject>& objects(int slot) const override { return this->impl_->objects(slot); }
    int slotOf(const std::string& ref) const override { return this->impl_->slotOf(ref); }
    bool fits(int slot, const app::SlotObject& obj) const override { return this->impl_->fits(slot, obj); }
    void clear() override { this->impl_->clear(); }

protected:
    std::unique_ptr<T> own_;
    T* impl_;
};

template <class I, class T>
class SlotTreeFwd : public I {
public:
    explicit SlotTreeFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().widget()) widget() override { return this->impl_; }
    void setSpecs(std::vector<app::SlotSpec> specs) override { return this->impl_->setSpecs(specs); }
    void retitle(const std::vector<app::SlotSpec>& specs) override { return this->impl_->retitle(specs); }
    SlotSet& places() override { return view(this->impl_->places()); }
    const SlotSet& places() const override { return view(this->impl_->places()); }
    app::SlotOutcome click(const app::SlotObject& obj) override { return this->impl_->click(obj); }
    void setCurrent(int slot) override { return this->impl_->setCurrent(slot); }
    void refresh() override { return this->impl_->refresh(); }
    QToolButton* node(int slot) const override { return this->impl_->node(slot); }
    app_widgets::SelectionItems* items(int slot) const override { return this->impl_->items(slot); }
    QMetaObject::Connection onChanged(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::changed, receiver, std::move(slot));
    }
    QMetaObject::Connection onObjectRemoved(QObject* receiver, std::function<void(int, const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::objectRemoved, receiver, std::move(slot));
    }
    QMetaObject::Connection onCurrentChanged(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::currentChanged, receiver, std::move(slot));
    }

private:
    template <class Set>
    SlotSet& view(const Set& set) const {
        if (!view_)
            view_ = std::make_unique<SlotSetFwd<SlotSet, Set>>(const_cast<Set*>(&set));
        return *view_;
    }
    mutable std::unique_ptr<SlotSet> view_;

protected:
    T* impl_;
};

template <class I, class T>
class RepairPanelFwd : public I {
public:
    explicit RepairPanelFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().commandPanel()) commandPanel() override { return this->impl_; }
    void show(const std::string& feature, const QString& name, int index, int total, const std::vector<api::LostReference>& lost) override { return this->impl_->show(feature, name, index, total, lost); }
    void retranslate() override { return this->impl_->retranslate(); }
    const std::string& feature() const override { return this->impl_->feature(); }
    const std::vector<api::LostReference>& lost() const override { return this->impl_->lost(); }
    SlotTree* slotTree() const override {
        using Tree = std::remove_pointer_t<decltype(this->impl_->slotTree())>;
        if (!tree_)
            tree_ = adapt<SlotTreeFwd<SlotTree, Tree>>(this->impl_->slotTree());
        return tree_;
    }
    app::SlotOutcome picked(const std::string& ref, const std::set<std::string>& types, const app::SelectionItem& item) override { return this->impl_->picked(ref, types, item); }
    const std::vector<app::RepairPlace>& places() const override { return this->impl_->places(); }
    std::vector<api::Rebind> replacements() const override { return this->impl_->replacements(); }
    bool complete() const override { return this->impl_->complete(); }
    QMetaObject::Connection onApplyRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::applyRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onSkipRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::skipRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onDoneRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::doneRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onRevertRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::revertRequested, receiver, std::move(slot));
    }

private:
    mutable SlotTree* tree_ = nullptr;

protected:
    T* impl_;
};

template <class I, class T>
class SectionPanelFwd : public I {
public:
    explicit SectionPanelFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().commandPanel()) commandPanel() override { return this->impl_; }
    decltype(std::declval<I&>().manipulator()) manipulator() override { return this->impl_; }
    void start(const std::optional<std::string>& editing, const Json& def) override { return this->impl_->start(editing, def); }
    const std::optional<std::string>& editing() const override { return this->impl_->editing(); }
    Json definition() const override { return this->impl_->definition(); }
    const std::vector<Json>& aux() const override { return this->impl_->aux(); }
    Json previewDefinition() const override { return this->impl_->previewDefinition(); }
    bool planeKind() const override { return this->impl_->planeKind(); }
    void setPlane(const Json& ref) override { return this->impl_->setPlane(ref); }
    app_widgets::SelectionField& planeSelection() override { return this->impl_->planeSelection(); }
    bool setActive() const override { return this->impl_->setActive(); }
    bool pickPlane(const app::PickTarget& t) override { return this->impl_->pickPlane(t); }
    void selectionChanged() override { return this->impl_->selectionChanged(); }
    void setStatus(const QString& error) override { return this->impl_->setStatus(error); }
    QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::accepted, receiver, std::move(slot));
    }
    QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::cancelled, receiver, std::move(slot));
    }
    QMetaObject::Connection onChanged(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::changed, receiver, std::move(slot));
    }

protected:
    T* impl_;
};

template <class I, class T>
class VariablesPanelFwd : public I {
public:
    explicit VariablesPanelFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().widget()) widget() override { return this->impl_; }
    decltype(std::declval<I&>().deleteSource()) deleteSource() override { return this->impl_; }
    void rebuild() override { return this->impl_->rebuild(); }
    QTableWidget* table() const override { return this->impl_->table(); }
    QToolButton* addButton() const override { return this->impl_->addButton(); }
    void setTestMode(bool on) override { return this->impl_->setTestMode(on); }
    QMetaObject::Connection onMessage(QObject* receiver, std::function<void(const QString&, bool)> slot) override {
        return QObject::connect(this->impl_, &T::message, receiver, std::move(slot));
    }
    QMetaObject::Connection onCommandFailed(QObject* receiver, std::function<void(const construe::Error&, const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::commandFailed, receiver, std::move(slot));
    }
    QMetaObject::Connection onUndoableDone(QObject* receiver, std::function<void(const QString&)> slot) override {
        return QObject::connect(this->impl_, &T::undoableDone, receiver, std::move(slot));
    }

protected:
    T* impl_;
};

template <class I, class T>
class FeatureDimensionEditFwd : public I {
public:
    explicit FeatureDimensionEditFwd(T* impl) : impl_(impl) {}
    app_widgets::InPlaceValueEdit* edit() override { return this->impl_->edit(); }
    void open(const app::FeatureLengthDim& d, const QRectF& under) override { this->impl_->open(d, under); }
    const std::string& feature() const override { return this->impl_->feature(); }
    QMetaObject::Connection connectCommandFailed(QObject* receiver, std::function<void(const construe::Error&, const QString&)> slot) {
        return QObject::connect(this->impl_, &T::commandFailed, receiver, std::move(slot));
    }

protected:
    T* impl_;
};

}
