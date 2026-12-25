// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_freeform/forms.h"

#include "api/theme_host.h"
#include "api_freeform/record_edit.h"
#include "base_geom/math.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "freeform/freeform.h"
#include "regen/freeform_form.h"
#include "regen/part_model.h"

#include <algorithm>
#include <memory>
#include <set>

namespace construe::api_freeform {

using api::PartResultPtr;
using api::ThemeHost;

namespace {

using Pairs = std::vector<std::map<std::string, std::string, freeform::IdLess>>;

Point3 toPoint(const std::array<double, 3>& a) { return Point3(a[0], a[1], a[2]); }
std::array<double, 3> toArray(const Vec3& p) { return {p.x(), p.y(), p.z()}; }

std::map<std::string, Point3, freeform::IdLess> toMoves(const NodeMoves& moves) {
    std::map<std::string, Point3, freeform::IdLess> out;
    for (const auto& [n, p] : moves) out[n] = toPoint(p);
    return out;
}

Pairs pairsOf(const std::vector<freeform::Mirror>& mirrors) {
    Pairs out;
    for (const auto& m : mirrors) out.push_back(m.pairs);
    return out;
}

bool cageEdge(const freeform::Cage& cage, const std::string& a, const std::string& b) {
    for (const auto& [id, cell] : cage.cells)
        for (int s = 0; s < 6; ++s) {
            const auto& q = freeform::sideCorners(s);
            for (int k = 0; k < 4; ++k) {
                const std::string& x = cell[size_t(q[size_t(k)])];
                const std::string& y = cell[size_t(q[size_t((k + 1) % 4)])];
                if ((x == a && y == b) || (x == b && y == a)) return true;
            }
        }
    return false;
}

}

struct FreeformTarget {
    std::shared_ptr<const doc::Document> doc;
    const doc::Feature* f = nullptr;
    int index = -1;
    Json def;
    regen::FreeformRecord rec;
};

namespace {

Result<FreeformTarget> findForm(std::shared_ptr<const doc::Document> dp, const std::string& id) {
    const doc::Document& d = *dp;
    const int idx = d.active().indexOf(id);
    if (idx < 0) return notFound(id);
    const doc::Feature& f = *d.active().features()[size_t(idx)];
    if (f.type() != doc::FeatureType::Freeform || !f.pattern()) return notFound(id);
    FreeformTarget t;
    t.doc = dp;
    t.f = &f;
    t.index = idx;
    t.def = f.pattern()->def();
    t.rec = regen::readFreeform(t.def);
    return t;
}

regen::StatePtr stateBefore(const PartResultPtr& pr, const doc::Element& el, int idx) {
    static const regen::StatePtr empty = std::make_shared<const regen::PartState>();
    if (pr)
        for (int i = std::min(idx, int(el.features().size())) - 1; i >= 0; --i)
            if (auto a = pr->after.find(el.features()[size_t(i)]->id()); a != pr->after.end() && a->second) return a->second;
    return pr && pr->initial ? pr->initial : empty;
}

}

namespace {

Result<std::vector<freeform::Mirror>> mirrorsBefore(const ThemeHost& h, const FreeformTarget& t) {
    if (t.rec.planes.empty()) return std::vector<freeform::Mirror>{};
    const regen::StatePtr in = stateBefore(h.result(), t.doc->active(), t.index);
    if (!in) return unavailable("state before the form");
    return regen::freeformMirrors(h.kernel(), *in, t.rec);
}

Status writeForm(ThemeHost& h, const FreeformTarget& t, const Json& def, const std::string& label) {
    auto fj = featureRecord(def, t.f->id(), t.f->name(), t.f->suppressed());
    if (!fj) return fj.error();
    auto nd = applyFeatureRecord(*t.doc, t.f->id(), *fj, t.index, true);
    if (!nd) return nd.error();
    const doc::Element& el = nd->active();
    if (const auto nf = el.find(t.f->id()))
        for (const auto& dep : doc::featureDependencies(*nf))
            if (const int i = el.indexOf(dep); i >= t.index)
                return Error("API_ORDER_VIOLATION").with("id", t.f->id()).with("ids", std::vector<std::string>{dep});
    api::CommitOptions o;
    o.subject = t.f->id();
    return h.commit(std::move(*nd), label, o);
}

Status requireFeatureHost(const doc::Document& d) {
    const doc::Element& a = d.active();
    if (a.isBody() || a.isDrawing() || a.isSpecification()) return Error("API_NOT_PART").with("id", a.id());
    return okStatus();
}

Json withType(Json def) {
    def["type"] = "freeform";
    return def;
}

}

Result<std::string> Forms::addFreeform(const Json& def) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    const std::shared_ptr<const doc::Document> cur = h.document();
    if (auto s = requireFeatureHost(*cur); !s) return s.error();
    if (!def.is_object() || !def.contains("plane")) return badArg("plane");
    auto num = [&](const char* k) { return def.contains(k) && def[k].is_number() ? def[k].get<double>() : 0.0; };
    const double a = num("a"), b = num("b"), c = num("c");
    const int nx = int(num("nx")), ny = int(num("ny")), nz = int(num("nz"));
    for (const auto& [k, v] : std::vector<std::pair<const char*, double>>{{"a", a}, {"b", b}, {"c", c}})
        if (!(v > 0)) return badArg(k);
    for (const auto& [k, v] : std::vector<std::pair<const char*, int>>{{"nx", nx}, {"ny", ny}, {"nz", nz}})
        if (v < 1 || v > freeform::FREEFORM_MAX_DIVISIONS) return badArg(k);
    const std::string operation = def.value("operation", std::string("new"));
    if (operation != "new" && operation != "add" && operation != "cut" && operation != "intersect") return badArg("operation");
    const doc::Element& el = cur->active();
    const int pos = insertionIndex(el);
    const regen::StatePtr in = stateBefore(h.result(), el, pos);
    if (!in) return unavailable("state at the insertion point");
    auto plane = regen::freeformPlane(h.kernel(), *in, def["plane"]);
    if (!plane) return plane.error();
    const Vec3 x = plane->x.normalized(), y = plane->normal.cross(x).normalized();
    const Point3 o = plane->origin + x * x.dot(Point3::Zero() - plane->origin) + y * y.dot(Point3::Zero() - plane->origin);
    auto box = freeform::boxCage(o - x * (a / 2) - y * (b / 2), x, y, a, b, c, nx, ny, nz);
    if (!box) return box.error();
    freeform::Cage cage = *box;
    std::vector<freeform::Mirror> mirrors;
    Json symmetry = Json::array();
    if (def.contains("symmetry") && def["symmetry"].is_array())
        for (const auto& ref : def["symmetry"]) {
            auto p = regen::freeformPlane(h.kernel(), *in, ref);
            if (!p) return p.error();
            auto r = freeform::enableSymmetry(cage, mirrors, p->origin, p->normal);
            if (!r) return r.error();
            cage = r->first;
            mirrors.push_back(r->second);
            symmetry.push_back({{"plane", ref}});
        }
    Json d = {{"type", "freeform"}, {"tolerance", "0.01 mm"}, {"algo", 1}, {"operation", operation}};
    if (!symmetry.empty()) d["symmetry"] = symmetry;
    regen::writeFreeform(d, cage, pairsOf(mirrors), {}, 1);
    d["next"] = int(cage.nodes.size() + cage.cells.size()) + 1;
    doc::Document nd = *cur;
    const std::string id = doc::allocate(nd, doc::IdKind::Feature);
    const std::string name = def.contains("name") && def["name"].is_string() && !def["name"].get<std::string>().empty()
                                 ? def["name"].get<std::string>()
                                 : doc::defaultFeatureName(nd.active(), doc::FeatureType::Freeform);
    auto fj = featureRecord(d, id, name, false);
    if (!fj) return fj.error();
    auto next = applyFeatureRecord(nd, id, *fj, pos, false);
    if (!next) return next.error();
    nd = std::move(*next);
    if (nd.active().rollback().kind != doc::Rollback::Kind::End) nd.active().rollback() = {doc::Rollback::Kind::After, id};
    api::CommitOptions options;
    options.subject = id;
    if (auto s = h.commit(std::move(nd), "undo.addFreeform", options); !s) return s.error();
    return id;
}

