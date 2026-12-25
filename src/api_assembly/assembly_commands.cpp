// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/core.h"
#include "api/theme_host.h"
#include "doc/library_standard.h"
#include "api_assembly/assembly.h"
#include "api/assembly_detail.h"

#include "api/body_mesh.h"
#include "regen/assembly_model.h"
#include "regen/part_model.h"
#include "regen/refs.h"
#include "regen/names.h"
#include "regen/tables.h"
#include "regen/results.h"
#include "regen/part_queries.h"
#include "regen_assembly/assembly_solve.h"
#include <Eigen/Eigenvalues>

#include <map>
#include <memory>
#include <mutex>

#include "sketch/trim.h"

#include "api/errors.h"
#include "api/rename_refs.h"
#include "api/model_lookup.h"
#include "api/owned_cuts.h"
#include "api/export_common.h"
#include "api/sections.h"
#include "font/font.h"

#include "base_ids/ids.h"
#include "base_util/files.h"
#include "base_util/strings.h"
#include "base_util/number_format.h"
#include "doc/document_io.h"
#include "regen/section_cuts.h"
#include "doc/schema.h"
#include "doc/traverse.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "sheet/model.h"
#include "sheet/bodies.h"
#include "sheet/features.h"
#include "sheet/layouts.h"
#include "regen/rebuild.h"
#include "regen/public_constants.h"
#include "regen/connections.h"
#include "regen/frame_profile.h"

#include <algorithm>
#include <cctype>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <limits>
#include <numbers>
#include <tuple>
#include <regex>
#include <set>

namespace construe::api {

using namespace assembly_detail;

static regen::MateRefModes queryModes(const kernel::Kernel& k, const regen::AssemblyState& a, const std::string& type,
                                      const std::array<std::string, 2>& refs, const std::optional<regen::MateRefModes>& modes) {
    if (modes) return *modes;
    if (type == "coincident" || type == "distance") return regen::mateDefaultRefModes(k, a, type, refs);
    return regen::MATE_AXIS_MODES;
}

static void startFromPreview(regen::AssemblyState& st, const std::map<std::string, Placement>& from) {
    std::vector<std::pair<std::string, regen::Motion3>> given;
    for (const auto& [path, p] : from) given.emplace_back(path, AssemblySession::motionOf(p));
    std::sort(given.begin(), given.end(), [](const auto& x, const auto& y) {
        return std::count(x.first.begin(), x.first.end(), '/') < std::count(y.first.begin(), y.first.end(), '/');
    });
    for (const auto& [path, w] : given) {
        const auto* e = st.find(path);
        if (!e) continue;
        const regen::Motion3 delta = w * regen::inverse(e->world);
        for (auto& x : st.instances)
            if (x.path == path || x.path.rfind(path + "/", 0) == 0) x.world = delta * x.world;
    }
}

bool AssemblyApi::reachesActive(const doc::Document& D, const std::string& file, const std::string& el, const std::string& target,
                            int depth) const {
    if (depth > 64) return true;
    const std::string own = self().path_ ? self().selfPath() : std::string();
    if (file == own && el == target) return true;
    const int i = D.elementIndex(el);
    if (i < 0) return false;
    for (const auto& x : D.elements()[size_t(i)].instances()) {
        if (x.refFile().empty()) {
            if (reachesActive(D, file, x.refElement(), target, depth + 1)) return true;
            continue;
        }
        if (doc::isLibraryRef(x.refFile()) || own.empty()) continue;
        const std::string f2 = regen::linkPath(regen::parentDir(file), x.refFile());
        if (f2 == own) {
            if (reachesActive(self().doc(), f2, x.refElement(), target, depth + 1)) return true;
            continue;
        }
        if (auto d2 = doc::readDocumentFile(f2); d2 && reachesActive(*d2, f2, x.refElement(), target, depth + 1)) return true;
    }
    return false;
}

bool AssemblyApi::insertWouldCycle(const std::string& element) const {
    return reachesActive(self().doc(), self().path_ ? self().selfPath() : std::string(), element, self().doc().active().id(), 0);
}

Result<ResolvedRef> AssemblyApi::resolveRef(const Json& ref, bool checkCycle) const {
    if (!ref.is_object() || !ref.contains("element") || !ref["element"].is_string()) return badArg("ref");
    ResolvedRef out;
    out.element = ref["element"];
    const std::string& target = out.element;
    if (ref.contains("file")) {
        if (!ref["file"].is_string()) return badArg("ref.file");
        if (!self().path_) return apiError("API_NO_PATH");
        const std::string dir = regen::parentDir(self().selfPath());
        const std::string abs = regen::linkPath(dir, ref["file"].get<std::string>());
        auto pd = doc::readDocumentFile(abs);
        if (!pd) return pd.error();
        const int ti = pd->elementIndex(target);
        if (ti < 0) return notFound(target);
        out.name = pd->elements()[size_t(ti)].name();
        out.kind = pd->elements()[size_t(ti)].kind();
        out.file = relativeU8(abs, dir);
        if (!checkCycle) return out;
        if (reachesActive(*pd, abs, target, self().doc().active().id(), 0)) return Error("API_ASSEMBLY_CYCLE").with("id", target);
    } else {
        const int ti = self().doc().elementIndex(target);
        if (ti < 0) return notFound(target);
        if (checkCycle && insertWouldCycle(target)) return Error("API_ASSEMBLY_CYCLE").with("id", target);
        out.name = self().doc().elements()[size_t(ti)].name();
        out.kind = self().doc().elements()[size_t(ti)].kind();
    }
    return out;
}

Result<std::string> AssemblyApi::insertInstance(const Json& ref, const std::optional<std::array<double, 3>>& position) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireAssembly(); !s) return s.error();
    self().syncAssemblyPositions();
    auto rr = resolveRef(ref, true);
    if (!rr) return rr.error();
    if (rr->kind != "part" && rr->kind != "body" && rr->kind != "assembly") return Error("API_NOT_COMPONENT").with("id", rr->element);
    doc::Document nd = self().doc();
    doc::Instance in;
    in.id() = doc::allocate(nd, doc::IdKind::Instance);
    in.refFile() = rr->file;
    in.refElement() = rr->element;
    self().placeNewInstance(nd.active(), in, rr->name, position);
    const std::string id = in.id();
    nd.active().instances().push_back(in);
    if (auto s = self().commit(std::move(nd), "undo.insertInstance", {}, id); !s) return s.error();
    return id;
}

doc::Exploded& currentExplodedView(doc::Document& nd);

namespace {
doc::Element explodedPreviewElement(const doc::Element& el, const regen::AssemblyState& a) {
    if (!el.explodedActive()) return el;
    doc::Element x = el;
    if (a.exploded && (a.explodedAuto || a.explodedNew)) x.explodedView()->suppressedMates() = a.explodedSuppressed;
    x = regen::explodedMateElement(x);
    for (auto& m : x.mates())
        for (const auto& r : m.refs())
            if (const auto* e = a.find(regen::refTopInstance(r)); e && regen::isLibraryFastener(*e)) m.suppressed() = true;
    return x;
}

void dropFollowers(std::map<std::string, Placement>& out, const regen::AssemblyState& a, const std::string& dragged) {
    for (const auto& fa : a.explodedFollow)
        if (fa.first != dragged) out.erase(fa.first);
}

void setExplodedPlacement(doc::Document& nd, const std::string& id, const std::array<double, 3>& position, const std::array<double, 4>& rotation) {
    const doc::Element& a = nd.active();
    doc::Exploded& x = currentExplodedView(nd);
    if (!x.placements()) x.placements().emplace();
    auto& ps = *x.placements();
    for (auto& p : ps)
        if (p.instance == id) {
            p.position = position, p.rotation = rotation;
            return;
        }
    ps.push_back({id, position, rotation});
    std::map<std::string, size_t> order;
    for (size_t i = 0; i < a.instances().size(); ++i) order[a.instances()[i].id()] = i;
    std::stable_sort(ps.begin(), ps.end(), [&](const doc::ExplodedPlacement& x, const doc::ExplodedPlacement& y) {
        const auto ix = order.find(x.instance), iy = order.find(y.instance);
        return (ix == order.end() ? order.size() : ix->second) < (iy == order.end() ? order.size() : iy->second);
    });
}
}

Status AssemblyApi::moveInstance(const std::string& id, const std::array<double, 3>& position, const std::array<double, 4>& rotation) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    self().syncAssemblyPositions();
    doc::Document nd = self().doc();
    if (nd.active().explodedActive())
        if (const auto a = self().assembly(); a && a->find(id) && !a->find(id)->connection.empty())
            return moveInstances({{id, Placement{position, rotation}}});
    doc::Instance* in = findInstance(nd.active(), id);
    if (!in) return notFound(id);
    if (in->fixed()) return Error("API_INSTANCE_FIXED").with("id", id);
    const double n = std::sqrt(rotation[0] * rotation[0] + rotation[1] * rotation[1] + rotation[2] * rotation[2] + rotation[3] * rotation[3]);
    if (!(n > 0) || !std::isfinite(n)) return badArg("rotation");
    std::array<double, 4> q;
    for (int k = 0; k < 4; ++k) q[size_t(k)] = rotation[size_t(k)] / n;
    if (nd.active().explodedActive()) {
        setExplodedPlacement(nd, id, position, q);
    } else {
        in->position() = position;
        in->rotation() = q;
    }
    return self().commit(std::move(nd), "undo.moveInstance", {}, id);
}

namespace {

void suppressLibraryCuts(doc::Document& d, const std::string& assembly, const std::string& instance, bool suppressed) {
    for (auto& el : d.elements()) {
        if (el.isAssembly()) continue;
        for (auto& f : el.features()) {
            const Json* o = f->type() == doc::FeatureType::ConnectionCut && f->pattern() ? &f->pattern()->def()["owner"] : nullptr;
            if (!o || !o->contains("library") || !o->contains("follow") || o->contains("detached") || o->contains("file") ||
                o->value("assembly", std::string()) != assembly || o->value("connection", std::string()) != instance || f->suppressed() == suppressed)
                continue;
            auto nf = std::make_shared<doc::Feature>(*f);
            nf->suppressed() = suppressed;
            f = std::move(nf);
        }
    }
}

}

Status AssemblyApi::setInstanceFlags(const std::string& id, const Json& flags) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    self().syncAssemblyPositions();
    if (!flags.is_object()) return badArg("flags");
    doc::Document nd = self().doc();
    doc::Instance* in = findInstance(nd.active(), id);
    if (!in) return notFound(id);
    for (auto it = flags.begin(); it != flags.end(); ++it) {
        if (!it.value().is_boolean()) return badArg(it.key());
        const bool v = it.value().get<bool>();
        if (it.key() == "fixed") in->fixed() = v;
        else if (it.key() == "suppressed") in->suppressed() = v;
        else if (it.key() == "hidden") in->hidden() = v;
        else if (it.key() == "transparent") in->transparent() = v;
        else return badArg(it.key());
    }
    if (in->followCuts()) suppressLibraryCuts(nd, nd.active().id(), id, in->suppressed());
    return self().commit(std::move(nd), "undo.instanceProperties", {}, id);
}

Status AssemblyApi::setInstanceColor(const std::string& id, const std::optional<std::string>& color) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    std::optional<std::string> c;
    if (color) {
        std::string up = *color;
        for (auto& ch : up) ch = char(std::toupper(static_cast<unsigned char>(ch)));
        const bool ok = up.size() == 7 && up[0] == '#' &&
                        std::all_of(up.begin() + 1, up.end(), [](char ch) { return std::isxdigit(static_cast<unsigned char>(ch)) != 0; });
        if (!ok) return badArg("color");
        c = up;
    }
    self().syncAssemblyPositions();
    doc::Document nd = self().doc();
    doc::Instance* in = findInstance(nd.active(), id);
    if (!in) return notFound(id);
    if (in->color() == c) return okStatus();
    in->color() = c;
    return self().commit(std::move(nd), "undo.instanceColor", {}, id);
}

Status AssemblyApi::renameInstance(const std::string& id, const std::string& name) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    doc::Document nd = self().doc();
    doc::Instance* in = findInstance(nd.active(), id);
    if (!in) return notFound(id);
    const auto n = checkedObjectName(name);
    if (!n) return n.error();
    in->name() = *n;
    return self().commit(std::move(nd), "undo.renameInstance", {}, id);
}

namespace {

void eraseLibraryCuts(doc::Document& d, const std::string& assembly, const std::string& instance) {
    for (auto& el : d.elements()) {
        if (el.isAssembly()) continue;
        std::vector<doc::FeaturePtr> kept;
        for (const auto& f : el.features()) {
            const Json* o = f->type() == doc::FeatureType::ConnectionCut && f->pattern() ? &f->pattern()->def()["owner"] : nullptr;
            if (!o || !o->contains("library") || o->contains("detached") || (*o)["assembly"].get<std::string>() != assembly || (*o)["connection"].get<std::string>() != instance) {
                kept.push_back(f);
                continue;
            }
            if (el.rollback().kind == doc::Rollback::Kind::After && el.rollback().feature == f->id())
                el.rollback() = kept.empty() ? doc::Rollback{doc::Rollback::Kind::Start, {}} : doc::Rollback{doc::Rollback::Kind::After, kept.back()->id()};
        }
        el.features() = std::move(kept);
    }
}

}

