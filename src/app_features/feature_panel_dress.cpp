// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/dim_manipulator.h"
#include "app_features/widgets.h"
#include "app_features/feature_panel.h"
#include "app_widgets/flip_button.h"

#include <QStandardItemModel>

#include "app_features/panel_model.h"
#include "app_widgets/messages.h"
#include "app_widgets/expr_input.h"
#include "app_widgets/theme.h"
#include "kernel/operation_params.h"
#include "api_features/features.h"
#include "api_geometry/geometry.h"
#include "api_variables/variables.h"
#include "api/core.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <QRegularExpression>
#include <QVBoxLayout>

namespace construe::app {

EdgePanel::EdgePanel(PanelModel& model, bool fillet, QWidget* parent)
    : FeaturePanel(model, fillet ? txt("ui.common.fillet") : txt("ui.common.chamfer"), parent, Profiles::Hidden), fillet_(fillet) {
    setObjectName(fillet ? "filletPanel" : "chamferPanel");
    if (fillet) {
        kind_ = new ChoiceBox({{"edges", txt("ui.feature.filletByEdges"), "filletKind_edges"},
                               {"faces", txt("ui.feature.filletBetweenFaces"), "filletKind_faces"},
                               {"full", txt("ui.feature.filletFullRound"), "filletKind_full"}});
        kind_->setObjectName("filletKind");
        form_->addRow(txt("ui.common.type"), kind_);
    }
    edgesLabel_ = addSelectionField("edges", txt("ui.common.edges"), txt("ui.feature.selectEdgesFaces"), [this](int i) {
        if (i < int(edges_.size())) edges_.erase(edges_.begin() + i);
        else if ((i -= int(edges_.size())) < int(faces_.size())) faces_.erase(faces_.begin() + i);
        else if ((i -= int(faces_.size())) < int(excluded_.size())) excluded_.erase(excluded_.begin() + i);
        if (faces_.empty()) excluded_.clear();
    });
    bindParam(edgesLabel_->widget(), {"edges"});
    edgesLabel_->setManyFormat(txt("ui.common.edgesN"));
    edgesLabel_->setRequired(true);
    edgeItems_ = edgesLabel_->items();
    if (!fillet) {
        mode_ = new ChoiceBox({{"distance", txt("ui.common.distance"), "chamferMode_distance"}, {"distanceAngle", txt("ui.feature.distanceAndAngle"), "chamferMode_distanceAngle"}, {"twoDistances", txt("ui.feature.twoDistances"), "chamferMode_twoDistances"}});
        mode_->setObjectName("chamferMode");
        form_->addRow(txt("ui.common.type"), mode_);
        connect(mode_, &ChoiceBox::currentIndexChanged, this, [this] {
            applyMode();
            changed();
        });
    }
    auto* row = new QHBoxLayout;
    size_ = newDimensionField(fillet ? "radius" : "distance");
    size_->widget()->setObjectName(fillet ? "radius" : "distance");
    row->addWidget(dimRow(size_->widget()), 1);
    form_->addRow(fillet ? txt("ui.common.radius") : txt("ui.common.distance"), row);
    sizeLabel_ = qobject_cast<QLabel*>(form_->labelForField(row));
    connect(size_->widget(), &QLineEdit::textEdited, this, &EdgePanel::changed);
    fitHint_ = new QLabel;
    fitHint_->setObjectName("sizeFitHint");
    fitHint_->setWordWrap(true);
    fitHint_->hide();
    form_->addRow(QString(), fitHint_);
    connect(size_->widget(), &QLineEdit::textEdited, this, [this] {
        fitArmed_ = false;
        fitHint_->hide();
    });
    if (fillet) {
        reduce_ = new QCheckBox(txt("ui.feature.filletReduce"));
        reduce_->setObjectName("filletReduce");
        reduce_->setToolTip(txt("ui.feature.filletReduceTip"));
        reduce_->setChecked(true);
        form_->addRow(QString(), reduce_);
        connect(reduce_, &QCheckBox::toggled, this, &EdgePanel::changed);
        variable_ = new QCheckBox(txt("ui.feature.variableRadius"));
        variable_->setObjectName("filletVariable");
        variable_->setToolTip(txt("ui.feature.variableRadiusTip"));
        form_->addRow(QString(), variable_);
        auto valueRow = [this](ExprField*& f, QWidget*& w, const char* name, const QString& label) {
            w = new QWidget;
            auto* r = new QHBoxLayout(w);
            r->setContentsMargins(0, 0, 0, 0);
            f = newDimensionField("variable.radius");
            f->widget()->setObjectName(name);
            r->addWidget(dimRow(f->widget()), 1);
            form_->addRow(label, w);
            connect(f->widget(), &QLineEdit::textEdited, this, &EdgePanel::changed);
        };
        valueRow(midRadius_, midRow_, "filletMidRadius", txt("ui.feature.midRadius"));
        midRadius_->setAllowEmpty(true);
        midRadius_->widget()->setPlaceholderText(txt("ui.feature.midRadiusNone"));
        valueRow(endRadius_, endRow_, "filletEndRadius", txt("ui.feature.endRadius"));
        transition_ = new ChoiceBox({{"smooth", txt("ui.feature.transitionSmooth"), "filletSmooth"},
                                     {"linear", txt("ui.feature.transitionLinear"), "filletLinear"}});
        transition_->setObjectName("filletTransition");
        form_->addRow(txt("ui.feature.transition"), transition_);
        lawEdgeLabel_ = new QLabel;
        lawEdgeLabel_->setObjectName("filletLawEdge");
        lawEdgeLabel_->setWordWrap(true);
        form_->addRow(QString(), lawEdgeLabel_);
        for (ExprField* f : {size_, midRadius_, endRadius_})
            connect(f->widget(), &QLineEdit::textEdited, this, [this] { storeLaw(); });
        edgeItems_->onActivated(this, [this](int i) {
            if (!variable_->isChecked() || i < 0 || i >= int(edges_.size())) return;
            showLaw(edges_[size_t(i)]);
            refreshLabels();
        });
        connect(variable_, &QCheckBox::toggled, this, [this] {
            applyVariable();
            changed();
        });
        connect(transition_, &ChoiceBox::chosen, this, [this] { changed(); });
        applyVariable();
        auto sideField = [this](SelectionFieldWidget*& w, std::vector<std::string>& list, const char* name, const char* label) {
            w = addSelectionField(name, txt(label), txt("ui.feature.selectFaces"), [&list](int i) {
                if (i < int(list.size())) list.erase(list.begin() + i);
            });
            w->setManyFormat(txt("ui.common.facesN"));
            w->setRequired(true);
            sides_.add(w);
        };
        sideField(side1Label_, side1_, "filletSide1", "ui.feature.filletSide1");
        sideField(side2Label_, side2_, "filletSide2", "ui.feature.filletSide2");
        sideField(middleLabel_, middle_, "filletMiddle", "ui.feature.filletMiddle");
        connect(kind_, &ChoiceBox::currentIndexChanged, this, [this] {
            applyKind();
            changed();
        });
        applyKind();
    }
    if (!fillet) {
        auto* row2 = new QHBoxLayout;
        size2_ = newDimensionField("angle");
        size2_->widget()->setObjectName("chamferSecond");
        flip_ = new FlipButton("chamferFlip", txt("ui.feature.flipTheDistanceIsMeasured"));
        row2->addWidget(dimRow(size2_->widget()), 1);
        row2->addWidget(flip_);
        form_->addRow(txt("ui.common.angle"), row2);
        size2Label_ = form_->labelForField(row2);
        connect(size2_->widget(), &QLineEdit::textEdited, this, &EdgePanel::changed);
        connect(flip_, &QToolButton::toggled, this, &EdgePanel::changed);
        applyMode();
    }
    if (fillet) addSectionOf("filletAlongEdge", "ui.panelSection.radiusAlongEdge", {reduce_, variable_, midRow_, endRow_, transition_, lawEdgeLabel_});
}

void EdgePanel::applyVariable() {
    if (!variable_) return;
    const bool on = variable_->isChecked();
    form_->setRowVisible(midRow_, on);
    form_->setRowVisible(endRow_, on);
    form_->setRowVisible(transition_, on);
    form_->setRowVisible(lawEdgeLabel_, on);
    if (sizeLabel_) sizeLabel_->setText(on ? txt("ui.feature.startRadius") : txt("ui.common.radius"));
}

QString EdgePanel::kind() const { return kind_ ? kind_->current() : QString("edges"); }

void EdgePanel::applyKind() {
    if (!kind_) return;
    const QString k = kind();
    const bool edges = k == "edges", full = k == "full";
    edgesLabel_->setFieldVisible(edges);
    side1Label_->setFieldVisible(!edges);
    side2Label_->setFieldVisible(!edges);
    middleLabel_->setFieldVisible(full);
    form_->setRowVisible(variable_, edges);
    if (!edges) variable_->setChecked(false);
    applyVariable();
    if (sizeLabel_) form_->setRowVisible(sizeLabel_, !full);
    if (!edges && (!sides_.active() || !sides_.active()->widget()->isVisible())) sides_.setActive(side1Label_);
}

bool EdgePanel::canAccept() const {
    const QString k = kind();
    if (k == "faces") return !side1_.empty() && !side2_.empty();
    if (k == "full") return !side1_.empty() && !side2_.empty() && !middle_.empty();
    return !edges_.empty() || !faces_.empty();
}

void EdgePanel::applyMode() {
    if (!mode_) return;
    const QString m = mode_->currentData().toString();
    const bool on = m != "distance";
    form_->setRowVisible(size2Label_, on);
    DimensionField::of(size2_->widget())->setParam(m == "distanceAngle" ? "angle" : "distance2");
    if (auto* l = qobject_cast<QLabel*>(size2Label_)) l->setText(m == "distanceAngle" ? txt("ui.common.angle") : txt("ui.feature.secondDistance"));
    const bool angle = m == "distanceAngle";
    if (on && size2_->widget()->property("mode").toString() != m) {
        size2_->widget()->setText(angle ? plainNumber(std::numbers::pi / 4 / expr::angleFactor(api_variables::of(model_.session()).units().angle)) : size_->widget()->text());
        size2_->widget()->setProperty("mode", m);
    }
}

void EdgePanel::startNew(const std::optional<std::string>&) {
    editing_.reset();
    autoRound_ = false;
    side1_.clear(), side2_.clear(), middle_.clear();
    if (kind_) {
        const QSignalBlocker b(kind_);
        kind_->setCurrent("edges");
        applyKind();
        sides_.setActive(side1Label_);
    }
    title_->setText(baseTitle_);
    const auto d = model_.doc();
    size_->widget()->setText(plainNumber((fillet_ ? FILLET_DEFAULT_RADIUS : CHAMFER_DEFAULT_DISTANCE) / expr::lengthFactor(api_variables::of(model_.session()).units().length)));
    fitArmed_ = true;
    fitHint_->hide();
    if (reduce_) reduce_->setChecked(true);
    if (mode_) {
        size2_->widget()->setProperty("mode", QString());
        flip_->setChecked(false);
        mode_->setCurrentIndex(0);
        applyMode();
    }
    if (variable_) {
        variable_->setChecked(false);
        midRadius_->widget()->clear();
        endRadius_->widget()->setText(size_->widget()->text());
        transition_->setCurrent("smooth");
        laws_.clear(), lawEdge_.clear(), lastLaw_.reset(), knownEdges_.clear(), baseRadius_.clear();
        applyVariable();
    }
    banner_->hide();
    changed();
}

void EdgePanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || !f->edgeFeature()) return;
    editing_ = featureId;
    autoRound_ = f->edgeFeature()->autoRound();
    edges_ = f->edgeFeature()->edges();
    faces_ = f->edgeFeature()->faces();
    excluded_ = f->edgeFeature()->excludeEdges();
    side1_ = f->edgeFeature()->side1(), side2_ = f->edgeFeature()->side2(), middle_ = f->edgeFeature()->middle();
    if (kind_) {
        const QSignalBlocker b(kind_);
        kind_->setCurrent(!middle_.empty() ? "full" : !side1_.empty() ? "faces" : "edges");
        applyKind();
        sides_.setActive(side1Label_);
    }
    title_->setText(QString::fromStdString(f->name()));
    size_->widget()->setText(displayExpr(f->edgeFeature()->size(), d->lengthUnit()));
    fitArmed_ = false;
    fitHint_->hide();
    if (reduce_) reduce_->setChecked(f->edgeFeature()->reduce());
    if (mode_) {
        const auto* e = f->edgeFeature();
        const QString m = e->mode().empty() ? QString("distance") : QString::fromStdString(e->mode());
        size2_->widget()->setProperty("mode", m);
        mode_->setCurrentIndex(std::max(0, mode_->findData(m)));
        size2_->widget()->setText(e->mode().empty() ? QString() : displayExpr(e->size2(), e->mode() == "distanceAngle" ? d->angleUnit() : d->lengthUnit()));
        flip_->setChecked(e->flip());
        applyMode();
    }
    if (variable_) {
        const auto* e = f->edgeFeature();
        variable_->setChecked(!e->variable().empty());
        laws_.clear(), lawEdge_.clear(), lastLaw_.reset();
        baseRadius_ = e->size();
        const QString radius = size_->widget()->text();
        for (const auto& v : e->variable()) {
            EdgeLaw law{radius, QString(), radius, Json::array(), false};
            for (const auto& p : v.points) {
                law.raw.push_back({{"at", p.at}, {"radius", p.radius}});
                if (std::abs(p.at - 1) < 1e-9) law.end = displayExpr(p.radius, d->lengthUnit());
                else if (std::abs(p.at) < 1e-9) law.start = displayExpr(p.radius, d->lengthUnit());
                else law.mid = displayExpr(p.radius, d->lengthUnit());
            }
            laws_[v.edge] = law;
        }
        midRadius_->widget()->clear();
        endRadius_->widget()->setText(radius);
        for (const auto& edge : edges_)
            if (laws_.count(edge)) {
                showLaw(edge);
                break;
            }
        if (!e->variable().empty()) lastLaw_ = laws_.begin()->second;
        knownEdges_ = edges_;
        transition_->setCurrent(e->transition() == "linear" ? "linear" : "smooth");
        applyVariable();
    }
    banner_->hide();
    changed();
}

