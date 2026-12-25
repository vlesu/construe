// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_drawing/host.h"
#include "api_drawing/session_models.h"
#include "api_drawing/element_record.h"
#include "drawing_views/graphics.h"
#include "drawing_views/build.h"
#include "drawing_views/sheet_views.h"
#include "drawing_views/view_edit.h"
#include "drawing_views/standard.h"
#include "drawing_views/standards.h"
#include "drawing_views/render.h"
#include "drawing_views/view_parts.h"
#include "drawing_views/view_refs.h"
#include "drawing_views/primitive_builders.h"
#include "drawing_views/compose_memo.h"
#include "drawing_views/flat_view.h"
#include "drawing_views/paint.h"
#include "drawing_cut/cut_list.h"
#include "drawing_cut/cut_nesting.h"
#include "drawing_cut/cutting.h"
#include "drawing_cut/frame_cut_list.h"
#include "drawing_annotate/compose.h"
#include "drawing_annotate/cut_sheet.h"
#include "drawing_annotate/dimensioning.h"
#include "drawing_annotate/frame.h"
#include "drawing_annotate/specs.h"
#include "drawing_annotate/tables.h"
#include "drawing_annotate/view_objects.h"
#include "drawing_annotate/welding.h"
#include "doc/document_io.h"
#include "io_sheet/sheet_files.h"
#include "api/errors.h"
#include "api/model_lookup.h"
#include "api_drawing/drawing.h"

#include "base_util/strings.h"
#include "base_util/thread.h"
#include "base_json/json.h"
#include "regen/motion.h"
#include "regen/rebuild.h"
#include "sketch/sketch.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_measure.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <atomic>
#include <functional>
#include <set>
#include <thread>

namespace construe::api_drawing {

using namespace construe::api;

namespace {

Result<std::string> checkedObjectName(const std::string& name) {
    std::string n = trim(name);
    if (n.empty()) return Error("API_INVALID_NAME").with("name", name);
    return n;
}

Status checkNoIdName(const Json& def) {
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    for (const char* k : {"id", "name"})
        if (def.contains(k)) return invalidDefinition(std::string(k) + " not allowed", std::string("/") + k);
    return okStatus();
}

struct Located {
    int sheet = -1, view = -1;
};

template <class Pred>
void eraseConstructions(doc::Sheet& sh, Pred pred) {
    std::set<std::string> gone;
    for (const auto& c : sh.constructions())
        if (pred(c)) gone.insert(c.id);
    if (gone.empty()) return;
    std::erase_if(sh.constructions(), [&](const doc::SheetConstruction& c) { return gone.count(c.id) > 0; });
    std::erase_if(sh.dimensions(), [&](const doc::SheetDimension& a) {
        return std::any_of(a.refs.begin(), a.refs.end(), [&](const doc::DimensionRef& r) { return r.kind == "construction" && gone.count(r.name) > 0; });
    });
}
Located locate(const doc::Element& el, const std::string& id) {
    for (size_t si = 0; si < el.sheets().size(); ++si) {
        if (el.sheets()[si].id() == id) return {int(si), -1};
        const int vi = el.sheets()[si].viewIndex(id);
        if (vi >= 0) return {int(si), vi};
    }
    return {};
}

void dropDependentsOf(const doc::Sheet& before, doc::Sheet& after, const std::set<std::string>& gone) {
    std::erase_if(after.dimensions(), [&](const doc::SheetDimension& a) { return gone.count(a.view) > 0; });
    std::erase_if(after.marks(), [&](const doc::SheetMark& m) { return gone.count(m.view) > 0; });
    eraseConstructions(after, [&](const doc::SheetConstruction& c) { return gone.count(c.view) > 0; });
    std::erase_if(after.tables(), [&](const doc::SheetTable& t) { return gone.count(t.bends()) > 0 || gone.count(t.holes()) > 0; });
    for (auto& t : after.tables())
        if (gone.count(t.view())) {
            const auto g = drawing::sheetTableGrid(before, t);
            t.position() = {g.xs.front(), g.ys.front()};
            t.view().clear();
        }
}

Result<doc::Document> withSheetJson(const doc::Document& base, size_t si, const Json& sheetJson) {
    std::string prefix;
    auto r = applyElementRecordAt(base, "sheets", sheetJson, si, true, &prefix);
    if (!r) return recordError(r.error(), prefix, RecordErrors::Schema);
    if (si < base.active().sheets().size()) drawing::carryViewMarks(base.active().sheets()[si], r->active().sheets()[si]);
    return r;
}

}

Result<std::string> DrawingApi::addSheet(const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireDrawing(); !s) return s.error();
    if (auto s = checkNoIdName(def); !s) return s.error();
    doc::Document nd = self().doc();
    const doc::Sheet& last = nd.active().sheets().back();
    Json sj = Json::object();
    sj["id"] = doc::allocate(nd, doc::IdKind::Sheet);
    sj["name"] = doc::defaultSheetName(nd.active());
    sj["format"] = last.format();
    sj["orientation"] = last.orientation();
    sj["scale"] = last.scale();
    if (last.scaleManual() || def.contains("scale")) sj["scaleManual"] = true;
    mergePatch(sj, def);
    const std::string id = sj["id"];
    auto r = withSheetJson(nd, nd.active().sheets().size(), sj);
    if (!r) return r.error();
    if (auto s = self().commit(std::move(*r), "undo.addSheet", {}, id); !s) return s.error();
    return id;
}

Status DrawingApi::updateSheet(const std::string& id, const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    const int si = self().doc().active().sheetIndex(id);
    if (si < 0) return notFound(id);
    if (auto s = checkNoIdName(def); !s) return s;
    if (def.contains("views")) return invalidDefinition("views not allowed", "/views");
    Json sj = doc::sheetToJsonValue(self().doc().active().sheets()[size_t(si)]);
    mergePatch(sj, def);
    if (def.contains("scale")) sj["scaleManual"] = true;
    auto r = withSheetJson(self().doc(), size_t(si), sj);
    if (!r) return r.error();
    return self().commit(std::move(*r), "undo.updateSheet", {}, id);
}

Status DrawingApi::renameSheet(const std::string& id, const std::string& name) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    const int si = self().doc().active().sheetIndex(id);
    if (si < 0) return notFound(id);
    const auto checked = checkedObjectName(name);
    if (!checked) return checked.error();
    const std::string& n = *checked;
    doc::Document nd = self().doc();
    nd.active().sheets()[size_t(si)].name() = n;
    return self().commit(std::move(nd), "undo.renameSheet", {}, id);
}

Status DrawingApi::deleteSheet(const std::string& id) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    const int si = self().doc().active().sheetIndex(id);
    if (si < 0) return notFound(id);
    if (self().doc().active().sheets().size() == 1) return Error("API_LAST_SHEET").with("id", id);
    doc::Document nd = self().doc();
    nd.active().sheets().erase(nd.active().sheets().begin() + si);
    return self().commit(std::move(nd), "undo.deleteSheet", {}, id);
}

regen::DrawingModel DrawingApi::cutAssemblyModel(const std::string& file, const std::string& element) const {
    regen::DrawingModel m;
    const std::string abs = file.empty() ? std::string() : regen::linkPath(regen::parentDir(self().selfPath()), file);
    {
        std::lock_guard lk(self().mu_);
        if (self().drawingModels_)
            if (const auto it = self().drawingModels_->find(regen::drawingModelKey(abs, element)); it != self().drawingModels_->end() && it->second.assembly)
                return it->second;
    }
    const doc::Document* D = &self().doc();
    std::string path = self().selfPath();
    if (!file.empty()) {
        D = linkedDocument(&self().links(), abs);
        if (!D) return m;
        path = abs;
    }
    const int ei = D->elementIndex(element);
    if (ei < 0 || !D->elements()[size_t(ei)].isAssembly()) return m;
    doc::Document pd = *D;
    pd.activeElement() = element;
    regen::Rebuild rg(self().k_);
    auto r = rg.regenerate(pd, self().revision(), nullptr, false, &self().links(), path);
    if (!r) return m;
    m.state = r->final;
    m.assembly = r->assembly;
    return m;
}

Result<drawing::CutAssembly> DrawingApi::cutAssemblyContent(const doc::Sheet& sheet, const std::string& file, const std::string& element,
                                                         const std::string& quantity) const {
    regen::DrawingModel m = cutAssemblyModel(file, element);
    if (!m.assembly || !m.state) return Error("DRAWING_CUT_NOT_SHEET_METAL").with("element", element);
    auto ms = std::make_shared<SessionModels::Models>();
    {
        std::lock_guard lk(self().mu_);
        if (self().drawingModels_) *ms = *self().drawingModels_;
    }
    const std::string abs = file.empty() ? std::string() : regen::linkPath(regen::parentDir(self().selfPath()), file);
    (*ms)[regen::drawingModelKey(abs, element)] = m;
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    doc::DrawingView probe;
    probe.refFile() = file;
    probe.refElement() = element;
    probe.cutQuantity() = quantity;
    const drawing::DrawingFontScope fontScope(drawing::drawingFontFor(font::DrawingStandard::Gost));
    return drawing::cutAssemblyItems(self().doc(), sheet, probe, *m.assembly, models);
}

bool DrawingApi::hasSheetParts(const std::string& element, const std::string& file) const {
    std::set<std::pair<std::string, std::string>> seen;
    std::function<bool(const std::string&, const std::string&)> walk = [&](const std::string& abs, const std::string& id) {
        if (!seen.insert({abs, id}).second) return false;
        const doc::Document* D = abs.empty() ? &self().doc() : linkedDocument(&self().links(), abs);
        const int ei = D ? D->elementIndex(id) : -1;
        if (ei < 0) return false;
        const doc::Element& el = D->elements()[size_t(ei)];
        if (el.kind() == "part") return el.isSheetPart();
        if (!el.isAssembly()) return false;
        for (const auto& f : el.features())
            if (f->type() == doc::FeatureType::Frame && !f->suppressed() && f->pattern() && f->pattern()->def().contains("plates"))
                for (const auto& pl : f->pattern()->def()["plates"])
                    if (!pl.value("extracted", false)) return true;
        const std::string dir = regen::parentDir(abs.empty() ? self().selfPath() : abs);
        for (const auto& in : el.instances()) {
            if (in.suppressed() || doc::isLibraryRef(in.refFile())) continue;
            const std::string f = in.refFile().empty() ? abs : regen::linkPath(dir, in.refFile());
            if (walk(f, in.refElement())) return true;
        }
        return false;
    };
    return walk(file.empty() ? std::string() : regen::linkPath(regen::parentDir(self().selfPath()), file), element);
}

std::optional<Point2> DrawingApi::cutItemCenter(const drawing::SheetGraphics& g, const std::string& view, const std::string& key) {
    Point2 lo(1e300, 1e300), hi(-1e300, -1e300);
    const std::string base = "view:" + view + ":@" + key + ":";
    for (const auto& p : g.primitives)
        if (p.role == base + "cut" || p.role == base + "engrave") drawing::cutExtendBox(p, lo, hi);
    if (lo.x() > hi.x()) return std::nullopt;
    return Point2((lo + hi) / 2);
}

Result<std::string> DrawingApi::createCutPlan(const Json& targets) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (!targets.is_array() || targets.empty()) return invalidDefinition("targets required", "");
    std::vector<std::pair<std::string, std::string>> list;
    std::string firstElement, firstName;
    for (const auto& t : targets) {
        if (!t.is_object() || !t.contains("element") || !t["element"].is_string()) return invalidDefinition("targets[].element required", "");
        const std::string f = t.value("file", std::string()), e = t["element"].get<std::string>();
        const doc::Document* D = f.empty() ? &self().doc() : linkedDocument(&self().links(), regen::linkPath(regen::parentDir(self().selfPath()), f));
        const int ei = D ? D->elementIndex(e) : -1;
        if (ei < 0) return notFound(e);
        if (firstElement.empty()) firstElement = e, firstName = D->elements()[size_t(ei)].name();
        if (!hasSheetParts(e, f)) continue;
        if (std::find(list.begin(), list.end(), std::make_pair(f, e)) == list.end()) list.push_back({f, e});
    }
    if (list.empty()) return Error("DRAWING_CUT_NOT_SHEET_METAL").with("element", firstElement);
    return self().inGroup<std::string>("undo.createCutPlan", [&]() -> Result<std::string> {
    auto id = self().addDrawing();
    if (!id) return id;
    if (auto s = updateDrawing(Json{{"standard", "cut"}}); !s) return Result<std::string>(s.error());
    {
        std::string base = self().cutPlanNameTemplate_;
        if (const size_t p = base.find("{name}"); p != std::string::npos) base.replace(p, 6, firstName);
        const std::string selfId = *id;
        auto taken = [&](const std::string& n) {
            return std::any_of(self().doc().elements().begin(), self().doc().elements().end(), [&](const doc::Element& e) { return e.id() != selfId && e.name() == n; });
        };
        if (auto s = self().renameDrawing(*id, doc::uniqueName(base, taken)); !s) return Result<std::string>(s.error());
    }
    for (const auto& [f, e] : list) {
        Json ref = {{"element", e}};
        if (!f.empty()) ref["file"] = f;
        const Json def = {{"kind", "base"}, {"ref", ref}, {"orientation", "top"}};
        const doc::Document* D = f.empty() ? &self().doc() : linkedDocument(&self().links(), regen::linkPath(regen::parentDir(self().selfPath()), f));
        const bool part = D && D->elementIndex(e) >= 0 && D->elements()[size_t(D->elementIndex(e))].kind() == "part";
        Result<std::string> v = Error("DRAWING_CUT_THICKNESS");
        std::vector<std::string> sheets;
        for (const auto& sh : self().doc().active().sheets()) sheets.push_back(sh.id());
        for (const auto& sh : sheets) {
            v = addView(sh, def);
            if (v || v.error().code != "DRAWING_CUT_THICKNESS") break;
        }
        if (!v && part && v.error().code == "DRAWING_CUT_THICKNESS") {
            auto sh = addSheet(Json::object());
            if (!sh) return Result<std::string>(sh.error());
            v = addView(*sh, def);
        }
        if (!v) return Result<std::string>(v.error());
    }
    return Result<std::string>(*id);
    });
}

