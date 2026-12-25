// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/section_panel.h"

#include "app_features/widgets.h"
#include "app_features/panel_model.h"
#include "app_widgets/captions.h"
#include "app_widgets/choice_box.h"
#include "app_features/feature_panel.h"
#include "app_widgets/flip_button.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "api_variables/variables.h"
#include "api_geometry/geometry.h"
#include "api_sections/sections.h"
#include "api_assembly/assembly_state.h"
#include "api/core.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>

#include <set>

namespace construe::app {

SectionPanel::SectionPanel(PanelModel& model, QWidget* parent) : CommandPanel(parent), model_(model), planeSel_(model.session(), "plane") {
    setObjectName("sectionPanel");
    QVBoxLayout* col = new QVBoxLayout(this);
    auto* head = app_widgets::createPanelHeader(txt("ui.common.section"), PanelHeader::CommandButtons{"sectionOk", "sectionCancel"});
    col->addWidget(head->widget());
    setAcceptButton(head->okButton());
    auto* body = new QWidget;
    body->setObjectName("panelBody");
    auto* bodyCol = new QVBoxLayout(body);
    bodyCol->setContentsMargins(0, 0, 0, 0);
    col->addWidget(new PanelScroll(body), 1);
    col = bodyCol;
    auto* kinds = new ChoiceBox({{"plane", txt("ui.section.byPlane"), "sectionKindPlane"}, {"sketch", txt("ui.section.bySketch"), "sectionKindSketch"}});
    kinds->setObjectName("sectionKind");
    kind_ = kinds;
    col->addWidget(kinds);
    planeRow_ = new QWidget;
    auto* pf = new QFormLayout(planeRow_);
    pf->setContentsMargins(0, 0, 0, 0);
    planeField_ = makeSelectionFieldWidget("sectionPlane", txt("ui.section.clickAPlaneOrPlanar"), this);
    planeField_->setRequired(true);
    planeField_->addTo(pf, txt("ui.common.plane"));
    planeField_->onRemoved(this, [this](int i) {
        if (planeSel_.hasSet() && i < int(planeSel_.picks().size())) {
            const bool hadValue = planeSel_.hasValue();
            planeSel_.click(planeSel_.picks()[size_t(i)], api::StateRef::final());
            if (hadValue && !planeSel_.hasSet() && !planeSel_.hasValue()) {
                plane_ = nullptr;
                aux_.clear();
            }
            selectionChanged();
            return;
        }
        planeSel_.clear();
        plane_ = nullptr;
        aux_.clear();
        syncPlane();
        emit changed();
    });
    offset_ = makeExprField();
    offset_->setChecker(&model_.session(), expr::LENGTH);
    offset_->widget()->setText("0");
    offset_->widget()->setObjectName("sectionOffset");
    pf->addRow(txt("ui.common.offset"), offset_->widget());
    col->addWidget(planeRow_);
    sketchRow_ = new QWidget;
    auto* sf = new QFormLayout(sketchRow_);
    sf->setContentsMargins(0, 0, 0, 0);
    sketch_ = new QComboBox;
    sketch_->setObjectName("sectionSketch");
    sf->addRow(txt("ui.common.sketch"), sketch_);
    col->addWidget(sketchRow_);
    auto* flipRow = new QHBoxLayout;
    flip_ = new FlipButton("sectionFlip", txt("ui.section.cutTheOtherSide"));
    flipRow->addWidget(new QLabel(txt("ui.common.flip")));
    flipRow->addWidget(flip_);
    flipRow->addStretch(1);
    col->addLayout(flipRow);
    form_ = new PanelForm;
    col->addLayout(form_);
    excludeSection_ = form_->addSection("sectionExclude", txt("ui.section.doNotCut"));
    exclude_ = new CheckList("sectionExclude");
    exclude_->setMaximumHeight(120);
    excludeSection_->form()->addRow(exclude_);
    connect(exclude_, &CheckList::changed, this, [this] { emit changed(); });
    status_ = app_widgets::createPanelMessage("sectionStatus");
    col->addWidget(status_->widget());
    col->addStretch(1);
    connect(kind_, &QComboBox::currentIndexChanged, this, [this] {
        planeSel_.reset();
        syncPlane();
        syncKind();
        emit changed();
    });
    connect(offset_->widget(), &QLineEdit::textEdited, this, [this] { emit changed(); });
    connect(sketch_, &QComboBox::activated, this, [this] { emit changed(); });
    connect(flip_, &QToolButton::toggled, this, [this] { emit changed(); });
    head->onAccepted(this, [this] { accepted(); });
    head->onCancelled(this, [this] { cancelled(); });
    head->acceptOnEnter(this);
}

std::vector<PickTarget::Kind> SectionPanel::fieldKinds() const {
    if (!planeKind()) return {};
    return {PickTarget::Kind::Plane, PickTarget::Kind::Face, PickTarget::Kind::Edge, PickTarget::Kind::Vertex,
            PickTarget::Kind::Axis, PickTarget::Kind::Origin, PickTarget::Kind::SketchEntity};
}

QString SectionPanel::needed() const {
    if (setActive() && !planeSel_.hint().isEmpty()) return planeSel_.hint();
    return prompt();
}

QString SectionPanel::whyNotAccept() const {
    if (planeKind() && planeSel_.pending()) return text("ui.sel.okWait");
    return needed();
}

bool SectionPanel::pickPlane(const PickTarget& t) {
    std::string ref = pickRef(t);
    if (ref.empty()) return false;
    if (assembly_ && (t.kind == PickTarget::Kind::Face || t.kind == PickTarget::Kind::Edge || t.kind == PickTarget::Kind::Vertex))
        if (const size_t slash = t.body.rfind('/'); slash != std::string::npos) ref = t.body.substr(0, slash) + "/" + t.name;
    if (planeSel_.click(ref, api::StateRef::final()) == SelectionField::Outcome::Rejected) return false;
    rememberTarget(ref, t);
    selectionChanged();
    return true;
}

void SectionPanel::selectionChanged() {
    if (planeSel_.hasValue() && !planeSel_.pending()) {
        plane_ = planeSel_.value();
        aux_ = planeSel_.aux();
    }
    syncPlane();
    emit changed();
}

std::vector<PickTarget> SectionPanel::selectedTargets() const {
    std::vector<PickTarget> out;
    for (const auto& r : planeSel_.picks())
        if (auto t = rememberedTarget(r)) out.push_back(*t);
    return out;
}

QString SectionPanel::prompt() const { return text("ui.wait.section"); }

std::vector<std::string> SectionPanel::selectedRefs() const {
    if (!planeKind() || !plane_.is_object() || planeSel_.hasSet()) return {};
    for (const char* k : {"datum", "feature", "face"})
        if (plane_.contains(k) && plane_[k].is_string()) return {plane_[k].get<std::string>()};
    return {};
}

void SectionPanel::syncKind() {
    refreshAccept();
    planeRow_->setVisible(planeKind());
    sketchRow_->setVisible(!planeKind());
}

void SectionPanel::start(const std::optional<std::string>& editing, const Json& def) {
    form_->collapseSections();
    editing_ = editing;
    const auto d = model_.doc();
    {
        const QSignalBlocker b1(kind_), b2(flip_), b3(sketch_);
        sketch_->clear();
        for (const auto& feat : d->active().features())
            if (feat->sketchData()) sketch_->addItem(QString::fromStdString(feat->name()), QString::fromStdString(feat->id()));
        const bool plane = !def.contains("sketch");
        kind_->setCurrent(plane ? "plane" : "sketch");
        flip_->setChecked(def.value("flip", false));
        offset_->widget()->setText(QString::fromStdString(def.value("offset", std::string("0"))));
        plane_ = def.contains("plane") ? def["plane"] : Json{{"datum", "plane:front"}};
        aux_.clear();
        planeSel_.clear();
        if (def.contains("sketch")) sketch_->setCurrentIndex(sketch_->findData(QString::fromStdString(def["sketch"].get<std::string>())));
        const QSignalBlocker b4(exclude_);
        exclude_->clear();
        const bool asmEl = d->active().isAssembly();
        assembly_ = asmEl;
        exclude_->setVisible(asmEl);
        std::vector<CheckList::Item> rows;
        if (asmEl)
            for (const auto& in : d->active().instances()) {
                bool ex = false;
                if (def.contains("exclude"))
                    for (const auto& x : def["exclude"]) ex = ex || x.get<std::string>() == in.id();
                rows.push_back({QString::fromStdString(in.id()), QString::fromStdString(in.name()), ex});
            }
        if (asmEl)
            if (const auto a = api_assembly::of(model_.session()).assembly()) {
                std::set<std::string> tops;
                for (const auto& in : d->active().instances()) tops.insert(in.id());
                for (const auto& e : a->instances) {
                    if (e.pattern.empty() && e.connection.empty()) continue;
                    if (tops.count(e.path.substr(0, e.path.find('/')))) continue;
                    bool ex = false;
                    if (def.contains("exclude"))
                        for (const auto& x : def["exclude"]) ex = ex || x.get<std::string>() == e.path;
                    rows.push_back({QString::fromStdString(e.path), QString::fromStdString(e.name), ex});
                }
            }
        exclude_->setItems(rows);
    }
    syncPlane();
    syncKind();
    status_->clearMessage();
    form_->captureSectionDefaults(!editing.has_value());
    form_->endOpening();
}

Json SectionPanel::previewDefinition() const {
    Json def = definition();
    if (!aux_.empty()) def.erase("plane");
    return def;
}

Json SectionPanel::definition() const {
    Json def = Json::object();
    if (planeKind()) {
        if (!plane_.is_null()) def["plane"] = plane_;
        const auto d = model_.doc();
        std::string off = offset_->expression();
        def["offset"] = off.empty() ? std::string("0") : off;
    } else {
        def["sketch"] = sketch_->currentData().toString().toStdString();
    }
    if (flip_->isChecked()) def["flip"] = true;
    Json ex = Json::array();
    for (const auto& id : exclude_->checkedIds()) ex.push_back(id);
    if (!ex.empty() && assembly_) def["exclude"] = ex;
    return def;
}

void SectionPanel::setPlane(const Json& ref) {
    plane_ = ref;
    aux_.clear();
    planeSel_.clear();
    syncPlane();
    emit changed();
}

void SectionPanel::syncPlane() {
    refreshAccept();
    std::vector<SelectionItem> items;
    const auto& s = model_.session();
    if (planeSel_.hasSet()) {
        for (const auto& r : planeSel_.picks()) {
            const auto t = rememberedTarget(r);
            const bool topo = t && (t->kind == PickTarget::Kind::Face || t->kind == PickTarget::Kind::Edge || t->kind == PickTarget::Kind::Vertex);
            const bool inst = topo && r.find('/') != std::string::npos;
            SelectionItem it{inst ? objectCaption(s, r, CaptionStyle::Assembly, api::StateRef::final(), t->kind)
                             : topo ? topoCaption(s, r, false)
                                    : objectCaption(s, r, CaptionStyle::List),
                             {}, {}};
            if (t) it.targets.push_back(*t);
            items.push_back(std::move(it));
        }
        QString note;
        if (const auto* c = planeSel_.current()) note = candidateLabel(s, *c, api::StateRef::final()) + txt("ui.feature.waitsForYes");
        else if (!planeSel_.hint().isEmpty()) note = planeSel_.hint();
        planeField_->setSelection(std::move(items), note);
        return;
    }
    if (!aux_.empty()) {
        items.push_back({planeSel_.label(), {}, {}});
    } else if (plane_.is_object() && plane_.contains("datum")) {
        const std::string id = plane_["datum"];
        items.push_back({objectCaption(s, id, CaptionStyle::List), {{PickTarget::Kind::Plane, {}, id}}, {}});
    } else if (plane_.is_object() && plane_.contains("feature")) {
        const std::string id = plane_["feature"];
        items.push_back({objectCaption(s, id, CaptionStyle::List), {{PickTarget::Kind::Plane, {}, id}}, {}});
    } else if (plane_.is_object() && plane_.contains("face")) {
        const std::string face = plane_["face"];
        if (face.find('/') != std::string::npos)
            items.push_back({objectCaption(s, face, CaptionStyle::Assembly, api::StateRef::final(), PickTarget::Kind::Face), {}, face});
        else
            items.push_back({topoCaption(s, face, false), {{PickTarget::Kind::Face, {}, face}}, {}});
    }
    planeField_->setSelection(std::move(items));
}

std::optional<double> SectionPanel::offsetMm() const {
    const auto d = model_.doc();
    auto q = api_variables::of(model_.session()).checkExpression(offset_->expression(), expr::LENGTH);
    if (!q) return std::nullopt;
    return q->value;
}

void SectionPanel::setOffsetFromManipulator(double mm) {
    const auto u = api_variables::of(model_.session()).units();
    offset_->widget()->setText(plainNumber(mm / expr::lengthFactor(u.length)));
    emit changed();
}

QString SectionPanel::offsetText() const { return offset_->widget()->text(); }

void SectionPanel::restoreOffsetText(const QString& text) {
    offset_->widget()->setText(text);
    emit changed();
}

void SectionPanel::setStatus(const QString& error) { status_->setMessage(error); }

std::optional<LengthManipulatorSource::Axis> SectionPanel::manipulatorAxis() const {
    if (!planeKind()) return std::nullopt;
    const auto pl = api_sections::of(model_.session()).sectionPlane(definition(), api::StateRef::final());
    if (!pl) return std::nullopt;
    BBox3 all;
    all.setEmpty();
    if (auto infos = api_geometry::of(model_.session()).bodies(api::StateRef::final()))
        for (const auto& b : *infos) all.extend(b.bbox);
    const Point3 base = pl->toWorld(pl->toLocal(all.isEmpty() ? Point3::Zero() : Point3(all.center())));
    return Axis{base, pl->normal};
}

}
