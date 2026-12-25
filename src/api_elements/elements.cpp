// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_elements/elements.h"

#include "api/errors.h"
#include "api/owned_cuts.h"
#include "api/theme_host.h"
#include "appearance/appearance.h"
#include "appearance/library.h"
#include "base_util/strings.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "kernel/kernel_measure.h"
#include "regen/names.h"
#include "regen/part_model.h"
#include "regen/part_queries.h"
#include "regen/rebuild.h"
#include "regen/sheet_part.h"
#include "sheet/features.h"
#include "sheet/model.h"

#include <algorithm>
#include <set>
#include <utility>

namespace construe::api_elements {

namespace {

ThemeHost H(Session* s) {
    return ThemeHost(*s);
}

CommitOptions subject(const std::string& id) {
    CommitOptions o;
    o.subject = id;
    return o;
}

Result<std::string> checkedObjectName(const std::string& name) {
    std::string n = trim(name);
    if (n.empty()) return Error("API_INVALID_NAME").with("name", name);
    return n;
}

Status requirePartOrBody(const doc::Document& d) {
    const doc::Element& a = d.active();
    if (a.kind() != "part" && !a.isBody()) return notPart(a.id());
    return okStatus();
}

BBox3 partBox(ThemeHost h, const std::string& element) {
    BBox3 box;
    auto d = h.exportDocument(element);
    if (!d) return box;
    auto r = h.elementResult(*d);
    if (!r || !*r || !(*r)->final) return box;
    for (const auto& b : (*r)->final->bodies) box.extend(kernel::measure(h.kernel()).bbox(b.shape));
    return box;
}

int insertionIndex(const doc::Element& el) {
    switch (el.rollback().kind) {
        case doc::Rollback::Kind::End: return static_cast<int>(el.features().size());
        case doc::Rollback::Kind::Start: return 0;
        case doc::Rollback::Kind::After: return el.indexOf(el.rollback().feature) + 1;
    }
    return static_cast<int>(el.features().size());
}

Json featureJsonFromDefinition(const Json& def, const std::string& id, const std::string& name) {
    Json fj = def;
    fj["id"] = id;
    fj["name"] = name;
    fj["suppressed"] = false;
    return fj;
}

Result<doc::Document> applyFeatureJson(const doc::Document& base, const Json& fj, int index) {
    const int ei = base.activeIndex();
    Json el = base.unknownFields().empty() ? doc::elementToJsonValue(base.active())
                                         : doc::documentToJsonValue(base)["elements"][size_t(ei)];
    if (!el.contains("features") || el["features"].is_null()) el["features"] = Json::array();
    Json& rs = el["features"];
    const size_t idx = std::min(size_t(index), rs.size());
    rs.insert(rs.begin() + std::ptrdiff_t(idx), fj);
    auto r = doc::replaceElementJson(base, size_t(ei), el, "features", idx);
    if (!r) return r.error();
    r->activeElement() = base.activeElement();
    return r;
}

bool isColor(const Json& c) {
    if (!c.is_string()) return false;
    const std::string s = c;
    if (s.size() != 7 || s[0] != '#') return false;
    for (size_t i = 1; i < 7; ++i)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'A' && s[i] <= 'F'))) return false;
    return true;
}

}

Elements::Elements(Session& s) : s_(&s) {}

Elements of(Session& s) {
    return Elements(s);
}

const Elements of(const Session& s) {
    return Elements(const_cast<Session&>(s));
}