Status Forms::freeformMoveNodes(const std::string& id, const NodeMoves& moves) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    auto t = findForm(h.document(), id);
    if (!t) return t.error();
    for (const auto& [n, p] : moves)
        if (!t->rec.cage.nodes.count(n)) return notFound(n);
    auto mirrors = mirrorsBefore(h, *t);
    if (!mirrors) return mirrors.error();
    auto cage = freeform::moveNodes(t->rec.cage, *mirrors, toMoves(moves));
    if (!cage) return cage.error();
    Json def = withType(t->def);
    regen::writeFreeform(def, *cage, pairsOf(*mirrors), t->rec.faceNames, t->rec.next);
    return writeForm(h, *t, def, "undo.freeformMoveNodes");
}

Result<std::string> Forms::freeformAddCell(const std::string& id, const std::string& side, double depth) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    auto t = findForm(h.document(), id);
    if (!t) return t.error();
    auto mirrors = mirrorsBefore(h, *t);
    if (!mirrors) return mirrors.error();
    auto r = freeform::addCell(t->rec.cage, *mirrors, t->rec.faceNames, side, depth, t->rec.next);
    if (!r) return r.error();
    Json def = withType(t->def);
    regen::writeFreeform(def, r->cage, pairsOf(r->mirrors), r->faceNames, r->next);
    if (auto s = writeForm(h, *t, def, "undo.freeformAddCell"); !s) return s.error();
    return r->newCells.empty() ? std::string() : r->newCells.front();
}