Status AssemblyApi::deleteInstance(const std::string& id) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    const doc::DocumentPtr held = self().docPtr();
    const auto& insts = held->active().instances();
    if (std::none_of(insts.begin(), insts.end(), [&](const doc::Instance& x) { return x.id() == id; })) return notFound(id);
    std::vector<std::string> roots{id};
    for (const auto& p : self().doc().active().patterns())
        if (p.source() == id) roots.push_back(p.id());
    auto refersTo = [&](const std::string& ref) {
        return std::any_of(roots.begin(), roots.end(), [&](const std::string& r) { return doc::refersToInstance(ref, r); });
    };
    using S = doc::InstanceRefSite;
    std::vector<std::string> connections;
    std::set<std::string> mates, annotations, welds;
    doc::forEachInstanceReference(self().doc().active(), [&](const doc::InstanceRefAt& r) {
        if (!r.path || !refersTo(r.value)) return;
        if (r.site == S::Mate) mates.insert(r.owner);
        else if (r.site == S::Annotation) annotations.insert(r.owner);
        else if (r.site == S::Weld) welds.insert(r.owner);
        else if (r.site == S::Connection && std::find(connections.begin(), connections.end(), r.owner) == connections.end())
            connections.push_back(r.owner);
    });
    return Core(s_).runInUndoGroup("undo.deleteInstance", [&]() -> Status {
    for (const auto& c : connections)
        if (auto s = self().deleteFeature(c); !s) return s;
    doc::Document nd = self().doc();
    auto& el = nd.active();
    std::erase_if(el.instances(), [&](const doc::Instance& x) { return x.id() == id; });
    eraseLibraryCuts(nd, nd.active().id(), id);
    for (std::set<std::string> gone{id}; std::erase_if(el.patterns(), [&](const doc::InstancePattern& p) {
             if (!gone.count(p.source())) return false;
             gone.insert(p.id());
             return true;
         }) > 0;) {
    }
    for (auto& sec : el.sections()) std::erase(sec.exclude, id);
    for (auto& x : el.explodedViews())
        if (x.placements()) std::erase_if(*x.placements(), [&](const doc::ExplodedPlacement& p) { return p.instance == id; });
    std::erase_if(el.mates(), [&](const doc::Mate& m) { return mates.count(m.id()) > 0; });
    for (auto& x : el.explodedViews()) {
        std::erase_if(x.suppressedMates(), [&](const std::string& m) { return mates.count(m) > 0; });
        if (x.knownMates()) std::erase_if(*x.knownMates(), [&](const std::string& m) { return mates.count(m) > 0; });
    }
    std::erase_if(el.annotations(), [&](const Json& a) { return a.contains("id") && annotations.count(a["id"].get<std::string>()) > 0; });
    std::erase_if(el.welds(), [&](Json& w) {
        if (!w.contains("id") || !welds.count(w["id"].get<std::string>())) return false;
        for (const char* key : {"edges", "faces"}) {
            if (!w.contains(key) || !w[key].is_array()) continue;
            Json kept = Json::array();
            std::set<std::string> parts;
            for (const auto& r : w[key])
                if (!r.is_string() || !refersTo(r.get<std::string>())) {
                    kept.push_back(r);
                    if (r.is_string()) parts.insert(naming::splitPath(r.get<std::string>()).path);
                }
            w[key] = kept;
            if (kept.empty() || (std::string(key) == "faces" && parts.size() < 2)) return true;
        }
        const bool spots = w.contains("points") || w.contains("facePoints");
        for (const char* key : {"points", "facePoints"}) {
            if (!w.contains(key) || !w[key].is_array()) continue;
            Json kept = Json::array();
            for (const auto& r : w[key]) {
                const Json& ref = r.is_object() && r.contains("face") ? r["face"] : r;
                if (!ref.is_string() || !refersTo(ref.get<std::string>())) kept.push_back(r);
            }
            if (kept.empty()) w.erase(key);
            else w[key] = kept;
        }
        return spots && !w.contains("points") && !w.contains("facePoints");
    });
    return self().commit(std::move(nd), "undo.deleteInstance", {}, id);
    });
}

namespace {

std::string mateOwner(const doc::Mate& m, const std::vector<std::string>& order) {
    int best = -1;
    for (const auto& r : m.refs()) {
        const std::string top = regen::refTopInstance(r);
        if (top.empty()) continue;
        const auto it = std::find(order.begin(), order.end(), top);
        if (it != order.end()) best = std::max(best, int(it - order.begin()));
    }
    return best >= 0 ? order[size_t(best)] : std::string();
}

}

Result<std::vector<std::string>> AssemblyApi::reorderedInstances(const std::string& id, const std::string& beforeId) const {
    const auto& el = self().doc().active();
    if (!el.isAssembly()) return notAssembly(el.id());
    std::vector<std::string> order;
    for (const auto& in : el.instances()) order.push_back(in.id());
    if (std::find(order.begin(), order.end(), id) == order.end()) return notFound(id);
    if (!beforeId.empty() && std::find(order.begin(), order.end(), beforeId) == order.end()) return notFound(beforeId);
    if (beforeId == id) return badArg("beforeId");
    std::vector<std::string> next;
    for (const auto& x : order) {
        if (x == beforeId) next.push_back(id);
        if (x != id) next.push_back(x);
    }
    if (beforeId.empty()) next.push_back(id);
    for (const auto& m : el.mates())
        if (mateOwner(m, order) != mateOwner(m, next)) return Error("API_INSTANCE_ORDER").with("id", m.id()).with("name", m.name());
    return next;
}

std::optional<std::string> AssemblyApi::partConstructionName(const std::string& ref) {
    const auto pn = naming::splitPath(ref);
    if (pn.path.empty() || !regen::isConstructionName(pn.leaf)) return std::nullopt;
    return pn.leaf;
}

Status AssemblyApi::reorderInstance(const std::string& id, const std::string& beforeId) {
    if (auto s = self().checkNoDrag(); !s) return s;
    auto next = reorderedInstances(id, beforeId);
    if (!next) return next.error();
    self().syncAssemblyPositions();
    doc::Document nd = self().doc();
    auto& ins = nd.active().instances();
    std::vector<doc::Instance> sorted;
    for (const auto& x : *next)
        for (const auto& in : ins)
            if (in.id() == x) sorted.push_back(in);
    if (sorted == ins) return okStatus();
    ins = std::move(sorted);
    return self().commit(std::move(nd), "undo.reorderInstance", {}, id);
}

namespace {

std::string mateBaseName(const std::string& t, const std::string& kind = {}) {
    const std::string base = doc::nameBase(kind.empty() ? "mate." + t : "mate." + t + "." + kind);
    return base.empty() ? doc::nameBase("mate.lock") : base;
}

}

std::string AssemblyApi::mateUnitOf(const regen::AssemblyState& st, const std::string& path) { return regen::mateUnitOf(st, path); }

regen::AssemblyRef AssemblyApi::parseAssemblyRef(const regen::AssemblyState& st, const std::string& ref) { return regen::parseAssemblyRef(st, ref); }

std::string AssemblyApi::refTopInstance(const std::string& ref) { return regen::refTopInstance(ref); }

size_t AssemblyApi::mateRefCount(const std::string& type) { return doc::mateRefCount(type); }

std::array<std::string, 2> AssemblyApi::mateSidePair(const std::string& type, const std::vector<std::string>& refs) {
    return regen::mateSidePair(type, refs);
}

bool AssemblyApi::mateHasSide(const std::string& type, const std::array<std::string, 2>& refs, const std::optional<regen::MateRefModes>& modes,
                          const regen::MateOptions& o) const {
    auto a = self().mateAssembly();
    return a && regen::mateHasSide(self().k_, *a, type, refs, queryModes(self().k_, *a, type, refs, modes), o);
}

regen::MateOptionsOffered AssemblyApi::mateOptionsOffered(const std::string& type, const std::array<std::string, 2>& refs,
                                                      const std::optional<regen::MateRefModes>& modes) const {
    auto a = self().mateAssembly();
    if (!a) return {};
    return regen::mateOptionsOffered(self().k_, *a, type, refs, queryModes(self().k_, *a, type, refs, modes));
}

bool AssemblyApi::mateCoincidenceImpossible(const std::array<std::string, 2>& refs) const {
    auto a = self().mateAssembly();
    return a && regen::mateCoincidenceImpossible(self().k_, *a, refs);
}

MateTurnKind AssemblyApi::mateTurnKind(const std::string& type, const std::array<std::string, 2>& refs,
                                            const std::optional<regen::MateRefModes>& modes, const regen::MateOptions& o) const {
    auto a = self().mateAssembly();
    if (!a) return MateTurnKind::None;
    const auto m = queryModes(self().k_, *a, type, refs, modes);
    switch (regen::mateSideKind(self().k_, *a, type, refs, m, o)) {
        case regen::MateSideKind::Turn: return regen::mateTurn(self().k_, *a, type, refs, m, o) ? MateTurnKind::Turn : MateTurnKind::None;
        case regen::MateSideKind::Side:
            return regen::mateSideInsideOutside(self().k_, *a, type, refs, m, o) ? MateTurnKind::InsideOutside : MateTurnKind::OtherSide;
        default: return MateTurnKind::None;
    }
}

regen::MateRefModes AssemblyApi::mateDefaultRefModes(const std::string& type, const std::array<std::string, 2>& refs) const {
    auto a = self().mateAssembly();
    if (!a || (type != "coincident" && type != "distance")) return regen::MATE_AXIS_MODES;
    return regen::mateDefaultRefModes(self().k_, *a, type, refs);
}

std::optional<regen::MatePrimitive> AssemblyApi::matePrimitive(const std::string& ref) const {
    auto a = self().assembly();
    if (!a) return std::nullopt;
    return regen::worldMatePrimitive(self().k_, *a, ref);
}

std::vector<DerivedRef> AssemblyApi::faceDerivedRefs(const std::string& faceRef) const {
    std::vector<DerivedRef> out;
    auto a = self().assembly();
    if (!a) return out;
    const auto pn = naming::splitPath(faceRef);
    if (pn.path.empty()) return out;
    const std::string& path = pn.path;
    const std::string& face = pn.leaf;
    const auto surf = regen::worldMatePrimitive(self().k_, *a, faceRef);
    if (!surf || surf->surface == regen::MatePrimitive::Surface::None || surf->surface == regen::MatePrimitive::Surface::Circle) return out;
    using S = regen::MatePrimitive::Surface;
    auto add = [&](const char* fn, DerivedRef::Kind kind) {
        const std::string ref = path + "/" + fn + "(" + face + ")";
        if (const auto p = regen::worldMatePrimitive(self().k_, *a, ref)) out.push_back({ref, kind, p->p, p->w});
    };
    if (surf->surface != S::Sphere) add("axis", DerivedRef::Kind::Axis);
    if (surf->surface == S::Sphere) add("center", DerivedRef::Kind::Center);
    if (surf->surface == S::Cone) add("apex", DerivedRef::Kind::Apex);
    return out;
}

std::vector<FaceAxis> AssemblyApi::faceAxes(const std::string& path) const {
    std::vector<FaceAxis> out;
    auto a = self().assembly();
    if (!a) return out;
    {
        std::lock_guard<std::mutex> lk(self().mu_);
        if (self().faceAxesCache_.first != a) self().faceAxesCache_ = {a, {}};
        if (auto it = self().faceAxesCache_.second.find(path); it != self().faceAxesCache_.second.end()) return it->second;
    }
    const regen::InstanceEntry* e = a->find(path);
    if (!e || !e->state) return out;
    using S = regen::MatePrimitive::Surface;
    for (const auto& fe : e->state->names.faces) {
        const std::string faceRef = path + "/" + fe.full;
        const auto surf = regen::worldMatePrimitive(self().k_, *a, faceRef);
        if (!surf || surf->surface == S::None || surf->surface == S::Sphere || surf->surface == S::Circle) continue;
        const auto ax = regen::worldMatePrimitive(self().k_, *a, path + "/axis(" + fe.full + ")");
        if (!ax) continue;
        const Vec3 d = ax->w.normalized();
        const bool same = std::any_of(out.begin(), out.end(), [&](const FaceAxis& f) {
            return f.dir.cross(d).norm() <= regen::NAMING_SPLIT_TOL && (ax->p - f.point).cross(f.dir).norm() <= regen::NAMING_SPLIT_TOL;
        });
        if (same) continue;
        out.push_back({path + "/axis(" + fe.full + ")", fe.full, surf->surface, surf->R, ax->p, d});
    }
    std::lock_guard<std::mutex> lk(self().mu_);
    if (self().faceAxesCache_.first == a) self().faceAxesCache_.second[path] = out;
    return out;
}

std::optional<int> AssemblyApi::mateRefTeeth(const std::string& ref) const {
    auto a = self().assembly();
    const auto p = a ? regen::matePrimitive(self().k_, *a, ref) : std::nullopt;
    if (!p || p->second.teeth <= 0) return std::nullopt;
    return p->second.teeth;
}

