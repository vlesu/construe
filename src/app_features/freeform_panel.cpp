// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/freeform_panel.h"

#include "app_features/widgets.h"
#include "app_features/panel_model.h"
#include "app_widgets/captions.h"
#include "app_widgets/choice_box.h"
#include "app_widgets/icons.h"
#include "app_widgets/messages.h"
#include "api_features/features.h"
#include "api/core.h"
#include "api_freeform/freeform.h"
#include "api_variables/variables.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"
#include "api_freeform/forms.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace construe::app {

namespace {

constexpr double FREEFORM_DEFAULT_A = 120, FREEFORM_DEFAULT_B = 80, FREEFORM_DEFAULT_C = 40;
constexpr int FREEFORM_DEFAULT_DIVISIONS_X = 3, FREEFORM_DEFAULT_DIVISIONS_Y = 2, FREEFORM_DEFAULT_DIVISIONS_Z = 1;
constexpr double FREEFORM_DEFAULT_DEPTH = 20;
constexpr int FREEFORM_MAX_SYMMETRY = 3;
constexpr int FREEFORM_BINDINGS_MIN_H = 90;

bool isPlane(const PickTarget& t) { return t.kind == PickTarget::Kind::Plane || t.kind == PickTarget::Kind::Face; }

Json planeJson(const PickTarget& t) { return t.kind == PickTarget::Kind::Face ? Json{{"face", t.name}} : planeRefOf(t.name); }

QString bindingKindText(const std::string& kind) {
    if (kind == "surfacePoint") return txt("ui.freeform.kindSurfacePoint");
    if (kind == "edge") return txt("ui.freeform.kindEdge");
    if (kind == "flat") return txt("ui.freeform.kindFlat");
    return txt("ui.freeform.kindNode");
}

}

std::vector<FreeformBindingRow> freeformBindingRows(const api::Session& s, const std::string& form) {
    std::vector<FreeformBindingRow> out;
    const auto def = api_features::of(s).featureDefinition(form);
    if (!def || !def->contains("bindings") || !(*def)["bindings"].is_array()) return out;
    const auto st = api_freeform::of(s).freeformState(form);
    for (const auto& b : (*def)["bindings"]) {
        FreeformBindingRow r;
        r.id = b.value("id", std::string());
        const Json t = b.value("target", Json::object());
        QString support;
        if (t.contains("sketchPoint") || t.contains("sketchCurve")) {
            const Json& e = t.contains("sketchPoint") ? t["sketchPoint"] : t["sketchCurve"];
            support = objectCaption(s, e.value("sketch", std::string()) + ":" + e.value("entity", std::string()), CaptionStyle::List);
        } else if (t.contains("datum") || t.contains("feature") || t.contains("csys")) {
            const std::string ref = t.contains("datum") ? t["datum"].get<std::string>() : t.contains("feature") ? t["feature"].get<std::string>() : t["csys"].get<std::string>();
            support = objectCaption(s, ref, CaptionStyle::List);
        } else if (t.contains("face")) {
            support = topoCaption(s, t["face"].get<std::string>(), false);
        } else if (t.contains("edge")) {
            support = topoCaption(s, t["edge"].get<std::string>(), true);
        } else if (t.contains("vertex")) {
            support = txt("ui.feature.vertex");
        }
        r.lost = st && st->bindings.count(r.id) && st->bindings.at(r.id) == "lost";
        r.text = text("ui.freeform.bindingRow", {{"name", QString::fromStdString(b.value("name", r.id))},
                                                 {"kind", bindingKindText(b.value("kind", std::string("node")))},
                                                 {"support", support}});
        out.push_back(std::move(r));
    }
    return out;
}

