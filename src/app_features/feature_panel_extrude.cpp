// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/dim_manipulator.h"
#include "app_features/widgets.h"
#include "app_features/feature_panel.h"
#include "app_widgets/flip_button.h"

#include <QStandardItemModel>

#include "app_features/panel_model.h"
#include "app_widgets/captions.h"

#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "kernel/history.h"
#include "kernel/operation_params.h"
#include "kernel/queries.h"
#include "kernel/tolerances.h"
#include "api_features/features.h"
#include "api_geometry/geometry.h"
#include "api_sketch/sketch.h"
#include "api_variables/variables.h"
#include "api/core.h"
#include "sketch/data.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <QCheckBox>
#include <QHBoxLayout>

#include <algorithm>
#include <numbers>
#include <QRegularExpression>
#include <QVBoxLayout>

namespace construe::app {

namespace {

std::optional<std::string> curvesOfOneSketch(const std::set<PickTarget>& selection) {
    std::optional<std::string> sketch;
    for (const auto& t : selection) {
        const bool ofSketch = t.kind == PickTarget::Kind::SketchEntity || t.kind == PickTarget::Kind::Region;
        if (!ofSketch || t.body.empty() || (sketch && *sketch != t.body)) return std::nullopt;
        sketch = t.body;
    }
    return sketch;
}

}

std::optional<PickTarget> selectionBase(const std::set<PickTarget>& view, const std::optional<std::string>& treePlane) {
    for (const auto& t : view)
        if (t.kind == PickTarget::Kind::Plane || t.kind == PickTarget::Kind::Face) return t;
    if (treePlane) return PickTarget{PickTarget::Kind::Plane, {}, *treePlane};
    return std::nullopt;
}

std::optional<PickTarget> treeRowTarget(const doc::Element& el, const QString& kind, const std::string& id, bool featureAsPlane) {
    if (kind == "plane") return PickTarget{PickTarget::Kind::Plane, {}, id};
    if (kind == "axis") return PickTarget{PickTarget::Kind::Axis, {}, id};
    if (kind == "origin") return PickTarget{PickTarget::Kind::Origin, {}, csysPartOf(id) ? id : std::string("origin")};
    if (kind != "feature") return std::nullopt;
    const auto f = el.find(id);
    if (!f) return std::nullopt;
    if (f->type() == doc::FeatureType::Axis) return PickTarget{PickTarget::Kind::Axis, {}, id};
    if (f->type() == doc::FeatureType::Plane || featureAsPlane) return PickTarget{PickTarget::Kind::Plane, {}, id};
    return std::nullopt;
}

bool aboveInTree(const doc::Element& el, const std::string& id, const std::optional<std::string>& editing) {
    const int i = el.indexOf(id);
    if (i < 0) return true;
    if (editing) {
        const int e = el.indexOf(*editing);
        return e < 0 || i < e;
    }
    switch (el.rollback().kind) {
        case doc::Rollback::Kind::End: return true;
        case doc::Rollback::Kind::Start: return false;
        case doc::Rollback::Kind::After: {
            const int m = el.indexOf(el.rollback().feature);
            return m < 0 || i <= m;
        }
    }
    return true;
}

std::string pickFeature(const PickTarget& t) {
    switch (t.kind) {
        case PickTarget::Kind::Plane:
        case PickTarget::Kind::Axis: return t.name;
        case PickTarget::Kind::Region:
        case PickTarget::Kind::SketchEntity: return t.body;
        default: return {};
    }
}

SketchPreselection preselectSketch(const doc::Element& el, const std::vector<std::string>& treeFeatures, const std::set<PickTarget>& view,
                                   const std::optional<std::string>& treePlane, const std::function<std::optional<std::string>()>& aboveMarker) {
    SketchPreselection p;
    auto isSketch = [&el](const std::string& id) {
        const auto f = el.find(id);
        return f && f->sketchData();
    };
    for (const auto& id : treeFeatures)
        if (isSketch(id)) {
            p.sketch = id;
            return p;
        }
    if (const auto sk = curvesOfOneSketch(view); sk && isSketch(*sk)) {
        p.sketch = sk;
        return p;
    }
    p.base = selectionBase(view, treePlane);
    if (!p.base && aboveMarker) p.sketch = aboveMarker();
    return p;
}

ExtrudePanel::ExtrudePanel(PanelModel& model, QWidget* parent) : FeaturePanel(model, txt("ui.common.extrude"), parent) {
    setObjectName("extrudePanel");
    auto* endRow = new QHBoxLayout;
    endType_ = new QComboBox;
    bindParam(endType_, {"end.type"});
    endType_->setObjectName("endType");
    endType_->addItem(txt("ui.feature.blind"), "blind");
    endType_->addItem(txt("ui.common.symmetric"), "symmetric");
    endType_->addItem(txt("ui.feature.throughAll"), "throughAll");
    endType_->addItem(txt("ui.feature.throughAllBothSides"), "throughAllBoth");
    endType_->addItem(txt("ui.feature.upToNext"), "upToNext");
    endType_->addItem(txt("ui.feature.upTo"), "upTo");
    reverse_ = new FlipButton("reverse", txt("ui.feature.flipDirection"));
    endRow->addWidget(endType_, 1);
    endRow->addWidget(reverse_);
    form_->addRow(txt("ui.feature.endType"), endRow);
    auto* depthRow = new QHBoxLayout;
    depth_ = newDimensionField("end.depth");
    depth_->widget()->setObjectName("depth");
    depthRow->addWidget(dimRow(depth_->widget()), 1);
    form_->addRow(txt("ui.feature.depth"), depthRow);
    depthLabel_ = form_->labelForField(depthRow);
    upToLabel_ = addSelectionField("upToRefs", txt("ui.feature.endObject"), txt("ui.feature.selectAFacePlaneEdge"), [this](int i) {
        if (i >= 0 && i < int(upTo_.size())) upTo_.erase(upTo_.begin() + i);
    });
    bindParam(upToLabel_->widget(), {"end.to"});
    upToLabel_->setRequired(true);
    upToItems_ = upToLabel_->items();
    upToOffsetRow_ = new QWidget;
    {
        auto* r = new QHBoxLayout(upToOffsetRow_);
        r->setContentsMargins(0, 0, 0, 0);
        upToOffset_ = newDimensionField("end.offset");
        upToOffset_->widget()->setObjectName("upToOffset");
        r->addWidget(dimRow(upToOffset_->widget()), 1);
    }
    form_->addRow(txt("ui.common.offset"), upToOffsetRow_);
    connect(upToOffset_->widget(), &QLineEdit::textEdited, this, &ExtrudePanel::changed);
    opRow_ = buildOperationRow();
    form_->addRow(txt("ui.feature.operation"), opRow_);
    auto tabRow = [this](ExprField*& field, const char* name, const char* label, const char* param) {
        auto* row = new QHBoxLayout;
        field = newDimensionField(param);
        field->widget()->setObjectName(name);
        field->widget()->setPlaceholderText("0");
        field->setAllowEmpty(true);
        row->addWidget(dimRow(field->widget()), 1);
        form_->addRow(label, row);
        connect(field->widget(), &QLineEdit::textEdited, this, &ExtrudePanel::changed);
        return row;
    };
    tabLeftRow_ = tabRow(tabLeft_, "tabLeft", txt("ui.feature.tabLeft"), "tab.left");
    tabRightRow_ = tabRow(tabRight_, "tabRight", txt("ui.feature.tabRight"), "tab.right");
    thin_ = new QCheckBox(txt("ui.feature.thinWall"));
    thin_->setObjectName("extrudeThin");
    thin_->setToolTip(txt("ui.feature.thinWallTip"));
    form_->addRow(QString(), thin_);
    thinThicknessRow_ = new QWidget;
    {
        auto* r = new QHBoxLayout(thinThicknessRow_);
        r->setContentsMargins(0, 0, 0, 0);
        thinThickness_ = newDimensionField("thin.thickness");
        thinThickness_->widget()->setObjectName("extrudeThinThickness");
        r->addWidget(dimRow(thinThickness_->widget()), 1);
    }
    form_->addRow(txt("ui.feature.thinThickness"), thinThicknessRow_);
    thinSide_ = new ChoiceBox({{"symmetric", txt("ui.feature.ribSymmetric"), "extrudeThinSymmetric"},
                               {"first", txt("ui.feature.ribFirst"), "extrudeThinFirst"},
                               {"second", txt("ui.feature.ribSecond"), "extrudeThinSecond"}});
    thinSide_->setObjectName("extrudeThinSide");
    form_->addRow(txt("ui.feature.thinSide"), thinSide_);
    connect(thin_, &QCheckBox::toggled, this, [this] {
        updateThinRows();
        changed();
    });
    connect(thinThickness_->widget(), &QLineEdit::textEdited, this, &ExtrudePanel::changed);
    connect(thinSide_, &ChoiceBox::chosen, this, [this] { changed(); });
    {
        auto* r = new QHBoxLayout;
        startOffset_ = newDimensionField("start.offset");
        startOffset_->widget()->setObjectName("extrudeStartOffset");
        startOffset_->widget()->setPlaceholderText("0");
        startOffset_->setAllowEmpty(true);
        r->addWidget(dimRow(startOffset_->widget()), 1);
        form_->addRow(txt("ui.feature.extrudeStartOffset"), r);
        connect(startOffset_->widget(), &QLineEdit::textEdited, this, &ExtrudePanel::changed);
    }
    startFromBox_ = new QCheckBox(txt("ui.feature.extrudeStartFrom"));
    startFromBox_->setObjectName("extrudeStartFromBox");
    form_->addRow(QString(), startFromBox_);
    startLabel_ = addSelectionField("extrudeStartFrom", txt("ui.feature.extrudeStartObject"), txt("ui.feature.selectAPlaneOrFace"), [this](int) {
        startFrom_ = nullptr;
    });
    bindParam(startLabel_->widget(), {"start.from"});
    startLabel_->setRequired(true);
    connect(startFromBox_, &QCheckBox::toggled, this, [this](bool on) {
        if (!on) startFrom_ = nullptr;
        updateFeat001Rows();
        changed();
    });
    second_ = new QCheckBox(txt("ui.feature.revolveSecond"));
    second_->setObjectName("extrudeSecond");
    form_->addRow(QString(), second_);
    end2TypeRow_ = new QWidget;
    {
        auto* r = new QHBoxLayout(end2TypeRow_);
        r->setContentsMargins(0, 0, 0, 0);
        end2Type_ = new QComboBox;
        bindParam(end2Type_, {"end2.type"});
        end2Type_->setObjectName("extrudeEnd2Type");
        end2Type_->addItem(txt("ui.feature.blind"), "blind");
        end2Type_->addItem(txt("ui.feature.throughAll"), "throughAll");
        end2Type_->addItem(txt("ui.feature.upToNext"), "upToNext");
        end2Type_->addItem(txt("ui.feature.upTo"), "upTo");
        r->addWidget(end2Type_, 1);
    }
    form_->addRow(txt("ui.feature.extrudeEnd2Type"), end2TypeRow_);
    connect(end2Type_, &QComboBox::currentIndexChanged, this, [this] {
        updateFeat001Rows();
        changed();
    });
    depth2Row_ = new QWidget;
    {
        auto* r = new QHBoxLayout(depth2Row_);
        r->setContentsMargins(0, 0, 0, 0);
        depth2_ = newDimensionField("end2.depth");
        depth2_->widget()->setObjectName("extrudeDepth2");
        r->addWidget(dimRow(depth2_->widget()), 1);
    }
    form_->addRow(txt("ui.feature.extrudeDepth2"), depth2Row_);
    end2Label_ = addSelectionField("extrudeEnd2To", txt("ui.feature.extrudeEnd2Object"), txt("ui.feature.selectAFacePlaneEdge"), [this](int i) {
        if (i >= 0 && i < int(end2To_.size())) end2To_.erase(end2To_.begin() + i);
    });
    bindParam(end2Label_->widget(), {"end2.to"});
    end2Label_->setRequired(true);
    end2OffsetRow_ = new QWidget;
    {
        auto* r = new QHBoxLayout(end2OffsetRow_);
        r->setContentsMargins(0, 0, 0, 0);
        end2Offset_ = newDimensionField("end2.offset");
        end2Offset_->widget()->setObjectName("extrudeEnd2Offset");
        r->addWidget(dimRow(end2Offset_->widget()), 1);
    }
    form_->addRow(txt("ui.common.offset"), end2OffsetRow_);
    connect(end2Offset_->widget(), &QLineEdit::textEdited, this, &ExtrudePanel::changed);
    draft2_ = new QCheckBox(txt("ui.feature.extrudeDraft2"));
    draft2_->setObjectName("extrudeDraft2");
    form_->addRow(QString(), draft2_);
    draft2Row_ = new QWidget;
    {
        auto* r = new QHBoxLayout(draft2Row_);
        r->setContentsMargins(0, 0, 0, 0);
        draft2Angle_ = newDimensionField("draft2.angle");
        draft2Angle_->widget()->setObjectName("extrudeDraft2Angle");
        draft2Outward_ = new FlipButton("extrudeDraft2Outward", txt("ui.feature.extrudeDraftOutward"));
        r->addWidget(dimRow(draft2Angle_->widget()), 1);
        r->addWidget(draft2Outward_);
    }
    form_->addRow(txt("ui.common.angle"), draft2Row_);
    connect(draft2Angle_->widget(), &QLineEdit::textEdited, this, [this] {
        draft2Linked_ = false;
        changed();
    });
    connect(draft2Outward_, &QToolButton::clicked, this, [this] { draft2Linked_ = false; });
    connect(draft2_, &QCheckBox::clicked, this, [this] { draft2Linked_ = false; });
    connect(draft2Outward_, &QToolButton::toggled, this, &ExtrudePanel::changed);
    draft_ = new QCheckBox(txt("ui.feature.ribDraft"));
    draft_->setObjectName("extrudeDraft");
    form_->addRow(QString(), draft_);
    draftRow_ = new QWidget;
    {
        auto* r = new QHBoxLayout(draftRow_);
        r->setContentsMargins(0, 0, 0, 0);
        draftAngle_ = newDimensionField("draft.angle");
        draftAngle_->widget()->setObjectName("extrudeDraftAngle");
        draftOutward_ = new FlipButton("extrudeDraftOutward", txt("ui.feature.extrudeDraftOutward"));
        r->addWidget(dimRow(draftAngle_->widget()), 1);
        r->addWidget(draftOutward_);
    }
    form_->addRow(txt("ui.common.angle"), draftRow_);
    for (QCheckBox* b : {second_, draft_, draft2_})
        connect(b, &QCheckBox::toggled, this, [this] {
            updateFeat001Rows();
            changed();
        });
    connect(depth2_->widget(), &QLineEdit::textEdited, this, &ExtrudePanel::changed);
    connect(draftAngle_->widget(), &QLineEdit::textEdited, this, [this] {
        syncDraft2();
        changed();
    });
    connect(draftOutward_, &QToolButton::toggled, this, [this] {
        syncDraft2();
        changed();
    });
    connect(draft_, &QCheckBox::toggled, this, [this] { syncDraft2(); });
    buildTargetsRow();
    addSectionOf("extrudeThinWall", "ui.panelSection.thinWall", {thin_, thinThicknessRow_, thinSide_});
    addSectionOf("extrudeStartSecond", "ui.panelSection.startAndSecond",
                 {startOffset_->widget(), startFromBox_, startLabel_->widget(), startLabel_->items()->widget(), second_,
                  end2TypeRow_, depth2Row_, end2Label_->widget(), end2Label_->items()->widget(), end2OffsetRow_});
    addSectionOf("extrudeDraft", "ui.panelSection.draft", {draft_, draftRow_, draft2_, draft2Row_});
    addSectionOf("extrudeInstances", "ui.panelSection.instances", {targets_});
    connect(endType_, &QComboBox::currentIndexChanged, this, [this] {
        const QString t = endType_->currentData().toString();
        reverse_->setVisible(t != "symmetric" && t != "throughAllBoth");
        const bool depthUsed = t == "blind" || t == "symmetric";
        dimRow(depth_->widget())->setVisible(depthUsed);
        if (depthLabel_) depthLabel_->setVisible(depthUsed);
        autoOperation(false);
        updateTabRows();
        updateUpToRows();
        updateFeat001Rows();
        changed();
    });
    connect(endType_, &QComboBox::activated, this, [this] { endTouched_ = true; });
    connect(reverse_, &QToolButton::toggled, this, &ExtrudePanel::changed);
    connect(reverse_, &QToolButton::clicked, this, [this] {
        reverseTouched_ = true;
        autoOperation(true);
    });
    connect(ops_, &ChoiceBox::chosen, this, [this] {
        opTouched_ = true;
        sheetCutDefault();
        autoDirection();
        updateEndTypes();
        updateTitle();
        updateTabRows();
    });
    connect(depth_->widget(), &QLineEdit::textEdited, this, &ExtrudePanel::changed);
}

void ExtrudePanel::startNew(const std::optional<std::string>& sketch) {
    editing_.reset();
    sheetCutMode_.clear();
    sketch_ = sketch.value_or("");
    regions_.reset();
    title_->setText(baseTitle_);
    const auto d = model_.doc();
    endType_->setCurrentIndex(0);
    reverse_->setChecked(false);
    reverseTouched_ = false;
    opTouched_ = false;
    endTouched_ = false;
    depth_->widget()->setText(plainNumber(EXTRUDE_DEFAULT_DEPTH / expr::lengthFactor(api_variables::of(model_.session()).units().length)));
    tabLeft_->widget()->clear();
    tabRight_->widget()->clear();
    thin_->setChecked(false);
    thinThickness_->widget()->setText(plainNumber(2 / expr::lengthFactor(api_variables::of(model_.session()).units().length)));
    thinSide_->setCurrent("symmetric");
    updateThinRows();
    startOffset_->widget()->clear();
    second_->setChecked(false);
    depth2_->widget()->setText(depth_->widget()->text());
    draft_->setChecked(false);
    draftAngle_->widget()->setText(plainNumber(3.0 * (std::numbers::pi / 180) / expr::angleFactor(api_variables::of(model_.session()).units().angle)));
    draftOutward_->setChecked(false);
    draft2Linked_ = true;
    syncDraft2();
    startFrom_ = nullptr;
    startFromBox_->setChecked(false);
    end2Type_->setCurrentIndex(0);
    end2To_.clear();
    end2Offset_->widget()->setText("0");
    updateFeat001Rows();
    upTo_.clear();
    upToOffset_->widget()->setText("0");
    updateUpToRows();
    defaultOperation();
    applyAssemblyMode({});
    updateEndTypes();
    autoDirection();
    updateTitle();
    updateTabRows();
    banner_->hide();
    changed();
}

void ExtrudePanel::applyAssemblyMode(const std::vector<std::string>& targets) {
    const bool on = assemblyMode();
    form_->setRowVisible(opRow_, !on);
    if (on) setOperation("cut");
    loadTargets(targets);
}

void ExtrudePanel::updateTitle() {
    if (editing_) return;
    if (assemblyMode()) {
        title_->setText(txt("ui.feature.assemblyCut"));
        return;
    }
    updateOperationTitle(definition());
}

void ExtrudePanel::autoOperation(bool sideChanged) {
    if (editing_ || opTouched_ || assemblyMode()) return;
    const QString t = endType_->currentData().toString();
    if (t != "throughAll" && t != "throughAllBoth") return;
    std::string want;
    if (!sideChanged) {
        auto b = api_geometry::of(model_.session()).bodies(selectionState());
        if (!b || b->empty()) return;
        want = "cut";
    } else {
        if (t != "throughAll" || sketch_.empty()) return;
        auto m = api_features::of(model_.session()).extrudeSideMaterial(sketch_, profilesJson(), reverse_->isChecked(), selectionState());
        if (!m || *m == api::SideMaterial::Partial) return;
        want = *m == api::SideMaterial::Full ? "cut" : "add";
    }
    const std::string cur = operation() == "intersect" ? "cut" : operation() == "new" ? "add" : operation();
    if (cur == want) return;
    setOperation(want);
    sheetCutDefault();
    autoDirection();
    updateEndTypes();
    updateTitle();
    changed();
}

void ExtrudePanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || !f->extrude()) return;
    editing_ = featureId;
    const auto& x = *f->extrude();
    sheetCutMode_ = x.sheetCut();
    sketch_ = x.sketch();
    loadProfiles(x.profiles());
    title_->setText(QString::fromStdString(f->name()));
    upTo_.clear();
    if (x.upTo().is_array())
        for (const auto& r : x.upTo()) {
            PickTarget t;
            if (r.contains("face")) t = {PickTarget::Kind::Face, {}, r["face"]};
            else if (r.contains("edge")) t = {PickTarget::Kind::Edge, {}, r["edge"]};
            else if (r.contains("vertex")) t = {PickTarget::Kind::Vertex, {}, r["vertex"]};
            else if (r.contains("feature")) t = {PickTarget::Kind::Plane, {}, r["feature"]};
            else if (const auto cs = csysPickName(r); cs && r.contains("plane")) t = {PickTarget::Kind::Plane, {}, *cs};
            else if (r.value("datum", std::string()) == "origin") t = {PickTarget::Kind::Origin, {}, "origin"};
            else t = {PickTarget::Kind::Plane, {}, r.value("datum", std::string())};
            upTo_.push_back({t, r});
        }
    upToOffset_->widget()->setText(x.upToOffset().empty() ? QString("0") : displayExpr(x.upToOffset(), d->lengthUnit()));
    endType_->setCurrentIndex(std::max(0, endType_->findData(QString::fromStdString(x.endType()))));
    updateUpToRows();
    updateEndTypes();
    reverse_->setChecked(x.reverse());
    depth_->widget()->setText(displayExpr(x.depth(), d->lengthUnit()));
    tabLeft_->widget()->setText(x.tabLeft().empty() ? QString() : displayExpr(x.tabLeft(), d->lengthUnit()));
    tabRight_->widget()->setText(x.tabRight().empty() ? QString() : displayExpr(x.tabRight(), d->lengthUnit()));
    thin_->setChecked(!x.thinThickness().empty());
    thinThickness_->widget()->setText(x.thinThickness().empty() ? plainNumber(2 / expr::lengthFactor(api_variables::of(model_.session()).units().length))
                                                    : displayExpr(x.thinThickness(), d->lengthUnit()));
    thinSide_->setCurrent(x.thinSide().empty() ? QString("symmetric") : QString::fromStdString(x.thinSide()));
    updateThinRows();
    startFromBox_->setChecked(!x.startFrom().is_null());
    startFrom_ = x.startFrom();
    startTarget_ = {};
    if (startFrom_.is_object()) {
        if (startFrom_.contains("face")) startTarget_ = {PickTarget::Kind::Face, {}, startFrom_["face"]};
        else if (startFrom_.contains("feature")) startTarget_ = {PickTarget::Kind::Plane, {}, startFrom_["feature"]};
        else if (startFrom_.contains("datum")) startTarget_ = {PickTarget::Kind::Plane, {}, startFrom_["datum"]};
    }
    startOffset_->widget()->setText(x.startOffset().empty() ? QString() : displayExpr(x.startOffset(), d->lengthUnit()));
    second_->setChecked(!x.end2Type().empty());
    end2Type_->setCurrentIndex(std::max(0, end2Type_->findData(QString::fromStdString(x.end2Type()))));
    end2To_.clear();
    if (x.end2UpTo().is_array())
        for (const auto& r : x.end2UpTo()) {
            PickTarget t;
            if (r.contains("face")) t = {PickTarget::Kind::Face, {}, r["face"]};
            else if (r.contains("edge")) t = {PickTarget::Kind::Edge, {}, r["edge"]};
            else if (r.contains("vertex")) t = {PickTarget::Kind::Vertex, {}, r["vertex"]};
            else if (r.contains("feature")) t = {PickTarget::Kind::Plane, {}, r["feature"]};
            else if (const auto cs = csysPickName(r); cs && r.contains("plane")) t = {PickTarget::Kind::Plane, {}, *cs};
            else if (r.value("datum", std::string()) == "origin") t = {PickTarget::Kind::Origin, {}, "origin"};
            else t = {PickTarget::Kind::Plane, {}, r.value("datum", std::string())};
            end2To_.push_back({t, r});
        }
    end2Offset_->widget()->setText(x.end2Offset().empty() ? QString("0") : displayExpr(x.end2Offset(), d->lengthUnit()));
    depth2_->widget()->setText(x.end2Type() == "blind" ? displayExpr(x.end2Depth(), d->lengthUnit()) : depth_->widget()->text());
    draft_->setChecked(!x.draftAngle().empty());
    if (!x.draftAngle().empty()) draftAngle_->widget()->setText(displayExpr(x.draftAngle(), d->angleUnit()));
    draftOutward_->setChecked(x.draftOutward());
    draft2Linked_ = x.draft2Angle().empty();
    if (draft2Linked_) {
        syncDraft2();
    } else {
        const auto a2 = api_variables::of(model_.session()).checkExpression(x.draft2Angle(), expr::ANGLE);
        const bool zero = a2 && a2->value == 0;
        draft2_->setChecked(!zero);
        draft2Angle_->widget()->setText(zero ? draftAngle_->widget()->text() : displayExpr(x.draft2Angle(), d->angleUnit()));
        draft2Outward_->setChecked(x.draft2Outward());
    }
    updateFeat001Rows();
    setOperation(x.operation());
    applyAssemblyMode(x.targets());
    updateTabRows();
    banner_->hide();
    changed();
}

