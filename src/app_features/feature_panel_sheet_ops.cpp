// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_panel_sheet_ops.h"

#include "app_features/panel_model.h"
#include "app_features/widgets.h"
#include "app_widgets/captions.h"
#include "app_widgets/messages.h"
#include "app_widgets/selection_field_api.h"
#include "api_variables/variables.h"
#include "doc/model.h"
#include "expr/quantity.h"

#include <QHBoxLayout>

#include <algorithm>

namespace construe::app {

SheetOpPanel::SheetOpPanel(PanelModel& model, Mode mode, QWidget* parent)
    : FeaturePanel(model, txt(mode == Mode::Thicken ? "ui.common.thicken" : "ui.common.surfaceTrim"), parent, Profiles::Hidden), mode_(mode) {
    const bool thick = mode_ == Mode::Thicken;
    setObjectName(thick ? "thickenPanel" : "surfaceTrimPanel");
    sheetField_ = addSelectionField(thick ? "thickenSheet" : "surfaceTrimSheet", txt("ui.feature.sheet"), txt("ui.feature.selectSheet"), [this](int i) {
        if (surface_) surface_.reset();
        else if (i < int(faces_.size())) faces_.erase(faces_.begin() + i);
    });
    bindParam(sheetField_->widget(), {"surface", "faces"});
    sheetField_->setManyFormat(txt("ui.common.facesN"));
    if (thick) {
        thickness_ = newDimensionField("thickness");
        thickness_->widget()->setObjectName("thickenThickness");
        form_->addRow(txt("ui.feature.thickness"), dimRow(thickness_->widget()));
        side_ = new ChoiceBox({{"normal", txt("ui.feature.sheetSideNormal"), "thickenSide_normal"},
                               {"reverse", txt("ui.feature.sheetSideReverse"), "thickenSide_reverse"},
                               {"symmetric", txt("ui.common.symmetric"), "thickenSide_symmetric"}});
        side_->setObjectName("thickenSide");
        form_->addRow(txt("ui.feature.sheetSide"), side_);
        form_->addRow(txt("ui.feature.operation"), buildOperationRow());
        connect(thickness_->widget(), &QLineEdit::textEdited, this, &SheetOpPanel::changed);
        connect(side_, &ChoiceBox::chosen, this, &SheetOpPanel::changed);
    } else {
        keep_ = new ChoiceBox({{"normal", txt("ui.feature.sheetKeepNormal"), "surfaceTrimKeep_normal"},
                               {"reverse", txt("ui.feature.sheetKeepReverse"), "surfaceTrimKeep_reverse"}});
        keep_->setObjectName("surfaceTrimKeep");
        form_->addRow(txt("ui.feature.sheetKeep"), keep_);
        connect(keep_, &ChoiceBox::chosen, this, &SheetOpPanel::changed);
    }
}

void SheetOpPanel::startNew(const std::optional<std::string>&) {
    editing_.reset();
    title_->setText(baseTitle_);
    surface_.reset();
    faces_.clear();
    if (thickness_) {
        thickness_->widget()->setText(plainNumber(2 / expr::lengthFactor(api_variables::of(model_.session()).units().length)));
        side_->setCurrent("normal");
        setOperation("add");
    }
    if (keep_) keep_->setCurrent("normal");
    banner_->hide();
    changed();
}

void SheetOpPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != (mode_ == Mode::Thicken ? doc::FeatureType::Thicken : doc::FeatureType::SurfaceTrim)) return;
    editing_ = featureId;
    const Json& def = f->pattern()->def();
    surface_.reset();
    faces_.clear();
    if (def.contains("surface")) surface_ = def["surface"].get<std::string>();
    if (def.contains("faces"))
        for (const auto& x : def["faces"]) faces_.push_back(x);
    title_->setText(QString::fromStdString(f->name()));
    if (thickness_) {
        thickness_->widget()->setText(displayExpr(def["thickness"].get<std::string>(), d->lengthUnit()));
        side_->setCurrent(QString::fromStdString(def.value("side", std::string("normal"))));
        setOperation(def.value("operation", std::string("add")));
    }
    if (keep_) keep_->setCurrent(QString::fromStdString(def.value("keep", std::string("normal"))));
    banner_->hide();
    changed();
}

void SheetOpPanel::setSurface(const std::string& id) {
    surface_ = surface_ == id ? std::optional<std::string>() : std::optional<std::string>(id);
    faces_.clear();
    changed();
}

void SheetOpPanel::toggleFace(const std::string& name) {
    surface_.reset();
    auto it = std::find(faces_.begin(), faces_.end(), name);
    if (it == faces_.end()) faces_.push_back(name);
    else faces_.erase(it);
    changed();
}

bool SheetOpPanel::pick(const PickTarget& t) {
    if (const auto s = paramSurfaceOf(t.name); s && t.kind == PickTarget::Kind::Plane) {
        setSurface(*s);
        return true;
    }
    if (t.kind != PickTarget::Kind::Face) return false;
    toggleFace(t.name);
    return true;
}

FeaturePanel::PickOutcome SheetOpPanel::pickTree(const TreePick& p) {
    if (p.target || p.feature.empty()) return PickOutcome::NotTaken;
    const auto f = model_.doc()->active().find(p.feature);
    if (!f || f->type() != doc::FeatureType::ParamSurface) return PickOutcome::NotTaken;
    setSurface(p.feature);
    return PickOutcome::Taken;
}

std::vector<PickTarget> SheetOpPanel::selectedTargets() const {
    std::vector<PickTarget> out;
    if (surface_) out.push_back({PickTarget::Kind::Plane, {}, paramSurfacePickName(*surface_)});
    for (const auto& f : faces_) out.push_back({PickTarget::Kind::Face, {}, f});
    return out;
}

void SheetOpPanel::updateLabels() {
    std::vector<SelectionItem> items;
    if (surface_) {
        const auto f = model_.doc()->active().find(*surface_);
        items.push_back({QString::fromStdString(f ? f->name() : *surface_), {{PickTarget::Kind::Plane, {}, paramSurfacePickName(*surface_)}}, {}});
    }
    for (const auto& f : faces_) items.push_back({topoCaption(model_.session(), f, false, selectionState()), {{PickTarget::Kind::Face, {}, f}}, {}});
    sheetField_->setSelection(std::move(items));
    if (thickness_) showExprState(thickness_, expr::LENGTH);
}

Json SheetOpPanel::definition() const {
    Json def = {{"type", mode_ == Mode::Thicken ? "thicken" : "surfaceTrim"}};
    if (surface_) def["surface"] = *surface_;
    else def["faces"] = faces_;
    if (mode_ == Mode::Thicken) {
        def["thickness"] = thickness_->expression();
        def["side"] = side_->current().toStdString();
        def["operation"] = operation();
    } else {
        def["keep"] = keep_->current().toStdString();
    }
    return def;
}

}