FreeformPanel::FreeformPanel(PanelModel& model, QWidget* parent) : FeaturePanel(model, txt("ui.freeform.title"), parent, Profiles::Hidden) {
    setObjectName("freeformPanel");
    plane_ = addSelectionField("freeformPlane", txt("ui.freeform.plane"), txt("ui.freeform.selectPlane"), [this](int) { planePick_.reset(); });
    plane_->setRequired(true);
    fields_.add(plane_);
    auto dim = [&](ExprField*& f, const char* param, const char* name, const char* label) {
        f = newPlainDimensionField(param, expr::LENGTH);
        f->widget()->setObjectName(name);
        form_->addRow(txt(label), dimRow(f->widget()));
        connect(f->widget(), &QLineEdit::textEdited, this, &FreeformPanel::changed);
    };
    dim(a_, "a", "freeformA", "ui.freeform.length");
    dim(b_, "b", "freeformB", "ui.freeform.width");
    dim(c_, "c", "freeformC", "ui.freeform.height");
    auto count = [&](ExprField*& f, const char* name) {
        f = newNumberField(expr::DIMLESS);
        f->widget()->setObjectName(name);
        connect(f->widget(), &QLineEdit::textEdited, this, &FreeformPanel::changed);
    };
    count(nx_, "freeformNx");
    count(ny_, "freeformNy");
    count(nz_, "freeformNz");
    auto* counts = new QHBoxLayout;
    counts->setContentsMargins(0, 0, 0, 0);
    for (auto* f : {nx_, ny_, nz_}) counts->addWidget(f->widget(), 1);
    form_->addRow(txt("ui.freeform.divisions"), counts);
    bindParam(nx_->widget(), {"nx"});
    bindParam(ny_->widget(), {"ny"});
    bindParam(nz_->widget(), {"nz"});
    symmetry_ = addSelectionField("freeformSymmetry", txt("ui.freeform.symmetry"), txt("ui.freeform.selectSymmetry"), [this](int i) {
        if (i >= 0 && size_t(i) < symmetryPicks_.size()) symmetryPicks_.erase(symmetryPicks_.begin() + i);
    });
    fields_.add(symmetry_);
    bindParam(plane_->widget(), {"plane"});
    bindParam(symmetry_->widget(), {"symmetry"});
    form_->addRow(txt("ui.feature.operation"), buildOperationRow());
    addSectionOf("freeformSymmetry", "ui.panelSection.symmetry", {symmetry_->widget(), symmetry_->items()->widget()});
}

void FreeformPanel::startNew(const std::optional<std::string>&) {
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    planePick_.reset();
    symmetryPicks_.clear();
    const double f = expr::lengthFactor(api_variables::of(model_.session()).units().length);
    a_->widget()->setText(plainNumber(FREEFORM_DEFAULT_A / f));
    b_->widget()->setText(plainNumber(FREEFORM_DEFAULT_B / f));
    c_->widget()->setText(plainNumber(FREEFORM_DEFAULT_C / f));
    nx_->widget()->setText(QString::number(FREEFORM_DEFAULT_DIVISIONS_X));
    ny_->widget()->setText(QString::number(FREEFORM_DEFAULT_DIVISIONS_Y));
    nz_->widget()->setText(QString::number(FREEFORM_DEFAULT_DIVISIONS_Z));
    defaultOperation();
    fields_.setActive(plane_);
    changed();
}

void FreeformPanel::startEdit(const std::string&) { startNew(std::nullopt); }

std::optional<double> FreeformPanel::valueOf(const ExprField* f, bool length) const {
    auto q = api_variables::of(model_.session()).checkExpression(f->expression(), length ? expr::LENGTH : expr::DIMLESS);
    if (!q) return std::nullopt;
    return q->value;
}

bool FreeformPanel::canAccept() const {
    if (!planePick_) return false;
    for (const auto* f : {a_, b_, c_})
        if (const auto v = valueOf(f, true); !v || *v <= 0) return false;
    for (const auto* f : {nx_, ny_, nz_})
        if (const auto v = valueOf(f, false); !v || *v < 1) return false;
    return true;
}

Json FreeformPanel::definition() const {
    Json def = {{"type", "freeform"}, {"plane", planePick_ ? planePick_->json : Json(nullptr)}};
    for (const auto& [k, f] : {std::pair{"a", a_}, std::pair{"b", b_}, std::pair{"c", c_}}) def[k] = valueOf(f, true).value_or(0);
    for (const auto& [k, f] : {std::pair{"nx", nx_}, std::pair{"ny", ny_}, std::pair{"nz", nz_}})
        def[k] = int(std::lround(valueOf(f, false).value_or(0)));
    if (!symmetryPicks_.empty()) {
        Json s = Json::array();
        for (const auto& p : symmetryPicks_) s.push_back(p.json);
        def["symmetry"] = s;
    }
    def["operation"] = operation();
    return def;
}

