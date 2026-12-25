// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sheet/sheet.h"
#include "api_sheet/weld_state.h"

#include "base_util/strings.h"
#include "doc/naming.h"
#include "drawing_annotate/welding.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_tessellation.h"
#include "kernel/kernel_topology.h"
#include "pmi/weld.h"
#include "regen/assembly_model.h"
#include "regen/inactive.h"
#include "regen/names.h"

#include <algorithm>
#include <map>
#include <set>

namespace construe::api {

using namespace sheet_detail;

namespace {

Error weldDefError(const std::string& name, const std::string& detail) {
    return Error("API_INVALID_DEFINITION").with("name", name).with("detail", detail).at("/" + name);
}

exchange::BodyMesh weldMesh(const kernel::Tessellation& t, const std::string& id, double chordTol) {
    exchange::BodyMesh m;
    m.bodyId = "weld:" + id;
    m.chordTol = chordTol;
    exchange::FaceRange fr{m.bodyId, 0, 0};
    for (const auto& f : t.faces) {
        const uint32_t base = uint32_t(m.positions.size() / 3);
        m.positions.insert(m.positions.end(), f.positions.begin(), f.positions.end());
        m.normals.insert(m.normals.end(), f.normals.begin(), f.normals.end());
        for (uint32_t i : f.triangles) m.triangles.push_back(base + i);
    }
    fr.count = uint32_t(m.triangles.size() / 3);
    m.faceRanges.push_back(fr);
    for (const auto& e : t.edges) m.edges.push_back({m.bodyId + ":e" + std::to_string(e.edge), e.polylines});
    return m;
}

}

const Json& SheetApi::weldTypes() { return pmi::weldTypes(); }

Result<Json> SheetApi::weldTypeTable(const std::string& standard, const std::string& joint, int offset) {
    const Json& table = pmi::weldTypes()["standards"];
    if (standard.empty()) {
        Json items = Json::array();
        for (const auto& s : table)
            items.push_back({{"id", s["id"]}, {"designation", s["designation"]}, {"title", s["title"]}, {"types", s["types"].size()}});
        return Json{{"level", "standards"}, {"items", items}};
    }
    const Json* s = pmi::weldStandard(standard);
    if (!s) {
        std::vector<std::string> ids;
        for (const auto& x : table) ids.push_back(x["id"]);
        return badArg("standard").with("detail", std::string("unknown standard")).with("allowed", ids);
    }
    std::vector<std::string> joints;
    std::map<std::string, int> counts;
    for (const auto& t : (*s)["types"])
        if (counts[t["joint"].get<std::string>()]++ == 0) joints.push_back(t["joint"]);
    if (joint.empty()) {
        Json items = Json::array();
        for (const auto& j : joints) items.push_back({{"joint", j}, {"types", counts[j]}});
        return Json{{"level", "joints"}, {"standard", standard}, {"items", items}};
    }
    if (!counts.count(joint)) return badArg("joint").with("detail", std::string("no such kind of joint in the standard")).with("allowed", joints);
    if (offset < 0) return badArg("offset").with("detail", std::string("below 0"));
    Json items = Json::array();
    int total = 0;
    for (const auto& t : (*s)["types"]) {
        if (t["joint"] != joint) continue;
        if (total++ < offset || int(items.size()) >= WELD_TYPES_PAGE) continue;
        Json row = Json::object();
        for (const char* k : {"type", "joint", "sides", "leg", "bevel", "spot", "seam", "description"})
            if (t.contains(k)) row[k] = t[k];
        items.push_back(row);
    }
    Json out = {{"level", "types"}, {"standard", standard}, {"joint", joint}, {"items", items}, {"total", total}};
    if (offset + int(items.size()) < total) out["next"] = offset + int(items.size());
    return out;
}

Result<std::string> SheetApi::addWeld(const Json& def, const std::optional<std::string>& name) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireAssembly(); !s) return s.error();
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    if (def.contains("id") || def.contains("name")) return invalidDefinition("id and name not allowed");
    std::string n;
    if (name) {
        n = trim(*name);
        if (n.empty()) return Error("API_INVALID_NAME").with("name", *name);
    }
    doc::Document probe = self().doc();
    const std::string id = doc::allocate(probe, doc::IdKind::Weld);
    if (n.empty()) {
        std::set<std::string> taken;
        for (const auto& w : self().doc().active().welds()) taken.insert(w.value("name", std::string()));
        n = doc::firstFreeName(doc::nameBase("weld"), taken);
    }
    Json w = Json::object();
    w["id"] = id;
    w["name"] = n;
    for (auto it = def.begin(); it != def.end(); ++it) w[it.key()] = it.value();
    auto r = withWeld(self(), probe, w);
    if (!r) return r.error();
    if (auto s = self().commit(std::move(*r), "undo.addWeld", {}, id); !s) return s.error();
    return id;
}