void EdgePanel::setEdges(const std::vector<std::string>& edges) {
    edges_ = edges;
    faces_.clear(), excluded_.clear();
    changed();
}

void EdgePanel::setFaces(const std::vector<std::string>& faces) {
    faces_ = faces;
    excluded_.clear();
    changed();
}

namespace {

regen::StatePtr pickedState(const PanelModel& model, const std::optional<std::string>& editing) {
    const auto pr = model.result();
    if (!pr) return nullptr;
    regen::StatePtr st = pr->final;
    if (editing) {
        const auto d = model.doc();
        const auto& el = d->active();
        const int i = el.indexOf(*editing);
        if (i <= 0) st = pr->initial;
        else if (auto it = pr->after.find(el.features()[size_t(i) - 1]->id()); it != pr->after.end()) st = it->second;
    }
    return st;
}

}

bool EdgePanel::edgeOfFaces(const std::string& edge) const {
    if (faces_.empty()) return false;
    const regen::StatePtr st = pickedState(model_, editing_);
    if (!st) return false;
    const auto& names = st->names;
    auto picked = [&](int fi) { return std::find(faces_.begin(), faces_.end(), names.faces.at(size_t(fi)).full) != faces_.end(); };
    const bool sheet = st->sheet && st->sheet->model;
    for (const auto& ee : names.edges) {
        if (ee.full != edge || ee.f1 == ee.f2) continue;
        if (picked(ee.f1) || picked(ee.f2)) return true;
        if (!sheet || st->bodies.at(size_t(ee.body)).id != st->sheet->body) continue;
        for (size_t fi = 0; fi < names.faces.size(); ++fi)
            if (names.faces[fi].body == ee.body && ee.ends.count(names.faces[fi].base) && picked(int(fi))) return true;
    }
    return false;
}