std::optional<double> AssemblyApi::mateCurrentValue(const std::string& type, const std::array<std::string, 2>& refs) const {
    auto a = self().mateAssembly();
    auto v = a ? regen::mateCurrentValue(self().k_, *a, type, refs, queryModes(self().k_, *a, type, refs, std::nullopt)) : std::nullopt;
    if (!v) return std::nullopt;
    const expr::DocumentUnits u = self().units();
    return *v / (type == "angle" ? expr::angleFactor(u.angle) : expr::lengthFactor(u.length));
}

Result<std::string> AssemblyApi::addMate(const Json& def, const std::optional<std::string>& name) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireAssembly(); !s) return s.error();
    self().syncAssemblyPositions();
    if (auto s = self().checkMateDefinition(def); !s) return s.error();
    if (auto s = self().checkMateBodies(def); !s) return s.error();
    const std::string t = def["type"];
    doc::Mate m;
    if (auto s = self().fillMate(m, def); !s) return s.error();
    doc::Document nd = self().doc();
    m.id() = doc::allocate(nd, doc::IdKind::Mate);
    if (name && !trim(*name).empty()) {
        m.name() = trim(*name);
    } else {
        std::set<std::string> taken;
        for (const auto& x : nd.active().mates()) taken.insert(x.name());
        for (int n = 1;; ++n)
            if (!taken.count(mateBaseName(t, m.kind()) + std::to_string(n))) {
                m.name() = mateBaseName(t, m.kind()) + std::to_string(n);
                break;
            }
    }
    const std::string id = m.id();
    if (def.value("flip", false) && t != "gear")
        if (auto s = self().turnForMate(nd, m); !s) return s.error();
    nd.active().mates().push_back(m);
    if (auto s = self().commit(std::move(nd), "undo.addMate", {}, id); !s) return s.error();
    return id;
}

namespace {

constexpr double SEAT_PERP_TOL = 1e-6;
constexpr double SEAT_FACE_TOL = 1e-6;
constexpr double SEAT_PROBE_MIN = 0.01;
constexpr double SEAT_PROBE_REL = 1e-3;
constexpr double SEAT_DIAMETER_TOL = 1e-6;
constexpr double ATTACH_POS_TOL = 1e-3;

Vec3 perpendicularTo(const Vec3& a) {
    const Vec3 units[3] = {Vec3::UnitX(), Vec3::UnitY(), Vec3::UnitZ()};
    int best = 0;
    for (int i = 1; i < 3; ++i)
        if (std::abs(units[i].dot(a)) < std::abs(units[best].dot(a))) best = i;
    return (units[best] - units[best].dot(a) * a).normalized();
}

struct SeatFace {
    const regen::InstanceEntry* entry = nullptr;
    int index = -1;
    kernel::SurfaceInfo surface;
};

struct AttachPair {
    std::string kind;
    Vec3 p, e;
    Vec3 q, w;
    bool held = true;
};

Vec3 attachmentTranslation(const std::vector<AttachPair>& ps, const Eigen::Matrix3d& R, size_t count) {
    const Vec3 t0 = ps.empty() ? Vec3::Zero() : Vec3(ps[0].q - R * ps[0].p);
    std::vector<Eigen::RowVector3d> rows;
    std::vector<double> rhs;
    for (size_t i = 0; i < count && i < ps.size(); ++i) {
        const AttachPair& x = ps[i];
        const Vec3 d = x.q - (R * x.p + t0);
        if (x.kind == "point") {
            for (int c = 0; c < 3; ++c) {
                Eigen::RowVector3d r = Eigen::RowVector3d::Zero();
                r[c] = 1;
                rows.push_back(r);
                rhs.push_back(d[c]);
            }
        } else if (x.kind == "plane") {
            const Vec3 nq = x.w.normalized();
            rows.push_back(nq.transpose());
            rhs.push_back(nq.dot(d));
        } else {
            const Vec3 wa = x.w.normalized();
            Vec3 u = Vec3::UnitX();
            if (std::abs(wa.x()) > 0.9) u = Vec3::UnitY();
            u = (u - u.dot(wa) * wa).normalized();
            const Vec3 v = wa.cross(u);
            rows.push_back(u.transpose());
            rhs.push_back(u.dot(d));
            rows.push_back(v.transpose());
            rhs.push_back(v.dot(d));
        }
    }
    Vec3 delta = Vec3::Zero();
    if (!rows.empty()) {
        Eigen::MatrixXd A(Eigen::Index(rows.size()), 3);
        Eigen::VectorXd b(Eigen::Index(rows.size()));
        for (size_t i = 0; i < rows.size(); ++i) {
            A.row(Eigen::Index(i)) = rows[i];
            b[Eigen::Index(i)] = rhs[i];
        }
        Eigen::CompleteOrthogonalDecomposition<Eigen::MatrixXd> cod(A);
        delta = cod.solve(b);
    }
    return t0 + delta;
}

double attachmentDeviation(const AttachPair& x, const Eigen::Matrix3d& R, const Vec3& t) {
    const Vec3 d = R * x.p + t - x.q;
    if (x.kind == "point") return d.norm();
    if (x.kind == "plane") return std::abs(x.w.normalized().dot(d));
    const Vec3 wa = x.w.normalized();
    return (d - d.dot(wa) * wa).norm();
}

double attachmentMaxDeviation(const std::vector<AttachPair>& ps, const Eigen::Matrix3d& R) {
    const Vec3 t = attachmentTranslation(ps, R, ps.size());
    double m = 0;
    for (const auto& x : ps) m = std::max(m, attachmentDeviation(x, R, t));
    return m;
}

regen::Motion3 attachmentPlacement(const std::vector<AttachPair>& ps) {
    Eigen::Matrix3d R = Eigen::Matrix3d::Identity();
    struct Dir {
        Vec3 e, w;
        bool axis;
        bool fixed = false;
    };
    std::vector<Dir> dirs;
    for (const auto& x : ps) {
        if (x.kind == "point") continue;
        const Vec3 e = x.e.normalized();
        Vec3 w = x.w.normalized();
        if (x.kind == "plane") w = -w;
        dirs.push_back({e, w, x.kind == "axis"});
    }
    for (auto& d : dirs)
        for (size_t i = 0; i < ps.size() && d.axis; ++i)
            if (ps[i].kind == "plane" && std::abs(ps[i].e.normalized().dot(d.e)) > 1 - 1e-9) {
                const Vec3 en = ps[i].e.normalized(), wn = -ps[i].w.normalized();
                if (std::abs(wn.dot(d.w)) > 1 - 1e-6) {
                    d.w = (en.dot(d.e) > 0) == (wn.dot(d.w) > 0) ? d.w : Vec3(-d.w);
                    d.fixed = true;
                }
            }
    std::vector<Eigen::Matrix3d> candidates;
    if (!dirs.empty()) {
        const Vec3 e1 = dirs[0].e, w1 = dirs[0].w;
        if (e1.dot(w1) < -1 + 1e-12) {
            R = Eigen::AngleAxisd(std::numbers::pi, regen::orthoPair(w1).first).toRotationMatrix();
        } else {
            R = Eigen::Quaterniond::FromTwoVectors(e1, w1).toRotationMatrix();
        }
        auto turn = [&](Vec3 a, Vec3 b, double eps) -> std::optional<Eigen::Matrix3d> {
            a -= a.dot(w1) * w1;
            b -= b.dot(w1) * w1;
            if (a.norm() < eps || b.norm() < eps) return std::nullopt;
            const double ang = std::atan2(a.normalized().cross(b.normalized()).dot(w1), a.normalized().dot(b.normalized()));
            return Eigen::Matrix3d(Eigen::AngleAxisd(ang, w1).toRotationMatrix() * R);
        };
        bool directed = false;
        for (size_t j = 1; j < dirs.size(); ++j) {
            const Vec3 wj = dirs[j].w;
            if (wj.cross(w1).norm() <= 1e-6) continue;
            directed = true;
            const Vec3 a = R * dirs[j].e;
            Vec3 b = wj;
            Vec3 ap = a - a.dot(w1) * w1, bp = b - b.dot(w1) * w1;
            if (dirs[j].axis && !dirs[j].fixed && ap.dot(bp) < 0) b = -b;
            if (auto r = turn(a, b, 1e-9)) candidates.push_back(*r);
            if (dirs[j].axis && !dirs[j].fixed)
                if (auto r = turn(a, -b, 1e-9)) candidates.push_back(*r);
            break;
        }
        if (!directed && ps.front().kind == "axis")
            for (size_t k = 1; k < ps.size(); ++k) {
                if (ps[k].kind == "plane") continue;
                if (auto r = turn(R * (ps[k].p - ps[0].p), ps[k].q - ps[0].q, ATTACH_POS_TOL)) {
                    candidates.push_back(*r);
                    break;
                }
            }
    }
    if (!candidates.empty()) {
        R = candidates.front();
        double best = attachmentMaxDeviation(ps, R);
        for (size_t c = 1; c < candidates.size(); ++c)
            if (const double m = attachmentMaxDeviation(ps, candidates[c]); m < best - ATTACH_POS_TOL) {
                best = m;
                R = candidates[c];
            }
    }
    return {R, attachmentTranslation(ps, R, ps.size())};
}

std::optional<size_t> attachmentMisfit(const std::vector<AttachPair>& ps, const Eigen::Matrix3d& R) {
    std::vector<AttachPair> held;
    std::vector<size_t> index;
    for (size_t i = 0; i < ps.size(); ++i)
        if (ps[i].held) {
            held.push_back(ps[i]);
            index.push_back(i);
        }
    if (held.empty() || attachmentMaxDeviation(held, R) <= ATTACH_POS_TOL) return std::nullopt;
    for (size_t k = 1; k <= held.size(); ++k) {
        const Vec3 t = attachmentTranslation(held, R, k);
        for (size_t i = 0; i < k; ++i)
            if (attachmentDeviation(held[i], R, t) > ATTACH_POS_TOL) return index[k - 1];
    }
    return index.back();
}

}

Result<std::string> AssemblyApi::seatLibraryPart(const std::string& packageId, const std::string& size, const std::string& journal,
                                             const std::optional<std::string>& shoulder) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireAssembly(); !s) return s.error();
    const auto cat = self().libraryCatalog();
    const library::CatalogItem* item = cat->find(packageId);
    if (!item) return notFound(packageId);
    std::string axisName, planeName;
    for (const auto& at : item->package.description.attachments) {
        if (at.cutOnly()) continue;
        if (at.kind == "axis" && axisName.empty()) axisName = at.name;
        if (at.kind == "plane" && planeName.empty()) planeName = at.name;
    }
    const auto seatRow = library::copyRowFor(*item, size, {});
    if (!seatRow) return seatRow.error();
    if (axisName.empty() || planeName.empty()) return Error("API_SEAT_PART").with("name", self().libraryText(item->package.description.title));
    std::map<std::string, std::string> targets{{axisName, journal}};
    if (shoulder) targets[planeName] = *shoulder;
    return attachLibraryPartImpl(packageId, *seatRow, targets, true);
}

Result<std::string> AssemblyApi::attachLibraryPart(const std::string& packageId, const std::string& size,
                                               const std::map<std::string, std::string>& targets, const std::string& standard,
                                               const std::map<std::string, std::string>& options) {
    return attachLibraryPartImpl(packageId, size, targets, false, {}, standard, options);
}

std::map<std::string, std::pair<std::string, std::string>> AssemblyApi::attachmentMates(const std::string& instance) const {
    std::map<std::string, std::pair<std::string, std::string>> out;
    if (!self().doc().active().isAssembly()) return out;
    const doc::Instance* in = nullptr;
    for (const auto& x : self().doc().active().instances())
        if (x.id() == instance) in = &x;
    if (!in || !doc::isLibraryRef(in->refFile())) return out;
    const doc::LibraryPart* lp = self().doc().libraryPart(in->refFile().substr(std::string(doc::LIBRARY_REF_PREFIX).size()));
    const auto cat = self().libraryCatalog();
    const library::CatalogItem* item = lp ? cat->find(lp->package) : nullptr;
    if (!item) return out;
    for (const auto& at : item->package.description.attachments)
        for (const auto& m : self().doc().active().mates()) {
            if (at.cutOnly()) break;
            const std::string own = instance + "/" + at.ref;
            if (m.refs()[1] == own) out[at.name] = {m.id(), m.refs()[0]};
            else if (m.refs()[0] == own) out[at.name] = {m.id(), m.refs()[1]};
            else continue;
            break;
        }
    return out;
}

std::map<std::string, std::string> AssemblyApi::libraryAttachmentPlaces(const std::string& instance) const {
    std::map<std::string, std::string> out;
    for (const auto& [name, mp] : attachmentMates(instance)) out[name] = mp.second;
    if (self().doc().active().isAssembly())
        for (const auto& x : self().doc().active().instances())
            if (x.id() == instance)
                for (const auto& [name, ref] : x.cutPlaces()) out.emplace(name, ref);
    return out;
}

