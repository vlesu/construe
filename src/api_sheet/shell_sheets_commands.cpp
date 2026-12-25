// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sheet/sheet.h"

#include "base_json/json.h"
#include "api_sheet/weld_state.h"
#include "doc/document_io.h"
#include "doc/naming.h"
#include "regen/assembly_model.h"
#include "regen/names.h"
#include "regen/part_queries.h"
#include "regen/rebuild.h"
#include "regen/sheet_part.h"
#include "regen/tables.h"
#include "sheet/layouts.h"
#include "sheet/model.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

namespace construe::api {

using namespace sheet_detail;

namespace {

std::string mm(double v) {
    char b[64];
    std::snprintf(b, sizeof b, "%.12g mm", v);
    return b;
}
std::string num(double v) {
    char b[64];
    std::snprintf(b, sizeof b, "%.12g", v);
    return b;
}

const char* methodName(sheet::JointMethod m) {
    switch (m) {
        case sheet::JointMethod::Butt: return "butt";
        case sheet::JointMethod::Weld: return "weld";
        case sheet::JointMethod::Flange: return "flange";
        default: return "tabSlot";
    }
}

Result<sheet::ShellParams> paramsOf(const Json& p) {
    sheet::ShellParams sp;
    if (!p.is_object()) return badArg("params");
    auto number = [&](const Json& o, const char* key, double& out, double lo, bool strict) -> Status {
        if (!o.contains(key)) return okStatus();
        if (!o[key].is_number()) return badArg(key);
        const double v = o[key].get<double>();
        if (!std::isfinite(v) || (strict ? v <= lo : v < lo)) return badArg(key);
        out = v;
        return okStatus();
    };
    static const std::set<std::string> top = {"thickness", "radius", "kFactor", "method", "allJoints", "sheetSize", "tab", "flange", "joints"};
    for (auto it = p.begin(); it != p.end(); ++it)
        if (!top.count(it.key())) return badArg(it.key());
    double T = 0;
    if (p.contains("thickness")) {
        if (auto s = number(p, "thickness", T, 0, true); !s) return s.error();
        sp.thickness = T;
    }
    if (auto s = number(p, "radius", sp.radius, 0, false); !s) return s.error();
    if (auto s = number(p, "kFactor", sp.kFactor, 0, false); !s) return s.error();
    if (sp.kFactor > 1) return badArg("kFactor");
    auto methodOf = [](const Json& v) -> std::optional<sheet::JointMethod> {
        if (v == "tabSlot") return sheet::JointMethod::TabSlot;
        if (v == "butt") return sheet::JointMethod::Butt;
        if (v == "weld") return sheet::JointMethod::Weld;
        if (v == "flange") return sheet::JointMethod::Flange;
        return std::nullopt;
    };
    if (p.contains("method")) {
        const auto m = methodOf(p["method"]);
        if (!m) return badArg("method");
        sp.method = *m;
    }
    if (p.contains("allJoints")) {
        if (!p["allJoints"].is_boolean()) return badArg("allJoints");
        sp.allJoints = p["allJoints"].get<bool>();
    }
    if (p.contains("sheetSize")) {
        const Json& s = p["sheetSize"];
        if (!s.is_array() || s.size() != 2 || !s[0].is_number() || !s[1].is_number() || s[0].get<double>() <= 0 || s[1].get<double>() <= 0)
            return badArg("sheetSize");
        sp.sheetSize = std::pair{s[0].get<double>(), s[1].get<double>()};
    }
    if (p.contains("tab")) {
        const Json& t = p["tab"];
        if (!t.is_object()) return badArg("tab");
        static const std::set<std::string> keys = {"length", "count", "pitch", "offset", "height", "clearance", "overhang", "relief", "reliefDiameter"};
        for (auto it = t.begin(); it != t.end(); ++it)
            if (!keys.count(it.key())) return badArg("tab." + it.key());
        auto& ts = sp.tab;
        if (auto s = number(t, "length", ts.length, 0, true); !s) return badArg("tab.length");
        if (auto s = number(t, "pitch", ts.pitch, 0, true); !s) return badArg("tab.pitch");
        if (auto s = number(t, "offset", ts.offset, 0, false); !s) return badArg("tab.offset");
        if (auto s = number(t, "height", ts.height, 0, false); !s) return badArg("tab.height");
        if (auto s = number(t, "clearance", ts.clearance, 0, false); !s) return badArg("tab.clearance");
        if (auto s = number(t, "overhang", ts.overhang, 0, false); !s) return badArg("tab.overhang");
        if (auto s = number(t, "reliefDiameter", ts.reliefDiameter, 0, true); !s) return badArg("tab.reliefDiameter");
        if (t.contains("count")) {
            if (!isIntegral(t["count"]) || t["count"].get<int>() < 0) return badArg("tab.count");
            ts.count = t["count"].get<int>();
        }
        if (t.contains("relief")) {
            if (t["relief"] == "none") ts.relief = sheet::SlotRelief::None;
            else if (t["relief"] == "dogbone") ts.relief = sheet::SlotRelief::Dogbone;
            else return badArg("tab.relief");
        }
    }
    if (p.contains("flange")) {
        const Json& f = p["flange"];
        if (!f.is_object()) return badArg("flange");
        static const std::set<std::string> keys = {"width", "side", "d", "count", "pitch", "offset", "gap", "fastener"};
        for (auto it = f.begin(); it != f.end(); ++it)
            if (!keys.count(it.key())) return badArg("flange." + it.key());
        auto& fs = sp.flange;
        if (auto s = number(f, "width", fs.width, 0, true); !s) return badArg("flange.width");
        if (auto s = number(f, "d", fs.d, 0, true); !s) return badArg("flange.d");
        if (auto s = number(f, "pitch", fs.pitch, 0, true); !s) return badArg("flange.pitch");
        if (auto s = number(f, "offset", fs.offset, 0, false); !s) return badArg("flange.offset");
        if (auto s = number(f, "gap", fs.gap, 0, false); !s) return badArg("flange.gap");
        if (f.contains("count")) {
            if (!isIntegral(f["count"]) || f["count"].get<int>() < 0) return badArg("flange.count");
            fs.count = f["count"].get<int>();
        }
        if (f.contains("side")) {
            if (f["side"] == "inside") fs.outside = false;
            else if (f["side"] == "outside") fs.outside = true;
            else return badArg("flange.side");
        }
        if (f.contains("fastener") && !f["fastener"].is_string()) return badArg("flange.fastener");
    }
    if (p.contains("joints")) {
        const Json& js = p["joints"];
        if (!js.is_object()) return badArg("joints");
        for (auto it = js.begin(); it != js.end(); ++it) {
            const Json& o = it.value();
            if (!o.is_object()) return badArg("joints");
            sheet::JointOverride ov;
            for (auto f = o.begin(); f != o.end(); ++f)
                if (f.key() != "kind" && f.key() != "method" && f.key() != "top") return badArg("joints." + f.key());
            if (o.contains("kind")) {
                if (o["kind"] == "bend") ov.bend = true;
                else if (o["kind"] == "joint") ov.bend = false;
                else return badArg("joints.kind");
            }
            if (o.contains("method")) {
                ov.method = methodOf(o["method"]);
                if (!ov.method) return badArg("joints.method");
            }
            if (o.contains("top")) {
                if (!o["top"].is_string()) return badArg("joints.top");
                ov.top = o["top"];
            }
            sp.joints[it.key()] = ov;
        }
    }
    sp.tabSlotFeatures = true;
    {
        bool needed = sp.method == sheet::JointMethod::Flange || p.contains("flange");
        for (const auto& [key, ov] : sp.joints) needed = needed || ov.method == sheet::JointMethod::Flange;
        const auto row = regen::holeSize("M" + num(sp.flange.d));
        if (row && row->contains("clearance") && (*row)["clearance"].contains("normal")) sp.flange.holeDiameter = (*row)["clearance"]["normal"].get<double>();
        else if (needed) return badArg("flange.d");
    }
    return sp;
}

Json layoutJson(const sheet::ShellLayout& l) {
    Json walls = Json::array(), joints = Json::array(), parts = Json::array(), warnings = Json::array();
    for (const auto& w : l.walls) walls.push_back({{"key", w.key}, {"tag", w.tag}, {"area", w.area}});
    for (const auto& j : l.joints)
        joints.push_back({{"key", j.key}, {"walls", Json::array({j.w1, j.w2})}, {"kind", j.bend ? "bend" : "joint"}, {"method", methodName(j.method)},
                          {"top", j.top >= 0 ? Json(l.walls[size_t(j.top)].key) : Json()}, {"length", j.length}, {"tabs", j.tabs},
                          {"holes", j.holes}});
    for (const auto& p : l.parts) {
        Json ws = Json::array();
        for (int w : p.walls) ws.push_back(w);
        parts.push_back({{"key", p.key}, {"walls", ws}});
    }
    for (const auto& w : l.warnings) {
        Json x = {{"code", w.code}};
        if (const auto* n = w.stringParam("name")) x["name"] = *n;
        warnings.push_back(x);
    }
    return {{"thickness", l.thickness}, {"walls", walls}, {"joints", joints}, {"parts", parts}, {"warnings", warnings}};
}

}

static Result<sheet::ShellLayout> layoutOf(const kernel::Kernel& k, const doc::Document& d, const std::string& source, const Json& params,
                                           const std::string& assembly, sheet::ShellParams* used) {
    const int si = d.elementIndex(source);
    if (si < 0 || d.elements()[size_t(si)].kind() != "part") return notFound(source);
    auto sp = paramsOf(params);
    if (!sp) return sp.error();
    if (!assembly.empty()) {
        const int ai = d.elementIndex(assembly);
        if (ai < 0 || !d.elements()[size_t(ai)].isAssembly()) return notFound(assembly);
        const auto& g = d.elements()[size_t(ai)].generated();
        if (!g || g->value("kind", "") != "shellSheets" || g->value("source", "") != source) return badArg("assembly");
        if (g->contains("layout"))
            for (auto it = (*g)["layout"].begin(); it != (*g)["layout"].end(); ++it) sp->layout[it.key()] = it.value().get<bool>();
        if (g->contains("keys"))
            for (auto it = (*g)["keys"].begin(); it != (*g)["keys"].end(); ++it) sp->roots.push_back(it.key());
    }
    doc::Document nd = d;
    nd.activeElement() = source;
    regen::Rebuild rg(k);
    auto r = rg.regenerate(nd, 0);
    if (!r || !r->final) return Error("API_STATE_UNAVAILABLE");
    const auto& fin = *r->final;
    if (fin.bodies.size() != 1) return Error("SHEET_SPLIT").with("detail", std::string("bodies"));
    auto l = sheet::shellSheets(k, fin.bodies.front().shape, fin.bodies.front().bases, *sp);
    if (!l) {
        Error e = l.error();
        naming::faceIndexToPlace(e, fin.names);
        return e;
    }
    if (used) *used = *sp;
    return l;
}

Result<Json> SheetApi::writeGeneratedParts(doc::Document& nd, const std::string& asmId, const std::string& srcName, double thickness,
                                          const std::vector<GeneratedPart>& parts, std::map<std::string, std::string>* featureOf,
                                          int* removed) const {
    auto asmEl = [&]() -> doc::Element& { return nd.elements()[size_t(nd.elementIndex(asmId))]; };
    std::map<std::string, std::string> oldKeys;
    if (asmEl().generated() && asmEl().generated()->contains("keys"))
        for (auto it = (*asmEl().generated())["keys"].begin(); it != (*asmEl().generated())["keys"].end(); ++it) oldKeys[it.key()] = it.value();
    auto elementOfInstance = [&](const std::string& inst) -> std::string {
        for (const auto& in : asmEl().instances())
            if (in.id() == inst) return in.refElement();
        return {};
    };
    Json keys = Json::object();
    std::set<std::string> kept;
    int number = 0;
    for (const auto& part : parts) {
        ++number;
        const sheet::Model& pm = *part.model;
        Json def = {{"type", "sheetMetal"}, {"thickness", mm(thickness)}, {"radius", mm(pm.params.radius)}, {"kFactor", num(pm.params.kFactor)},
                    {"relief", {{"enabled", false}}}, {"blank", regen::blankToJson(pm)}};
        std::string elId, instId;
        if (auto it = oldKeys.find(part.key); it != oldKeys.end()) {
            instId = it->second;
            elId = elementOfInstance(instId);
        }
        const int ei = elId.empty() ? -1 : nd.elementIndex(elId);
        if (ei >= 0) {
            doc::FeaturePtr sf;
            for (const auto& f : nd.elements()[size_t(ei)].features())
                if (f->type() == doc::FeatureType::SheetMetal && f->pattern()->def().contains("blank")) {
                    sf = f;
                    break;
                }
            const std::string before = nd.activeElement();
            nd.activeElement() = elId;
            if (sf) {
                if (featureOf) (*featureOf)[part.key] = sf->id();
                const Json oldDef = doc::featureToJsonValue(*sf);
                Json nd2 = def;
                bool same = true;
                for (auto it = def.begin(); it != def.end(); ++it) same = same && oldDef.contains(it.key()) && oldDef[it.key()] == it.value();
                if (!same) {
                    auto fj = featureJsonFromDefinition(nd2, sf->id(), sf->name(), sf->suppressed());
                    if (!fj) return fj.error();
                    const int pos = nd.active().indexOf(sf->id());
                    auto rr = applyFeatureJson(nd, sf->id(), *fj, pos, true);
                    if (!rr) return rr.error();
                    nd = std::move(*rr);
                }
            }
            nd.activeElement() = before;
        } else {
            doc::Element e;
            e.id() = doc::allocate(nd, doc::IdKind::Element);
            e.kind() = "part";
            e.name() = srcName + "-" + std::to_string(number);
            e.sheetMetal() = true;
            e.generatedBy() = Json{{"assembly", asmId}, {"key", part.key}};
            elId = e.id();
            nd.elements().push_back(std::move(e));
            const std::string before = nd.activeElement();
            nd.activeElement() = elId;
            const std::string fid = doc::allocate(nd, doc::IdKind::Feature);
            if (featureOf) (*featureOf)[part.key] = fid;
            auto fj = featureJsonFromDefinition(def, fid, doc::defaultFeatureName(nd.active(), doc::FeatureType::SheetMetal, ""), false);
            if (!fj) return fj.error();
            auto rr = applyFeatureJson(nd, fid, *fj, 0, false);
            if (!rr) return rr.error();
            nd = std::move(*rr);
            nd.activeElement() = before;
            doc::Instance in;
            in.id() = doc::allocate(nd, doc::IdKind::Instance);
            in.refElement() = elId;
            self().placeNewInstance(asmEl(), in, nd.elements()[size_t(nd.elementIndex(elId))].name(), std::array<double, 3>{0, 0, 0});
            in.fixed() = true;
            instId = in.id();
            asmEl().instances().push_back(in);
        }
        keys[part.key] = instId;
        kept.insert(instId);
    }
    int gone = 0;
    for (const auto& [key, inst] : oldKeys) {
        if (kept.count(inst)) continue;
        ++gone;
        const std::string el = elementOfInstance(inst);
        auto& ins = asmEl().instances();
        ins.erase(std::remove_if(ins.begin(), ins.end(), [&](const doc::Instance& x) { return x.id() == inst; }), ins.end());
        const int ei = el.empty() ? -1 : nd.elementIndex(el);
        if (ei >= 0 && nd.elements()[size_t(ei)].generatedBy() && nd.elements()[size_t(ei)].generatedBy()->value("assembly", "") == asmId)
            nd.elements().erase(nd.elements().begin() + ei);
    }
    if (removed) *removed = gone;
    return keys;
}

Result<Json> SheetApi::writeTabSlots(doc::Document& nd, const std::string& asmId, const sheet::ShellLayout& l, const sheet::ShellParams& sp,
                                    const Json& params, const std::map<std::string, std::string>& instOfWall) const {
    auto asmEl = [&]() -> doc::Element& { return nd.elements()[size_t(nd.elementIndex(asmId))]; };
    std::map<std::string, std::vector<std::string>> oldIds;
    if (asmEl().generated() && asmEl().generated()->contains("tabSlots"))
        for (auto it = (*asmEl().generated())["tabSlots"].begin(); it != (*asmEl().generated())["tabSlots"].end(); ++it)
            for (const auto& id : it.value()) oldIds[it.key()].push_back(id.get<std::string>());
    std::vector<const sheet::ShellJoint*> joints;
    for (const auto& j : l.joints)
        if (!j.bend && j.method == sheet::JointMethod::TabSlot && j.tabFeature) joints.push_back(&j);
    std::set<std::string> keep;
    Json out = Json::object();
    if (!joints.empty()) {
        doc::Document probe = nd;
        auto& pf = probe.elements()[size_t(probe.elementIndex(asmId))];
        pf.features().erase(std::remove_if(pf.features().begin(), pf.features().end(),
                                         [](const doc::FeaturePtr& f) { return f->type() == doc::FeatureType::TabSlot; }),
                          pf.features().end());
        if (pf.rollback().kind == doc::Rollback::Kind::After && pf.indexOf(pf.rollback().feature) < 0) pf.rollback() = {};
        probe.activeElement() = asmId;
        regen::Rebuild rg(self().kernel());
        auto rr = rg.regenerate(probe, 0, nullptr, false);
        if (!rr || !rr->final) return Error("API_STATE_UNAVAILABLE");
        auto partOf = [&](const std::string& path) -> const regen::AssemblyPart* {
            for (const auto& p : rr->final->assemblyParts)
                if (p.path == path) return &p;
            return nullptr;
        };
        auto tf = [](const regen::Motion3& m) {
            Transform3 t = Transform3::Identity();
            t.linear() = m.R;
            t.translation() = m.t;
            return t;
        };
        sheet::TabSlotSpec spec;
        spec.tab = sp.tab;
        Json tab = params.value("tab", Json::object());
        tab.erase("overhang");
        for (const sheet::ShellJoint* j : joints) {
            const int nWall = j->top == j->w1 ? j->w2 : j->w1;
            const std::string wP = l.walls[size_t(j->top)].tag, wN = l.walls[size_t(nWall)].tag;
            const std::string& refP = instOfWall.at(wP), &refN = instOfWall.at(wN);
            const std::string instP = refP.substr(0, refP.find('/')), instN = refN.substr(0, refN.find('/'));
            const regen::AssemblyPart* pp = partOf(instP);
            const regen::AssemblyPart* pn = partOf(instN);
            if (!pp || !pn || !pp->local || !pn->local || !pp->local->sheet || !pn->local->sheet || !pp->local->sheet->model ||
                !pn->local->sheet->model)
                continue;
            const sheet::Model& mp = *pp->local->sheet->model;
            const sheet::Model& mn = *pn->local->sheet->model;
            const std::string faceP = refP.substr(refP.find('/') + 1) + ".sheet(" + wP + "a)";
            const std::string faceN = refN.substr(refN.find('/') + 1) + ".sheet(" + wN + "a)";
            const auto zones = sheet::tabSlotJoints(mp, tf(pp->world), mn, tf(pn->world), spec, "z");
            Json ids = Json::array();
            size_t reuse = 0;
            const auto& prev = oldIds[j->key];
            for (size_t k = 0; k < zones.size(); ++k) {
                const auto& z = zones[k];
                if (z.tabPart != 0 || mp.pieces[size_t(z.tabPiece)].faceA != faceP || mn.pieces[size_t(z.slotPiece)].faceA != faceN) continue;
                Json def = {{"type", "tabSlot"}, {"parts", Json::array({instP, instN})}};
                if (k > 0) def["zone"] = int(k + 1);
                if (!tab.empty()) def["tab"] = tab;
                std::string fid;
                doc::FeaturePtr old;
                while (reuse < prev.size() && !old) {
                    fid = prev[reuse++];
                    old = asmEl().find(fid);
                }
                const std::string before = nd.activeElement();
                nd.activeElement() = asmId;
                if (old && old->type() == doc::FeatureType::TabSlot) {
                    Json oldDef = doc::featureToJsonValue(*old);
                    for (const char* f : {"id", "name", "suppressed"}) oldDef.erase(f);
                    if (oldDef != def) {
                        auto fj = featureJsonFromDefinition(def, fid, old->name(), old->suppressed());
                        if (!fj) return fj.error();
                        auto r = applyFeatureJson(nd, fid, *fj, nd.active().indexOf(fid), true);
                        if (!r) return r.error();
                        nd = std::move(*r);
                    }
                } else {
                    fid = doc::allocate(nd, doc::IdKind::Feature);
                    auto fj = featureJsonFromDefinition(def, fid, doc::defaultFeatureName(nd.active(), doc::FeatureType::TabSlot, ""), false);
                    if (!fj) return fj.error();
                    auto r = applyFeatureJson(nd, fid, *fj, int(nd.active().features().size()), false);
                    if (!r) return r.error();
                    nd = std::move(*r);
                }
                nd.activeElement() = before;
                keep.insert(fid);
                ids.push_back(fid);
            }
            if (!ids.empty()) out[j->key] = ids;
        }
    }
    std::vector<std::string> gone;
    for (const auto& [key, ids] : oldIds)
        for (const auto& id : ids)
            if (!keep.count(id) && asmEl().find(id)) gone.push_back(id);
    if (!gone.empty()) {
        auto& fs = asmEl().features();
        const std::set<std::string> g(gone.begin(), gone.end());
        fs.erase(std::remove_if(fs.begin(), fs.end(), [&](const doc::FeaturePtr& f) { return g.count(f->id()) > 0; }), fs.end());
        if (asmEl().rollback().kind == doc::Rollback::Kind::After && g.count(asmEl().rollback().feature)) asmEl().rollback() = {};
        const std::string before = nd.activeElement();
        nd.activeElement() = asmId;
        self().materializeConnections(nd, gone);
        nd.activeElement() = before;
    }
    return out;
}

Result<Json> SheetApi::shellSheetsLayout(const std::string& source, const Json& params, const std::string& assembly) const {
    auto l = layoutOf(self().kernel(), self().doc(), source, params, assembly, nullptr);
    if (!l) return l.error();
    return layoutJson(*l);
}

Result<std::string> SheetApi::shellSheets(const std::string& source, const Json& params, const std::string& assembly) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (const auto open = self().openSketch()) return Error("API_SKETCH_OPEN").with("id", *open);
    sheet::ShellParams sp;
    auto l = layoutOf(self().kernel(), self().doc(), source, params, assembly, &sp);
    if (!l) return l.error();
    doc::Document nd = self().doc();
    const std::string srcName = nd.elements()[size_t(nd.elementIndex(source))].name();
    std::string asmId = assembly;
    if (asmId.empty()) {
        doc::Element a;
        a.id() = doc::allocate(nd, doc::IdKind::Element);
        a.kind() = "assembly";
        a.name() = doc::defaultElementName(nd, "assembly");
        asmId = a.id();
        nd.elements().push_back(std::move(a));
    }
    auto asmEl = [&]() -> doc::Element& { return nd.elements()[size_t(nd.elementIndex(asmId))]; };
    std::vector<GeneratedPart> gparts;
    for (const auto& part : l->parts) gparts.push_back({part.key, &part.model});
    std::map<std::string, std::string> featureOfKey;
    auto written = writeGeneratedParts(nd, asmId, srcName, l->thickness, gparts, &featureOfKey);
    if (!written) return written.error();
    const Json keys = *written;
    Json layout = Json::object();
    std::map<std::string, std::string> instOfWall;
    for (const auto& part : l->parts)
        for (int w : part.walls) instOfWall[l->walls[size_t(w)].tag] = keys[part.key].get<std::string>() + "/" + featureOfKey[part.key];
    for (const auto& j : l->joints) layout[j.key] = j.bend;
    std::set<std::string> oldWelds;
    if (asmEl().generated() && asmEl().generated()->contains("welds"))
        for (const auto& w : (*asmEl().generated())["welds"]) oldWelds.insert(w.get<std::string>());
    auto& ws = asmEl().welds();
    ws.erase(std::remove_if(ws.begin(), ws.end(), [&](const Json& w) { return oldWelds.count(w.value("id", "")); }), ws.end());
    Json weldIds = Json::array();
    for (const auto& j : l->joints) {
        if (j.bend || j.method != sheet::JointMethod::Weld) continue;
        auto ref = [&](const std::string& faceTag) {
            const std::string& inst = instOfWall[faceTag.substr(0, faceTag.size() - 1)];
            const size_t slash = inst.find('/');
            return inst.substr(0, slash) + "/" + inst.substr(slash + 1) + ".sheet(" + faceTag + ")";
        };
        std::set<std::string> taken;
        for (const auto& w : asmEl().welds()) taken.insert(w.value("name", std::string()));
        Json w = Json::object();
        w["id"] = doc::allocate(nd, doc::IdKind::Weld);
        w["name"] = doc::firstFreeName(doc::nameBase("weld"), taken);
        w["standard"] = "gost5264";
        w["type"] = "Т1";
        w["leg"] = mm(l->thickness);
        w["faces"] = Json::array({ref(j.topFace), ref(j.lowerFace)});
        const std::string before = nd.activeElement();
        nd.activeElement() = asmId;
        auto r = withWeld(self(), nd, w);
        if (!r) return r.error();
        nd = std::move(*r);
        nd.activeElement() = before;
        weldIds.push_back(w["id"]);
    }
    auto tabSlots = writeTabSlots(nd, asmId, *l, sp, params, instOfWall);
    if (!tabSlots) return tabSlots.error();
    std::set<std::string> oldBolts;
    if (asmEl().generated() && asmEl().generated()->contains("bolts"))
        for (const auto& b : (*asmEl().generated())["bolts"]) oldBolts.insert(b.get<std::string>());
    if (!oldBolts.empty()) {
        auto& fs = asmEl().features();
        std::set<std::string> gone = oldBolts;
        for (const auto& f : fs)
            if (oldBolts.count(f->id()) && f->type() == doc::FeatureType::Connection) {
                const Json fj = doc::featureToJsonValue(*f);
                if (fj.contains("inputs"))
                    for (const auto& v : fj["inputs"])
                        if (v.is_object() && v.contains("sketch")) gone.insert(v["sketch"].get<std::string>());
            }
        fs.erase(std::remove_if(fs.begin(), fs.end(), [&](const doc::FeaturePtr& f) { return gone.count(f->id()) > 0; }), fs.end());
        if (asmEl().rollback().kind == doc::Rollback::Kind::After && gone.count(asmEl().rollback().feature)) asmEl().rollback() = {};
    }
    Json boltIds = Json::array();
    if (std::any_of(l->joints.begin(), l->joints.end(), [](const sheet::ShellJoint& j) { return !j.bend && !j.boltPoints.empty(); })) {
        nd.activeElement() = asmId;
        regen::Rebuild rg(self().kernel());
        auto rr = rg.regenerate(nd, 0, nullptr, false);
        if (!rr || !rr->final) return Error("API_STATE_UNAVAILABLE");
        auto ref = [&](const std::string& wallTag, const std::string& faceTag) { return instOfWall[wallTag] + ".sheet(" + faceTag + ")"; };
        const Json fp = params.value("flange", Json::object());
        Json choices = Json{{"d", mm(sp.flange.d)}};
        if (fp.contains("fastener")) choices["fastener"] = fp["fastener"];
        for (const auto& j : l->joints) {
            if (j.bend || j.boltPoints.empty()) continue;
            Json pts = Json::array();
            for (const auto& q : j.boltPoints) pts.push_back(Json::array({q.x(), q.y(), q.z()}));
            const std::string wP = l->walls[size_t(j.top)].tag, wN = l->walls[size_t(j.top == j.w1 ? j.w2 : j.w1)].tag;
            Json inputs = {{"face", ref(wP, j.headFace)}, {"point", pts}, {"nutFace", ref(wN, j.nutFace)}};
            auto c = self().addPointsConnection(nd, *rr->final, "bolted-joint", inputs, choices);
            if (!c) return c.error();
            boltIds.push_back(*c);
        }
    }
    asmEl().generated() = Json{{"kind", "shellSheets"}, {"source", source}, {"params", params}, {"keys", keys}, {"layout", layout},
                             {"sourceKey", generatedSourceKey(nd, source, &self().links(), self().selfPath())}};
    if (!weldIds.empty()) (*asmEl().generated())["welds"] = weldIds;
    if (!boltIds.empty()) (*asmEl().generated())["bolts"] = boltIds;
    if (!tabSlots->empty()) (*asmEl().generated())["tabSlots"] = *tabSlots;
    nd.activeElement() = asmId;
    if (auto s = self().commit(std::move(nd), "undo.shellSheets", {}, asmId); !s) return s.error();
    return asmId;
}

Status SheetApi::updateGenerated(const std::string& assembly) {
    const int ai = self().doc().elementIndex(assembly);
    if (ai < 0 || !self().doc().elements()[size_t(ai)].isAssembly()) return notFound(assembly);
    const auto& g = self().doc().elements()[size_t(ai)].generated();
    const std::string kind = g ? g->value("kind", "") : std::string();
    if (kind != "shellSheets" && kind != "plates" && kind != "develop") return badArg("assembly");
    if (g->value("detached", false)) return badArg("assembly").with("detail", std::string("detached"));
    const std::string source = g->value("source", "");
    const Json params = g->contains("params") ? (*g)["params"] : Json::object();
    auto r = kind == "plates"    ? platesByPlane(source, params, assembly)
             : kind == "develop" ? developSheets(source, params, assembly)
                                 : shellSheets(source, params, assembly);
    if (!r) return r.error();
    return okStatus();
}

}