Result<std::vector<std::string>> SheetApi::addFrameWelds(const std::string& frame, const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireAssembly(); !s) return s.error();
    const doc::Element& el = self().doc().active();
    const auto f = el.find(frame);
    if (!f) return notFound(frame);
    if (f->type() != doc::FeatureType::Frame) return weldDefError("frame", "frame");
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    for (const char* key : {"id", "name", "edges", "faces", "points", "facePoints"})
        if (def.contains(key)) return weldDefError(key, "not allowed");
    Json base = def;
    base.erase("nodes");
    {
        doc::Document probe = self().doc();
        Json w = base;
        w["id"] = doc::allocate(probe, doc::IdKind::Weld);
        w["name"] = "probe";
        w["faces"] = Json::array({"a/f1.cap(start)", "b/f1.cap(start)"});
        std::string prefix;
        auto r = applyElementRecord(probe, "welds", w, true, &prefix);
        if (!r) return recordError(r.error(), prefix, RecordErrors::All);
        const auto v = drawing::weldValues(*r, w);
        if (v.error) return weldDefError(*v.error->stringParam("name"), "value");
    }
    const auto a = self().assembly();
    const auto v = self().assemblyVirtual();
    const auto V = weldVirtual(self());
    if (!a || !v || !V) return Error("API_STATE_UNAVAILABLE");
    const auto fe = v->frames.find(frame);
    if (fe == v->frames.end() || !fe->second.report.contains("nodes")) return Error("API_STATE_UNAVAILABLE");
    const Json& nodes = fe->second.report["nodes"];
    std::vector<size_t> pick;
    if (def.contains("nodes")) {
        const Json& n = def["nodes"];
        std::set<size_t> seen;
        if (!n.is_array()) return weldDefError("nodes", "array");
        for (const auto& x : n) {
            if (!x.is_number_integer() || x.get<long long>() < 0 || size_t(x.get<long long>()) >= nodes.size() || !seen.insert(size_t(x.get<long long>())).second)
                return weldDefError("nodes", "index");
            pick.push_back(size_t(x.get<long long>()));
        }
    } else {
        for (size_t i = 0; i < nodes.size(); ++i) pick.push_back(i);
    }
    auto memberOf = [&](const std::string& id) -> const regen::InstanceEntry* {
        for (const auto& e : a->instances)
            if (e.frame == frame && e.instance == id && e.state && !e.suppressed && !e.error) return &e;
        return nullptr;
    };
    struct MemberFace {
        std::string ref;
        Point3 centre;
        std::vector<int> entries;
    };
    auto facesOf = [&](const regen::InstanceEntry& e) {
        std::vector<MemberFace> out;
        for (const auto& fn : e.state->names.faces) {
            MemberFace f{e.path + "/" + fn.full, e.world.apply(fn.key), {}};
            f.entries = naming::resolvedIndices(f.ref, naming::EntityKind::Face, V->names, true);
            out.push_back(std::move(f));
        }
        return out;
    };
    std::vector<std::set<std::string>> existing;
    for (const auto& w : el.welds())
        if (w.contains("faces")) existing.push_back(std::set<std::string>(w["faces"].begin(), w["faces"].end()));
    doc::Document nd = self().doc();
    std::vector<std::string> ids;
    std::set<std::string> taken;
    for (const auto& w : el.welds()) taken.insert(w.value("name", std::string()));
    const auto ctx = drawing::makeWeldContext(self().kernel(), *V);
    for (size_t ni : pick) {
        const Json& node = nodes[ni];
        const std::string corner = node.value("corner", std::string());
        const bool tee = corner == "tee", part = corner == "part";
        if (!node.contains("members") || node["members"].size() != (part ? 1u : 2u) || (part && !node.contains("target")) ||
            (!tee && !part && corner != "miter" && corner != "butt1" && corner != "butt2" && corner != "none"))
            continue;
        const Point3 at(node["at"][0].get<double>(), node["at"][1].get<double>(), node["at"][2].get<double>());
        auto targetOf = [&](const std::string& t) -> const regen::InstanceEntry* {
            if (const auto slash = t.find('/'); !t.empty() && t[0] == 'f' && slash != std::string::npos) {
                for (const auto& e : a->instances)
                    if (e.frame == t.substr(0, slash) && e.instance == t.substr(slash + 1) && e.state && !e.suppressed && !e.error) return &e;
                return nullptr;
            }
            const auto* e = a->find(t);
            return e && e->state && e->kind == "part" && !e->suppressed && !e->error ? e : nullptr;
        };
        const regen::InstanceEntry* m[2] = {memberOf(node["members"][0].get<std::string>()),
                                            part ? targetOf(node["target"].get<std::string>()) : memberOf(node["members"][1].get<std::string>())};
        if (!m[0] || !m[1]) continue;
        std::string capRef[2];
        const int capsOf = tee || part ? 1 : 2;
        for (int x = 0; x < capsOf; ++x) {
            double best = 0;
            for (const auto& fn : m[x]->state->names.faces) {
                const std::string ref = m[x]->path + "/" + fn.full;
                if (ref.find(".cap(") == std::string::npos) continue;
                const double dd = (m[x]->world.apply(fn.key) - at).norm();
                if (capRef[x].empty() || dd < best) capRef[x] = ref, best = dd;
            }
        }
        auto welded = [&](const std::set<std::string>& fs) {
            bool cap = false, of[2] = {false, false};
            for (const auto& f : fs) {
                cap = cap || f == capRef[0] || f == capRef[1];
                for (int x = 0; x < 2; ++x) of[x] = of[x] || f.rfind(m[x]->path + "/", 0) == 0;
            }
            return cap && of[0] && of[1];
        };
        if (std::any_of(existing.begin(), existing.end(), welded)) continue;
        const std::vector<MemberFace> faces[2] = {facesOf(*m[0]), facesOf(*m[1])};
        std::vector<std::string> weldFaces;
        auto add = [&](const std::string& r) {
            if (std::find(weldFaces.begin(), weldFaces.end(), r) == weldFaces.end()) weldFaces.push_back(r);
        };
        for (int x = 0; x < capsOf; ++x) {
            if (capRef[x].empty()) continue;
            const auto capEntries = naming::resolvedIndices(capRef[x], naming::EntityKind::Face, V->names, true);
            if (capEntries.size() != 1) continue;
            std::vector<int> others;
            std::vector<const std::string*> refOf;
            for (const auto& f : faces[1 - x])
                for (int e : f.entries) others.push_back(e), refOf.push_back(&f.ref);
            const std::vector<int> touched = ctx->contourFaces(capEntries.front(), others);
            if (touched.empty()) continue;
            add(capRef[x]);
            for (int e : touched)
                for (size_t i = 0; i < others.size(); ++i)
                    if (others[i] == e) add(*refOf[i]);
        }
        if (weldFaces.size() < 2) continue;
        const std::set<std::string> set(weldFaces.begin(), weldFaces.end());
        if (std::find(existing.begin(), existing.end(), set) != existing.end()) continue;
        existing.push_back(set);
        Json w = Json::object();
        w["id"] = doc::allocate(nd, doc::IdKind::Weld);
        const std::string name = doc::firstFreeName(doc::nameBase("weld"), taken);
        taken.insert(name);
        w["name"] = name;
        for (auto it = base.begin(); it != base.end(); ++it) w[it.key()] = it.value();
        w["faces"] = weldFaces;
        auto r = withWeld(self(), nd, w);
        if (!r) return r.error();
        nd = std::move(*r);
        ids.push_back(w["id"].get<std::string>());
    }
    if (ids.empty()) return ids;
    if (auto s = self().commit(std::move(nd), "undo.frameWelds"); !s) return s.error();
    return ids;
}