Status Forms::freeformRemoveCell(const std::string& id, const std::string& cell) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    auto t = findForm(h.document(), id);
    if (!t) return t.error();
    if (!t->rec.cage.cells.count(cell)) return notFound(cell);
    auto mirrors = mirrorsBefore(h, *t);
    if (!mirrors) return mirrors.error();
    auto r = freeform::removeCell(t->rec.cage, *mirrors, t->rec.faceNames, cell);
    if (!r) return r.error();
    Json def = withType(t->def);
    std::set<std::string> gone(r->removedNodes.begin(), r->removedNodes.end());
    if (def.contains("bindings")) {
        Json kept = Json::array();
        for (const auto& b : def["bindings"]) {
            bool uses = false;
            for (const auto& n : b.value("nodes", Json::array())) uses = uses || gone.count(n.get<std::string>());
            const std::string sideKey = b.value("side", std::string());
            if (!sideKey.empty() && !r->cage.cells.count(sideKey.substr(0, sideKey.find('/')))) uses = true;
            if (!uses) kept.push_back(b);
        }
        if (kept.empty()) def.erase("bindings");
        else def["bindings"] = kept;
    }
    regen::writeFreeform(def, r->cage, pairsOf(r->mirrors), r->faceNames, t->rec.next);
    return writeForm(h, *t, def, "undo.freeformRemoveCell");
}

Status Forms::freeformSetCrease(const std::string& id, const std::vector<std::string>& nodes, bool sharp) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    auto t = findForm(h.document(), id);
    if (!t) return t.error();
    if (nodes.size() != 2) return badArg("nodes");
    for (const auto& n : nodes)
        if (!t->rec.cage.nodes.count(n)) return notFound(n);
    if (!cageEdge(t->rec.cage, nodes[0], nodes[1])) return notFound(nodes[0] + "-" + nodes[1]);
    freeform::Cage cage = t->rec.cage;
    auto mirrors = mirrorsBefore(h, *t);
    if (!mirrors) return mirrors.error();
    std::set<freeform::Edge> edges{freeform::edgeOf(nodes[0], nodes[1])};
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& m : *mirrors)
            for (const auto& e : std::set<freeform::Edge>(edges)) {
                auto img = [&](const std::string& n) { return m.pairs.count(n) ? m.pairs.at(n) : n; };
                grew = edges.insert(freeform::edgeOf(img(e.first), img(e.second))).second || grew;
            }
    }
    for (const auto& e : edges) {
        if (sharp) cage.creases.insert(e);
        else cage.creases.erase(e);
    }
    Json def = withType(t->def);
    regen::writeFreeform(def, cage, t->rec.pairs, t->rec.faceNames, t->rec.next);
    return writeForm(h, *t, def, "undo.freeformSetCrease");
}