void ExtrudePanel::updateLabels() {
    FeaturePanel::updateLabels();
    const auto u = model_.doc()->lengthUnit();
    showExprState(depth_, expr::LENGTH);
    for (auto* f : {tabLeft_, tabRight_}) showExprState(f, expr::LENGTH);
    if (thin_->isChecked()) showExprState(thinThickness_, expr::LENGTH);
    showExprState(upToOffset_, expr::LENGTH);
    showExprState(startOffset_, expr::LENGTH);
    if (second_->isChecked()) showExprState(depth2_, expr::LENGTH);
    if (draft_->isChecked()) showExprState(draftAngle_, expr::ANGLE);
    if (second_->isChecked() && draft2_->isChecked()) showExprState(draft2Angle_, expr::ANGLE);
    if (second_->isChecked()) showExprState(end2Offset_, expr::LENGTH);
    std::vector<SelectionItem> items;
    for (const auto& [t, j] : upTo_) {
        QString c;
        switch (t.kind) {
            case PickTarget::Kind::Face: c = topoCaption(model_.session(), t.name, false, selectionState()); break;
            case PickTarget::Kind::Edge: c = topoCaption(model_.session(), t.name, true, selectionState()); break;
            case PickTarget::Kind::Vertex: c = txt("ui.feature.vertex"); break;
            default: c = objectCaption(model_.session(), t.name, CaptionStyle::List, selectionState());
        }
        items.push_back({c, {t}, {}});
    }
    upToLabel_->setSelection(std::move(items));
    std::vector<SelectionItem> start;
    if (!startFrom_.is_null())
        start.push_back({startTarget_.kind == PickTarget::Kind::Face ? topoCaption(model_.session(), startTarget_.name, false, selectionState())
                                                                    : objectCaption(model_.session(), startTarget_.name, CaptionStyle::List, selectionState()),
                         {startTarget_}, {}});
    startLabel_->setSelection(std::move(start));
    std::vector<SelectionItem> to2;
    for (const auto& [t, j] : end2To_) {
        QString c;
        switch (t.kind) {
            case PickTarget::Kind::Face: c = topoCaption(model_.session(), t.name, false, selectionState()); break;
            case PickTarget::Kind::Edge: c = topoCaption(model_.session(), t.name, true, selectionState()); break;
            case PickTarget::Kind::Vertex: c = txt("ui.feature.vertex"); break;
            default: c = objectCaption(model_.session(), t.name, CaptionStyle::List, selectionState());
        }
        to2.push_back({c, {t}, {}});
    }
    end2Label_->setSelection(std::move(to2));
}

