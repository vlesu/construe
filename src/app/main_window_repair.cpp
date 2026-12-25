// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"
#include "app_widgets/session_log_api.h"

#include "app_widgets/captions.h"
#include "app_widgets/messages.h"
#include "app_widgets/selection_field_api.h"
#include "app_widgets/theme.h"
#include "api/core.h"
#include "api_features/features.h"
#include "kernel/tessellation.h"

#include <algorithm>

namespace construe::app {

namespace {

std::vector<std::string> lostFeatures(const std::vector<api::LostReference>& all) {
    std::vector<std::string> out;
    for (const auto& l : all)
        if (std::find(out.begin(), out.end(), l.feature) == out.end()) out.push_back(l.feature);
    return out;
}

bool sameReferences(const std::vector<api::LostReference>& a, const std::vector<api::LostReference>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].feature != b[i].feature || a[i].ref != b[i].ref) return false;
    return true;
}

}

std::set<std::string> MainWindow::updateLostReferences() {
    std::set<std::string> fresh;
    auto& s = model_->session();
    const auto pr = model_->result();
    if (!pr) return fresh;
    const kernel::TessParams tp{sceneChordFor(view_->camera().mmPerPx(), 0), VIEW_ANGLE_TOL};
    auto lost = api_features::of(s).lostReferences(tp);
    lostAll_ = lost ? std::move(*lost) : std::vector<api::LostReference>{};
    const std::string el = api::core(s).document().document->active().id();
    const std::string prefix = el + "\n";
    if (pr->revision == api::core(s).revision()) {
        std::erase_if(lostSeen_, [&](const auto& p) { return p.first.compare(0, prefix.size(), prefix) == 0; });
        for (const auto& l : lostAll_)
            if (lostSeen_.insert({prefix + l.feature, l.ref}).second) fresh.insert(l.feature);
    }
    if ((lostAll_.empty() && pr->revision == api::core(s).revision()) || !api::core(s).undoLabel()) repairUndoPoints_[el] = api::core(s).undoDepth();
    std::set<std::string> silent;
    for (const auto& l : lostAll_) silent.insert(l.feature);
    if (mode_ == Mode::Repair) {
        repairNext();
        return silent;
    }
    if (agentLost_ && lostAll_.empty() && pr->revision == api::core(s).revision()) {
        agentLost_ = false;
        showToast(text("ui.repair.done"));
    }
    if (!fresh.empty() && api::core(s).undoLabel() && shownMessageSourceOf(this).first == "agent") {
        agentLost_ = true;
        showToast(text("ui.repair.agent", {{"count", QString::number(fresh.size())}}));
        return silent;
    }
    if (!fresh.empty() && api::core(s).undoLabel()) {
        const bool byUndo = undoRevision_ != 0 && pr->revision == undoRevision_;
        if (mode_ == Mode::Part && !byUndo) startRepair();
        else {
            const QString msg = text("ui.repair.toast", {{"count", QString::number(fresh.size())}});
            if (repairReachable()) showToast(msg, false, {{text("ui.repair.start"), [this] { startRepairFromToast(); }}});
            else showToast(msg, false);
        }
    }
    return silent;
}

bool MainWindow::repairReachable() const {
    if (mode_ == Mode::Part) return true;
    if (mode_ == Mode::Repair) return false;
    const ConfirmAction a = modeConfirm(mode_).accept;
    return a == ConfirmAction::ExitSketch || a == ConfirmAction::AcceptFeature;
}

void MainWindow::startRepairFromToast() {
    if (!repairReachable()) return;
    if (mode_ != Mode::Part) runConfirm(modeConfirm(mode_).accept);
    if (mode_ == Mode::Part) startRepair();
}

void MainWindow::startRepair(const std::string& feature) {
    if (mode_ != Mode::Part || lostAll_.empty()) return;
    const auto order = lostFeatures(lostAll_);
    if (!feature.empty() && std::find(order.begin(), order.end(), feature) == order.end()) return;
    repairSkipped_.clear();
    if (!feature.empty())
        for (const auto& f : order) {
            if (f == feature) break;
            repairSkipped_.insert(f);
        }
    setMode(Mode::Repair);
    repairNext();
    rebuildScene();
}

