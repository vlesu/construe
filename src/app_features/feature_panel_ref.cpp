// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_panel.h"
#include "app_features/widgets.h"
#include "app_widgets/flip_button.h"

#include <QStandardItemModel>

#include "app_features/panel_model.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "api_geometry/geometry.h"
#include "api_variables/variables.h"
#include "api_sections/sections.h"
#include "api/core.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <QHBoxLayout>

#include <algorithm>
#include <numbers>
#include <QRegularExpression>
#include <QVBoxLayout>

namespace construe::app {

namespace {

struct ModeDef {
    const char* mode;
    const char* label;
};
const ModeDef PLANE_MODES[] = {{"auto", "ui.feature.bySelection"},
                               {"offset", "ui.common.offset2"},
                               {"offsetTo", "ui.feature.offsetUpToObject"},
                               {"offsetFrom", "ui.feature.offsetByDistanceFromObject"},
                               {"angle", "ui.common.atAngle"},
                               {"threePoints", "ui.common.throughThreePoints"},
                               {"mid", "ui.common.midplane"},
                               {"normalToCurve", "ui.feature.normalToCurve"},
                               {"planarCurve", "ui.feature.planarCurve"}};
const ModeDef AXIS_MODES[] = {{"auto", "ui.feature.bySelection"}, {"twoPoints", "ui.common.throughTwoPoints"}, {"edge", "ui.common.alongEdge"}, {"face", "ui.common.faceAxis"}, {"planes", "ui.common.intersectionOfPlanes"}};

std::vector<std::string> kindsOf(const PickTarget& t) {
    switch (t.kind) {
        case PickTarget::Kind::Plane: return {"plane"};
        case PickTarget::Kind::Face: return {"plane", "face", "target"};
        case PickTarget::Kind::Edge: return {"line", "edge", "target", "curve"};
        case PickTarget::Kind::SketchEntity: return {"curve"};
        case PickTarget::Kind::Axis: return paramCurveOf(t.name) ? std::vector<std::string>{"curve"} : std::vector<std::string>{"line"};
        case PickTarget::Kind::Vertex:
        case PickTarget::Kind::Origin: return {"point", "target"};
        default: return {};
    }
}

Json refJson(const PickTarget& t, const std::string& kind) {
    if (kind == "plane") {
        if (t.kind == PickTarget::Kind::Face) return {{"face", t.name}};
        return planeRefOf(t.name);
    }
    if (kind == "line") {
        if (t.kind == PickTarget::Kind::Edge) return {{"edge", t.name}};
        return lineRefOf(t.name);
    }
    if (kind == "point") return pointRefOf(t);
    if (kind == "curve") {
        if (t.kind == PickTarget::Kind::SketchEntity) return {{"sketchCurve", {{"sketch", t.body}, {"entity", t.name}}}};
        if (const auto pc = paramCurveOf(t.name)) return {{"feature", *pc}};
        return {{"edge", t.name}};
    }
    if (kind == "target") {
        if (t.kind == PickTarget::Kind::Face) return {{"face", t.name}};
        if (t.kind == PickTarget::Kind::Edge) return {{"edge", t.name}};
        return pointRefOf(t);
    }
    return t.name;
}

PickTarget targetOf(const Json& r, const std::string& kind) {
    if (r.is_string()) return {kind == "face" ? PickTarget::Kind::Face : PickTarget::Kind::Edge, {}, r.get<std::string>()};
    if (const auto cs = csysPickName(r)) {
        if (auto t = pickTargetOf(*cs)) return *t;
    }
    if (r.contains("sketchCurve") && r["sketchCurve"].is_object())
        return {PickTarget::Kind::SketchEntity, r["sketchCurve"].value("sketch", std::string()), r["sketchCurve"].value("entity", std::string())};
    if (r.contains("face")) return {PickTarget::Kind::Face, {}, r["face"]};
    if (r.contains("edge")) return {PickTarget::Kind::Edge, {}, r["edge"]};
    if (r.contains("vertex")) return {PickTarget::Kind::Vertex, {}, r["vertex"]};
    if (r.contains("datum")) {
        const std::string d = r["datum"];
        if (d == "origin") return {PickTarget::Kind::Origin, {}, "origin"};
        return {d.rfind("axis:", 0) == 0 ? PickTarget::Kind::Axis : PickTarget::Kind::Plane, {}, d};
    }
    if (kind == "curve" && r.contains("feature")) return {PickTarget::Kind::Axis, {}, paramCurvePickName(r.value("feature", std::string()))};
    return {kind == "line" ? PickTarget::Kind::Axis : PickTarget::Kind::Plane, {}, r.value("feature", std::string())};
}

}

RefGeomPanel::RefGeomPanel(PanelModel& model, bool plane, QWidget* parent)
    : FeaturePanel(model, plane ? txt("ui.common.plane") : txt("ui.common.axis"), parent, Profiles::Hidden), plane_(plane) {
    setObjectName(plane ? "refPlanePanel" : "refAxisPanel");
    mode_ = new QComboBox;
    mode_->setObjectName("refMode");
    for (const auto& m : plane ? std::vector<ModeDef>(std::begin(PLANE_MODES), std::end(PLANE_MODES))
                               : std::vector<ModeDef>(std::begin(AXIS_MODES), std::end(AXIS_MODES)))
        mode_->addItem(QString::fromUtf8(txt(m.label)), QString(m.mode));
    form_->addRow(txt("ui.common.type"), mode_);
    refsLabel_ = addSelectionField("refs", txt("ui.feature.references"), txt("ui.feature.selectReferences"), [this](int i) {
        for (auto& r : refs_)
            if (r && i-- == 0) r.reset();
    });
    bindParam(refsLabel_->widget(), {"refs", "points"});
    refsLabel_->setRequired(true);
    refItems_ = refsLabel_->items();
    refsCaption_ = form_->labelForField(refsLabel_->widget());
    targetField_ = addSelectionField("refTarget", txt("ui.common.object"), txt("ui.feature.selectAnObject"), [this](int) {
        if (refs_.size() > 1) refs_[1].reset();
    });
    targetField_->setRequired(true);
    refFields_.add(refsLabel_);
    refFields_.add(targetField_);
    auto* row = new QHBoxLayout;
    value_ = newDimensionField("distance");
    value_->widget()->setObjectName("refValue");
    flip_ = new FlipButton("refFlip");
    row->addWidget(dimRow(value_->widget()), 1);
    row->addWidget(flip_);
    form_->addRow(txt("ui.common.value"), row);
    valueLabel_ = form_->labelForField(row);
    far_ = new QCheckBox(txt("ui.feature.farTangent"));
    far_->setObjectName("refFar");
    far_->setToolTip(txt("ui.feature.ofTheTwoTangentsTo"));
    form_->addRow(QString(), far_);
    connect(far_, &QCheckBox::toggled, this, &RefGeomPanel::changed);
    branch_ = new QCheckBox(txt("ui.feature.secondBisector"));
    branch_->setObjectName("refBranch");
    branch_->setToolTip(txt("ui.feature.secondBisectorTip"));
    form_->addRow(QString(), branch_);
    connect(branch_, &QCheckBox::toggled, this, &RefGeomPanel::changed);
    connect(mode_, &QComboBox::currentIndexChanged, this, [this] { setModeKeepRefs(mode()); });
    connect(value_->widget(), &QLineEdit::textEdited, this, &RefGeomPanel::changed);
    connect(flip_, &QToolButton::toggled, this, &RefGeomPanel::changed);
}

std::string RefGeomPanel::mode() const { return mode_->currentData().toString().toStdString(); }

bool RefGeomPanel::toMode() const {
    const std::string m = mode();
    return m == "offsetTo" || m == "offsetFrom";
}

std::vector<std::string> RefGeomPanel::slotKinds() const {
    const std::string m = mode();
    if (m == "offset") return {"plane"};
    if (m == "offsetTo" || m == "offsetFrom") return {"plane", "target"};
    if (m == "angle") return {"plane", "line"};
    if (m == "threePoints") return {"point", "point", "point"};
    if (m == "mid" || m == "planes") return {"plane", "plane"};
    if (m == "twoPoints") return {"point", "point"};
    if (m == "edge") return {"edge"};
    if (m == "normalToCurve" || m == "planarCurve") return {"curve"};
    if (m == "auto") return {};
    return {"face"};
}

void RefGeomPanel::setModeKeepRefs(const std::string&) {
    std::vector<Ref> old;
    for (const auto& r : refs_)
        if (r) old.push_back(*r);
    std::sort(old.begin(), old.end(), [](const Ref& a, const Ref& b) { return a.order < b.order; });
    std::vector<PickTarget> setPicks;
    if (autoSel_)
        for (const auto& ref : autoSel_->picks())
            if (auto it = autoTargets_.find(ref); it != autoTargets_.end()) setPicks.push_back(it->second);
    if (!autoSel_) autoSel_ = app_widgets::createSelectionField(model_.session(), plane_ ? "plane" : "axis");
    autoSel_->clear();
    autoTargets_.clear();
    refs_.assign(slotKinds().size(), std::nullopt);
    refFields_.setActive(refsLabel_);
    for (const auto& r : old) pick(r.target);
    for (const auto& t : setPicks) pick(t);
    const std::string m = mode();
    const bool hasValue = m == "offset" || m == "offsetFrom" || m == "angle" || m == "normalToCurve";
    dimRow(value_->widget())->setVisible(hasValue);
    DimensionField::of(value_->widget())->setParam(m == "angle" ? "angle" : m == "normalToCurve" ? "at" : "distance");
    if (valueLabel_) valueLabel_->setVisible(hasValue);
    if (auto* l = qobject_cast<QLabel*>(valueLabel_)) l->setText(m == "normalToCurve" ? txt("ui.feature.positionOnCurve") : txt("ui.common.value"));
    flip_->setVisible(m == "offset" || m == "offsetFrom" || m == "normalToCurve");
    far_->setVisible(toMode());
    if (branch_) branch_->setVisible(plane_ && m == "mid");
    targetField_->setFieldVisible(toMode());
    if (auto* l = qobject_cast<QLabel*>(refsCaption_)) l->setText(toMode() ? txt("ui.feature.reference") : txt("ui.feature.references"));
    if (toMode()) refFields_.setActive(refs_.size() > 1 && refs_[0] && !refs_[1] ? targetField_ : refsLabel_);
    else refFields_.setActive(refsLabel_);
    const auto d = model_.doc();
    if ((m == "offset" || m == "offsetFrom") && value_->widget()->property("dim").toString() != "length") {
        value_->widget()->setText(plainNumber(10 / expr::lengthFactor(api_variables::of(model_.session()).units().length)));
        value_->widget()->setProperty("dim", "length");
    } else if (m == "normalToCurve" && value_->widget()->property("dim").toString() != "number") {
        value_->widget()->setText("0.5");
        value_->widget()->setProperty("dim", "number");
    } else if (m == "angle" && value_->widget()->property("dim").toString() != "angle") {
        value_->widget()->setText(plainNumber(45 / expr::angleFactor(api_variables::of(model_.session()).units().angle) * std::numbers::pi / 180));
        value_->widget()->setProperty("dim", "angle");
    }
    changed();
}

void RefGeomPanel::startNew(const std::optional<std::string>&) { startNewMode(plane_ ? "offset" : "twoPoints"); }

void RefGeomPanel::startNewMode(const std::string& m) {
    loadTolerances(Json::object());
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    refs_.clear();
    pickCounter_ = 0;
    flip_->setChecked(false);
    branch_->setChecked(false);
    far_->setChecked(false);
    value_->widget()->setProperty("dim", QString());
    const QSignalBlocker b(mode_);
    mode_->setCurrentIndex(std::max(0, mode_->findData(QString::fromStdString(m))));
    setModeKeepRefs(m);
}

void RefGeomPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || !f->refGeom()) return;
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    banner_->hide();
    loadDefinition(f->refGeom()->def());
}