Result<std::string> DrawingApi::addView(const std::string& sheetId, const Json& def) {
    self().drawingWarnings_.clear();
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireDrawing(); !s) return s.error();
    const int si = self().doc().active().sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    if (auto s = checkNoIdName(def); !s) return s.error();
    if (drawing::isCutPlan(self().doc().active()) && def.value("kind", std::string()) == "base" && def.contains("ref") && def["ref"].is_object() &&
        def["ref"].contains("element") && def["ref"]["element"].is_string()) {
        const std::string file = def["ref"].value("file", std::string()), element = def["ref"]["element"].get<std::string>();
        const doc::Document* D = file.empty() ? &self().doc() : linkedDocument(&self().links(), regen::linkPath(regen::parentDir(self().selfPath()), file));
        const int ei = D ? D->elementIndex(element) : -1;
        if (ei >= 0 && D->elements()[size_t(ei)].isAssembly()) return addCutAssemblyView(size_t(si), def);
    }
    std::optional<Point2> cutPos;
    if (drawing::isCutPlan(self().doc().active())) {
        if (def.value("kind", std::string()) != "base") return Error("DRAWING_CUT_VIEW_KIND").with("id", std::string());
        const Json ref = def.value("ref", Json::object());
        if (!ref.is_object() || !ref.contains("element") || !ref["element"].is_string())
            return invalidDefinition("ref.element required", "/ref");
        const std::string file = ref.value("file", std::string()), element = ref["element"].get<std::string>();
        auto stateOf = [&](const std::string& f, const std::string& e) { return cutModelState(f, e); };
        auto part = drawing::cutPart(self().k_, stateOf(file, element), nullptr, element, file);
        if (!part) return part.error();
        const doc::Sheet& sh = self().doc().active().sheets()[size_t(si)];
        for (const auto& v : sh.views()) {
            if (v.kind() != "base") continue;
            auto other = drawing::cutPart(self().k_, stateOf(v.refFile(), v.refElement()), nullptr, v.refElement(), v.refFile());
            if (!other) continue;
            if (std::abs(other->thickness - part->thickness) > drawing::CUT_THICKNESS_TOL)
                return Error("DRAWING_CUT_THICKNESS").with("element", element).with("thickness", part->thickness).with("sheet", other->thickness);
            break;
        }
        if (!def.contains("position")) {
            auto g = sheetGraphics(sheetId);
            const Point2 size = part->max - part->min;
            cutPos = drawing::cutRowPosition(sh, g ? *g : drawing::SheetGraphics{}, size.x(), size.y());
        }
    }
    doc::Document nd = self().doc();
    Json vj = Json::object();
    vj["id"] = doc::allocate(nd, doc::IdKind::View);
    vj["name"] = doc::defaultViewName(nd.active());
    mergePatch(vj, def);
    if (cutPos) vj["position"] = Json::array({cutPos->x(), cutPos->y()});
    if (drawing::isCutPlan(self().doc().active()) && !vj.contains("orientation")) vj["orientation"] = "top";
    if (auto s = self().prepareViewPlane(vj, def); !s) return s.error();
    const std::string id = vj["id"];
    Json sj = doc::sheetToJsonValue(nd.active().sheets()[size_t(si)]);
    if (!sj.contains("views")) sj["views"] = Json::array();
    sj["views"].push_back(vj);
    const size_t vi = sj["views"].size() - 1;
    auto r = withSheetJson(nd, size_t(si), sj);
    if (!r) {
        Error e = r.error();
        if (e.path) {
            const std::string vp = "/views/" + std::to_string(vi);
            e.path = e.path->rfind(vp, 0) == 0 ? std::optional<std::string>(e.path->substr(vp.size())) : std::nullopt;
            if (e.path && e.path->empty()) e.path.reset();
        }
        return e;
    }
    if (const std::string kind = vj.value("kind", std::string()); kind == "projected" || kind == "section" || kind == "detail" || kind == "auxiliary") {
        const auto& views = nd.active().sheets()[size_t(si)].views();
        const std::string parent = vj.value("parent", std::string());
        if (std::none_of(views.begin(), views.end(), [&](const doc::DrawingView& v) { return v.id() == parent; }))
            return notFound(parent);
    } else if (kind == "base") {
        const Json ref = vj.value("ref", Json::object());
        autoNameDrawing(*r, ref.value("file", std::string()), ref.value("element", std::string()));
    }
    if (const std::string kind = vj.value("kind", std::string());
        (kind == "section" || kind == "detail" || kind == "auxiliary" || kind == "base" || kind == "projected") &&
        vj.value("letter", std::string()).empty()) {
        auto ms = std::make_shared<SessionModels::Models>();
        {
            std::lock_guard lk(self().mu_);
            if (self().drawingModels_) *ms = *self().drawingModels_;
        }
        SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
        const auto letters = drawing::viewLetters(*r, r->active(), &models);
        if (const auto it = letters.find(id); it != letters.end())
            for (auto& v : r->active().sheets()[size_t(si)].views())
                if (v.id() == id) (kind == "section" || kind == "detail" ? v.letter() : v.assignedLetter()) = it->second;
    }
    if (auto s = self().commit(std::move(*r), "undo.addView", {}, id); !s) return s.error();
    noteSectionWarnings(id);
    return id;
}

Result<std::string> DrawingApi::addCutAssemblyView(size_t si, const Json& def) {
    const std::string file = def["ref"].value("file", std::string()), element = def["ref"]["element"].get<std::string>();
    const std::string quantity = def.value("cutQuantity", std::string());
    const doc::Sheet& sh = self().doc().active().sheets()[si];
    auto c = cutAssemblyContent(sh, file, element, quantity);
    if (!c) return c.error();
    if (c->items.empty()) {
        Error e("DRAWING_CUT_NOT_SHEET_METAL");
        e.with("element", element);
        if (!file.empty()) e.with("file", file);
        return e;
    }
    std::optional<double> Ts;
    if (auto g = sheetGraphics(sh.id()); g) {
        auto ms = std::make_shared<SessionModels::Models>();
        {
            std::lock_guard lk(self().mu_);
            if (self().drawingModels_) *ms = *self().drawingModels_;
        }
        SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
        Ts = drawing::cutSheetThickness(self().doc(), sh, models);
    }
    auto same = [](double a, double b) { return std::abs(a - b) <= drawing::CUT_THICKNESS_TOL; };
    std::vector<double> order = c->thicknesses;
    std::optional<double> target;
    if (!Ts) target = order.front();
    else if (std::any_of(order.begin(), order.end(), [&](double t) { return same(t, *Ts); })) target = *Ts;
    const drawing::DrawingFontScope fontScope(drawing::drawingFontFor(font::DrawingStandard::Gost));
    auto viewJson = [&](doc::Document& nd, double T, std::vector<drawing::CutBox> occupied) {
        Json vj = Json::object();
        vj["id"] = doc::allocate(nd, doc::IdKind::View);
        vj["name"] = doc::defaultViewName(nd.active());
        mergePatch(vj, def);
        if (!vj.contains("orientation")) vj["orientation"] = "top";
        if (!vj.contains("position")) vj["position"] = Json::array({0, 0});
        vj["cutThickness"] = T;
        Json items = Json::array();
        for (const auto& it : c->items) {
            if (!same(it.part.thickness, T)) continue;
            const Point2 p = drawing::cutPlaceFree(it, occupied);
            items.push_back(Json{{"key", it.key}, {"position", {p.x(), p.y()}}});
        }
        if (!items.empty()) vj["cutItems"] = items;
        return vj;
    };
    doc::Document nd = self().doc();
    std::string first;
    if (target) {
        auto g = sheetGraphics(sh.id());
        Json vj = viewJson(nd, *target, g ? drawing::cutOccupied(*g) : std::vector<drawing::CutBox>{});
        first = vj["id"];
        Json sj = doc::sheetToJsonValue(nd.active().sheets()[si]);
        if (!sj.contains("views")) sj["views"] = Json::array();
        sj["views"].push_back(vj);
        auto r = withSheetJson(nd, si, sj);
        if (!r) return r.error();
        nd = std::move(*r);
    }
    for (double T : order) {
        if (target && same(T, *target)) continue;
        const doc::Sheet& last = nd.active().sheets().back();
        Json sj = Json::object();
        sj["id"] = doc::allocate(nd, doc::IdKind::Sheet);
        sj["name"] = doc::defaultSheetName(nd.active());
        sj["format"] = last.format();
        sj["orientation"] = last.orientation();
        sj["scale"] = last.scale();
        if (last.scaleManual()) sj["scaleManual"] = true;
        Json vj = viewJson(nd, T, {});
        if (first.empty()) first = vj["id"];
        sj["views"] = Json::array({vj});
        auto r = withSheetJson(nd, nd.active().sheets().size(), sj);
        if (!r) return r.error();
        nd = std::move(*r);
    }
    autoNameDrawing(nd, file, element);
    if (auto s = self().commit(std::move(nd), "undo.addView", {}, first); !s) return s.error();
    return first;
}

std::optional<double> DrawingApi::cutViewThickness(const doc::Sheet& sheet, const doc::DrawingView& v) const {
    if (v.cutThickness()) return *v.cutThickness();
    if (!sheetGraphics(sheet.id())) return std::nullopt;
    auto ms = std::make_shared<SessionModels::Models>();
    {
        std::lock_guard lk(self().mu_);
        if (self().drawingModels_) *ms = *self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    return drawing::cutSheetThickness(self().doc(), sheet, models);
}

std::vector<double> DrawingApi::cutSheetlessThicknesses(const std::string& viewId) const {
    const doc::Element& el = self().doc().active();
    if (!el.isDrawing() || !drawing::isCutPlan(el)) return {};
    const Located at = locate(el, viewId);
    if (at.view < 0) return {};
    const doc::DrawingView& v = el.sheets()[size_t(at.sheet)].views()[size_t(at.view)];
    if (v.kind() != "base" || !cutAssemblyModel(v.refFile(), v.refElement()).assembly) return {};
    auto c = cutAssemblyContent(doc::Sheet{}, v.refFile(), v.refElement(), v.cutQuantity());
    if (!c) return {};
    auto same = [](double a, double b) { return std::abs(a - b) <= drawing::CUT_THICKNESS_TOL; };
    std::vector<double> lying;
    for (const auto& sh : el.sheets())
        for (const auto& w : sh.views())
            if (w.kind() == "base" && w.refFile() == v.refFile() && w.refElement() == v.refElement())
                if (auto t = cutViewThickness(sh, w)) lying.push_back(*t);
    std::vector<double> out;
    for (double t : c->thicknesses)
        if (std::none_of(lying.begin(), lying.end(), [&](double l) { return same(l, t); })) out.push_back(t);
    return out;
}

Result<std::string> DrawingApi::addCutThicknessSheet(const std::string& viewId, double thickness) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireDrawing(); !s) return s.error();
    const doc::Element& el0 = self().doc().active();
    if (!drawing::isCutPlan(el0)) return invalidDefinition("not a cut plan");
    const Located at = locate(el0, viewId);
    if (at.view < 0) return notFound(viewId);
    const doc::Sheet& sh0 = el0.sheets()[size_t(at.sheet)];
    const doc::DrawingView v = sh0.views()[size_t(at.view)];
    if (v.kind() != "base" || !cutAssemblyModel(v.refFile(), v.refElement()).assembly) return invalidDefinition("not an assembly view");
    const auto free = cutSheetlessThicknesses(viewId);
    const auto T = std::find_if(free.begin(), free.end(), [&](double t) { return std::abs(t - thickness) <= drawing::CUT_THICKNESS_TOL; });
    if (T == free.end()) return badArg("thickness");
    auto c = cutAssemblyContent(doc::Sheet{}, v.refFile(), v.refElement(), v.cutQuantity());
    if (!c) return c.error();
    const drawing::DrawingFontScope fontScope(drawing::drawingFontFor(font::DrawingStandard::Gost));
    doc::Document nd = self().doc();
    Json sj = Json::object();
    sj["id"] = doc::allocate(nd, doc::IdKind::Sheet);
    sj["name"] = doc::defaultSheetName(nd.active());
    sj["format"] = sh0.format();
    sj["orientation"] = sh0.orientation();
    sj["scale"] = sh0.scale();
    if (sh0.scaleManual()) sj["scaleManual"] = true;
    if (sh0.cutSize()) sj["cutSize"] = Json::array({(*sh0.cutSize())[0], (*sh0.cutSize())[1]});
    Json vj = Json::object();
    vj["id"] = doc::allocate(nd, doc::IdKind::View);
    vj["name"] = doc::defaultViewName(nd.active());
    vj["kind"] = "base";
    Json ref = Json{{"element", v.refElement()}};
    if (!v.refFile().empty()) ref["file"] = v.refFile();
    vj["ref"] = ref;
    vj["orientation"] = "top";
    vj["position"] = Json::array({0, 0});
    vj["cutThickness"] = *T;
    if (!v.cutQuantity().empty()) vj["cutQuantity"] = v.cutQuantity();
    std::vector<drawing::CutBox> occupied;
    Json items = Json::array();
    for (const auto& it : c->items) {
        if (std::abs(it.part.thickness - *T) > drawing::CUT_THICKNESS_TOL) continue;
        const Point2 p = drawing::cutPlaceFree(it, occupied);
        items.push_back(Json{{"key", it.key}, {"position", {p.x(), p.y()}}});
    }
    if (!items.empty()) vj["cutItems"] = items;
    sj["views"] = Json::array({vj});
    const std::string id = sj["id"];
    auto r = withSheetJson(nd, nd.active().sheets().size(), sj);
    if (!r) return r.error();
    if (auto s = self().commit(std::move(*r), "undo.addSheet", {}, id); !s) return s.error();
    return id;
}

Status DrawingApi::updateView(const std::string& id, const Json& def) {
    self().drawingWarnings_.clear();
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    const Located at = locate(self().doc().active(), id);
    if (at.view < 0) return notFound(id);
    if (auto s = checkNoIdName(def); !s) return s;
    const doc::Sheet& oldSheet = self().doc().active().sheets()[size_t(at.sheet)];
    Json sj = doc::sheetToJsonValue(oldSheet);
    if (def.contains("sections")) {
        std::optional<std::vector<std::string>> before = doc::viewSectionsList(oldSheet, id);
        if (!before)
            if (const doc::DrawingView* bv = doc::chainBaseView(oldSheet, id)) {
                const doc::Element* model = self().modelOf(bv->refFile(), bv->refElement());
                if (model) before = doc::effectiveViewSections(*model, std::nullopt);
            }
        if (before)
            for (size_t i = 0; i < oldSheet.views().size(); ++i) {
                const auto& w = oldSheet.views()[i];
                if (w.kind() == "projected" && w.parent() == id && !w.sections()) sj["views"][i]["sections"] = *before;
            }
    }
    mergePatch(sj["views"][size_t(at.view)], def);
    if (auto s = self().prepareViewPlane(sj["views"][size_t(at.view)], def); !s) return s;
    auto r = withSheetJson(self().doc(), size_t(at.sheet), sj);
    if (!r) {
        Error e = r.error();
        if (e.path) {
            const std::string vp = "/views/" + std::to_string(at.view);
            e.path = e.path->rfind(vp, 0) == 0 ? std::optional<std::string>(e.path->substr(vp.size())) : std::nullopt;
            if (e.path && e.path->empty()) e.path.reset();
        }
        return e;
    }
    if (auto s = self().commit(std::move(*r), "undo.updateView", {}, id); !s) return s;
    if (def.contains("kind") || def.contains("parent") || def.contains("line") || def.contains("lineBind") || def.contains("path"))
        noteSectionWarnings(id);
    return okStatus();
}