bool FreeformPanel::pick(const PickTarget& t) {
    if (!isPlane(t)) return false;
    if (fields_.active() == symmetry_) {
        if (t.kind != PickTarget::Kind::Plane) return false;
        const auto same = std::find_if(symmetryPicks_.begin(), symmetryPicks_.end(), [&](const Pick& p) { return p.target == t; });
        if (same != symmetryPicks_.end()) symmetryPicks_.erase(same);
        else if (int(symmetryPicks_.size()) < FREEFORM_MAX_SYMMETRY) symmetryPicks_.push_back({planeJson(t), t});
        else return false;
    } else {
        planePick_ = Pick{planeJson(t), t};
        fields_.setActive(symmetry_);
    }
    changed();
    return true;
}

FeaturePanel::PickOutcome FreeformPanel::pickTree(const TreePick& p) {
    if (p.target) return pick(*p.target) ? PickOutcome::Taken : PickOutcome::Refused;
    return PickOutcome::Refused;
}

QString FreeformPanel::needed() const {
    if (!planePick_ || fields_.active() == plane_) return txt("ui.freeform.needPlane");
    return txt("ui.freeform.needSymmetry");
}

std::vector<PickTarget> FreeformPanel::selectedTargets() const {
    std::vector<PickTarget> out;
    if (planePick_) out.push_back(planePick_->target);
    for (const auto& p : symmetryPicks_) out.push_back(p.target);
    return out;
}

std::vector<PickTarget::Kind> FreeformPanel::fieldKinds() const {
    if (fields_.active() == symmetry_) return {PickTarget::Kind::Plane};
    return {PickTarget::Kind::Plane, PickTarget::Kind::Face};
}

void FreeformPanel::updateLabels() {
    auto item = [&](const Pick& p) {
        const PickTarget& t = p.target;
        const QString label = t.kind == PickTarget::Kind::Face ? topoCaption(model_.session(), t.name, false, selectionState())
                                                               : objectCaption(model_.session(), t.name, CaptionStyle::List, selectionState());
        return SelectionItem{label, {t}, {}};
    };
    std::vector<SelectionItem> plane;
    if (planePick_) plane.push_back(item(*planePick_));
    plane_->setSelection(plane);
    std::vector<SelectionItem> sym;
    for (const auto& p : symmetryPicks_) sym.push_back(item(p));
    symmetry_->setSelection(sym);
    for (auto* f : {a_, b_, c_}) showExprState(f, expr::LENGTH);
    for (auto* f : {nx_, ny_, nz_}) showExprState(f, expr::DIMLESS);
}

