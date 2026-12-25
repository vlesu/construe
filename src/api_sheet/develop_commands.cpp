// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sheet/sheet.h"

#include "base_json/json.h"
#include "base_geom/constants.h"
#include "doc/naming.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"
#include "regen/names.h"
#include "regen/rebuild.h"
#include "regen/sheet_part.h"
#include "sheet/bodies.h"
#include "sheet/features.h"
#include "sheet/layouts.h"
#include "sheet/model.h"

#include <algorithm>
#include <cmath>
#include <regex>
#include <set>

namespace construe::api {

using namespace sheet_detail;

namespace {

struct DevelopArgs {
    sheet::DevelopParams params;
    std::optional<std::vector<std::string>> open;
    std::optional<std::string> seamAt;
};

std::optional<double> elbowSeam(const Json& v) {
    if (v == "short") return 0.0;
    if (v == "long") return PI;
    if (v == "side") return PI / 2;
    if (v.is_number() && std::isfinite(v.get<double>())) return v.get<double>() * PI / 180;
    return std::nullopt;
}

Result<DevelopArgs> developArgs(const Json& p) {
    DevelopArgs a;
    if (!p.is_object()) return badArg("params");
    static const std::set<std::string> known = {"thickness", "kFactor", "side", "open", "seam", "parts", "maxWidth",
                                                "seamAllowance", "gap", "marks", "elbow"};
    for (auto it = p.begin(); it != p.end(); ++it)
        if (!known.count(it.key())) return badArg(it.key());
    if (!p.contains("thickness") || !p["thickness"].is_number()) return badArg("thickness");
    a.params.thickness = p["thickness"].get<double>();
    if (!std::isfinite(a.params.thickness) || a.params.thickness < sheet::SHEET_MIN_THICKNESS) return badArg("thickness");
    if (p.contains("kFactor")) {
        if (!p["kFactor"].is_number()) return badArg("kFactor");
        a.params.kFactor = p["kFactor"].get<double>();
        if (!(a.params.kFactor >= 0 && a.params.kFactor <= 1)) return badArg("kFactor");
    }
    if (p.contains("side")) {
        if (p["side"] == "inward") a.params.side = sheet::DevelopSide::Inward;
        else if (p["side"] == "outward") a.params.side = sheet::DevelopSide::Outward;
        else if (p["side"] == "middle") a.params.side = sheet::DevelopSide::Middle;
        else return badArg("side");
    }
    if (p.contains("open")) {
        if (!p["open"].is_array()) return badArg("open");
        std::vector<std::string> names;
        for (const auto& n : p["open"]) {
            if (!n.is_string() || n.get<std::string>().empty()) return badArg("open");
            names.push_back(n);
        }
        a.open = names;
    }
    if (p.contains("seam")) {
        if (p["seam"].is_string() && !p["seam"].get<std::string>().empty()) a.seamAt = p["seam"].get<std::string>();
        else if (!p["seam"].is_number() || !std::isfinite(p["seam"].get<double>())) return badArg("seam");
        else a.params.seam = p["seam"].get<double>() * PI / 180;
    }
    if (p.contains("parts")) {
        if (!isIntegral(p["parts"]) || p["parts"].get<int>() < 1) return badArg("parts");
        a.params.parts = p["parts"].get<int>();
    }
    for (const char* key : {"maxWidth", "seamAllowance", "gap"})
        if (p.contains(key)) {
            if (!p[key].is_number() || !(p[key].get<double>() >= 0) || !std::isfinite(p[key].get<double>())) return badArg(key);
            const double v = p[key].get<double>();
            (std::string(key) == "maxWidth" ? a.params.maxWidth : std::string(key) == "gap" ? a.params.gap : a.params.seamAllowance) = v;
        }
    if (p.contains("marks")) {
        if (!p["marks"].is_boolean()) return badArg("marks");
        a.params.marks = p["marks"].get<bool>();
    }
    if (p.contains("elbow")) {
        const Json& e = p["elbow"];
        if (e.is_boolean()) {
            if (e.get<bool>()) a.params.elbow = sheet::ElbowParams{};
        } else if (e.is_object()) {
            static const std::set<std::string> ek = {"links", "tol", "seam", "alternate", "overlap"};
            for (auto it = e.begin(); it != e.end(); ++it)
                if (!ek.count(it.key())) return badArg("elbow");
            sheet::ElbowParams ep;
            if (e.contains("links")) {
                if (!isIntegral(e["links"]) || e["links"].get<int>() < 2) return badArg("elbow");
                ep.links = e["links"].get<int>();
            }
            if (e.contains("tol")) {
                if (!e["tol"].is_number() || !(e["tol"].get<double>() > 0)) return badArg("elbow");
                ep.tol = e["tol"].get<double>();
            }
            if (e.contains("seam")) {
                const auto sv = elbowSeam(e["seam"]);
                if (!sv) return badArg("elbow");
                ep.seamAngle = *sv;
            }
            if (e.contains("alternate")) {
                if (!e["alternate"].is_boolean()) return badArg("elbow");
                ep.alternate = e["alternate"].get<bool>();
            }
            if (e.contains("overlap")) {
                if (!e["overlap"].is_number() || !(e["overlap"].get<double>() >= 0)) return badArg("elbow");
                ep.overlap = e["overlap"].get<double>();
            }
            a.params.elbow = ep;
        } else {
            return badArg("elbow");
        }
    }
    return a;
}

struct DevelopResult {
    sheet::DevelopLayout layout;
    naming::NameTable names;
};

Result<DevelopResult> developOf(const kernel::Kernel& k, const doc::Document& d, const std::string& source, const Json& params) {
    const int si = d.elementIndex(source);
    if (si < 0 || d.elements()[size_t(si)].kind() != "part") return notFound(source);
    if (d.elements()[size_t(si)].sheetMetal()) return Error("SHEET_DEVELOP").with("detail", std::string("sheet"));
    auto a = developArgs(params);
    if (!a) return a.error();
    doc::Document nd = d;
    nd.activeElement() = source;
    regen::Rebuild rg(k);
    auto r = rg.regenerate(nd, 0);
    if (!r || !r->final) return Error("API_STATE_UNAVAILABLE");
    const auto& fin = *r->final;
    if (fin.bodies.size() != 1) return Error("SHEET_DEVELOP").with("detail", std::string("bodies"));
    const kernel::Shape& body = fin.bodies.front().shape;
    const int faces = kernel::topology(k).counts(body).faces;
    std::vector<std::string> full(size_t(std::max(faces, 0)));
    for (const auto& fe : fin.names.faces)
        if (fe.body == 0 && fe.face >= 0 && fe.face < faces) full[size_t(fe.face)] = fe.full;
    if (a->open) {
        std::vector<int> open;
        for (const auto& n : *a->open) {
            int f = -1;
            for (const auto& fe : fin.names.faces)
                if (fe.body == 0 && (fe.full == n || fe.base == n)) f = fe.face;
            if (f < 0) return Error("SHEET_DEVELOP").with("detail", std::string("open")).with("name", n);
            open.push_back(f);
        }
        a->params.open = open;
    }
    if (a->seamAt) {
        std::optional<Point3> at;
        for (const auto& ve : fin.names.vertices)
            if (ve.body == 0 && ve.full == *a->seamAt) at = ve.key;
        for (const auto& ee : fin.names.edges)
            if (ee.body == 0 && ee.full == *a->seamAt && !ee.kernelEdges.empty()) at = kernel::measure(k).edgeMidpoint(body, ee.kernelEdges.front());
        if (!at) return Error("SHEET_DEVELOP").with("detail", std::string("seam")).with("name", *a->seamAt);
        a->params.seamAt = at;
    }
    auto l = sheet::developSheets(k, body, full, a->params);
    if (!l) return l.error();
    DevelopResult out{std::move(*l), fin.names};
    for (auto& w : out.layout.warnings) naming::faceIndexToPlace(w, out.names);
    return out;
}

}

Result<Json> SheetApi::developLayout(const std::string& source, const Json& params) const {
    auto dr = developOf(self().kernel(), self().doc(), source, params);
    if (!dr) return dr.error();
    const auto& l = dr->layout;
    Json parts = Json::array(), open = Json::array(), warnings = Json::array();
    for (const auto& p : l.parts) {
        Json x = {{"key", p.key}, {"kind", p.ruled ? "ruled" : p.roll ? "roll" : "wall"}, {"area", p.area}};
        if (p.ruled) x["maxStrain"] = p.maxStrain;
        if (p.parts > 1) x["part"] = p.part + 1, x["parts"] = p.parts;
        if (p.link >= 0) x["link"] = p.link + 1, x["links"] = p.links;
        if (!p.marks.empty()) {
            Json mk = Json::array();
            for (const auto& m : p.marks) mk.push_back({{"x", m.at.x()}, {"y", m.at.y()}, {"edge", m.edge}, {"angle", m.angle}});
            x["marks"] = mk;
        }
        parts.push_back(std::move(x));
    }
    for (int f : l.open)
        for (const auto& fe : dr->names.faces)
            if (fe.body == 0 && fe.face == f) {
                open.push_back(fe.full);
                break;
            }
    for (const auto& w : l.warnings) {
        Json x = {{"code", w.code}};
        if (const auto* n = w.stringParam("name")) x["face"] = *n;
        if (const auto* dd = w.stringParam("detail")) x["detail"] = *dd;
        warnings.push_back(x);
    }
    return Json{{"thickness", l.thickness}, {"parts", parts}, {"open", open}, {"warnings", warnings}};
}

namespace {

Result<Json> writeMarkSketches(doc::Document& nd, const std::string& asmId, const sheet::DevelopLayout& l, const Json& keys,
                               const Json& oldMarks) {
    Json out = Json::object();
    const std::string before = nd.activeElement();
    for (const auto& p : l.parts) {
        const std::string inst = keys.value(p.key, std::string());
        std::string partId;
        for (const auto& in : nd.elements()[size_t(nd.elementIndex(asmId))].instances())
            if (in.id() == inst) partId = in.refElement();
        const int pe = partId.empty() ? -1 : nd.elementIndex(partId);
        if (pe < 0) continue;
        const std::string oldId = oldMarks.value(p.key, std::string());
        const int oldIdx = oldId.empty() ? -1 : nd.elements()[size_t(pe)].indexOf(oldId);
        if (p.marks.empty()) {
            if (oldIdx >= 0) nd.elements()[size_t(pe)].features().erase(nd.elements()[size_t(pe)].features().begin() + oldIdx);
            continue;
        }
        const sheet::Piece& pc = p.model.pieces.front();
        Json ents = Json::array();
        nd.activeElement() = partId;
        for (const auto& mk : p.marks) {
            Vec2 dir(0, 1);
            if (pc.kind == sheet::Piece::Kind::Roll && pc.roll.kind == kernel::DevelopMap::Kind::Cone) {
                const Point2 apex(0, -pc.roll.radius / std::sin(pc.roll.halfAngle));
                dir = (mk.at - apex).normalized();
            }
            if (!sheet::insideRegion(pc.region, mk.at + sheet::SHEET_MARK_LENGTH / 2 * dir, sheet::SHEET_MATCH_TOL)) dir = -dir;
            const Point2 b = mk.at + sheet::SHEET_MARK_LENGTH * dir;
            const std::string pa = doc::allocate(nd, doc::IdKind::Entity), pb = doc::allocate(nd, doc::IdKind::Entity),
                              ln = doc::allocate(nd, doc::IdKind::Entity);
            ents.push_back({{"id", pa}, {"type", "point"}, {"x", mk.at.x()}, {"y", mk.at.y()}});
            ents.push_back({{"id", pb}, {"type", "point"}, {"x", b.x()}, {"y", b.y()}});
            ents.push_back({{"id", ln}, {"type", "line"}, {"p1", pa}, {"p2", pb}});
        }
        const Json def = {{"type", "sketch"}, {"plane", {{"sheetFlat", true}}}, {"entities", ents}, {"constraints", Json::array()}};
        const std::string id = oldIdx >= 0 ? oldId : doc::allocate(nd, doc::IdKind::Feature);
        const std::string name = oldIdx >= 0 ? nd.elements()[size_t(pe)].features()[size_t(oldIdx)]->name()
                                             : doc::defaultFeatureName(nd.active(), doc::FeatureType::Sketch);
        auto fj = featureJsonFromDefinition(def, id, name, false);
        if (!fj) return fj.error();
        auto rr = applyFeatureJson(nd, id, *fj, oldIdx >= 0 ? oldIdx : 1, oldIdx >= 0);
        if (!rr) return rr.error();
        nd = std::move(*rr);
        out[p.key] = id;
    }
    nd.activeElement() = before;
    return out;
}

}

Result<std::string> SheetApi::developInto(doc::Document& nd, const std::string& source, const Json& params, const std::string& assembly) const {
    auto dr = developOf(self().kernel(), nd, source, params);
    if (!dr) return dr.error();
    const auto& l = dr->layout;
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
    for (const auto& p : l.parts) gparts.push_back({p.key, &p.model});
    Json oldMarks = Json::object();
    if (const auto& g = nd.elements()[size_t(nd.elementIndex(asmId))].generated(); g && g->contains("marks") && (*g)["marks"].is_object())
        oldMarks = (*g)["marks"];
    auto keys = writeGeneratedParts(nd, asmId, srcName, l.thickness, gparts, nullptr);
    if (!keys) return keys.error();
    auto marks = writeMarkSketches(nd, asmId, l, *keys, oldMarks);
    if (!marks) return marks.error();
    doc::Element& ae = nd.elements()[size_t(nd.elementIndex(asmId))];
    ae.generated() = Json{{"kind", "develop"}, {"source", source}, {"params", params}, {"keys", *keys}, {"sourceKey", generatedSourceKey(nd, source, &self().links(), self().selfPath())}};
    if (!marks->empty()) (*ae.generated())["marks"] = *marks;
    for (const auto& p : l.parts) {
        if (p.link < 0 && p.parts <= 1) continue;
        const std::string inst = keys->value(p.key, std::string());
        for (const auto& in : nd.elements()[size_t(nd.elementIndex(asmId))].instances()) {
            if (in.id() != inst) continue;
            const int pe = nd.elementIndex(in.refElement());
            if (pe < 0) break;
            std::string& name = nd.elements()[size_t(pe)].name();
            static const std::regex tagged(R"( \(\d+/\d+(, \d+/\d+)?\)$)");
            name = std::regex_replace(name, tagged, "");
            std::string tag;
            if (p.link >= 0) tag = std::to_string(p.link + 1) + "/" + std::to_string(p.links);
            if (p.parts > 1) tag += (tag.empty() ? "" : ", ") + std::to_string(p.part + 1) + "/" + std::to_string(p.parts);
            name += " (" + tag + ")";
            break;
        }
    }
    const std::optional<Json> material = nd.elements()[size_t(nd.elementIndex(source))].material();
    if (material) {
        std::set<std::string> blanks;
        for (const auto& in : nd.elements()[size_t(nd.elementIndex(asmId))].instances()) blanks.insert(in.refElement());
        for (auto& e : nd.elements())
            if (blanks.count(e.id()) && e.generatedBy() && !e.material()) e.material() = material;
    }
    return asmId;
}

namespace {

Result<std::vector<std::string>> partsOfInstances(const doc::Document& d, const std::vector<std::string>& instances) {
    if (!d.active().isAssembly()) return Error("API_INVALID_ARGUMENT").with("name", std::string("instances"));
    if (instances.empty()) return badArg("instances");
    std::vector<std::string> parts;
    for (const auto& id : instances) {
        const doc::Instance* in = nullptr;
        for (const auto& x : d.active().instances())
            if (x.id() == id) in = &x;
        if (!in) return notFound(id);
        const int pi = in->refFile().empty() ? d.elementIndex(in->refElement()) : -1;
        if (pi < 0 || d.elements()[size_t(pi)].kind() != "part" || d.elements()[size_t(pi)].sheetMetal())
            return Error("SHEET_DEVELOP").with("detail", std::string("instance")).with("id", id);
        if (std::find(parts.begin(), parts.end(), in->refElement()) == parts.end()) parts.push_back(in->refElement());
    }
    return parts;
}

}

Result<std::string> SheetApi::developSheets(const std::string& source, const Json& params, const std::string& assembly) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (const auto open = self().openSketch()) return Error("API_SKETCH_OPEN").with("id", *open);
    if (!assembly.empty()) {
        const int ai = self().doc().elementIndex(assembly);
        if (ai < 0 || !self().doc().elements()[size_t(ai)].isAssembly()) return notFound(assembly);
        const auto& g = self().doc().elements()[size_t(ai)].generated();
        if (!g || g->value("kind", "") != "develop" || g->value("source", "") != source) return badArg("assembly");
    }
    doc::Document nd = self().doc();
    auto asmId = developInto(nd, source, params, assembly);
    if (!asmId) return asmId.error();
    nd.activeElement() = *asmId;
    if (auto s = self().commit(std::move(nd), "undo.developSheets", {}, *asmId); !s) return s.error();
    return *asmId;
}

Result<Json> SheetApi::developInstancesLayout(const std::vector<std::string>& instances, const Json& params) const {
    auto parts = partsOfInstances(self().doc(), instances);
    if (!parts) return parts.error();
    Json out = Json::array();
    for (const auto& p : *parts) {
        auto l = developLayout(p, params);
        if (!l) return l.error();
        (*l)["source"] = p;
        out.push_back(std::move(*l));
    }
    return out;
}

Result<std::vector<std::string>> SheetApi::developInstances(const std::vector<std::string>& instances, const Json& params) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (const auto open = self().openSketch()) return Error("API_SKETCH_OPEN").with("id", *open);
    auto parts = partsOfInstances(self().doc(), instances);
    if (!parts) return parts.error();
    doc::Document nd = self().doc();
    std::vector<std::string> out;
    for (const auto& p : *parts) {
        auto a = developInto(nd, p, params, {});
        if (!a) return a.error();
        out.push_back(*a);
    }
    const std::string active = nd.activeElement();
    if (auto s = self().commit(std::move(nd), "undo.developSheets", {}, active); !s) return s.error();
    return out;
}

}