Status Forms::freeformEnableSymmetry(const std::string& id, const Json& plane) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    auto t = findForm(h.document(), id);
    if (!t) return t.error();
    auto mirrors = mirrorsBefore(h, *t);
    if (!mirrors) return mirrors.error();
    const regen::StatePtr in = stateBefore(h.result(), t->doc->active(), t->index);
    if (!in) return unavailable("state before the form");
    auto p = regen::freeformPlane(h.kernel(), *in, plane);
    if (!p) return p.error();
    auto r = freeform::enableSymmetry(t->rec.cage, *mirrors, p->origin, p->normal);
    if (!r) return r.error();
    Json def = withType(t->def);
    if (!def.contains("symmetry")) def["symmetry"] = Json::array();
    def["symmetry"].push_back({{"plane", plane}});
    Pairs pairs = pairsOf(*mirrors);
    pairs.push_back(r->second.pairs);
    regen::writeFreeform(def, r->first, pairs, t->rec.faceNames, t->rec.next);
    return writeForm(h, *t, def, "undo.freeformEnableSymmetry");
}

Status Forms::freeformDisableSymmetry(const std::string& id, int index) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    auto t = findForm(h.document(), id);
    if (!t) return t.error();
    if (index < 0 || size_t(index) >= t->rec.planes.size()) return badArg("index");
    Json def = withType(t->def);
    def["symmetry"].erase(size_t(index));
    if (def["symmetry"].empty()) def.erase("symmetry");
    return writeForm(h, *t, def, "undo.freeformDisableSymmetry");
}

Result<std::string> Forms::freeformAddBinding(const std::string& id, const Json& binding) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    auto t = findForm(h.document(), id);
    if (!t) return t.error();
    if (!binding.is_object() || !binding.contains("target") || !binding["target"].is_object()) return badArg("target");
    Json b = binding;
    const std::string bid = "b" + std::to_string(t->rec.next);
    b["id"] = bid;
    if (!b.contains("name") || !b["name"].is_string() || b["name"].get<std::string>().empty()) {
        std::set<std::string> used;
        for (const auto& x : t->rec.bindings) used.insert(x.value("name", std::string()));
        int n = 1;
        while (used.count(doc::nameBase("freeform.binding") + std::to_string(n))) ++n;
        b["name"] = doc::nameBase("freeform.binding") + std::to_string(n);
    }
    freeform::Binding fb = regen::bindingOf(b);
    for (const auto& n : fb.nodes)
        if (!t->rec.cage.nodes.count(n)) return Error("FREEFORM_BAD_BINDING").with("binding", fb.name).with("kind", std::string("node"));
    if (auto s = freeform::checkBinding(t->rec.cage, fb); !s) return s.error();
    Json def = withType(t->def);
    if (!def.contains("bindings")) def["bindings"] = Json::array();
    def["bindings"].push_back(b);
    def["next"] = t->rec.next + 1;
    if (auto s = writeForm(h, *t, def, "undo.freeformAddBinding"); !s) return s.error();
    return bid;
}

Status Forms::freeformRemoveBinding(const std::string& id, const std::string& bindingId) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    auto t = findForm(h.document(), id);
    if (!t) return t.error();
    Json def = withType(t->def);
    if (!def.contains("bindings")) return notFound(bindingId);
    auto& arr = def["bindings"];
    const auto it = std::find_if(arr.begin(), arr.end(), [&](const Json& b) { return b.value("id", std::string()) == bindingId; });
    if (it == arr.end()) return notFound(bindingId);
    arr.erase(it);
    if (arr.empty()) def.erase("bindings");
    return writeForm(h, *t, def, "undo.freeformRemoveBinding");
}

