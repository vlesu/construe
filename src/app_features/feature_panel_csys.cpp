// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_panel.h"

#include "app_features/widgets.h"
#include "app_features/panel_model.h"
#include "app_widgets/messages.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <QCheckBox>
#include <QGridLayout>
#include <QLabel>

namespace construe::app {

namespace {

const char* const VALUE_KEYS[6] = {"dx", "dy", "dz", "rx", "ry", "rz"};
const char* const VALUE_LABELS[6] = {"ui.csys.dx", "ui.csys.dy", "ui.csys.dz", "ui.csys.rx", "ui.csys.ry", "ui.csys.rz"};

}

CsysPanel::CsysPanel(PanelModel& model, QWidget* parent) : FeaturePanel(model, txt("ui.csys.title"), parent, Profiles::Hidden) {
    setObjectName("csysPanel");
    mode_ = new QComboBox;
    mode_->setObjectName("csysMode");
    mode_->addItem(txt("ui.csys.byOffset"), QString("offset"));
    mode_->addItem(txt("ui.csys.byReferences"), QString("refs"));
    form_->addRow(txt("ui.common.type"), mode_);
    base_ = addSelectionField("csysBase", txt("ui.csys.base"), txt("ui.csys.selectBase"), [this](int) { basePick_.reset(); });
    origin_ = addSelectionField("csysOrigin", txt("ui.csys.originField"), txt("ui.csys.selectOrigin"), [this](int) { originPick_.reset(); });
    x_ = addSelectionField("csysX", txt("ui.csys.xField"), txt("ui.csys.selectX"), [this](int) { xPick_.reset(); });
    y_ = addSelectionField("csysY", txt("ui.csys.yField"), txt("ui.csys.selectY"), [this](int) { yPick_.reset(); });
    for (auto [f, k] : {std::pair{base_, "base"}, std::pair{origin_, "origin"}, std::pair{x_, "x"}, std::pair{y_, "y"}}) bindParam(f->widget(), {k});
    origin_->setRequired(true);
    x_->setRequired(true);
    y_->setRequired(true);
    refFields_.add(origin_);
    refFields_.add(x_);
    refFields_.add(y_);
    reverseX_ = new QCheckBox(txt("ui.csys.reverseX"));
    reverseX_->setObjectName("csysReverseX");
    reverseY_ = new QCheckBox(txt("ui.csys.reverseY"));
    reverseY_->setObjectName("csysReverseY");
    form_->addRow(QString(), reverseX_);
    form_->addRow(QString(), reverseY_);
    for (int i = 0; i < 6; ++i) {
        ExprField* f = newDimensionField(VALUE_KEYS[i], i < 3 ? expr::LENGTH : expr::ANGLE);
        f->widget()->setObjectName(QString("csys_") + VALUE_KEYS[i]);
        form_->addRow(txt(VALUE_LABELS[i]), dimRow(f->widget()));
        values_.push_back(f);
        valueRows_.push_back(form_->labelForField(dimRow(f->widget())));
        connect(f->widget(), &QLineEdit::textEdited, this, &CsysPanel::changed);
    }
    connect(mode_, &QComboBox::currentIndexChanged, this, [this] { applyMode(); });
    connect(reverseX_, &QCheckBox::toggled, this, &CsysPanel::changed);
    connect(reverseY_, &QCheckBox::toggled, this, &CsysPanel::changed);
    addSectionOf("csysTurn", "ui.panelSection.turn", {values_[3]->widget(), values_[4]->widget(), values_[5]->widget()});
    addSectionOf("csysAxes", "ui.panelSection.axesDirection", {reverseX_, reverseY_});
}

std::string CsysPanel::mode() const { return mode_->currentData().toString().toStdString(); }

void CsysPanel::setMode(const std::string& m) {
    mode_->setCurrentIndex(std::max(0, mode_->findData(QString::fromStdString(m))));
    applyMode();
}

void CsysPanel::applyMode() {
    const bool offset = mode() == "offset";
    base_->setFieldVisible(offset);
    origin_->setFieldVisible(!offset);
    x_->setFieldVisible(!offset);
    y_->setFieldVisible(!offset);
    reverseX_->setVisible(!offset);
    reverseY_->setVisible(!offset);
    for (size_t i = 0; i < values_.size(); ++i) {
        dimRow(values_[i])->setVisible(offset);
        if (valueRows_[i]) valueRows_[i]->setVisible(offset);
    }
    if (!offset) refFields_.setActive(!originPick_ ? origin_ : !xPick_ ? x_ : y_);
    changed();
}

void CsysPanel::startNew(const std::optional<std::string>&) {
    loadTolerances(Json::object());
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    basePick_.reset(), originPick_.reset(), xPick_.reset(), yPick_.reset();
    reverseX_->setChecked(false);
    reverseY_->setChecked(false);
    for (auto* f : values_) f->widget()->setText("0");
    const QSignalBlocker b(mode_);
    mode_->setCurrentIndex(0);
    applyMode();
}

void CsysPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::Csys || !f->refGeom()) return;
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    banner_->hide();
    const Json& def = f->refGeom()->def();
    basePick_.reset(), originPick_.reset(), xPick_.reset(), yPick_.reset();
    auto pickOf = [](const Json& r, PickTarget::Kind fallback) -> Pick {
        if (const auto cs = csysPickName(r))
            if (auto t = pickTargetOf(*cs)) return {r, *t};
        if (r.contains("edge")) return {r, {PickTarget::Kind::Edge, {}, r["edge"]}};
        if (r.contains("vertex")) return {r, {PickTarget::Kind::Vertex, {}, r["vertex"]}};
        if (r.contains("face")) return {r, {PickTarget::Kind::Face, {}, r["face"]}};
        if (r.contains("datum")) {
            const std::string dt = r["datum"];
            if (dt == "origin") return {r, {PickTarget::Kind::Origin, {}, "origin"}};
            return {r, {dt.rfind("axis:", 0) == 0 ? PickTarget::Kind::Axis : PickTarget::Kind::Plane, {}, dt}};
        }
        return {r, {fallback, {}, r.value("feature", std::string())}};
    };
    if (def.contains("base")) basePick_ = pickOf(def["base"], PickTarget::Kind::Origin);
    if (def.contains("origin")) originPick_ = pickOf(def["origin"], PickTarget::Kind::Origin);
    if (def.contains("x")) xPick_ = pickOf(def["x"], PickTarget::Kind::Axis);
    if (def.contains("y")) yPick_ = pickOf(def["y"], PickTarget::Kind::Axis);
    if (def.contains("xy")) yPick_ = pickOf(def["xy"], PickTarget::Kind::Plane);
    reverseX_->setChecked(def.value("reverseX", false));
    reverseY_->setChecked(def.value("reverseY", false));
    for (int i = 0; i < 6; ++i) {
        const std::string t = def.contains(VALUE_KEYS[i]) && def[VALUE_KEYS[i]].is_string() ? def[VALUE_KEYS[i]].get<std::string>() : "0";
        values_[size_t(i)]->widget()->setText(displayExpr(t, i < 3 ? d->lengthUnit() : d->angleUnit()));
    }
    const QSignalBlocker b(mode_);
    mode_->setCurrentIndex(std::max(0, mode_->findData(QString::fromStdString(def.value("mode", std::string("offset"))))));
    applyMode();
}