FreeformEditPanel::FreeformEditPanel(const api::Session& session, QWidget* parent) : CommandPanel(parent), session_(session) {
    setObjectName("freeformEditPanel");
    auto* v = new QVBoxLayout(this);
    header_ = app_widgets::createPanelHeader(txt("ui.freeform.title"), PanelHeader::CommandButtons{"freeformDone", "cancelButton"});
    header_->okButton()->setToolTip(txt("ui.freeform.done"));
    header_->cancelButton()->hide();
    setAcceptButton(header_->okButton(), txt("ui.freeform.done"));
    v->addWidget(header_->widget());
    auto* body = new QWidget;
    body->setObjectName("panelBody");
    auto* col = new QVBoxLayout(body);
    col->setContentsMargins(0, 0, 0, 0);
    form_ = new PanelForm;
    col->addLayout(form_);
    col->addStretch(1);
    v->addWidget(new PanelScroll(body), 1);
    selection_ = new QLabel;
    selection_->setObjectName("freeformSelection");
    selection_->setWordWrap(true);
    selection_->setTextFormat(Qt::PlainText);
    form_->addRow(selection_);
    depth_ = makeExprField();
    depth_->widget()->setObjectName("freeformDepth");
    depth_->setChecker(&session_, expr::LENGTH);
    form_->addRow(txt("ui.freeform.depth"), depth_->widget());
    auto* cells = new QHBoxLayout;
    addCell_ = new QPushButton(txt("ui.freeform.addCell"));
    addCell_->setObjectName("freeformAddCell");
    removeCell_ = new QPushButton(txt("ui.freeform.removeCell"));
    removeCell_->setObjectName("freeformRemoveCell");
    cells->addWidget(addCell_);
    cells->addWidget(removeCell_);
    form_->addRow(cells);
    crease_ = new QPushButton(txt("ui.freeform.crease"));
    crease_->setObjectName("freeformCrease");
    crease_->setToolTip(txt("ui.freeform.creaseTip"));
    form_->addRow(crease_);

    PanelSection* bindingsSection = form_->addSection("freeformBindings", txt("ui.freeform.bindings"));
    QFormLayout* bform = bindingsSection->form();
    kind_ = new ChoiceBox({{"node", txt("ui.freeform.kindNode"), "freeformKindNode"},
                           {"surfacePoint", txt("ui.freeform.kindSurfacePoint"), "freeformKindSurfacePoint"},
                           {"edge", txt("ui.freeform.kindEdge"), "freeformKindEdge"},
                           {"flat", txt("ui.freeform.kindFlat"), "freeformKindFlat"}});
    kind_->setObjectName("freeformBindKind");
    bform->addRow(txt("ui.freeform.kind"), kind_);
    targetField_ = makeSelectionFieldWidget("freeformTarget", txt("ui.freeform.selectTarget"), this);
    targetField_->addTo(bform, txt("ui.freeform.target"));
    fold_ = new QCheckBox(txt("ui.freeform.fold"));
    fold_->setObjectName("freeformFold");
    bform->addRow(fold_);
    bind_ = new QPushButton(txt("ui.freeform.bind"));
    bind_->setObjectName("freeformBind");
    bform->addRow(bind_);
    bindings_ = new QListWidget;
    bindings_->setObjectName("freeformBindings");
    bindings_->setMinimumHeight(FREEFORM_BINDINGS_MIN_H);
    bform->addRow(bindings_);
    auto* rows = new QHBoxLayout;
    reassign_ = new QPushButton(txt("ui.freeform.reassign"));
    reassign_->setObjectName("freeformReassign");
    unbind_ = new QPushButton(txt("ui.common.delete"));
    unbind_->setObjectName("freeformUnbind");
    rows->addWidget(reassign_);
    rows->addWidget(unbind_);
    bform->addRow(rows);

    header_->onAccepted(this, [this] { doneRequested(); });
    connect(addCell_, &QPushButton::clicked, this, &FreeformEditPanel::addCellRequested);
    connect(removeCell_, &QPushButton::clicked, this, &FreeformEditPanel::removeCellRequested);
    connect(crease_, &QPushButton::clicked, this, &FreeformEditPanel::creaseRequested);
    connect(bind_, &QPushButton::clicked, this, &FreeformEditPanel::bindRequested);
    connect(reassign_, &QPushButton::clicked, this, &FreeformEditPanel::reassignRequested);
    connect(unbind_, &QPushButton::clicked, this, &FreeformEditPanel::unbindRequested);
    connect(kind_, &ChoiceBox::chosen, this, [this] { sync(); });
    connect(depth_->widget(), &QLineEdit::textChanged, this, [this] { sync(); });
    connect(bindings_, &QListWidget::currentRowChanged, this, [this] { sync(); });
    clear();
}

void FreeformEditPanel::open(const std::string& feature, const QString& name) {
    form_->collapseSections();
    clear();
    form_->captureSectionDefaults(false);
    form_->endOpening();
    feature_ = feature;
    header_->title()->setText(name);
    sync();
}

void FreeformEditPanel::clear() {
    feature_.clear();
    nodes_.clear();
    side_.reset();
    face_ = {};
    target_.reset();
    targetPick_ = {};
    bindings_->clear();
    kind_->setCurrent("node");
    fold_->setChecked(false);
    const double f = expr::lengthFactor(api_variables::of(session_).units().length);
    depth_->widget()->setText(plainNumber(FREEFORM_DEFAULT_DEPTH / f));
    targetField_->setSelection({});
    sync();
}

void FreeformEditPanel::left() {
    CommandPanel::left();
}

