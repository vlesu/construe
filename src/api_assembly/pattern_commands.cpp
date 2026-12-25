// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/core.h"
#include "api/theme_host.h"
#include "api_assembly/assembly.h"
#include "api/element_record.h"

#include "api/errors.h"
#include "api/rename_refs.h"
#include "base_util/strings.h"
#include "regen/rebuild.h"
#include "regen/part_queries.h"
#include "regen/public_constants.h"
#include "regen/connections.h"
#include "regen/frame_profile.h"
#include "regen/explode_lines.h"
#include "doc/document_io.h"
#include "api/model_lookup.h"
#include "regen/assembly_model.h"

#include <algorithm>
#include <functional>
#include "doc/naming.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace construe::api {

namespace {

Error patternDefError(const std::string& detail) { return invalidDefinition(detail, "/" + detail).with("name", detail); }

void addMirroredElements(doc::Document& nd, const doc::InstancePattern& p, const regen::LinkMap* links, const std::string& selfPath) {
    if (p.mode() != "mirror" || p.def().value("part", std::string()) != "mirrored") return;
    const doc::Element& A = nd.active();
    std::string src = p.source();
    for (int guard = 0; guard < 1000; ++guard) {
        const int pi = A.patternIndex(src);
        if (pi < 0) break;
        src = A.patterns()[size_t(pi)].source();
    }
    std::vector<std::pair<std::string, std::string>> parts;
    std::set<std::string> seen;
    std::function<void(const doc::Document&, const std::string&, const std::string&)> collect = [&](const doc::Document& D, const std::string& file,
                                                                                                     const std::string& id) {
        const int ei = D.elementIndex(id);
        if (ei < 0 || !seen.insert(file + "#" + id).second) return;
        const doc::Element& E = D.elements()[size_t(ei)];
        if (E.kind() == "part" && !E.mirrorOf()) {
            parts.emplace_back(file, id);
            return;
        }
        if (E.isAssembly() && file.empty())
            for (const auto& in : E.instances())
                if (in.refFile().empty()) collect(D, "", in.refElement());
    };
    for (const auto& in : A.instances()) {
        if (in.id() != src) continue;
        if (in.refFile().empty()) collect(nd, "", in.refElement());
        else if (!doc::isLibraryRef(in.refFile()))
            if (const doc::Document* L = linkedDocument(links, regen::linkKey(links, selfPath, in.refFile())))
                if (const int ei = L->elementIndex(in.refElement()); ei >= 0 && L->elements()[size_t(ei)].kind() == "part")
                    collect(*L, in.refFile(), in.refElement());
    }
    for (const auto& [file, id] : parts) {
        const bool has = std::any_of(nd.elements().begin(), nd.elements().end(), [&](const doc::Element& v) {
            return v.mirrorOf() && v.mirrorOf()->value("element", std::string()) == id && v.mirrorOf()->value("file", std::string()) == file;
        });
        if (has) continue;
        const doc::Document* D = file.empty() ? &nd : linkedDocument(links, regen::linkKey(links, selfPath, file));
        const doc::Element& S = D->elements()[size_t(D->elementIndex(id))];
        doc::Element v;
        v.id() = doc::allocate(nd, doc::IdKind::Element);
        v.kind() = "part";
        v.name() = S.name() + " (зеркальная)";
        v.material() = S.material();
        v.sheetStock() = S.sheetStock();
        v.mirrorOf() = Json{{"element", id}};
        if (!file.empty()) (*v.mirrorOf())["file"] = file;
        nd.elements().push_back(std::move(v));
    }
}

}