Result<std::string> Elements::addElement(const std::string& kind) {
    if (auto s = H(s_).checkNoDrag(); !s) return s.error();
    if (kind != "part" && kind != "sheetPart" && kind != "assembly" && kind != "drawing" && kind != "specification")
        return badArg("kind");
    if (auto c = H(s_).editContext().sketch) return Error("API_SKETCH_OPEN").with("id", *c);
    doc::Document nd = *H(s_).document();
    if (kind == "specification" && !nd.active().isAssembly()) return notAssembly(nd.active().id());
    const std::string activeAssembly = nd.active().id();
    doc::Element e;
    e.id() = doc::allocate(nd, doc::IdKind::Element);
    e.kind() = kind == "sheetPart" ? "part" : kind;
    e.name() = doc::defaultElementName(nd, e.kind());
    if (kind == "sheetPart") e.sheetMetal() = true;
    if (kind == "drawing") {
        doc::Sheet sh;
        sh.id() = doc::allocate(nd, doc::IdKind::Sheet);
        sh.name() = doc::defaultSheetName(e);
        e.sheets().push_back(std::move(sh));
        e.hatchNarrow() = true;
    }
    if (kind == "specification") e.specAssembly() = activeAssembly;
    const std::string id = e.id();
    nd.elements().push_back(std::move(e));
    nd.activeElement() = id;
    if (kind == "sheetPart") {
        const std::string fid = doc::allocate(nd, doc::IdKind::Feature);
        auto fj = featureJsonFromDefinition({{"type", "sheetMetal"}, {"thickness", "2 mm"}, {"radius", "2 mm"}}, fid,
                                            doc::defaultFeatureName(nd.active(), doc::FeatureType::SheetMetal, ""));
        auto r = applyFeatureJson(nd, fj, 0);
        if (!r) return r.error();
        nd = std::move(*r);
    }
    if (auto s = H(s_).commit(std::move(nd), "undo.addElement", subject(id)); !s) return s.error();
    return id;
}

Status Elements::sheetConvertCheck() const {
    const auto d = H(s_).document();
    const doc::Element& el = d->active();
    if ((el.kind() != "part" && el.kind() != "body") || el.isSheetPart()) return badArg("kind");
    const PartResultPtr r = H(s_).result();
    if (!r || !r->final) return Error("API_STATE_UNAVAILABLE");
    const auto& fin = *r->final;
    if (fin.sheet && !fin.sheet->body.empty())
        for (const auto& b : fin.bodies)
            if (b.id == fin.sheet->body && b.shape == fin.sheet->folded) return okStatus();
    if (fin.bodies.size() != 1) return Error("SHEET_RECOGNIZE").with("detail", std::string("bodies"));
    const regen::Body& b = fin.bodies.front();
    auto m = sheet::recognize(H(s_).kernel(), b.shape, b.bases, sheet::Params{}, std::nullopt, std::nullopt, "check");
    if (m) return okStatus();
    Error e = m.error();
    naming::faceIndexToPlace(e, fin.names);
    return e;
}

Status Elements::convertPart(const std::string& id, const std::string& kind) {
    if (auto s = H(s_).checkNoDrag(); !s) return s;
    if (auto c = H(s_).editContext().sketch) return Error("API_SKETCH_OPEN").with("id", *c);
    doc::Document nd = *H(s_).document();
    const int i = nd.elementIndex(id);
    const bool body = i >= 0 && nd.elements()[size_t(i)].kind() == "body";
    if (i < 0 || (nd.elements()[size_t(i)].kind() != "part" && !body)) return notFound(id);
    if (kind != "sheet" && kind != "part") return badArg("kind");
    const bool toSheet = kind == "sheet";
    if (nd.elements()[size_t(i)].isSheetPart() == toSheet || (body && !toSheet)) return badArg("kind");
    nd.activeElement() = id;
    if (body) nd.elements()[size_t(i)].kind() = "part";
    if (!toSheet) {
        nd.elements()[size_t(i)].sheetMetal() = false;
        return H(s_).commit(std::move(nd), "undo.convertToPart", subject(id));
    }
    {
        regen::Rebuild rg(H(s_).kernel());
        auto r0 = rg.regenerate(nd, 0);
        if (!r0) return Error("API_STATE_UNAVAILABLE");
        const auto& fin = r0->final;
        bool sheetBody = false;
        if (fin && fin->sheet && !fin->sheet->body.empty())
            for (const auto& b : fin->bodies) sheetBody = sheetBody || (b.id == fin->sheet->body && b.shape == fin->sheet->folded);
        if (sheetBody && !body) {
            nd.elements()[size_t(i)].sheetMetal() = true;
            return H(s_).commit(std::move(nd), "undo.convertToSheet", subject(id));
        }
    }
    const int pos = insertionIndex(nd.active());
    const bool markerAtEnd = nd.active().rollback().kind == doc::Rollback::Kind::End;
    const std::string fid = doc::allocate(nd, doc::IdKind::Feature);
    auto fj = featureJsonFromDefinition({{"type", "sheetMetal"}, {"recognize", true}}, fid,
                                        doc::defaultFeatureName(nd.active(), doc::FeatureType::SheetMetal, ""));
    auto r = applyFeatureJson(nd, fj, pos);
    if (!r) return r.error();
    if (!markerAtEnd) r->active().rollback() = {doc::Rollback::Kind::After, fid};
    r->active().sheetMetal() = true;
    regen::Rebuild rg(H(s_).kernel());
    auto res = rg.regenerate(*r, 0);
    if (!res) return Error("API_STATE_UNAVAILABLE");
    if (auto it = res->featureStatus.find(fid); it != res->featureStatus.end())
        for (const auto& msg : it->second.messages)
            if (msg.error) return msg.e;
    return H(s_).commit(std::move(*r), "undo.convertToSheet", subject(id));
}

