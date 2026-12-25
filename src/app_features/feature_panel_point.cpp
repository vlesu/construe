// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_panel.h"

#include "app_features/panel_model.h"
#include "app_widgets/captions.h"
#include "app_widgets/messages.h"
#include "app_widgets/selection_field_api.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <QCheckBox>
#include <QLabel>

namespace construe::app {

namespace {

struct ModeDef {
    const char* mode;
    const char* label;
};
const ModeDef POINT_MODES[] = {{"ref", "ui.point.atPoint"},          {"center", "ui.point.center"},   {"onCurve", "ui.point.onCurve"},
                               {"intersection", "ui.point.intersection"}, {"project", "ui.point.project"}, {"coords", "ui.point.coords"}};
const char* const SLOT_NAMES[] = {"pointTarget", "pointOf", "pointCurve", "pointLine", "pointPlane", "pointFace", "pointBase"};
const char* const SLOT_LABELS[] = {"ui.point.point", "ui.point.of", "ui.point.curve", "ui.point.line", "ui.point.plane", "ui.point.face", "ui.point.base"};
const char* const SLOT_PROMPTS[] = {"ui.point.selectPoint", "ui.point.selectOf", "ui.point.selectCurve", "ui.point.selectLine",
                                    "ui.point.selectPlane", "ui.point.selectFace", "ui.point.selectBase"};
const char* const SLOT_KEYS[] = {"point", "of", "curve", "line", "plane", "face", "base"};
const char* const XYZ[3] = {"x", "y", "z"};

}

PointPanel::PointPanel(PanelModel& model, QWidget* parent) : FeaturePanel(model, txt("ui.point.title"), parent, Profiles::Hidden) {
    setObjectName("pointPanel");
    mode_ = new QComboBox;
    mode_->setObjectName("pointMode");
    for (const auto& m : POINT_MODES) mode_->addItem(txt(m.label), QString(m.mode));
    form_->addRow(txt("ui.common.type"), mode_);
    for (int i = 0; i < SLOT_COUNT; ++i) {
        fields_[i] = addSelectionField(SLOT_NAMES[i], txt(SLOT_LABELS[i]), txt(SLOT_PROMPTS[i]), [this, i](int) {
            picks_[i].reset();
            changed();
        });
        if (i != BaseSlot) {
            fields_[i]->setRequired(true);
            group_.add(fields_[i]);
        }
    }
    at_ = newNumberField(expr::DIMLESS);
    at_->widget()->setObjectName("point_at");
    distance_ = newDimensionField("distance", expr::LENGTH);
    distance_->widget()->setObjectName("point_distance");
    byDistance_ = new QCheckBox(txt("ui.point.byDistance"));
    byDistance_->setObjectName("pointByDistance");
    reverse_ = new QCheckBox(txt("ui.point.fromEnd"));
    reverse_->setObjectName("pointReverse");
    form_->addRow(txt("ui.point.at"), at_->widget());
    rows_.push_back(at_->widget());
    form_->addRow(QString(), byDistance_);
    form_->addRow(txt("ui.point.distance"), dimRow(distance_->widget()));
    rows_.push_back(dimRow(distance_->widget()));
    form_->addRow(QString(), reverse_);
    for (int i = 0; i < 3; ++i) {
        xyz_[i] = newDimensionField(XYZ[i], expr::LENGTH);
        xyz_[i]->widget()->setObjectName(QString("point_") + XYZ[i]);
        form_->addRow(QString::fromLatin1(XYZ[i]).toUpper(), dimRow(xyz_[i]));
        rows_.push_back(dimRow(xyz_[i]));
        connect(xyz_[i]->widget(), &QLineEdit::textEdited, this, &PointPanel::changed);
    }
    bindParam(mode_, {"mode"});
    for (int i = 0; i < SLOT_COUNT; ++i) bindParam(fields_[i], {SLOT_KEYS[i]});
    bindParam(at_->widget(), {"at"});
    bindParam(reverse_, {"reverse"});
    connect(at_->widget(), &QLineEdit::textEdited, this, &PointPanel::changed);
    connect(distance_->widget(), &QLineEdit::textEdited, this, &PointPanel::changed);
    connect(byDistance_, &QCheckBox::toggled, this, [this] { applyMode(); });
    connect(reverse_, &QCheckBox::toggled, this, &PointPanel::changed);
    connect(mode_, &QComboBox::currentIndexChanged, this, [this] { applyMode(); });
}

std::string PointPanel::mode() const { return mode_->currentData().toString().toStdString(); }

void PointPanel::setMode(const std::string& m) {
    mode_->setCurrentIndex(std::max(0, mode_->findData(QString::fromStdString(m))));
    applyMode();
}

std::vector<int> PointPanel::slotsOf(const std::string& m) const {
    if (m == "center") return {OfSlot};
    if (m == "onCurve") return {CurveSlot};
    if (m == "intersection") return {LineSlot, PlaneSlot};
    if (m == "project") return {PointSlot, FaceSlot};
    if (m == "coords") return {BaseSlot};
    return {PointSlot};
}

void PointPanel::applyMode() {
    const std::string m = mode();
    const auto used = slotsOf(m);
    for (int i = 0; i < SLOT_COUNT; ++i) fields_[i]->setFieldVisible(std::find(used.begin(), used.end(), i) != used.end());
    const bool curve = m == "onCurve", coords = m == "coords";
    auto showRow = [&](QWidget* w, bool on) {
        w->setVisible(on);
        if (QWidget* l = form_->labelForField(w)) l->setVisible(on);
    };
    showRow(rows_[0], curve && !byDistance_->isChecked());
    showRow(rows_[1], curve && byDistance_->isChecked());
    byDistance_->setVisible(curve);
    reverse_->setVisible(curve);
    for (int i = 0; i < 3; ++i) showRow(rows_[size_t(2 + i)], coords);
    for (int s : used)
        if (s != BaseSlot && !picks_[s]) {
            group_.setActive(fields_[s]);
            break;
        }
    changed();
}

void PointPanel::startNew(const std::optional<std::string>&) {
    loadTolerances(Json::object());
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    for (auto& p : picks_) p.reset();
    at_->widget()->setText("0.5");
    distance_->widget()->setText("0");
    for (auto* f : xyz_) f->widget()->setText("0");
    const QSignalBlocker b1(byDistance_), b2(reverse_), b3(mode_);
    byDistance_->setChecked(false);
    reverse_->setChecked(false);
    mode_->setCurrentIndex(0);
    applyMode();
}

void PointPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::Point || !f->refGeom()) return;
    editing_ = featureId;
    loadTolerances(f->refGeom()->def());
    title_->setText(QString::fromStdString(f->name()));
    banner_->hide();
    const Json& def = f->refGeom()->def();
    for (auto& p : picks_) p.reset();
    auto targetOf = [](const Json& r, int slot) -> PickTarget {
        if (r.is_string()) return {slot == FaceSlot ? PickTarget::Kind::Face : PickTarget::Kind::Edge, {}, r.get<std::string>()};
        if (const auto cs = csysPickName(r))
            if (auto t = pickTargetOf(*cs)) return *t;
        if (r.contains("sketchCurve") && r["sketchCurve"].is_object())
            return {PickTarget::Kind::SketchEntity, r["sketchCurve"].value("sketch", std::string()), r["sketchCurve"].value("entity", std::string())};
        if (r.contains("face")) return {PickTarget::Kind::Face, {}, r["face"]};
        if (r.contains("edge")) return {PickTarget::Kind::Edge, {}, r["edge"]};
        if (r.contains("vertex")) return {PickTarget::Kind::Vertex, {}, r["vertex"]};
        if (r.contains("datum")) {
            const std::string dt = r["datum"];
            if (dt == "origin") return {PickTarget::Kind::Origin, {}, "origin"};
            return {dt.rfind("axis:", 0) == 0 ? PickTarget::Kind::Axis : PickTarget::Kind::Plane, {}, dt};
        }
        const std::string id = r.value("feature", std::string());
        if (slot == PointSlot) return {PickTarget::Kind::Origin, {}, refPointPickName(id)};
        if (slot == CurveSlot) return {PickTarget::Kind::Axis, {}, paramCurvePickName(id)};
        return {slot == LineSlot ? PickTarget::Kind::Axis : PickTarget::Kind::Plane, {}, id};
    };
    for (int i = 0; i < SLOT_COUNT; ++i)
        if (def.contains(SLOT_KEYS[i])) picks_[i] = Pick{def[SLOT_KEYS[i]], targetOf(def[SLOT_KEYS[i]], i)};
    auto text = [&](const char* k, const char* fallback) {
        return def.contains(k) && def[k].is_string() ? def[k].get<std::string>() : std::string(fallback);
    };
    at_->widget()->setText(QString::fromStdString(text("at", "0.5")));
    distance_->widget()->setText(displayExpr(text("distance", "0"), d->lengthUnit()));
    for (int i = 0; i < 3; ++i) xyz_[i]->widget()->setText(displayExpr(text(XYZ[i], "0"), d->lengthUnit()));
    const QSignalBlocker b1(byDistance_), b2(reverse_), b3(mode_);
    byDistance_->setChecked(def.contains("distance"));
    reverse_->setChecked(def.value("reverse", false));
    mode_->setCurrentIndex(std::max(0, mode_->findData(QString::fromStdString(def.value("mode", std::string("ref"))))));
    applyMode();
}