FeaturePanel::PickOutcome CsysPanel::pickTree(const TreePick& p) {
    if (p.target) return pick(*p.target) ? PickOutcome::Taken : PickOutcome::Refused;
    const auto d = model_.doc();
    if (const auto f = d->active().find(p.feature); f && f->type() == doc::FeatureType::Csys)
        return pick({PickTarget::Kind::Origin, {}, csysPartName(p.feature, {})}) ? PickOutcome::Taken : PickOutcome::Refused;
    return PickOutcome::Refused;
}

bool CsysPanel::pick(const PickTarget& t) {
    if (mode() == "offset") {
        if (const auto c = csysPartOf(t.name)) {
            if (editing_ && c->csys == *editing_) return false;
            basePick_ = Pick{{{"csys", c->csys}}, {PickTarget::Kind::Origin, {}, csysPartName(c->csys, {})}};
        } else if (t.kind == PickTarget::Kind::Origin) {
            basePick_.reset();
        } else {
            return false;
        }
        changed();
        return true;
    }
    using K = PickTarget::Kind;
    const bool point = t.kind == K::Origin || t.kind == K::Vertex;
    const bool line = t.kind == K::Axis || t.kind == K::Edge;
    const bool plane = t.kind == K::Plane || t.kind == K::Face;
    auto lineJson = [&]() { return t.kind == K::Edge ? Json{{"edge", t.name}} : lineRefOf(t.name); };
    auto put = [&](SelectionFieldWidget* f) {
        if (f == origin_ && point) originPick_ = Pick{pointRefOf(t), t};
        else if (f == x_ && line) xPick_ = Pick{lineJson(), t};
        else if (f == y_ && line) yPick_ = Pick{lineJson(), t};
        else if (f == y_ && plane) yPick_ = Pick{t.kind == K::Face ? Json{{"face", t.name}} : planeRefOf(t.name), t};
        else return false;
        return true;
    };
    bool done = put(refFields_.active());
    if (!done)
        for (auto* f : {origin_, x_, y_})
            if ((f == origin_ ? !originPick_ : f == x_ ? !xPick_ : !yPick_) && put(f)) {
                done = true;
                break;
            }
    if (!done) return false;
    refFields_.setActive(!originPick_ ? origin_ : !xPick_ ? x_ : !yPick_ ? y_ : refFields_.active());
    changed();
    return true;
}

