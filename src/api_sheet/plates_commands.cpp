// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sheet/sheet.h"
#include "base_ids/hash.h"
#include "doc/document_io.h"
#include "doc/naming.h"
#include "kernel/kernel_geometry.h"
#include "regen/assembly_model.h"
#include "regen/rebuild.h"
#include "regen/section_cuts.h"
#include "regen/sheet_part.h"
#include "sheet/layouts.h"
#include "sheet/model.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>
#include <set>

namespace construe::api {

using namespace sheet_detail;

namespace {

struct PlatesArgs {
    double thickness = 0;
    Json plane;
    sheet::PlateStart start = sheet::PlateStart::Plane;
    sheet::PlateContour contour = sheet::PlateContour::Middle;
    bool externalCuts = true;
    std::optional<sheet::WaffleParams> waffle;
};

Result<PlatesArgs> platesArgs(const Json& p) {
    PlatesArgs a;
    if (!p.is_object()) return badArg("params");
    static const std::set<std::string> known = {"thickness", "plane", "start", "contour", "externalCuts", "waffle"};
    for (auto it = p.begin(); it != p.end(); ++it)
        if (!known.count(it.key())) return badArg(it.key());
    if (!p.contains("thickness") || !p["thickness"].is_number()) return badArg("thickness");
    a.thickness = p["thickness"].get<double>();
    if (!std::isfinite(a.thickness) || a.thickness < sheet::SHEET_MIN_THICKNESS) return badArg("thickness");
    if (!p.contains("plane") || !p["plane"].is_object()) return badArg("plane");
    const Json& pl = p["plane"];
    const bool one = pl.size() == 1 && ((pl.contains("datum") && pl["datum"].is_string()) || (pl.contains("face") && pl["face"].is_string()) ||
                                        (pl.contains("feature") && pl["feature"].is_string()));
    if (!one) return badArg("plane");
    a.plane = pl;
    if (p.contains("start")) {
        if (p["start"] == "plane") a.start = sheet::PlateStart::Plane;
        else if (p["start"] == "center") a.start = sheet::PlateStart::Center;
        else return badArg("start");
    }
    if (p.contains("contour")) {
        if (p["contour"] == "middle") a.contour = sheet::PlateContour::Middle;
        else if (p["contour"] == "largest") a.contour = sheet::PlateContour::Largest;
        else if (p["contour"] == "smallest") a.contour = sheet::PlateContour::Smallest;
        else return badArg("contour");
    }
    if (p.contains("externalCuts")) {
        if (!p["externalCuts"].is_boolean()) return badArg("externalCuts");
        a.externalCuts = p["externalCuts"].get<bool>();
    }
    if (p.contains("waffle")) {
        const Json& w = p["waffle"];
        if (!w.is_object()) return badArg("waffle");
        for (auto it = w.begin(); it != w.end(); ++it)
            if (it.key() != "pitch" && it.key() != "gap") return badArg("waffle." + it.key());
        sheet::WaffleParams wp;
        if (!w.contains("pitch") || !w["pitch"].is_number()) return badArg("waffle.pitch");
        wp.pitch = w["pitch"].get<double>();
        if (!std::isfinite(wp.pitch) || wp.pitch <= a.thickness) return badArg("waffle.pitch");
        if (w.contains("gap")) {
            if (!w["gap"].is_number()) return badArg("waffle.gap");
            wp.gap = w["gap"].get<double>();
            if (!std::isfinite(wp.gap) || wp.gap < 0 || wp.pitch <= a.thickness + wp.gap) return badArg("waffle.gap");
        }
        a.waffle = wp;
    }
    return a;
}

struct HoleEntry {
    Point3 at;
    Vec3 dir;
};
struct PlatesResult {
    sheet::PlatesLayout layout;
    std::vector<const doc::Feature*> holeOf;
    std::map<std::string, HoleEntry> entries;
};

Result<PlatesResult> platesOf(const kernel::Kernel& k, const doc::Document& d, const std::string& source, const Json& params) {
    const int si = d.elementIndex(source);
    if (si < 0 || d.elements()[size_t(si)].kind() != "part") return notFound(source);
    auto a = platesArgs(params);
    if (!a) return a.error();
    doc::Document nd = d;
    nd.activeElement() = source;
    regen::Rebuild rg(k);
    auto r = rg.regenerate(nd, 0);
    if (!r || !r->final) return Error("API_STATE_UNAVAILABLE");
    const auto& fin = *r->final;
    if (fin.bodies.size() != 1) return Error("SHEET_PLATES").with("detail", std::string("bodies"));
    doc::Section s;
    s.plane = a->plane;
    s.offset = "0 mm";
    auto pl = regen::sectionPlaneFromRef(k, regen::SectionModel::ofPart(fin), nd, s);
    if (!pl) return Error("SHEET_PLATES").with("detail", std::string("plane"));
    sheet::PlatesParams pp;
    pp.plane = *pl;
    pp.thickness = a->thickness;
    pp.start = a->start;
    pp.contour = a->contour;
    pp.externalCuts = a->externalCuts;
    pp.waffle = a->waffle;
    const kernel::Shape& body = fin.bodies.front().shape;
    auto l = sheet::platesByPlane(k, body, pp);
    if (!l) return l.error();
    PlatesResult out;
    out.layout = std::move(*l);
    const doc::Element& src = d.elements()[size_t(si)];
    for (const auto& c : out.layout.cuts) {
        const doc::Feature* hole = nullptr;
        if (c.loop.size() == 1 && c.loop[0].kind == sheet::Seg::Kind::Circle) {
            const auto& L = out.layout;
            const Point3 centre = L.origin + c.loop[0].c.x() * L.x + c.loop[0].c.y() * L.y;
            for (const auto& fe : fin.names.faces) {
                if (fe.body != 0) continue;
                const auto si2 = kernel::geometry(k).faceSurface(body, fe.face);
                if (si2.kind != kernel::SurfaceInfo::Kind::Cylinder || si2.dir.cross(L.z).norm() > 1e-6 ||
                    std::abs(si2.radius - c.loop[0].r) > sheet::SHEET_REC_TOL)
                    continue;
                const Vec3 off = centre - si2.point;
                if ((off - off.dot(L.z) * L.z).norm() > sheet::SHEET_REC_TOL) continue;
                const std::string fid = fe.base.substr(0, fe.base.find('.'));
                const auto f = src.find(fid);
                if (f && f->type() == doc::FeatureType::Hole) {
                    const Json& hd = f->pattern()->def();
                    const std::string kind = hd.value("kind", "");
                    if (kind == "simple" || kind == "tapped") hole = f.get();
                    if (kind == "counterbore" || kind == "countersink")
                        if (const auto sk = fin.sketches.find(hd.value("sketch", "")); sk != fin.sketches.end()) {
                            const bool rev = hd.value("reverse", false);
                            out.entries[f->id()] = {sk->second.frame.origin, sk->second.frame.normal.normalized() * (rev ? 1.0 : -1.0)};
                            hole = f.get();
                        }
                }
                break;
            }
        }
        out.holeOf.push_back(hole);
    }
    return out;
}

Result<Json> writePlateCuts(doc::Document& nd, const std::string& asmId, const PlatesResult& pr, const Json& keys) {
    const auto& L = pr.layout;
    Json ids = Json::array();
    const std::string before = nd.activeElement();
    nd.activeElement() = asmId;
    auto arr = [](const Vec3& v) { return Json::array({v.x(), v.y(), v.z()}); };
    std::set<std::string> stepped;
    for (size_t ci = 0; ci < L.cuts.size(); ++ci) {
        const auto& c = L.cuts[ci];
        const doc::Feature* hole = pr.holeOf[ci];
        const auto entry = hole ? pr.entries.find(hole->id()) : pr.entries.end();
        const bool step = entry != pr.entries.end();
        if (step && !stepped.insert(hole->id()).second) continue;
        const std::string sid = doc::allocate(nd, doc::IdKind::Feature);
        Json sj = Json::object();
        sj["id"] = sid;
        sj["type"] = "sketch";
        sj["name"] = doc::defaultFeatureName(nd.active(), doc::FeatureType::Sketch, std::string());
        sj["suppressed"] = false;
        sj["plane"] = Json{{"frame", {{"origin", arr(L.origin + c.z1 * L.z)}, {"x", arr(L.x)}, {"y", arr(L.y)}}}};
        bool down = true;
        if (step) {
            const double ze = (entry->second.at - L.origin).dot(L.z);
            down = entry->second.dir.dot(L.z) < 0;
            sj["plane"] = Json{{"frame", {{"origin", arr(L.origin + ze * L.z)}, {"x", arr(L.x)}, {"y", arr(down ? L.y : Vec3(-L.y))}}}};
        }
        Json ents = Json::array();
        auto point = [&](const Point2& q) {
            const std::string id = doc::allocate(nd, doc::IdKind::Entity);
            ents.push_back(Json{{"id", id}, {"type", "point"}, {"x", q.x()}, {"y", q.y()}});
            return id;
        };
        if (hole) {
            point(step && !down ? Point2(c.loop[0].c.x(), -c.loop[0].c.y()) : c.loop[0].c);
        } else {
            std::vector<std::string> starts;
            for (const auto& g : c.loop)
                if (g.kind != sheet::Seg::Kind::Circle) starts.push_back(point(g.rev ? g.b : g.a));
            size_t si = 0;
            for (const auto& g : c.loop) {
                const std::string id = doc::allocate(nd, doc::IdKind::Entity);
                if (g.kind == sheet::Seg::Kind::Circle) {
                    ents.push_back(Json{{"id", id}, {"type", "circle"}, {"center", point(g.c)}, {"r", g.r}});
                    continue;
                }
                const std::string a = starts[si], b = starts[(si + 1) % starts.size()];
                ++si;
                if (g.kind == sheet::Seg::Kind::Line) ents.push_back(Json{{"id", id}, {"type", "line"}, {"p1", a}, {"p2", b}});
                else
                    ents.push_back(Json{{"id", id}, {"type", "arc"}, {"center", point(g.c)}, {"start", g.rev ? b : a}, {"end", g.rev ? a : b}});
            }
        }
        sj["entities"] = ents;
        sj["constraints"] = Json::array();
        auto r1 = applyFeatureJson(nd, sid, sj, int(nd.active().features().size()), false);
        if (!r1) return r1.error();
        nd = std::move(*r1);
        Json targets = Json::array();
        for (size_t cj = ci; cj < L.cuts.size(); ++cj) {
            if (cj != ci && (!step || pr.holeOf[cj] != hole)) continue;
            for (const auto& key : L.cuts[cj].keys)
                if (std::find(targets.begin(), targets.end(), keys[key]) == targets.end()) targets.push_back(keys[key]);
            if (!step) break;
        }
        Json def;
        doc::FeatureType ft;
        if (hole) {
            def = doc::featureToJsonValue(*hole);
            for (const char* k : {"id", "name", "suppressed"}) def.erase(k);
            def["sketch"] = sid;
            def["end"] = {{"type", "throughAll"}};
            def.erase("reverse");
            def.erase("cut");
            def.erase("tolerances");
            def["targets"] = targets;
            ft = doc::FeatureType::Hole;
        } else {
            def = {{"type", "extrude"}, {"sketch", sid}, {"profiles", "all"}, {"direction", "reverse"}, {"end", {{"type", "throughAll"}}},
                   {"operation", "cut"}, {"targets", targets}};
            ft = doc::FeatureType::Extrude;
        }
        const std::string fid = doc::allocate(nd, doc::IdKind::Feature);
        auto fj = featureJsonFromDefinition(def, fid, doc::defaultFeatureName(nd.active(), ft, doc::definitionNameOperation(def)), false);
        if (!fj) return fj.error();
        auto r2 = applyFeatureJson(nd, fid, *fj, int(nd.active().features().size()), false);
        if (!r2) return r2.error();
        nd = std::move(*r2);
        ids.push_back(sid);
        ids.push_back(fid);
    }
    nd.activeElement() = before;
    return ids;
}

}

namespace {

void linkedTexts(const Json& record, const std::string& ownerFile, const regen::LinkMap& links, std::set<std::string>& seen, std::string& text) {
    std::vector<const Json*> stack = {&record};
    while (!stack.empty()) {
        const Json* j = stack.back();
        stack.pop_back();
        if (j->is_object() || j->is_array()) {
            for (const auto& v : *j) stack.push_back(&v);
            continue;
        }
        if (!j->is_string()) continue;
        const std::string key = regen::linkKey(&links, ownerFile, j->get<std::string>());
        const auto it = links.find(key);
        if (it == links.end() || !seen.insert(key).second) continue;
        text += "\n@" + key + "=";
        if (!it->second.doc) {
            text += "E:" + (it->second.error ? it->second.error->code : std::string());
            continue;
        }
        doc::Document ld = *static_cast<const doc::Document*>(it->second.doc);
        ld.savedBy().reset(), ld.geometryCache().reset(), ld.activeElement().clear();
        text += doc::serialize(ld);
        linkedTexts(doc::documentToJsonValue(ld), key, links, seen, text);
    }
}

}

std::string SheetApi::generatedSourceKey(const doc::Document& d, const std::string& source, const regen::LinkMap* links,
                                         const std::string& selfPath) {
    const int si = d.elementIndex(source);
    if (si < 0) return {};
    const Json record = doc::elementToJsonValue(d.elements()[size_t(si)]);
    std::string text = record.dump();
    if (!links) {
        for (const auto& v : d.variables()) text += "\n" + v.name + "=" + v.expr;
    } else {
        for (const auto& v : d.variables()) text += "\n" + v.name + "=" + d.effectiveExpr(v);
        text += "\n#" + d.lengthUnit() + " " + d.angleUnit();
        std::set<std::string> seen;
        linkedTexts(record, selfPath, *links, seen, text);
    }
    char b[32];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(hash64(text)));
    return b;
}

