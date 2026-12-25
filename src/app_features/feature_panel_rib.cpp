// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_panel.h"
#include "app_widgets/choice_box.h"
#include "app_widgets/flip_button.h"

#include "app_features/panel_model.h"
#include "app_widgets/messages.h"
#include "api_variables/variables.h"
#include "api/core.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <QHBoxLayout>

namespace construe::app {

namespace {
constexpr double RIB_DEFAULT_THICKNESS = 2;
}

RibPanel::RibPanel(PanelModel& model, QWidget* parent) : FeaturePanel(model, txt("ui.common.rib"), parent) {
    setObjectName("ribPanel");
    auto* row = new QHBoxLayout;
    thickness_ = newDimensionField("thickness");
    thickness_->widget()->setObjectName("ribThickness");
    flip_ = new FlipButton("ribFlip", txt("ui.feature.ribFlip"));
    row->addWidget(dimRow(thickness_->widget()), 1);
    row->addWidget(flip_);
    form_->addRow(txt("ui.feature.thickness"), row);
    side_ = new ChoiceBox({{"symmetric", txt("ui.feature.ribSymmetric"), "ribSymmetric"},
                           {"first", txt("ui.feature.ribFirst"), "ribFirst"},
                           {"second", txt("ui.feature.ribSecond"), "ribSecond"}});
    side_->setObjectName("ribSide");
    form_->addRow(txt("ui.feature.ribSide"), side_);
    direction_ = new ChoiceBox({{"inPlane", txt("ui.feature.ribInPlane"), "ribInPlane", txt("ui.feature.ribInPlaneTip")},
                                {"normal", txt("ui.feature.ribNormal"), "ribNormal", txt("ui.feature.ribNormalTip")}});
    direction_->setObjectName("ribDirection");
    form_->addRow(txt("ui.feature.ribDirection"), direction_);
    draft_ = newDimensionField("draft");
    draft_->widget()->setObjectName("ribDraft");
    draft_->widget()->setPlaceholderText("0");
    draft_->setAllowEmpty(true);
    form_->addRow(txt("ui.feature.ribDraft"), dimRow(draft_->widget()));
    bindParam(side_, {"side"});
    bindParam(direction_, {"direction"});
    bindParam(flip_, {"flip"});
    connect(draft_->widget(), &QLineEdit::textEdited, this, &RibPanel::changed);
    connect(thickness_->widget(), &QLineEdit::textEdited, this, &RibPanel::changed);
    connect(flip_, &QToolButton::toggled, this, &RibPanel::changed);
    connect(side_, &ChoiceBox::chosen, this, [this] { changed(); });
    connect(direction_, &ChoiceBox::chosen, this, [this] { changed(); });
}

void RibPanel::startNew(const std::optional<std::string>& sketch) {
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    sketch_.clear();
    regions_.reset();
    thickness_->widget()->setText(plainNumber(RIB_DEFAULT_THICKNESS / expr::lengthFactor(api_variables::of(model_.session()).units().length)));
    side_->setCurrent("symmetric");
    direction_->setCurrent("inPlane");
    flip_->setChecked(false);
    draft_->widget()->clear();
    if (sketch) sketch_ = *sketch;
    changed();
}

void RibPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::Rib) return;
    startNew(std::nullopt);
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    const Json& def = f->pattern()->def();
    sketch_ = def.value("sketch", std::string());
    thickness_->widget()->setText(displayExpr(def.value("thickness", std::string()), d->lengthUnit()));
    side_->setCurrent(QString::fromStdString(def.value("side", std::string("symmetric"))));
    direction_->setCurrent(QString::fromStdString(def.value("direction", std::string("inPlane"))));
    flip_->setChecked(def.value("flip", false));
    if (const std::string dr = def.value("draft", std::string()); !dr.empty()) draft_->widget()->setText(displayExpr(dr, d->angleUnit()));
    changed();
}

void RibPanel::updateLabels() {
    FeaturePanel::updateLabels();
    showExprState(thickness_, expr::LENGTH);
    showExprState(draft_, expr::ANGLE);
}

Json RibPanel::definition() const {
    Json def = {{"type", "rib"}, {"sketch", sketch_}, {"thickness", thickness_->expression()}};
    if (side_->current() != "symmetric") def["side"] = side_->current().toStdString();
    if (direction_->current() != "inPlane") def["direction"] = direction_->current().toStdString();
    if (flip_->isChecked()) def["flip"] = true;
    if (const std::string dr = draft_->expression(); !dr.empty() && dr != "0") def["draft"] = dr;
    return def;
}

}