void RefGeomPanel::setOffsetText(const QString& t) {
    value_->widget()->setText(t);
    changed();
}

void RefGeomPanel::startNewFrom(const Json& def) {
    loadTolerances(Json::object());
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    flip_->setChecked(false);
    branch_->setChecked(false);
    far_->setChecked(false);
    value_->widget()->setProperty("dim", QString());
    loadDefinition(def);
}

void RefGeomPanel::loadDefinition(const Json& def) {
    const auto d = model_.doc();
    std::string m = def["mode"];
    if (m == "offset" && def.contains("to")) m = def.value("distance", std::string("0")) == "0" ? "offsetTo" : "offsetFrom";
    {
        const QSignalBlocker b(mode_);
        mode_->setCurrentIndex(std::max(0, mode_->findData(QString::fromStdString(m))));
    }
    const auto kinds = slotKinds();
    refs_.assign(kinds.size(), std::nullopt);
    pickCounter_ = 0;
    auto put = [&](size_t i, const Json& j) {
        if (i < refs_.size()) refs_[i] = Ref{kinds[i], j, targetOf(j, kinds[i]), ++pickCounter_};
    };
    if (def.contains("ref")) put(0, def["ref"]);
    if (def.contains("to")) put(1, def["to"]);
    if (def.contains("axis")) put(1, def["axis"]);
    for (const char* key : {"refs", "points"})
        if (def.contains(key))
            for (size_t i = 0; i < def[key].size(); ++i) put(i, def[key][i]);
    if (def.contains("edge")) put(0, def["edge"]);
    if (def.contains("curve")) put(0, def["curve"]);
    if (def.contains("at") && def["at"].is_string()) value_->widget()->setText(QString::fromStdString(def["at"].get<std::string>())), value_->widget()->setProperty("dim", "number");
    if (def.contains("face")) put(0, def["face"]);
    flip_->setChecked(def.value("flip", false));
    far_->setChecked(def.value("far", false));
    branch_->setChecked(def.value("branch", 0) == 1);
    if (def.contains("distance")) value_->widget()->setText(displayExpr(def["distance"].get<std::string>(), d->lengthUnit())), value_->widget()->setProperty("dim", "length");
    if (def.contains("angle") && def["angle"].is_string()) value_->widget()->setText(displayExpr(def["angle"].get<std::string>(), d->angleUnit())), value_->widget()->setProperty("dim", "angle");
    setModeKeepRefs(m);
}