Result<Json> SheetApi::platesLayout(const std::string& source, const Json& params) const {
    auto pr = platesOf(self().kernel(), self().doc(), source, params);
    if (!pr) return pr.error();
    const sheet::PlatesLayout* l = &pr->layout;
    Json parts = Json::array(), warnings = Json::array(), cuts = Json::array();
    for (const auto& c : l->cuts) cuts.push_back({{"from", c.fromLayer}, {"to", c.toLayer}, {"plates", c.keys}});
    for (const auto& p : l->parts) parts.push_back({{"key", p.key}, {"layer", p.layer}, {"area", p.area}});
    for (const auto& w : l->warnings) {
        Json x = {{"code", w.code}};
        if (auto it = w.params.find("layer"); it != w.params.end() && std::holds_alternative<double>(it->second))
            x["layer"] = int(std::get<double>(it->second));
        warnings.push_back(x);
    }
    for (size_t i = 0; i < l->parts.size(); ++i)
        if (l->parts[i].slotCount) parts[i]["slots"] = l->parts[i].slotCount;
    return Json{{"thickness", l->thickness}, {"layers", l->layers}, {"parts", parts}, {"cuts", cuts}, {"warnings", warnings}};
}

Result<std::string> SheetApi::platesByPlane(const std::string& source, const Json& params, const std::string& assembly) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (const auto open = self().openSketch()) return Error("API_SKETCH_OPEN").with("id", *open);
    if (!assembly.empty()) {
        const int ai = self().doc().elementIndex(assembly);
        if (ai < 0 || !self().doc().elements()[size_t(ai)].isAssembly()) return notFound(assembly);
        const auto& g = self().doc().elements()[size_t(ai)].generated();
        if (!g || g->value("kind", "") != "plates" || g->value("source", "") != source) return badArg("assembly");
    }
    auto pr = platesOf(self().kernel(), self().doc(), source, params);
    if (!pr) return pr.error();
    const sheet::PlatesLayout* l = &pr->layout;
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
    std::vector<GeneratedPart> gparts;
    for (const auto& p : l->parts) gparts.push_back({p.key, &p.model});
    int removed = 0;
    auto keys = writeGeneratedParts(nd, asmId, srcName, l->thickness, gparts, nullptr, &removed);
    if (!keys) return keys.error();
    {
        doc::Element& ae = nd.elements()[size_t(nd.elementIndex(asmId))];
        std::set<std::string> old;
        if (ae.generated() && ae.generated()->contains("cuts"))
            for (const auto& c : (*ae.generated())["cuts"]) old.insert(c.get<std::string>());
        auto& fs = ae.features();
        fs.erase(std::remove_if(fs.begin(), fs.end(), [&](const doc::FeaturePtr& f) { return old.count(f->id()); }), fs.end());
        if (ae.rollback().kind == doc::Rollback::Kind::After && old.count(ae.rollback().feature)) ae.rollback() = {doc::Rollback::Kind::End, {}};
    }
    auto cutIds = writePlateCuts(nd, asmId, *pr, *keys);
    if (!cutIds) return cutIds.error();
    doc::Element& ae = nd.elements()[size_t(nd.elementIndex(asmId))];
    Json stored = params;
    if (stored.is_object() && stored.value("contour", "") == "middle") stored.erase("contour");
    ae.generated() = Json{{"kind", "plates"}, {"source", source}, {"params", stored}, {"keys", *keys}, {"sourceKey", generatedSourceKey(nd, source, &self().links(), self().selfPath())}};
    if (!cutIds->empty()) (*ae.generated())["cuts"] = *cutIds;
    nd.activeElement() = asmId;
    if (auto s = self().commit(std::move(nd), "undo.platesByPlane", {}, asmId); !s) return s.error();
    return asmId;
}

bool SheetApi::generatedOutdated(const std::string& assembly) const {
    const int ai = self().doc().elementIndex(assembly);
    if (ai < 0) return false;
    const auto& g = self().doc().elements()[size_t(ai)].generated();
    if (!g || !g->contains("sourceKey") || !(*g)["sourceKey"].is_string() || g->value("detached", false)) return false;
    const std::string stored = (*g)["sourceKey"].get<std::string>(), source = g->value("source", "");
    return stored != generatedSourceKey(self().doc(), source, &self().links(), self().selfPath()) &&
           stored != generatedSourceKey(self().doc(), source);
}

}