ViewSections DrawingApi::viewSections(const std::string& viewId) const {
    ViewSections out;
    const doc::Element& el = self().doc().active();
    const Located at = locate(el, viewId);
    if (at.view < 0) return out;
    const doc::Sheet& sh = el.sheets()[size_t(at.sheet)];
    const doc::DrawingView* bv = doc::chainBaseView(sh, viewId);
    if (!bv) return out;
    out.found = true;
    out.list = doc::viewSectionsList(sh, viewId);
    out.baseElement = bv->refElement();
    out.baseFile = bv->refFile();
    out.baseFlat = bv->flat();
    const std::string key = bv->refFile().empty() ? std::string() : regen::linkPath(regen::parentDir(self().selfPath()), bv->refFile());
    if (const doc::Element* m = modelElement(self().doc(), &self().links(), key, bv->refElement())) out.modelSections = m->sections();
    return out;
}

Status DrawingApi::renameView(const std::string& id, const std::string& name) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    const Located at = locate(self().doc().active(), id);
    if (at.view < 0) return notFound(id);
    const auto checked = checkedObjectName(name);
    if (!checked) return checked.error();
    const std::string& n = *checked;
    doc::Document nd = self().doc();
    nd.active().sheets()[size_t(at.sheet)].views()[size_t(at.view)].name() = n;
    return self().commit(std::move(nd), "undo.renameView", {}, id);
}

Status DrawingApi::deleteView(const std::string& id) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    const Located at = locate(self().doc().active(), id);
    if (at.view < 0) return notFound(id);
    doc::Document nd = self().doc();
    auto& views = nd.active().sheets()[size_t(at.sheet)].views();
    std::set<std::string> gone{id};
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& v : views)
            if (v.kind() != "base" && gone.count(v.parent()) && gone.insert(v.id()).second) grew = true;
    }
    std::erase_if(views, [&](const doc::DrawingView& v) { return gone.count(v.id()) > 0; });
    dropDependentsOf(self().doc().active().sheets()[size_t(at.sheet)], nd.active().sheets()[size_t(at.sheet)], gone);
    return self().commit(std::move(nd), "undo.deleteView", {}, id);
}

Result<BBox3> DrawingApi::modelBox(const std::string& file, const std::string& element) {
    const std::string abs = file.empty() ? std::string() : regen::linkPath(regen::parentDir(self().selfPath()), file);
    const std::string key = regen::drawingModelKey(abs, element);
    std::shared_ptr<const std::map<std::string, regen::DrawingModel>> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    std::vector<kernel::PlacedShape> bodies;
    const regen::DrawingModel* m = nullptr;
    std::optional<regen::PartResult> tmp;
    if (ms)
        if (auto it = ms->find(key); it != ms->end()) m = &it->second;
    if (!m) {
        doc::Document d = self().doc();
        doc::Element& el = d.active();
        doc::Sheet sh = el.sheets().front();
        sh.views().clear();
        sh.dimensions().clear();
        doc::DrawingView v;
        v.id() = "dv_tmp";
        v.name() = "tmp";
        v.kind() = "base";
        v.refElement() = element;
        v.refFile() = file;
        v.orientation() = "front";
        sh.views().push_back(v);
        el.sheets() = {sh};
        const regen::LinkMap links = self().linksOf(d);
        regen::Rebuild rg(self().k_);
        tmp = rg.regenerate(d, self().revision(), nullptr, false, &links, self().selfPath());
        if (!tmp) return Error("API_STATE_UNAVAILABLE");
        if (auto it = tmp->models.find(key); it != tmp->models.end()) m = &it->second;
    }
    if (!m) return Error("API_STATE_UNAVAILABLE");
    if (m->error) return *m->error;
    BBox3 box;
    box.setEmpty();
    for (const auto& b : m->bodies) {
        regen::extendPlaced(box, kernel::measure(self().k_).bbox(b.shape), b.motion);
    }
    return box;
}

Result<std::vector<std::string>> DrawingApi::addThreeViews(const std::string& sheetId, const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireDrawing(); !s) return s.error();
    if (drawing::isCutPlan(self().doc().active())) return Error("DRAWING_CUT_VIEW_KIND").with("id", std::string());
    const int si = self().doc().active().sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    if (!def.is_object() || !def.contains("ref") || !def["ref"].is_object() || !def["ref"].contains("element") || !def["ref"]["element"].is_string())
        return invalidDefinition("ref", "/ref");
    if (!def.contains("position") || !def["position"].is_array() || def["position"].size() != 2 || !def["position"][0].is_number() ||
        !def["position"][1].is_number())
        return invalidDefinition("position", "/position");
    const std::string element = def["ref"]["element"];
    const std::string file = def["ref"].value("file", std::string());
    auto box = modelBox(file, element);
    if (!box) return box.error();
    const doc::Element& el = self().doc().active();
    const doc::Sheet& sheet = el.sheets()[size_t(si)];
    const Point2 want(def["position"][0].get<double>(), def["position"][1].get<double>());
    const bool autoScale = !sheet.scaleManual() && sheet.views().empty();
    drawing::SheetField field = drawing::sheetField(el, sheet);
    if (!sheet.views().empty() || !sheet.marks().empty() || !sheet.texts().empty())
        if (auto g = sheetGraphics(sheetId)) {
            const Point2 m(drawing::THREE_VIEWS_MARGIN_MM, drawing::THREE_VIEWS_MARGIN_MM);
            for (const auto& t : drawing::sheetRoomOf(el, sheet, *g).taken)
                if (t.owner != drawing::SheetRoom::Owner::Fixed)
                    field.blocked.push_back(drawing::Rect2{Point2(Point2(t.box.x0, t.box.y0) - m), Point2(Point2(t.box.x1, t.box.y1) + m)});
        }
    const auto fit = drawing::fitThreeViews(*box, sheet.scale(), autoScale, drawing::projectionMethod(el), want, field);
    const Point2 pos = fit.pos;
    const double k = doc::scaleValue(fit.scale).value_or(1.0);
    const auto lay = drawing::threeViewsLayout(*box, k, drawing::projectionMethod(el), pos);
    doc::Document nd = self().doc();
    Json sj = doc::sheetToJsonValue(nd.active().sheets()[size_t(si)]);
    if (fit.scale != sheet.scale()) sj["scale"] = fit.scale;
    if (!sj.contains("views")) sj["views"] = Json::array();
    std::vector<std::string> ids;
    doc::Element names = nd.active();
    auto add = [&](Json vj) {
        vj["id"] = doc::allocate(nd, doc::IdKind::View);
        doc::DrawingView placeholder;
        placeholder.name() = doc::defaultViewName(names);
        names.sheets().front().views().push_back(placeholder);
        vj["name"] = placeholder.name();
        ids.push_back(vj["id"]);
        sj["views"].push_back(vj);
    };
    Json ref = Json{{"element", element}};
    if (!file.empty()) ref["file"] = file;
    add(Json{{"kind", "base"}, {"ref", ref}, {"orientation", "front"}, {"position", {pos.x(), pos.y()}}});
    add(Json{{"kind", "projected"}, {"parent", ids[0]}, {"direction", lay.topDirection}, {"position", {lay.top.x(), lay.top.y()}}});
    add(Json{{"kind", "projected"}, {"parent", ids[0]}, {"direction", lay.sideDirection}, {"position", {lay.side.x(), lay.side.y()}}});
    auto r = withSheetJson(nd, size_t(si), sj);
    if (!r) return r.error();
    autoNameDrawing(*r, file, element);
    if (auto s = self().commit(std::move(*r), "undo.addThreeViews", {}, ids[0]); !s) return s.error();
    return ids;
}

Result<drawing::SheetGraphics> DrawingApi::sheetGraphics(const std::string& sheetId) const {
    const auto& el = self().doc().active();
    if (el.isSpecification()) return specificationSheet(sheetId);
    if (!el.isDrawing()) return notDrawing(el.id());
    const int si = el.sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    return composedSheet(size_t(si), ms);
}

drawing::SheetGraphics DrawingApi::composedSheet(size_t si, const std::shared_ptr<const SessionModels::Models>& ms) const {
    const auto& el = self().doc().active();
    const std::string& sheetId = el.sheets()[si].id();
    const uint64_t gen = self().projCache_.generation();
    const uint64_t pres = presentationGeneration();
    {
        std::lock_guard lk(self().sheetMu_);
        if (self().sheetCache_.revision != self().revision() || self().sheetCache_.models != ms || self().sheetCache_.element != el.id() || self().sheetCache_.projections != gen ||
            self().sheetCache_.links != self().linksEpoch() || self().sheetCache_.presentation != pres)
            self().sheetCache_ = SheetCache{self().revision(), ms, el.id(), gen, self().linksEpoch(), pres, {}};
        else if (const auto it = self().sheetCache_.sheets.find(sheetId); it != self().sheetCache_.sheets.end())
            return it->second;
    }
    ++self().sheetsComposed_;
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    drawing::SheetGraphics g = drawing::composeSheet(self().doc(), el, el.sheets()[si], models);
    {
        std::lock_guard lk(self().sheetMu_);
        if (self().sheetCache_.revision == self().revision() && self().sheetCache_.models == ms && self().sheetCache_.element == el.id() && self().projCache_.generation() == gen &&
            self().sheetCache_.links == self().linksEpoch() && self().sheetCache_.presentation == pres && presentationGeneration() == pres)
            self().sheetCache_.sheets[sheetId] = g;
    }
    return g;
}

Result<std::vector<drawing::SheetGraphics>> DrawingApi::drawingSheets(const std::vector<std::string>& drawings) {
    if (drawings.empty()) return Error("EXPORT_INVALID_OPTIONS").with("name", std::string("drawings")).with("actual", drawings);
    std::vector<drawing::SheetGraphics> out;
    for (const auto& id : drawings) {
        const int ei = self().doc().elementIndex(id);
        if (ei < 0) return notFound(id);
        if (self().doc().elements()[size_t(ei)].isSpecification()) {
            const doc::Element& el = self().doc().elements()[size_t(ei)];
            doc::Document sd = self().doc();
            sd.activeElement() = id;
            auto spr = self().elementResult(sd);
            if (!spr) return spr.error();
            const regen::StatePtr ast = (*spr)->specAssembly;
            const auto frames = drawing::assemblyCutList(self().doc(), el.specAssembly(), ast.get(), self().k_);
            const drawing::SpecVolumes volumes = drawing::instanceVolumes(self().k_, ast);
            const drawing::SpecVolumes thicknesses = drawing::instanceSheetThickness(ast);
            const drawing::SpecDrawingFiles drawings = self().specDrawingFiles();
            auto content = drawing::specificationContentWithDrives(self().doc(), el, self().specLinkedDocs(), ast ? &ast->connections : nullptr, &frames,
                                                         &volumes, drawings.self.empty() ? nullptr : &drawings, &thicknesses, ast ? &ast->drives : nullptr);
            self().fillSpecZones(content, el);
            const auto pages = drawing::specificationPagesOf(content, el);
            for (size_t p = 0; p < pages.size(); ++p) out.push_back(drawing::composeSpecificationPage(self().doc(), el, content, pages, int(p)));
            continue;
        }
        if (!self().doc().elements()[size_t(ei)].isDrawing()) return notDrawing(id);
        doc::Document d = self().doc();
        d.activeElement() = id;
        auto pr = self().elementResult(d);
        if (!pr) return pr.error();
        auto ms = std::make_shared<const SessionModels::Models>((*pr)->models);
        precomputeSheets(self().k_, self().projCache_, d, ms, self().selfPath(), nullptr, &self().links());
        SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, true, nullptr, &self().links());
        for (const auto& sh : d.active().sheets()) out.push_back(drawing::composeSheet(d, d.active(), sh, models));
    }
    return out;
}

Result<std::map<std::string, std::string>> DrawingApi::titleBlockDefaults(const std::string& sheetId) const {
    const auto& el = self().doc().active();
    if (el.isSpecification()) return specificationTitleDefaults(sheetId);
    if (!el.isDrawing()) return notDrawing(el.id());
    const int si = el.sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    return drawing::titleBlockDefaults(self().doc(), el, el.sheets()[size_t(si)], models);
}

namespace {

Located locateDimension(const doc::Element& el, const std::string& id) {
    for (size_t si = 0; si < el.sheets().size(); ++si)
        if (const int ai = el.sheets()[si].dimensionIndex(id); ai >= 0) return {int(si), ai};
    return {};
}

Error dimensionDefinitionError(Error e, size_t ai) {
    if (e.path) {
        const std::string ap = "/dimensions/" + std::to_string(ai);
        e.path = e.path->rfind(ap, 0) == 0 ? std::optional<std::string>(e.path->substr(ap.size())) : std::nullopt;
        if (e.path && e.path->empty()) e.path.reset();
        if (const std::string* name = e.stringParam("name"); name && *name == "dimensions") {
            if (e.path) e.with("name", e.path->substr(1, e.path->find('/', 1) == std::string::npos ? std::string::npos : e.path->find('/', 1) - 1));
            else e.params.erase("name");
        }
    }
    return e;
}

}

Result<std::string> DrawingApi::addDimension(const std::string& sheetId, const Json& def) {
    self().drawingWarnings_.clear();
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireDrawing(); !s) return s.error();
    const int si = self().doc().active().sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    if (auto s = checkNoIdName(def); !s) return s.error();
    doc::Document nd = self().doc();
    Json aj = Json::object();
    aj["id"] = doc::allocate(nd, doc::IdKind::Dimension);
    mergePatch(aj, def);
    const std::string id = aj["id"];
    Json sj = doc::sheetToJsonValue(nd.active().sheets()[size_t(si)]);
    if (!sj.contains("dimensions")) sj["dimensions"] = Json::array();
    sj["dimensions"].push_back(aj);
    auto r = withSheetJson(nd, size_t(si), sj);
    if (!r) return dimensionDefinitionError(r.error(), sj["dimensions"].size() - 1);
    const std::string view = aj.value("view", std::string());
    if (self().doc().active().sheets()[size_t(si)].viewIndex(view) < 0) return notFound(view);
    if (aj.value("kind", std::string()) == "diameter" && !aj.contains("shelf")) {
        std::shared_ptr<const SessionModels::Models> ms;
        {
            std::lock_guard lk(self().mu_);
            ms = self().drawingModels_;
        }
        SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
        doc::Sheet& nsh = r->active().sheets()[size_t(si)];
        doc::SheetDimension& na = nsh.dimensions().back();
        if (auto pv = drawing::previewDimension(*r, r->active(), nsh, na, std::nullopt, models); pv && pv->sameHoles) na.shelf = true;
    }
    if (auto s = self().commit(std::move(*r), "undo.addDimension", {}, id); !s) return s.error();
    noteDimensionRefs(id);
    return id;
}

Result<std::string> DrawingApi::addDimension(const std::string& sheetId, const doc::SheetDimension& a) {
    Json def = doc::dimensionToJsonValue(a);
    def.erase("id");
    return addDimension(sheetId, def);
}