void FreeformEditPanel::setNodes(std::vector<std::string> nodes) {
    nodes_ = std::move(nodes);
    sync();
}

void FreeformEditPanel::setSide(std::optional<FreeformSidePick> side, const PickTarget& face) {
    side_ = std::move(side);
    face_ = side_ ? face : PickTarget{};
    sync();
}

void FreeformEditPanel::setTarget(std::optional<Json> target, const PickTarget& t, const QString& caption) {
    target_ = std::move(target);
    targetPick_ = target_ ? t : PickTarget{};
    std::vector<SelectionItem> items;
    if (target_) items.push_back({caption, {t}, {}});
    targetField_->setSelection(items);
    sync();
}

void FreeformEditPanel::setBindings(const std::vector<FreeformBindingRow>& rows) {
    const auto keep = selectedBinding();
    const QSignalBlocker block(bindings_);
    bindings_->clear();
    for (const auto& r : rows) {
        auto* it = new QListWidgetItem(r.text, bindings_);
        it->setData(Qt::UserRole, QString::fromStdString(r.id));
        if (r.lost) {
            it->setIcon(featureIcon("freeform", {}, FeatureIconLook::Warning));
            it->setToolTip(txt("ui.freeform.supportLost"));
        }
    }
    if (keep) selectBinding(*keep);
    sync();
}

void FreeformEditPanel::selectBinding(const std::string& id) {
    for (int i = 0; i < bindings_->count(); ++i)
        if (bindings_->item(i)->data(Qt::UserRole).toString().toStdString() == id) bindings_->setCurrentRow(i);
    sync();
}

std::optional<std::string> FreeformEditPanel::selectedBinding() const {
    const QListWidgetItem* it = bindings_->currentItem();
    if (!it) return std::nullopt;
    return it->data(Qt::UserRole).toString().toStdString();
}

QString FreeformEditPanel::kind() const { return kind_->current(); }

std::optional<double> FreeformEditPanel::depthMm() const {
    auto q = api_variables::of(session_).checkExpression(depth_->expression(), expr::LENGTH);
    if (!q || q->value <= 0) return std::nullopt;
    return q->value;
}

bool FreeformEditPanel::canBind() const {
    if (!target_) return false;
    const QString k = kind();
    if (k == "node") return nodes_.size() == 1;
    if (k == "edge") return nodes_.size() >= 2;
    if (k == "flat") return nodes_.size() >= 3;
    return side_.has_value();
}

QString FreeformEditPanel::prompt() const {
    if (feature_.empty()) return {};
    const QString k = kind();
    if (k == "surfacePoint" && !side_) return txt("ui.freeform.needSurfacePoint");
    if (k != "surfacePoint" && nodes_.empty()) return txt("ui.freeform.needNodes");
    if (!target_) return txt("ui.freeform.needTarget");
    return txt("ui.freeform.wait");
}

std::vector<PickTarget> FreeformEditPanel::selectedTargets() const {
    std::vector<PickTarget> out;
    if (side_ && face_.kind != PickTarget::Kind::None) out.push_back(face_);
    if (target_ && targetPick_.kind != PickTarget::Kind::None) out.push_back(targetPick_);
    return out;
}

void FreeformEditPanel::sync() {
    QStringList parts;
    if (!nodes_.empty()) {
        QStringList ns;
        for (const auto& n : nodes_) ns << QString::fromStdString(n);
        parts << text("ui.freeform.selectedNodes", {{"nodes", ns.join(", ")}});
    }
    if (side_) parts << text("ui.freeform.selectedSide", {{"side", QString::fromStdString(side_->side)}});
    selection_->setText(parts.isEmpty() ? txt("ui.freeform.nothingSelected") : parts.join("\n"));
    addCell_->setEnabled(side_.has_value() && depthMm().has_value());
    removeCell_->setEnabled(side_.has_value());
    crease_->setEnabled(nodes_.size() == 2);
    fold_->setEnabled(kind() == "flat");
    bind_->setEnabled(canBind());
    reassign_->setEnabled(selectedBinding().has_value() && target_.has_value());
    unbind_->setEnabled(selectedBinding().has_value());
    emit selectionChanged();
}

}