bool ExtrudePanel::upToMode() const { return endType_->currentData().toString() == "upTo"; }

std::vector<PickTarget::Kind> ExtrudePanel::fieldKinds() const {
    if (wantsBaseSketch()) return {};
    std::vector<PickTarget::Kind> k{PickTarget::Kind::Region};
    const QString et = endType_->currentData().toString();
    const bool end2 = second_->isChecked() && et != "symmetric" && et != "throughAllBoth" && end2Type_->currentData().toString() == "upTo";
    if (upToMode() || end2)
        k.insert(k.end(), {PickTarget::Kind::Face, PickTarget::Kind::Edge, PickTarget::Kind::Vertex, PickTarget::Kind::Plane, PickTarget::Kind::Origin});
    else if (startFromBox_->isChecked())
        k.insert(k.end(), {PickTarget::Kind::Face, PickTarget::Kind::Plane});
    return k;
}

void ExtrudePanel::updateUpToRows() {
    const bool on = upToMode();
    upToLabel_->setFieldVisible(on);
    form_->setRowVisible(upToOffsetRow_, on);
}

bool ExtrudePanel::canAccept() const {
    if (!FeaturePanel::canAccept() || (upToMode() && upTo_.empty())) return false;
    if (startFromBox_->isChecked() && startFrom_.is_null()) return false;
    const QString t = endType_->currentData().toString();
    const bool second = second_->isChecked() && t != "symmetric" && t != "throughAllBoth";
    return !(second && end2Type_->currentData().toString() == "upTo" && end2To_.empty());
}