Result<std::vector<std::string>> DrawingApi::addModelDimensions(const std::string& sheetId, const std::vector<std::string>& views,
                                                             std::vector<drawing::UnplacedDimension>* unplaced) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireDrawing(); !s) return s.error();
    const int si = self().doc().active().sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    const doc::Sheet& sheet = self().doc().active().sheets()[size_t(si)];
    for (const auto& v : views)
        if (sheet.viewIndex(v) < 0) return notFound(v);
    self().drawingWarnings_.clear();
    const std::set<std::string> only(views.begin(), views.end());
    const drawing::SheetGraphics composed = composedSheet(size_t(si), ms);
    std::vector<doc::SheetConstruction> cons;
    std::vector<drawing::UnplacedDimension> own;
    if (!unplaced) unplaced = &own;
    const auto dims = drawing::modelDimensions(self().doc(), self().doc().active(), sheet, models, views.empty() ? nullptr : &only, unplaced, &composed,
                                               &cons);
    if (!unplaced->empty()) {
        std::vector<std::string> features, items;
        for (const auto& u : *unplaced) {
            features.push_back(u.feature);
            items.push_back(u.value.empty() ? u.featureName : u.featureName + ": " + u.value);
        }
        std::string list;
        for (const auto& i : items) list += (list.empty() ? "" : ", ") + i;
        self().drawingWarnings_.push_back(
            Error("DRAWING_MODEL_DIMS_UNPLACED").with("ids", features).with("list", list).with("count", double(items.size())));
    }
    std::vector<std::string> ids;
    if (dims.empty()) return ids;
    doc::Document nd = self().doc();
    doc::Sheet& sh = nd.active().sheets()[size_t(si)];
    std::map<std::string, std::string> consIds;
    for (auto c : cons) {
        const std::string tmp = c.id;
        c.id = doc::allocate(nd, doc::IdKind::Construction);
        consIds[tmp] = c.id;
        sh.constructions().push_back(std::move(c));
    }
    for (auto a : dims) {
        a.id = doc::allocate(nd, doc::IdKind::Dimension);
        for (auto& r : a.refs)
            if (r.kind == "construction" && consIds.count(r.name)) r.name = consIds.at(r.name);
        ids.push_back(a.id);
        sh.dimensions().push_back(std::move(a));
    }
    auto r = withSheetJson(nd, size_t(si), doc::sheetToJsonValue(sh));
    if (!r) return r.error();
    if (auto s = self().commit(std::move(*r), "undo.modelDimensions", {}, ids.front()); !s) return s.error();
    return ids;
}

namespace {

using Models = std::map<std::string, regen::DrawingModel>;

struct UndimBasis {
    std::string general, annotations, room;
    std::map<std::string, regen::DrawingModel> deps;
};

std::set<std::string> dependentViews(const doc::Element& el, const doc::Sheet& sheet, const std::set<std::string>& only,
                                     std::set<std::pair<std::string, std::string>>& refs) {
    std::set<std::string> out;
    for (const auto& v : sheet.views())
        if (only.empty() || only.count(v.id())) {
            out.insert(v.id());
            if (const doc::DrawingView* b = doc::chainBaseView(sheet, v.id())) refs.insert({b->refFile(), b->refElement()});
        }
    for (const auto& sh : el.sheets())
        for (const auto& v : sh.views())
            if (const doc::DrawingView* b = doc::chainBaseView(sh, v.id()); b && refs.count({b->refFile(), b->refElement()})) out.insert(v.id());
    return out;
}

std::string boxText(const drawing::SheetBox& b) {
    char buf[128];
    std::snprintf(buf, sizeof buf, "%.17g %.17g %.17g %.17g;", b.x0, b.y0, b.x1, b.y1);
    return buf;
}

UndimBasis undimBasis(const doc::Document& d, const doc::Element& el, size_t si, const std::set<std::string>& only, const Models* ms,
                      uint64_t links, const std::string& selfPath, const drawing::SheetGraphics& composed) {
    UndimBasis b;
    const doc::Sheet& sheet = el.sheets()[si];
    std::set<std::pair<std::string, std::string>> refs;
    const std::set<std::string> deps = dependentViews(el, sheet, only, refs);
    doc::Document g;
    g.lengthUnit() = d.lengthUnit();
    g.angleUnit() = d.angleUnit();
    g.variables() = d.variables();
    g.variantTables() = d.variantTables();
    doc::Element bare = el;
    doc::Sheet own;
    for (auto& sh : bare.sheets()) {
        for (const auto& a : sh.dimensions())
            if (deps.count(a.view)) own.dimensions().push_back(a);
        for (const auto& m : sh.marks())
            if (m.view.empty() || deps.count(m.view)) own.marks().push_back(m);
        sh.dimensions().clear();
        sh.marks().clear();
    }
    g.elements().push_back(std::move(bare));
    g.activeElement() = el.id();
    b.general = doc::documentToJsonValue(g).dump() + "|" + std::to_string(links);
    b.annotations = doc::sheetToJsonValue(own).dump();
    const drawing::SheetRoom room = drawing::sheetRoomOf(el, sheet, composed);
    b.room = boxText(room.field);
    using Owner = drawing::SheetRoom::Owner;
    for (const auto& t : room.taken) {
        const bool ownView = (t.owner == Owner::View || t.owner == Owner::Dimension || t.owner == Owner::Mark) && deps.count(t.view);
        if (!ownView) b.room += std::to_string(int(t.owner)) + ":" + t.view + ":" + boxText(t.box);
    }
    if (ms)
        for (const auto& [file, element] : refs) {
            const std::string abs = file.empty() ? std::string() : regen::linkPath(regen::parentDir(selfPath), file);
            const std::string prefix = regen::drawingModelKey(abs, element);
            for (auto it = ms->lower_bound(prefix); it != ms->end() && it->first.compare(0, prefix.size(), prefix) == 0; ++it)
                if (it->first.size() == prefix.size() || it->first[prefix.size()] == '#') b.deps.insert(*it);
        }
    return b;
}

bool sameModel(const std::string& key, const regen::DrawingModel& a, const regen::DrawingModel& b) {
    return regen::sameDrawingModels(Models{{key, a}}, Models{{key, b}});
}

bool sameDeps(const Models& a, const Models& b) {
    if (a.size() != b.size()) return false;
    for (auto ia = a.begin(), ib = b.begin(); ia != a.end(); ++ia, ++ib)
        if (ia->first != ib->first || !sameModel(ia->first, ia->second, ib->second)) return false;
    return true;
}

template <class T>
std::optional<std::vector<T>> undimLookup(DrawingHost& h, const std::string& key, std::optional<std::vector<T>> UndimEntry::*slot,
                                          const std::shared_ptr<const Models>& ms, const std::function<UndimBasis()>& basisNow,
                                          std::optional<UndimBasis>& basis) {
    {
        std::lock_guard lk(h.undimMu_);
        const auto it = h.undimCache_.entries.find(key);
        if (it == h.undimCache_.entries.end()) {
        } else if (it->second.revision == h.revision() && it->second.models == ms) {
            if (it->second.*slot) return it->second.*slot;
            return std::nullopt;
        }
    }
    basis = basisNow();
    std::lock_guard lk(h.undimMu_);
    const auto it = h.undimCache_.entries.find(key);
    if (it == h.undimCache_.entries.end()) return std::nullopt;
    UndimEntry& e = it->second;
    if (e.general == basis->general && e.annotations == basis->annotations && e.room == basis->room && sameDeps(e.deps, basis->deps)) {
        e.revision = h.revision();
        e.models = ms;
        e.deps = basis->deps;
        if (e.*slot) return e.*slot;
        return std::nullopt;
    }
    h.undimCache_.entries.erase(it);
    return std::nullopt;
}

template <class T>
void undimStore(DrawingHost& h, const std::string& key, std::optional<std::vector<T>> UndimEntry::*slot, const std::shared_ptr<const Models>& ms,
                uint64_t revision, uint64_t presentation, UndimBasis basis, std::vector<T> value) {
    std::lock_guard lk(h.undimMu_);
    if (h.revision() != revision || h.undimCache_.presentation != presentation || presentationGeneration() != presentation) return;
    auto [it, fresh] = h.undimCache_.entries.try_emplace(key);
    UndimEntry& e = it->second;
    if (!fresh && (e.general != basis.general || e.annotations != basis.annotations || e.room != basis.room || !sameDeps(e.deps, basis.deps))) e = UndimEntry{};
    e.revision = revision;
    e.models = ms;
    e.general = std::move(basis.general);
    e.annotations = std::move(basis.annotations);
    e.room = std::move(basis.room);
    e.deps = std::move(basis.deps);
    e.*slot = std::move(value);
}

}

std::string DrawingApi::undimKey(const std::string& sheetId, const std::set<std::string>& views, const std::shared_ptr<const void>& models) const {
    auto& c = self().undimCache_;
    const std::string& element = self().doc().active().id();
    if (c.presentation != presentationGeneration()) {
        c = UndimCache{};
        c.presentation = presentationGeneration();
    }
    if (c.models != models) {
        c.models = models;
        const auto* ms = static_cast<const Models*>(models.get());
        const std::string prefix = element + "|";
        for (auto it = c.entries.lower_bound(prefix); it != c.entries.end() && it->first.compare(0, prefix.size(), prefix) == 0;) {
            bool same = true;
            for (const auto& [k, m] : it->second.deps) {
                const auto f = ms ? ms->find(k) : Models::const_iterator{};
                if (!ms || f == ms->end() || !sameModel(k, m, f->second)) {
                    same = false;
                    break;
                }
            }
            it = same ? std::next(it) : c.entries.erase(it);
        }
    }
    std::string key = element + "|" + sheetId;
    for (const auto& v : views) key += "|" + v;
    return key;
}

Result<std::vector<drawing::DimensionPreview>> DrawingApi::undimensioned(const std::string& sheetId, const std::vector<std::string>& views) const {
    const auto& el = self().doc().active();
    if (!el.isDrawing()) return notDrawing(el.id());
    const int si = el.sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    const doc::Sheet& sheet = el.sheets()[size_t(si)];
    const std::string font = drawing::drawingFont(el);
    const drawing::DrawingFontScope fontScope(font);
    std::set<std::string> only;
    for (const auto& v : views)
        if (sheet.viewIndex(v) >= 0) only.insert(v);
    std::string key;
    const uint64_t revision = self().revision();
    uint64_t presentation = 0;
    {
        std::lock_guard lk(self().undimMu_);
        key = undimKey(sheetId, only, ms);
        presentation = self().undimCache_.presentation;
    }
    std::optional<drawing::SheetGraphics> composedNow;
    auto composedOnce = [&]() -> const drawing::SheetGraphics& {
        if (!composedNow) composedNow = composedSheet(size_t(si), ms);
        return *composedNow;
    };
    std::optional<UndimBasis> basis;
    auto basisNow = [&] { return undimBasis(self().doc(), el, size_t(si), only, ms.get(), self().linksEpoch(), self().selfPath(), composedOnce()); };
    if (auto hit = undimLookup(self(), key, &UndimEntry::dims, ms, basisNow, basis)) return std::move(*hit);
    if (!basis) basis = basisNow();
    ++self().undimComputed_;
    std::vector<drawing::DimensionPreview> out;
    const drawing::SheetGraphics& composed = composedOnce();
    std::vector<doc::SheetConstruction> cons;
    const auto dims = drawing::modelDimensions(self().doc(), el, sheet, models, only.empty() ? nullptr : &only, nullptr, &composed, &cons);
    doc::Sheet withCons = sheet;
    withCons.constructions().insert(withCons.constructions().end(), cons.begin(), cons.end());
    for (const auto& a : dims) {
        if (!only.empty() && !only.count(a.view)) continue;
        auto r = drawing::previewDimension(self().doc(), el, withCons, a, std::nullopt, models);
        if (!r) continue;
        drawing::applyDrawingFont(r->primitives, font);
        out.push_back(std::move(*r));
    }
    undimStore(self(), key, &UndimEntry::dims, ms, revision, presentation, std::move(*basis), out);
    return out;
}

Status DrawingApi::updateDimension(const std::string& id, const Json& def) {
    self().drawingWarnings_.clear();
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    const Located at = locateDimension(self().doc().active(), id);
    if (at.sheet < 0) return notFound(id);
    if (auto s = checkNoIdName(def); !s) return s;
    Json sj = doc::sheetToJsonValue(self().doc().active().sheets()[size_t(at.sheet)]);
    Json& aj = sj["dimensions"][size_t(at.view)];
    mergePatch(aj, def);
    const std::string view = aj.value("view", std::string());
    auto r = withSheetJson(self().doc(), size_t(at.sheet), sj);
    if (!r) return dimensionDefinitionError(r.error(), size_t(at.view));
    if (self().doc().active().sheets()[size_t(at.sheet)].viewIndex(view) < 0) return notFound(view);
    if (auto s = self().commit(std::move(*r), "undo.updateDimension", {}, id); !s) return s;
    noteDimensionRefs(id);
    return okStatus();
}

Result<DimensionVariants> DrawingApi::dimensionVariants(const std::string& id) const {
    const auto& el = self().doc().active();
    if (!el.isDrawing()) return notDrawing(el.id());
    const Located at = locateDimension(el, id);
    if (at.sheet < 0) return notFound(id);
    const doc::Sheet& sheet = el.sheets()[size_t(at.sheet)];
    const doc::SheetDimension& a = sheet.dimensions()[size_t(at.view)];
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    DimensionVariants out;
    auto pv = drawing::previewDimension(self().doc(), el, sheet, a, std::nullopt, models);
    if (!pv) return out;
    const bool arcs = a.kind == "angle" || a.kind == "arcLength";
    if ((a.kind == "linear" && !a.brk) || arcs) {
        out.arrows = {"auto"};
        if (pv->span >= 2 * drawing::DIM_ARROW_LEN) out.arrows.push_back("inside");
        out.arrows.push_back("outside");
    }
    if (a.kind == "linear" || arcs || a.kind == "diameter" || a.kind == "radius") out.place = {"auto", "shelf", "line"};
    if (pv->steps) out.steps = {"auto", "plain"};
    if (a.kind == "radius" && !a.shelf) out.jog = {"auto", "jog"};
    if (a.kind == "linear" && !a.brk) out.terminator = {"auto", "tick", "dot"};
    if (a.kind == "diameter" && pv->holeSigns >= 2) out.holeSign = {"auto", "cross", "triangle", "square"};
    if (a.kind == "radius" && a.shelf && pv->commonShelf > 0) out.commonShelf = {"auto", "common"};
    if (a.kind == "baseline" && a.refs.size() >= 3) out.stagger = {"auto", "stagger"};
    if (a.reference && (pv->modelTolerance || a.fit)) out.tolerance = {"auto", "shown"};
    return out;
}

Status DrawingApi::setSupplementaryAngle(const std::string& id) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (!self().doc().active().isDrawing()) return Error("API_NOT_DRAWING").with("id", self().doc().active().id());
    const Located at = locateDimension(self().doc().active(), id);
    if (at.sheet < 0) return notFound(id);
    const auto& el = self().doc().active();
    const doc::Sheet& sheet = el.sheets()[size_t(at.sheet)];
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    auto r = drawing::supplementaryDimension(self().doc(), el, sheet, sheet.dimensions()[size_t(at.view)], models);
    if (!r) return r.error();
    doc::Document nd = self().doc();
    nd.active().sheets()[size_t(at.sheet)].dimensions()[size_t(at.view)] = std::move(*r);
    return self().commit(std::move(nd), "undo.supplementaryAngle", {}, id);
}