Status Forms::reassignSupport(const std::string& id, const std::string& bindingId, const Json& target) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    auto t = findForm(h.document(), id);
    if (!t) return t.error();
    if (!target.is_object() || target.empty()) return badArg("target");
    Json def = withType(t->def);
    if (!def.contains("bindings")) return notFound(bindingId);
    for (auto& b : def["bindings"])
        if (b.value("id", std::string()) == bindingId) {
            b["target"] = target;
            return writeForm(h, *t, def, "undo.reassignSupport");
        }
    return notFound(bindingId);
}

namespace {

Result<std::pair<FreeformTarget, regen::FreeformEntry>> solvedForm(const ThemeHost& h, const std::string& id) {
    auto t = findForm(h.document(), id);
    if (!t) return t.error();
    const PartResultPtr pr = h.result();
    if (!pr) return unavailable("no result");
    const auto a = pr->after.find(id);
    if (a == pr->after.end() || !a->second) return unavailable("form not evaluated");
    const auto e = a->second->freeforms.find(id);
    if (e == a->second->freeforms.end()) return unavailable("form not evaluated");
    return std::make_pair(*t, e->second);
}

freeform::Cage solvedCage(const FreeformTarget& t, const regen::FreeformEntry& e) {
    freeform::Cage cage = t.rec.cage;
    for (const auto& [n, p] : e.nodes)
        if (cage.nodes.count(n)) cage.nodes[n] = p;
    return cage;
}

std::set<freeform::Edge> sharpOf(const regen::FreeformEntry& e) {
    std::set<freeform::Edge> out;
    for (const auto& [a, b] : e.sharp) out.insert(freeform::edgeOf(a, b));
    return out;
}

}

Result<FreeformInfo> Forms::freeformState(const std::string& id) const {
    const ThemeHost h(*s_);
    auto f = solvedForm(h, id);
    if (!f) return f.error();
    const auto& [t, e] = *f;
    FreeformInfo out;
    for (const auto& [n, p] : e.nodes) out.nodes[n] = toArray(p);
    for (const auto& [c, nodes] : t.rec.cage.cells) out.cells[c] = std::vector<std::string>(nodes.begin(), nodes.end());
    for (const auto& [k, q] : e.sides) {
        const auto nm = e.faceNames.find(k);
        out.sides.push_back({k, std::vector<std::string>(q.begin(), q.end()), nm != e.faceNames.end() ? nm->second : k});
    }
    out.sharp = e.sharp;
    out.mirrored = e.mirrored;
    out.bindings = e.bindings;
    out.seams = e.seams;
    out.level = e.level;
    return out;
}

Result<FreeformMesh> Forms::freeformPreview(const std::string& id, const NodeMoves& moves) const {
    const ThemeHost h(*s_);
    auto f = solvedForm(h, id);
    if (!f) return f.error();
    const auto& [t, e] = *f;
    for (const auto& [n, p] : moves)
        if (!t.rec.cage.nodes.count(n)) return notFound(n);
    auto mirrors = mirrorsBefore(h, t);
    if (!mirrors) return mirrors.error();
    const freeform::Cage cage = freeform::previewMoves(solvedCage(t, e), *mirrors, toMoves(moves));
    const freeform::PreviewMesh m = freeform::previewMesh(cage, sharpOf(e), freeform::FREEFORM_PREVIEW_LEVEL);
    FreeformMesh out;
    for (const auto& p : m.vertices) out.vertices.push_back(toArray(p));
    for (const auto& n : m.normals) out.normals.push_back(toArray(n));
    out.triangles = m.triangles;
    return out;
}

Result<FreeformPick> Forms::freeformPickSide(const std::string& id, const std::array<double, 3>& point) const {
    const ThemeHost h(*s_);
    auto f = solvedForm(h, id);
    if (!f) return f.error();
    const auto& [t, e] = *f;
    auto conv = freeform::convert(solvedCage(t, e), sharpOf(e), 1.0, std::max(e.level, 2));
    if (!conv) return conv.error();
    const auto p = freeform::pickSide(*conv, toPoint(point));
    if (!p) return unavailable("no side");
    return FreeformPick{p->side, p->u, p->v, p->distance};
}

}
