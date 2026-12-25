// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"

#include "app_widgets/captions.h"
#include "app_features/freeform_panel_api.h"
#include "app_features/freeform_tool_api.h"
#include "app_widgets/messages.h"
#include "app_widgets/selection_field_api.h"
#include "app_widgets/theme.h"
#include "api/core.h"
#include "api_features/features.h"
#include "api_freeform/forms.h"
#include "doc/model.h"
#include "sketch/data.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <variant>

namespace construe::app {

namespace {

QVector3D q3(const std::array<double, 3>& p) { return QVector3D(float(p[0]), float(p[1]), float(p[2])); }

struct MirrorPlane {
    std::map<std::string, std::string> pairs;
    bool known = false;
    QVector3D point, normal;
};

std::vector<MirrorPlane> mirrorPlanes(const Json& def, const std::map<std::string, QVector3D>& nodes) {
    std::vector<MirrorPlane> out;
    if (!def.contains("symmetry") || !def["symmetry"].is_array()) return out;
    for (const auto& s : def["symmetry"]) {
        MirrorPlane m;
        if (s.contains("pairs") && s["pairs"].is_object())
            for (const auto& [a, b] : s["pairs"].items())
                if (b.is_string()) m.pairs[a] = b.get<std::string>();
        for (const auto& [a, b] : m.pairs) {
            const auto pa = nodes.find(a), pb = nodes.find(b);
            if (pa == nodes.end() || pb == nodes.end() || (pb->second - pa->second).length() < 1e-9f) continue;
            m.known = true;
            m.point = (pa->second + pb->second) / 2;
            m.normal = (pb->second - pa->second).normalized();
            break;
        }
        out.push_back(std::move(m));
    }
    return out;
}

std::map<std::string, QVector3D> orbitAt(const std::vector<MirrorPlane>& planes, const std::string& node, QVector3D at) {
    for (const auto& pl : planes)
        if (pl.known && !pl.pairs.count(node)) at -= pl.normal * QVector3D::dotProduct(at - pl.point, pl.normal);
    std::map<std::string, QVector3D> out{{node, at}};
    std::deque<std::string> queue{node};
    while (!queue.empty()) {
        const std::string n = queue.front();
        queue.pop_front();
        for (const auto& pl : planes) {
            const auto it = pl.pairs.find(n);
            if (!pl.known || it == pl.pairs.end() || out.count(it->second)) continue;
            const QVector3D p = out.at(n);
            out[it->second] = p - 2 * pl.normal * QVector3D::dotProduct(p - pl.point, pl.normal);
            queue.push_back(it->second);
        }
    }
    return out;
}

int idNumber(const std::string& id) { return id.size() > 1 ? std::atoi(id.c_str() + 1) : 0; }

}

void MainWindow::cmdFreeform() {
    if (mode_ != Mode::Part) return;
    const PanelPreselection pre = featurePreselection(*freeform_);
    previewId_.clear();
    previewValid_ = false;
    panel_ = freeform_;
    setMode(Mode::FeatureEdit);
    freeform_->beginNew(std::nullopt);
    for (const auto& t : pre.taken) freeform_->pick(assemblyPick(t));
    syncPanelSelection();
    contextPreselectionHint(pre);
}

void MainWindow::acceptFreeform() {
    if (mode_ != Mode::FeatureEdit || panel_ != freeform_ || !freeform_->access()->canAccept()) return;
    auto& s = model_->session();
    auto r = api_freeform::of(s).addFreeform(freeform_->access()->definition());
    if (!r) {
        freeform_->setPreviewMessage(errorText(r.error()), true);
        return;
    }
    api_features::of(s).cancelPreview();
    model_->notePreviewCancelled();
    previewId_.clear();
    previewValid_ = false;
    setMode(Mode::Part);
    tree_->rebuild();
    startFreeform(*r);
}

void MainWindow::startFreeform(const std::string& id, const std::string& binding) {
    if (mode_ != Mode::Part) return;
    const auto d = api::core(model_->session()).document().document;
    const auto f = d->active().find(id);
    if (!f || f->type() != doc::FeatureType::Freeform) return;
    freeformId_ = id;
    app_features::openFreeformEditPanel(*freeformEdit_, id, QString::fromStdString(f->name()));
    freeformTool_->setSelectedNodes({});
    freeformTool_->setCage({});
    setMode(Mode::Freeform);
    freeformRefresh();
    if (!binding.empty()) freeformEdit_->selectBinding(binding);
    setPrompt(waitHint());
}

void MainWindow::freeformDone() {
    if (mode_ != Mode::Freeform) return;
    setMode(Mode::Part);
    tree_->rebuild();
}

void MainWindow::freeformRefresh() {
    if (mode_ != Mode::Freeform) return;
    auto& s = model_->session();
    const auto d = api::core(s).document().document;
    const auto f = d->active().find(freeformId_);
    if (!f || f->type() != doc::FeatureType::Freeform) {
        setMode(Mode::Part);
        return;
    }
    if (freeformTool_->dragging()) return;
    const auto st = api_freeform::of(s).freeformState(freeformId_);
    const auto def = api_features::of(s).featureDefinition(freeformId_);
    if (!st || !def) return;
    FreeformCageView cv;
    for (const auto& [n, p] : st->nodes) cv.nodes[n] = q3(p);
    const auto planes = mirrorPlanes(*def, cv.nodes);
    const std::set<std::string> mirrored(st->mirrored.begin(), st->mirrored.end());
    for (const auto& n : st->mirrored) {
        std::string sample;
        for (const auto& [m, p] : orbitAt(planes, n, cv.nodes.at(n))) {
            (void)p;
            if (!mirrored.count(m) && (sample.empty() || idNumber(m) < idNumber(sample))) sample = m;
        }
        if (!sample.empty()) cv.sampleOf[n] = sample;
    }
    freeformSharp_.clear();
    for (const auto& [a, b] : st->sharp) freeformSharp_.insert(std::minmax(a, b));
    std::set<std::pair<std::string, std::string>> seen;
    for (const auto& side : st->sides)
        for (size_t i = 0; i < side.nodes.size(); ++i) {
            const auto e = std::minmax(side.nodes[i], side.nodes[(i + 1) % side.nodes.size()]);
            if (seen.insert(e).second) cv.edges.push_back({e.first, e.second, freeformSharp_.count(e) > 0});
        }
    std::set<std::string> problem;
    if (const auto fs = api_features::of(s).featureStatus(freeformId_))
        for (const auto& m : fs->messages)
            if (m.error && m.e.code == "FREEFORM_BUILD_FAILED")
                if (const auto it = m.e.params.find("cells"); it != m.e.params.end())
                    if (const auto* v = std::get_if<std::vector<std::string>>(&it->second)) problem.insert(v->begin(), v->end());
    for (const auto& side : st->sides)
        if (side.nodes.size() == 4 && problem.count(side.key.substr(0, side.key.find('/'))))
            cv.problemSides.push_back({side.nodes[0], side.nodes[1], side.nodes[2], side.nodes[3]});
    freeformTool_->setCage(std::move(cv));
    freeformTool_->setShownPositions({});
    freeformEdit_->setNodes(freeformTool_->selectedNodes());
    if (const auto& side = freeformEdit_->side())
        if (std::none_of(st->sides.begin(), st->sides.end(), [&](const api::FreeformSide& x) { return x.key == side->side; }))
            freeformEdit_->setSide(std::nullopt);
    freeformEdit_->setBindings(freeformBindingRows(s, freeformId_));
    view_->update();
}

void MainWindow::freeformNodeClicked(const std::string& node, bool add) {
    std::vector<std::string> sel = freeformTool_->selectedNodes();
    if (add) {
        if (const auto it = std::find(sel.begin(), sel.end(), node); it != sel.end()) sel.erase(it);
        else sel.push_back(node);
    } else {
        sel = {node};
    }
    freeformTool_->setSelectedNodes(sel);
    freeformEdit_->setNodes(sel);
    setPrompt(waitHint());
    view_->update();
}

std::map<std::string, QVector3D> MainWindow::freeformOrbit(const std::string& node, const QVector3D& at) const {
    const auto def = api_features::of(model_->session()).featureDefinition(freeformId_);
    if (!def) return {{node, at}};
    return orbitAt(mirrorPlanes(*def, freeformTool_->cage().nodes), node, at);
}

void MainWindow::freeformDragged(const std::string& node, const QVector3D& at) {
    if (mode_ != Mode::Freeform) return;
    if (freeformBodies_.empty()) freeformBodies_ = view_->bodies();
    freeformTool_->setShownPositions(freeformOrbit(node, at));
    auto mesh = api_freeform::of(model_->session()).freeformPreview(freeformId_, {{node, {at.x(), at.y(), at.z()}}});
    if (!mesh) return;
    const auto pr = model_->result();
    const regen::PartState* fin = pr && pr->final ? pr->final.get() : nullptr;
    const std::string prefix = freeformId_ + ".cell(";
    auto ofForm = [&](const DrawBody& b) {
        if (!fin) return false;
        for (const auto& fr : b.mesh.faceRanges)
            for (const auto& fc : fin->names.faces)
                if (fc.full == fr.name && fc.base.rfind(prefix, 0) == 0) return true;
        return false;
    };
    std::vector<DrawBody> bodies;
    QColor color = COLOR_BODY.color;
    for (const auto& b : freeformBodies_) {
        if (ofForm(b)) {
            color = b.color;
            continue;
        }
        bodies.push_back(b);
    }
    DrawBody p;
    p.mesh.bodyId = "freeformPreview";
    for (const auto& v : mesh->vertices)
        for (double c : v) p.mesh.positions.push_back(float(c));
    for (const auto& n : mesh->normals)
        for (double c : n) p.mesh.normals.push_back(float(c));
    for (const auto& t : mesh->triangles)
        for (int i : t) p.mesh.triangles.push_back(uint32_t(i));
    p.mesh.faceRanges.push_back({"freeformPreview", 0, uint32_t(mesh->triangles.size())});
    p.key = "freeformPreview/" + std::to_string(++freeformPreviewSerial_);
    p.color = color;
    p.pickable = false;
    bodies.push_back(std::move(p));
    view_->setBodies(std::move(bodies));
}

void MainWindow::freeformReleased(const std::string& node, const QVector3D& at) {
    if (mode_ != Mode::Freeform) return;
    freeformBodies_.clear();
    const auto st = api_freeform::of(model_->session()).freeformMoveNodes(freeformId_, {{node, {at.x(), at.y(), at.z()}}});
    if (!st) {
        feedback_->fail(st.error());
        freeformTool_->setShownPositions({});
        rebuildScene();
        return;
    }
    freeformTool_->setShownPositions(freeformOrbit(node, at));
}

void MainWindow::freeformCancelled() {
    if (mode_ != Mode::Freeform) return;
    freeformBodies_.clear();
    freeformTool_->setShownPositions({});
    rebuildScene();
}

CommandPanel::PickOutcome MainWindow::pickedInFreeform(const PickTarget& t, const std::optional<QVector3D>& at) {
    using O = CommandPanel::PickOutcome;
    auto& s = model_->session();
    if (t.kind == PickTarget::Kind::Face && at) {
        std::string base;
        if (const auto pr = model_->result(); pr && pr->final)
            for (const auto& fc : pr->final->names.faces)
                if (fc.full == t.name) base = fc.base;
        if (base.rfind(freeformId_ + ".cell(", 0) == 0) {
            const auto pick = api_freeform::of(s).freeformPickSide(freeformId_, {at->x(), at->y(), at->z()});
            if (!pick) return O::Refused;
            freeformEdit_->setSide(FreeformSidePick{pick->side, pick->u, pick->v}, withBody(t));
            return O::Taken;
        }
    }
    Json target;
    QString caption;
    const auto d = api::core(s).document().document;
    switch (t.kind) {
        case PickTarget::Kind::SketchEntity: {
            const auto f = d->active().find(t.body);
            const auto* e = f && f->sketchData() ? f->sketchData()->findEntity(t.name) : nullptr;
            if (!e) return O::Refused;
            const char* key = e->type == sketch::EntityType::Point ? "sketchPoint" : "sketchCurve";
            target = {{key, {{"sketch", t.body}, {"entity", t.name}}}};
            caption = objectCaption(s, t.body + ":" + t.name, CaptionStyle::List);
            break;
        }
        case PickTarget::Kind::Plane:
            target = planeRefOf(t.name);
            caption = objectCaption(s, t.name, CaptionStyle::List);
            break;
        case PickTarget::Kind::Face:
            target = {{"face", t.name}};
            caption = topoCaption(s, t.name, false);
            break;
        case PickTarget::Kind::Edge:
            target = {{"edge", t.name}};
            caption = topoCaption(s, t.name, true);
            break;
        case PickTarget::Kind::Origin:
        case PickTarget::Kind::Vertex:
            target = pointRefOf(t);
            caption = t.kind == PickTarget::Kind::Vertex ? QString(txt("ui.feature.vertex")) : objectCaption(s, t.name, CaptionStyle::List);
            break;
        default: return O::Refused;
    }
    freeformEdit_->setTarget(target, t.kind == PickTarget::Kind::SketchEntity ? t : withBody(t), caption);
    return O::Taken;
}

void MainWindow::freeformAddCell() {
    const auto& side = freeformEdit_->side();
    const auto depth = freeformEdit_->depthMm();
    if (mode_ != Mode::Freeform || !side || !depth) return;
    auto r = api_freeform::of(model_->session()).freeformAddCell(freeformId_, side->side, *depth);
    if (!r) return feedback_->fail(r.error());
    freeformEdit_->setSide(std::nullopt);
}

void MainWindow::freeformRemoveCell() {
    const auto& side = freeformEdit_->side();
    if (mode_ != Mode::Freeform || !side) return;
    if (auto r = api_freeform::of(model_->session()).freeformRemoveCell(freeformId_, side->side.substr(0, side->side.find('/'))); !r)
        return feedback_->fail(r.error());
    freeformEdit_->setSide(std::nullopt);
}

void MainWindow::freeformCrease() {
    const auto& nodes = freeformEdit_->nodes();
    if (mode_ != Mode::Freeform || nodes.size() != 2) return;
    const bool sharp = !freeformSharp_.count(std::minmax(nodes[0], nodes[1]));
    if (auto r = api_freeform::of(model_->session()).freeformSetCrease(freeformId_, nodes, sharp); !r) feedback_->fail(r.error());
}

void MainWindow::freeformBind() {
    if (mode_ != Mode::Freeform || !freeformEdit_->canBind()) return;
    const std::string kind = freeformEdit_->kind().toStdString();
    Json b = {{"kind", kind}, {"target", *freeformEdit_->target()}};
    if (kind == "surfacePoint") {
        const auto& side = *freeformEdit_->side();
        b["side"] = side.side;
        b["u"] = side.u;
        b["v"] = side.v;
    } else {
        b["nodes"] = freeformEdit_->nodes();
    }
    if (kind == "flat") b["fold"] = freeformEdit_->fold();
    auto r = api_freeform::of(model_->session()).freeformAddBinding(freeformId_, b);
    if (!r) return feedback_->fail(r.error());
    freeformTool_->setSelectedNodes({});
    freeformEdit_->setNodes({});
    freeformEdit_->setSide(std::nullopt);
    freeformEdit_->setTarget(std::nullopt);
    syncPanelSelection();
}

void MainWindow::freeformReassign() {
    const auto binding = freeformEdit_->selectedBinding();
    if (mode_ != Mode::Freeform || !binding) return;
    if (!freeformEdit_->target()) {
        setPrompt(txt("ui.freeform.needTarget"));
        return;
    }
    if (auto r = api_freeform::of(model_->session()).reassignSupport(freeformId_, *binding, *freeformEdit_->target()); !r)
        return feedback_->fail(r.error());
    freeformEdit_->setTarget(std::nullopt);
    syncPanelSelection();
}

void MainWindow::freeformUnbind() {
    const auto binding = freeformEdit_->selectedBinding();
    if (mode_ != Mode::Freeform || !binding) return;
    if (auto r = api_freeform::of(model_->session()).freeformRemoveBinding(freeformId_, *binding); !r) feedback_->fail(r.error());
}

void MainWindow::freeformBindingRow(const std::string& row, bool reassign) {
    const auto hash = row.find('#');
    if (hash == std::string::npos) return;
    const std::string form = row.substr(0, hash), binding = row.substr(hash + 1);
    if (mode_ == Mode::Part) startFreeform(form, binding);
    if (mode_ != Mode::Freeform || form != freeformId_) return;
    freeformEdit_->selectBinding(binding);
    if (reassign) freeformReassign();
}

}