Status DrawingApi::deleteDimension(const std::string& id) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    const Located at = locateDimension(self().doc().active(), id);
    if (at.sheet < 0) return notFound(id);
    doc::Document nd = self().doc();
    auto& list = nd.active().sheets()[size_t(at.sheet)].dimensions();
    list.erase(list.begin() + at.view);
    return self().commit(std::move(nd), "undo.deleteDimension", {}, id);
}

namespace {
Located locateText(const doc::Element& el, const std::string& id) {
    for (size_t si = 0; si < el.sheets().size(); ++si)
        if (const int ti = el.sheets()[si].textIndex(id); ti >= 0) return {int(si), ti};
    return {};
}

Error textDefinitionError(Error e, size_t ti) {
    if (e.path) {
        const std::string tp = "/texts/" + std::to_string(ti);
        e.path = e.path->rfind(tp, 0) == 0 ? std::optional<std::string>(e.path->substr(tp.size())) : std::nullopt;
        if (e.path && e.path->empty()) e.path.reset();
    }
    return e;
}
template <class Self>
Status textLeaderOnSurface(Self& self, const doc::Sheet& sh, const doc::SheetText& t) {
    if (t.view().empty() || !t.target()) return okStatus();
    if (sh.viewIndex(t.view()) < 0) return invalidDefinition("view", "/view");
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self.mu_);
        ms = self.drawingModels_;
    }
    SessionModels models(self.k_, ms, self.selfPath(), self.projCache_, false, nullptr, &self.links());
    if (!drawing::partAtPoint(sh, t.view(), Point2((*t.target())[0], (*t.target())[1]), models))
        return Error("DRAWING_MARK_TARGET_OFF_PART").with("source", t.id()).at("/target");
    return okStatus();
}
}

Result<std::string> DrawingApi::addSheetText(const std::string& sheetId, const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireDrawing(); !s) return s.error();
    const int si = self().doc().active().sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    if (auto s = checkNoIdName(def); !s) return s.error();
    doc::Document nd = self().doc();
    Json tj = Json::object();
    tj["id"] = doc::allocate(nd, doc::IdKind::Text);
    mergePatch(tj, def);
    const std::string id = tj["id"];
    Json sj = doc::sheetToJsonValue(nd.active().sheets()[size_t(si)]);
    if (!sj.contains("texts")) sj["texts"] = Json::array();
    sj["texts"].push_back(tj);
    auto r = withSheetJson(nd, size_t(si), sj);
    if (!r) return textDefinitionError(r.error(), sj["texts"].size() - 1);
    if (const auto& ns = r->active().sheets()[size_t(si)]; ns.texts().size() > 0)
        if (auto s = textLeaderOnSurface(self(), ns, ns.texts().back()); !s) return s.error();
    if (auto s = self().commit(std::move(*r), "undo.addSheetText", {}, id); !s) return s.error();
    return id;
}

Status DrawingApi::updateSheetText(const std::string& id, const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    const Located at = locateText(self().doc().active(), id);
    if (at.sheet < 0) return notFound(id);
    if (auto s = checkNoIdName(def); !s) return s;
    Json sj = doc::sheetToJsonValue(self().doc().active().sheets()[size_t(at.sheet)]);
    mergePatch(sj["texts"][size_t(at.view)], def);
    auto r = withSheetJson(self().doc(), size_t(at.sheet), sj);
    if (!r) return textDefinitionError(r.error(), size_t(at.view));
    if (def.is_object() && (def.contains("target") || def.contains("view"))) {
        const auto& ns = r->active().sheets()[size_t(at.sheet)];
        if (auto s = textLeaderOnSurface(self(), ns, ns.texts()[size_t(at.view)]); !s) return s;
    }
    return self().commit(std::move(*r), "undo.updateSheetText", {}, id);
}

Status DrawingApi::deleteSheetText(const std::string& id) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    const Located at = locateText(self().doc().active(), id);
    if (at.sheet < 0) return notFound(id);
    doc::Document nd = self().doc();
    auto& list = nd.active().sheets()[size_t(at.sheet)].texts();
    list.erase(list.begin() + at.view);
    return self().commit(std::move(nd), "undo.deleteSheetText", {}, id);
}

namespace {
Located locateTable(const doc::Element& el, const std::string& id) {
    for (size_t si = 0; si < el.sheets().size(); ++si)
        if (const int ti = el.sheets()[si].tableIndex(id); ti >= 0) return {int(si), ti};
    return {};
}

Error tableDefinitionError(Error e, size_t ti) {
    if (e.path) {
        const std::string tp = "/tables/" + std::to_string(ti);
        e.path = e.path->rfind(tp, 0) == 0 ? std::optional<std::string>(e.path->substr(tp.size())) : std::nullopt;
        if (e.path && e.path->empty()) e.path.reset();
    }
    return e;
}
}

Result<std::string> DrawingApi::addSheetTable(const std::string& sheetId, const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireDrawing(); !s) return s.error();
    const int si = self().doc().active().sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    if (auto s = checkNoIdName(def); !s) return s.error();
    doc::Document nd = self().doc();
    Json tj = Json::object();
    tj["id"] = doc::allocate(nd, doc::IdKind::SheetTable);
    mergePatch(tj, def);
    const std::string id = tj["id"];
    Json sj = doc::sheetToJsonValue(nd.active().sheets()[size_t(si)]);
    if (!sj.contains("tables")) sj["tables"] = Json::array();
    sj["tables"].push_back(tj);
    auto r = withSheetJson(nd, size_t(si), sj);
    if (!r) return tableDefinitionError(r.error(), sj["tables"].size() - 1);
    if (auto s = self().commit(std::move(*r), "undo.addSheetTable", {}, id); !s) return s.error();
    return id;
}

Status DrawingApi::updateSheetTable(const std::string& id, const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    const Located at = locateTable(self().doc().active(), id);
    if (at.sheet < 0) return notFound(id);
    if (auto s = checkNoIdName(def); !s) return s;
    Json sj = doc::sheetToJsonValue(self().doc().active().sheets()[size_t(at.sheet)]);
    mergePatch(sj["tables"][size_t(at.view)], def);
    auto r = withSheetJson(self().doc(), size_t(at.sheet), sj);
    if (!r) return tableDefinitionError(r.error(), size_t(at.view));
    return self().commit(std::move(*r), "undo.updateSheetTable", {}, id);
}

Status DrawingApi::editSheetTable(const std::string& id, const Json& op) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    const Located at = locateTable(self().doc().active(), id);
    if (at.sheet < 0) return notFound(id);
    if (const doc::SheetTable& ct = self().doc().active().sheets()[size_t(at.sheet)].tables()[size_t(at.view)]; ct.computed())
        return Error(!ct.holes().empty()      ? "DRAWING_HOLE_TABLE_EDIT"
                     : !ct.weldList().empty() ? "DRAWING_WELD_TABLE_EDIT"
                     : ct.cutList().empty()   ? "DRAWING_BEND_TABLE_EDIT"
                                            : "DRAWING_CUT_TABLE_EDIT")
            .with("id", id);
    auto t = drawing::editTable(self().doc().active().sheets()[size_t(at.sheet)].tables()[size_t(at.view)], op);
    if (!t) return t.error();
    Json sj = doc::sheetToJsonValue(self().doc().active().sheets()[size_t(at.sheet)]);
    sj["tables"][size_t(at.view)] = doc::sheetTableToJsonValue(*t);
    auto r = withSheetJson(self().doc(), size_t(at.sheet), sj);
    if (!r) return tableDefinitionError(r.error(), size_t(at.view));
    return self().commit(std::move(*r), "undo.editSheetTable", {}, id);
}

Status DrawingApi::deleteSheetTable(const std::string& id) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    const Located at = locateTable(self().doc().active(), id);
    if (at.sheet < 0) return notFound(id);
    doc::Document nd = self().doc();
    auto& list = nd.active().sheets()[size_t(at.sheet)].tables();
    list.erase(list.begin() + at.view);
    return self().commit(std::move(nd), "undo.deleteSheetTable", {}, id);
}

Result<std::string> DrawingApi::cutTableCsv(const std::string& id) const {
    const auto& el = self().doc().active();
    if (!el.isDrawing()) return notDrawing(el.id());
    const Located at = locateTable(el, id);
    if (at.sheet < 0) return notFound(id);
    const doc::SheetTable& t = el.sheets()[size_t(at.sheet)].tables()[size_t(at.view)];
    if (t.cutList().empty()) return badArg("id");
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    return drawing::csvText(drawing::cutTableTexts(self().doc(), el, t, models));
}

Result<std::vector<drawing::NestPlan>> DrawingApi::cutTableNesting(const std::string& id, double stock, double kerf) const {
    if (!(stock > 0) || !(kerf >= 0)) return badArg(!(stock > 0) ? "stock" : "kerf");
    const auto& el = self().doc().active();
    if (!el.isDrawing()) return notDrawing(el.id());
    const Located at = locateTable(el, id);
    if (at.sheet < 0) return notFound(id);
    const doc::SheetTable& t = el.sheets()[size_t(at.sheet)].tables()[size_t(at.view)];
    if (t.cutList().empty()) return badArg("id");
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    auto st = models.model("", t.cutList());
    const drawing::CutList list = drawing::assemblyCutList(self().doc(), t.cutList(), st && *st ? st->get() : nullptr, self().k_);
    return drawing::nestBars(list, stock, kerf);
}

Result<std::string> DrawingApi::copySheetTable(const std::string& id, const std::array<double, 2>& offset) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireDrawing(); !s) return s.error();
    const Located at = locateTable(self().doc().active(), id);
    if (at.sheet < 0) return notFound(id);
    doc::Document nd = self().doc();
    auto& sheet = nd.active().sheets()[size_t(at.sheet)];
    doc::SheetTable copy = sheet.tables()[size_t(at.view)];
    copy.id() = doc::allocate(nd, doc::IdKind::SheetTable);
    copy.position() = {copy.position()[0] + offset[0], copy.position()[1] + offset[1]};
    const std::string nid = copy.id();
    nd.active().sheets()[size_t(at.sheet)].tables().push_back(std::move(copy));
    if (auto s = self().commit(std::move(nd), "undo.copySheetTable", {}, nid); !s) return s.error();
    return nid;
}

namespace {
Located locateConstruction(const doc::Element& el, const std::string& id) {
    for (size_t si = 0; si < el.sheets().size(); ++si)
        if (const int ci = el.sheets()[si].constructionIndex(id); ci >= 0) return {int(si), ci};
    return {};
}

Error constructionDefinitionError(Error e, size_t ci) {
    if (e.path) {
        const std::string cp = "/constructions/" + std::to_string(ci);
        e.path = e.path->rfind(cp, 0) == 0 ? std::optional<std::string>(e.path->substr(cp.size())) : std::nullopt;
        if (e.path && e.path->empty()) e.path.reset();
    }
    return e;
}
}

Result<std::string> DrawingApi::addConstruction(const std::string& sheetId, const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireDrawing(); !s) return s.error();
    const int si = self().doc().active().sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    if (auto s = checkNoIdName(def); !s) return s.error();
    doc::Document nd = self().doc();
    Json cj = Json::object();
    cj["id"] = doc::allocate(nd, doc::IdKind::Construction);
    mergePatch(cj, def);
    const std::string id = cj["id"];
    Json sj = doc::sheetToJsonValue(nd.active().sheets()[size_t(si)]);
    if (!sj.contains("constructions")) sj["constructions"] = Json::array();
    sj["constructions"].push_back(cj);
    auto r = withSheetJson(nd, size_t(si), sj);
    if (!r) return constructionDefinitionError(r.error(), sj["constructions"].size() - 1);
    const std::string view = cj.value("view", std::string());
    if (self().doc().active().sheets()[size_t(si)].viewIndex(view) < 0) return notFound(view);
    if (auto s = self().commit(std::move(*r), "undo.addConstruction", {}, id); !s) return s.error();
    return id;
}

Status DrawingApi::updateConstruction(const std::string& id, const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    const Located at = locateConstruction(self().doc().active(), id);
    if (at.sheet < 0) return notFound(id);
    if (auto s = checkNoIdName(def); !s) return s;
    Json sj = doc::sheetToJsonValue(self().doc().active().sheets()[size_t(at.sheet)]);
    Json& cj = sj["constructions"][size_t(at.view)];
    mergePatch(cj, def);
    const std::string view = cj.value("view", std::string());
    auto r = withSheetJson(self().doc(), size_t(at.sheet), sj);
    if (!r) return constructionDefinitionError(r.error(), size_t(at.view));
    if (self().doc().active().sheets()[size_t(at.sheet)].viewIndex(view) < 0) return notFound(view);
    return self().commit(std::move(*r), "undo.updateConstruction", {}, id);
}

Status DrawingApi::deleteConstruction(const std::string& id) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    const Located at = locateConstruction(self().doc().active(), id);
    if (at.sheet < 0) return notFound(id);
    doc::Document nd = self().doc();
    eraseConstructions(nd.active().sheets()[size_t(at.sheet)], [&](const doc::SheetConstruction& c) { return c.id == id; });
    return self().commit(std::move(nd), "undo.deleteConstruction", {}, id);
}

Result<drawing::ConstructionPreview> DrawingApi::previewConstruction(const std::string& sheetId, const doc::SheetConstruction& c) const {
    const auto& el = self().doc().active();
    if (!el.isDrawing()) return notDrawing(el.id());
    const int si = el.sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    return drawing::previewConstruction(self().doc(), el, el.sheets()[size_t(si)], c, models);
}

namespace {
Located locateMark(const doc::Element& el, const std::string& id) {
    for (size_t si = 0; si < el.sheets().size(); ++si)
        if (const int mi = el.sheets()[si].markIndex(id); mi >= 0) return {int(si), mi};
    return {};
}
}

void DrawingApi::autoNameDrawing(doc::Document& nd, const std::string& file, const std::string& element) const {
    const doc::Element& before = self().doc().active();
    if (!before.isDrawing() || before.nameManual()) return;
    if (std::any_of(before.sheets().begin(), before.sheets().end(), [](const doc::Sheet& sh) { return !sh.views().empty(); })) return;
    std::string model;
    if (file.empty()) {
        const int ei = nd.elementIndex(element);
        if (ei >= 0) model = nd.elements()[size_t(ei)].name();
    } else {
        if (const doc::Element* el = self().modelOf(file, element)) model = el->name();
        if (model.empty()) {
            model = file.substr(file.find_last_of("/\\") == std::string::npos ? 0 : file.find_last_of("/\\") + 1);
            if (const size_t dot = model.rfind('.'); dot != std::string::npos && dot > 0) model.resize(dot);
        }
    }
    if (model.empty()) return;
    std::string base = self().drawingNameTemplate_;
    if (const size_t p = base.find("{name}"); p != std::string::npos) base.replace(p, 6, model);
    doc::Element& el = nd.active();
    auto taken = [&](const std::string& n) {
        return std::any_of(nd.elements().begin(), nd.elements().end(), [&](const doc::Element& e) { return e.id() != el.id() && e.name() == n; });
    };
    el.name() = doc::uniqueName(base, taken);
}