Status AssemblyApi::replaceLibraryPart(const std::string& instance, const std::string& packageId, const std::string& size,
                                   const std::map<std::string, std::string>& targets) {
    auto r = attachLibraryPartImpl(packageId, size, targets, false, instance);
    if (!r) return r.error();
    return okStatus();
}

Status AssemblyApi::replaceLibraryParts(const std::vector<std::string>& instances, const std::string& packageId, const std::string& size,
                                        const std::map<std::string, std::string>& targets) {
    if (instances.empty()) return Error("API_INVALID_ARGUMENT").with("name", std::string("instances"));
    if (instances.size() == 1) return replaceLibraryPart(instances.front(), packageId, size, targets);
    if (!targets.empty()) return Error("API_INVALID_ARGUMENT").with("name", std::string("targets"));
    return Core(s_).runInUndoGroup("undo.replaceLibraryPart", [&]() -> Status {
        for (const auto& id : instances)
            if (auto r = attachLibraryPartImpl(packageId, size, {}, false, id); !r) return r.error();
        return okStatus();
    });
}

Result<std::string> AssemblyApi::attachLibraryPartImpl(const std::string& packageId, const std::string& size,
                                                   const std::map<std::string, std::string>& targetsIn, bool seat,
                                                   const std::string& replace, const std::string& standardIn,
                                                   const std::map<std::string, std::string>& options) {
    using Prim = regen::MatePrimitive;
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireAssembly(); !s) return s.error();
    std::map<std::string, std::pair<std::string, std::string>> oldMates;
    std::map<std::string, std::string> oldCutPlaces;
    if (!replace.empty()) {
        const doc::Instance* old = nullptr;
        for (const auto& x : self().doc().active().instances())
            if (x.id() == replace) old = &x;
        if (!old) return notFound(replace);
        if (!doc::isLibraryRef(old->refFile())) return Error("API_NOT_LIBRARY_INSTANCE").with("id", replace);
        oldMates = attachmentMates(replace);
        oldCutPlaces = old->cutPlaces();
    }
    const bool freeReplace = !replace.empty() && oldMates.empty() && oldCutPlaces.empty() && targetsIn.empty();
    const auto cat = self().libraryCatalog();
    const library::CatalogItem* item = cat->find(packageId);
    if (!item) return notFound(packageId);
    std::string standard = standardIn;
    if (!standardIn.empty()) {
        const auto st = library::resolveStandard(library::embed(item->package), standardIn);
        if (!st.value) return Error("API_INVALID_ARGUMENT").with("name", std::string("standard")).with("allowed", st.allowed);
        standard = *st.value;
    }
    const auto copyRow = library::copyRowFor(*item, size, standard);
    if (!copyRow) return copyRow.error();
    std::string row = *copyRow;
    auto overrides = library::optionOverrides(item->package, row, options);
    if (!overrides) return overrides.error();
    const auto& atts = item->package.description.attachments;
    const std::string title = self().libraryText(item->package.description.title);
    for (const auto& [name, ref] : targetsIn)
        if (std::none_of(atts.begin(), atts.end(), [&](const library::Attachment& x) { return x.name == name; }))
            return invalidDefinition(name);
    std::map<std::string, std::string> targets = targetsIn;
    for (const auto& at : atts)
        if (!targets.count(at.name)) {
            if (auto it = oldMates.find(at.name); it != oldMates.end()) targets[at.name] = it->second.second;
            else if (auto c = oldCutPlaces.find(at.name); c != oldCutPlaces.end() && at.cutOnly()) targets[at.name] = c->second;
        }
    if (atts.empty() && replace.empty()) return seat ? Error("API_SEAT_PART").with("name", title) : Error("API_ATTACH_MISSING").with("name", std::string());
    auto placeError = [&](const library::Attachment& at, const std::string& ref, const char* code) {
        if (seat) return Error(at.kind == "axis" ? "API_SEAT_JOURNAL" : "API_SEAT_SHOULDER").with("ref", ref);
        return Error(code).with("name", at.name).with("ref", ref);
    };
    const auto a = self().assembly();
    auto resolveFace = [&](const std::string& ref) -> std::optional<SeatFace> {
        if (!a) return std::nullopt;
        const regen::AssemblyRef ar = regen::parseAssemblyRef(*a, ref);
        const auto* e = ar.kind == regen::AssemblyRef::Kind::Part ? ar.entry : nullptr;
        if (!e || !e->state || !e->connection.empty()) return std::nullopt;
        const auto idx = regen::mateFace(self().k_, *e->state, ar.leaf);
        if (!idx) return std::nullopt;
        SeatFace f{e, *idx, {}};
        const auto& fe = e->state->names.faces.at(size_t(f.index));
        f.surface = kernel::geometry(self().k_).faceSurface(e->state->bodies.at(size_t(fe.body)).shape, fe.face);
        return f;
    };
    auto targetPrim = [&](const library::Attachment& at, const std::string& ref) -> std::optional<Prim> {
        if (!a) return std::nullopt;
        const regen::AssemblyRef ar = regen::parseAssemblyRef(*a, ref);
        const auto parsed = naming::parse(ar.kind == regen::AssemblyRef::Kind::Part ? ar.leaf : naming::splitPath(ref).leaf);
        if (!parsed) return std::nullopt;
        const bool vertex = parsed->kind == naming::EntityKind::Vertex;
        if (vertex != (at.kind == "point") || (!vertex && parsed->kind != naming::EntityKind::Face)) return std::nullopt;
        if (!vertex) {
            const auto f = resolveFace(ref);
            if (!f) return std::nullopt;
            const auto kd = f->surface.kind;
            if (at.kind == "axis" && kd != kernel::SurfaceInfo::Kind::Cylinder && kd != kernel::SurfaceInfo::Kind::Cone) return std::nullopt;
            if (at.kind == "plane" && kd != kernel::SurfaceInfo::Kind::Plane) return std::nullopt;
        }
        auto p = regen::worldMatePrimitive(self().k_, *a, ref);
        if (!p) return std::nullopt;
        const bool ok = at.kind == "axis" ? p->kind == Prim::Kind::Axis : at.kind == "plane" ? p->kind == Prim::Kind::Plane : p->kind == Prim::Kind::Point;
        return ok ? p : std::nullopt;
    };
    const library::Attachment* diaAt = nullptr;
    std::optional<double> placeDiameter;
    for (const auto& at : atts)
        if (!at.diameter.empty() && !diaAt) diaAt = &at;
    if (diaAt)
        if (auto it = targets.find(diaAt->name); it != targets.end() && !it->second.empty()) {
            const auto f = resolveFace(it->second);
            if (!f || f->surface.kind != kernel::SurfaceInfo::Kind::Cylinder) return placeError(*diaAt, it->second, "API_ATTACH_TARGET");
            placeDiameter = 2 * f->surface.radius;
            if (auto r = library::sizeForDiameter(item->package, *diaAt, row, *placeDiameter); r && *r != row) {
                row = *r;
                overrides = library::optionOverrides(item->package, row, options);
                if (!overrides) return overrides.error();
            }
        }
    std::map<std::string, std::string> nearestItem;
    if (replace.empty()) {
        std::map<std::string, std::string> chosenItems = options;
        for (const auto& at : atts) {
            const auto& keys = item->package.description.keyVariables;
            if (!at.matchDiameter || chosenItems.count(at.diameterKey) || std::find(keys.begin(), keys.end(), at.diameterKey) != keys.end()) continue;
            const auto it = targets.find(at.name);
            if (it == targets.end() || it->second.empty()) continue;
            const auto f = resolveFace(it->second);
            if (!f || f->surface.kind != kernel::SurfaceInfo::Kind::Cylinder) continue;
            const auto o = library::optionForDiameter(item->package, row, at.diameterKey, 2 * f->surface.radius, SEAT_DIAMETER_TOL);
            if (!o) continue;
            if (o->nearest) nearestItem[at.diameterKey] = o->value;
            else chosenItems[at.diameterKey] = o->value;
        }
        if (chosenItems.size() != options.size()) {
            overrides = library::optionOverrides(item->package, row, chosenItems);
            if (!overrides) return overrides.error();
        }
    }
    doc::LibraryPart lp = library::embed(item->package);
    self().fillLibraryTitles(lp);
    if (!standard.empty() && &lp.ruleFor(standard) == &lp.designation)
        return Error("API_INVALID_ARGUMENT").with("name", std::string("standard"));
    if (!doc::libraryStandardFits(lp, standard, row)) return Error("API_INVALID_ARGUMENT").with("name", std::string("standard"));
    doc::Document pd = *lp.document;
    for (auto& vt : pd.variantTables())
        if (vt.id == lp.sizesTable) vt.active = row;
    std::optional<doc::InstanceOverride> diaOverride;
    if (placeDiameter)
        for (auto& v : pd.variables())
            if (v.name == diaAt->diameter) {
                v.expr = fixedTrimmed(*placeDiameter, 6) + " mm";
                diaOverride = doc::InstanceOverride{v.id, v.expr};
            }
    pd.activeElement() = item->package.element;
    regen::Rebuild gen(self().k_);
    const auto pr = gen.regenerate(pd, 0, nullptr, false);
    const bool asmElement = pd.active().isAssembly();
    auto elementPrim = [&](const library::Attachment& at) -> std::optional<Prim> {
        std::optional<Prim> p;
        if (at.ref == "origin") {
            p = Prim{Prim::Kind::Point, Vec3::Zero(), Vec3::UnitZ(), 0};
        } else if (at.ref.rfind("plane:", 0) == 0) {
            if (const auto pl = sketch::datumPlane(at.ref)) p = Prim{Prim::Kind::Plane, pl->origin, pl->normal.normalized(), 0};
        } else if (at.ref == "axis:x" || at.ref == "axis:y" || at.ref == "axis:z") {
            p = Prim{Prim::Kind::Axis, Vec3::Zero(), sketch::datumAxis(at.ref).value_or(Vec3::UnitZ()), 0};
        } else if (asmElement) {
            if (pr && pr->assembly) p = regen::worldMatePrimitive(self().k_, *pr->assembly, at.ref);
            if (!p && pr && pr->assembly) {
                const regen::AssemblyRef ar = regen::parseAssemblyRef(*pr->assembly, at.ref);
                if (ar.kind == regen::AssemblyRef::Kind::Part && ar.entry && ar.entry->state && !ar.entry->frame.empty())
                    if (auto q = regen::partPrimitive(self().k_, *ar.entry->state, ar.leaf)) p = regen::movedPrimitive(*q, ar.entry->world);
            }
        } else if (pr && pr->final) {
            p = regen::partPrimitive(self().k_, *pr->final, at.ref);
            if (!p)
                if (auto it = pr->final->axes.find(at.ref); it != pr->final->axes.end()) p = Prim{Prim::Kind::Axis, it->second.point, it->second.dir.normalized(), 0};
            if (!p)
                if (auto it = pr->final->planes.find(at.ref); it != pr->final->planes.end())
                    p = Prim{Prim::Kind::Plane, it->second.origin, it->second.normal.normalized(), 0};
        }
        if (!p) return std::nullopt;
        if (at.flip) p->w = -p->w;
        const bool ok = at.kind == "axis" ? p->kind == Prim::Kind::Axis : at.kind == "plane" ? p->kind == Prim::Kind::Plane : p->kind == Prim::Kind::Point;
        return ok ? p : std::nullopt;
    };
    struct Use {
        const library::Attachment* at;
        std::string ref;
        Prim world, local;
    };
    std::vector<Use> uses;
    const library::Attachment* firstAxis = nullptr;
    for (const auto& at : atts)
        if (at.kind == "axis" && !firstAxis) firstAxis = &at;
    for (const auto& at : atts) {
        std::string ref;
        if (auto it = targets.find(at.name); it != targets.end() && !it->second.empty()) {
            ref = it->second;
            if (!targetPrim(at, ref)) return placeError(at, ref, "API_ATTACH_TARGET");
        } else if (at.autoRule == "shoulder" && firstAxis) {
            const auto jt = targets.find(firstAxis->name);
            if (jt == targets.end()) continue;
            const auto j = resolveFace(jt->second);
            if (!j || j->surface.kind != kernel::SurfaceInfo::Kind::Cylinder) continue;
            const double r = j->surface.radius;
            const Vec3 axis = j->surface.dir.normalized();
            const regen::PartState& shaft = *j->entry->state;
            const Vec3 u = perpendicularTo(axis);
            const double delta = std::max(SEAT_PROBE_MIN, SEAT_PROBE_REL * r);
            std::set<int> seen;
            std::vector<int> found;
            for (const auto& e : shaft.names.edges) {
                const int other = e.f1 == j->index ? e.f2 : e.f2 == j->index ? e.f1 : -1;
                if (other < 0 || other == j->index || !seen.insert(other).second) continue;
                const auto& fe = shaft.names.faces.at(size_t(other));
                const kernel::Shape& body = shaft.bodies.at(size_t(fe.body)).shape;
                const auto si = kernel::geometry(self().k_).faceSurface(body, fe.face);
                if (si.kind != kernel::SurfaceInfo::Kind::Plane || si.dir.normalized().cross(axis).norm() > SEAT_PERP_TOL) continue;
                const Vec3 n = si.dir.normalized();
                const Point3 o = j->surface.point + axis * ((si.point - j->surface.point).dot(n) / axis.dot(n));
                if (kernel::geometry(self().k_).distanceToFace(body, fe.face, o + (r + delta) * u) <= SEAT_FACE_TOL) found.push_back(other);
            }
            if (found.empty()) return Error("API_SEAT_NO_SHOULDER").with("ref", jt->second);
            if (found.size() > 1) return Error("API_SEAT_SHOULDER_AMBIGUOUS").with("ref", jt->second);
            ref = j->entry->path + "/" + shaft.names.faces.at(size_t(found.front())).full;
            if (!targetPrim(at, ref)) return placeError(at, ref, "API_ATTACH_TARGET");
        } else if (!at.optional && !freeReplace) {
            return placeError(at, std::string(), "API_ATTACH_MISSING").with("name", at.name);
        } else {
            continue;
        }
        const auto lp0 = elementPrim(at);
        if (!lp0) return seat ? Error("API_SEAT_PART").with("name", title) : Error("API_ATTACH_PART").with("name", at.name).with("title", title);
        uses.push_back({&at, ref, *targetPrim(at, ref), *lp0});
    }
    std::vector<Use> cutOnly;
    for (auto it = uses.begin(); it != uses.end();)
        if (it->at->cutOnly()) {
            cutOnly.push_back(*it);
            it = uses.erase(it);
        } else {
            ++it;
        }
    if (uses.empty() && !atts.empty() && !freeReplace) {
        const auto first = std::find_if(atts.begin(), atts.end(), [](const library::Attachment& x) { return !x.cutOnly(); });
        const library::Attachment& at = first != atts.end() ? *first : atts.front();
        return placeError(at, std::string(), "API_ATTACH_MISSING").with("name", at.name);
    }
    for (size_t i = 0; i < uses.size(); ++i)
        for (size_t j = i + 1; j < uses.size(); ++j) {
            if (uses[i].at->kind == "point" || uses[j].at->kind == "point") continue;
            const double ce = std::abs(uses[i].local.w.normalized().dot(uses[j].local.w.normalized()));
            const double cw = std::abs(uses[i].world.w.normalized().dot(uses[j].world.w.normalized()));
            if (std::abs(ce - cw) > SEAT_PERP_TOL) return placeError(*uses[j].at, uses[j].ref, "API_ATTACH_GEOMETRY");
        }
    std::map<std::string, std::string> chosen;
    for (const auto& o : *overrides) chosen[o.variable] = o.expr;
    const expr::VariableTable rowVars = library::rowVariables(item->package, row, chosen);
    for (const auto& u : uses) {
        if (!u.at->matchDiameter) continue;
        const expr::VariableEntry* e = rowVars.find(u.at->diameterKey);
        const double bore = e && e->value.ok() ? e->value->value : 0;
        if (std::abs(bore - 2 * u.world.r) > SEAT_DIAMETER_TOL * std::max(1.0, 2 * u.world.r)) {
            Error err = Error("API_SEAT_DIAMETER").with("bore", bore).with("journal", 2 * u.world.r);
            if (const auto n = nearestItem.find(u.at->diameterKey); n != nearestItem.end()) err.with("nearest", n->second);
            return err;
        }
    }
    if (diaAt && placeDiameter)
        if (const auto j = resolveFace(targets[diaAt->name]))
            for (auto& u : uses)
                if (!u.at->offset.empty() && u.at->kind == "plane") {
                    const auto& fe = j->entry->state->names.faces.at(size_t(j->index));
                    const Point3 c = j->entry->world.apply(kernel::measure(self().k_).faceCentroid(j->entry->state->bodies.at(size_t(fe.body)).shape, fe.face));
                    if ((c - u.world.p).dot(u.world.w) > 0) u.world.w = -u.world.w;
                }
    std::vector<AttachPair> pairs;
    auto heldPlace = [&](const std::string& ref) {
        if (!a) return true;
        const regen::AssemblyRef ar = regen::parseAssemblyRef(*a, ref);
        if (ar.path.empty()) return true;
        const std::string top = ar.path.substr(0, ar.path.find('/'));
        for (const auto& in : self().doc().active().instances())
            if (in.id() == top) return in.fixed();
        return true;
    };
    for (const auto& u : uses) pairs.push_back({u.at->kind, u.local.p, u.local.w, u.world.p, u.world.w, heldPlace(u.ref)});
    const regen::Motion3 M = uses.empty() ? regen::Motion3{} : attachmentPlacement(pairs);
    if (const auto k = attachmentMisfit(pairs, M.R)) return placeError(*uses[*k].at, uses[*k].ref, "API_ATTACH_GEOMETRY");
    self().syncAssemblyPositions();
    doc::Document nd = self().doc();
    if (!nd.libraryPart(lp.id)) nd.libraryParts().push_back(lp);
    const doc::Document& copy = *nd.libraryPart(lp.id)->document;
    std::string id;
    if (!replace.empty()) {
        std::set<std::string> drop;
        for (const auto& [name, mp] : oldMates) drop.insert(mp.first);
        auto& ms = nd.active().mates();
        ms.erase(std::remove_if(ms.begin(), ms.end(), [&](const doc::Mate& m) { return drop.count(m.id()) > 0; }), ms.end());
        for (auto& in : nd.active().instances()) {
            if (in.id() != replace) continue;
            in.refFile() = doc::libraryRef(lp.id);
            in.refElement() = item->package.element;
            in.variantRows() = {{nd.libraryPart(lp.id)->sizesTable, row}};
            in.overrides().clear();
            in.form().clear();
            in.flexible() = copy.elementIndex(in.refElement()) >= 0 && copy.elements()[size_t(copy.elementIndex(in.refElement()))].isAssembly();
            if (diaOverride) in.overrides().push_back(*diaOverride);
            in.followCuts() = true;
            in.cutPlaces().clear();
            for (const auto& u : cutOnly) in.cutPlaces()[u.at->name] = u.ref;
            if (!standard.empty()) in.libraryStandard() = standard;
            else if (&lp.ruleFor(in.libraryStandard()) == &lp.designation) in.libraryStandard().clear();
            if (!doc::libraryStandardFits(lp, in.libraryStandard(), row)) in.libraryStandard().clear();
            if (!uses.empty() && !in.fixed()) {
                const Placement pl = placementOf(M);
                in.position() = pl.position;
                in.rotation() = pl.rotation;
            }
        }
        id = replace;
    } else {
        doc::Instance in;
        in.id() = doc::allocate(nd, doc::IdKind::Instance);
        in.refFile() = doc::libraryRef(lp.id);
        in.refElement() = item->package.element;
        in.variantRows() = {{nd.libraryPart(lp.id)->sizesTable, row}};
        in.libraryStandard() = standard;
        in.overrides() = *overrides;
        if (diaOverride) in.overrides().push_back(*diaOverride);
        in.followCuts() = true;
        in.flexible() = copy.elementIndex(in.refElement()) >= 0 && copy.elements()[size_t(copy.elementIndex(in.refElement()))].isAssembly();
        for (const auto& u : cutOnly) in.cutPlaces()[u.at->name] = u.ref;
        self().placeNewInstance(nd.active(), in, self().libraryText(copy.elements()[size_t(copy.elementIndex(in.refElement()))].name()), std::nullopt);
        if (!nd.active().instances().empty()) {
            const Placement pl = placementOf(M);
            in.position() = pl.position;
            in.rotation() = pl.rotation;
        }
        id = in.id();
        nd.active().instances().push_back(in);
    }
    for (const auto& u : uses) {
        doc::Mate m;
        m.id() = doc::allocate(nd, doc::IdKind::Mate);
        m.type() = u.at->mateType();
        m.refs() = {u.ref, id + "/" + u.at->ref};
        std::set<std::string> taken;
        for (const auto& x : nd.active().mates()) taken.insert(x.name());
        for (int n = 1;; ++n)
            if (!taken.count(mateBaseName(m.type()) + std::to_string(n))) {
                m.name() = mateBaseName(m.type()) + std::to_string(n);
                break;
            }
        nd.active().mates().push_back(m);
    }
    const std::string asmId = nd.active().id();
    if (!replace.empty()) eraseLibraryCuts(nd, asmId, id);
    regen::Motion3 Mi = M;
    std::string instName;
    for (const auto& in : nd.active().instances())
        if (in.id() == id) {
            Mi = regen::motionOf(in.position(), in.rotation());
            instName = in.name();
        }
    uses.insert(uses.end(), cutOnly.begin(), cutOnly.end());
    for (const auto& c : item->package.description.cuts) {
        const auto u = std::find_if(uses.begin(), uses.end(), [&](const Use& x) { return x.at->name == c.attachment; });
        if (u == uses.end()) continue;
        const naming::PathName pn = naming::splitPath(u->ref);
        const auto* e = a ? a->find(pn.path) : nullptr;
        if (!e || !e->state || !e->file.empty() || !e->connection.empty() || !e->pattern.empty()) continue;
        const int ei = nd.elementIndex(e->element);
        if (ei < 0 || nd.elements()[size_t(ei)].isAssembly()) continue;
        regen::Motion3 Mt = Mi;
        if (c.atPlace) {
            const auto moved = u->world.kind == Prim::Kind::Plane ? atPlaceMotion(Mi, u->world.p, u->world.w) : std::nullopt;
            if (!moved) return Error("API_ATTACH_CUT").with("name", c.name).with("detail", std::string("place"));
            Mt = *moved;
        }
        auto defs = libraryCutDefs(item->package, c, row, regen::inverse(e->world) * Mt);
        if (!defs) return defs.error();
        for (Json& def : *defs) {
            Json full = Json::object();
            full["owner"] = Json{{"assembly", asmId}, {"connection", id}, {"name", instName}, {"library", true}, {"follow", true}};
            full["source"] = e->path;
            full["output"] = c.name;
            full["title"] = c.title;
            for (auto& [k, v] : def.items()) full[k] = v;
            def = std::move(full);
            auto nf = std::make_shared<doc::Feature>();
            nf->id() = doc::allocate(nd, doc::IdKind::Feature);
            nf->type() = doc::FeatureType::ConnectionCut;
            nf->name() = self().libraryText(c.title) + " (" + instName + ")";
            nf->suppressed() = false;
            doc::PatternData pdata;
            pdata.def() = std::move(def);
            nf->data() = std::move(pdata);
            insertAtRollback(nd.elements()[size_t(ei)], nf);
        }
    }
    const char* undoKey = !replace.empty() ? "undo.replaceLibraryPart" : seat ? "undo.seatLibraryPart" : "undo.attachLibraryPart";
    if (auto s = self().commit(std::move(nd), undoKey, {}, id); !s) return s.error();
    return id;
}