std::optional<bool> EdgePanel::edgeTaken(const std::string& name) const {
    if (std::find(edges_.begin(), edges_.end(), name) != edges_.end()) return true;
    return edgeOfFaces(name) && std::find(excluded_.begin(), excluded_.end(), name) == excluded_.end();
}

std::optional<std::string> EdgePanel::manipulatorEdge() const {
    if (!edges_.empty()) return edges_.front();
    if (faces_.empty()) return std::nullopt;
    const regen::StatePtr st = pickedState(model_, editing_);
    if (!st) return std::nullopt;
    const auto& names = st->names;
    for (const auto& ee : names.edges) {
        if (ee.f1 == ee.f2 || std::find(excluded_.begin(), excluded_.end(), ee.full) != excluded_.end()) continue;
        if (names.faces.at(size_t(ee.f1)).full == faces_.front() || names.faces.at(size_t(ee.f2)).full == faces_.front())
            return ee.full;
    }
    return std::nullopt;
}

std::optional<double> EdgePanel::manipulatorValueMm() const {
    if (variable_ && variable_->isChecked()) return std::nullopt;
    auto q = api_variables::of(model_.session()).checkExpression(size_->expression(), expr::LENGTH);
    if (!q) return std::nullopt;
    return q->value;
}

std::optional<LengthManipulatorSource::Axis> EdgePanel::manipulatorAxis() const {
    const auto v = manipulatorValueMm();
    const auto edge = manipulatorEdge();
    if (!v || !edge) return std::nullopt;
    const auto f = api_geometry::of(model_.session()).edgeBlendFrame(*edge, selectionState());
    if (!f) return std::nullopt;
    return Axis{f->point + f->toCenter * std::max(*v, 0.0), f->toCenter};
}