std::optional<Json> PointPanel::accepts(int slot, const PickTarget& t) const {
    using K = PickTarget::Kind;
    switch (slot) {
        case PointSlot:
            if (t.kind == K::Vertex || t.kind == K::Origin) {
                if (const auto p = refPointOf(t.name); p && editing_ && *p == *editing_) return std::nullopt;
                return pointRefOf(t);
            }
            return std::nullopt;
        case OfSlot:
            if (t.kind == K::Edge) return Json{{"edge", t.name}};
            if (t.kind == K::Face) return Json{{"face", t.name}};
            if (t.kind == K::SketchEntity) return Json{{"sketchCurve", {{"sketch", t.body}, {"entity", t.name}}}};
            return std::nullopt;
        case CurveSlot:
            if (t.kind == K::Edge) return Json{{"edge", t.name}};
            if (t.kind == K::SketchEntity) return Json{{"sketchCurve", {{"sketch", t.body}, {"entity", t.name}}}};
            if (const auto pc = t.kind == K::Axis ? paramCurveOf(t.name) : std::nullopt) return Json{{"feature", *pc}};
            return std::nullopt;
        case LineSlot:
            if (t.kind == K::Edge) return Json{{"edge", t.name}};
            if (t.kind == K::Axis && !paramCurveOf(t.name)) return lineRefOf(t.name);
            return std::nullopt;
        case PlaneSlot:
            if (t.kind == K::Face) return Json{{"face", t.name}};
            if (t.kind == K::Plane) return planeRefOf(t.name);
            return std::nullopt;
        case FaceSlot:
            if (t.kind == K::Face) return Json(t.name);
            return std::nullopt;
        default:
            if (const auto c = csysPartOf(t.name)) return Json{{"csys", c->csys}};
            return std::nullopt;
    }
}