Status Elements::renameElement(const std::string& id, const std::string& name) {
    if (auto s = H(s_).checkNoDrag(); !s) return s;
    doc::Document nd = *H(s_).document();
    const int i = nd.elementIndex(id);
    if (i < 0) return notFound(id);
    const auto checked = checkedObjectName(name);
    if (!checked) return checked.error();
    const std::string& n = *checked;
    const std::string old = nd.elements()[static_cast<size_t>(i)].name();
    nd.elements()[static_cast<size_t>(i)].name() = n;
    if (nd.elements()[static_cast<size_t>(i)].isDrawing()) nd.elements()[static_cast<size_t>(i)].nameManual() = true;
    for (auto& el : nd.elements())
        for (auto& in : el.instances())
            if (in.refElement() == id && in.name().rfind(old + " <", 0) == 0 && !in.name().empty() && in.name().back() == '>')
                in.name() = n + in.name().substr(old.size());
    return H(s_).commit(std::move(nd), "undo.renameElement", subject(id));
}

Status Elements::deleteElement(const std::string& id) {
    if (auto s = H(s_).checkNoDrag(); !s) return s;
    doc::Document nd = *H(s_).document();
    const int i = nd.elementIndex(id);
    if (i < 0) return notFound(id);
    if (nd.elements().size() == 1) return Error("API_LAST_ELEMENT").with("id", id);
    if (auto c = H(s_).editContext().sketch) return Error("API_SKETCH_OPEN").with("id", *c);
    const bool wasActive = nd.active().id() == id;
    if (nd.elements()[static_cast<size_t>(i)].isAssembly()) {
        api::OwnedScope scope;
        scope.assembly = id;
        scope.all = true;
        const std::string self = H(s_).selfPath();
        scope.owned = [id, self](const doc::Feature& f) { return regen::ownedByAssembly(f, id, true, self, self); };
        api::syncOwnedCuts(nd, scope);
    }
    for (auto& g : nd.elements()) {
        if (!g.isAssembly() || !g.generated() || !g.generated()->is_object() || g.generated()->value("source", "") != id) continue;
        (*g.generated())["detached"] = true;
        for (auto& p : nd.elements())
            if (p.generatedBy() && p.generatedBy()->value("assembly", "") == g.id()) p.generatedBy().reset();
    }
    nd.elements().erase(nd.elements().begin() + i);
    if (wasActive) nd.activeElement() = nd.elements()[static_cast<size_t>(std::min<int>(i, int(nd.elements().size()) - 1))].id();
    return H(s_).commit(std::move(nd), "undo.deleteElement", subject(id));
}

Status Elements::moveElement(const std::string& id, int index) {
    if (auto s = H(s_).checkNoDrag(); !s) return s;
    doc::Document nd = *H(s_).document();
    const int i = nd.elementIndex(id);
    if (i < 0) return notFound(id);
    if (index < 0 || index >= static_cast<int>(nd.elements().size()))
        return badArg("index").with("actual", double(index));
    const auto block = [&](const std::string& g) {
        int a = -1, b = -1;
        for (int k = 0; k < static_cast<int>(nd.elements().size()); ++k)
            if (nd.elements()[static_cast<size_t>(k)].group() == g) {
                if (a < 0) a = k;
                b = k;
            }
        return std::make_pair(a, b);
    };
    const std::string& own = nd.elements()[static_cast<size_t>(i)].group();
    if (!own.empty()) {
        const auto [a, b] = block(own);
        index = std::clamp(index, a, b);
    } else if (const std::string& other = nd.elements()[static_cast<size_t>(index)].group(); !other.empty()) {
        const auto [a, b] = block(other);
        index = index < i ? a : b;
    }
    doc::Element e = nd.elements()[static_cast<size_t>(i)];
    nd.elements().erase(nd.elements().begin() + i);
    nd.elements().insert(nd.elements().begin() + index, std::move(e));
    return H(s_).commit(std::move(nd), "undo.moveElement", subject(id));
}