Result<std::vector<FrameNode>> SheetApi::frameNodes(const std::string& frame) const {
    if (auto s = self().requireAssembly(); !s) return s.error();
    const auto f = self().doc().active().find(frame);
    if (!f) return notFound(frame);
    if (f->type() != doc::FeatureType::Frame) return weldDefError("frame", "frame");
    const auto v = self().assemblyVirtual();
    if (!v) return Error("API_STATE_UNAVAILABLE");
    const auto fe = v->frames.find(frame);
    if (fe == v->frames.end() || !fe->second.report.contains("nodes")) return Error("API_STATE_UNAVAILABLE");
    std::vector<FrameNode> out;
    const Json& nodes = fe->second.report["nodes"];
    for (size_t i = 0; i < nodes.size(); ++i) {
        FrameNode n;
        n.index = int(i);
        if (nodes[i].contains("at") && nodes[i]["at"].size() == 3)
            for (int c = 0; c < 3; ++c) n.at[size_t(c)] = nodes[i]["at"][size_t(c)].get<double>();
        for (const auto& m : nodes[i].value("members", Json::array())) n.members.push_back(m.get<std::string>());
        n.corner = nodes[i].value("corner", std::string());
        out.push_back(std::move(n));
    }
    return out;
}

Status SheetApi::deleteWeld(const std::string& id) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    if (self().doc().active().weldIndex(id) < 0) return notFound(id);
    doc::Document nd = self().doc();
    auto& ws = nd.active().welds();
    ws.erase(ws.begin() + nd.active().weldIndex(id));
    return self().commit(std::move(nd), "undo.deleteWeld", {}, id);
}