QString CsysPanel::needed() const {
    if (mode() == "offset") return txt("ui.csys.needBase");
    if (!originPick_) return txt("ui.csys.needOrigin");
    if (!xPick_) return txt("ui.csys.needX");
    return txt("ui.csys.needY");
}

std::vector<PickTarget> CsysPanel::selectedTargets() const {
    std::vector<PickTarget> out;
    if (mode() == "offset") {
        if (basePick_) out.push_back(basePick_->target);
    } else {
        for (const auto* p : {&originPick_, &xPick_, &yPick_})
            if (*p) out.push_back((*p)->target);
    }
    return out;
}

bool CsysPanel::canAccept() const { return mode() == "offset" || (originPick_ && xPick_ && yPick_); }

void CsysPanel::updateLabels() {
    auto items = [&](const std::optional<Pick>& p) {
        std::vector<SelectionItem> out;
        if (!p) return out;
        const PickTarget& t = p->target;
        const QString label = t.kind == PickTarget::Kind::Edge     ? topoCaption(model_.session(), t.name, true, selectionState())
                              : t.kind == PickTarget::Kind::Face   ? topoCaption(model_.session(), t.name, false, selectionState())
                              : t.kind == PickTarget::Kind::Vertex ? QString(txt("ui.feature.vertex"))
                                                                   : objectCaption(model_.session(), t.name, CaptionStyle::List, selectionState());
        out.push_back({label, {t}, {}});
        return out;
    };
    base_->setSelection(items(basePick_), basePick_ ? QString() : txt("ui.csys.partOrigin"));
    origin_->setSelection(items(originPick_));
    x_->setSelection(items(xPick_));
    y_->setSelection(items(yPick_));
    if (mode() == "offset")
        for (size_t i = 0; i < values_.size(); ++i) showExprState(values_[i], i < 3 ? expr::LENGTH : expr::ANGLE);
}

Json CsysPanel::definition() const {
    Json def = {{"type", "csys"}, {"mode", mode()}};
    if (mode() == "offset") {
        if (basePick_) def["base"] = basePick_->json;
        for (size_t i = 0; i < values_.size(); ++i) def[VALUE_KEYS[i]] = values_[i]->expression();
        return def;
    }
    def["origin"] = originPick_ ? originPick_->json : Json(nullptr);
    def["x"] = xPick_ ? xPick_->json : Json(nullptr);
    const bool plane = yPick_ && (yPick_->target.kind == PickTarget::Kind::Plane || yPick_->target.kind == PickTarget::Kind::Face);
    def[plane ? "xy" : "y"] = yPick_ ? yPick_->json : Json(nullptr);
    if (reverseX_->isChecked()) def["reverseX"] = true;
    if (reverseY_->isChecked()) def["reverseY"] = true;
    return def;
}

}