bool ExtrudePanel::pickStart(const PickTarget& t) {
    if (!startFromBox_->isChecked()) return false;
    if (t.kind != PickTarget::Kind::Face && t.kind != PickTarget::Kind::Plane) return false;
    if (!startFrom_.is_null() && t.name == startTarget_.name) {
        startFrom_ = nullptr;
        changed();
        return true;
    }
    if (!startFrom_.is_null()) return false;
    if (t.kind == PickTarget::Kind::Plane && csysPartOf(t.name)) return false;
    startFrom_ = t.kind == PickTarget::Kind::Face ? Json{{"face", t.name}}
                 : t.name.rfind("plane:", 0) == 0 ? Json{{"datum", t.name}}
                                                  : Json{{"feature", t.name}};
    startTarget_ = t;
    changed();
    return true;
}

bool ExtrudePanel::pickEnd2(const PickTarget& t) {
    const QString et = endType_->currentData().toString();
    if (!second_->isChecked() || et == "symmetric" || et == "throughAllBoth" || end2Type_->currentData().toString() != "upTo") return false;
    Json j;
    switch (t.kind) {
        case PickTarget::Kind::Face: j = {{"face", t.name}}; break;
        case PickTarget::Kind::Edge: j = {{"edge", t.name}}; break;
        case PickTarget::Kind::Vertex: j = {{"vertex", t.name}}; break;
        case PickTarget::Kind::Origin:
        case PickTarget::Kind::Plane:
            if (csysPartOf(t.name)) {
                j = planeRefOf(t.name);
                break;
            }
            if (t.kind == PickTarget::Kind::Origin) j = {{"datum", "origin"}};
            else j = t.name.rfind("plane:", 0) == 0 ? Json{{"datum", t.name}} : Json{{"feature", t.name}};
            break;
        default: return false;
    }
    for (size_t i = 0; i < end2To_.size(); ++i)
        if (end2To_[i].second == j) {
            end2To_.erase(end2To_.begin() + long(i));
            changed();
            return true;
        }
    if (!end2To_.empty()) return false;
    end2To_.push_back({t, j});
    changed();
    return true;
}

QString ExtrudePanel::needed() const {
    if (wantsBaseSketch()) return FeaturePanel::needed();
    return txt(upToMode() ? "ui.feature.requiredFacePlaneEdgeOr" : "ui.feature.requiredSketchInTheTree");
}

FeaturePanel::PickOutcome ExtrudePanel::pickTree(const TreePick& p) {
    if (!wantsBaseSketch() && !p.target && !p.feature.empty()) {
        const auto f = model_.doc()->active().find(p.feature);
        if (!f || f->type() != doc::FeatureType::ParamSurface) return PickOutcome::NotTaken;
        return takeSurface(p.feature) ? PickOutcome::Taken : PickOutcome::NotTaken;
    }
    if (wantsBaseSketch() || !p.target) return PickOutcome::NotTaken;
    if (p.target->kind != PickTarget::Kind::Plane && p.target->kind != PickTarget::Kind::Origin) return PickOutcome::NotTaken;
    if (pickStart(*p.target) || pickEnd2(*p.target)) return PickOutcome::Taken;
    if (!upToMode()) return PickOutcome::NotTaken;
    pick(*p.target);
    return PickOutcome::Taken;
}

bool ExtrudePanel::takeSurface(const std::string& feature) {
    const PickTarget t{PickTarget::Kind::Plane, {}, feature};
    if (pickEnd2(t)) return true;
    if (!upToMode()) return false;
    const Json j{{"feature", feature}};
    for (size_t i = 0; i < upTo_.size(); ++i)
        if (upTo_[i].second == j) {
            upTo_.erase(upTo_.begin() + long(i));
            changed();
            return true;
        }
    upTo_.clear();
    upTo_.push_back({t, j});
    changed();
    return true;
}

bool ExtrudePanel::picksSurfaces() const {
    if (wantsBaseSketch()) return false;
    const bool end2 = second_->isChecked() && endType_->currentData().toString() != "symmetric" &&
                      endType_->currentData().toString() != "throughAllBoth" && end2Type_->currentData().toString() == "upTo";
    return upToMode() || end2;
}

bool ExtrudePanel::takesContextPick(const PickTarget& t) const {
    if (wantsBaseSketch() || !upToMode()) return false;
    if (t.kind != PickTarget::Kind::Face && t.kind != PickTarget::Kind::Edge) return false;
    if (startFromBox_->isChecked() && startFrom_.is_null()) return false;
    const QString et = endType_->currentData().toString();
    const bool end2Waits = second_->isChecked() && et != "symmetric" && et != "throughAllBoth" &&
                           end2Type_->currentData().toString() == "upTo" && end2To_.empty();
    return !end2Waits;
}

bool ExtrudePanel::pick(const PickTarget& t) {
    if (t.kind == PickTarget::Kind::Region) {
        toggleRegion(t.body, t.name);
        return true;
    }
    if (t.kind == PickTarget::Kind::SketchEntity) return pickProfileSketch(t);
    if (const auto surface = paramSurfaceOf(t.name); surface && t.kind == PickTarget::Kind::Plane)
        return !wantsBaseSketch() && takeSurface(*surface);
    if (wantsBaseSketch() && t.kind == PickTarget::Kind::Face) return false;
    if (pickStart(t) || pickEnd2(t)) return true;
    if (!upToMode()) return false;
    Json j;
    switch (t.kind) {
        case PickTarget::Kind::Face: j = {{"face", t.name}}; break;
        case PickTarget::Kind::Edge: j = {{"edge", t.name}}; break;
        case PickTarget::Kind::Vertex: j = {{"vertex", t.name}}; break;
        case PickTarget::Kind::Origin:
        case PickTarget::Kind::Plane:
            if (csysPartOf(t.name)) {
                j = planeRefOf(t.name);
                break;
            }
            if (t.kind == PickTarget::Kind::Origin) j = {{"datum", "origin"}};
            else j = t.name.rfind("plane:", 0) == 0 ? Json{{"datum", t.name}} : Json{{"feature", t.name}};
            break;
        default: return false;
    }
    if (j.contains("csys")) {
        const bool again = upTo_.size() == 1 && upTo_[0].second == j;
        upTo_.clear();
        if (!again) upTo_.push_back({{PickTarget::Kind::Plane, {}, *csysPickName(j)}, j});
        changed();
        return true;
    }
    for (size_t i = 0; i < upTo_.size(); ++i)
        if (upTo_[i].second == j) {
            upTo_.erase(upTo_.begin() + long(i));
            changed();
            return true;
        }
    if (upTo_.size() >= 2) upTo_.erase(upTo_.begin());
    upTo_.push_back({t, j});
    changed();
    return true;
}

void ExtrudePanel::sheetCutDefault() {
    if (editing_ || endTouched_ || assemblyMode() || operation() != "cut") return;
    if (!model_.doc()->active().isSheetPart()) return;
    const int i = endType_->findData("throughAll");
    if (i >= 0 && endType_->currentIndex() != i) endType_->setCurrentIndex(i);
}

bool ExtrudePanel::tabFieldsShown() const {
    if (assemblyMode() || endType_->currentData().toString() != "blind") return false;
    if (operation() != "add" && operation() != "new") return false;
    const auto d = model_.doc();
    return d->active().isSheetPart();
}

void ExtrudePanel::updateThinRows() {
    const bool sheet = model_.doc()->active().isSheetPart() && !assemblyMode();
    thin_->setEnabled(!sheet);
    const bool on = thin_->isChecked() && !sheet;
    form_->setRowVisible(thinThicknessRow_, on);
    form_->setRowVisible(thinSide_, on);
}

void ExtrudePanel::updateFeat001Rows() {
    const QString t = endType_->currentData().toString();
    const bool oneSided = t != "symmetric" && t != "throughAllBoth";
    form_->setRowVisible(second_, oneSided);
    const bool second = oneSided && second_->isChecked();
    const QString t2 = end2Type_->currentData().toString();
    form_->setRowVisible(end2TypeRow_, second);
    form_->setRowVisible(depth2Row_, second && t2 == "blind");
    end2Label_->setFieldVisible(second && t2 == "upTo");
    form_->setRowVisible(end2OffsetRow_, second && t2 == "upTo");
    form_->setRowVisible(draft2_, second);
    form_->setRowVisible(draft2Row_, second && draft2_->isChecked());
    startLabel_->setFieldVisible(startFromBox_->isChecked());
    form_->setRowVisible(draftRow_, draft_->isChecked());
}

void ExtrudePanel::syncDraft2() {
    if (!draft2Linked_) return;
    const QSignalBlocker b1(draft2_), b2(draft2Angle_->widget()), b3(draft2Outward_);
    draft2_->setChecked(draft_->isChecked());
    draft2Angle_->widget()->setText(draftAngle_->widget()->text());
    draft2Outward_->setChecked(draftOutward_->isChecked());
    updateFeat001Rows();
}