void EdgePanel::setFromManipulator(double v0, bool, double along) {
    const double v = std::max(v0 + along, MANIP_BLEND_MIN_MM);
    size_->widget()->setText(plainNumber(v / expr::lengthFactor(api_variables::of(model_.session()).units().length)));
    changed();
}

void EdgePanel::restoreManipulator(const QString& text, bool) {
    size_->widget()->setText(text);
    changed();
}

void EdgePanel::toggleEdge(const std::string& name) {
    if (auto it = std::find(edges_.begin(), edges_.end(), name); it != edges_.end()) edges_.erase(it);
    else if (auto x = std::find(excluded_.begin(), excluded_.end(), name); x != excluded_.end()) excluded_.erase(x);
    else if (edgeOfFaces(name)) excluded_.push_back(name);
    else edges_.push_back(name);
    changed();
}

void EdgePanel::toggleFace(const std::string& name) {
    if (auto it = std::find(faces_.begin(), faces_.end(), name); it != faces_.end()) {
        faces_.erase(it);
        std::erase_if(excluded_, [&](const std::string& e) { return !edgeOfFaces(e); });
    } else {
        faces_.push_back(name);
    }
    changed();
}

bool EdgePanel::pick(const PickTarget& t) {
    if (kind() != "edges") {
        if (t.kind != PickTarget::Kind::Face) return false;
        SelectionFieldWidget* a = sides_.active() ? sides_.active() : side1Label_;
        auto& list = a == side2Label_ ? side2_ : a == middleLabel_ ? middle_ : side1_;
        if (auto it = std::find(list.begin(), list.end(), t.name); it != list.end()) {
            list.erase(it);
        } else {
            for (auto* other : {&side1_, &side2_, &middle_}) std::erase(*other, t.name);
            list.push_back(t.name);
            if (list.size() == 1) sides_.activateNextEmpty();
        }
        changed();
        return true;
    }
    if (t.kind == PickTarget::Kind::Face) {
        toggleFace(t.name);
        return true;
    }
    if (t.kind != PickTarget::Kind::Edge) return false;
    toggleEdge(t.name);
    return true;
}

std::vector<PickTarget> EdgePanel::selectedTargets() const {
    std::vector<PickTarget> out;
    for (const auto& e : edges_) out.push_back({PickTarget::Kind::Edge, {}, e});
    for (const auto& fc : faces_) out.push_back({PickTarget::Kind::Face, {}, fc});
    for (const auto* list : {&side1_, &side2_, &middle_})
        for (const auto& fc : *list) out.push_back({PickTarget::Kind::Face, {}, fc});
    return out;
}