Status AssemblyApi::deleteMate(const std::string& id) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    self().syncAssemblyPositions();
    doc::Document nd = self().doc();
    auto& ms = nd.active().mates();
    const auto n = ms.size();
    std::erase_if(ms, [&](const doc::Mate& x) { return x.id() == id; });
    if (ms.size() == n) return notFound(id);
    for (auto& x : nd.active().explodedViews()) {
        std::erase(x.suppressedMates(), id);
        if (x.knownMates()) std::erase(*x.knownMates(), id);
    }
    return self().commit(std::move(nd), "undo.deleteMate", {}, id);
}

Status AssemblyApi::renameMate(const std::string& id, const std::string& name) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    doc::Document nd = self().doc();
    doc::Mate* m = findMate(nd.active(), id);
    if (!m) return notFound(id);
    const auto n = checkedObjectName(name);
    if (!n) return n.error();
    m->name() = *n;
    return self().commit(std::move(nd), "undo.renameMate", {}, id);
}

Status AssemblyApi::setMateSuppressed(const std::string& id, bool suppressed) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    self().syncAssemblyPositions();
    doc::Document nd = self().doc();
    doc::Mate* m = findMate(nd.active(), id);
    if (!m) return notFound(id);
    if (nd.active().explodedActive()) {
        auto& sm = nd.active().explodedView()->suppressedMates();
        std::erase(sm, id);
        if (suppressed) {
            sm.push_back(id);
            std::map<std::string, size_t> order;
            for (size_t i = 0; i < nd.active().mates().size(); ++i) order[nd.active().mates()[i].id()] = i;
            std::stable_sort(sm.begin(), sm.end(), [&](const std::string& x, const std::string& y) { return order[x] < order[y]; });
        }
    } else {
        m->suppressed() = suppressed;
    }
    return self().commit(std::move(nd), "undo.mateSuppressed", {}, id);
}