void ExtrudePanel::updateTabRows() {
    const bool on = tabFieldsShown();
    form_->setRowVisible(tabLeftRow_, on);
    form_->setRowVisible(tabRightRow_, on);
}

Json ExtrudePanel::definition() const {
    const auto d = model_.doc();
    Json tab = Json::object();
    if (tabFieldsShown())
        for (auto [f, key] : {std::pair{tabLeft_, "left"}, std::pair{tabRight_, "right"}})
            if (!f->widget()->text().trimmed().isEmpty()) tab[key] = f->expression();
    const std::string type = endType_->currentData().toString().toStdString();
    Json end{{"type", type}};
    if (type == "blind" || type == "symmetric") end["depth"] = depth_->expression();
    if (type == "upTo") {
        Json to = Json::array();
        for (const auto& r : upTo_) to.push_back(r.second);
        end["to"] = to;
        const std::string off = upToOffset_->expression();
        if (!off.empty() && off != "0" && off != "0 " + d->lengthUnit()) end["offset"] = off;
    }
    Json def{{"type", "extrude"},
                     {"sketch", sketch_},
                     {"profiles", profilesJson()},
                     {"direction", reverse_->isChecked() ? "reverse" : "normal"},
                     {"end", end},
                     {"operation", operation()},
                     {"targets", targets().empty() ? Json("all") : Json(targets())}};
    if (!tab.empty()) def["tab"] = tab;
    if (editing_) {
        if (!sheetCutMode_.empty()) def["sheetCut"] = sheetCutMode_;
    } else if (operation() == "cut" && !assemblyMode() && d->active().isSheetPart()) {
        def["sheetCut"] = "section";
    }
    if (thin_->isChecked() && thin_->isEnabled()) {
        Json thin = {{"thickness", thinThickness_->expression()}};
        if (thinSide_->current() != "symmetric") thin["side"] = thinSide_->current().toStdString();
        def["thin"] = thin;
        def["profiles"] = "all";
    }
    {
        Json start = Json::object();
        if (!startFrom_.is_null()) start["from"] = startFrom_;
        const std::string off = startOffset_->expression();
        if (!off.empty() && off != "0" && off != "0 " + d->lengthUnit()) start["offset"] = off;
        if (!start.empty()) def["start"] = start;
    }
    if (second_->isChecked() && type != "symmetric" && type != "throughAllBoth") {
        const std::string t2 = end2Type_->currentData().toString().toStdString();
        Json e2{{"type", t2}};
        if (t2 == "blind") e2["depth"] = depth2_->expression();
        if (t2 == "upTo") {
            Json to = Json::array();
            for (const auto& r : end2To_) to.push_back(r.second);
            e2["to"] = to;
            const std::string off = end2Offset_->expression();
            if (!off.empty() && off != "0" && off != "0 " + d->lengthUnit()) e2["offset"] = off;
        }
        def["end2"] = e2;
        const bool on1 = draft_->isChecked(), on2 = draft2_->isChecked();
        const bool same = on1 == on2 && (!on2 || (draft2Angle_->expression() == draftAngle_->expression() &&
                                                  draft2Outward_->isChecked() == draftOutward_->isChecked()));
        if (!same) {
            Json dr = {{"angle", on2 ? draft2Angle_->expression() : std::string("0")}};
            if (on2 && draft2Outward_->isChecked()) dr["outward"] = true;
            def["draft2"] = dr;
        }
    }
    if (draft_->isChecked()) {
        Json dr = {{"angle", draftAngle_->expression()}};
        if (draftOutward_->isChecked()) dr["outward"] = true;
        def["draft"] = dr;
    }
    return def;
}

std::optional<double> ExtrudePanel::depthMm() const {
    const auto d = model_.doc();
    auto q = api_variables::of(model_.session()).checkExpression(depth_->expression(), expr::LENGTH);
    if (!q) return std::nullopt;
    return q->value;
}

void ExtrudePanel::autoDirection() {
    if (editing_ || reverseTouched_) return;
    bool onFace = false;
    const auto d = model_.doc();
    if (const auto f = d->active().find(sketch_); f && f->sketchData()) onFace = f->sketchData()->plane.onFace();
    const bool isCut = operation() == "cut" || operation() == "intersect";
    bool want = onFace && isCut;
    if (isCut && !sketch_.empty()) {
        auto& s = model_.session();
        const auto mN = api_features::of(s).extrudeSideMaterial(sketch_, profilesJson(), false, selectionState());
        const auto mR = api_features::of(s).extrudeSideMaterial(sketch_, profilesJson(), true, selectionState());
        if (mN && mR) want = *mN == api::SideMaterial::None && *mR != api::SideMaterial::None;
    }
    if (reverse_->isChecked() == want) return;
    const QSignalBlocker b(reverse_);
    reverse_->setChecked(want);
    changed();
}

bool ExtrudePanel::symmetric() const { return endType_->currentData().toString() == "symmetric"; }
bool ExtrudePanel::reversed() const { return reverse_->isChecked(); }

void ExtrudePanel::setDepthFromManipulator(double mm, bool flipDirection) {
    const auto u = api_variables::of(model_.session()).units();
    if (flipDirection) {
        const QSignalBlocker b(reverse_);
        reverse_->setChecked(!reverse_->isChecked());
        reverseTouched_ = true;
    }
    depth_->widget()->setText(plainNumber(mm / expr::lengthFactor(u.length)));
    if (flipDirection) autoOperation(true);
    changed();
}

QString ExtrudePanel::depthText() const { return depth_->widget()->text(); }

void ExtrudePanel::restoreDepth(const QString& text, bool reversed) {
    const bool flip = reversed != reverse_->isChecked();
    if (flip) {
        const QSignalBlocker b(reverse_);
        reverse_->setChecked(reversed);
        autoOperation(true);
    }
    depth_->widget()->setText(text);
    changed();
}

RevolvePanel::RevolvePanel(PanelModel& model, QWidget* parent)
    : FeaturePanel(model, txt("ui.common.revolve"), parent), axisSel_(model.session(), "axis") {
    setObjectName("revolvePanel");
    axis_ = addSelectionField("revolveAxis", txt("ui.common.axis"), txt("ui.feature.selectAnAxis"), [this](int i) {
        if (axisSel_.hasSet() && i < int(axisSel_.picks().size())) {
            axisSel_.click(axisSel_.picks()[size_t(i)], selectionState());
            return;
        }
        clearAxis();
    });
    bindParam(axis_->widget(), {"axis"});
    axis_->setRequired(true);
    axisItems_ = axis_->items();
    profileAxis_.add(profiles_);
    profileAxis_.add(axis_);
    profileAxis_.setActive(profiles_);
    angleType_ = new ChoiceBox({{"full", txt("ui.feature.fullTurn"), "angleType_full"}, {"angle", txt("ui.feature.byAngle"), "angleType_angle"}, {"symmetric", txt("ui.common.symmetric"), "angleType_symmetric"}});
    angleType_->setObjectName("angleType");
    form_->addRow(txt("ui.feature.angleType"), angleType_);
    auto* angleRow = new QHBoxLayout;
    angle_ = newDimensionField("angle.value");
    angle_->widget()->setObjectName("angle");
    angleRow->addWidget(dimRow(angle_->widget()), 1);
    reverse_ = new FlipButton("revolveReverse", txt("ui.feature.revolveReverse"));
    angleRow->addWidget(reverse_);
    form_->addRow(txt("ui.common.angle"), angleRow);
    angleRow_ = angleRow;
    auto* angle2Row = new QHBoxLayout;
    second_ = new QCheckBox(txt("ui.feature.revolveSecond"));
    second_->setObjectName("revolveSecond");
    angle2_ = newDimensionField("angle.value2");
    angle2_->widget()->setObjectName("angle2");
    angle2Row->addWidget(second_);
    angle2Row->addWidget(dimRow(angle2_->widget()), 1);
    form_->addRow(txt("ui.feature.revolveAngle2"), angle2Row);
    angle2Row_ = angle2Row;
    connect(reverse_, &QToolButton::toggled, this, &RevolvePanel::changed);
    connect(second_, &QCheckBox::toggled, this, [this] {
        updateAngleRow();
        changed();
    });
    connect(angle2_->widget(), &QLineEdit::textEdited, this, &RevolvePanel::changed);
    thin_ = new QCheckBox(txt("ui.feature.thinWall"));
    thin_->setObjectName("revolveThin");
    thin_->setToolTip(txt("ui.feature.thinWallTip"));
    form_->addRow(QString(), thin_);
    thinThicknessRow_ = new QWidget;
    {
        auto* r = new QHBoxLayout(thinThicknessRow_);
        r->setContentsMargins(0, 0, 0, 0);
        thinThickness_ = newDimensionField("thin.thickness");
        thinThickness_->widget()->setObjectName("revolveThinThickness");
        r->addWidget(dimRow(thinThickness_->widget()), 1);
    }
    form_->addRow(txt("ui.feature.thinThickness"), thinThicknessRow_);
    thinSide_ = new ChoiceBox({{"symmetric", txt("ui.feature.ribSymmetric"), "revolveThinSymmetric"},
                               {"first", txt("ui.feature.ribFirst"), "revolveThinFirst"},
                               {"second", txt("ui.feature.ribSecond"), "revolveThinSecond"}});
    thinSide_->setObjectName("revolveThinSide");
    form_->addRow(txt("ui.feature.thinSide"), thinSide_);
    connect(thin_, &QCheckBox::toggled, this, [this] {
        updateThinRows();
        changed();
    });
    connect(thinThickness_->widget(), &QLineEdit::textEdited, this, &RevolvePanel::changed);
    connect(thinSide_, &ChoiceBox::chosen, this, [this] { changed(); });
    revolveOpRow_ = buildOperationRow();
    form_->addRow(txt("ui.feature.operation"), revolveOpRow_);
    buildTargetsRow();
    addSectionOf("revolveThinWall", "ui.panelSection.thinWall", {thin_, thinThicknessRow_, thinSide_});
    addSectionOf("revolveInstances", "ui.panelSection.instances", {targets_});
    connect(angleType_, &ChoiceBox::currentIndexChanged, this, [this] {
        updateAngleRow();
        changed();
    });
    connect(angle_->widget(), &QLineEdit::textEdited, this, &RevolvePanel::changed);
}