void EdgePanel::previewResult(const api::PreviewResult& r) {
    if (!fitArmed_ || editing_ || (edges_.empty() && faces_.empty()) || kind() != "edges") return;
    fitArmed_ = false;
    std::optional<double> fit;
    for (const auto& m : r.messages) {
        const char* key = m.e.code == "REGEN_FILLET_REDUCED" ? "actual"
                          : m.e.code == "REGEN_FILLET_TOO_LARGE" || m.e.code == "REGEN_CHAMFER_TOO_LARGE" ? "max" : nullptr;
        if (!key || !m.e.params.count(key)) continue;
        if (const double* v = std::get_if<double>(&m.e.params.at(key))) fit = fit ? std::min(*fit, *v) : *v;
    }
    if (!fit || !(*fit > 0)) return;
    constexpr double FINE_STEP_MM = 0.001;
    constexpr double SIZE_FIT_MARGIN = 1e-3;
    double v = std::floor(*fit / SIZE_FIT_STEP_MM) * SIZE_FIT_STEP_MM;
    if (v >= *fit * (1 - SIZE_FIT_MARGIN)) v -= SIZE_FIT_STEP_MM;
    if (v <= 0) {
        v = std::floor(*fit / FINE_STEP_MM) * FINE_STEP_MM;
        if (v >= *fit * (1 - SIZE_FIT_MARGIN)) v -= FINE_STEP_MM;
    }
    if (v <= 0) return;
    const double unit = expr::lengthFactor(api_variables::of(model_.session()).units().length);
    const QString before = size_->widget()->text();
    size_->widget()->setText(plainNumber(v / unit));
    fitHint_->setText(text(fillet_ ? "ui.feature.filletRadiusFitted" : "ui.feature.chamferDistanceFitted",
                           {{"old", before}, {"new", size_->widget()->text()}}));
    fitHint_->show();
    changed();
}

std::string EdgePanel::exprOf(const QString& text) const { return normalizeExprInput(text); }

EdgePanel::EdgeLaw EdgePanel::fieldsLaw() const {
    return {size_->widget()->text(), midRadius_->widget()->text().trimmed(), endRadius_->widget()->text(), Json(), true};
}

void EdgePanel::showLaw(const std::string& edge) {
    lawEdge_ = edge;
    const auto it = laws_.find(edge);
    if (it == laws_.end()) {
        midRadius_->widget()->clear();
        endRadius_->widget()->setText(size_->widget()->text());
        return;
    }
    size_->widget()->setText(it->second.start);
    midRadius_->widget()->setText(it->second.mid);
    endRadius_->widget()->setText(it->second.end);
}

void EdgePanel::storeLaw() {
    if (!variable_ || !variable_->isChecked() || lawEdge_.empty()) return;
    laws_[lawEdge_] = fieldsLaw();
    lastLaw_ = laws_[lawEdge_];
}

void EdgePanel::syncLaws() {
    if (!variable_) return;
    for (auto it = laws_.begin(); it != laws_.end();)
        if (std::find(edges_.begin(), edges_.end(), it->first) == edges_.end()) it = laws_.erase(it);
        else ++it;
    if (!variable_->isChecked()) return;
    for (const auto& e : edges_)
        if (!laws_.count(e) && std::find(knownEdges_.begin(), knownEdges_.end(), e) == knownEdges_.end()) {
            EdgeLaw law = lastLaw_ ? *lastLaw_ : fieldsLaw();
            law.raw = Json(), law.edited = true;
            laws_[e] = law;
        }
    knownEdges_ = edges_;
    if (std::find(edges_.begin(), edges_.end(), lawEdge_) == edges_.end()) {
        if (edges_.empty()) lawEdge_.clear();
        else showLaw(edges_.back());
    }
    lawEdgeLabel_->setText(lawEdge_.empty() ? QString()
                                            : text("ui.feature.filletLawEdge", {{"edge", topoCaption(model_.session(), lawEdge_, true, selectionState())}}));
}

void EdgePanel::updateLabels() {
    syncLaws();
    showExprState(size_, expr::LENGTH);
    if (variable_ && variable_->isChecked()) {
        showExprState(endRadius_, expr::LENGTH);
        if (!midRadius_->widget()->text().trimmed().isEmpty()) showExprState(midRadius_, expr::LENGTH);
    }
    std::vector<SelectionItem> items;
    for (const auto& e : edges_) items.push_back({topoCaption(model_.session(), e, true, selectionState()), {{PickTarget::Kind::Edge, {}, e}}, {}});
    for (const auto& fc : faces_) items.push_back({topoCaption(model_.session(), fc, false, selectionState()), {{PickTarget::Kind::Face, {}, fc}}, {}});
    for (const auto& e : excluded_)
        items.push_back({QString(txt("ui.feature.excludedEdge")).arg(topoCaption(model_.session(), e, true, selectionState())), {{PickTarget::Kind::Edge, {}, e}}, {}});
    edgesLabel_->setSelection(std::move(items));
    for (auto [w, list] : {std::pair{side1Label_, &side1_}, std::pair{side2Label_, &side2_}, std::pair{middleLabel_, &middle_}}) {
        if (!w) continue;
        std::vector<SelectionItem> s;
        for (const auto& fc : *list) s.push_back({topoCaption(model_.session(), fc, false, selectionState()), {{PickTarget::Kind::Face, {}, fc}}, {}});
        w->setSelection(std::move(s));
    }
    if (mode_ && mode_->currentData().toString() != "distance") {
        const bool angle = mode_->currentData().toString() == "distanceAngle";
        const auto d = model_.doc();
        showExprState(size2_, angle ? expr::ANGLE : expr::LENGTH);
    }
}

