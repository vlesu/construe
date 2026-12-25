// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_panel.h"

#include <QStandardItemModel>

#include "app_features/widgets.h"
#include "app_features/panel_model.h"
#include "app_widgets/choice_box.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"
#include "sketch/data.h"

#include <QHBoxLayout>

#include <algorithm>
#include <numbers>
#include <QRegularExpression>
#include <QVBoxLayout>

namespace construe::app {

SweepPanel::SweepPanel(PanelModel& model, QWidget* parent) : FeaturePanel(model, txt("ui.common.sweep"), parent, Profiles::Hidden) {
    setObjectName("sweepPanel");
    profileField_ = addSelectionField("sweepProfile", txt("ui.common.profile"), txt("ui.feature.selectASketch"), [this](int i) { removeProfileItem(i); });
    pathKind_ = new ChoiceBox({{"curve", txt("ui.feature.pathCurve"), "sweepPathKind_curve"}, {"helix", txt("ui.feature.pathHelix"), "sweepPathKind_helix"}});
    pathKind_->setObjectName("sweepPathKind");
    form_->addRow(txt("ui.feature.pathType"), pathKind_);
    connect(pathKind_, &ChoiceBox::chosen, this, [this](const QString& id) {
        if (id != "helix") return;
        pathKind_->setCurrent("curve");
        emit pathKindChosen(true);
    });
    pathField_ = addSelectionField("sweepPath", txt("ui.feature.path"), txt("ui.feature.selectASketchOrEdges"), [this](int i) {
        if (!pathSketch_.empty()) pathSketch_.clear();
        else if (!pathCurve_.empty()) pathCurve_.clear();
        else if (i < int(pathEdges_.size())) pathEdges_.erase(pathEdges_.begin() + i);
    });
    bindParam(pathField_->widget(), {"path"});
    profileField_->setManyFormat(txt("ui.feature.profilesN"));
    pathField_->setManyFormat(txt("ui.common.edgesN"));
    for (auto* f : {profileField_, pathField_}) f->setRequired(true), fields_.add(f);
    sweepProfileItems_ = profileField_->items();
    pathItems_ = pathField_->items();
    twistKind_ = new ChoiceBox({{"none", txt("ui.feature.twistNone"), "sweepTwistKind_none"},
                                {"angle", txt("ui.common.angle"), "sweepTwistKind_angle"},
                                {"turns", txt("ui.feature.twistTurns"), "sweepTwistKind_turns"}});
    twistKind_->setObjectName("sweepTwistKind");
    form_->addRow(txt("ui.feature.twist"), twistKind_);
    twistRow_ = new QWidget;
    auto* tr = new QHBoxLayout(twistRow_);
    tr->setContentsMargins(0, 0, 0, 0);
    twist_ = newDimensionField("twist.angle");
    twist_->widget()->setObjectName("sweepTwist");
    tr->addWidget(dimRow(twist_->widget()), 1);
    form_->addRow(QString(), twistRow_);
    connect(twist_->widget(), &QLineEdit::textEdited, this, &SweepPanel::changed);
    connect(twistKind_, &ChoiceBox::chosen, this, [this] {
        applyTwist();
        changed();
    });
    orientation_ = new ChoiceBox({{"path", txt("ui.feature.orientationPath"), "sweepOrientation_path"},
                                  {"fixed", txt("ui.feature.orientationFixed"), "sweepOrientation_fixed"}});
    orientation_->setObjectName("sweepOrientation");
    form_->addRow(txt("ui.feature.orientation"), orientation_);
    connect(orientation_, &ChoiceBox::chosen, this, [this] { changed(); });
    guideField_ = addSelectionField("sweepGuide", txt("ui.feature.guide"), txt("ui.feature.selectASketch"), [this](int i) {
        if (i < int(guideSketches_.size())) guideSketches_.erase(guideSketches_.begin() + i);
    });
    bindParam(guideField_->widget(), {"guides"});
    guideField_->setManyFormat(txt("ui.feature.guidesN"));
    fields_.add(guideField_);
    form_->addRow(txt("ui.feature.operation"), buildOperationRow());
    addSectionOf("sweepOrientation", "ui.panelSection.profileOrientation",
                 {twistKind_, twistRow_, orientation_, guideField_->widget(), guideField_->items()->widget()});
    applyTwist();
}

void SweepPanel::applyTwist() {
    const QString k = twistKind_->current();
    form_->setRowVisible(twistRow_, k != "none");
    DimensionField::of(twist_->widget())->setParam(k == "turns" ? "twist.turns" : "twist.angle");
}

void SweepPanel::startNew(const std::optional<std::string>& sketch) {
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    sketch_.clear();
    regions_.reset();
    pathSketch_.clear();
    pathEdges_.clear();
    pathCurve_.clear();
    pathKind_->setCurrent("curve");
    guideSketches_.clear();
    twistKind_->setCurrent("none");
    twist_->widget()->setText("360");
    orientation_->setCurrent("path");
    applyTwist();
    setOperation("add");
    fields_.setActive(profileField_);
    if (sketch) setSketch(*sketch);
    changed();
}

void SweepPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::Sweep) return;
    startNew(std::nullopt);
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    const Json& def = f->pattern()->def();
    sketch_ = def["sketch"];
    if (def["profiles"].is_array()) {
        regions_ = std::vector<std::string>{};
        for (const auto& r : def["profiles"]) regions_->push_back(r);
    }
    if (def["path"].contains("sketch")) pathSketch_ = def["path"]["sketch"];
    else if (def["path"].contains("feature")) pathCurve_ = def["path"]["feature"];
    else if (def["path"].contains("edges"))
        for (const auto& e : def["path"]["edges"]) pathEdges_.push_back(e);
    setOperation(def["operation"]);
    if (def.contains("twist") && def["twist"].is_object()) {
        const bool turns = def["twist"].contains("turns");
        twistKind_->setCurrent(turns ? "turns" : "angle");
        twist_->widget()->setText(displayExpr(def["twist"].value(turns ? "turns" : "angle", std::string()), turns ? std::string() : d->angleUnit()));
    }
    orientation_->setCurrent(def.value("orientation", std::string("path")) == "fixed" ? "fixed" : "path");
    if (def.contains("guides") && def["guides"].is_array())
        for (const auto& g : def["guides"]) guideSketches_.push_back(g.value("sketch", std::string()));
    applyTwist();
    fields_.setActive(pathField_);
    changed();
}