Status AssemblyApi::moveInstances(const std::map<std::string, Placement>& positions) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    self().syncAssemblyPositions();
    doc::Document nd = self().doc();
    const auto a = self().assembly();
    auto newWorld = [&](const std::string& q) {
        const regen::Motion3 old = a->find(q)->world;
        for (std::string p = q;;) {
            if (auto it = positions.find(p); it != positions.end())
                if (const auto* pe = a->find(p)) return self().motionOf(it->second) * (regen::inverse(pe->world) * old);
            const size_t sl = p.rfind('/');
            if (sl == std::string::npos) return old;
            p.resize(sl);
        }
    };
    for (const auto& [id, p] : positions) {
        if (const auto* ce = a ? a->find(id) : nullptr; ce && !ce->connection.empty()) {
            if (!nd.active().explodedActive()) return notFound(id);
            setExplodedPlacement(nd, id, p.position, p.rotation);
            continue;
        }
        if (const auto* pe = a ? a->find(id) : nullptr; pe && !pe->pattern.empty() &&
                                                                  id.compare(0, pe->pattern.size() + 1, pe->pattern + "/") == 0 &&
                                                                  id.find('/', pe->pattern.size() + 1) == std::string::npos) {
            if (!nd.active().explodedActive()) return notFound(id);
            setExplodedPlacement(nd, id, p.position, p.rotation);
            continue;
        }
        if (const size_t sl = id.find('/'); sl != std::string::npos) {
            doc::Instance* in = findInstance(nd.active(), id.substr(0, sl));
            if (!in || !a || !a->find(id)) return notFound(id);
            if (nd.active().explodedActive()) return Error("API_EXPLODED_NESTED").with("id", id);
            const std::string parent = id.substr(0, id.rfind('/'));
            const Placement rel = placementOf(regen::inverse(newWorld(parent)) * newWorld(id));
            const Placement cur = placementOf(regen::inverse(a->find(parent)->world) * a->find(id)->world);
            const doc::Instance::FormPlacement f{id.substr(sl + 1), rel.position, rel.rotation};
            const bool had = std::any_of(in->form().begin(), in->form().end(), [&](const auto& x) { return x.path == f.path; });
            if (!had && samePlacement(rel.position, rel.rotation, cur.position, cur.rotation)) continue;
            auto it = std::find_if(in->form().begin(), in->form().end(), [&](const auto& x) { return x.path == f.path; });
            if (it != in->form().end()) *it = f;
            else in->form().push_back(f);
            continue;
        }
        doc::Instance* in = findInstance(nd.active(), id);
        if (!in) return notFound(id);
        if (in->fixed()) continue;
        if (nd.active().explodedActive()) {
            setExplodedPlacement(nd, id, p.position, p.rotation);
            continue;
        }
        in->position() = p.position;
        in->rotation() = p.rotation;
    }
    return self().commit(std::move(nd), "undo.moveInstance", {}, positions.empty() ? std::string() : positions.begin()->first);
}

Result<std::map<std::string, Placement>> AssemblyApi::previewInstanceDrag(const std::string& id, const Placement& to,
                                                                               const std::map<std::string, Placement>* from) {
    auto a = self().assembly();
    if (!a) return Error("API_STATE_UNAVAILABLE");
    if (!a->find(id)) return notFound(id);
    regen::AssemblyState st = *a;
    if (from) startFromPreview(st, *from);
    const auto vars = regen::documentVariables(self().doc(), &self().links_, self().selfPath());
    const doc::Element el = explodedPreviewElement(self().doc().active(), *a);
    regen::MateSolveOptions o;
    o.translationOnly = self().doc().active().explodedActive();
    if (a->find(id)->flex) o.rigid.insert(id);
    regen::Motion3 dm = regen::motionOf(to.position, to.rotation);
    if (o.translationOnly) dm.R = a->find(id)->world.R;
    const bool twoPass = regen::solvePreviewMates(self().k_, el, vars, regen::documentUnits(self().doc()), st, std::make_pair(id, dm), o);
    std::map<std::string, Placement> out;
    bool dragInSystem = false;
    for (const auto& e : st.instances)
        if (twoPass && !e.pattern.empty()) {
            out[e.path] = placementOf(e.world);
        } else if (e.depth == 0 || e.freeDof >= 0) {
            out[e.path] = placementOf(e.world);
            dragInSystem = dragInSystem || (e.path == id && e.freeDof >= 0);
        }
    if (!dragInSystem) {
        out[id] = o.translationOnly ? placementOf(dm) : to;
        for (auto it = out.begin(); it != out.end();) it = it->first.rfind(id + "/", 0) == 0 ? out.erase(it) : std::next(it);
    }
    if (a->exploded) dropFollowers(out, *a, id);
    return out;
}

Result<std::map<std::string, Placement>> AssemblyApi::previewInstancePull(const std::string& id, const Vec3& grab, const Vec3& target,
                                                                               const std::map<std::string, Placement>* from) {
    auto a = self().assembly();
    if (!a) return Error("API_STATE_UNAVAILABLE");
    const auto* e0 = a->find(id);
    if (e0 && !e0->connection.empty() && a->exploded && self().doc().active().explodedActive()) {
        regen::Motion3 m = e0->world;
        m.t += target - m.apply(grab);
        return std::map<std::string, Placement>{{id, placementOf(m)}};
    }
    if (!e0 || (e0->depth != 0 && (regen::mateUnitOf(*a, id) != id || e0->freeDof < 0))) return notFound(id);
    if (e0->depth != 0 && self().doc().active().explodedActive()) return Error("API_EXPLODED_NESTED").with("id", id);
    regen::AssemblyState st = *a;
    if (from) startFromPreview(st, *from);
    const auto vars = regen::documentVariables(self().doc(), &self().links_, self().selfPath());
    const bool exploded = self().doc().active().explodedActive();
    const doc::Element el = explodedPreviewElement(self().doc().active(), *a);
    regen::MateSolveOptions o;
    o.translationOnly = exploded;
    o.pull = regen::MatePull{id, grab, target};
    if (e0->flex) o.rigid.insert(id);
    const bool twoPass = regen::solvePreviewMates(self().k_, el, vars, regen::documentUnits(self().doc()), st, std::nullopt, o);
    std::map<std::string, Placement> out;
    bool inSystem = false;
    for (const auto& e : st.instances)
        if (twoPass && !e.pattern.empty()) {
            out[e.path] = placementOf(e.world);
        } else if (e.depth == 0 || e.freeDof >= 0) {
            out[e.path] = placementOf(e.world);
            inSystem = inSystem || (e.path == id && e.freeDof >= 0);
        }
    if (!inSystem && !e0->fixed) {
        regen::Motion3 m = e0->world;
        m.t += target - m.apply(grab);
        out[id] = placementOf(m);
        for (auto it = out.begin(); it != out.end();) it = it->first.rfind(id + "/", 0) == 0 ? out.erase(it) : std::next(it);
    }
    if (a->exploded) dropFollowers(out, *a, id);
    return out;
}

Result<MatePreview> AssemblyApi::previewMate(const Json& def, const std::optional<std::string>& editing) {
    if (auto s = self().requireAssembly(); !s) return s.error();
    auto a = self().assembly();
    if (!a) return Error("API_STATE_UNAVAILABLE");
    doc::Element el = self().doc().active();
    doc::Mate* m = nullptr;
    if (editing) {
        for (auto& x : el.mates())
            if (x.id() == *editing) m = &x;
        if (!m) return notFound(*editing);
    }
    Json full = def;
    if (m) {
        auto merged = mergedMateDefinition(*m, def);
        if (!merged) return merged.error();
        full = *merged;
    }
    if (auto s = self().checkMateDefinition(full); !s) return s.error();
    if (auto s = self().checkMateBodies(full); !s) return s.error();
    doc::Mate nm = m ? *m : doc::Mate{};
    const bool keepRelative = m && m->type() == "lock" && full["type"] == "lock" && !def.contains("refs");
    const bool keepAngles = m && (m->type() == "gear" || m->type() == "screw") && full["type"] == m->type() && !def.contains("refs") && m->angles();
    if (auto s = self().fillMate(nm, full); !s) return s.error();
    if (keepRelative) nm.relative() = m->relative();
    if (keepAngles) nm.angles() = m->angles();
    if (m) self().keepMateSettings(*m, nm);
    nm.suppressed() = false;
    if (m) {
        *m = nm;
    } else {
        nm.id() = "preview";
        el.mates().push_back(nm);
    }
    const std::string mid = nm.id();
    regen::AssemblyState st = *a;
    const regen::MateOptions nmo{nm.nonParallel(), nm.contact() == "point"};
    const std::array<std::string, 2> pair = regen::mateSidePair(nm.type(), nm.refs());
    if (def.value("flip", false) && regen::mateSideKind(self().k_, st, nm.type(), pair, nm.refModes(), nmo) == regen::MateSideKind::Side) {
        nm.side() = -nm.side().value_or(regen::mateCurrentSide(self().k_, st, nm.type(), pair, nm.refModes(), nmo).value_or(1));
        for (auto& x : el.mates())
            if (x.id() == nm.id()) x.side() = nm.side();
    } else if (def.value("flip", false) && nm.type() != "gear") {
        const auto t = regen::mateTurn(self().k_, st, nm.type(), pair, nm.refModes());
        if (!t) return invalidDefinition("flip", "/flip");
        self().turnedMate(nm);
        for (auto& x : el.mates())
            if (x.id() == nm.id()) x = nm;
        const regen::Motion3 d = t->second * regen::inverse(st.find(t->first)->world);
        for (auto& e : st.instances)
            if (e.path == t->first || e.path.rfind(t->first + "/", 0) == 0) e.world = d * e.world;
    }
    const auto vars = regen::documentVariables(self().doc(), &self().links_, self().selfPath());
    const bool exploded = el.explodedActive();
    regen::MateSolveOptions o;
    o.translationOnly = exploded;
    const bool twoPass = regen::solvePreviewMates(self().k_, explodedPreviewElement(el, *a), vars, regen::documentUnits(self().doc()), st, std::nullopt, o);
    MatePreview out;
    for (const auto& e : st.instances)
        if (twoPass && !e.pattern.empty()) {
            out.placements[e.path] = placementOf(e.world);
        } else if (e.depth == 0 || e.freeDof >= 0) {
            out.placements[e.path] = placementOf(e.world);
            out.freeDof[e.path] = e.fixed ? 0 : e.freeDof;
        }
    for (const auto& ms : st.mates)
        if (ms.id == mid) out.error = ms.error, out.warning = ms.warning;
    if (!out.error) {
        auto ua = regen::mateRefUnit(self().k_, *a, pair[0]), ub = regen::mateRefUnit(self().k_, *a, pair[1]);
        if (twoPass) {
            const auto still = regen::patternStillBodies(el, st);
            if (ua && still.count(*ua)) ua = std::string();
            if (ub && still.count(*ub)) ub = std::string();
        }
        const std::string unit = !ua || !ub || *ua == *ub ? std::string() : !ub->empty() ? *ub : *ua;
        if (!unit.empty() && st.find(unit)) {
            auto dofWith = [&](const std::vector<doc::Mate>& mates) {
                doc::Element one = el;
                one.mates() = mates;
                regen::AssemblyState s1 = st;
                for (auto& e : s1.instances)
                    if (e.depth == 0 || e.freeDof >= 0) e.fixed = e.path != unit;
                for (auto& e : s1.instances)
                    if (e.path == unit) e.freeDof = -1;
                regen::solveMates(self().k_, explodedPreviewElement(one, *a), vars, regen::documentUnits(self().doc()), s1, std::nullopt, nullptr, o);
                const auto* fe = s1.find(unit);
                return fe ? fe->freeDof : -2;
            };
            doc::Mate only = nm;
            only.suppressed() = false;
            const int f0 = dofWith({}), f1 = dofWith({only});
            if (f1 >= 0 && f0 >= -1) out.removedDof = (f0 < 0 ? 6 : f0) - f1;
        }
    }
    return out;
}

std::optional<kernel::SurfaceInfo::Kind> AssemblyApi::assemblyFaceKind(const std::string& ref) const {
    const auto si = assemblyFaceSurface(ref);
    if (!si) return std::nullopt;
    return si->kind;
}

std::optional<kernel::SurfaceInfo> AssemblyApi::assemblyFaceSurface(const std::string& ref) const {
    auto a = self().assembly();
    if (!a) return std::nullopt;
    const regen::AssemblyRef r = regen::parseAssemblyRef(*a, ref);
    if (r.kind != regen::AssemblyRef::Kind::Part || r.construction) return std::nullopt;
    const regen::InstanceEntry* e = r.entry;
    const auto rr = naming::resolve(r.leaf, naming::EntityKind::Face, e->state->names);
    if (rr.error || rr.entities.size() != 1) return std::nullopt;
    const auto& fe = e->state->names.faces.at(size_t(rr.entities.front().index));
    return kernel::geometry(self().k_).faceSurface(e->state->bodies.at(size_t(fe.body)).shape, fe.face);
}

