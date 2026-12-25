// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_panel.h"

#include <QApplication>
#include <QEvent>
#include <QPointer>
#include "app_features/widgets.h"
#include "app_widgets/icons.h"

#include <QStandardItemModel>

#include "app_features/panel_model.h"
#include "app_widgets/choice_box.h"
#include "app_widgets/messages.h"
#include "app_widgets/popup_box.h"
#include "app_widgets/theme.h"
#include "api_features/features.h"
#include "api_sketch/sketch.h"
#include "api/name_bases.h"
#include "api_assembly/assembly_state.h"
#include "api/core.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"
#include "sketch/data.h"

#include <QHBoxLayout>

#include <algorithm>
#include <map>
#include <numbers>
#include <QRegularExpression>
#include <QVBoxLayout>

namespace construe::app {

bool isContextObject(const PickTarget& t) {
    if (t.kind != PickTarget::Kind::Face && t.kind != PickTarget::Kind::Edge && t.kind != PickTarget::Kind::Vertex) return false;
    return t.body.find('/') != std::string::npos || t.name.find('/') != std::string::npos;
}

PanelPreselection panelPreselection(const std::vector<PickTarget>& pre, const FeaturePanel& panel, bool partInContext) {
    PanelPreselection r;
    for (const auto& t : pre)
        if (partInContext && isContextObject(t) && !panel.takesContextPick(t)) r.contextDropped = true;
        else r.taken.push_back(t);
    return r;
}

void FeaturePanel::removeProfileItem(int i) {
    if (regions_ && i < int(regions_->size())) {
        regions_->erase(regions_->begin() + i);
        if (regions_->empty()) sketch_.clear(), regions_.reset();
    } else {
        sketch_.clear();
        regions_.reset();
    }
}

SelectionFieldWidget* FeaturePanel::addSelectionField(const QString& name, const QString& label, const QString& prompt,
                                                     std::function<void(int)> onRemove) {
    auto* field = makeSelectionFieldWidget(name, prompt, this);
    field->addTo(form_, label);
    field->onRemoved(this, [this, onRemove](int i) {
        onRemove(i);
        changed();
    });
    return field;
}

void FeaturePanel::retranslateTitle(const QString& from, const QString& to) {
    if (const QString t = translatedText(baseTitle_, from, to); !t.isEmpty()) baseTitle_ = t;
}

FeaturePanel::FeaturePanel(PanelModel& model, const QString& title, QWidget* parent, Profiles profiles)
    : CommandPanel(parent), model_(model), baseTitle_(title) {
    auto* v = new QVBoxLayout(this);
    auto* head = app_widgets::createPanelHeader(title, PanelHeader::CommandButtons{"okButton", "cancelButton"});
    header_ = head;
    title_ = head->title();
    ok_ = head->okButton();
    setAcceptButton(ok_);
    cancel_ = head->cancelButton();
    v->addWidget(head->widget());
    banner_ = new QLabel;
    banner_->setObjectName("previewBanner");
    banner_->setWordWrap(true);
    banner_->hide();
    banner_->setAttribute(Qt::WA_Hover, true);
    banner_->installEventFilter(this);
    v->addWidget(banner_);
    auto* body = new QWidget;
    body->setObjectName("panelBody");
    auto* bodyCol = new QVBoxLayout(body);
    bodyCol->setContentsMargins(0, 0, 0, 0);
    form_ = new PanelForm;
    profiles_ = makeSelectionFieldWidget("profiles", txt("ui.feature.selectASketch"), this);
    profiles_->setManyFormat(txt("ui.feature.profilesN"));
    profiles_->addTo(form_, txt("ui.feature.profiles"));
    if (profiles == Profiles::Hidden) {
        profiles_->widget()->hide();
        form_->labelForField(profiles_->widget())->hide();
    }
    profileItems_ = profiles_->items();
    profiles_->onRemoved(this, [this](int i) {
        removeProfileItem(i);
        changed();
    });
    bodyCol->addLayout(form_);
    bodyCol->addStretch(1);
    scroll_ = new PanelScroll(body);
    v->addWidget(scroll_, 1);
    ops_ = new ChoiceBox({{"add", txt("ui.feature.add"), "op_add"}, {"cut", txt("ui.feature.cut"), "op_cut"}}, this);
    ops_->setObjectName("op");
    ops_->hide();

    previewTimer_.setSingleShot(true);
    previewTimer_.setInterval(PREVIEW_DEBOUNCE_MS);
    connect(&previewTimer_, &QTimer::timeout, this, &FeaturePanel::previewRequested);
    head->onAccepted(this, [this] { if (canAccept()) emit accepted(); });
    head->onCancelled(this, [this] { cancelled(); });
    connect(ops_, &ChoiceBox::chosen, this, &FeaturePanel::changed);
}

std::string FeaturePanel::operation() const {
    const std::string op = ops_->current().toStdString();
    return op == "cut" && outside_ && outside_->isChecked() ? "intersect" : op;
}

void FeaturePanel::setOperation(const std::string& op) {
    const std::string shown = op == "new" ? "add" : op == "intersect" ? "cut" : op;
    ops_->setCurrent(QString::fromStdString(shown));
    if (outside_) {
        outside_->setChecked(op == "intersect");
        outside_->setEnabled(shown == "cut");
    }
}

void FeaturePanel::defaultOperation() {
    setOperation("add");
}

QLayout* FeaturePanel::buildOperationRow() {
    auto* col = new QVBoxLayout;
    col->addWidget(ops_);
    ops_->show();
    outside_ = new QCheckBox(txt("ui.feature.cutOutsideTheContour"), this);
    outside_->setObjectName("op_outside");
    outside_->setEnabled(false);
    col->addWidget(outside_);
    connect(ops_, &ChoiceBox::chosen, this, [this] { outside_->setEnabled(operation() == "cut" || operation() == "intersect"); });
    connect(outside_, &QCheckBox::toggled, this, &FeaturePanel::changed);
    return col;
}

bool FeaturePanel::assemblyMode() const { return model_.doc()->active().isAssembly(); }

PanelSection* FeaturePanel::addSectionOf(const QString& name, const char* titleKey, std::initializer_list<QWidget*> rows,
                                         PanelSection* in) {
    auto* s = form_->addSection(name, txt(titleKey), in);
    form_->moveToSection(s, rows);
    return s;
}

void FeaturePanel::buildTargetsRow() {
    targets_ = new CheckList("asmTargets", this);
    targets_->setToolTip(txt("ui.feature.checkedInstancesNothingCheckedAll"));
    targets_->setMaximumHeight(TARGETS_LIST_MAX_H);
    form_->addRow(txt("ui.feature.instances"), targets_);
    connect(targets_, &CheckList::changed, this, &FeaturePanel::changed);
    form_->setRowVisible(targets_, false);
}

void FeaturePanel::loadTargets(const std::vector<std::string>& selected) {
    if (!targets_) return;
    targets_->clear();
    const auto d = model_.doc();
    const bool on = d->active().isAssembly();
    form_->setRowVisible(targets_, on);
    if (!on) return;
    std::vector<CheckList::Item> items;
    for (const auto& in : d->active().instances())
        items.push_back({QString::fromStdString(in.id()), QString::fromStdString(in.name()),
                         std::find(selected.begin(), selected.end(), in.id()) != selected.end()});
    if (const auto a = api_assembly::of(model_.session()).assembly()) {
        std::map<std::string, int> order;
        for (const auto& e : a->instances) {
            if (e.frame.empty()) continue;
            const auto fr = d->active().find(e.frame);
            const int n = ++order[e.frame];
            items.push_back({QString::fromStdString(e.path),
                             QString::fromStdString((fr ? fr->name() : e.frame) + " / " + e.name + " (" + std::to_string(n) + ")"),
                             std::find(selected.begin(), selected.end(), e.path) != selected.end()});
        }
    }
    targets_->setItems(items);
}

std::vector<std::string> FeaturePanel::targets() const {
    std::vector<std::string> out;
    if (!targets_ || !assemblyMode()) return out;
    return targets_->checkedIds();
}

QString FeaturePanel::needed() const {
    return wantsBaseSketch() ? text("ui.status.needSketchOrBase") : prompt();
}

QString FeaturePanel::prompt() const { return text("ui.wait.feature"); }

void FeaturePanel::toggleRegion(const std::string& sketchId, const std::string& regionId) {
    if (sketchId != sketch_ || !regions_) {
        const bool other = sketchId != sketch_;
        sketch_ = sketchId;
        regions_ = std::vector<std::string>{regionId};
        if (other) profileSketchChanged();
    } else if (auto it = std::find(regions_->begin(), regions_->end(), regionId); it != regions_->end()) {
        regions_->erase(it);
    } else {
        regions_->push_back(regionId);
    }
    changed();
}

bool FeaturePanel::pickProfileSketch(const PickTarget& t) {
    if (t.kind != PickTarget::Kind::SketchEntity) return false;
    const auto d = model_.doc();
    const auto f = d->active().find(t.body);
    if (!f || !f->sketchData()) return false;
    const auto& es = f->sketchData()->entities;
    const auto e = std::find_if(es.begin(), es.end(), [&](const auto& x) { return x.id == t.name; });
    if (e == es.end() || e->type == sketch::EntityType::Point) return false;
    if (t.body == sketch_ && !regions_) {
        sketch_.clear();
        regions_.reset();
        profileSketchChanged();
        changed();
        return true;
    }
    setSketch(t.body);
    return true;
}

Json FeaturePanel::profilesJson() const {
    if (!regions_) return "all";
    std::vector<std::string> ids = *regions_;
    std::sort(ids.begin(), ids.end());
    return ids;
}

void FeaturePanel::loadProfiles(const doc::Profiles& p) {
    if (p.all()) regions_.reset();
    else regions_ = p.regions();
}

void FeaturePanel::setSketch(const std::string& sketchId) {
    regions_.reset();
    sketch_ = sketchId;
    changed();
}

void FeaturePanel::changed() {
    refreshLabels();
    connectEnter();
    {
        const Json d = definition();
        const std::string type = d.contains("type") && d["type"].is_string() ? d["type"].get<std::string>() : std::string();
        const bool helix = d.contains("path") && d["path"].is_object() && d["path"].value("helix", false);
        const std::string mode = helix                                      ? std::string("helix")
                                 : d.contains("mode") && d["mode"].is_string() ? d["mode"].get<std::string>()
                                 : d.contains("hem")                           ? std::string("hem")
                                 : d.contains("jog")                           ? std::string("jog")
                                                                               : std::string();
        header_->setIcon(featureIcon(type, mode));
        updateOperationTitle(d);
    }
    if (canAccept()) previewTimer_.start();
}

void FeaturePanel::updateOperationTitle(const Json& d) {
    if (editing_ || assemblyMode()) return;
    const std::string cut = api::featureCutBaseKey(d);
    if (cut.empty()) return;
    title_->setText(api::featureNameBaseKey(d) == cut ? text("name." + cut) : baseTitle_);
}

void FeaturePanel::refreshLabels() {
    updateLabels();
    updateAccept();
}

void FeaturePanel::updateAccept() {
    refreshAccept();
    if (selectionPending()) ok_->setToolTip(text("ui.sel.okWait"));
}

void FeaturePanel::connectEnter() {
    header_->acceptOnEnter(this, [this] { return canAccept(); });
}

void FeaturePanel::focusFirst() {
    if (!isVisible()) return;
    if (layout()) layout()->activate();
    for (auto* w : findChildren<QLabel*>()) {
        auto* f = selectionFieldWidgetOf(w);
        if (!f) continue;
        if (f->widget()->isVisibleTo(this) && f->isRequired() && f->count() == 0) {
            if (QWidget* fw = focusWidget(); fw && isAncestorOf(fw)) setFocus(Qt::OtherFocusReason);
            return;
        }
    }
    ExprField* first = nullptr;
    QPoint firstAt;
    for (auto* w : findChildren<QLineEdit*>()) {
        auto* e = exprFieldOf(w);
        if (!e) continue;
        if (!e->widget()->isVisibleTo(this) || !e->widget()->isEnabled() || e->widget()->isReadOnly()) continue;
        const QPoint at = e->widget()->mapTo(this, QPoint(0, 0));
        if (!first || at.y() < firstAt.y() || (at.y() == firstAt.y() && at.x() < firstAt.x())) first = e, firstAt = at;
    }
    if (!first) return;
    first->widget()->setFocus(Qt::OtherFocusReason);
    first->widget()->selectAll();
}

api::StateRef FeaturePanel::selectionState() const {
    if (!editing_) return api::StateRef::final();
    const auto d = model_.doc();
    const int i = d->active().indexOf(*editing_);
    if (i <= 0) return api::StateRef::initial();
    return api::StateRef::after(d->active().features()[size_t(i - 1)]->id());
}

void FeaturePanel::updateLabels() {
    const auto d = model_.doc();
    std::vector<SelectionItem> items;
    if (!sketch_.empty()) {
        const auto f = d->active().find(sketch_);
        const QString sk = QString::fromStdString(f ? f->name() : sketch_);
        if (!regions_) {
            items.push_back({sk + txt("ui.feature.wholeSketch"), {}, sketch_});
        } else {
            std::vector<std::string> all;
            if (auto st = api_sketch::of(model_.session()).sketchState(sketch_))
                for (const auto& r : st->result.profiles.regions) all.push_back(r.regionId);
            std::sort(all.begin(), all.end());
            for (const auto& id : *regions_) {
                const auto it = std::find(all.begin(), all.end(), id);
                items.push_back({it != all.end() ? QString(txt("ui.feature.regionNN")).arg(int(it - all.begin()) + 1).arg(sk) : QString::fromStdString(id),
                                 {{PickTarget::Kind::Region, sketch_, id}}, {}});
            }
        }
    }
    profileLabels_ = items;
    profiles_->setPrompt(txt(sketch_.empty() ? "ui.feature.selectASketch" : "ui.feature.selectAProfile"));
    profiles_->setSelection(std::move(items));
    if (profiles_->widget()->isHidden()) profileItems_->setItems(std::vector<SelectionItem>{});
}

ExprField* FeaturePanel::newExprField(std::optional<expr::Dim> dim) {
    auto* f = makeExprField();
    f->setChecker(&model_.session(), dim);
    return f;
}

namespace {

void setAngularTolerance(DimensionField* d, bool angular) {
    if (!d) return;
    d->setAngular(angular);
    if (auto* t = d->toleranceEdit()) t->setAngleClassAllowed(angular);
}

}

ExprField* FeaturePanel::newDimensionField(const std::string& param, std::optional<expr::Dim> dim) {
    ExprField* f = newExprField(dim);
    setAngularTolerance(wrapDimension(param, f->widget()), dim && *dim == expr::ANGLE);
    return f;
}

ExprField* FeaturePanel::newPlainDimensionField(const std::string& param, std::optional<expr::Dim> dim) {
    ExprField* f = newExprField(dim);
    wrapDimension(param, f->widget(), DimensionField::Tolerance::Without);
    return f;
}

DimensionField* FeaturePanel::wrapDimension(const std::string& param, QWidget* value, DimensionField::Tolerance tolerance) {
    auto* d = app_widgets::createDimensionField(param, value, tolerance);
    dims_.push_back(d);
    d->onAcceptRequested(this, [this] {
        if (canAccept()) emit accepted();
    });
    return d;
}

QWidget* FeaturePanel::dimRow(QWidget* value) {
    if (auto* d = DimensionField::of(value)) return d->widget();
    return value;
}

ExprField* FeaturePanel::newNumberField(std::optional<expr::Dim> dim) {
    ExprField* f = newExprField(dim);
    markNotDimension(f->widget());
    return f;
}

namespace {

bool pathPresent(const Json& def, const std::string& path) {
    const Json* j = &def;
    size_t pos = 0;
    while (pos <= path.size()) {
        const size_t dot = path.find('.', pos);
        const std::string key = path.substr(pos, dot == std::string::npos ? std::string::npos : dot - pos);
        if (j->is_object()) {
            if (!j->contains(key)) return false;
            j = &(*j)[key];
        } else if (j->is_array() && !key.empty() && key.find_first_not_of("0123456789") == std::string::npos) {
            const size_t i = std::stoul(key);
            if (i >= j->size()) return false;
            j = &(*j)[i];
        } else {
            return false;
        }
        if (dot == std::string::npos) break;
        pos = dot + 1;
    }
    return true;
}

}

void FeaturePanel::loadTolerances(const Json& def) {
    const Json* tols = def.is_object() && def.contains("tolerances") ? &def["tolerances"] : nullptr;
    for (auto* d : dims_)
        if (!d->param().empty()) d->setTolerance(tols && tols->contains(d->param()) ? &(*tols)[d->param()] : nullptr);
}

void FeaturePanel::beginNew(const std::optional<std::string>& sketch) {
    markPreviewFields({});
    loadTolerances(Json::object());
    form_->collapseSections();
    startNew(sketch);
    form_->captureSectionDefaults();
    afterBegin();
}

FeaturePanel::Carry FeaturePanel::carry() const { return {editing_, title_->text(), sketch_, regions_, operation()}; }

void FeaturePanel::adopt(const Carry& c) {
    beginNew(c.sketch.empty() ? std::nullopt : std::optional<std::string>(c.sketch));
    editing_ = c.editing;
    if (c.editing) title_->setText(c.title);
    if (!c.sketch.empty()) regions_ = c.regions;
    if (!c.operation.empty()) setOperation(c.operation);
    changed();
}

void FeaturePanel::afterBegin() {
    untouchFields();
    refreshLabels();
    form_->endOpening();
    connectEnter();
    QTimer::singleShot(0, this, [this, before = QPointer<QWidget>(QApplication::focusWidget())] {
        QWidget* now = QApplication::focusWidget();
        if (now && now != before && isAncestorOf(now)) return;
        focusFirst();
    });
}

void FeaturePanel::beginEdit(const std::string& featureId) {
    markPreviewFields({});
    form_->collapseSections();
    form_->captureSectionDefaults(false);
    startEdit(featureId);
    auto def = api_features::of(model_.session()).featureDefinition(featureId);
    loadTolerances(def ? *def : Json::object());
    afterBegin();
}

Json FeaturePanel::fullDefinition() const {
    Json def = definition();
    Json tols = Json::object();
    for (auto* d : dims_) {
        if (d->param().empty() || tols.contains(d->param())) continue;
        if (!pathPresent(def, d->param()) && !d->widget()->property("construeStoredAlways").toBool()) continue;
        if (auto t = d->tolerance()) tols[d->param()] = *t;
    }
    if (!tols.empty()) {
        Json& t = def["tolerances"];
        if (!t.is_object()) t = Json::object();
        for (auto& [k, v] : tols.items()) t[k] = v;
    }
    return def;
}

bool FeaturePanel::tolerancesValid() const {
    return std::all_of(dims_.begin(), dims_.end(), [](const DimensionField* d) { return d->toleranceValid(); });
}

QString FeaturePanel::toleranceError() const {
    for (const auto* d : dims_)
        if (!d->toleranceValid()) return d->toleranceError();
    return {};
}

void FeaturePanel::showExprState(ExprField* field, std::optional<expr::Dim> dim) {
    field->setDim(dim);
    field->refresh();
    if (auto* d = DimensionField::of(field->widget()); d && dim) setAngularTolerance(d, *dim == expr::ANGLE);
}

std::optional<std::string> errorParamPath(const Error& e) {
    if (!e.path) return std::nullopt;
    const std::string& p = *e.path;
    const std::string key = "/features/";
    const size_t at = p.rfind(key);
    if (at == std::string::npos) return std::nullopt;
    size_t i = at + key.size();
    const size_t idxEnd = p.find('/', i);
    if (idxEnd == std::string::npos || idxEnd == i || p.substr(i, idxEnd - i).find_first_not_of("0123456789") != std::string::npos)
        return std::nullopt;
    std::string out;
    for (i = idxEnd + 1; i <= p.size(); ++i) {
        const size_t next = p.find('/', i);
        std::string tok = p.substr(i, next == std::string::npos ? std::string::npos : next - i);
        for (size_t k = 0; (k = tok.find('~', k)) != std::string::npos; ++k)
            if (k + 1 < tok.size()) tok.replace(k, 2, tok[k + 1] == '1' ? "/" : "~");
        if (!out.empty()) out += '.';
        out += tok;
        if (next == std::string::npos) break;
        i = next;
    }
    if (out.empty()) return std::nullopt;
    return out;
}

std::optional<bool> paramMessage(const std::vector<regen::Message>& messages, const std::string& param) {
    std::optional<bool> out;
    for (const auto& m : messages)
        if (errorParamPath(m.e) == param) out = out.value_or(false) || m.error;
    return out;
}

void FeaturePanel::bindParam(QWidget* field, std::vector<std::string> params) {
    for (auto& p : params) bound_.emplace_back(std::move(p), field);
}

void FeaturePanel::rebindParam(QWidget* field, std::vector<std::string> params) {
    std::vector<std::string> now;
    for (const auto& [p, w] : bound_)
        if (w == field) now.push_back(p);
    if (now == params) return;
    clearPreviewMark(field);
    std::erase_if(bound_, [field](const auto& b) { return b.second == field; });
    bindParam(field, std::move(params));
}

std::vector<std::pair<std::string, QWidget*>> FeaturePanel::paramFields() const {
    std::vector<std::pair<std::string, QWidget*>> out;
    for (auto* d : dims_)
        if (!d->param().empty() && d->valueWidget()) out.emplace_back(d->param(), d->valueWidget());
    out.insert(out.end(), bound_.begin(), bound_.end());
    return out;
}

void FeaturePanel::clearPreviewMark(QWidget* value) {
    if (auto it = markEdits_.find(value); it != markEdits_.end()) {
        disconnect(it->second);
        markEdits_.erase(it);
    }
    if (!value || !value->property("previewMark").isValid()) return;
    value->setProperty("previewMark", QVariant());
    value->setToolTip(value->property("previewMarkTip").toString());
    if (auto* sf = selectionFieldWidgetOf(value)) sf->setActive(sf->isActive());
    else value->setStyleSheet(value->property("previewMarkStyle").toString());
}

void FeaturePanel::markPreviewFields(const std::vector<regen::Message>& messages) {
    const auto fields = paramFields();
    for (const auto& [p, w] : fields) clearPreviewMark(w);
    for (auto& r : markedRows_)
        if (r) clearPreviewMark(r);
    markedRows_.clear();
    marked_.clear();
    auto mark = [&](QWidget* v, const regen::Message& m, bool row = false) {
        if (!v->property("previewMark").isValid()) {
            v->setProperty("previewMarkStyle", v->styleSheet());
            v->setProperty("previewMarkTip", v->toolTip());
        }
        v->setProperty("previewMark", m.error ? "error" : "warning");
        QString style = fieldMarkStyle(v, m.error ? FieldMark::Error : FieldMark::Warning);
        if (row) style = "#" + v->objectName() + style.mid(style.indexOf(' '));
        v->setStyleSheet(style);
        v->setToolTip(errorText(m.e, model_.doc().get()));
    };
    for (const auto& m : messages) {
        const auto param = errorParamPath(m.e);
        if (!param) continue;
        const std::pair<std::string, QWidget*>* best = nullptr;
        for (const auto& f : fields) {
            const std::string& dp = f.first;
            const bool match = dp == *param || (param->size() > dp.size() && param->compare(0, dp.size(), dp) == 0 && (*param)[dp.size()] == '.');
            if (match && (!best || dp.size() > best->first.size())) best = &f;
        }
        if (!best) continue;
        const std::string key = best->first;
        auto it = marked_.find(key);
        if (it != marked_.end() && (it->second || !m.error)) continue;
        marked_[key] = m.error;
        for (const auto& f : fields) {
            if (f.first != key) continue;
            QWidget* v = f.second;
            mark(v, m);
            if (auto* sf = selectionFieldWidgetOf(v); sf && param->size() > key.size()) {
                const std::string rest = param->substr(key.size() + 1);
                const std::string idx = rest.substr(0, rest.find('.'));
                if (!idx.empty() && idx.find_first_not_of("0123456789") == std::string::npos)
                    if (auto* row = sf->items()->widget()->findChild<QWidget*>(sf->widget()->objectName() + "Item" + QString::fromStdString(idx))) {
                        mark(row, m, true);
                        markedRows_.emplace_back(row);
                    }
            }
            if (auto* le = qobject_cast<QLineEdit*>(v))
                markEdits_[v] = connect(le, &QLineEdit::textEdited, this, [this, v, key] {
                    clearPreviewMark(v);
                    marked_.erase(key);
                });
            else if (auto* cb = qobject_cast<QComboBox*>(v))
                markEdits_[v] = connect(cb, QOverload<int>::of(&QComboBox::activated), this, [this, v, key] {
                    clearPreviewMark(v);
                    marked_.erase(key);
                });
        }
    }
}

bool FeaturePanel::messageShown() const { return !banner_->isHidden() && !banner_->text().isEmpty(); }

bool FeaturePanel::messageHovered() const { return messageShown() && bannerHovered_; }

bool FeaturePanel::eventFilter(QObject* o, QEvent* e) {
    if (o == banner_ && (e->type() == QEvent::Enter || e->type() == QEvent::Leave)) {
        bannerHovered_ = e->type() == QEvent::Enter;
        emit messageHoverChanged();
    }
    return QWidget::eventFilter(o, e);
}

void FeaturePanel::setPreviewMessage(const QString& text, bool error) {
    if (text.isEmpty()) {
        banner_->hide();
        return;
    }
    banner_->setText(text);
    banner_->setStyleSheet(QString("background: %1; color: %2; padding: 4px;")
                               .arg((error ? COLOR_ERROR_BANNER_BG : COLOR_WARNING_BANNER_BG).color.name(),
                                    (error ? COLOR_ERROR_TEXT : COLOR_DIM).color.name()));
    banner_->show();
}

}