void SweepPanel::setSketch(const std::string& sketchId) {
    if (guideField_->isActive() && !sketch_.empty()) {
        if (auto it = std::find(guideSketches_.begin(), guideSketches_.end(), sketchId); it != guideSketches_.end()) guideSketches_.erase(it);
        else if (guideSketches_.size() < 2) guideSketches_.push_back(sketchId);
        else guideSketches_.back() = sketchId;
        changed();
        return;
    }
    if (pathField_->isActive() && !sketch_.empty()) {
        pathSketch_ = sketchId;
        pathEdges_.clear();
        pathCurve_.clear();
        changed();
        return;
    }
    FeaturePanel::setSketch(sketchId);
    fields_.setActive(pathField_);
}

void SweepPanel::toggleEdge(const std::string& name) {
    pathSketch_.clear();
    pathCurve_.clear();
    auto it = std::find(pathEdges_.begin(), pathEdges_.end(), name);
    if (it == pathEdges_.end()) pathEdges_.push_back(name);
    else pathEdges_.erase(it);
    fields_.setActive(pathField_);
    changed();
}

bool SweepPanel::pick(const PickTarget& t) {
    if (t.kind == PickTarget::Kind::Region) {
        toggleRegion(t.body, t.name);
        return true;
    }
    if (t.kind == PickTarget::Kind::SketchEntity) return profileField_->isActive() && pickProfileSketch(t);
    if (t.kind == PickTarget::Kind::Axis) {
        const auto id = paramCurveOf(t.name);
        if (!id || sketch_.empty()) return false;
        pathSketch_.clear();
        pathEdges_.clear();
        pathCurve_ = pathCurve_ == *id ? std::string() : *id;
        fields_.setActive(pathField_);
        changed();
        return true;
    }
    if (t.kind == PickTarget::Kind::SketchEntity && !sketch_.empty()) {
        const auto f = model_.doc()->active().find(t.body);
        if (!f || f->type() != doc::FeatureType::Sketch3d) return false;
        pathSketch_ = t.body;
        pathEdges_.clear();
        pathCurve_.clear();
        fields_.setActive(pathField_);
        changed();
        return true;
    }
    if (t.kind != PickTarget::Kind::Edge) return false;
    toggleEdge(t.name);
    return true;
}

FeaturePanel::PickOutcome SweepPanel::pickTree(const TreePick& p) {
    if (p.feature.empty() || sketch_.empty()) return PickOutcome::NotTaken;
    const auto f = model_.doc()->active().find(p.feature);
    if (!f || f->type() != doc::FeatureType::ParamCurve) return PickOutcome::NotTaken;
    pick({PickTarget::Kind::Axis, {}, paramCurvePickName(p.feature)});
    return PickOutcome::Taken;
}

std::vector<PickTarget> SweepPanel::selectedTargets() const {
    std::vector<PickTarget> out;
    for (const auto& e : pathEdges_) out.push_back({PickTarget::Kind::Edge, {}, e});
    if (!pathCurve_.empty()) out.push_back({PickTarget::Kind::Axis, {}, paramCurvePickName(pathCurve_)});
    return out;
}