namespace {
int topNodeIndex(const doc::Document& d, const std::string& node) {
    for (int k = 0; k < static_cast<int>(d.elements().size()); ++k) {
        const auto& e = d.elements()[static_cast<size_t>(k)];
        if ((e.id() == node && e.group().empty()) || e.group() == node) return k;
    }
    return -1;
}
}

Result<std::string> Elements::createElementGroup(const std::vector<std::string>& elementIds, const std::string& name) {
    if (auto s = H(s_).checkNoDrag(); !s) return s.error();
    if (elementIds.empty()) return badArg("elementIds");
    doc::Document nd = *H(s_).document();
    std::set<std::string> ids;
    int first = static_cast<int>(nd.elements().size());
    for (const auto& id : elementIds) {
        const int i = nd.elementIndex(id);
        if (i < 0) return notFound(id);
        ids.insert(id);
        first = std::min(first, i);
    }
    std::string n = trim(name);
    if (n.empty()) {
        std::set<std::string> taken;
        for (const auto& g : nd.elementGroups()) taken.insert(g.name);
        n = doc::firstFreeName(doc::nameBase("elementGroup"), taken);
    }
    const std::string gid = doc::allocate(nd, doc::IdKind::ElementGroup);
    nd.elementGroups().push_back({gid, n});
    std::vector<doc::Element> members, rest;
    int at = 0;
    for (int k = 0; k < static_cast<int>(nd.elements().size()); ++k) {
        auto& e = nd.elements()[static_cast<size_t>(k)];
        if (ids.count(e.id())) {
            e.group() = gid;
            members.push_back(std::move(e));
        } else {
            if (k < first) ++at;
            rest.push_back(std::move(e));
        }
    }
    rest.insert(rest.begin() + at, std::make_move_iterator(members.begin()), std::make_move_iterator(members.end()));
    nd.elements() = std::move(rest);
    if (auto s = H(s_).commit(std::move(nd), "undo.createElementGroup"); !s) return s.error();
    return gid;
}

Status Elements::renameElementGroup(const std::string& id, const std::string& name) {
    if (auto s = H(s_).checkNoDrag(); !s) return s;
    doc::Document nd = *H(s_).document();
    auto g = std::find_if(nd.elementGroups().begin(), nd.elementGroups().end(), [&](const auto& x) { return x.id == id; });
    if (g == nd.elementGroups().end()) return notFound(id);
    const auto checked = checkedObjectName(name);
    if (!checked) return checked.error();
    const std::string& n = *checked;
    g->name = n;
    return H(s_).commit(std::move(nd), "undo.renameElementGroup");
}

Status Elements::dissolveElementGroup(const std::string& id) {
    if (auto s = H(s_).checkNoDrag(); !s) return s;
    doc::Document nd = *H(s_).document();
    if (!nd.elementGroup(id)) return notFound(id);
    for (auto& e : nd.elements())
        if (e.group() == id) e.group().clear();
    std::erase_if(nd.elementGroups(), [&](const auto& g) { return g.id == id; });
    return H(s_).commit(std::move(nd), "undo.dissolveElementGroup");
}

Status Elements::placeElement(const std::string& id, const std::string& group, const std::string& before) {
    if (auto s = H(s_).checkNoDrag(); !s) return s;
    doc::Document nd = *H(s_).document();
    const int i = nd.elementIndex(id);
    if (i < 0) return notFound(id);
    if (!group.empty() && !nd.elementGroup(group)) return notFound(group);
    if (before == id) return badArg("before");
    doc::Element e = std::move(nd.elements()[static_cast<size_t>(i)]);
    nd.elements().erase(nd.elements().begin() + i);
    e.group() = group;
    int index = static_cast<int>(nd.elements().size());
    if (!before.empty()) {
        index = group.empty() ? topNodeIndex(nd, before) : nd.elementIndex(before);
        if (index < 0 || (!group.empty() && nd.elements()[static_cast<size_t>(index)].group() != group))
            return badArg("before");
    } else if (!group.empty()) {
        index = i;
        for (int k = 0; k < static_cast<int>(nd.elements().size()); ++k)
            if (nd.elements()[static_cast<size_t>(k)].group() == group) index = k + 1;
    }
    nd.elements().insert(nd.elements().begin() + index, std::move(e));
    return H(s_).commit(std::move(nd), "undo.moveElement", subject(id));
}