Json EdgePanel::definition() const {
    const auto d = model_.doc();
    Json edges = Json::array();
    for (const auto& e : edges_) edges.push_back(e);
    Json def{{"type", fillet_ ? "fillet" : "chamfer"}, {"edges", edges},
                  {fillet_ ? "radius" : "distance", size_->expression()}};
    if (fillet_ && autoRound_) def["auto"] = true;
    if (reduce_ && !reduce_->isChecked()) def["reduce"] = false;
    if (kind() != "edges") {
        def["edges"] = Json::array();
        def["side1"] = side1_;
        def["side2"] = side2_;
        if (kind() == "full") def["middle"] = middle_;
        return def;
    }
    if (!faces_.empty()) {
        def["faces"] = faces_;
        if (!excluded_.empty()) def["excludeEdges"] = excluded_;
    }
    if (mode_ && mode_->currentData().toString() != "distance") {
        const std::string m = mode_->currentData().toString().toStdString();
        def["mode"] = m;
        def[m == "distanceAngle" ? "angle" : "distance2"] = size2_->expression();
        if (flip_->isChecked()) def["flip"] = true;
    }
    if (variable_ && variable_->isChecked() && !edges_.empty()) {
        const auto first = laws_.find(edges_.front());
        const std::string radius = first != laws_.end() && first->second.edited ? exprOf(first->second.start)
                                   : !baseRadius_.empty()                       ? baseRadius_
                                                                                : size_->expression();
        def["radius"] = radius;
        Json var = Json::array();
        for (const auto& e : edges_) {
            const auto it = laws_.find(e);
            if (it == laws_.end()) continue;
            const EdgeLaw& law = it->second;
            if (!law.edited) {
                var.push_back({{"edge", e}, {"points", law.raw}});
                continue;
            }
            Json pts = Json::array();
            if (exprOf(law.start) != radius) pts.push_back({{"at", 0}, {"radius", exprOf(law.start)}});
            if (!law.mid.isEmpty()) pts.push_back({{"at", 0.5}, {"radius", exprOf(law.mid)}});
            pts.push_back({{"at", 1}, {"radius", exprOf(law.end)}});
            var.push_back({{"edge", e}, {"points", pts}});
        }
        if (!var.empty()) def["variable"] = var;
        if (transition_->current() == "linear") def["transition"] = "linear";
    }
    return def;
}

ShellPanel::ShellPanel(PanelModel& model, QWidget* parent) : FeaturePanel(model, txt("ui.common.shell"), parent, Profiles::Hidden) {
    setObjectName("shellPanel");
    facesLabel_ = addSelectionField("shellFaces", txt("ui.feature.removeFaces"), txt("ui.feature.selectFaces"), [this](int i) {
        if (i < int(faces_.size())) faces_.erase(faces_.begin() + i);
    });
    bindParam(facesLabel_->widget(), {"faces"});
    facesLabel_->setManyFormat(txt("ui.common.facesN"));
    faceItems_ = facesLabel_->items();
    auto* row = new QHBoxLayout;
    thickness_ = newDimensionField("thickness");
    thickness_->widget()->setObjectName("shellThickness");
    outward_ = new FlipButton("shellOutward", txt("ui.feature.outward"));
    row->addWidget(dimRow(thickness_->widget()), 1);
    row->addWidget(outward_);
    form_->addRow(txt("ui.feature.thickness"), row);
    connect(thickness_->widget(), &QLineEdit::textEdited, this, &ShellPanel::changed);
    connect(outward_, &QToolButton::toggled, this, &ShellPanel::changed);
}

void ShellPanel::startNew(const std::optional<std::string>&) {
    editing_.reset();
    title_->setText(baseTitle_);
    faces_.clear();
    thickness_->widget()->setText(plainNumber(2 / expr::lengthFactor(api_variables::of(model_.session()).units().length)));
    outward_->setChecked(false);
    banner_->hide();
    changed();
}

void ShellPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::Shell) return;
    editing_ = featureId;
    const Json& def = f->pattern()->def();
    faces_.clear();
    for (const auto& x : def["faces"]) faces_.push_back(x);
    title_->setText(QString::fromStdString(f->name()));
    thickness_->widget()->setText(displayExpr(def["thickness"].get<std::string>(), d->lengthUnit()));
    outward_->setChecked(def.value("outward", false));
    banner_->hide();
    changed();
}

void ShellPanel::setFaces(const std::vector<std::string>& faces) {
    faces_ = faces;
    changed();
}

void ShellPanel::toggleFace(const std::string& name) {
    auto it = std::find(faces_.begin(), faces_.end(), name);
    if (it == faces_.end()) faces_.push_back(name);
    else faces_.erase(it);
    changed();
}

bool ShellPanel::pick(const PickTarget& t) {
    if (t.kind != PickTarget::Kind::Face) return false;
    toggleFace(t.name);
    return true;
}