FeaturePanel::PickOutcome RefGeomPanel::pickTree(const TreePick& p) {
    if (!p.target) return PickOutcome::Taken;
    return pick(*p.target) ? PickOutcome::Taken : PickOutcome::Refused;
}

bool RefGeomPanel::pick(const PickTarget& t) {
    if (autoMode()) {
        const std::string ref = pickRef(t);
        if (ref.empty() || !autoSel_) return false;
        api::SelectionFilter filter;
        filter.asFeature = true;
        if (autoSel_->click(ref, selectionState(), filter) == SelectionField::Outcome::Rejected) return false;
        autoTargets_[ref] = t;
        changed();
        return true;
    }
    for (size_t i = 0; i < refs_.size(); ++i)
        if (refs_[i] && refs_[i]->target.kind == t.kind && refs_[i]->target.name == t.name) {
            refs_[i].reset();
            if (toMode() && refs_.size() == 2) refFields_.setActive(i == 0 ? refsLabel_ : targetField_);
            changed();
            return true;
        }
    const auto cand = kindsOf(t);
    const auto kinds = slotKinds();
    auto fits = [&](const std::string& k) {
        if (std::find(cand.begin(), cand.end(), k) == cand.end()) return false;
        if (t.kind == PickTarget::Kind::Face && (k == "plane" || k == "face")) {
            const auto info = api_geometry::of(model_.session()).topologyInfo(t.name, selectionState());
            if (!info || !info->surface) return true;
            using SK = kernel::SurfaceInfo::Kind;
            return k == "plane" ? info->surface->kind == SK::Plane : info->surface->kind != SK::Plane;
        }
        if (t.kind == PickTarget::Kind::Edge && (k == "line" || k == "edge")) {
            const auto info = api_geometry::of(model_.session()).topologyInfo(t.name, selectionState());
            return !info || !info->curve || info->curve->kind == kernel::CurveInfo::Kind::Line;
        }
        return true;
    };
    int slot = -1;
    if (toMode() && kinds.size() == 2) {
        const bool asRef = fits(kinds[0]), asTarget = fits(kinds[1]);
        if (asRef && !asTarget && refs_[0] && !refs_[1] && refs_[0]->target.kind == PickTarget::Kind::Face) {
            Ref moved = *refs_[0];
            moved.kind = kinds[1];
            moved.json = refJson(moved.target, kinds[1]);
            refs_[1] = moved;
            refs_[0].reset();
        }
        if (asRef && asTarget) slot = refFields_.active() == targetField_ ? 1 : 0;
        else if (asRef) slot = 0;
        else if (asTarget) slot = 1;
        if (slot < 0) return false;
        const std::string k = kinds[size_t(slot)];
        refs_[size_t(slot)] = Ref{k, refJson(t, k), t, ++pickCounter_};
        refFields_.setActive(refs_[0] && !refs_[1] ? targetField_ : !refs_[0] ? refsLabel_ : refFields_.active());
        changed();
        return true;
    }
    for (size_t i = 0; i < kinds.size() && slot < 0; ++i)
        if (!refs_[i] && fits(kinds[i])) slot = int(i);
    if (slot < 0) {
        int best = -1;
        for (size_t i = 0; i < kinds.size(); ++i)
            if (fits(kinds[i]) && (best < 0 || refs_[i]->order < refs_[size_t(best)]->order)) best = int(i);
        slot = best;
    }
    if (slot < 0) return false;
    const std::string k = kinds[size_t(slot)];
    refs_[size_t(slot)] = Ref{k, refJson(t, k), t, ++pickCounter_};
    changed();
    return true;
}