Result<std::vector<std::string>> DrawingApi::addModelMarks(const std::string& sheetId, const std::vector<std::string>& views) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireDrawing(); !s) return s.error();
    const int si = self().doc().active().sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    const auto marks = drawing::modelMarks(self().doc(), self().doc().active(), self().doc().active().sheets()[size_t(si)], models, views);
    std::vector<std::string> ids;
    if (marks.empty()) return ids;
    doc::Document nd = self().doc();
    doc::Sheet& sh = nd.active().sheets()[size_t(si)];
    for (auto m : marks) {
        m.id = doc::allocate(nd, doc::IdKind::Mark);
        ids.push_back(m.id);
        sh.marks().push_back(std::move(m));
    }
    auto r = withSheetJson(nd, size_t(si), doc::sheetToJsonValue(sh));
    if (!r) return r.error();
    if (auto s = self().commit(std::move(*r), "undo.modelMarks", {}, ids.front()); !s) return s.error();
    return ids;
}

Result<std::vector<drawing::MarkPreview>> DrawingApi::unplacedMarks(const std::string& sheetId, const std::vector<std::string>& views) const {
    const auto& el = self().doc().active();
    if (!el.isDrawing()) return notDrawing(el.id());
    const int si = el.sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    std::set<std::string> only;
    for (const auto& v : views)
        if (el.sheets()[size_t(si)].viewIndex(v) >= 0) only.insert(v);
    std::string key;
    const uint64_t revision = self().revision();
    uint64_t presentation = 0;
    {
        std::lock_guard lk(self().undimMu_);
        key = undimKey(sheetId, only, ms);
        presentation = self().undimCache_.presentation;
    }
    std::optional<UndimBasis> basis;
    auto basisNow = [&] {
        return undimBasis(self().doc(), el, size_t(si), only, ms.get(), self().linksEpoch(), self().selfPath(), composedSheet(size_t(si), ms));
    };
    if (auto hit = undimLookup(self(), key, &UndimEntry::marks, ms, basisNow, basis)) return std::move(*hit);
    if (!basis) basis = basisNow();
    ++self().undimComputed_;
    auto out = unplacedMarksNow(el, size_t(si), ms, views, only);
    undimStore(self(), key, &UndimEntry::marks, ms, revision, presentation, std::move(*basis), out);
    return out;
}

std::vector<drawing::MarkPreview> DrawingApi::unplacedMarksNow(const doc::Element& el, size_t si,
                                                           const std::shared_ptr<const std::map<std::string, regen::DrawingModel>>& ms,
                                                           const std::vector<std::string>& views, const std::set<std::string>& only) const {
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    std::vector<drawing::MarkPreview> out;
    auto marks = drawing::modelMarks(self().doc(), el, el.sheets()[size_t(si)], models, views);
    for (auto& b : drawing::balloonMarks(self().doc(), el, el.sheets()[size_t(si)], models, views)) marks.push_back(std::move(b));
    if (!only.empty())
        marks.erase(std::remove_if(marks.begin(), marks.end(), [&](const doc::SheetMark& m) { return !only.count(m.view); }), marks.end());
    if (marks.empty()) return out;
    doc::Element tmp = el;
    doc::Sheet& sh = tmp.sheets()[size_t(si)];
    for (size_t i = 0; i < marks.size(); ++i) {
        doc::SheetMark m = marks[i];
        m.id = "unplaced:" + std::to_string(i);
        sh.marks().push_back(std::move(m));
    }
    const auto g = drawing::composeSheet(self().doc(), tmp, sh, models);
    for (size_t i = 0; i < marks.size(); ++i) {
        const std::string id = "unplaced:" + std::to_string(i);
        const auto it = std::find_if(g.marks.begin(), g.marks.end(), [&](const drawing::MarkPlacement& p) { return p.mark == id; });
        if (it == g.marks.end()) continue;
        drawing::MarkPreview p{marks[i], {}};
        for (const auto& pr : g.primitives)
            if (std::find(it->roles.begin(), it->roles.end(), pr.role) != it->roles.end()) p.primitives.push_back(pr);
        if (!p.primitives.empty()) out.push_back(std::move(p));
    }
    return out;
}

Result<std::string> DrawingApi::addModelMark(const std::string& sheetId, const doc::SheetMark& mark) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireDrawing(); !s) return s.error();
    const int si = self().doc().active().sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    const doc::Sheet& sheet = self().doc().active().sheets()[size_t(si)];
    const doc::DismissedMark key = drawing::markKey(sheet, mark);
    const auto marks = mark.kind == "balloon" ? drawing::balloonMarks(self().doc(), self().doc().active(), sheet, models, {mark.view})
                                              : drawing::modelMarks(self().doc(), self().doc().active(), sheet, models, {mark.view});
    const auto it = std::find_if(marks.begin(), marks.end(), [&](const doc::SheetMark& m) { return drawing::markKey(sheet, m) == key; });
    if (it == marks.end()) return invalidDefinition("mark", "/source");
    doc::Document nd = self().doc();
    doc::Sheet& sh = nd.active().sheets()[size_t(si)];
    doc::SheetMark m = *it;
    m.id = doc::allocate(nd, doc::IdKind::Mark);
    const std::string id = m.id;
    sh.marks().push_back(std::move(m));
    auto r = withSheetJson(nd, size_t(si), doc::sheetToJsonValue(sh));
    if (!r) return r.error();
    if (auto s = self().commit(std::move(*r), "undo.modelMarks", {}, id); !s) return s.error();
    return id;
}

Result<std::optional<BalloonRow>> DrawingApi::balloonRowNumber(const std::string& sheetId, const std::string& view,
                                                              const std::string& source) const {
    const auto& el = self().doc().active();
    if (!el.isDrawing()) return notDrawing(el.id());
    const int si = el.sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    const auto t = drawing::balloonOfRow(self().doc(), el, el.sheets()[size_t(si)], view, source, models);
    if (!t) return std::optional<BalloonRow>();
    return std::optional<BalloonRow>(BalloonRow{.id = t->mark, .sheet = t->sheet, .number = t->number});
}

Result<PlacedBalloons> DrawingApi::addAllBalloons(const std::string& sheetId, const std::vector<std::string>& views, bool grouped) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireDrawing(); !s) return s.error();
    const int si = self().doc().active().sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    auto all = drawing::allBalloons(self().doc(), self().doc().active(), self().doc().active().sheets()[size_t(si)], models, views, grouped);
    PlacedBalloons out;
    out.missing = std::move(all.missing);
    if (all.marks.empty()) return out;
    doc::Document nd = self().doc();
    doc::Sheet& sh = nd.active().sheets()[size_t(si)];
    for (auto& m : all.marks) {
        m.id = doc::allocate(nd, doc::IdKind::Mark);
        out.marks.push_back(m.id);
        sh.marks().push_back(std::move(m));
    }
    auto r = withSheetJson(nd, size_t(si), doc::sheetToJsonValue(sh));
    if (!r) return r.error();
    if (auto s = self().commit(std::move(*r), "undo.modelMarks", {}, out.marks.front()); !s) return s.error();
    return out;
}

Status DrawingApi::setDrawingRestRoughness(const std::string& sheetId, const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    const int si = self().doc().active().sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    auto bad = [](const char* key) { return invalidDefinition(key, std::string("/") + key); };
    if (!def.is_null() && !doc::restRoughnessViolation(def).empty()) return bad("def");
    doc::Document nd = self().doc();
    doc::Element& el = nd.active();
    doc::Sheet& sh = el.sheets()[size_t(si)];
    auto it = std::find_if(sh.marks().begin(), sh.marks().end(), [](const doc::SheetMark& m) { return m.kind == "restRoughness"; });
    std::string label;
    if (def.is_null()) {
        if (it == sh.marks().end() || !it->local) return okStatus();
        const auto t = drawing::viewTriad(sh, it->view);
        std::shared_ptr<const SessionModels::Models> ms;
        {
            std::lock_guard lk(self().mu_);
            ms = self().drawingModels_;
        }
        SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
        const doc::Element* model = t ? drawing::viewModelElement(nd, *t->base, &models) : nullptr;
        if (model && model->restRoughness()) {
            it->local = false;
            it->def.reset();
            label = "undo.updateMark";
        } else {
            sh.marks().erase(it);
            label = "undo.deleteMark";
        }
    } else if (it != sh.marks().end()) {
        if (it->local && it->def && *it->def == doc::canonicalRestRoughness(def)) return okStatus();
        it->local = true;
        it->def = doc::canonicalRestRoughness(def);
        label = "undo.updateMark";
    } else {
        std::string view;
        for (const auto& v : sh.views())
            if (v.pmi() && view.empty()) view = v.id();
        if (view.empty()) return bad("view");
        doc::SheetMark m;
        m.kind = "restRoughness";
        m.view = view;
        m.local = true;
        m.def = doc::canonicalRestRoughness(def);
        m.id = doc::allocate(nd, doc::IdKind::Mark);
        sh.marks().push_back(std::move(m));
        label = "undo.addMark";
    }
    auto r = withSheetJson(nd, size_t(si), doc::sheetToJsonValue(sh));
    if (!r) return r.error();
    r->counters() = nd.counters();
    return self().commit(std::move(*r), label, {}, sheetId);
}

Result<std::optional<PartPick>> DrawingApi::partAt(const std::string& sheetId, const Point2& point, const std::string& view) const {
    const auto& el = self().doc().active();
    if (!el.isDrawing()) return notDrawing(el.id());
    const int si = el.sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    const drawing::SheetGraphics g = composedSheet(size_t(si), ms);
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    const doc::Sheet& sh = el.sheets()[size_t(si)];
    for (auto it = g.placements.rbegin(); it != g.placements.rend(); ++it) {
        if (!view.empty() && it->view != view) continue;
        const Point2 q = it->toView(point);
        if (const auto p = drawing::partAtPoint(sh, it->view, q, models)) return std::optional<PartPick>(PartPick{.view = it->view, .source = p->source, .instance = p->instance, .target = q});
    }
    return std::optional<PartPick>();
}

Result<std::string> DrawingApi::addMark(const std::string& sheetId, const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireDrawing(); !s) return s.error();
    const int si = self().doc().active().sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    if (auto s = checkNoIdName(def); !s) return s.error();
    auto bad = [](const char* key) { return invalidDefinition(key, std::string("/") + key); };
    const std::string kind0 = def.is_object() ? def.value("kind", std::string()) : std::string();
    if (kind0 == "edgeMark" || kind0 == "centerHole" || kind0 == "massCenter" || kind0 == "massCenterLine" || kind0 == "holeCallout") {
        const bool onFace = kind0 == "edgeMark" || kind0 == "centerHole" || kind0 == "holeCallout";
        const bool line = kind0 == "massCenterLine";
        for (auto it = def.begin(); it != def.end(); ++it) {
            const std::string& key = it.key();
            const bool ok = key == "kind" || key == "view" || key == "position" || (onFace && key == "source") ||
                            (onFace && kind0 != "holeCallout" && key == "text") ||
                            (kind0 == "edgeMark" && key == "target") || (kind0 == "centerHole" && key == "forbidden") ||
                            (line && (key == "source" || key == "direction"));
            if (!ok) return bad(key.c_str());
        }
        const doc::Sheet& sh0 = self().doc().active().sheets()[size_t(si)];
        if (sh0.viewIndex(def.value("view", std::string())) < 0) return bad("view");
        if ((onFace || line) && (!def.contains("source") || !def["source"].is_string() || def["source"].get<std::string>().empty()))
            return bad("source");
        if (line) {
            if (def.contains("direction") && def["direction"] != "horizontal" && def["direction"] != "vertical") return bad("direction");
            const auto t = drawing::viewTriad(sh0, def["view"].get<std::string>());
            const int ei = t && t->base->refFile().empty() ? self().doc().elementIndex(t->base->refElement()) : -1;
            if (ei < 0 || !self().doc().elements()[size_t(ei)].isAssembly()) return bad("view");
            const std::string path = def["source"].get<std::string>();
            const std::string top = path.substr(0, path.find('/'));
            const auto& ins = self().doc().elements()[size_t(ei)].instances();
            if (std::none_of(ins.begin(), ins.end(), [&](const doc::Instance& in) { return in.id() == top; })) return bad("source");
        }
        if (def.contains("text") && !def["text"].is_string()) return bad("text");
        if (def.contains("forbidden") && (def["forbidden"] != true || def.contains("text"))) return bad("forbidden");
        if (kind0 == "holeCallout") {
            std::shared_ptr<const SessionModels::Models> ms;
            {
                std::lock_guard lk(self().mu_);
                ms = self().drawingModels_;
            }
            SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
            const auto t = drawing::contract::holeCalloutText(self().doc(), self().doc().active(), sh0, def["view"].get<std::string>(),
                                                              def["source"].get<std::string>(), models);
            if (!t && (t.error().code == "DRAWING_HOLE_CALLOUT_NOT_HOLE" || t.error().code == "DRAWING_MARK_SOURCE_LOST")) return t.error();
        }
        doc::Document nd = self().doc();
        Json m = def;
        m["id"] = doc::allocate(nd, doc::IdKind::Mark);
        const std::string id = m["id"].get<std::string>();
        Json sj = doc::sheetToJsonValue(nd.active().sheets()[size_t(si)]);
        if (!sj.contains("marks")) sj["marks"] = Json::array();
        sj["marks"].push_back(m);
        auto r = withSheetJson(nd, size_t(si), sj);
        if (!r) return r.error();
        r->counters() = nd.counters();
        if (auto s = self().commit(std::move(*r), "undo.addMark", {}, id); !s) return s.error();
        return id;
    }
    if (def.is_object() && (def.value("kind", std::string()) == "balloon" || def.value("kind", std::string()) == "partsList")) {
        const bool balloon = def["kind"] == "balloon";
        for (auto it = def.begin(); it != def.end(); ++it)
            if (it.key() != "kind" && it.key() != "position" && !(balloon && (it.key() == "view" || it.key() == "source" || it.key() == "target")))
                return bad(it.key().c_str());
        const doc::Sheet& sh0 = self().doc().active().sheets()[size_t(si)];
        if (balloon) {
            if (!def.contains("source") || !def["source"].is_string() || def["source"].get<std::string>().empty()) return bad("source");
            const std::string view = def.value("view", std::string());
            const auto t = drawing::viewTriad(sh0, view);
            if (sh0.viewIndex(view) < 0 || !t) return bad("view");
            const int ei = t->base->refFile().empty() ? self().doc().elementIndex(t->base->refElement()) : -1;
            if (ei < 0 || !self().doc().elements()[size_t(ei)].isAssembly()) return Error("DRAWING_BALLOON_NOT_ASSEMBLY").with("view", view);
            std::shared_ptr<const SessionModels::Models> ms;
            {
                std::lock_guard lk(self().mu_);
                ms = self().drawingModels_;
            }
            SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
            if (def.contains("target")) {
                const Json& tg = def["target"];
                if (!tg.is_array() || tg.size() != 2 || !tg[0].is_number() || !tg[1].is_number()) return bad("target");
                doc::SheetMark probe;
                probe.kind = "balloon";
                probe.view = view;
                probe.source = def["source"].get<std::string>();
                if (!drawing::balloonTargetOnPart(self().doc(), sh0, probe, Point2(tg[0].get<double>(), tg[1].get<double>()), models))
                    return Error("DRAWING_MARK_TARGET_OFF_PART").with("source", probe.source).at("/target");
            }
        }
        if (!balloon)
            if (const auto pa = partsListAssemblyOf(self().doc().active(), sh0))
                for (const auto& sh : self().doc().active().sheets())
                    for (const auto& mk : sh.marks())
                        if (mk.kind == "partsList" && partsListAssemblyOf(self().doc().active(), sh) == pa)
                            return Error("DRAWING_PARTS_LIST_EXISTS").with("mark", mk.id).with("sheetId", sh.id()).with("assembly", pa->element);
        doc::Document nd = self().doc();
        Json m = def;
        m["id"] = doc::allocate(nd, doc::IdKind::Mark);
        const std::string id = m["id"].get<std::string>();
        Json sj = doc::sheetToJsonValue(nd.active().sheets()[size_t(si)]);
        if (!sj.contains("marks")) sj["marks"] = Json::array();
        sj["marks"].push_back(m);
        auto r = withSheetJson(nd, size_t(si), sj);
        if (!r) return r.error();
        r->counters() = nd.counters();
        if (auto s = self().commit(std::move(*r), "undo.addMark", {}, id); !s) return s.error();
        return id;
    }
    if (!def.is_object() || def.value("kind", std::string()) != "annotation") return bad("kind");
    if (def.contains("source")) return bad("source");
    if (!def.contains("def") || !def["def"].is_object()) return bad("def");
    const std::string type = def["def"].value("type", std::string());
    if ((type != "roughness" && type != "geometric" && type != "datum") || !def["def"].contains("face") || !def["def"]["face"].is_string())
        return bad("def");
    if (self().doc().active().sheets()[size_t(si)].viewIndex(def.value("view", std::string())) < 0) return bad("view");
    doc::Document nd = self().doc();
    Json m = def;
    m["local"] = true;
    m["id"] = doc::allocate(nd, doc::IdKind::Mark);
    const std::string id = m["id"].get<std::string>();
    Json sj = doc::sheetToJsonValue(nd.active().sheets()[size_t(si)]);
    if (!sj.contains("marks")) sj["marks"] = Json::array();
    sj["marks"].push_back(m);
    auto r = withSheetJson(nd, size_t(si), sj);
    if (!r) return r.error();
    r->counters() = nd.counters();
    if (auto s = self().commit(std::move(*r), "undo.addMark", {}, id); !s) return s.error();
    return id;
}