std::vector<PickTarget> ShellPanel::selectedTargets() const {
    std::vector<PickTarget> out;
    for (const auto& f : faces_) out.push_back({PickTarget::Kind::Face, {}, f});
    return out;
}

void ShellPanel::updateLabels() {
    std::vector<SelectionItem> items;
    for (const auto& f : faces_) items.push_back({topoCaption(model_.session(), f, false, selectionState()), {{PickTarget::Kind::Face, {}, f}}, {}});
    facesLabel_->setSelection(std::move(items));
    showExprState(thickness_, expr::LENGTH);
}

Json ShellPanel::definition() const {
    const auto d = model_.doc();
    Json def = {{"type", "shell"}, {"faces", faces_}, {"thickness", thickness_->expression()}};
    if (outward_->isChecked()) def["outward"] = true;
    return def;
}

DraftPanel::DraftPanel(PanelModel& model, QWidget* parent)
    : FeaturePanel(model, txt("ui.common.draft"), parent, Profiles::Hidden), neutralSel_(model.session(), "plane") {
    setObjectName("draftPanel");
    neutralField_ = addSelectionField("draftNeutral", txt("ui.feature.neutralPlane"), txt("ui.feature.selectAPlane"), [this](int i) {
        if (neutralSel_.hasSet() && i < int(neutralSel_.picks().size())) neutralSel_.click(neutralSel_.picks()[size_t(i)], selectionState());
        else neutralSel_.clear();
    });
    bindParam(neutralField_->widget(), {"neutral"});
    facesField_ = addSelectionField("draftFaces", txt("ui.common.faces"), txt("ui.feature.selectFaces"), [this](int i) {
        if (i < int(faces_.size())) faces_.erase(faces_.begin() + i);
    });
    bindParam(facesField_->widget(), {"faces"});
    facesField_->setManyFormat(txt("ui.common.facesN"));
    for (auto* f : {neutralField_, facesField_}) f->setRequired(true), fields_.add(f);
    neutralItems_ = neutralField_->items();
    faceItems_ = facesField_->items();
    adjacent_ = new QPushButton(txt("ui.feature.selectAllAdjacentFaces"));
    adjacent_->setObjectName("draftAdjacent");
    form_->addRow(adjacent_);
    connect(adjacent_, &QPushButton::clicked, this, &DraftPanel::selectAdjacentFaces);
    auto* row = new QHBoxLayout;
    angle_ = newDimensionField("angle");
    angle_->widget()->setObjectName("draftAngle");
    reverse_ = new FlipButton("draftReverse", txt("ui.feature.flipPullDirection"));
    row->addWidget(dimRow(angle_->widget()), 1);
    row->addWidget(reverse_);
    form_->addRow(txt("ui.common.angle"), row);
    connect(angle_->widget(), &QLineEdit::textEdited, this, &DraftPanel::changed);
    connect(reverse_, &QToolButton::toggled, this, &DraftPanel::changed);
}

void DraftPanel::startNew(const std::optional<std::string>&) {
    editing_.reset();
    title_->setText(baseTitle_);
    neutralSel_.clear();
    neutralTargets_.clear();
    lastNeutral_ = false;
    faces_.clear();
    fields_.setActive(neutralField_);
    angle_->widget()->setText(plainNumber(3.0 * (std::numbers::pi / 180) / expr::angleFactor(api_variables::of(model_.session()).units().angle)));
    reverse_->setChecked(false);
    banner_->hide();
    changed();
}

void DraftPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::Draft) return;
    startNew(std::nullopt);
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    const Json& def = f->pattern()->def();
    for (const auto& x : def["faces"]) faces_.push_back(x);
    const Json& p = def["neutral"];
    const std::string name = p.contains("face") ? p["face"].get<std::string>() : p.contains("datum") ? p["datum"].get<std::string>() : p.value("feature", std::string());
    neutralSel_.setValue(p, p.contains("face") ? topoCaption(model_.session(), name, false, selectionState()) : objectCaption(model_.session(), name, CaptionStyle::List, selectionState()));
    angle_->widget()->setText(displayExpr(def["angle"].get<std::string>(), d->angleUnit()));
    reverse_->setChecked(def.value("reverse", false));
    fields_.setActive(facesField_);
    changed();
}

std::optional<PickTarget> DraftPanel::neutralTarget() const {
    if (!neutralSel_.hasValue() || !neutralSel_.aux().empty()) return std::nullopt;
    const Json& v = neutralSel_.value();
    if (v.contains("face")) return PickTarget{PickTarget::Kind::Face, {}, v["face"]};
    if (v.contains("datum")) return PickTarget{PickTarget::Kind::Plane, {}, v["datum"]};
    if (v.contains("feature")) return PickTarget{PickTarget::Kind::Plane, {}, v["feature"]};
    return std::nullopt;
}

std::vector<PickTarget::Kind> DraftPanel::fieldKinds() const {
    if (neutralField_->isActive()) return {};
    return {PickTarget::Kind::Plane, PickTarget::Kind::Face};
}