namespace {
doc::Exploded& appendExplodedView(doc::Document& nd, doc::Element& a, const std::string& name = {}) {
    doc::Exploded x;
    x.id() = "ev" + std::to_string(nd.counters().explodedView++);
    if (name.empty()) {
        for (size_t n = a.explodedViews().size() + 1;; ++n) {
            x.name() = doc::nameBase("explodedView") + std::to_string(n);
            if (std::none_of(a.explodedViews().begin(), a.explodedViews().end(), [&](const doc::Exploded& v) { return v.name() == x.name(); })) break;
        }
    } else {
        x.name() = name;
    }
    a.explodedViews().push_back(std::move(x));
    return a.explodedViews().back();
}
}

doc::Exploded& currentExplodedView(doc::Document& nd) {
    doc::Element& a = nd.active();
    if (doc::Exploded* x = a.explodedView()) return *x;
    return appendExplodedView(nd, a);
}

Status AssemblyApi::setExploded(bool active, bool reset) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    self().syncAssemblyPositions();
    doc::Document nd = self().doc();
    if (active) {
        doc::Exploded& x = currentExplodedView(nd);
        if (reset) x.placements().reset(), x.suppressedMates().clear(), x.knownMates().reset();
        x.active() = true;
    } else {
        for (auto& x : nd.active().explodedViews()) x.active() = false;
    }
    if (nd.active().explodedViews() == self().doc().active().explodedViews()) return okStatus();
    const std::string asmId = nd.active().id();
    return self().commit(std::move(nd), "undo.exploded", {}, asmId);
}

Result<std::string> AssemblyApi::addExplodedView(const std::optional<std::string>& name) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireAssembly(); !s) return s.error();
    std::string n;
    if (name) {
        n = trim(*name);
        if (n.empty()) return badArg("name");
    }
    self().syncAssemblyPositions();
    doc::Document nd = self().doc();
    const std::string id = appendExplodedView(nd, nd.active(), n).id();
    if (auto s = self().commit(std::move(nd), "undo.addExplodedView", {}, id); !s) return s.error();
    return id;
}

Status AssemblyApi::setExplodedView(const std::string& id) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    self().syncAssemblyPositions();
    doc::Document nd = self().doc();
    auto& views = nd.active().explodedViews();
    const int at = nd.active().explodedViewIndex(id);
    if (at < 0) return notFound(id);
    if (views[size_t(at)].active()) return okStatus();
    for (size_t i = 0; i < views.size(); ++i) views[i].active() = int(i) == at;
    return self().commit(std::move(nd), "undo.exploded", {}, id);
}

Status AssemblyApi::renameExplodedView(const std::string& id, const std::string& name) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    doc::Document nd = self().doc();
    const int at = nd.active().explodedViewIndex(id);
    if (at < 0) return notFound(id);
    const std::string n = trim(name);
    if (n.empty()) return badArg("name");
    auto& x = nd.active().explodedViews()[size_t(at)];
    if (x.name() == n) return okStatus();
    x.name() = n;
    return self().commit(std::move(nd), "undo.renameExplodedView", {}, id);
}

Status AssemblyApi::deleteExplodedView(const std::string& id) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    self().syncAssemblyPositions();
    doc::Document nd = self().doc();
    auto& views = nd.active().explodedViews();
    const int at = nd.active().explodedViewIndex(id);
    if (at < 0) return notFound(id);
    const bool wasActive = views[size_t(at)].active();
    views.erase(views.begin() + at);
    if (wasActive && !views.empty()) views.front().active() = true;
    return self().commit(std::move(nd), "undo.deleteExplodedView", {}, id);
}

Status AssemblyApi::setExplodeLines(const std::string& id, bool show) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    doc::Document nd = self().doc();
    const int at = nd.active().explodedViewIndex(id);
    if (at < 0) return notFound(id);
    auto& x = nd.active().explodedViews()[size_t(at)];
    if (x.lines() == show) return okStatus();
    x.lines() = show;
    return self().commit(std::move(nd), "undo.explodeLines", {}, id);
}