void MainWindow::repairNext() {
    if (mode_ != Mode::Repair) return;
    const auto order = lostFeatures(lostAll_);
    std::string cur = repair_->feature();
    if (std::find(order.begin(), order.end(), cur) == order.end() || repairSkipped_.count(cur)) {
        cur.clear();
        for (const auto& f : order)
            if (!repairSkipped_.count(f)) {
                cur = f;
                break;
            }
    }
    if (cur.empty()) {
        setMode(Mode::Part);
        showToast(order.empty() ? text("ui.repair.done") : text("ui.repair.left", {{"count", QString::number(order.size())}}));
        return;
    }
    std::vector<api::LostReference> mine;
    for (const auto& l : lostAll_)
        if (l.feature == cur) mine.push_back(l);
    if (cur == repair_->feature() && sameReferences(mine, repair_->lost())) return;
    const auto d = api::core(model_->session()).document().document;
    std::string name = cur;
    if (const auto f = d->active().find(cur)) name = f->name();
    if (cur == d->active().id()) name = d->active().name();
    for (const auto& m : d->active().mates())
        if (m.id() == cur) name = m.name();
    for (const auto& w : d->active().welds())
        if (w.value("id", std::string()) == cur) name = w.value("name", cur);
    const int index = int(std::find(order.begin(), order.end(), cur) - order.begin()) + 1;
    repair_->commandPanel()->left();
    repair_->show(cur, QString::fromStdString(name), index, int(order.size()), mine);
    syncPanelSelection();
    setPrompt(repair_->slotTree()->places().hint());
}

CommandPanel::PickOutcome MainWindow::pickedInRepair(const PickTarget& t) {
    using O = CommandPanel::PickOutcome;
    QString label;
    const auto doc = api::core(model_->session()).document().document;
    const doc::Element& el = doc->active();
    const bool assembly = el.isAssembly();
    const bool entity = t.kind == PickTarget::Kind::Edge || t.kind == PickTarget::Kind::Face || t.kind == PickTarget::Kind::Vertex;
    if (!assembly && (t.kind == PickTarget::Kind::Edge || t.kind == PickTarget::Kind::Face)) {
        const int i = el.indexOf(repair_->feature());
        const api::StateRef st = i < 0 ? api::StateRef::final()
                                 : i == 0 ? api::StateRef::initial()
                                          : api::StateRef::after(el.features()[size_t(i - 1)]->id());
        label = topoCaption(model_->session(), t.name, t.kind == PickTarget::Kind::Edge, st);
    }
    for (const auto& b : view_->bodies()) {
        if (!entity || b.mesh.bodyId != t.body || !label.isEmpty()) continue;
        if (t.kind == PickTarget::Kind::Edge)
            for (size_t i = 0; i < b.mesh.edges.size(); ++i)
                if (b.mesh.edges[i].name == t.name) label = text("ui.repair.kind.edge") + " " + QString::number(i + 1);
        if (t.kind == PickTarget::Kind::Face)
            for (size_t i = 0; i < b.mesh.faceRanges.size(); ++i)
                if (b.mesh.faceRanges[i].name == t.name) label = text("ui.repair.kind.face") + " " + QString::number(i + 1);
        if (t.kind == PickTarget::Kind::Vertex)
            for (size_t i = 0; i < b.mesh.vertices.size(); ++i)
                if (b.mesh.vertices[i].name == t.name) label = text("ui.repair.kind.vertex") + " " + QString::number(i + 1);
    }
    std::string assemblyRef;
    if (assembly && entity) {
        const auto slash = t.body.rfind('/');
        if (slash == std::string::npos || t.name.empty()) return O::Refused;
        assemblyRef = t.body.substr(0, slash) + "/" + t.name;
    }
    const app_features::SlotSet& set = repair_->slotTree()->places();
    const auto& places = repair_->places();
    const int at = el.indexOf(repair_->feature());
    std::string ref;
    std::set<std::string> types;
    std::vector<int> order;
    if (set.current() >= 0) order.push_back(set.current());
    for (int s = 0; s < set.count(); ++s)
        if (s != set.current() && set.missing(s)) order.push_back(s);
    for (int s : order) {
        if (size_t(s) >= places.size()) continue;
        ref = repairReplacement(places[size_t(s)], t, el, at, assemblyRef);
        if (ref.empty()) continue;
        const std::string a = places[size_t(s)].accepts();
        if (!a.empty()) types = {a};
        else if (const auto pick = slotPickOf(t)) types = slotObjectTypes(*pick);
        break;
    }
    if (ref.empty()) return O::Refused;
    if (label.isEmpty() && !entity) {
        const std::string fid = t.kind == PickTarget::Kind::Origin ? t.name.substr(6) : t.kind == PickTarget::Kind::SketchEntity ? t.body : t.name;
        if (const auto f = el.find(fid)) label = QString::fromStdString(f->name());
        if (t.kind == PickTarget::Kind::SketchEntity && !t.name.empty()) label += " / " + QString::fromStdString(t.name);
    }
    if (label.isEmpty()) label = QString::fromStdString(t.name);
    repair_->commandPanel()->rememberTarget(ref, t);
    return repair_->picked(ref, types, SelectionItem{label, {t}, {}}) == SlotOutcome::Rejected ? O::Refused : O::Taken;
}