void RevolvePanel::updateAngleRow() {
    const bool full = angleType_->currentData().toString() == "full";
    form_->setRowVisible(angleRow_, angleRows_ && !full);
    const bool byAngle = angleType_->currentData().toString() == "angle";
    form_->setRowVisible(angle2Row_, angleRows_ && byAngle);
    angle2_->widget()->setEnabled(second_->isChecked());
}

void RevolvePanel::clearAxis() {
    axisDatum_.clear();
    axisLine_.clear();
    axisAux_.clear();
    axisAuxPreview_.reset();
    axisRef_ = Json();
    axisRefTarget_.reset();
}

void RevolvePanel::defaultAxis() {
    clearAxis();
    axisSel_.clear();
    axisTargets_.clear();
    const auto d = model_.doc();
    const auto f = sketch_.empty() ? nullptr : d->active().find(sketch_);
    if (!f || !f->sketchData()) return;
    std::vector<std::string> lines;
    for (const auto& e : f->sketchData()->entities)
        if (e.type == sketch::EntityType::Line && e.construction) lines.push_back(e.id);
    if (lines.size() == 1) axisLine_ = lines.front();
}

void RevolvePanel::startNew(const std::optional<std::string>& sketch) {
    editing_.reset();
    sketch_ = sketch.value_or("");
    regions_.reset();
    title_->setText(baseTitle_);
    defaultAxis();
    angleType_->setCurrentIndex(0);
    {
        const auto d = model_.doc();
        angle_->widget()->setText(plainNumber(REVOLVE_DEFAULT_ANGLE_DEG * std::numbers::pi / 180 / expr::angleFactor(api_variables::of(model_.session()).units().angle)));
        angle2_->widget()->setText(angle_->widget()->text());
    }
    reverse_->setChecked(false);
    second_->setChecked(false);
    updateAngleRow();
    thin_->setChecked(false);
    thinThickness_->widget()->setText(plainNumber(2 / expr::lengthFactor(api_variables::of(model_.session()).units().length)));
    thinSide_->setCurrent("symmetric");
    updateThinRows();
    defaultOperation();
    applyAssemblyRevolve({});
    banner_->hide();
    syncProfileAxis();
    changed();
}

void RevolvePanel::applyAssemblyRevolve(const std::vector<std::string>& targets) {
    if (!revolveOpRow_ || objectName() != "revolvePanel") return;
    const bool on = assemblyMode();
    form_->setRowVisible(revolveOpRow_, !on);
    if (on) {
        setOperation("cut");
        if (!editing_) title_->setText(txt("ui.feature.assemblyRevolveCut"));
    }
    loadTargets(targets);
}

void RevolvePanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || !f->revolve()) return;
    editing_ = featureId;
    const auto& r = *f->revolve();
    sketch_ = r.sketch();
    loadProfiles(r.profiles());
    axisSel_.clear();
    axisTargets_.clear();
    clearAxis();
    lastAxis_ = false;
    axisDatum_ = r.axisFeature().empty() ? r.axisDatum() : r.axisFeature();
    if (const auto cs = csysPickName(r.axisRef())) axisDatum_ = *cs;
    else if (r.axisRef().is_object() && (r.axisRef().contains("edge") || r.axisRef().contains("face"))) axisRef_ = r.axisRef();
    axisLine_ = r.axisSketchLine();
    title_->setText(QString::fromStdString(f->name()));
    angleType_->setCurrentIndex(r.angleType() == "angle" ? 1 : r.angleType() == "symmetric" ? 2 : 0);
    angle_->widget()->setText(r.angleValue().empty() ? plainNumber(REVOLVE_DEFAULT_ANGLE_DEG * std::numbers::pi / 180 / expr::angleFactor(api_variables::of(model_.session()).units().angle))
                                         : displayExpr(r.angleValue(), d->angleUnit()));
    reverse_->setChecked(r.reverse());
    second_->setChecked(!r.angleValue2().empty());
    angle2_->widget()->setText(r.angleValue2().empty() ? angle_->widget()->text() : displayExpr(r.angleValue2(), d->angleUnit()));
    updateAngleRow();
    thin_->setChecked(!r.thinThickness().empty());
    thinThickness_->widget()->setText(r.thinThickness().empty() ? plainNumber(2 / expr::lengthFactor(api_variables::of(model_.session()).units().length))
                                                    : displayExpr(r.thinThickness(), d->lengthUnit()));
    thinSide_->setCurrent(r.thinSide().empty() ? QString("symmetric") : QString::fromStdString(r.thinSide()));
    updateThinRows();
    setOperation(r.operation());
    applyAssemblyRevolve(r.targets());
    banner_->hide();
    syncProfileAxis();
    changed();
}

void RevolvePanel::setSketch(const std::string& sketchId) {
    regions_.reset();
    const bool other = sketchId != sketch_;
    sketch_ = sketchId;
    if (other) profileSketchChanged();
    else if (axisDatum_.empty() && axisLine_.empty() && axisAux_.empty() && axisRef_.is_null()) defaultAxis();
    syncProfileAxis();
    refreshLabels();
    changed();
}

void RevolvePanel::profileSketchChanged() {
    syncProfileAxis();
    axisLine_.clear();
    if (axisDatum_.empty() && axisAux_.empty() && axisRef_.is_null()) defaultAxis();
}

void RevolvePanel::setAxisDatum(const std::string& axis) {
    clearAxis();
    axisDatum_ = axis;
    changed();
}

bool RevolvePanel::pick(const PickTarget& t) {
    lastAxis_ = false;
    if (t.kind == PickTarget::Kind::Region) {
        toggleRegion(t.body, t.name);
        return true;
    }
    if (t.kind == PickTarget::Kind::SketchEntity && profileAxis_.active() == profiles_) return pickProfileSketch(t);
    return pickAxis(t);
}

bool RevolvePanel::takesContextPick(const PickTarget& t) const {
    return !sketch_.empty() && (t.kind == PickTarget::Kind::Edge || t.kind == PickTarget::Kind::Face);
}

void RevolvePanel::syncProfileAxis() { profileAxis_.setActive(sketch_.empty() && !editing_ ? profiles_ : axis_); }

bool RevolvePanel::pickAxis(const PickTarget& t) {
    const std::string ref = pickRef(t);
    if (ref.empty()) return false;
    if (t.kind == PickTarget::Kind::Axis && csysPartOf(t.name)) {
        lastAxis_ = true;
        axisSel_.clear();
        axisTargets_.clear();
        setAxisDatum(t.name);
        return true;
    }
    api::SelectionFilter filter;
    filter.valueKeys = {"datum", "feature", "sketchLine", "edge", "face"};
    if (!sketch_.empty())
        if (auto st = api_sketch::of(model_.session()).sketchState(sketch_)) filter.inPlane = st->frame;
    lastAxis_ = true;
    const auto outcome = axisSel_.click(ref, selectionState(), filter);
    if (outcome == SelectionField::Outcome::Rejected) return false;
    if (outcome == SelectionField::Outcome::Accepted) {
        const Json& v = axisSel_.value();
        if (v.contains("sketchLine") && v["sketchLine"].value("sketch", std::string()) != sketch_) {
            axisSel_.clear();
            return false;
        }
    }
    axisTargets_[ref] = t;
    adoptAxis();
    changed();
    return true;
}

void RevolvePanel::adoptAxis() {
    if (!axisSel_.hasValue() || axisSel_.pending()) return;
    const Json v = axisSel_.value();
    const std::vector<Json> aux = axisSel_.aux();
    const QString label = axisSel_.label();
    const auto preview = axisSel_.valuePreview();
    std::optional<PickTarget> target;
    if (axisTargets_.size() == 1) target = axisTargets_.begin()->second;
    axisSel_.clear();
    axisTargets_.clear();
    clearAxis();
    if (!aux.empty()) {
        axisAux_ = aux, axisAuxLabel_ = label;
        if (preview && preview->axis) axisAuxPreview_ = preview->axis;
    } else if (v.contains("datum")) axisDatum_ = v["datum"];
    else if (v.contains("feature")) axisDatum_ = v["feature"];
    else if (v.contains("sketchLine")) axisLine_ = v["sketchLine"].value("entity", std::string());
    else if (v.contains("edge") || v.contains("face")) axisRef_ = v, axisRefTarget_ = target;
}

QString RevolvePanel::needed() const {
    if (lastAxis_ && !axisSel_.hint().isEmpty() && axisSel_.hint() != text("ui.sel.need.axis")) return axisSel_.hint();
    return wantsBaseSketch() ? FeaturePanel::needed() : text("ui.need.profileOrAxis");
}

FeaturePanel::PickOutcome RevolvePanel::pickTree(const TreePick& p) {
    if (!p.target || p.target->kind != PickTarget::Kind::Axis) return PickOutcome::NotTaken;
    return pickAxis(*p.target) ? PickOutcome::Taken : PickOutcome::Refused;
}

void RevolvePanel::setAxisLine(const std::string& lineId) {
    clearAxis();
    axisLine_ = lineId;
    refreshLabels();
    changed();
}