Status Elements::moveElementGroup(const std::string& id, const std::string& before) {
    if (auto s = H(s_).checkNoDrag(); !s) return s;
    doc::Document nd = *H(s_).document();
    if (!nd.elementGroup(id)) return notFound(id);
    if (before == id) return badArg("before");
    std::vector<doc::Element> members, rest;
    for (auto& e : nd.elements()) (e.group() == id ? members : rest).push_back(std::move(e));
    nd.elements() = std::move(rest);
    int index = static_cast<int>(nd.elements().size());
    if (!before.empty()) {
        index = topNodeIndex(nd, before);
        if (index < 0) return badArg("before");
    }
    nd.elements().insert(nd.elements().begin() + index, std::make_move_iterator(members.begin()), std::make_move_iterator(members.end()));
    return H(s_).commit(std::move(nd), "undo.moveElementGroup");
}

Status Elements::setActiveElement(const std::string& id) {
    if (auto s = H(s_).checkNoDrag(); !s) return s;
    const auto d = H(s_).document();
    if (d->elementIndex(id) < 0) return notFound(id);
    if (auto c = H(s_).editContext().sketch) return Error("API_SKETCH_OPEN").with("id", *c);
    if (d->active().id() == id) return okStatus();
    H(s_).navigate(id);
    return okStatus();
}