Status SheetApi::updateWeld(const std::string& id, const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    const doc::Document& d = self().doc();
    const int wi = d.active().weldIndex(id);
    if (wi < 0) return notFound(id);
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    if (def.contains("id") || def.contains("name")) return invalidDefinition("id and name not allowed");
    Json w = d.active().welds()[size_t(wi)];
    for (auto it = def.begin(); it != def.end(); ++it) {
        if (it->is_null() || (it->is_boolean() && !it->get<bool>())) w.erase(it.key());
        else w[it.key()] = it.value();
    }
    if (w == d.active().welds()[size_t(wi)]) return okStatus();
    auto r = withWeld(self(), d, w);
    if (!r) return r.error();
    return self().commit(std::move(*r), "undo.editWeld", {}, id);
}

Status SheetApi::renameWeld(const std::string& id, const std::string& name) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    const int wi = self().doc().active().weldIndex(id);
    if (wi < 0) return notFound(id);
    const std::string n = trim(name);
    if (n.empty()) return Error("API_INVALID_NAME").with("name", name);
    doc::Document nd = self().doc();
    nd.active().welds()[size_t(wi)]["name"] = n;
    return self().commit(std::move(nd), "undo.renameWeld", {}, id);
}

Result<std::vector<WeldInfo>> SheetApi::welds() const {
    if (auto s = self().requireAssembly(); !s) return s.error();
    const auto v = weldVirtual(self());
    if (!v) return apiError("API_STATE_UNAVAILABLE");
    const auto a = self().assembly();
    const std::set<std::string> inactive = a ? regen::inactiveObjects(self().doc().active(), *a) : std::set<std::string>{};
    std::vector<WeldInfo> out;
    for (const auto& w : self().doc().active().welds()) {
        WeldInfo info;
        info.id = w["id"].get<std::string>();
        info.name = w["name"].get<std::string>();
        const auto values = drawing::weldValues(self().doc(), w);
        info.label = pmi::weldLineText(w, drawing::weldTexts(values));
        if (inactive.count(info.id)) {
            out.push_back(std::move(info));
            continue;
        }
        if (values.error) info.error = values.error;
        else if (auto lost = drawing::weldLostEdge(v->names, w)) info.error = Error("WELD_EDGE_LOST").with("ref", *lost);
        if (!info.error) {
            const auto g = weldGeom(self(), v, w);
            if (g->path.error) info.error = g->path.error;
            info.length = g->path.length();
            info.volume = g->body.volume;
            if (!info.error) info.warning = drawing::weldSizeWarning(self().kernel(), *v, w, g->path, values.diameter, values.pitch);
            if (!info.error && !info.warning && !g->path.pieces.empty() && g->body.shape.null()) {
                const bool noFace = std::all_of(g->path.pieces.begin(), g->path.pieces.end(),
                                                [](const drawing::WeldPiece& p) { return p.faceA < 0 || p.faceB < 0; });
                info.warning = Error("WELD_BODY_FAILED").with("detail", std::string(noFace ? "noFace" : "kernel"));
            }
        }
        out.push_back(std::move(info));
    }
    return out;
}