void RevolvePanel::updateLabels() {
    adoptAxis();
    FeaturePanel::updateLabels();
    std::vector<SelectionItem> axis;
    QString caption;
    if (axisSel_.hasSet()) {
        for (const auto& r : axisSel_.picks()) {
            SelectionItem it{objectCaption(model_.session(), r, CaptionStyle::Candidate, selectionState()), {}, {}};
            if (auto tt = axisTargets_.find(r); tt != axisTargets_.end()) it.targets.push_back(tt->second);
            axis.push_back(std::move(it));
        }
        if (const auto* c = axisSel_.current()) caption = candidateLabel(model_.session(), *c, selectionState()) + txt("ui.feature.waitsForYes");
        else caption = axisSel_.hint();
    } else if (!axisAux_.empty())
        axis.push_back({axisAuxLabel_, {}, {}});
    else if (!axisDatum_.empty())
        axis.push_back({objectCaption(model_.session(), axisDatum_, CaptionStyle::List, selectionState()), {{PickTarget::Kind::Axis, {}, axisDatum_}}, {}});
    else if (!axisLine_.empty())
        axis.push_back({txt("ui.feature.line") + QString::fromStdString(axisLine_), {{PickTarget::Kind::SketchEntity, sketch_, axisLine_}}, {}});
    else if (!axisRef_.is_null()) {
        const std::string name = axisRef_.contains("edge") ? axisRef_["edge"].get<std::string>() : axisRef_["face"].get<std::string>();
        SelectionItem it{objectCaption(model_.session(), name, CaptionStyle::List, selectionState()), {}, {}};
        if (axisRefTarget_) it.targets.push_back(*axisRefTarget_);
        axis.push_back(std::move(it));
    }
    axis_->setSelection(std::move(axis), caption);
    showExprState(angle_, expr::ANGLE);
    if (second_->isChecked()) showExprState(angle2_, expr::ANGLE);
    if (thin_->isChecked()) showExprState(thinThickness_, expr::LENGTH);
}

void RevolvePanel::updateThinRows() {
    const bool revolve = objectName() == "revolvePanel";
    const bool sheet = model_.doc()->active().isSheetPart() && !assemblyMode();
    form_->setRowVisible(thin_, revolve);
    thin_->setEnabled(!sheet);
    const bool on = revolve && thin_->isChecked() && !sheet;
    form_->setRowVisible(thinThicknessRow_, on);
    form_->setRowVisible(thinSide_, on);
}

Json RevolvePanel::axisJson() const {
    if (!axisAux_.empty()) return Json{{"aux", 0}};
    if (!axisRef_.is_null()) return axisRef_;
    return axisDatum_.empty() ? Json{{"sketchLine", axisLine_}} : lineRefOf(axisDatum_);
}

void RevolvePanel::loadAxis(const Json& a) {
    axisSel_.clear();
    axisTargets_.clear();
    clearAxis();
    axisDatum_ = a.contains("datum") ? a["datum"].get<std::string>() : a.value("feature", std::string());
    if (const auto cs = csysPickName(a)) axisDatum_ = *cs;
    else if (a.is_object() && (a.contains("edge") || a.contains("face"))) axisRef_ = a;
    axisLine_ = a.value("sketchLine", std::string());
}

Json RevolvePanel::definition() const {
    const Json axis = axisJson();
    const std::string type = angleType_->currentData().toString().toStdString();
    Json angle = {{"type", type}};
    if (type != "full") angle["value"] = angle_->expression();
    if (type == "angle" && second_->isChecked()) angle["value2"] = angle2_->expression();
    Json def{{"type", "revolve"}, {"sketch", sketch_}, {"profiles", profilesJson()}, {"axis", axis},
                  {"angle", angle},    {"operation", operation()}, {"targets", targets().empty() ? Json("all") : Json(targets())}};
    if (type != "full" && reverse_->isChecked()) def["reverse"] = true;
    if (objectName() == "revolvePanel" && thin_->isChecked() && thin_->isEnabled()) {
        Json thin = {{"thickness", thinThickness_->expression()}};
        if (thinSide_->current() != "symmetric") thin["side"] = thinSide_->current().toStdString();
        def["thin"] = thin;
        def["profiles"] = "all";
    }
    return def;
}

CoilPanel::CoilPanel(PanelModel& model, QWidget* parent) : RevolvePanel(model, parent) {
    setObjectName("coilPanel");
    baseTitle_ = txt("ui.common.sweep");
    title_->setText(baseTitle_);
    pathKind_ = new ChoiceBox({{"curve", txt("ui.feature.pathCurve"), "helixPathKind_curve"}, {"helix", txt("ui.feature.pathHelix"), "helixPathKind_helix"}});
    pathKind_->setObjectName("helixPathKind");
    pathKind_->setCurrent("helix");
    {
        int row = -1;
        QFormLayout::ItemRole role{};
        form_->getWidgetPosition(profileItems_->widget(), &row, &role);
        form_->insertRow(row + 1, txt("ui.feature.pathType"), pathKind_);
    }
    connect(pathKind_, &ChoiceBox::chosen, this, [this](const QString& id) {
        if (id != "curve") return;
        pathKind_->setCurrent("helix");
        emit pathKindChosen(false);
    });
    angleRows_ = false;
    form_->setRowVisible(angleType_, false);
    form_->setRowVisible(angleRow_, false);
    form_->setRowVisible(angle2Row_, false);
    auto exprRow = [&](const char* name, ExprField*& field, const char* param) {
        auto* w = new QWidget;
        auto* r = new QHBoxLayout(w);
        r->setContentsMargins(0, 0, 0, 0);
        field = newDimensionField(param);
        field->widget()->setObjectName(name);
        r->addWidget(dimRow(field->widget()), 1);
        connect(field->widget(), &QLineEdit::textEdited, this, &CoilPanel::changed);
        return w;
    };
    auto insert = [&](const QString& label, QWidget* w) { form_->insertRow(form_->rowCount() - 1, label, w); };
    insert(txt("ui.common.pitch"), exprRow("coilPitch", pitch_, "pitch"));
    extent_ = new ChoiceBox({{"turns", txt("ui.feature.numberOfTurns"), "coilExtent_turns"}, {"height", txt("ui.common.height"), "coilExtent_height"}});
    extent_->setObjectName("coilExtent");
    insert(txt("ui.feature.defineBy"), extent_);
    insert(txt("ui.common.value"), exprRow("coilValue", value_, "height"));
    hand_ = new ChoiceBox({{"right", txt("ui.feature.rightHand"), "coilHand_right"}, {"left", txt("ui.feature.leftHand"), "coilHand_left"}});
    hand_->setObjectName("coilHand");
    insert(txt("ui.feature.winding"), hand_);
    insert(txt("ui.feature.startAngle"), exprRow("coilStart", start_, "startAngle"));
    spring_ = new QCheckBox(txt("ui.feature.springConventional"));
    spring_->setObjectName("coilSpring");
    spring_->setToolTip(txt("ui.feature.springConventionalTip"));
    insert(QString(), spring_);
    connect(spring_, &QCheckBox::toggled, this, &CoilPanel::changed);
    connect(extent_, &ChoiceBox::currentIndexChanged, this, [this] {
        value_->widget()->setText(extent_->currentData().toString() == "turns" ? QString("5")
                                                                     : plainNumber(50 / expr::lengthFactor(api_variables::of(model_.session()).units().length)));
        changed();
    });
    connect(hand_, &ChoiceBox::currentIndexChanged, this, &CoilPanel::changed);
    addSectionOf("coilWinding", "ui.panelSection.windingDrawing", {hand_, start_->widget(), spring_});
}

void CoilPanel::startNew(const std::optional<std::string>& sketch) {
    RevolvePanel::startNew(sketch);
    title_->setText(baseTitle_);
    const double f = expr::lengthFactor(api_variables::of(model_.session()).units().length);
    pitch_->widget()->setText(plainNumber(10 / f));
    {
        const QSignalBlocker b(extent_);
        extent_->setCurrentIndex(0);
    }
    value_->widget()->setText("5");
    hand_->setCurrentIndex(0);
    start_->widget()->setText("0");
    {
        const QSignalBlocker b(spring_);
        spring_->setChecked(false);
    }
    changed();
}

void CoilPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || !doc::isHelicalSweep(*f)) return;
    startNew(std::nullopt);
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    const Json& def = f->pattern()->def();
    sketch_ = def["sketch"];
    if (def["profiles"].is_array()) {
        regions_ = std::vector<std::string>{};
        for (const auto& r : def["profiles"]) regions_->push_back(r);
    } else {
        regions_.reset();
    }
    loadAxis(def["axis"]);
    pitch_->widget()->setText(displayExpr(def["pitch"].get<std::string>(), d->lengthUnit()));
    {
        const QSignalBlocker b(extent_);
        extent_->setCurrentIndex(def.contains("height") ? 1 : 0);
    }
    value_->widget()->setText(def.contains("height") ? displayExpr(def["height"].get<std::string>(), d->lengthUnit())
                                           : QString::fromStdString(def.value("turns", std::string("1"))));
    hand_->setCurrentIndex(def.value("hand", std::string("right")) == "left" ? 1 : 0);
    start_->widget()->setText(def.contains("startAngle") ? displayExpr(def["startAngle"].get<std::string>(), d->angleUnit()) : QString("0"));
    {
        const QSignalBlocker b(spring_);
        spring_->setChecked(def.value("spring", false));
    }
    setOperation(def["operation"]);
    syncProfileAxis();
    changed();
}