std::optional<PickTarget> MainWindow::repairTreeTarget(const QString& kind, const std::string& id) const {
    const auto d = api::core(model_->session()).document().document;
    if (kind == "feature")
        if (const auto f = d->active().find(id)) {
            if (f->type() == doc::FeatureType::Point) return PickTarget{PickTarget::Kind::Origin, {}, refPointPickName(id)};
            if (f->sketchData()) return PickTarget{PickTarget::Kind::SketchEntity, id, {}};
        }
    return treeTarget(kind, id, false);
}

void MainWindow::repairApply() {
    if (mode_ != Mode::Repair || !repair_->complete()) return;
    if (auto r = api_features::of(model_->session()).rebindReferences(repair_->feature(), repair_->replacements()); !r)
        feedback_->fail(r.error());
}

void MainWindow::repairSkip() {
    if (mode_ != Mode::Repair) return;
    repairSkipped_.insert(repair_->feature());
    repairNext();
    rebuildScene();
}

void MainWindow::repairDone() {
    if (mode_ != Mode::Repair) return;
    setMode(Mode::Part);
    rebuildScene();
}

void MainWindow::repairRevert() {
    if (mode_ != Mode::Repair) return;
    setMode(Mode::Part);
    auto& s = model_->session();
    const auto point = repairUndoPoints_.find(api::core(s).document().document->active().id());
    const size_t to = point != repairUndoPoints_.end() ? point->second : api::core(s).undoDepth();
    while (api::core(s).undoDepth() > to)
        if (!api::core(s).undo()) break;
    showToast(text("ui.repair.reverted"));
    rebuildScene();
}

std::vector<DrawBody> MainWindow::repairGhosts() const {
    std::vector<DrawBody> out;
    int i = 0;
    for (const auto& l : repair_->lost()) {
        ++i;
        if (!l.ghost) continue;
        DrawBody b;
        b.mesh = *l.ghost;
        b.mesh.bodyId = "ghost:" + std::to_string(i);
        b.key = "ghost/" + std::to_string(api::core(model_->session()).revision()) + "/" + l.feature + "/" + l.ref;
        b.color = COLOR_ERROR.color;
        b.alpha = float(PREVIEW_ALPHA);
        b.edgeColor = COLOR_ERROR.color;
        b.pickable = false;
        out.push_back(std::move(b));
    }
    return out;
}

}