Status DrawingApi::updateMark(const std::string& id, const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    const Located at = locateMark(self().doc().active(), id);
    if (at.sheet < 0) return notFound(id);
    if (auto s = checkNoIdName(def); !s) return s;
    for (const char* key : {"kind", "source"})
        if (def.is_object() && def.contains(key)) return invalidDefinition(key, std::string("/") + key);
    Json patch = def;
    if (def.is_object() && def.contains("view")) {
        const doc::Sheet& sh = self().doc().active().sheets()[size_t(at.sheet)];
        const doc::SheetMark& m = sh.marks()[size_t(at.view)];
        if (!def["view"].is_string()) return invalidDefinition("view", "/view");
        const std::string to = def["view"].get<std::string>();
        if (to != m.view) {
            std::shared_ptr<const SessionModels::Models> ms;
            {
                std::lock_guard lk(self().mu_);
                ms = self().drawingModels_;
            }
            SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
            if (!drawing::annotationViewAllowed(self().doc(), sh, m, to, models)) return invalidDefinition("view", "/view");
            if (patch.contains("target") && !patch["target"].is_null()) return invalidDefinition("target", "/target");
            if (!patch.contains("position")) patch["position"] = nullptr;
            patch["target"] = nullptr;
        } else {
            patch.erase("view");
        }
    }
    {
        const doc::Sheet& sh = self().doc().active().sheets()[size_t(at.sheet)];
        const doc::SheetMark& m = sh.marks()[size_t(at.view)];
        if (patch.is_object() && patch.contains("local")) {
            const bool on = patch["local"].is_boolean() && patch["local"].get<bool>();
            if (!on) {
                if (m.source.empty()) return invalidDefinition("local", "/local");
                patch["local"] = nullptr;
                patch["def"] = nullptr;
            } else if (!m.local && !patch.contains("def")) {
                const Json* a = nullptr;
                if (const auto t = drawing::viewTriad(sh, m.view); t && t->base->refFile().empty())
                    if (const int ei = self().doc().elementIndex(t->base->refElement()); ei >= 0)
                        for (const auto& x : self().doc().elements()[size_t(ei)].annotations())
                            if (x.value("id", std::string()) == m.source) a = &x;
                if (!a || m.kind != "annotation") return invalidDefinition("local", "/local");
                Json copy = *a;
                copy.erase("id");
                patch["def"] = copy;
            }
        } else if (patch.is_object() && patch.contains("def") && !m.local) {
            return invalidDefinition("def", "/def");
        }
    }
    if (patch.is_object() && patch.contains("target") && !patch["target"].is_null()) {
        const doc::Sheet& sh = self().doc().active().sheets()[size_t(at.sheet)];
        const doc::SheetMark& m = sh.marks()[size_t(at.view)];
        const Json& t = patch["target"];
        if ((m.kind != "balloon" && m.kind != "annotation" && m.kind != "weld" && m.kind != "edgeMark") || !t.is_array() || t.size() != 2 ||
            !t[0].is_number() || !t[1].is_number())
            return invalidDefinition("target", "/target");
        std::shared_ptr<const SessionModels::Models> ms;
        {
            std::lock_guard lk(self().mu_);
            ms = self().drawingModels_;
        }
        SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
        const Point2 q(t[0].get<double>(), t[1].get<double>());
        const bool on = m.kind == "edgeMark" ? true
                        : m.kind == "balloon"      ? drawing::balloonTargetOnPart(self().doc(), sh, m, q, models)
                        : m.kind == "annotation" ? drawing::annotationTargetOnFace(self().doc(), sh, m, q, models)
                                                 : drawing::weldTargetOnSeam(self().doc(), sh, m, q, models);
        if (!on)
            return Error("DRAWING_MARK_TARGET_OFF_PART").with("source", m.source).at("/target");
    }
    Json sj = doc::sheetToJsonValue(self().doc().active().sheets()[size_t(at.sheet)]);
    mergePatch(sj["marks"][size_t(at.view)], patch);
    auto r = withSheetJson(self().doc(), size_t(at.sheet), sj);
    if (!r) {
        Error e = r.error();
        if (e.path) {
            const std::string mp = "/marks/" + std::to_string(at.view);
            e.path = e.path->rfind(mp, 0) == 0 ? std::optional<std::string>(e.path->substr(mp.size())) : std::nullopt;
            if (e.path && e.path->empty()) e.path.reset();
        }
        return e;
    }
    return self().commit(std::move(*r), "undo.updateMark", {}, id);
}

Status DrawingApi::deleteMark(const std::string& id) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    const Located at = locateMark(self().doc().active(), id);
    if (at.sheet < 0) return notFound(id);
    doc::Document nd = self().doc();
    doc::Element& el = nd.active();
    auto& list = el.sheets()[size_t(at.sheet)].marks();
    list.erase(list.begin() + at.view);
    return self().commit(std::move(nd), "undo.deleteMark", {}, id);
}

Result<std::vector<std::string>> DrawingApi::deleteLostSheetObjects(const std::string& sheetId) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireDrawing(); !s) return s.error();
    const int si = self().doc().active().sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    auto g = sheetGraphics(sheetId);
    if (!g) return g.error();
    const doc::Sheet& sh = self().doc().active().sheets()[size_t(si)];
    const std::set<std::string> lost = drawing::lostObjects(self().doc(), sh, *g);
    std::vector<std::string> out;
    for (const auto& x : sh.dimensions())
        if (lost.count(x.id)) out.push_back(x.id);
    for (const auto& x : sh.constructions())
        if (lost.count(x.id)) out.push_back(x.id);
    for (const auto& x : sh.marks())
        if (lost.count(x.id)) out.push_back(x.id);
    for (const auto& x : sh.texts())
        if (lost.count(x.id())) out.push_back(x.id());
    if (out.empty()) return out;
    doc::Document nd = self().doc();
    doc::Sheet& ns = nd.active().sheets()[size_t(si)];
    std::erase_if(ns.dimensions(), [&](const doc::SheetDimension& x) { return lost.count(x.id) > 0; });
    eraseConstructions(ns, [&](const doc::SheetConstruction& x) { return lost.count(x.id) > 0; });
    std::erase_if(ns.marks(), [&](const doc::SheetMark& x) { return lost.count(x.id) > 0; });
    std::erase_if(ns.texts(), [&](const doc::SheetText& x) { return lost.count(x.id()) > 0; });
    if (auto s = self().commit(std::move(nd), "undo.deleteLostSheetObjects", {}, sheetId); !s) return s.error();
    return out;
}

std::set<std::string> DrawingApi::lostSheetObjects(const std::string& sheetId, const drawing::SheetGraphics& built) const {
    const doc::Element& el = self().doc().active();
    const int si = el.isDrawing() ? el.sheetIndex(sheetId) : -1;
    if (si < 0) return {};
    return drawing::lostObjects(self().doc(), el.sheets()[size_t(si)], built);
}

bool DrawingApi::sheetHasAssemblyView(const std::string& sheetId) const {
    const auto& el = self().doc().active();
    const int si = el.isDrawing() ? el.sheetIndex(sheetId) : -1;
    if (si < 0) return false;
    const doc::Sheet& sh = el.sheets()[size_t(si)];
    for (const auto& v : sh.views()) {
        const doc::DrawingView* base = doc::chainBaseView(sh, v.id());
        if (!base) continue;
        const doc::Document* D =
            base->refFile().empty() ? &self().doc() : linkedDocument(&self().links(), regen::linkPath(regen::parentDir(self().selfPath()), base->refFile()));
        const int ei = D ? D->elementIndex(base->refElement()) : -1;
        if (ei >= 0 && D->elements()[size_t(ei)].isAssembly()) return true;
    }
    return false;
}

bool DrawingApi::sheetPartsListPossible(const std::string& sheetId) const {
    const auto& el = self().doc().active();
    const int si = el.isDrawing() ? el.sheetIndex(sheetId) : -1;
    return si >= 0 && partsListAssemblyOf(el, el.sheets()[size_t(si)]).has_value();
}

std::optional<drawing::PartsListAssembly> DrawingApi::partsListAssemblyOf(const doc::Element& drawing, const doc::Sheet& sheet) const {
    return drawing::partsListAssembly(self().doc(), drawing, sheet, [this](const std::string& file) {
        return linkedDocument(&self().links(), regen::linkPath(regen::parentDir(self().selfPath()), file));
    });
}

Result<std::vector<drawing::ViewEntity>> DrawingApi::viewEntities(const std::string& sheetId, const std::string& viewId) const {
    const auto& el = self().doc().active();
    if (!el.isDrawing()) return notDrawing(el.id());
    const int si = el.sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    return drawing::viewEntities(self().doc(), el, el.sheets()[size_t(si)], viewId, models);
}

Json DrawingApi::viewDefinition(const std::string& viewId) const {
    for (const auto& sh : self().doc().active().sheets())
        for (const auto& v : sh.views())
            if (v.id() == viewId) return doc::viewToJsonValue(v);
    return nullptr;
}

std::optional<double> DrawingApi::localSectionOffset(const std::string& sheetId, const std::string& viewId, const std::string& otherId,
                                                  const Point2& sheetPoint) const {
    const auto& el = self().doc().active();
    if (!el.isDrawing()) return std::nullopt;
    const int si = el.sheetIndex(sheetId);
    if (si < 0) return std::nullopt;
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    return drawing::localSectionOffset(el.sheets()[size_t(si)], viewId, otherId, sheetPoint, models);
}

Result<drawing::DimensionPreview> DrawingApi::previewDimension(const std::string& sheetId, const doc::SheetDimension& a,
                                                            const std::optional<Point2>& cursor) const {
    const auto& el = self().doc().active();
    if (!el.isDrawing()) return notDrawing(el.id());
    const int si = el.sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    const std::string font = drawing::drawingFont(el);
    const drawing::DrawingFontScope fontScope(font);
    auto r = drawing::previewDimension(self().doc(), el, el.sheets()[size_t(si)], a, cursor, models);
    if (r) drawing::applyDrawingFont(r->primitives, font);
    return r;
}

Result<std::vector<drawing::ViewMeasureItem>> DrawingApi::measureView(const std::string& sheetId, const std::string& viewId,
                                                                   const std::vector<doc::DimensionRef>& refs) const {
    const auto& el = self().doc().active();
    if (!el.isDrawing()) return notDrawing(el.id());
    const int si = el.sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    return drawing::measureViewLines(self().doc(), el, el.sheets()[size_t(si)], viewId, refs, models);
}

regen::StatePtr DrawingApi::cutModelState(const std::string& f, const std::string& e) {
    const std::string abs = f.empty() ? std::string() : regen::linkPath(regen::parentDir(self().selfPath()), f);
    {
        std::lock_guard lk(self().mu_);
        if (self().drawingModels_)
            if (const auto it = self().drawingModels_->find(regen::drawingModelKey(abs, e)); it != self().drawingModels_->end())
                return it->second.state;
    }
    const doc::Document* D = &self().doc();
    std::string path = self().selfPath();
    if (!f.empty()) {
        D = linkedDocument(&self().links(), abs);
        if (!D) return nullptr;
        path = abs;
    }
    const int ei = D->elementIndex(e);
    if (ei < 0 || D->elements()[size_t(ei)].kind() != "part") return nullptr;
    doc::Document pd = *D;
    pd.activeElement() = e;
    regen::Rebuild rg(self().k_);
    auto r = rg.regenerate(pd, self().revision(), nullptr, false, &self().links(), path);
    return r ? r->final : nullptr;
}

std::vector<CutPlanPart> DrawingApi::cutPlanParts() const {
    std::vector<CutPlanPart> out;
    const doc::Element& el = self().doc().active();
    if (!el.isDrawing() || !drawing::isCutPlan(el)) return out;
    for (const auto& sh : el.sheets())
        for (const auto& v : sh.views()) {
            if (v.kind() != "base") continue;
            auto it = std::find_if(out.begin(), out.end(), [&](const CutPlanPart& p) { return p.file == v.refFile() && p.element == v.refElement(); });
            if (it == out.end()) {
                CutPlanPart p{v.refFile(), v.refElement(), v.refElement(), 0};
                const std::string abs = v.refFile().empty() ? std::string() : regen::linkPath(regen::parentDir(self().selfPath()), v.refFile());
                if (const doc::Element* m = modelElement(self().doc(), &self().links(), abs, v.refElement())) p.name = m->name();
                out.push_back(std::move(p));
                it = out.end() - 1;
            }
            ++it->views;
        }
    return out;
}