bool SweepPanel::wantsBaseSketch() const {
    if (editing_) return false;
    if (pathField_->isActive() && !sketch_.empty()) return pathSketch_.empty() && pathEdges_.empty() && pathCurve_.empty();
    return sketch_.empty();
}

bool SweepPanel::canAccept() const {
    return FeaturePanel::canAccept() && (!pathSketch_.empty() || !pathEdges_.empty() || !pathCurve_.empty()) &&
           (twistKind_->current() == "none" || !twist_->widget()->text().trimmed().isEmpty());
}

void SweepPanel::updateLabels() {
    FeaturePanel::updateLabels();
    auto profile = profileLabels_;
    profileField_->setSelection(std::move(profile));
    std::vector<SelectionItem> path;
    if (!pathSketch_.empty()) path.push_back({objectCaption(model_.session(), pathSketch_, CaptionStyle::List, selectionState()), {}, pathSketch_});
    if (!pathCurve_.empty())
        path.push_back({objectCaption(model_.session(), pathCurve_, CaptionStyle::List, selectionState()), {{PickTarget::Kind::Axis, {}, paramCurvePickName(pathCurve_)}}, {}});
    for (const auto& e : pathEdges_) path.push_back({topoCaption(model_.session(), e, true, selectionState()), {{PickTarget::Kind::Edge, {}, e}}, {}});
    pathField_->setSelection(std::move(path));
    std::vector<SelectionItem> guide;
    for (const auto& g : guideSketches_) guide.push_back({objectCaption(model_.session(), g, CaptionStyle::List, selectionState()), {}, g});
    guideField_->setSelection(std::move(guide));
    if (twistKind_->current() != "none") showExprState(twist_, twistKind_->current() == "turns" ? expr::DIMLESS : expr::ANGLE);
}

Json SweepPanel::definition() const {
    Json path = !pathCurve_.empty()   ? Json{{"feature", pathCurve_}}
                     : pathSketch_.empty() ? Json{{"edges", pathEdges_}}
                                           : Json{{"sketch", pathSketch_}};
    Json def{{"type", "sweep"}, {"sketch", sketch_}, {"profiles", profilesJson()}, {"path", path}, {"operation", operation()}};
    if (twistKind_->current() != "none") def["twist"] = {{twistKind_->current() == "turns" ? "turns" : "angle", twist_->expression()}};
    if (orientation_->current() == "fixed") def["orientation"] = "fixed";
    if (!guideSketches_.empty()) {
        def["guides"] = Json::array();
        for (const auto& g : guideSketches_) def["guides"].push_back({{"sketch", g}});
    }
    return def;
}

LoftPanel::LoftPanel(PanelModel& model, QWidget* parent) : FeaturePanel(model, txt("ui.common.loft"), parent, Profiles::Hidden) {
    setObjectName("loftPanel");
    sectionsLabel_ = addSelectionField("loftSections", txt("ui.feature.sections"), txt("ui.feature.selectSketchesInTheTree"), [this](int i) {
        if (i < int(sections_.size())) sections_.erase(sections_.begin() + i);
    });
    bindParam(sectionsLabel_->widget(), {"sections"});
    sectionsLabel_->setManyFormat(txt("ui.feature.sectionsN"));
    sectionsLabel_->setRequired(true);
    sectionItems_ = sectionsLabel_->items();
    startsLabel_ = addSelectionField("loftStarts", txt("ui.feature.startPoints"), txt("ui.feature.clickSectionPoints"), [this](int i) {
        int k = 0;
        for (auto& sec : sections_)
            if (!sec.start.empty() && k++ == i) sec.start.clear();
    });
    centerlineField_ = addSelectionField("loftCenterline", txt("ui.feature.centerline"), txt("ui.feature.selectASketch"), [this](int) { centerline_.clear(); });
    bindParam(centerlineField_->widget(), {"centerline"});
    guideField_ = addSelectionField("loftGuide", txt("ui.feature.guide"), txt("ui.feature.selectASketch"), [this](int i) {
        if (i < int(guides_.size())) guides_.erase(guides_.begin() + i);
    });
    bindParam(guideField_->widget(), {"guides"});
    guideField_->setManyFormat(txt("ui.feature.guidesN"));
    for (auto* f : {sectionsLabel_, centerlineField_, guideField_}) fields_.add(f);
    form_->addRow(txt("ui.feature.operation"), buildOperationRow());
    addSectionOf("loftAxisGuide", "ui.panelSection.centerlineGuide",
                 {centerlineField_->widget(), centerlineField_->items()->widget(), guideField_->widget(), guideField_->items()->widget()});
    startsSection_ = addSectionOf("loftStarts", "ui.panelSection.startPoints", {startsLabel_->widget(), startsLabel_->items()->widget()});
    startsSection_->setAvailable(false);
}

