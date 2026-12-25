// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_assembly/assembly_session.h"

#include "api/assembly_detail.h"
#include "api/errors.h"
#include "api/model_lookup.h"
#include "api/sections.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_json/json.h"
#include "doc/library_standard.h"
#include "doc/types.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/kernel_mass.h"
#include "regen/refs.h"
#include "regen/section_cuts.h"
#include "regen_assembly/assembly_solve.h"
#include "solutions/solutions.h"
#include "regen/rebuild.h"
#include "regen/part_queries.h"
#include "regen/public_constants.h"
#include "regen/connections.h"
#include "regen/frame_profile.h"
#include "doc/document_io.h"

#include <algorithm>
#include <array>
#include <set>

namespace construe::api {

using namespace assembly_detail;

namespace {

const char* const THEME = "api_assembly";
constexpr int ASM_CURRENT_WAIT_MS = 60000;

AssemblyThemeData& themeData(Session& s) {
    return static_cast<AssemblyThemeData&>(
        ThemeHost(s).themeData(THEME, [] { return std::make_unique<AssemblyThemeData>(); }));
}

}

std::optional<exchange::BodyMesh> SessionMeshCache::get(const Key& k, double acceptChord) const {
    return ThemeHost(*s_).cachedMesh(k.state, k.body, k.chord, k.angle, acceptChord);
}

void SessionMeshCache::put(const Key& k, exchange::BodyMesh mesh) {
    ThemeHost(*s_).putMesh(k.state, k.body, k.chord, k.angle, std::move(mesh));
}

void SessionMeshCache::counted() {
    ThemeHost(*s_).countComputedMesh();
}

bool SessionRunner::waitIdle(int timeoutMs) {
    return Core(*s_).waitIdle(timeoutMs);
}

AssemblySession::AssemblySession(Session& s)
    : session(s),
      k_(ThemeHost(s).kernel()),
      links_(ThemeHost(s).links()),
      path_(ThemeHost(s).path()),
      ctx_(ThemeHost(s).editContext().sketch),
      mu_(themeData(s).mu),
      faceAxesCache_(themeData(s).faceAxes),
      tessCache_(s),
      runner_(s) {}

const doc::Document& AssemblySession::doc() const {
    return *host().document();
}

doc::DocumentPtr AssemblySession::docPtr() const {
    return host().document();
}

DocumentInfo AssemblySession::document() const {
    return Core(session).document();
}

PartResultPtr AssemblySession::regenResult() const {
    return host().result();
}

std::string AssemblySession::selfPath() const {
    return host().selfPath();
}

expr::DocumentUnits AssemblySession::units() const {
    return regen::documentUnits(doc());
}

Status AssemblySession::commit(doc::Document nd, const std::string& labelKey, std::vector<std::string> touchedSketches,
                               const std::string& subject, bool changed, const std::string& labelName) {
    CommitOptions o;
    o.subject = subject;
    o.labelName = labelName;
    o.touchedSketches = std::move(touchedSketches);
    o.changed = changed;
    return host().commit(std::move(nd), labelKey, o);
}

Status AssemblySession::checkNoDrag() const {
    return host().checkNoDrag();
}

Status AssemblySession::requireAssembly() const {
    if (!doc().active().isAssembly()) return notAssembly(doc().active().id());
    return okStatus();
}

Status AssemblySession::requireDrawing() const {
    if (!doc().active().isDrawing()) return notDrawing(doc().active().id());
    return okStatus();
}

regen::AssemblyPtr AssemblySession::assembly() const {
    const PartResultPtr r = host().result();
    if (!r || !doc().active().isAssembly()) return nullptr;
    return r->assembly;
}

regen::AssemblyPtr AssemblySession::currentAssembly() {
    PartResultPtr r = host().result();
    if (!r || r->revision != host().revision()) {
        runner_.waitIdle(ASM_CURRENT_WAIT_MS);
        r = host().result();
    }
    if (!r || r->revision != host().revision() || !doc().active().isAssembly()) return nullptr;
    return r->assembly;
}

regen::StatePtr AssemblySession::assemblyVirtual() const {
    const PartResultPtr r = host().result();
    if (!r || !r->assembly || !doc().active().isAssembly()) return nullptr;
    return r->final;
}

void AssemblySession::syncAssemblyPositions() {
    host().syncBeforeCommand();
}

void AssemblySession::placeNewInstance(const doc::Element& el, doc::Instance& in, const std::string& base,
                                       const std::optional<std::array<double, 3>>& position) const {
    host().placeNewInstance(el, in, base, position);
}

std::shared_ptr<const library::Catalog> AssemblySession::libraryCatalog() const {
    return host().libraryCatalog();
}

std::string AssemblySession::libraryText(const std::string& text) const {
    return host().libraryText(text);
}

void AssemblySession::fillLibraryTitles(doc::LibraryPart& lp) const {
    host().fillLibraryTitles(lp);
}

std::vector<std::pair<const doc::Element*, kernel::MassProperties>> AssemblySession::weldMasses(const regen::AssemblyState& a) const {
    return host().weldMasses(a);
}

Status AssemblySession::updateWeld(const std::string& id, const Json& def) {
    return host().updateWeld(id, def);
}

const doc::Element* AssemblySession::elementOfEntry(const regen::InstanceEntry& e) const {
    return entryElement(doc(), &links_, e);
}

const Json* AssemblySession::entryMaterial(const regen::AssemblyState& a, const regen::InstanceEntry& e) const {
    if (!e.frame.empty()) {
        const std::string tail = e.frame + "/" + e.instance;
        const std::string prefix = e.path.size() > tail.size() ? e.path.substr(0, e.path.size() - tail.size() - 1) : std::string();
        const doc::Element* owner = &doc().active();
        if (!prefix.empty()) {
            const regen::InstanceEntry* pe = a.find(prefix);
            owner = pe ? elementOfEntry(*pe) : nullptr;
        }
        if (const auto f = owner ? owner->find(e.frame) : nullptr; f && f->type() == doc::FeatureType::Frame && f->pattern() && f->pattern()->def().contains("plates"))
            for (const auto& pl : f->pattern()->def()["plates"])
                if (pl.value("id", std::string()) == e.instance && pl.contains("material") && pl["material"].is_object())
                    return &pl["material"];
    }
    const doc::Element* el = elementOfEntry(e);
    return el && el->material() ? &*el->material() : nullptr;
}

const doc::LibraryPart* AssemblySession::instanceLibraryPart(const std::string& id) const {
    if (!doc().active().isAssembly()) return nullptr;
    for (const auto& in : doc().active().instances())
        if (in.id() == id && doc::isLibraryRef(in.refFile()))
            return doc().libraryPart(in.refFile().substr(std::char_traits<char>::length(doc::LIBRARY_REF_PREFIX)));
    return nullptr;
}

Status AssemblySession::deleteFeature(const std::string& id) {
    return host().deleteFeature(id);
}

regen::Motion3 AssemblySession::motionOf(const Placement& p) {
    return regen::motionOf(p.position, p.rotation);
}

std::optional<exchange::BodyMesh> AssemblySession::sectionCached(const std::string& key, double chordTol, double acceptChordTol) const {
    return host().sectionMeshCached(key, chordTol, acceptChordTol);
}

void AssemblySession::sectionPut(const std::string& key, double chordTol, const exchange::BodyMesh& m) {
    host().putSectionMesh(key, chordTol, m);
}

std::optional<kernel::Shape> AssemblySession::assemblyCutAway(const regen::AssemblyState& a, const std::vector<Json>& defs,
                                                              const std::string& path) const {
    std::vector<doc::Section> all;
    for (const auto& def : defs)
        if (def.is_object()) all.push_back(doc::sectionFromJsonValue(def));
    const std::vector<doc::Section> active = regen::activeSectionsForEntry(all, path, &a);
    if (active.empty()) return std::nullopt;
    const SectionFrame fr = assemblySectionFrame(k_, a);
    std::vector<kernel::Shape> tools;
    for (const auto& s : active)
        if (auto t = assemblySectionTool(k_, a, doc(), s, fr, assemblyVirtual().get())) tools.push_back(*t);
    return regen::commonCutAway(k_, tools);
}

Result<Json> mergedMateDefinition(const doc::Mate& m, const Json& def) {
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    Json full = Json::object();
    full["type"] = m.type();
    full["refs"] = Json(m.refs());
    if (m.value()) full["value"] = *m.value();
    if (m.tolerances()) full["tolerances"] = *m.tolerances();
    if (m.flip()) full["flip"] = true;
    if (m.noRotation()) full["noRotation"] = true;
    if (m.type() == "coincident" || m.type() == "distance") full["refModes"] = Json::array({m.refModes()[0], m.refModes()[1]});
    if (def.contains("refs") && def["refs"] != full["refs"] && !def.contains("refModes")) full.erase("refModes");
    if (m.nonParallel()) full["nonParallel"] = true;
    if (!m.contact().empty()) full["contact"] = m.contact();
    if (m.side()) full["side"] = *m.side();
    if (!m.gearKind().empty()) full["gearKind"] = m.gearKind();
    if (m.starts()) full["starts"] = *m.starts();
    if (!m.kind().empty()) full["kind"] = m.kind();
    if (m.limits()) full["limits"] = *m.limits();
    static const std::set<std::string> allowed{"type",        "refs",    "value", "tolerances", "flip",     "refModes", "nonParallel",
                                               "contact",     "side",    "noRotation", "gearKind", "starts", "kind", "limits"};
    for (auto it = def.begin(); it != def.end(); ++it)
        if (!allowed.count(it.key())) return invalidDefinition(it.key() + " not allowed", "/" + it.key());
    mergePatch(full, def);
    if (!def.contains("side")) {
        const auto modesOf = [](const Json& j) {
            return j.contains("refModes") && j["refModes"].is_array() ? j["refModes"] : Json::array({"axis", "axis"});
        };
        const Json before = Json::array({m.refModes()[0], m.refModes()[1]});
        const bool same = full.value("type", std::string()) == m.type() && full["refs"] == Json(m.refs()) &&
                          modesOf(full) == before && full.value("nonParallel", false) == m.nonParallel() &&
                          (full.contains("contact") && full["contact"] == "point") == (m.contact() == "point");
        if (!same) full.erase("side");
    }
    if (full.contains("type") && full["type"].is_string() && full["type"] != "distance" && full["type"] != "angle" && full["type"] != "gear" &&
        !def.contains("value"))
        full.erase("value");
    if (full.contains("type") && full["type"] != m.type() && full["type"] != "gear" && !def.contains("value")) full.erase("value");
    if (!(full.contains("type") && full["type"] == "gear") && !def.contains("gearKind")) full.erase("gearKind");
    if (!(full.contains("gearKind") && full["gearKind"] == "worm") && !def.contains("starts")) full.erase("starts");
    if (!(full.contains("type") && full["type"] == "joint") && !def.contains("kind")) full.erase("kind");
    if (full.contains("type") && (full["type"] != m.type() || full.value("kind", std::string()) != m.kind()) && !def.contains("limits")) full.erase("limits");
    if (!full.contains("value") && !def.contains("tolerances")) full.erase("tolerances");
    if (full.contains("type") && full["type"] != m.type() && !def.contains("tolerances")) full.erase("tolerances");
    if (full.contains("type") && full["type"].is_string() && full["type"] != "distance" && full["type"] != "coincident" &&
        !def.contains("refModes"))
        full.erase("refModes");
    const bool dt = full.contains("type") && (full["type"] == "distance" || full["type"] == "tangent");
    for (const char* key : {"nonParallel", "side"})
        if (!dt && !def.contains(key)) full.erase(key);
    if (!(full.contains("type") && full["type"] == "tangent") && !def.contains("contact")) full.erase("contact");
    if (full.contains("type") && full["type"] != "concentric" && !def.contains("noRotation")) full.erase("noRotation");
    return full;
}
Status AssemblySession::checkMateDefinition(const Json& def) const {
    static const std::set<std::string> types{"coincident", "concentric", "distance", "angle", "parallel", "perpendicular", "tangent", "gear", "lock", "csys",
                                             "symmetric", "width", "path", "screw", "cam", "joint", "slot", "universal"};
    if (!def.is_object() || !def.contains("type") || !def["type"].is_string() || !types.count(def["type"].get<std::string>()))
        return invalidDefinition("type", "/type");
    const std::string t = def["type"];
    if (!def.contains("refs") || !def["refs"].is_array() || def["refs"].size() != doc::mateRefCount(t) ||
        std::any_of(def["refs"].begin(), def["refs"].end(), [](const Json& r) { return !r.is_string(); }))
        return invalidDefinition("refs", "/refs");
    const bool needsValue = t == "distance" || t == "angle" || t == "screw";
    if (t == "joint") {
        static const std::set<std::string> kinds{"revolute", "slider", "cylindrical", "planar", "ball"};
        if (!def.contains("kind") || !def["kind"].is_string() || !kinds.count(def["kind"].get<std::string>())) return invalidDefinition("kind", "/kind");
    } else if (def.contains("kind")) {
        return invalidDefinition("kind", "/kind");
    }
    const bool limitsMode = (t == "distance" || t == "angle") && def.contains("limits") && !def.contains("value");
    if (def.contains("limits")) {
        const Json& lm = def["limits"];
        const auto coords = doc::mateCoordinates(t, def.value("kind", std::string()));
        bool ok = lm.is_object() && !coords.empty();
        for (auto it = ok ? lm.begin() : lm.end(); ok && it != lm.end(); ++it) {
            ok = std::find(coords.begin(), coords.end(), it.key()) != coords.end() && it.value().is_array() && it.value().size() == 2;
            for (size_t i = 0; ok && i < 2; ++i) ok = it.value()[i].is_null() || it.value()[i].is_string();
        }
        if (!ok) return invalidDefinition("limits", "/limits");
    }
    if (t == "gear" ? (def.contains("value") && !def["value"].is_string())
                    : needsValue != (def.contains("value") && def["value"].is_string()) && !limitsMode)
        return invalidDefinition("value", "/value");
    if (def.contains("gearKind") && (t != "gear" || !def["gearKind"].is_string() || (def["gearKind"] != "bevel" && def["gearKind"] != "worm")))
        return invalidDefinition("gearKind", "/gearKind");
    if (def.contains("starts") && (def.value("gearKind", std::string()) != "worm" || !def["starts"].is_number_integer() ||
                                   def["starts"].get<int>() < 1 || def["starts"].get<int>() > 100))
        return invalidDefinition("starts", "/starts");
    for (const auto& r : def["refs"]) {
        const std::string ref = r.get<std::string>();
        if (ref == "origin" || ref.rfind("plane:", 0) == 0 || ref.rfind("axis:", 0) == 0) continue;
        if (ref.find('/') == std::string::npos) {
            const size_t colon = ref.find(':');
            const auto f = doc().active().find(ref.substr(0, colon));
            if (f && colon == std::string::npos &&
                (f->type() == doc::FeatureType::Plane || f->type() == doc::FeatureType::Axis || f->type() == doc::FeatureType::Sketch ||
                 f->type() == doc::FeatureType::Csys ||
                 f->type() == doc::FeatureType::Point))
                continue;
            if (f && colon != std::string::npos && f->sketchData())
                if (const auto* e = f->sketchData()->findEntity(ref.substr(colon + 1));
                    e && (e->type == sketch::EntityType::Point || e->type == sketch::EntityType::Line || e->type == sketch::EntityType::Circle ||
                          e->type == sketch::EntityType::Arc || sketch::isEllipseType(e->type) || sketch::isSplineType(e->type)))
                    continue;
            if (f && colon != std::string::npos && f->type() == doc::FeatureType::Sketch3d) {
                const auto& ents = f->pattern()->def()["entities"];
                const std::string ent = ref.substr(colon + 1);
                if (ents.is_array() && std::any_of(ents.begin(), ents.end(), [&](const Json& e) { return e.value("id", std::string()) == ent; }))
                    continue;
            }
            return invalidDefinition("ref", "/refs");
        }
        const std::string top = regen::refTopInstance(ref);
        bool found = false;
        for (const auto& in : doc().active().instances()) found = found || in.id() == top;
        found = found || doc().active().patternIndex(top) >= 0;
        if (!found) return notFound(top);
        const std::string leaf = doc().active().patternIndex(top) >= 0 ? ref.substr(ref.rfind('/') + 1) : naming::splitPath(ref).leaf;
        const regen::DerivedName dn = regen::parseDerivedName(leaf);
        if (dn.kind != regen::DerivedName::Kind::None ? !naming::parse(dn.base) : !regen::isConstructionName(leaf) && !naming::parse(leaf))
            return invalidDefinition("ref name", "/refs");
    }
    if (def.contains("refModes")) {
        const Json& rm = def["refModes"];
        bool ok = (t == "coincident" || t == "distance") && rm.is_array() && rm.size() == 2;
        for (size_t i = 0; ok && i < 2; ++i)
            ok = rm[i].is_string() && (rm[i] == "axis" || rm[i] == "surface" || (rm[i] == "center" && t == "coincident"));
        if (!ok) return Error("API_INVALID_DEFINITION").with("detail", std::string("refModes")).at("/refModes");
    }
    if (def.contains("flip") && !def["flip"].is_boolean()) return invalidDefinition("flip", "/flip");
    const bool dt = t == "distance" || t == "tangent";
    if (def.contains("nonParallel") && (!dt || !def["nonParallel"].is_boolean()))
        return Error("API_INVALID_DEFINITION").with("detail", std::string("nonParallel")).at("/nonParallel");
    if (def.contains("contact") && (t != "tangent" || !(def["contact"] == "circle" || def["contact"] == "point")))
        return Error("API_INVALID_DEFINITION").with("detail", std::string("contact")).at("/contact");
    if (def.contains("side") && (!dt || !def["side"].is_number_integer() || !(def["side"] == 1 || def["side"] == -1)))
        return Error("API_INVALID_DEFINITION").with("detail", std::string("side")).at("/side");
    if (def.contains("tolerances")) {
        const Json& tl = def["tolerances"];
        bool ok = needsValue && tl.is_object();
        for (auto it = ok ? tl.begin() : tl.end(); ok && it != tl.end(); ++it) ok = it.key() == "value";
        if (ok) ok = doc::checkTolerances(tl, "").ok();
        if (!ok) return invalidDefinition("tolerances", "/tolerances");
    }
    if (def.contains("noRotation") && (t != "concentric" || !def["noRotation"].is_boolean()))
        return invalidDefinition("noRotation", "/noRotation");
    return okStatus();
}
Status AssemblySession::fillMate(doc::Mate& m, const Json& def) {
    const std::string t = def["type"];
    m.type() = t;
    m.refs().clear();
    for (const auto& r : def["refs"]) m.refs().push_back(r.get<std::string>());
    const std::array<std::string, 2> pair = regen::mateSidePair(t, m.refs());
    m.value().reset();
    if ((t == "distance" || t == "angle" || t == "screw" || t == "gear") && def.contains("value")) m.value() = def["value"].get<std::string>();
    m.gearKind() = t == "gear" ? def.value("gearKind", std::string()) : std::string();
    m.kind() = t == "joint" ? def["kind"].get<std::string>() : std::string();
    m.limits().reset();
    if (def.contains("limits") && def["limits"].is_object() && !def["limits"].empty()) m.limits() = def["limits"];
    m.starts().reset();
    if (m.gearKind() == "worm" && def.contains("starts")) m.starts() = def["starts"].get<int>();
    if (t != "gear") m.pitchCenter() = false;
    m.tolerances().reset();
    if (m.value() && def.contains("tolerances") && def["tolerances"].is_object() && !def["tolerances"].empty()) m.tolerances() = def["tolerances"];
    m.flip() = t == "gear" && def.value("flip", false);
    m.relative().reset();
    m.angles().reset();
    m.noRotation() = t == "concentric" && def.value("noRotation", false);
    m.rotationAngle().reset();
    m.angleBranch().clear();
    if (m.noRotation()) {
        runner_.waitIdle(solutions::SOL_SYNC_WAIT_MS);
        if (auto a = mateAssembly()) m.rotationAngle() = regen::mateConcentricAngle(k_, *a, pair);
    }
    if (t == "angle" && m.value()) {
        runner_.waitIdle(solutions::SOL_SYNC_WAIT_MS);
        if (auto a = mateAssembly()) {
            const auto vars = regen::documentVariables(doc(), &links_, selfPath());
            const auto q = expr::evaluateField(*m.value(), expr::Expected(expr::ANGLE), vars.env(), regen::documentUnits(doc()));
            if (q) m.angleBranch() = regen::mateAngleBranch(k_, *a, pair, q->value);
        }
    }
    m.refModes() = regen::MATE_AXIS_MODES;
    if (def.contains("refModes")) {
        m.refModes() = {def["refModes"][0].get<std::string>(), def["refModes"][1].get<std::string>()};
    } else if (t == "coincident" || t == "distance") {
        runner_.waitIdle(solutions::SOL_SYNC_WAIT_MS);
        if (auto a = mateAssembly()) m.refModes() = regen::mateDefaultRefModes(k_, *a, t, pair);
    }
    m.nonParallel() = (t == "distance" || t == "tangent") && def.value("nonParallel", false);
    m.contact() = t == "tangent" && def.contains("contact") && def["contact"] == "point" ? "point" : "";
    m.side().reset();
    if (t == "distance" || t == "tangent") {
        runner_.waitIdle(solutions::SOL_SYNC_WAIT_MS);
        if (auto a = mateAssembly()) {
            const regen::MateOptions o{m.nonParallel(), m.contact() == "point"};
            const auto kind = regen::mateSideKind(k_, *a, t, pair, m.refModes(), o);
            const auto cur = kind != regen::MateSideKind::None ? regen::mateCurrentSide(k_, *a, t, pair, m.refModes(), o) : std::nullopt;
            if (kind == regen::MateSideKind::Side || (kind == regen::MateSideKind::Turn && cur))
                m.side() = def.contains("side") ? std::optional<int>(def["side"].get<int>()) : cur;
        }
    }
    if (t == "gear") {
        runner_.waitIdle(solutions::SOL_SYNC_WAIT_MS);
        if (auto a = mateAssembly()) m.angles() = regen::mateGearMeshAngles(k_, *a, m);
    }
    if (t == "screw") {
        runner_.waitIdle(solutions::SOL_SYNC_WAIT_MS);
        if (auto a = mateAssembly()) m.angles() = regen::mateScrewAngles(k_, *a, m.refs()[0], m.refs()[1]);
    }
    if (t == "lock") {
        runner_.waitIdle(solutions::SOL_SYNC_WAIT_MS);
        auto a = mateAssembly();
        if (!a) return Error("API_STATE_UNAVAILABLE");
        auto rel = regen::mateRelative(k_, *a, m.refs()[0], m.refs()[1]);
        if (!rel) return Error("API_STATE_UNAVAILABLE");
        m.relative() = *rel;
    }
    return okStatus();
}
Status AssemblySession::turnForMate(doc::Document& nd, doc::Mate& m) {
    runner_.waitIdle(solutions::SOL_SYNC_WAIT_MS);
    auto a = mateAssembly();
    if (!a) return Error("API_STATE_UNAVAILABLE");
    const regen::MateOptions o{m.nonParallel(), m.contact() == "point"};
    const std::array<std::string, 2> pair = regen::mateSidePair(m.type(), m.refs());
    if (regen::mateSideKind(k_, *a, m.type(), pair, m.refModes(), o) == regen::MateSideKind::Side) {
        m.side() = -m.side().value_or(regen::mateCurrentSide(k_, *a, m.type(), pair, m.refModes(), o).value_or(1));
        return okStatus();
    }
    const auto t = regen::mateTurn(k_, *a, m.type(), pair, m.refModes(), o);
    if (!t) return invalidDefinition("flip", "/flip");
    if (const size_t sl = t->first.find('/'); sl != std::string::npos) {
        doc::Instance* in = findInstance(nd.active(), t->first.substr(0, sl));
        const auto* pe = a->find(t->first.substr(0, t->first.rfind('/')));
        if (!in || !pe) return invalidDefinition("flip", "/flip");
        const Placement rel = placementOf(regen::inverse(pe->world) * t->second);
        const doc::Instance::FormPlacement f{t->first.substr(sl + 1), rel.position, rel.rotation};
        auto it = std::find_if(in->form().begin(), in->form().end(), [&](const auto& x) { return x.path == f.path; });
        if (it != in->form().end()) *it = f;
        else in->form().push_back(f);
    } else {
        for (auto& in : nd.active().instances())
            if (in.id() == t->first) {
                const Placement p = placementOf(t->second);
                in.position() = p.position;
                in.rotation() = p.rotation;
            }
    }
    turnedMate(m);
    return okStatus();
}
void AssemblySession::turnedMate(doc::Mate& m) {
    if (m.angleBranch() == "direct") m.angleBranch() = "supplement";
    else if (m.angleBranch() == "supplement") m.angleBranch() = "direct";
    m.rotationAngle().reset();
    if (m.type() == "distance" && m.side()) m.side() = -*m.side();
}
void AssemblySession::keepMateSettings(const doc::Mate& before, doc::Mate& m) {
    if (before.refs() != m.refs() || before.type() != m.type()) return;
    if (m.type() == "concentric" && m.noRotation() && before.noRotation()) m.rotationAngle() = before.rotationAngle();
    if (m.type() == "angle" && !before.angleBranch().empty()) m.angleBranch() = before.angleBranch();
}
Status AssemblySession::updateMate(const std::string& id, const Json& def) {
    if (auto s = checkNoDrag(); !s) return s;
    if (auto s = requireAssembly(); !s) return s.error();
    syncAssemblyPositions();
    doc::Document nd = doc();
    doc::Mate* m = findMate(nd.active(), id);
    if (!m) return notFound(id);
    auto merged = mergedMateDefinition(*m, def);
    if (!merged) return merged.error();
    const Json full = *merged;
    if (auto s = checkMateDefinition(full); !s) return s;
    if (auto s = checkMateBodies(full); !s) return s;
    const bool keepRelative = m->type() == "lock" && full["type"] == "lock" && !def.contains("refs");
    const bool keepAngles = (m->type() == "gear" || m->type() == "screw") && full["type"] == m->type() && !def.contains("refs") && m->angles();
    const auto relative = m->relative();
    const auto angles = m->angles();
    const doc::Mate before = *m;
    if (auto s = fillMate(*m, full); !s) return s;
    if (keepRelative) m->relative() = relative;
    if (keepAngles) m->angles() = angles;
    keepMateSettings(before, *m);
    if (def.value("flip", false) && m->type() != "gear")
        if (auto s = turnForMate(nd, *m); !s) return s;
    return commit(std::move(nd), "undo.editMate", {}, id);
}
regen::AssemblyPtr AssemblySession::mateAssembly() const {
    auto a = assembly();
    return a && a->assembled ? a->assembled : a;
}
Status AssemblySession::checkMateBodies(const Json& def) const {
    const auto a = mateAssembly();
    if (!a) return okStatus();
    const std::string t = def.value("type", std::string());
    const std::string r0 = def["refs"][0].get<std::string>(), r1 = def["refs"][t == "width" ? 2 : 1].get<std::string>();
    const auto u0 = regen::mateRefUnit(k_, *a, r0);
    const auto u1 = u0 ? regen::mateRefUnit(k_, *a, r1) : std::nullopt;
    if (u0 && u1 && *u0 == *u1) return Error("API_MATE_SAME_BODY").with("ref", r1);
    return okStatus();
}
Result<InstanceInfo> AssemblySession::instanceInfo(const std::string& path) const {
    auto a = assembly();
    if (!a) return Error("API_STATE_UNAVAILABLE");
    const auto* e = a->find(path);
    if (!e) return notFound(path);
    InstanceInfo out;
    out.name = e->name;
    const doc::Element* el = elementOfEntry(*e);
    if (el) out.designation = el->designation();
    if (out.designation && out.designation->find('{') != std::string::npos && e->depth == 0) {
        for (const auto& in : doc().active().instances()) {
            if (in.id() != e->instance) continue;
            std::string file;
            if (const doc::Document* T = regen::instanceTarget(doc(), in, &links_, selfPath(), &file)) {
                const auto table = regen::instanceVariableTable(regen::documentVariables(doc(), &links_, selfPath()),
                                                                regen::instanceQualifiers(doc()).at(in.id()), *T, T == &doc());
                out.designation = expr::substitute(*out.designation, table, regen::documentUnits(*T));
            }
        }
    }
    std::optional<double> packageMass;
    if (e->depth == 0)
        if (const doc::LibraryPart* lp = instanceLibraryPart(e->instance))
            for (const auto& in : doc().active().instances())
                if (in.id() == e->instance) {
                    const auto table = regen::instanceVariableTable(regen::documentVariables(doc(), &links_, selfPath()),
                                                                    regen::instanceQualifiers(doc()).at(in.id()), *lp->document, false);
                    out.designation = expr::substitute(doc::expandLibraryTitle(doc::libraryInstanceRule(*lp, in), lp->title), table,
                                                       regen::documentUnits(*lp->document));
                    out.library = libraryText(lp->title);
                    out.libraryStandard = in.libraryStandard();
                    if (const auto* m = table.find(doc::LIBRARY_MASS_VARIABLE); m && m->value.ok() && m->value->value > 0)
                        if (const doc::VariantTable* vt = lp->document->variantTable(lp->sizesTable))
                            for (const auto& v : lp->document->variables())
                                if (v.name == doc::LIBRARY_MASS_VARIABLE &&
                                    std::find(vt->columns.begin(), vt->columns.end(), v.id) != vt->columns.end())
                                    packageMass = m->value->value;
                }
    if (el && el->material()) out.material = (*el->material())["name"].get<std::string>();
    bool allMass = true;
    double mass = 0;
    for (const auto& x : a->instances) {
        if (!x.state || x.suppressed || x.error) continue;
        if (!(x.path == path || x.path.rfind(path + "/", 0) == 0)) continue;
        double v = 0;
        for (const auto& b : x.state->bodies) v += kernel::mass(k_).volume(b.shape);
        out.volume += v;
        if (const Json* xm = entryMaterial(*a, x)) mass += (*xm)["density"].get<double>() * v * 1e-9;
        else allMass = false;
    }
    if (allMass && out.volume > 0) out.mass = mass;
    if (packageMass) out.mass = *packageMass;
    return out;
}

}