Result<std::vector<std::string>> AssemblyApi::holeAxisFaces(const std::string& ref, const std::string& preferFace, bool sameHoles) const {
    auto a = self().assembly();
    if (!a) return notAssembly(self().doc().active().id());
    auto prim = regen::worldMatePrimitive(self().k_, *a, ref);
    const auto noHole = Error("SOL_AXIS_NO_HOLE").with("name", ref);
    if (const size_t colon = ref.find(':'); !prim && colon != std::string::npos && ref.find('/') == std::string::npos)
        if (const auto v = self().assemblyVirtual())
            if (const auto sk = v->sketches.find(ref.substr(0, colon)); sk != v->sketches.end()) {
                const Plane& fr = sk->second.frame;
                const auto& P = sk->second.result.state.points;
                std::string pid = ref.substr(colon + 1);
                bool circle = false;
                if (const auto f = self().doc().active().find(sk->first); f && f->sketchData())
                    if (const auto* en = f->sketchData()->findEntity(pid);
                        en && (en->type == sketch::EntityType::Circle || en->type == sketch::EntityType::Arc))
                        pid = en->center, circle = true;
                if (const auto it = P.find(pid); it != P.end())
                    prim = regen::MatePrimitive{circle ? regen::MatePrimitive::Kind::Axis : regen::MatePrimitive::Kind::Point,
                                                fr.toWorld(it->second), fr.normal.normalized(), 0};
            }
    if (!prim || prim->kind == regen::MatePrimitive::Kind::Plane) return noHole;
    const bool byPoint = prim->kind == regen::MatePrimitive::Kind::Point;
    const Vec3 p = prim->p, w = prim->w.normalized();
    const std::string preferPath = preferFace.empty() ? std::string() : naming::splitPath(preferFace).path;
    struct Cyl {
        std::string ref, path;
        Vec3 p, w;
        double r = 0;
        bool convex = true;
    };
    std::vector<Cyl> all;
    for (const auto& e : a->instances) {
        if (!e.state || e.suppressed || e.hidden || !e.connection.empty()) continue;
        for (const auto& fe : e.state->names.faces) {
            const auto si = kernel::geometry(self().k_).faceSurface(e.state->bodies.at(size_t(fe.body)).shape, fe.face);
            if (si.kind != kernel::SurfaceInfo::Kind::Cylinder) continue;
            all.push_back({e.path + "/" + fe.full, e.path, e.world.apply(si.point), e.world.applyDir(si.dir).normalized(), si.radius, si.convex});
        }
    }
    auto parallel = [](const Vec3& u, const Vec3& v) { return u.cross(v).norm() <= regen::HOLE_AXIS_ANGLE_TOL; };
    auto coaxial = [&](const Cyl& c, const Vec3& q, const Vec3& d) { return parallel(c.w, d) && (c.p - q).cross(d).norm() <= regen::HOLE_AXIS_TOL; };
    const Cyl* main = nullptr;
    for (const auto& c : all)
        if (c.ref == ref) main = &c;
    if (!main) {
        std::vector<const Cyl*> co;
        for (const auto& c : all)
            if (byPoint ? (p - c.p).cross(c.w).norm() <= regen::HOLE_AXIS_TOL : coaxial(c, p, w)) co.push_back(&c);
        if (co.empty()) return noHole;
        std::sort(co.begin(), co.end(), [&](const Cyl* x, const Cyl* y) {
            return std::make_tuple(x->path != preferPath, x->convex, x->r, x->ref) < std::make_tuple(y->path != preferPath, y->convex, y->r, y->ref);
        });
        main = co.front();
    }
    std::vector<std::string> out{main->ref};
    if (!sameHoles) return out;
    std::vector<const Cyl*> same;
    for (const auto& c : all)
        if (&c != main && c.path == main->path && c.convex == main->convex && std::abs(c.r - main->r) <= regen::HOLE_AXIS_TOL && parallel(c.w, main->w))
            same.push_back(&c);
    std::sort(same.begin(), same.end(), [](const Cyl* x, const Cyl* y) { return x->ref < y->ref; });
    std::vector<const Cyl*> taken{main};
    for (const Cyl* c : same) {
        bool dup = false;
        for (const Cyl* t : taken) dup = dup || coaxial(*c, t->p, t->w);
        if (dup) continue;
        taken.push_back(c);
        out.push_back(c->ref);
    }
    return out;
}

Result<std::string> AssemblyApi::planeFace(const std::string& ref) const {
    auto a = self().assembly();
    if (!a) return notAssembly(self().doc().active().id());
    const auto noFace = Error("SOL_PLANE_NO_FACE").with("name", ref);
    if (const auto si = assemblyFaceSurface(ref)) return si->kind == kernel::SurfaceInfo::Kind::Plane ? Result<std::string>(ref) : Result<std::string>(noFace);
    const auto prim = regen::worldMatePrimitive(self().k_, *a, ref);
    if (!prim || prim->kind != regen::MatePrimitive::Kind::Plane) return noFace;
    const Vec3 p = prim->p, w = prim->w.normalized();
    std::vector<std::string> in;
    for (const auto& e : a->instances) {
        if (!e.state || e.suppressed || e.hidden || !e.connection.empty()) continue;
        for (const auto& fe : e.state->names.faces) {
            const auto si = kernel::geometry(self().k_).faceSurface(e.state->bodies.at(size_t(fe.body)).shape, fe.face);
            if (si.kind != kernel::SurfaceInfo::Kind::Plane) continue;
            const Vec3 n = e.world.applyDir(si.dir).normalized();
            if (n.cross(w).norm() <= regen::HOLE_AXIS_ANGLE_TOL && std::abs((e.world.apply(si.point) - p).dot(w)) <= regen::HOLE_AXIS_TOL)
                in.push_back(e.path + "/" + fe.full);
        }
    }
    if (in.empty()) return noFace;
    return *std::min_element(in.begin(), in.end());
}

namespace {
inline constexpr double INTERFERENCE_MIN_VOLUME = 1e-6;
inline constexpr double INTERFERENCE_THREAD_TOL = 0.01;

struct WorldThread {
    Point3 o;
    Vec3 dir;
    double d = 0, length = 0;
    bool internal = false;
};

std::vector<kernel::Shape> threadZones(const kernel::Kernel& k, const std::vector<WorldThread>& A, const std::vector<WorldThread>& B) {
    std::vector<kernel::Shape> out;
    for (const auto& a : A)
        for (const auto& b : B) {
            if (a.internal == b.internal || std::abs(a.d - b.d) > INTERFERENCE_THREAD_TOL || std::abs(a.dir.dot(b.dir)) < 1 - 1e-6) continue;
            const Vec3 ob = b.o - a.o;
            if ((ob - ob.dot(a.dir) * a.dir).norm() > INTERFERENCE_THREAD_TOL) continue;
            const double b0 = ob.dot(a.dir), b1 = b0 + b.length * b.dir.dot(a.dir);
            const double lo = std::max(0.0, std::min(b0, b1)) - INTERFERENCE_THREAD_TOL;
            const double hi = std::min(a.length, std::max(b0, b1)) + INTERFERENCE_THREAD_TOL;
            if (hi - lo <= 2 * INTERFERENCE_THREAD_TOL) continue;
            kernel::Profile p;
            p.plane.origin = a.o + lo * a.dir;
            p.plane.normal = a.dir;
            p.plane.x = a.dir.unitOrthogonal();
            p.plane.y = a.dir.cross(p.plane.x);
            kernel::Segment3 c;
            c.id = "s1";
            c.kind = kernel::Segment3::Kind::Circle;
            c.center = p.plane.origin;
            c.radius = a.d / 2 + INTERFERENCE_THREAD_TOL;
            p.outer.segments.push_back(c);
            if (auto z = kernel::build(k).extrude(p, kernel::Extent{kernel::Extent::Kind::Blind, hi - lo, {}}, false)) out.push_back(z->shape);
        }
    return out;
}
}

Result<int> AssemblyApi::tabSlotZones(const std::string& a, const std::string& b) const {
    auto as = self().assembly();
    if (!as) return Error("API_STATE_UNAVAILABLE");
    const regen::InstanceEntry* ea = nullptr;
    const regen::InstanceEntry* eb = nullptr;
    for (const auto& e : as->instances) {
        if (e.path == a) ea = &e;
        if (e.path == b) eb = &e;
    }
    auto wallsOf = [this](const regen::InstanceEntry* e, std::vector<sheet::TabSlotWall>& out) {
        out.clear();
        if (!e || !e->state || e->suppressed || e->error || doc::isLibraryRef(e->file)) return false;
        const auto& s = *e->state;
        if (s.sheet && s.sheet->model && !s.sheet->body.empty())
            for (const auto& bd : s.bodies)
                if (bd.id == s.sheet->body && bd.shape == s.sheet->folded) {
                    out = sheet::modelWalls(*s.sheet->model);
                    return true;
                }
        for (size_t b = 0; b < s.bodies.size(); ++b) {
            auto w = sheet::solidWalls(self().k_, s.bodies[b].shape);
            if (!w) return false;
            for (auto& x : *w) {
                x.body = int(b);
                x.index = int(out.size());
                out.push_back(std::move(x));
            }
        }
        return true;
    };
    std::vector<sheet::TabSlotWall> wa, wb;
    if (!wallsOf(ea, wa) || !wallsOf(eb, wb) || (ea->element == eb->element && ea->file == eb->file)) return 0;
    auto tf = [&](const regen::InstanceEntry& e) {
        const regen::Motion3 W = assembledWorld(*as, e);
        Transform3 t = Transform3::Identity();
        t.linear() = W.R;
        t.translation() = W.t;
        return t;
    };
    return int(sheet::tabSlotJointsOf(wa, tf(*ea), wb, tf(*eb), sheet::TabSlotSpec{}, "z").size());
}

namespace {

bool interferenceMember(const regen::InstanceEntry& e) { return e.state && !e.hidden && !e.suppressed && !e.error; }

}

std::vector<std::string> AssemblyApi::interferenceMembers() const {
    std::vector<std::string> out;
    if (const auto a = self().assembly())
        for (const auto& e : a->instances)
            if (interferenceMember(e)) out.push_back(e.path);
    return out;
}

namespace {

struct AnalysisLeaf {
    const regen::InstanceEntry* e;
    std::vector<kernel::Shape> shapes;
    BBox3 box;
    std::vector<WorldThread> threads;
};

std::vector<AnalysisLeaf> analysisLeaves(const kernel::Kernel& k, const regen::AssemblyState& a) {
    std::vector<AnalysisLeaf> leaves;
    for (const auto& e : a.instances) {
        if (!interferenceMember(e)) continue;
        AnalysisLeaf l{&e, {}, {}, {}};
        l.box.setEmpty();
        const regen::Motion3 W = assembledWorld(a, e);
        for (const auto& t : e.state->threads)
            l.threads.push_back({W.apply(t.origin), W.applyDir(t.dir).normalized(), t.d, t.length, t.internal});
        for (const auto& b : e.state->bodies) {
            auto t = kernel::build(k).transform(b.shape, regen::toKernel(W));
            if (!t) continue;
            l.shapes.push_back(t->shape);
            l.box.extend(kernel::measure(k).bbox(t->shape));
        }
        leaves.push_back(std::move(l));
    }
    return leaves;
}

double boxGap(const BBox3& p, const BBox3& q) {
    if (p.isEmpty() || q.isEmpty()) return std::numeric_limits<double>::infinity();
    double g = 0;
    for (int i = 0; i < 3; ++i) g = std::max({g, p.min()[i] - q.max()[i], q.min()[i] - p.max()[i]});
    return g;
}

}

Result<std::vector<Interference>> AssemblyApi::interferences() const {
    auto a = self().currentAssembly();
    if (!a) return Error("API_STATE_UNAVAILABLE");
    const std::vector<AnalysisLeaf> leaves = analysisLeaves(self().k_, *a);
    std::vector<Interference> out;
    for (size_t i = 0; i < leaves.size(); ++i)
        for (size_t j = i + 1; j < leaves.size(); ++j) {
            if (leaves[i].box.isEmpty() || leaves[j].box.isEmpty() || !leaves[i].box.intersects(leaves[j].box)) continue;
            const auto zones = threadZones(self().k_, leaves[i].threads, leaves[j].threads);
            double v = 0;
            for (const auto& s1 : leaves[i].shapes)
                for (const auto& s2 : leaves[j].shapes)
                    if (auto r = kernel::booleans(self().k_).boolean(kernel::BoolKind::Intersect, s1, s2)) {
                        v += kernel::mass(self().k_).volume(r->shape);
                        for (const auto& z : zones)
                            if (auto in = kernel::booleans(self().k_).boolean(kernel::BoolKind::Intersect, r->shape, z)) v -= kernel::mass(self().k_).volume(in->shape);
                    }
            if (v > INTERFERENCE_MIN_VOLUME) out.push_back({leaves[i].e->path, leaves[j].e->path, v});
        }
    return out;
}

Result<std::vector<Clearance>> AssemblyApi::clearances(double gap) const {
    if (!std::isfinite(gap) || gap <= 0) return Error("API_INVALID_ARGUMENT").with("name", "gap");
    auto a = self().currentAssembly();
    if (!a) return Error("API_STATE_UNAVAILABLE");
    const std::vector<AnalysisLeaf> leaves = analysisLeaves(self().k_, *a);
    std::vector<Clearance> out;
    for (size_t i = 0; i < leaves.size(); ++i)
        for (size_t j = i + 1; j < leaves.size(); ++j) {
            if (boxGap(leaves[i].box, leaves[j].box) > gap) continue;
            if (!threadZones(self().k_, leaves[i].threads, leaves[j].threads).empty()) continue;
            kernel::ShapeDistance best;
            bool overlap = false;
            for (const auto& s1 : leaves[i].shapes) {
                for (const auto& s2 : leaves[j].shapes) {
                    const kernel::ShapeDistance d = kernel::measure(self().k_).shapeDistance(s1, {}, s2, {});
                    if (d.overlap) {
                        overlap = true;
                        break;
                    }
                    if (d.distance < best.distance) best = d;
                }
                if (overlap) break;
            }
            if (overlap || !(best.distance < gap)) continue;
            out.push_back({leaves[i].e->path, leaves[j].e->path, best.distance, best.pa, best.pb});
        }
    return out;
}