void LoftPanel::startNew(const std::optional<std::string>&) {
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    sections_.clear();
    centerline_.clear(), guides_.clear();
    fields_.setActive(sectionsLabel_);
    setOperation("add");
    changed();
}

void LoftPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::Loft) return;
    startNew(std::nullopt);
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    const Json& def = f->pattern()->def();
    for (const auto& s : def["sections"]) sections_.push_back({s["sketch"], s.value("region", std::string()), s.value("start", std::string())});
    if (def.contains("centerline") && def["centerline"].is_object()) centerline_ = def["centerline"].value("sketch", std::string());
    if (def.contains("guides") && def["guides"].is_array())
        for (const auto& g : def["guides"]) guides_.push_back(g.value("sketch", std::string()));
    setOperation(def["operation"]);
    changed();
}

void LoftPanel::setSketch(const std::string& sketchId) {
    if (fields_.active() == centerlineField_) {
        centerline_ = centerline_ == sketchId ? std::string() : sketchId;
        changed();
        return;
    }
    if (fields_.active() == guideField_) {
        if (auto it = std::find(guides_.begin(), guides_.end(), sketchId); it != guides_.end()) guides_.erase(it);
        else guides_.push_back(sketchId);
        changed();
        return;
    }
    auto it = std::find_if(sections_.begin(), sections_.end(), [&](const Section& s) { return s.sketch == sketchId; });
    if (it != sections_.end()) sections_.erase(it);
    else sections_.push_back({sketchId, {}});
    changed();
}

bool LoftPanel::pick(const PickTarget& t) {
    if (t.kind == PickTarget::Kind::SketchEntity) return setStart(t.body, t.name);
    if (t.kind != PickTarget::Kind::Region) return false;
    setRegion(t.body, t.name);
    return true;
}

void LoftPanel::setRegion(const std::string& sketchId, const std::string& regionId) {
    auto it = std::find_if(sections_.begin(), sections_.end(), [&](const Section& s) { return s.sketch == sketchId; });
    if (it == sections_.end()) sections_.push_back({sketchId, regionId});
    else it->region = regionId;
    changed();
}

bool LoftPanel::setStart(const std::string& sketchId, const std::string& pointId) {
    auto it = std::find_if(sections_.begin(), sections_.end(), [&](const Section& s) { return s.sketch == sketchId; });
    if (it == sections_.end()) return false;
    const auto d = model_.doc();
    const auto f = d->active().find(sketchId);
    const auto* e = f && f->sketchData() ? f->sketchData()->findEntity(pointId) : nullptr;
    if (!e || e->type != sketch::EntityType::Point) return false;
    it->start = it->start == pointId ? std::string() : pointId;
    changed();
    return true;
}

void LoftPanel::updateLabels() {
    const auto d = model_.doc();
    std::vector<SelectionItem> items;
    for (const auto& s : sections_) {
        const auto f = d->active().find(s.sketch);
        const QString name = QString::fromStdString(f ? f->name() : s.sketch) + (s.region.empty() ? QString() : QString(txt("ui.feature.region")));
        if (s.region.empty()) items.push_back({name, {}, s.sketch});
        else items.push_back({name, {{PickTarget::Kind::Region, s.sketch, s.region}}, {}});
    }
    sectionsLabel_->setSelection(std::move(items));
    if (startsSection_) startsSection_->setAvailable(!sections_.empty());
    std::vector<SelectionItem> starts;
    for (const auto& s : sections_)
        if (!s.start.empty()) {
            const auto f = d->active().find(s.sketch);
            starts.push_back({QString::fromStdString((f ? f->name() : s.sketch) + ": " + s.start), {{PickTarget::Kind::SketchEntity, s.sketch, s.start}}, {}});
        }
    startsLabel_->setSelection(std::move(starts));
    std::vector<SelectionItem> one;
    if (!centerline_.empty()) one.push_back({objectCaption(model_.session(), centerline_, CaptionStyle::List, selectionState()), {}, centerline_});
    centerlineField_->setSelection(std::move(one));
    std::vector<SelectionItem> gs;
    for (const auto& g : guides_) gs.push_back({objectCaption(model_.session(), g, CaptionStyle::List, selectionState()), {}, g});
    guideField_->setSelection(std::move(gs));
}

Json LoftPanel::definition() const {
    Json secs = Json::array();
    for (const auto& s : sections_) {
        Json j = {{"sketch", s.sketch}};
        if (!s.region.empty()) j["region"] = s.region;
        if (!s.start.empty()) j["start"] = s.start;
        secs.push_back(j);
    }
    Json def{{"type", "loft"}, {"sections", secs}, {"operation", operation()}};
    if (!centerline_.empty()) def["centerline"] = {{"sketch", centerline_}};
    if (!guides_.empty()) {
        def["guides"] = Json::array();
        for (const auto& g : guides_) def["guides"].push_back({{"sketch", g}});
    }
    return def;
}

}