Result<CutNestResult> DrawingApi::nestCutPlan(const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireDrawing(); !s) return s.error();
    const doc::Element& el0 = self().doc().active();
    if (!drawing::isCutPlan(el0)) return invalidDefinition("not a cut plan");
    if (!def.is_object()) return invalidDefinition("object expected");
    auto number = [&](const char* key, double dflt, bool positive) -> Result<double> {
        if (!def.contains(key)) return dflt;
        const Json& v = def[key];
        if (!v.is_number() || !std::isfinite(v.get<double>()) || (positive ? !(v.get<double>() > 0) : !(v.get<double>() >= 0)))
            return invalidDefinition(std::string(key) + (positive ? " > 0 expected" : " >= 0 expected"), std::string("/") + key);
        return v.get<double>();
    };
    auto W = number("width", drawing::CUT_SHEET_W, true);
    if (!W) return W.error();
    auto H = number("height", drawing::CUT_SHEET_H, true);
    if (!H) return H.error();
    auto gap = number("gap", drawing::CUT_NEST_GAP_MM, false);
    if (!gap) return gap.error();
    auto margin = number("margin", drawing::CUT_NEST_MARGIN_MM, false);
    if (!margin) return margin.error();
    for (const auto& sh : el0.sheets())
        for (const auto& v : sh.views())
            if (v.kind() != "base") return Error("DRAWING_CUT_VIEW_KIND").with("id", v.id());
    const std::vector<CutPlanPart> parts = cutPlanParts();
    std::vector<size_t> count(parts.size());
    for (size_t i = 0; i < parts.size(); ++i) count[i] = parts[i].views;
    if (def.contains("quantities")) {
        const Json& q = def["quantities"];
        if (!q.is_array()) return invalidDefinition("array expected", "/quantities");
        std::vector<bool> seen(parts.size(), false);
        for (size_t i = 0; i < q.size(); ++i) {
            const std::string at = "/quantities/" + std::to_string(i);
            const Json& e = q[i];
            if (!e.is_object() || !e.contains("element") || !e["element"].is_string() || (e.contains("file") && !e["file"].is_string()) ||
                !e.contains("count") || !e["count"].is_number_integer() || e["count"].get<long long>() < 0)
                return invalidDefinition("{element, file?, count >= 0} expected", at);
            const std::string file = e.value("file", std::string()), element = e["element"].get<std::string>();
            const auto it = std::find_if(parts.begin(), parts.end(), [&](const CutPlanPart& p) { return p.file == file && p.element == element; });
            if (it == parts.end()) return invalidDefinition("the part is not on the cut plan", at);
            const size_t pi = size_t(it - parts.begin());
            if (seen[pi]) return invalidDefinition("the part is given twice", at);
            seen[pi] = true;
            count[pi] = size_t(e["count"].get<long long>());
        }
    }
    const std::string font = drawing::drawingFontFor(font::DrawingStandard::Gost);
    struct Part {
        drawing::CutPart cut;
        double w = 0, h = 0;
        drawing::NestShape shape;
    };
    std::vector<Part> ps;
    for (size_t i = 0; i < parts.size(); ++i) {
        auto cp = drawing::cutPart(self().k_, cutModelState(parts[i].file, parts[i].element), nullptr, parts[i].element, parts[i].file);
        if (!cp) return cp.error();
        Part p{std::move(*cp)};
        const std::string abs = parts[i].file.empty() ? std::string() : regen::linkPath(regen::parentDir(self().selfPath()), parts[i].file);
        std::string material;
        if (const doc::Element* m = modelElement(self().doc(), &self().links(), abs, parts[i].element); m && m->material() && m->material()->is_object())
            material = m->material()->value("name", std::string());
        const auto lw = drawing::textWidth(drawing::cutLabel(material, p.cut.thickness), drawing::CUT_LABEL_MM, font);
        const Point2 b = p.cut.max - p.cut.min;
        p.w = std::max(b.x(), lw ? *lw : 0.0);
        p.h = b.y() + drawing::CUT_LABEL_GAP_MM + drawing::CUT_LABEL_MM;
        p.shape = drawing::nestShape(p.cut, lw ? *lw : 0.0);
        ps.push_back(std::move(p));
    }
    std::vector<std::vector<size_t>> groups;
    for (size_t i = 0; i < ps.size(); ++i) {
        if (count[i] == 0) continue;
        auto g = std::find_if(groups.begin(), groups.end(), [&](const std::vector<size_t>& gr) {
            return std::abs(ps[gr.front()].cut.thickness - ps[i].cut.thickness) <= drawing::CUT_THICKNESS_TOL;
        });
        if (g == groups.end()) groups.push_back({i});
        else g->push_back(i);
    }
    struct Placed {
        size_t part;
        Point2 position;
        double angle = 0;
    };
    std::vector<std::vector<Placed>> sheets;
    std::vector<drawing::NestShape> shapes;
    for (const auto& p : ps) shapes.push_back(p.shape);
    for (const auto& gr : groups) {
        std::vector<drawing::NestItem> items;
        for (const size_t pi : gr)
            for (size_t c = 0; c < count[pi]; ++c) {
                const drawing::NestItem it{ps[pi].w, ps[pi].h, pi, c};
                if (!drawing::nestFitsTurned(it, *W, *H, *margin))
                    return Error("DRAWING_CUT_NEST_TOO_BIG")
                        .with("element", parts[pi].element)
                        .with("width", it.w)
                        .with("height", it.h)
                        .with("sheetWidth", *W)
                        .with("sheetHeight", *H);
                items.push_back(it);
            }
        const drawing::NestTurnLayout lay = drawing::nestContours(shapes, items, *W, *H, *gap, *margin);
        const size_t base = sheets.size();
        sheets.resize(base + lay.sheets);
        for (const auto& pl : lay.places) sheets[base + pl.sheet].push_back({items[pl.item].part, pl.center, 90.0 * pl.turns});
    }
    doc::Document nd = self().doc();
    doc::Element& el = nd.active();
    const std::vector<doc::Sheet> old = el.sheets();
    std::vector<std::vector<doc::DrawingView>> pool(parts.size());
    for (const auto& sh : old)
        for (const auto& v : sh.views()) {
            const auto it = std::find_if(parts.begin(), parts.end(), [&](const CutPlanPart& p) { return p.file == v.refFile() && p.element == v.refElement(); });
            pool[size_t(it - parts.begin())].push_back(v);
        }
    std::vector<size_t> used(parts.size(), 0);
    std::vector<doc::Sheet> out;
    std::vector<std::pair<size_t, size_t>> fresh;
    for (size_t si = 0; si < sheets.size(); ++si) {
        doc::Sheet sh;
        if (si < old.size()) sh = old[si];
        else {
            const doc::Sheet& last = out.empty() ? old.back() : out.back();
            sh = doc::Sheet{};
            sh.format() = last.format();
            sh.orientation() = last.orientation();
            sh.scale() = last.scale();
            sh.scaleManual() = last.scaleManual();
        }
        sh.views().clear();
        sh.cutSize() = std::array<double, 2>{*W, *H};
        for (const auto& pl : sheets[si]) {
            doc::DrawingView v = pool[pl.part].front();
            if (used[pl.part] < pool[pl.part].size()) {
                const auto& was = pool[pl.part][used[pl.part]];
                v.id() = was.id();
                v.name() = was.name();
            } else {
                v.id().clear();
                fresh.push_back({si, sh.views().size()});
            }
            ++used[pl.part];
            v.position() = {pl.position.x(), pl.position.y()};
            v.cutAngle() = pl.angle;
            sh.views().push_back(std::move(v));
        }
        out.push_back(std::move(sh));
    }
    for (size_t si = sheets.size(); si < old.size(); ++si)
        if (!old[si].texts().empty() || !old[si].tables().empty()) {
            doc::Sheet sh = old[si];
            sh.views().clear();
            out.push_back(std::move(sh));
        }
    if (out.empty()) {
        doc::Sheet sh = old.front();
        sh.views().clear();
        out.push_back(std::move(sh));
    }
    el.sheets() = out;
    for (auto& sh : el.sheets())
        if (sh.id().empty()) {
            sh.id() = doc::allocate(nd, doc::IdKind::Sheet);
            sh.name() = doc::defaultSheetName(el);
        }
    for (const auto& [si, vi] : fresh) {
        auto& v = el.sheets()[si].views()[vi];
        v.id() = doc::allocate(nd, doc::IdKind::View);
        v.name().clear();
        v.name() = doc::defaultViewName(el);
    }
    for (auto& sh : el.sheets()) {
        const auto was = std::find_if(old.begin(), old.end(), [&](const doc::Sheet& o) { return o.id() == sh.id(); });
        if (was == old.end()) continue;
        std::set<std::string> gone;
        for (const auto& v : was->views())
            if (sh.viewIndex(v.id()) < 0) gone.insert(v.id());
        if (!gone.empty()) dropDependentsOf(*was, sh, gone);
    }
    CutNestResult res;
    for (size_t si = 0; si < sheets.size(); ++si) {
        CutNestSheet cs{el.sheets()[si].id(), sheets[si].size(), 0};
        for (const auto& pl : sheets[si]) {
            const Point2 b = ps[pl.part].cut.max - ps[pl.part].cut.min;
            cs.usage += b.x() * b.y();
        }
        cs.usage /= *W * *H;
        res.instances += cs.parts;
        res.sheets.push_back(std::move(cs));
    }
    if (auto s = self().commit(std::move(nd), "undo.nestCutPlan"); !s) return s.error();
    return res;
}

Status DrawingApi::updateDrawing(const Json& def) {
    self().drawingWarnings_.clear();
    if (auto s = self().checkNoDrag(); !s) return s;
    const doc::Element& el = self().doc().active();
    if (!el.isDrawing()) return notDrawing(el.id());
    const std::string id = el.id();
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    for (auto it = def.begin(); it != def.end(); ++it)
        if (it.key() != "standard" && it.key() != "projection" && it.key() != "sameWelds" && it.key() != "weldStandardInNotes" &&
            it.key() != "weldMassInNotes" && it.key() != "zones" && it.key() != "binding" && it.key() != "hatchNarrow" && it.key() != "hatchEdges" &&
            it.key() != "weldedSeparate" && it.key() != "cutSubassemblies" && it.key() != "bearingsFull" && it.key() != "weldsInNotes" && it.key() != "threadToStop" && it.key() != "weldsUnnumbered")
            return invalidDefinition(it.key() + " not allowed", "/" + it.key());
    auto r = applyElementFields(self().doc(), [&](Json& ej) { mergePatch(ej, def); });
    if (!r) return r.error();
    const int ei = self().doc().activeIndex();
    doc::Element& ne = r->elements()[size_t(ei)];
    if (drawing::projectionMethod(ne) != drawing::projectionMethod(el)) drawing::mirrorProjectedViews(ne);
    std::optional<Error> fixed;
    if (def.contains("projection") && !def["projection"].is_null() && drawing::projectionFixed(ne))
        fixed = Error("DRAWING_PROJECTION_FIXED").with("standard", ne.standard().value_or(std::string("gost")));
    if (auto s = self().commit(std::move(*r), "undo.updateDrawing", {}, id); !s) return s;
    if (fixed) self().drawingWarnings_.push_back(*fixed);
    return okStatus();
}

std::vector<Error> DrawingApi::commandWarnings() {
    std::vector<Error> out = std::move(self().drawingWarnings_);
    self().drawingWarnings_.clear();
    return out;
}

void DrawingApi::noteDimensionRefs(const std::string& dimId) {
    const doc::Element& el = self().doc().active();
    const Located at = locateDimension(el, dimId);
    if (at.sheet < 0) return;
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    const doc::Sheet& sheet = el.sheets()[size_t(at.sheet)];
    for (auto& e : drawing::dimensionRefErrors(self().doc(), el, sheet, sheet.dimensions()[size_t(at.view)], models))
        self().drawingWarnings_.push_back(std::move(e));
}

void DrawingApi::noteSectionWarnings(const std::string& viewId) {
    const doc::Element& el = self().doc().active();
    const Located at = locate(el, viewId);
    if (at.view < 0) return;
    const doc::Sheet& sheet = el.sheets()[size_t(at.sheet)];
    if (sheet.views()[size_t(at.view)].kind() != "section") return;
    std::shared_ptr<const SessionModels::Models> ms;
    {
        std::lock_guard lk(self().mu_);
        ms = self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    if (drawing::sectionMissesModelBox(sheet, viewId, models)) self().drawingWarnings_.push_back(Error("DRAWING_SECTION_MISSES").with("id", viewId));
    for (const auto& a : sheet.dimensions()) {
        if (a.view != viewId) continue;
        for (const auto& e : drawing::dimensionRefErrors(self().doc(), el, sheet, a, models)) {
            const std::string* detail = e.stringParam("detail");
            if (e.code == "DRAWING_DIM_BAD_REFS" && detail && *detail == "cut") {
                self().drawingWarnings_.push_back(Error("DRAWING_DIM_CUT_OFF").with("id", a.id));
                break;
            }
        }
    }
}

Result<std::vector<std::pair<std::string, Point2>>> DrawingApi::viewDragMoves(const std::string& sheetId, const std::vector<std::string>& views,
                                                                          const Point2& delta) const {
    if (!self().doc().active().isDrawing()) return Error("API_STATE_UNAVAILABLE");
    const int si = self().doc().active().sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    return drawing::viewDragMoves(self().doc().active().sheets()[size_t(si)], views, delta);
}

Result<std::vector<std::string>> DrawingApi::viewDragGroup(const std::string& sheetId, const std::vector<std::string>& dragged) const {
    if (!self().doc().active().isDrawing()) return Error("API_STATE_UNAVAILABLE");
    const int si = self().doc().active().sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    return drawing::viewDragGroup(self().doc().active().sheets()[size_t(si)], dragged);
}

Result<std::vector<std::string>> DrawingApi::contextViews(const std::string& sheetId, const std::vector<std::string>& selectedViews,
                                                       const std::string& object) const {
    if (!self().doc().active().isDrawing()) return Error("API_STATE_UNAVAILABLE");
    const int si = self().doc().active().sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    return drawing::contextViews(self().doc().active().sheets()[size_t(si)], selectedViews, object);
}

Result<bool> DrawingApi::viewChainExploded(const std::string& sheetId, const std::string& viewId) const {
    if (!self().doc().active().isDrawing()) return Error("API_STATE_UNAVAILABLE");
    const int si = self().doc().active().sheetIndex(sheetId);
    if (si < 0) return notFound(sheetId);
    const doc::DrawingView* b = doc::chainBaseView(self().doc().active().sheets()[size_t(si)], viewId);
    return b && b->exploded();
}

std::vector<std::string> DrawingApi::usedLetters() const {
    const doc::Document& d = self().doc();
    if (!d.active().isDrawing()) return {};
    auto ms = std::make_shared<SessionModels::Models>();
    {
        std::lock_guard lk(self().mu_);
        if (self().drawingModels_) *ms = *self().drawingModels_;
    }
    SessionModels models(self().k_, ms, self().selfPath(), self().projCache_, false, nullptr, &self().links());
    return drawing::usedLetters(d, d.active(), &models);
}

}