bool DraftPanel::pick(const PickTarget& t) {
    lastNeutral_ = false;
    const std::string ref = pickRef(t);
    if (t.kind == PickTarget::Kind::Plane && !neutralField_->isActive()) {
        neutralSel_.clear();
        neutralSel_.setValue(Json{{t.name.rfind("plane:", 0) == 0 ? "datum" : "feature", t.name}}, objectCaption(model_.session(), t.name, CaptionStyle::List, selectionState()));
        changed();
        return true;
    }
    if (neutralField_->isActive() && !ref.empty() && t.kind != PickTarget::Kind::Region) {
        const auto outcome = neutralSel_.click(ref, selectionState());
        if (outcome == SelectionField::Outcome::Rejected) {
            lastNeutral_ = true;
            return false;
        }
        neutralTargets_[ref] = t;
        lastNeutral_ = true;
        if (outcome == SelectionField::Outcome::Accepted) fields_.setActive(facesField_);
        changed();
        return true;
    }
    if (t.kind == PickTarget::Kind::Face) {
        auto it = std::find(faces_.begin(), faces_.end(), t.name);
        if (it == faces_.end()) faces_.push_back(t.name);
        else faces_.erase(it);
    } else {
        return false;
    }
    changed();
    return true;
}

void DraftPanel::selectAdjacentFaces() {
    if (!neutralSel_.hasValue() || !neutralSel_.aux().empty()) return;
    auto r = api_features::of(model_.session()).draftAdjacentFaces(definition()["neutral"], faces_, selectionState());
    if (!r) return;
    for (const auto& f : *r)
        if (std::find(faces_.begin(), faces_.end(), f) == faces_.end()) faces_.push_back(f);
    fields_.setActive(facesField_);
    changed();
}

FeaturePanel::PickOutcome DraftPanel::pickTree(const TreePick& p) {
    if (!p.target || p.target->kind != PickTarget::Kind::Plane) return PickOutcome::Refused;
    return pick(*p.target) ? PickOutcome::Taken : PickOutcome::Refused;
}

std::vector<PickTarget> DraftPanel::selectedTargets() const {
    std::vector<PickTarget> out;
    for (const auto& r : neutralSel_.picks())
        if (auto it = neutralTargets_.find(r); it != neutralTargets_.end()) out.push_back(it->second);
    if (neutralSel_.picks().empty())
        if (auto t = neutralTarget()) out.push_back(*t);
    for (const auto& f : faces_) out.push_back({PickTarget::Kind::Face, {}, f});
    return out;
}

void DraftPanel::updateLabels() {
    if (neutralWasPending_ && !neutralSel_.pending() && neutralSel_.hasValue()) fields_.setActive(facesField_);
    neutralWasPending_ = neutralSel_.pending();
    std::vector<SelectionItem> neutral;
    if (neutralSel_.hasSet()) {
        for (const auto& r : neutralSel_.picks()) {
            const auto t = neutralTargets_.find(r);
            const bool face = t != neutralTargets_.end() && t->second.kind == PickTarget::Kind::Face;
            SelectionItem it{face ? topoCaption(model_.session(), r, false, selectionState()) : objectCaption(model_.session(), r, CaptionStyle::List, selectionState()), {}, {}};
            if (t != neutralTargets_.end()) it.targets.push_back(t->second);
            neutral.push_back(std::move(it));
        }
    } else if (neutralSel_.hasValue()) {
        SelectionItem it{neutralSel_.label(), {}, {}};
        if (auto t = neutralTarget()) it.targets.push_back(*t);
        neutral.push_back(std::move(it));
    }
    QString neutralText;
    if (const auto* c = neutralSel_.current()) neutralText = candidateLabel(model_.session(), *c, selectionState()) + txt("ui.feature.waitsForYes");
    else if (neutralSel_.hasSet() && !neutralSel_.hint().isEmpty() && !neutralSel_.hasValue()) neutralText = neutralSel_.hint();
    neutralField_->setSelection(std::move(neutral), neutralText);
    std::vector<SelectionItem> items;
    for (const auto& f : faces_) items.push_back({topoCaption(model_.session(), f, false, selectionState()), {{PickTarget::Kind::Face, {}, f}}, {}});
    facesField_->setSelection(std::move(items));
    adjacent_->setEnabled(neutralSel_.hasValue() && neutralSel_.aux().empty());
    showExprState(angle_, expr::ANGLE);
}

Json DraftPanel::definition() const {
    const auto d = model_.doc();
    const Json neutral = neutralSel_.hasValue() ? neutralSel_.value() : Json(nullptr);
    Json def = {{"type", "draft"}, {"faces", faces_}, {"neutral", neutral}, {"angle", angle_->expression()}};
    if (reverse_->isChecked()) def["reverse"] = true;
    return def;
}

std::optional<LengthManipulatorSource::Axis> ShellPanel::manipulatorAxis() const {
    return dimManipulatorAxis(dimManipulatorArrow(model_.session(), definition(), editing_, "/thickness"));
}

std::optional<double> ShellPanel::manipulatorValueMm() const { return dimManipulatorValue(model_.session(), thickness_, false); }

QString ShellPanel::manipulatorText() const { return thickness_->widget()->text(); }

void ShellPanel::setFromManipulator(double v0, bool, double along) {
    dimManipulatorSet(model_.session(), thickness_, false, v0, along);
    changed();
}

void ShellPanel::restoreManipulator(const QString& text, bool) {
    thickness_->widget()->setText(text);
    changed();
}

}