bool RefGeomPanel::selectionPending() const { return autoMode() && autoSel_ && autoSel_->pending(); }

SelectionField* RefGeomPanel::lastField() { return autoMode() ? autoSel_.get() : nullptr; }

QString RefGeomPanel::whyNotAccept() const {
    if (selectionPending()) return text("ui.sel.okWait");
    return needed();
}

QString RefGeomPanel::needed() const {
    const std::string m = mode();
    if (m == "auto") return autoSel_ && !autoSel_->hint().isEmpty() ? autoSel_->hint() : text(plane_ ? "ui.sel.need.plane" : "ui.sel.need.axis");
    if (m == "offset") return txt("ui.feature.requiredPlaneOrPlanarFace");
    if (m == "offsetTo" || m == "offsetFrom") return txt("ui.feature.requiredPlaneAndObjectVertex");
    if (m == "angle") return txt("ui.feature.requiredPlaneAndAxisStraight");
    if (m == "threePoints" || m == "twoPoints") return txt("ui.feature.requiredVertexOrOrigin");
    if (m == "edge") return txt("ui.feature.requiredStraightEdge");
    if (m == "normalToCurve" || m == "planarCurve") return txt("ui.feature.requiredCurve");
    if (m == "face") return txt("ui.feature.requiredCylindricalOrConicalFace");
    return txt("ui.feature.requiredPlaneOrPlanarFace");
}