Status AssemblyApi::setExplodeLinePoints(const std::string& id, const std::string& instance, const std::vector<std::array<double, 3>>& points) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    doc::Document nd = self().doc();
    const int at = nd.active().explodedViewIndex(id);
    if (at < 0) return notFound(id);
    if (instance.empty()) return badArg("instance");
    for (const auto& p : points)
        if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) return badArg("points");
    auto& lp = nd.active().explodedViews()[size_t(at)].linePoints();
    auto it = std::find_if(lp.begin(), lp.end(), [&](const doc::ExplodeLinePoints& l) { return l.instance == instance; });
    if (points.empty()) {
        if (it == lp.end()) return okStatus();
        lp.erase(it);
    } else if (it != lp.end()) {
        if (it->points == points) return okStatus();
        it->points = points;
    } else {
        lp.push_back({instance, points});
    }
    return self().commit(std::move(nd), "undo.explodeLines", {}, id);
}

std::vector<std::vector<std::array<double, 3>>> AssemblyApi::explodeLines() const {
    std::vector<std::vector<std::array<double, 3>>> out;
    const auto a = self().assembly();
    const doc::Element& el = self().doc().active();
    const doc::Exploded* x = el.isAssembly() ? el.explodedView() : nullptr;
    if (!a || !x) return out;
    for (const auto& l : regen::explodeLines(self().k_, *a, *x)) {
        auto& pts = out.emplace_back();
        for (const auto& p : l.points) pts.push_back({p.x(), p.y(), p.z()});
    }
    return out;
}

Result<doc::Document> AssemblyApi::withInstancePattern(const doc::Document& base, const Json& p) const {
    std::string prefix;
    auto r = applyElementRecord(base, "patterns", p, true, &prefix);
    if (!r) return recordError(r.error(), prefix, RecordErrors::All);
    const doc::Element& ne = r->active();
    const auto& ins = ne.instances();
    const std::string src = p.value("source", std::string());
    const int own = ne.patternIndex(p.value("id", std::string())), srcPattern = ne.patternIndex(src);
    if (std::none_of(ins.begin(), ins.end(), [&](const doc::Instance& in) { return in.id() == src; }) && (srcPattern < 0 || srcPattern >= own))
        return patternDefError("source");
    auto refOk = [&](const std::string& ref) {
        return self().checkMateDefinition(Json{{"type", "coincident"}, {"refs", Json::array({ref, "origin"})}}).ok();
    };
    const std::string mode = p.value("mode", std::string());
    std::vector<std::pair<std::string, std::string>> exprs;
    if (mode == "linear") {
        for (const auto& d : p["directions"]) {
            if (!refOk(d["ref"].get<std::string>())) return patternDefError("ref");
            exprs.push_back({"count", d["count"]});
            exprs.push_back({"spacing", d["spacing"]});
        }
    } else if (mode == "circular") {
        if (!refOk(p["axis"].get<std::string>())) return patternDefError("axis");
        exprs.push_back({"count", p["count"]});
        exprs.push_back({"angle", p["angle"]});
    } else if (mode == "mirror") {
        if (!refOk(p["plane"].get<std::string>())) return patternDefError("plane");
    } else if (mode == "sketch") {
        const auto f = ne.find(p["sketch"].get<std::string>());
        if (!f || !f->sketchData()) return patternDefError("sketch");
    } else {
        const std::string path = p["feature"]["instance"].get<std::string>();
        const std::string top = path.substr(0, path.find('/'));
        if (std::none_of(ins.begin(), ins.end(), [&](const doc::Instance& in) { return in.id() == top; })) return patternDefError("feature");
    }
    for (const auto& [field, e] : exprs)
        if (!expr::parse(e)) return patternDefError(field);
    if (own >= 0) addMirroredElements(*r, r->active().patterns()[size_t(own)], &self().links_, self().selfPath());
    return r;
}