Status Elements::setElementProperties(const std::string& id, const Json& props) {
    if (auto s = H(s_).checkNoDrag(); !s) return s;
    doc::Document nd = *H(s_).document();
    const int i = nd.elementIndex(id);
    if (i < 0) return notFound(id);
    if (!props.is_object()) return badArg("props");
    doc::Element& el = nd.elements()[size_t(i)];
    for (auto it = props.begin(); it != props.end(); ++it) {
        const std::string k = it.key();
        const Json& v = it.value();
        if (k == "designation") {
            if (v.is_null()) el.designation().reset();
            else if (!v.is_string()) return badArg("designation");
            else {
                const std::string t = trim(v.get<std::string>());
                if (t.empty()) el.designation().reset();
                else el.designation() = t;
            }
        } else if (k == "material") {
            if (v.is_null()) {
                el.material().reset();
                continue;
            }
            if (!v.is_object()) return badArg("material");
            for (auto f = v.begin(); f != v.end(); ++f)
                if (f.key() != "id" && f.key() != "name" && f.key() != "density" && f.key() != "youngModulus" && f.key() != "poisson" &&
                    f.key() != "yieldStrength" && f.key() != "tensileStrength" && f.key() != "shearModulus" && f.key() != "color" && f.key() != "hatch" &&
                    f.key() != "appearance" && f.key() != "shrinkage")
                    return badArg("material." + f.key());
            auto num = [&](const char* f) { return v.contains(f) && v[f].is_number(); };
            if (!v.contains("name") || !v["name"].is_string() || v["name"].get<std::string>().empty()) return badArg("material.name");
            if (!num("density") || v["density"].get<double>() <= 0) return badArg("material.density");
            if (!num("youngModulus") || v["youngModulus"].get<double>() <= 0) return badArg("material.youngModulus");
            if (!num("poisson") || v["poisson"].get<double>() < 0 || v["poisson"].get<double>() >= 0.5) return badArg("material.poisson");
            if (!num("tensileStrength") || v["tensileStrength"].get<double>() <= 0) return badArg("material.tensileStrength");
            if (v.contains("shearModulus") && (!num("shearModulus") || v["shearModulus"].get<double>() <= 0)) return badArg("material.shearModulus");
            if (!v.contains("yieldStrength") || !(v["yieldStrength"].is_null() || (v["yieldStrength"].is_number() && v["yieldStrength"].get<double>() > 0)))
                return badArg("material.yieldStrength");
            if (!v.contains("color") || !isColor(v["color"])) return badArg("material.color");
            if (v.contains("shrinkage")) {
                const Json& sh = v["shrinkage"];
                if (!sh.is_object() || !sh.contains("min") || !sh["min"].is_number() || !sh.contains("max") || !sh["max"].is_number() ||
                    sh["min"].get<double>() < 0 || sh["max"].get<double>() < sh["min"].get<double>() ||
                    !sh.contains("source") || !sh["source"].is_string() || sh["source"].get<std::string>().empty())
                    return badArg("material.shrinkage");
                for (auto k = sh.begin(); k != sh.end(); ++k)
                    if (k.key() != "min" && k.key() != "max" && k.key() != "source") return badArg("material.shrinkage." + k.key());
            }
            if (v.contains("hatch")) {
                static const std::set<std::string> kinds = {"metal", "nonmetal", "wood", "stone", "glass", "liquid", "ceramic", "concrete", "ground", "mesh", "backfill"};
                if (!v["hatch"].is_string() || !kinds.count(v["hatch"].get<std::string>())) return badArg("material.hatch");
            }
            Json mv = v;
            if (v.contains("appearance")) {
                const Json& a = v["appearance"];
                if (a.is_string()) {
                    const appearance::LibraryEntry* le = appearance::libraryEntry(a.get<std::string>());
                    if (!le) return badArg("material.appearance");
                    mv["appearance"] = appearance::toJson(appearance::fromLibrary(*le, partBox(H(s_), el.id())));
                } else if (!appearance::fromJson(a)) {
                    return badArg("material.appearance");
                }
            }
            el.material() = doc::canonicalMaterial(mv);
        } else if (k == "color") {
            if (v.is_null()) el.color().reset();
            else if (!isColor(v)) return badArg("color");
            else el.color() = v.get<std::string>();
        } else if (k == "transparent") {
            if (!v.is_boolean()) return badArg("transparent");
            el.transparent() = v.get<bool>();
        } else if (k == "changes") {
            if (!el.isDrawing() && !el.isSpecification()) return badArg("changes");
            std::vector<doc::DocumentChange> cs;
            if (!v.is_null()) {
                if (!v.is_array()) return badArg("changes");
                for (size_t ci = 0; ci < v.size(); ++ci) {
                    const Json& c = v[ci];
                    const std::string at = "changes." + std::to_string(ci);
                    if (!c.is_object()) return badArg(at);
                    static const std::set<std::string> fields = {"number", "sheet", "document", "date", "zone", "changed",
                                                                 "replaced", "added", "cancelled", "total", "incoming",
                                                                 "description", "approver"};
                    for (auto f = c.begin(); f != c.end(); ++f)
                        if (!fields.count(f.key()) || !f.value().is_string()) return badArg(at + "." + f.key());
                    doc::DocumentChange dc;
                    dc.number = trim(c.value("number", std::string()));
                    if (dc.number.empty()) return badArg(at + ".number");
                    dc.sheet = trim(c.value("sheet", std::string()));
                    dc.document = trim(c.value("document", std::string()));
                    dc.date = trim(c.value("date", std::string()));
                    dc.zone = trim(c.value("zone", std::string()));
                    dc.changed = trim(c.value("changed", std::string()));
                    dc.replaced = trim(c.value("replaced", std::string()));
                    dc.added = trim(c.value("added", std::string()));
                    dc.cancelled = trim(c.value("cancelled", std::string()));
                    dc.total = trim(c.value("total", std::string()));
                    dc.incoming = trim(c.value("incoming", std::string()));
                    dc.description = trim(c.value("description", std::string()));
                    dc.approver = trim(c.value("approver", std::string()));
                    cs.push_back(std::move(dc));
                }
            }
            el.changes() = std::move(cs);
        } else if (k == "noSection") {
            if (el.kind() != "part" && !el.isBody()) return badArg("noSection");
            if (!v.is_null() && !v.is_boolean()) return badArg("noSection");
            el.noSection() = v.is_boolean() && v.get<bool>();
        } else if (k == "restRoughness") {
            if (el.kind() != "part" && !el.isBody()) return badArg("restRoughness");
            if (v.is_null()) {
                el.restRoughness().reset();
                continue;
            }
            if (!v.is_object()) return badArg("restRoughness");
            for (auto f = v.begin(); f != v.end(); ++f)
                if (f.key() != "sign" && f.key() != "parameter" && f.key() != "value" && f.key() != "basis" && f.key() != "method" && f.key() != "lay")
                    return badArg("restRoughness." + f.key());
            const auto oneOf = [](const Json& x, std::initializer_list<const char*> vals) {
                return x.is_string() && std::any_of(vals.begin(), vals.end(), [&](const char* c) { return x.get<std::string>() == c; });
            };
            if (!v.contains("sign") || !oneOf(v["sign"], {"any", "removal", "noRemoval"})) return badArg("restRoughness.sign");
            if (v.contains("parameter") && !oneOf(v["parameter"], {"Ra", "Rz", "Rmax"})) return badArg("restRoughness.parameter");
            if (v.contains("value") && (!v["value"].is_number() || !(v["value"].get<double>() > 0))) return badArg("restRoughness.value");
            if (v.contains("parameter") != v.contains("value")) return badArg(v.contains("parameter") ? "restRoughness.value" : "restRoughness.parameter");
            if (v.contains("basis") && (!v.contains("parameter") || !v["basis"].is_number() || !(v["basis"].get<double>() > 0)))
                return badArg("restRoughness.basis");
            if (v.contains("method") && (!v["method"].is_string() || v["method"].get<std::string>().empty())) return badArg("restRoughness.method");
            if (v.contains("lay") &&
                !oneOf(v["lay"], {"parallel", "perpendicular", "crossed", "multi", "circular", "radial", "particulate"}))
                return badArg("restRoughness.lay");
            el.restRoughness() = doc::canonicalRestRoughness(v);
        } else if (k == "generalTolerances") {
            if (el.kind() != "part" && !el.isBody()) return badArg("generalTolerances");
            if (v.is_null()) {
                el.generalTolerances().reset();
                continue;
            }
            if (const std::string bad = doc::generalTolerancesViolation(v); !bad.empty())
                return badArg(bad == "generalTolerances" ? bad : "generalTolerances." + bad);
            el.generalTolerances() = doc::canonicalGeneralTolerances(v);
        } else if (k == "sheetStock") {
            if (el.kind() != "part") return badArg("sheetStock");
            if (v.is_null()) {
                el.sheetStock().reset();
                continue;
            }
            if (!v.is_object()) return badArg("sheetStock");
            const Json* product = v.contains("product") && v["product"].is_string() ? regen::sheetStockProduct(v["product"].get<std::string>()) : nullptr;
            if (!product) return badArg("sheetStock.product");
            for (auto f = v.begin(); f != v.end(); ++f) {
                if (f.key() == "product") continue;
                if (f.key() != "accuracy" && f.key() != "flatness") return badArg("sheetStock." + f.key());
                const Json& allowed = (*product)[f.key()];
                if (!f.value().is_string() || std::find(allowed.begin(), allowed.end(), f.value()) == allowed.end())
                    return badArg("sheetStock." + f.key());
            }
            el.sheetStock() = v;
        } else {
            return badArg(k);
        }
    }
    return H(s_).commit(std::move(nd), "undo.elementProperties", subject(id));
}