std::vector<AssemblySession::EntryMass> AssemblySession::entryMasses(const regen::AssemblyState& a) const {
    std::vector<EntryMass> out;
    for (const auto& e : a.instances) {
        if (!e.state || e.suppressed || e.error) continue;
        const Json* mat = entryMaterial(a, e);
        const regen::Motion3 W = assembledWorld(a, e);
        for (const auto& b : e.state->bodies) {
            kernel::MassProperties mp = kernel::mass(k_).massProperties(b.shape);
            mp.centroid = W.apply(mp.centroid);
            mp.inertia = W.R * mp.inertia * W.R.transpose();
            out.push_back({&e, mat, mat ? (*mat)["density"].get<double>() : 1.0, mp});
        }
    }
    return out;
}

Result<AssemblyMass> AssemblyApi::assemblyMassProperties() const {
    auto a = self().assembly();
    if (!a) return Error("API_STATE_UNAVAILABLE");
    struct Part {
        double rho;
        kernel::MassProperties mp;
    };
    std::vector<Part> parts;
    AssemblyMass out;
    std::set<const regen::InstanceEntry*> missing;
    for (const auto& em : self().entryMasses(*a)) {
        if (!em.material) missing.insert(em.entry);
        parts.push_back({em.density, em.mp});
    }
    for (const auto& e : a->instances)
        if (e.state && !e.suppressed && !e.error && e.state->bodies.empty() && !self().entryMaterial(*a, e)) missing.insert(&e);
    out.missingMaterial = int(missing.size());
    double weldKg = 0;
    bool weldKnown = true;
    for (const auto& [host, mp] : self().weldMasses(*a)) {
        const bool known = host && host->material();
        parts.push_back({known ? (*host->material())["density"].get<double>() : 1.0, mp});
        ++out.welds;
        out.weldVolume += mp.volume;
        weldKnown = weldKnown && known;
        if (known) weldKg += (*host->material())["density"].get<double>() * mp.volume * 1e-9;
    }
    if (out.welds > 0 && weldKnown) out.weldMass = weldKg;
    MassInfo& r = out.props;
    double m = 0;
    Vec3 c = Vec3::Zero();
    for (const auto& p : parts) {
        r.volume += p.mp.volume;
        r.area += p.mp.area;
        const double w = out.missingMaterial == 0 ? p.rho : 1.0;
        m += w * p.mp.volume;
        c += w * p.mp.volume * Vec3(p.mp.centroid);
    }
    if (m > 0) {
        r.centroid = Point3(c / m);
        Eigen::Matrix3d I = Eigen::Matrix3d::Zero();
        for (const auto& p : parts) {
            const double w = out.missingMaterial == 0 ? p.rho : 1.0;
            const Vec3 d = Vec3(p.mp.centroid) - Vec3(r.centroid);
            I += w * (p.mp.inertia + p.mp.volume * (d.squaredNorm() * Eigen::Matrix3d::Identity() - d * d.transpose()));
        }
        I *= 1e-9;
        Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> es(I);
        for (int i = 0; i < 3; ++i) {
            r.principalMoments[size_t(i)] = es.eigenvalues()[i];
            r.principalAxes[size_t(i)] = es.eigenvectors().col(i);
        }
    }
    if (out.missingMaterial == 0 && !parts.empty()) r.mass = m * 1e-9;
    return out;
}

namespace {

struct InstanceCut {
    const regen::InstanceEntry* entry = nullptr;
    int bodyIndex = -1;
    std::vector<doc::Section> active;
    std::string key;
};

struct InstanceMeshJob {
    std::string key;
    double chordTol = 0;
    struct Out {
        std::mutex mu;
        std::optional<Result<exchange::BodyMesh>> value;
    };
    std::shared_ptr<Out> out = std::make_shared<Out>();
    std::shared_ptr<Cancel> cancel;
};

struct InstanceMeshJobs : ThemeData {
    std::map<std::string, InstanceMeshJob> bySlot;
    std::map<std::string, std::pair<std::string, exchange::BodyMesh>> shown;
    void cancelAll() {
        for (auto& [slot, j] : bySlot)
            if (j.cancel) j.cancel->requested = true;
        bySlot.clear();
        shown.clear();
    }
    void sessionClosing() override { cancelAll(); }
};

constexpr const char* INSTANCE_MESH_JOBS = "assembly.sectionMeshJobs";

struct InstanceMeshJobsHooks {
    InstanceMeshJobsHooks() {
        ThemeSessionHooks hooks;
        hooks.theme = INSTANCE_MESH_JOBS;
        hooks.documentReplaced = [](Session& s) {
            if (auto* d = ThemeHost(s).themeData(INSTANCE_MESH_JOBS)) static_cast<InstanceMeshJobs*>(d)->cancelAll();
        };
        registerThemeSessionHooks(std::move(hooks));
    }
    ~InstanceMeshJobsHooks() { unregisterThemeSessionHooks(INSTANCE_MESH_JOBS); }
} instanceMeshJobsHooks;

}

static Result<InstanceCut> prepareInstanceCut(AssemblySession& self, const regen::AssemblyState& a, const std::string& path,
                                              const std::string& bodyId, const kernel::TessParams& params, const std::vector<Json>& defs) {
    const auto* e = a.find(path);
    if (!e || !e->state) return notFound(path);
    InstanceCut r;
    r.entry = e;
    std::vector<doc::Section> all;
    for (const auto& def : defs)
        if (def.is_object()) all.push_back(doc::sectionFromJsonValue(def));
    r.active = regen::activeSectionsForEntry(all, path, &a);
    if (r.active.empty()) return r;
    const auto& bodies = e->state->bodies;
    auto it = std::find_if(bodies.begin(), bodies.end(), [&](const regen::Body& b) { return b.id == bodyId; });
    if (it == bodies.end()) return notFound(bodyId);
    r.bodyIndex = int(it - bodies.begin());
    if (auto s = checkChordTol(params.chordTol); !s) return s.error();
    Json key = Json::array();
    key.push_back("asm");
    key.push_back(std::to_string(reinterpret_cast<uintptr_t>(e->state.get())));
    key.push_back(path + "/" + bodyId);
    key.push_back(params.angleTol);
    for (int i = 0; i < 9; ++i) key.push_back(e->world.R(i / 3, i % 3));
    for (int i = 0; i < 3; ++i) key.push_back(e->world.t[i]);
    for (const auto& s : r.active) key.push_back(doc::sectionToJsonValue(s));
    for (const auto& x : a.instances) {
        Json pl = Json::array({x.path});
        for (int i = 0; i < 9; ++i) pl.push_back(x.world.R(i / 3, i % 3));
        for (int i = 0; i < 3; ++i) pl.push_back(x.world.t[i]);
        key.push_back(pl);
    }
    key.push_back(std::string(self.doc().lengthUnit()) + "/" + self.doc().angleUnit());
    for (const auto& v : self.doc().variables()) key.push_back(v.name + "=" + v.expr);
    r.key = key.dump();
    return r;
}

static std::optional<kernel::Shape> instanceCutAway(AssemblySession& self, const regen::AssemblyState& a, const std::vector<Json>& defs,
                                                    const std::string& path, const regen::InstanceEntry& e) {
    const auto cutAway = self.assemblyCutAway(a, defs, path);
    if (!cutAway) return std::nullopt;
    const kernel::Motion km = regen::toKernel(regen::inverse(e.world));
    auto local = kernel::build(self.k_).transform(*cutAway, km);
    if (!local) return std::nullopt;
    return local->shape;
}

Result<exchange::BodyMesh> AssemblyApi::instanceSectionTessellation(const std::string& path, const std::string& bodyId,
                                                          const kernel::TessParams& params, const std::vector<Json>& defs,
                                                          double acceptChordTol) {
    AssemblySession ses = self();
    auto a = ses.assembly();
    if (!a) return Error("API_STATE_UNAVAILABLE");
    auto r = prepareInstanceCut(ses, *a, path, bodyId, params, defs);
    if (!r) return r.error();
    if (r->active.empty()) return instanceTessellation(path, bodyId, params, acceptChordTol);
    if (auto c = ses.sectionCached(r->key, params.chordTol, acceptChordTol)) return *c;
    const auto local = instanceCutAway(ses, *a, defs, path, *r->entry);
    if (!local) return instanceTessellation(path, bodyId, params, acceptChordTol);
    auto m = sectionedBodyMesh(ses.k_, *r->entry->state, r->bodyIndex, {*local}, params);
    if (!m) return m.error();
    ses.sectionPut(r->key, params.chordTol, *m);
    return m;
}

Result<InstanceSectionMesh> AssemblyApi::requestInstanceSectionTessellation(const std::string& path, const std::string& bodyId,
                                                                          const kernel::TessParams& params, const std::vector<Json>& defs,
                                                                          double acceptChordTol) {
    auto plain = [&](bool ready) -> Result<InstanceSectionMesh> {
        auto m = instanceTessellation(path, bodyId, params, acceptChordTol);
        if (!m) return m.error();
        return InstanceSectionMesh{std::move(*m), ready};
    };
    AssemblySession ses = self();
    auto a = ses.assembly();
    if (!a) return Error("API_STATE_UNAVAILABLE");
    auto r = prepareInstanceCut(ses, *a, path, bodyId, params, defs);
    if (!r) return r.error();
    if (r->active.empty()) return plain(true);
    ThemeHost h(ses.session);
    auto& jobs = static_cast<InstanceMeshJobs&>(h.themeData(INSTANCE_MESH_JOBS, [] { return std::make_unique<InstanceMeshJobs>(); }));
    const std::string slot = path + "|" + bodyId;
    auto readyMesh = [&](exchange::BodyMesh m) -> Result<InstanceSectionMesh> {
        auto& sh = jobs.shown[slot];
        if (sh.first != r->key) sh = {r->key, m};
        return InstanceSectionMesh{std::move(m), true};
    };
    if (auto c = ses.sectionCached(r->key, params.chordTol, acceptChordTol)) return readyMesh(std::move(*c));
    auto waiting = [&]() -> Result<InstanceSectionMesh> {
        if (auto it = jobs.shown.find(slot); it != jobs.shown.end()) return InstanceSectionMesh{it->second.second, false};
        return plain(false);
    };
    if (auto it = jobs.bySlot.find(slot); it != jobs.bySlot.end()) {
        if (it->second.key == r->key && it->second.chordTol == params.chordTol) {
            std::optional<Result<exchange::BodyMesh>> done;
            {
                std::lock_guard lk(it->second.out->mu);
                done = it->second.out->value;
            }
            if (!done) return waiting();
            jobs.bySlot.erase(it);
            if (!*done) return done->error();
            ses.sectionPut(r->key, params.chordTol, **done);
            return readyMesh(std::move(**done));
        }
        if (it->second.cancel) it->second.cancel->requested = true;
        jobs.bySlot.erase(it);
    }
    const auto local = instanceCutAway(ses, *a, defs, path, *r->entry);
    if (!local) return plain(true);
    InstanceMeshJob job;
    job.key = r->key;
    job.chordTol = params.chordTol;
    const kernel::Kernel* k = &ses.k_;
    job.cancel = h.runInBackground([k, state = r->entry->state, body = r->bodyIndex, tool = *local, params, out = job.out](const Cancel*) {
        auto m = sectionedBodyMesh(*k, *state, body, {tool}, params);
        std::lock_guard lk(out->mu);
        out->value = std::move(m);
    });
    jobs.bySlot.emplace(slot, std::move(job));
    return waiting();
}

Result<exchange::BodyMesh> AssemblyApi::instanceTessellation(const std::string& path, const std::string& bodyId, const kernel::TessParams& params,
                                                   double acceptChordTol) {
    auto a = self().assembly();
    if (!a) return Error("API_STATE_UNAVAILABLE");
    const auto* e = a->find(path);
    if (!e || !e->state) return notFound(path);
    const auto& bodies = e->state->bodies;
    auto it = std::find_if(bodies.begin(), bodies.end(), [&](const regen::Body& b) { return b.id == bodyId; });
    if (it == bodies.end()) return notFound(bodyId);
    if (auto s = checkChordTol(params.chordTol); !s) return s.error();
    const SessionMeshCache::Key key{e->state, bodyId, params.chordTol, params.angleTol};
    if (auto cached = self().tessCache_.get(key, acceptChordTol)) return *cached;
    auto m = bodyMesh(self().k_, *e->state, static_cast<int>(it - bodies.begin()), params);
    if (!m) return m.error();
    self().tessCache_.counted();
    self().tessCache_.put(key, *m);
    return m;
}

}