Result<std::vector<WeldDisplay>> SheetApi::weldDisplay(const kernel::TessParams& params, const std::vector<Json>& sections) const {
    if (auto s = self().requireAssembly(); !s) return s.error();
    const auto v = weldVirtual(self());
    const auto a = self().assembly();
    if (!v || !a) return apiError("API_STATE_UNAVAILABLE");
    std::vector<WeldDisplay> out;
    if (a->exploded) return out;
    const std::set<std::string> inactive = regen::inactiveObjects(self().doc().active(), *a);
    for (const auto& sw : shownWelds(self(), *a)) {
        const Json& w = sw.weld;
        if (sw.path.empty() && inactive.count(w["id"].get<std::string>())) continue;
        if (drawing::weldValues(sw.doc ? *sw.doc : self().doc(), w).error) continue;
        WeldDisplay d;
        d.id = (sw.path.empty() ? std::string() : sw.path + "/") + w["id"].get<std::string>();
        if (const Json* first = firstWeldRef(w)) d.host = regen::refTopInstance(first->get<std::string>());
        const auto g = weldGeom(self(), v, w, sw.doc.get());
        if (w.contains("faces"))
            for (const auto& p : g->path.pieces) d.polylines.push_back(p.points);
        if (!g->body.shape.null()) {
            if (auto cut = sections.empty() ? std::nullopt : assemblyCutAway(self(), *a, sections, d.host)) {
                if (auto r = kernel::booleans(self().kernel()).boolean(kernel::BoolKind::Subtract, g->body.shape, *cut)) {
                    if (kernel::topology(self().kernel()).counts(r->shape).faces > 0)
                        if (auto t = kernel::tessellation(self().kernel()).tessellate(r->shape, params)) d.body = weldMesh(*t, d.id, params.chordTol);
                    out.push_back(std::move(d));
                    continue;
                }
            }
            std::lock_guard<std::mutex> lock(g->mu);
            auto it = g->meshes.find(params.chordTol);
            if (it == g->meshes.end()) {
                auto t = kernel::tessellation(self().kernel()).tessellate(g->body.shape, params);
                if (t) it = g->meshes.emplace(params.chordTol, weldMesh(*t, d.id, params.chordTol)).first;
            }
            if (it != g->meshes.end()) d.body = it->second;
        }
        out.push_back(std::move(d));
    }
    return out;
}

Result<std::array<double, 2>> SheetApi::weldFacePoint(const std::string& face, const std::array<double, 3>& point) const {
    if (auto s = self().requireAssembly(); !s) return s.error();
    const auto v = weldVirtual(self());
    if (!v) return apiError("API_STATE_UNAVAILABLE");
    auto r = drawing::weldFaceCoords(self().kernel(), *v, face, Point3(point[0], point[1], point[2]));
    if (r) return *r;
    if (r.error().code == "WELD_FACE_LOST") return notFound(face);
    return Error("API_INVALID_ARGUMENT").with("name", std::string("face")).with("detail", std::string("not planar"));
}

}