Status Elements::setFaceColor(const std::string& face, const std::optional<std::string>& color) {
    if (auto s = H(s_).checkNoDrag(); !s) return s;
    if (auto s = requirePartOrBody(*H(s_).document()); !s) return s;
    auto pn = naming::parse(face);
    if (!pn || pn->kind != naming::EntityKind::Face) return badArg("face");
    if (color && !isColor(*color)) return badArg("color");
    doc::Document nd = *H(s_).document();
    auto& fc = nd.active().faceColors();
    std::erase_if(fc, [&](const auto& p) { return p.first == face; });
    if (color) fc.push_back({face, *color});
    std::sort(fc.begin(), fc.end());
    return H(s_).commit(std::move(nd), "undo.faceColor");
}

Result<std::vector<FaceColor>> Elements::faceColors(const StateRef& ref) const {
    auto st = H(s_).state(ref);
    if (!st) return st.error();
    std::vector<FaceColor> out;
    const auto d = H(s_).document();
    for (const auto& [face, color] : d->active().faceColors()) {
        const auto rr = naming::resolve(face, naming::EntityKind::Face, (*st)->names);
        if (naming::refFate(rr, true) != naming::RefFate::Resolved) continue;
        for (const auto& e : rr.entities) {
            const auto& fe = (*st)->names.faces.at(e.index);
            out.push_back({(*st)->bodies.at(fe.body).id, fe.full, color});
        }
    }
    return out;
}

}