FeaturePanel::PickOutcome PointPanel::pickTree(const TreePick& p) {
    if (p.target) return pick(*p.target) ? PickOutcome::Taken : PickOutcome::Refused;
    const auto d = model_.doc();
    const auto f = d->active().find(p.feature);
    if (!f) return PickOutcome::Refused;
    if (f->type() == doc::FeatureType::Point) return pick({PickTarget::Kind::Origin, {}, refPointPickName(p.feature)}) ? PickOutcome::Taken : PickOutcome::Refused;
    if (f->type() == doc::FeatureType::Csys) return pick({PickTarget::Kind::Origin, {}, csysPartName(p.feature, {})}) ? PickOutcome::Taken : PickOutcome::Refused;
    if (f->type() == doc::FeatureType::Plane) return pick({PickTarget::Kind::Plane, {}, p.feature}) ? PickOutcome::Taken : PickOutcome::Refused;
    if (f->type() == doc::FeatureType::Axis) return pick({PickTarget::Kind::Axis, {}, p.feature}) ? PickOutcome::Taken : PickOutcome::Refused;
    return PickOutcome::Refused;
}

bool PointPanel::pick(const PickTarget& t) {
    const auto used = slotsOf(mode());
    if (mode() == "coords") {
        if (t.kind == PickTarget::Kind::Origin && t.name == "origin") {
            picks_[BaseSlot].reset();
        } else if (auto j = accepts(BaseSlot, t)) {
            picks_[BaseSlot] = Pick{*j, {PickTarget::Kind::Origin, {}, csysPartName((*j)["csys"], {})}};
        } else {
            return false;
        }
        changed();
        return true;
    }
    auto put = [&](int s) {
        if (std::find(used.begin(), used.end(), s) == used.end()) return false;
        auto j = accepts(s, t);
        if (!j) return false;
        picks_[s] = Pick{*j, t};
        return true;
    };
    int active = -1;
    for (int i = 0; i < SLOT_COUNT; ++i)
        if (fields_[i] == group_.active()) active = i;
    bool done = active >= 0 && put(active);
    for (size_t k = 0; !done && k < used.size(); ++k)
        if (!picks_[used[k]]) done = put(used[k]);
    if (!done) return false;
    for (int s : used)
        if (!picks_[s]) {
            group_.setActive(fields_[s]);
            break;
        }
    changed();
    return true;
}