void CoilPanel::updateLabels() {
    RevolvePanel::updateLabels();
    const auto d = model_.doc();
    showExprState(pitch_, expr::LENGTH);
    const bool turns = extent_->currentData().toString() == "turns";
    showExprState(value_, turns ? expr::DIMLESS : expr::LENGTH);
    DimensionField::of(value_->widget())->toleranceEdit()->widget()->setVisible(!turns);
    showExprState(start_, expr::ANGLE);
}

Json CoilPanel::definition() const {
    const auto d = model_.doc();
    Json def = {{"type", "sweep"}, {"sketch", sketch_}, {"profiles", profilesJson()}, {"path", {{"helix", true}}},
                     {"axis", axisJson()}, {"pitch", pitch_->expression()}};
    if (extent_->currentData().toString() == "turns") def["turns"] = value_->expression();
    else def["height"] = value_->expression();
    if (hand_->currentData().toString() == "left") def["hand"] = "left";
    const std::string a = start_->expression();
    if (!a.empty() && a != "0") def["startAngle"] = a;
    if (spring_->isChecked()) def["spring"] = true;
    def["operation"] = operation();
    return def;
}

std::vector<PickTarget> ExtrudePanel::selectedTargets() const {
    std::vector<PickTarget> out;
    if (!upToMode()) return out;
    for (const auto& [t, j] : upTo_) {
        const auto f = t.kind == PickTarget::Kind::Plane ? model_.doc()->active().find(t.name) : nullptr;
        out.push_back(f && f->type() == doc::FeatureType::ParamSurface ? PickTarget{PickTarget::Kind::Plane, {}, paramSurfacePickName(t.name)} : t);
    }
    return out;
}

std::vector<PickTarget> RevolvePanel::selectedTargets() const {
    if (!axisLine_.empty() && !sketch_.empty()) return {PickTarget{PickTarget::Kind::SketchEntity, sketch_, axisLine_}};
    if (!axisDatum_.empty()) return {PickTarget{PickTarget::Kind::Axis, {}, axisDatum_}};
    if (axisRefTarget_) return {*axisRefTarget_};
    return {};
}

std::optional<std::pair<Point3, Vec3>> RevolvePanel::axisWorld() const {
    if (!axisAux_.empty()) {
        if (!axisAuxPreview_ || axisAuxPreview_->second.norm() < 1e-12) return std::nullopt;
        return std::make_pair(axisAuxPreview_->first, Vec3(axisAuxPreview_->second.normalized()));
    }
    if (!axisRef_.is_null()) {
        if (!axisRef_.contains("edge")) return std::nullopt;
        const auto info = api_geometry::of(model_.session()).topologyInfo(axisRef_["edge"].get<std::string>(), selectionState());
        if (!info || !info->curve || info->curve->kind != kernel::CurveInfo::Kind::Line) return std::nullopt;
        const Vec3 d = info->curve->p2 - info->curve->p1;
        if (d.norm() < 1e-9) return std::nullopt;
        return std::make_pair(info->curve->p1, Vec3(d.normalized()));
    }
    if (!axisDatum_.empty()) {
        const char* ids[3] = {"axis:x", "axis:y", "axis:z"};
        const Vec3 dirs[3] = {Vec3::UnitX(), Vec3::UnitY(), Vec3::UnitZ()};
        for (int k = 0; k < 3; ++k)
            if (axisDatum_ == ids[k]) return std::make_pair(Point3(Point3::Zero()), dirs[k]);
        const auto g = api_geometry::of(model_.session()).referenceGeometry(selectionState());
        if (!g) return std::nullopt;
        if (const auto cp = csysPartOf(axisDatum_)) {
            const auto cs = g->csys.find(cp->csys);
            if (cs == g->csys.end()) return std::nullopt;
            const Vec3 dir = cp->part == "x" ? cs->second.x : cp->part == "y" ? cs->second.y : cp->part == "z" ? cs->second.normal : Vec3::Zero();
            if (dir.norm() < 1e-12) return std::nullopt;
            return std::make_pair(cs->second.origin, Vec3(dir.normalized()));
        }
        const auto it = g->axes.find(axisDatum_);
        if (it == g->axes.end() || it->second.dir.norm() < 1e-12) return std::nullopt;
        return std::make_pair(it->second.point, Vec3(it->second.dir.normalized()));
    }
    if (axisLine_.empty() || sketch_.empty()) return std::nullopt;
    const auto d = model_.doc();
    const auto f = d->active().find(sketch_);
    const sketch::Entity* line = f && f->sketchData() ? f->sketchData()->findEntity(axisLine_) : nullptr;
    auto st = api_sketch::of(model_.session()).sketchState(sketch_);
    if (!line || !st) return std::nullopt;
    const auto& pts = st->result.state.points;
    if (!pts.count(line->p1) || !pts.count(line->p2)) return std::nullopt;
    const Point3 a = st->frame.toWorld(pts.at(line->p1)), b = st->frame.toWorld(pts.at(line->p2));
    if ((b - a).norm() < 1e-9) return std::nullopt;
    return std::make_pair(a, Vec3((b - a).normalized()));
}

std::optional<RevolvePanel::TurnFrame> RevolvePanel::turnFrame() const {
    if (!angleRows_ || angleType_->currentData().toString() == "full") return std::nullopt;
    if (axisSel_.pending()) return std::nullopt;
    const auto deg = manipulatorValueMm();
    if (!deg || sketch_.empty()) return std::nullopt;
    const auto ax = axisWorld();
    if (!ax) return std::nullopt;
    auto st = api_sketch::of(model_.session()).sketchState(sketch_);
    if (!st) return std::nullopt;
    Point2 c = Point2::Zero();
    int n = 0;
    for (const auto& r : st->result.profiles.regions)
        if (r.depth % 2 == 0) c += r.interiorPoint, ++n;
    if (!n) return std::nullopt;
    c /= n;
    const Point3 p = st->frame.toWorld(c);
    const Vec3 axisDir = ax->second * (reverse_->isChecked() ? -1.0 : 1.0);
    const Vec3 radial = (p - ax->first) - axisDir * (p - ax->first).dot(axisDir);
    const double radius = radial.norm();
    if (radius < 1e-6) return std::nullopt;
    const bool sym = angleType_->currentData().toString() == "symmetric";
    const double a = *deg * std::numbers::pi / 180 / (sym ? 2 : 1);
    const Eigen::AngleAxisd turn(a, axisDir);
    const Vec3 rTurned = turn * radial;
    const Point3 foot = ax->first + axisDir * (p - ax->first).dot(axisDir);
    return TurnFrame{foot + rTurned, axisDir.cross(rTurned).normalized(), radius};
}

std::optional<double> RevolvePanel::manipulatorValueMm() const {
    auto q = api_variables::of(model_.session()).checkExpression(angle_->expression(), expr::ANGLE);
    if (!q) return std::nullopt;
    return q->value * 180 / std::numbers::pi;
}

std::optional<LengthManipulatorSource::Axis> RevolvePanel::manipulatorAxis() const {
    const auto f = turnFrame();
    if (!f) return std::nullopt;
    return Axis{f->base, f->dir};
}

double RevolvePanel::manipulatorScale() const {
    const auto f = turnFrame();
    if (!f) return 1;
    const bool sym = angleType_->currentData().toString() == "symmetric";
    return 180 / (std::numbers::pi * f->radius) * (sym ? 2 : 1);
}

void RevolvePanel::setFromManipulator(double v0, bool, double along) {
    const double deg = std::clamp(v0 + along, MANIP_ANGLE_MIN_DEG, MANIP_ANGLE_MAX_DEG);
    angle_->widget()->setText(plainNumber(deg * std::numbers::pi / 180 / expr::angleFactor(api_variables::of(model_.session()).units().angle)));
    changed();
}

void RevolvePanel::restoreManipulator(const QString& text, bool flip) {
    angle_->widget()->setText(text);
    reverse_->setChecked(flip);
    changed();
}

std::optional<LengthManipulatorSource::Axis> ExtrudePanel::manipulatorAxis() const {
    if (!canAccept()) return std::nullopt;
    if (definition()["end"]["type"].get<std::string>().rfind("throughAll", 0) == 0) return std::nullopt;
    const auto depth = depthMm();
    if (!depth) return std::nullopt;
    auto st = api_sketch::of(model_.session()).sketchState(sketch());
    if (!st) return std::nullopt;
    Point2 c = Point2::Zero();
    int n = 0;
    for (const auto& r : st->result.profiles.regions)
        if (r.depth % 2 == 0) c += r.interiorPoint, ++n;
    if (!n) return std::nullopt;
    c /= n;
    const auto& f = st->frame;
    const Vec3 dir = f.normal * (reversed() ? -1.0 : 1.0);
    const double off = symmetric() ? *depth / 2 : *depth;
    return Axis{f.toWorld(c) + dir * off, dir};
}

void ExtrudePanel::setFromManipulator(double v0, bool flip0, double along) {
    const double depth = v0 + along;
    bool wantReverse = flip0;
    if (!symmetric() && depth < 0) wantReverse = !flip0;
    const double mag = std::max(std::abs(depth), kernel::KERNEL_MIN_DIMENSION);
    setDepthFromManipulator(mag, wantReverse != reversed());
}

std::optional<LengthManipulatorSource::Axis> CoilPanel::manipulatorAxis() const {
    return dimManipulatorAxis(dimManipulatorArrow(model_.session(), definition(), editing_, "/height"));
}

std::optional<double> CoilPanel::manipulatorValueMm() const { return dimManipulatorValue(model_.session(), value_, false); }

QString CoilPanel::manipulatorText() const { return value_->widget()->text(); }

void CoilPanel::setFromManipulator(double v0, bool, double along) {
    dimManipulatorSet(model_.session(), value_, false, v0, along);
    changed();
}

void CoilPanel::restoreManipulator(const QString& text, bool) {
    value_->widget()->setText(text);
    changed();
}

}