std::vector<PickTarget> RefGeomPanel::selectedTargets() const {
    std::vector<PickTarget> out;
    if (autoMode() && autoSel_)
        for (const auto& ref : autoSel_->picks())
            if (auto it = autoTargets_.find(ref); it != autoTargets_.end()) out.push_back(it->second);
    for (const auto& r : refs_)
        if (r) out.push_back(r->target);
    return out;
}

bool RefGeomPanel::canAccept() const {
    if (autoMode()) return false;
    for (const auto& r : refs_)
        if (!r) return false;
    return !refs_.empty();
}

void RefGeomPanel::updateLabels() {
    if (autoMode() && autoSel_ && autoSel_->hasValue() && !autoSel_->aux().empty() && !applying_) {
        const Json def = autoSel_->aux().front();
        applying_ = true;
        autoSel_->clear();
        autoTargets_.clear();
        value_->widget()->setProperty("dim", QString());
        loadDefinition(def);
        applying_ = false;
        return;
    }
    std::vector<SelectionItem> items;
    if (autoMode() && autoSel_)
        for (const auto& ref : autoSel_->picks()) {
            const auto it = autoTargets_.find(ref);
            if (it == autoTargets_.end()) continue;
            const PickTarget& t = it->second;
            items.push_back({t.kind == PickTarget::Kind::Edge     ? topoCaption(model_.session(), t.name, true, selectionState())
                             : t.kind == PickTarget::Kind::Face   ? topoCaption(model_.session(), t.name, false, selectionState())
                             : t.kind == PickTarget::Kind::Vertex ? QString(txt("ui.feature.vertex"))
                                                                  : objectCaption(model_.session(), pickRef(t), CaptionStyle::List, selectionState()),
                             {t}, {}});
        }
    auto item = [&](const Ref& r) {
        return SelectionItem{r.target.kind == PickTarget::Kind::Edge     ? topoCaption(model_.session(), r.target.name, true, selectionState())
                             : r.target.kind == PickTarget::Kind::Face   ? topoCaption(model_.session(), r.target.name, false, selectionState())
                             : r.target.kind == PickTarget::Kind::Vertex ? QString(txt("ui.feature.vertex"))
                                                                         : objectCaption(model_.session(), r.target.name, CaptionStyle::List, selectionState()),
                             {r.target}, {}};
    };
    std::vector<SelectionItem> objects;
    for (size_t i = 0; i < refs_.size(); ++i)
        if (refs_[i]) (toMode() && i == 1 ? objects : items).push_back(item(*refs_[i]));
    refsLabel_->setSelection(std::move(items));
    targetField_->setSelection(std::move(objects));
    const auto d = model_.doc();
    if (mode() == "offset" || mode() == "offsetFrom") showExprState(value_, expr::LENGTH);
    else if (mode() == "angle") showExprState(value_, expr::ANGLE);
    else if (mode() == "normalToCurve") showExprState(value_, expr::DIMLESS);
}

