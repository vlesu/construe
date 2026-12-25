// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/repair_panel.h"

#include "app_features/widgets.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "sketch/data.h"
#include "api_features/features.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <algorithm>

#include <QHBoxLayout>
#include <QVBoxLayout>

namespace construe::app {

RepairPlace repairPlaceOf(const api::LostReference& l) {
    using K = PickTarget::Kind;
    using F = RepairPlace::Form;
    const std::string& r = l.ref;
    auto prefixed = [&](const char* p) {
        const size_t n = std::char_traits<char>::length(p);
        return r.size() > n && r.compare(0, n, p) == 0;
    };
    if (prefixed(sketch::REFAXIS_SOURCE_PREFIX)) return {"axis", "axis", sketch::REFAXIS_SOURCE_PREFIX, F::AxisFeature, {K::Axis}};
    if (prefixed(sketch::REFPOINT_SOURCE_PREFIX)) return {"point", "point", sketch::REFPOINT_SOURCE_PREFIX, F::PointFeature, {K::Origin}};
    if (prefixed(sketch::AXISOF_SOURCE_PREFIX)) return {"axis", "axis", sketch::AXISOF_SOURCE_PREFIX, F::Name, {K::Face, K::Edge}};
    if (prefixed(sketch::CURVE_SOURCE_PREFIX) && r.find('/', 6) != std::string::npos)
        return {"curve", "curve", sketch::CURVE_SOURCE_PREFIX, F::Curve, {K::SketchEntity}};
    for (const char* p : sketch::PROJECTION_SOURCE_PREFIXES)
        if (std::string(p) != "pierce:" && prefixed(p)) return {"face", "face", p, F::Name, {K::Face}};
    if (r.rfind("pierce:", 0) == 0 && r.size() > 7) {
        const std::string leaf = r.substr(std::max(r.rfind('/') == std::string::npos ? size_t(0) : r.rfind('/') + 1, size_t(7)));
        if (!leaf.empty() && leaf[0] == 'E') return {"edge", "edge", "pierce:", F::Name, {K::Edge}};
        return {"sketch", "sketch", "pierce:", F::Sketch, {K::SketchEntity}};
    }
    if (l.kind == "face") return {"face", "face", "", F::Name, {K::Face}};
    if (l.kind == "edge") return {"edge", "edge", "", F::Name, {K::Edge}};
    if (l.kind == "vertex") return {"vertex", "vertex", "", F::Name, {K::Vertex}};
    return {"unknown", "any", "", F::Name, {K::Face, K::Edge, K::Vertex}};
}

std::string repairReplacement(const RepairPlace& p, const PickTarget& t, const doc::Element& el, int featureIndex,
                              const std::string& assemblyRef) {
    using K = PickTarget::Kind;
    if (std::find(p.kinds.begin(), p.kinds.end(), t.kind) == p.kinds.end()) return {};
    auto above = [&](const std::string& id) {
        const int i = el.indexOf(id);
        return i >= 0 && (featureIndex < 0 || i < featureIndex);
    };
    auto featureOf = [&](const std::string& id, doc::FeatureType type) {
        const auto f = el.find(id);
        return f && f->type() == type && above(id);
    };
    switch (p.form) {
        case RepairPlace::Form::Name:
            if (t.name.empty() || (t.kind != K::Face && t.kind != K::Edge && t.kind != K::Vertex)) return {};
            return p.prefix + (assemblyRef.empty() ? t.name : assemblyRef);
        case RepairPlace::Form::AxisFeature:
            return featureOf(t.name, doc::FeatureType::Axis) ? p.prefix + t.name : std::string();
        case RepairPlace::Form::PointFeature: {
            const std::string id = t.name.rfind("point:", 0) == 0 ? t.name.substr(6) : std::string();
            return !id.empty() && featureOf(id, doc::FeatureType::Point) ? p.prefix + id : std::string();
        }
        case RepairPlace::Form::Sketch: {
            const auto f = el.find(t.body);
            return f && f->sketchData() && above(t.body) ? p.prefix + t.body : std::string();
        }
        case RepairPlace::Form::Curve: {
            const auto f = el.find(t.body);
            if (!f || !f->sketchData() || !above(t.body) || t.name.empty()) return {};
            const auto* e = f->sketchData()->findEntity(t.name);
            if (!e || e->type == sketch::EntityType::Point || e->type == sketch::EntityType::Text) return {};
            return p.prefix + t.body + "/" + t.name;
        }
    }
    return {};
}

QString repairSlotTitle(const api::LostReference& l, int index) {
    const QString kind = text("ui.repair.kind." + repairPlaceOf(l).kind);
    return text(l.ghost ? "ui.repair.slot" : "ui.repair.slotNoGhost", {{"kind", kind}, {"index", QString::number(index)}});
}

RepairPanel::RepairPanel(QWidget* parent) : CommandPanel(parent) {
    setObjectName("repairPanel");
    auto* v = new QVBoxLayout(this);
    auto* head = app_widgets::createPanelHeader(text("ui.repair.title"), PanelHeader::CommandButtons{"okButton", "cancelButton"});
    head->okButton()->setToolTip(txt("ui.repair.done2"));
    head->cancelButton()->setToolTip(text("ui.repair.cancel"));
    v->addWidget(head->widget());
    step_ = new QLabel;
    step_->setObjectName("repairStep");
    step_->setWordWrap(true);
    step_->setTextFormat(Qt::PlainText);
    v->addWidget(step_);
    slots_ = new SlotTree("repair");
    v->addWidget(slots_);
    auto* buttons = new QHBoxLayout;
    apply_ = new QPushButton(text("ui.repair.apply"));
    setAcceptButton(apply_, QString());
    apply_->setObjectName("repairApply");
    skip_ = new QPushButton(text("ui.repair.skip"));
    skip_->setObjectName("repairSkip");
    buttons->addWidget(apply_);
    buttons->addWidget(skip_);
    buttons->addStretch(1);
    v->addLayout(buttons);
    v->addStretch(1);
    connect(slots_, &SlotTree::changed, this, [this] { sync(); });
    connect(apply_, &QPushButton::clicked, this, [this] {
        if (complete()) emit applyRequested();
    });
    connect(skip_, &QPushButton::clicked, this, &RepairPanel::skipRequested);
    head->onAccepted(this, [this] { doneRequested(); });
    head->onCancelled(this, [this] { revertRequested(); });
}

void RepairPanel::show(const std::string& feature, const QString& name, int index, int total,
                       const std::vector<api::LostReference>& lost) {
    feature_ = feature;
    lost_ = lost;
    step_->setText(text("ui.repair.step", {{"feature", name}, {"count", QString::number(lost.size())},
                                           {"index", QString::number(index)}, {"total", QString::number(total)}}));
    std::vector<SlotSpec> specs;
    places_.clear();
    for (size_t i = 0; i < lost.size(); ++i) {
        places_.push_back(repairPlaceOf(lost[i]));
        SlotSpec sp{std::to_string(i), repairSlotTitle(lost[i], int(i) + 1), places_.back().type, 1, 1, {}};
        if (const std::string a = places_.back().accepts(); !a.empty()) sp.accepts = {a};
        specs.push_back(std::move(sp));
    }
    slots_->setSpecs(std::move(specs));
    sync();
}

void RepairPanel::retranslate() {
    std::vector<SlotSpec> specs = slots_->places().specs();
    for (size_t i = 0; i < specs.size() && i < lost_.size(); ++i) specs[i].title = repairSlotTitle(lost_[i], int(i) + 1);
    slots_->retitle(specs);
    sync();
}

std::vector<PickTarget::Kind> RepairPanel::fieldKinds() const {
    const SlotSet& set = slots_->places();
    if (set.current() < 0 || set.current() >= set.count() || size_t(set.current()) >= places_.size()) return {};
    return places_[size_t(set.current())].kinds;
}

std::vector<std::string> RepairPanel::selectedRefs() const {
    std::vector<std::string> out;
    const SlotSet& set = slots_->places();
    for (int i = 0; i < set.count(); ++i)
        for (const auto& o : set.objects(i)) out.push_back(o.ref);
    return out;
}

SlotSet::Outcome RepairPanel::picked(const std::string& ref, const std::set<std::string>& types, const SelectionItem& item) {
    return slots_->click(SlotObject{ref, types, item});
}

std::vector<api::Rebind> RepairPanel::replacements() const {
    std::vector<api::Rebind> out;
    const SlotSet& set = slots_->places();
    for (int s = 0; s < set.count() && size_t(s) < lost_.size(); ++s) {
        if (set.objects(s).empty()) continue;
        for (const auto& p : lost_[size_t(s)].paths) out.push_back({p, set.objects(s).front().ref});
    }
    return out;
}

void RepairPanel::clear() {
    feature_.clear();
    lost_.clear();
    places_.clear();
    slots_->setSpecs({});
    sync();
}

void RepairPanel::sync() { refreshAccept(); }

}