Result<std::string> AssemblyApi::addInstancePattern(const Json& def, const std::optional<std::string>& name) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireAssembly(); !s) return s.error();
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    if (def.contains("id") || def.contains("name")) return invalidDefinition("id and name not allowed");
    std::string n;
    if (name) {
        n = trim(*name);
        if (n.empty()) return Error("API_INVALID_NAME").with("name", *name);
    }
    self().syncAssemblyPositions();
    doc::Document probe = self().doc();
    const std::string id = doc::allocate(probe, doc::IdKind::Pattern);
    if (n.empty()) {
        std::set<std::string> taken;
        for (const auto& p : probe.active().patterns()) taken.insert(p.name());
        n = doc::firstFreeName(doc::nameBase("instancePattern"), taken);
    }
    Json p = Json{{"id", id}, {"name", n}};
    for (auto it = def.begin(); it != def.end(); ++it) p[it.key()] = it.value();
    auto r = withInstancePattern(probe, p);
    if (!r) return r.error();
    if (auto s = self().commit(std::move(*r), "undo.addInstancePattern", {}, id); !s) return s.error();
    return id;
}

Status AssemblyApi::updateInstancePattern(const std::string& id, const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    const int pi = self().doc().active().patternIndex(id);
    if (pi < 0) return notFound(id);
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    if (def.contains("id") || def.contains("name")) return invalidDefinition("id and name not allowed");
    self().syncAssemblyPositions();
    Json p = doc::instancePatternToJsonValue(self().doc().active().patterns()[size_t(pi)]);
    if (def.contains("mode") && def["mode"] != p["mode"])
        for (const char* k : {"directions", "axis", "count", "angle", "reverse", "feature", "plane", "sketch", "part"})
            if (!def.contains(k)) p.erase(k);
    for (auto it = def.begin(); it != def.end(); ++it) {
        if (it->is_null() || (it->is_boolean() && !it->get<bool>())) p.erase(it.key());
        else p[it.key()] = it.value();
    }
    if (p == doc::instancePatternToJsonValue(self().doc().active().patterns()[size_t(pi)])) return okStatus();
    auto r = withInstancePattern(self().doc(), p);
    if (!r) return r.error();
    return self().commit(std::move(*r), "undo.editInstancePattern", {}, id);
}

Status AssemblyApi::deleteInstancePattern(const std::string& id) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    if (self().doc().active().patternIndex(id) < 0) return notFound(id);
    self().syncAssemblyPositions();
    doc::Document nd = self().doc();
    auto& ps = nd.active().patterns();
    ps.erase(ps.begin() + nd.active().patternIndex(id));
    for (std::set<std::string> gone{id}; std::erase_if(ps, [&](const doc::InstancePattern& p) {
             if (!gone.count(p.source())) return false;
             gone.insert(p.id());
             return true;
         }) > 0;) {
    }
    return self().commit(std::move(nd), "undo.deleteInstancePattern", {}, id);
}

Status AssemblyApi::renameInstancePattern(const std::string& id, const std::string& name) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    const int pi = self().doc().active().patternIndex(id);
    if (pi < 0) return notFound(id);
    const auto checked = checkedObjectName(name);
    if (!checked) return checked.error();
    const std::string& n = *checked;
    doc::Document nd = self().doc();
    nd.active().patterns()[size_t(pi)].name() = n;
    return self().commit(std::move(nd), "undo.renameInstancePattern", {}, id);
}

Status AssemblyApi::setInstancePatternSuppressed(const std::string& id, bool suppressed) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    const int pi = self().doc().active().patternIndex(id);
    if (pi < 0) return notFound(id);
    self().syncAssemblyPositions();
    doc::Document nd = self().doc();
    auto& def = nd.active().patterns()[size_t(pi)].def();
    if (suppressed) def["suppressed"] = true;
    else def.erase("suppressed");
    if (nd.active().patterns() == self().doc().active().patterns()) return okStatus();
    return self().commit(std::move(nd), "undo.instancePatternSuppressed", {}, id);
}

}