Json RefGeomPanel::definition() const {
    const auto d = model_.doc();
    const std::string m = mode();
    Json def = {{"type", plane_ ? "plane" : "axis"}, {"mode", toMode() ? std::string("offset") : m}};
    if (m == "auto") return def;
    auto ref = [&](size_t i) { return i < refs_.size() && refs_[i] ? refs_[i]->json : Json(nullptr); };
    if (toMode()) {
        def["ref"] = ref(0);
        def["to"] = ref(1);
        def["distance"] = m == "offsetTo" ? std::string("0") : value_->expression();
        if (m == "offsetFrom" && flip_->isChecked()) def["flip"] = true;
        if (far_->isChecked()) def["far"] = true;
    } else if (m == "offset") {
        def["ref"] = ref(0);
        def["distance"] = value_->expression();
        if (flip_->isChecked()) def["flip"] = true;
    } else if (m == "angle") {
        def["ref"] = ref(0);
        def["axis"] = ref(1);
        def["angle"] = value_->expression();
    } else if (m == "threePoints" || m == "twoPoints") {
        def["points"] = Json::array();
        for (size_t i = 0; i < refs_.size(); ++i) def["points"].push_back(ref(i));
    } else if (m == "mid" || m == "planes") {
        def["refs"] = Json::array({ref(0), ref(1)});
        if (m == "mid" && branch_ && branch_->isChecked()) def["branch"] = 1;
    } else if (m == "edge") {
        def["edge"] = ref(0);
    } else if (m == "normalToCurve") {
        def["curve"] = ref(0);
        def["at"] = value_->expression();
        if (flip_->isChecked()) def["flip"] = true;
    } else if (m == "planarCurve") {
        def["curve"] = ref(0);
    } else {
        def["face"] = ref(0);
    }
    return def;
}

std::optional<double> RefGeomPanel::manipulatorValueMm() const {
    if (!plane_ || mode() != "offset") return std::nullopt;
    auto q = api_variables::of(model_.session()).checkExpression(value_->expression(), expr::LENGTH);
    if (!q) return std::nullopt;
    return q->value;
}

std::optional<LengthManipulatorSource::Axis> RefGeomPanel::manipulatorAxis() const {
    const auto d = manipulatorValueMm();
    if (!d || refs_.empty() || !refs_[0]) return std::nullopt;
    const Json base = {{"plane", refs_[0]->json}, {"offset", "0"}};
    const auto pl = api_sections::of(model_.session()).sectionPlane(base, selectionState());
    if (!pl) return std::nullopt;
    BBox3 all;
    all.setEmpty();
    if (auto infos = api_geometry::of(model_.session()).bodies(selectionState()))
        for (const auto& b : *infos) all.extend(b.bbox);
    const Vec3 dir = pl->normal * (flip_->isChecked() ? -1.0 : 1.0);
    const Point3 onRef = pl->toWorld(pl->toLocal(all.isEmpty() ? pl->origin : Point3(all.center())));
    return Axis{onRef + dir * *d, dir};
}

void RefGeomPanel::setFromManipulator(double v0, bool flip0, double along) {
    const double off = v0 + along;
    const bool flip = off < 0 ? !flip0 : flip0;
    if (flip_->isChecked() != flip) {
        const QSignalBlocker b(flip_);
        flip_->setChecked(flip);
    }
    value_->widget()->setText(plainNumber(std::abs(off) / expr::lengthFactor(api_variables::of(model_.session()).units().length)));
    changed();
}

void RefGeomPanel::restoreManipulator(const QString& text, bool flip) {
    if (flip_->isChecked() != flip) {
        const QSignalBlocker b(flip_);
        flip_->setChecked(flip);
    }
    value_->widget()->setText(text);
    changed();
}

}