QString PointPanel::needed() const {
    const std::string m = mode();
    if (m == "coords") return txt("ui.point.needCoords");
    for (int s : slotsOf(m))
        if (!picks_[s]) return txt(SLOT_PROMPTS[s]);
    return txt("ui.point.ready");
}

std::vector<PickTarget> PointPanel::selectedTargets() const {
    std::vector<PickTarget> out;
    for (int s : slotsOf(mode()))
        if (picks_[s]) out.push_back(picks_[s]->target);
    return out;
}

bool PointPanel::canAccept() const {
    for (int s : slotsOf(mode()))
        if (s != BaseSlot && !picks_[s]) return false;
    return true;
}

void PointPanel::updateLabels() {
    for (int i = 0; i < SLOT_COUNT; ++i) {
        std::vector<SelectionItem> items;
        if (picks_[i]) {
            const PickTarget& t = picks_[i]->target;
            const QString label = t.kind == PickTarget::Kind::Edge     ? topoCaption(model_.session(), t.name, true, selectionState())
                                  : t.kind == PickTarget::Kind::Face   ? topoCaption(model_.session(), t.name, false, selectionState())
                                  : t.kind == PickTarget::Kind::Vertex ? QString(txt("ui.feature.vertex"))
                                                                       : objectCaption(model_.session(), refPointOf(t.name) ? *refPointOf(t.name) : t.name,
                                                                                       CaptionStyle::List, selectionState());
            items.push_back({label, {t}, {}});
        }
        fields_[i]->setSelection(items, i == BaseSlot && !picks_[i] ? txt("ui.csys.partOrigin") : QString());
    }
    if (mode() == "onCurve") {
        if (byDistance_->isChecked()) showExprState(distance_, expr::LENGTH);
        else showExprState(at_, expr::DIMLESS);
    }
    if (mode() == "coords")
        for (auto* f : xyz_) showExprState(f, expr::LENGTH);
}

Json PointPanel::definition() const {
    const std::string m = mode();
    Json def = {{"type", "point"}, {"mode", m}};
    for (int s : slotsOf(m))
        if (picks_[s]) def[SLOT_KEYS[s]] = picks_[s]->json;
        else if (s != BaseSlot) def[SLOT_KEYS[s]] = nullptr;
    if (m == "onCurve") {
        if (byDistance_->isChecked()) def["distance"] = distance_->expression();
        else def["at"] = at_->expression();
        if (reverse_->isChecked()) def["reverse"] = true;
    }
    if (m == "coords")
        for (int i = 0; i < 3; ++i) def[XYZ[i]] = xyz_[i]->expression();
    return def;
}

}
