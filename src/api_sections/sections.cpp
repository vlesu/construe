// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sections/sections.h"

#include "api/errors.h"
#include "api/sections.h"
#include "api/theme_host.h"
#include "base_util/strings.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"
#include "expr/expression.h"
#include "kernel/shape.h"
#include "kernel/tolerances.h"
#include "regen/assembly_model.h"
#include "regen/part_model.h"
#include "regen/section_cuts.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <utility>

namespace construe::api_sections {

namespace {

constexpr double SECTION_CUT_POINT_EPS = 1e-9;

Status requireModel(const doc::Document& d) {
    const doc::Element& a = d.active();
    if (a.isDrawing() || a.isSpecification()) return notPart(a.id());
    return okStatus();
}

Result<doc::Document> applySection(const doc::Document& base, const std::string& id, const std::string& name, const Json& def,
                                   bool replace) {
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    for (const char* k : {"id", "name"})
        if (def.contains(k)) return invalidDefinition(std::string(k) + " not allowed", std::string("/") + k);
    Json sj = Json::object();
    sj["id"] = id;
    sj["name"] = name;
    for (auto it = def.begin(); it != def.end(); ++it) sj[it.key()] = it.value();
    return ThemeHost::putElementRecord(base, "sections", sj, replace);
}

Status needFeature(const doc::Element& el, const std::string& id, doc::FeatureType t) {
    const auto f = el.find(id);
    if (!f) return notFound(id);
    if (f->type() != t) return Error("DOC_BAD_REF_KIND").with("id", id);
    return okStatus();
}

bool excludable(const doc::Element& el, const regen::AssemblyState* a, const std::string& x) {
    if (x.empty()) return false;
    if (std::any_of(el.instances().begin(), el.instances().end(), [&](const doc::Instance& in) { return in.id() == x; }) || el.patternIndex(x) >= 0)
        return true;
    if (a) return a->find(x) != nullptr;
    const std::string top = x.substr(0, x.find('/'));
    return std::any_of(el.instances().begin(), el.instances().end(), [&](const doc::Instance& in) { return in.id() == top; }) ||
           el.patternIndex(top) >= 0 || el.find(top) != nullptr;
}

Status checkSectionRefs(const doc::Element& el, const Json& def, const regen::AssemblyState* a) {
    if (def.contains("sketch") && def["sketch"].is_string())
        if (auto s = needFeature(el, def["sketch"].get<std::string>(), doc::FeatureType::Sketch); !s) return s;
    if (def.contains("plane") && def["plane"].is_object() && def["plane"].contains("feature") && def["plane"]["feature"].is_string())
        if (auto s = needFeature(el, def["plane"]["feature"].get<std::string>(), doc::FeatureType::Plane); !s) return s;
    if (el.isAssembly() && def.contains("exclude") && def["exclude"].is_array())
        for (const auto& x : def["exclude"])
            if (!x.is_string() || !excludable(el, a, x.get<std::string>())) return notFound(x.is_string() ? x.get<std::string>() : std::string());
    if (def.contains("offset") && def["offset"].is_string())
        if (auto a = expr::parse(def["offset"].get<std::string>()); !a) return a.error();
    return okStatus();
}

bool substituteSectionAux(Json& j, const std::vector<std::string>& ids) {
    if (j.is_object()) {
        if (j.size() == 1 && j.contains("aux")) {
            if (!j["aux"].is_number_integer() || j["aux"].get<long long>() < 0 || j["aux"].get<size_t>() >= ids.size()) return false;
            j = Json{{"feature", ids[j["aux"].get<size_t>()]}};
            return true;
        }
        for (auto it = j.begin(); it != j.end(); ++it)
            if (!substituteSectionAux(it.value(), ids)) return false;
    } else if (j.is_array()) {
        for (auto& x : j)
            if (!substituteSectionAux(x, ids)) return false;
    }
    return true;
}

Status checkSectionAux(const std::vector<Json>& aux) {
    for (size_t i = 0; i < aux.size(); ++i)
        if (!aux[i].is_object() || !aux[i].contains("type") || aux[i]["type"] != "plane")
            return invalidDefinition("aux type", "/aux/" + std::to_string(i) + "/type");
    return okStatus();
}

const doc::Section* findSection(const doc::Element& el, const std::string& id) {
    for (const auto& s : el.sections())
        if (s.id == id) return &s;
    return nullptr;
}

std::optional<doc::Section> sectionFromDef(const Json& def) {
    if (!def.is_object()) return std::nullopt;
    if (def.contains("plane")) {
        const Json& p = def["plane"];
        if (!p.is_object() || p.size() != 1) return std::nullopt;
        const auto it = p.begin();
        if ((it.key() != "datum" && it.key() != "feature" && it.key() != "face") || !it.value().is_string()) return std::nullopt;
        if (!def.contains("offset") || !def["offset"].is_string()) return std::nullopt;
    } else if (!def.contains("sketch") || !def["sketch"].is_string()) {
        return std::nullopt;
    }
    return doc::sectionFromJsonValue(def);
}

SectionInfo infoOf(const doc::Section& s) {
    SectionInfo si{s.id, s.name, doc::sectionToJsonValue(s), s.hidden, std::nullopt};
    si.def.erase("id"), si.def.erase("name");
    return si;
}

Result<Json> withOwnedPlanes(ThemeHost& h, doc::Document& nd, const Json& defIn, const std::vector<Json>& aux,
                             const std::vector<std::string>& auxIds, const std::string& owner) {
    Json def = defIn;
    if (!substituteSectionAux(def, auxIds)) return invalidDefinition("aux index", "/aux");
    const bool markerAtEnd = nd.active().rollback().kind == doc::Rollback::Kind::End;
    if (auto s = h.insertOwnedFeatures(nd, aux, auxIds, owner); !s) return s.error();
    if (!markerAtEnd && !auxIds.empty()) nd.active().rollback() = {doc::Rollback::Kind::After, auxIds.back()};
    return def;
}

std::vector<std::string> allocateFeatureIds(doc::Document& nd, size_t n) {
    std::vector<std::string> ids;
    for (size_t i = 0; i < n; ++i) ids.push_back(doc::allocate(nd, doc::IdKind::Feature));
    return ids;
}

template <class Edit>
Status sectionCommand(ThemeHost& h, const std::string& id, const std::string& label, Edit edit) {
    if (auto s = h.checkNoDrag(); !s) return s;
    const auto d = h.document();
    if (auto s = requireModel(*d); !s) return s;
    if (!findSection(d->active(), id)) return notFound(id);
    doc::Document nd = *d;
    edit(nd);
    CommitOptions o;
    o.subject = id;
    return h.commit(std::move(nd), label, o);
}

}

Sections::Sections(Session& s) : s_(&s) {}

Sections of(Session& s) {
    return Sections(s);
}

const Sections of(const Session& s) {
    return Sections(const_cast<Session&>(s));
}

Result<std::string> Sections::addSection(const Json& defIn, const std::optional<std::string>& name, const std::vector<Json>& aux) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    const auto d = h.document();
    if (auto s = requireModel(*d); !s) return s.error();
    if (auto s = checkSectionAux(aux); !s) return s.error();
    std::string n;
    if (name) {
        n = trim(*name);
        if (n.empty()) return Error("API_INVALID_NAME").with("name", *name);
    } else {
        std::set<std::string> taken;
        for (const auto& s : d->active().sections()) taken.insert(s.name);
        n = doc::firstFreeName(doc::nameBase("section"), taken);
    }
    doc::Document nd = *d;
    const std::vector<std::string> auxIds = allocateFeatureIds(nd, aux.size());
    const std::string id = doc::allocate(nd, doc::IdKind::Feature);
    auto withAux = withOwnedPlanes(h, nd, defIn, aux, auxIds, id);
    if (!withAux) return withAux.error();
    auto r = applySection(nd, id, n, *withAux, false);
    if (!r) return r.error();
    if (auto s = checkSectionRefs(r->active(), *withAux, h.assembly().get()); !s) return s.error();
    CommitOptions o;
    o.subject = id;
    if (auto s = h.commit(std::move(*r), "undo.addSection", o); !s) return s.error();
    return id;
}

Status Sections::updateSection(const std::string& id, const Json& defIn, const std::vector<Json>& aux) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    const auto d = h.document();
    if (auto s = requireModel(*d); !s) return s;
    const doc::Section* sec = findSection(d->active(), id);
    if (!sec) return notFound(id);
    if (auto s = checkSectionAux(aux); !s) return s;
    const std::string name = sec->name;
    doc::Document nd = *d;
    const std::vector<std::string> auxIds = allocateFeatureIds(nd, aux.size());
    auto def = withOwnedPlanes(h, nd, defIn, aux, auxIds, id);
    if (!def) return def.error();
    auto r = applySection(nd, id, name, *def, true);
    if (!r) return r.error();
    if (auto s = checkSectionRefs(r->active(), *def, h.assembly().get()); !s) return s;
    ThemeHost::dropUnusedOwned(*r, id);
    CommitOptions o;
    o.subject = id;
    return h.commit(std::move(*r), "undo.editSection", o);
}

Status Sections::deleteSection(const std::string& id) {
    ThemeHost h(*s_);
    return sectionCommand(h, id, "undo.deleteSection", [&](doc::Document& nd) {
        std::erase_if(nd.active().sections(), [&](const doc::Section& s) { return s.id == id; });
        ThemeHost::dropUnusedOwned(nd, id);
    });
}

Status Sections::renameSection(const std::string& id, const std::string& name) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    const auto d = h.document();
    if (auto s = requireModel(*d); !s) return s;
    if (!findSection(d->active(), id)) return notFound(id);
    const std::string n = trim(name);
    if (n.empty()) return Error("API_INVALID_NAME").with("name", name);
    return sectionCommand(h, id, "undo.renameSection", [&](doc::Document& nd) {
        for (auto& s : nd.active().sections())
            if (s.id == id) s.name = n;
    });
}

Status Sections::setSectionHidden(const std::string& id, bool hidden) {
    ThemeHost h(*s_);
    return sectionCommand(h, id, "undo.sectionVisibility", [&](doc::Document& nd) {
        for (auto& s : nd.active().sections())
            if (s.id == id) s.hidden = hidden;
    });
}

std::vector<SectionInfo> Sections::sections() const {
    const ThemeHost h(*s_);
    const auto d = h.document();
    const kernel::Kernel& k = h.kernel();
    std::vector<SectionInfo> out;
    if (d->active().isAssembly()) {
        const regen::AssemblyPtr a = h.assembly();
        const auto v = h.assemblyVirtual();
        std::optional<regen::SectionFrame> fr;
        for (const auto& s : d->active().sections()) {
            SectionInfo si = infoOf(s);
            if (!s.hidden && a) {
                if (!fr) fr = regen::sectionFrame(k, *a);
                if (auto t = regen::sectionRegion(k, regen::SectionModel::ofAssembly(*a, v.get()), *d, s, *fr); !t)
                    si.error = t.error();
            }
            out.push_back(std::move(si));
        }
        return out;
    }
    auto st = h.state(StateRef::final());
    std::optional<regen::SectionFrame> fr;
    for (const auto& s : d->active().sections()) {
        SectionInfo si = infoOf(s);
        if (!s.hidden) {
            if (!st) {
                si.error = st.error();
            } else {
                if (!fr) fr = regen::sectionFrame(k, **st);
                if (auto t = regen::sectionRegion(k, regen::SectionModel::ofPart(**st), *d, s, *fr); !t) si.error = t.error();
            }
        }
        out.push_back(std::move(si));
    }
    return out;
}

Result<std::optional<Error>> Sections::sectionStatus(const Json& def, const StateRef& ref) const {
    const ThemeHost h(*s_);
    const auto d = h.document();
    const kernel::Kernel& k = h.kernel();
    if (d->active().isAssembly()) {
        const regen::AssemblyPtr a = h.assembly();
        if (!a) return Error("API_STATE_UNAVAILABLE");
        const auto s = sectionFromDef(def);
        if (!s) return std::optional<Error>(invalidDefinition("section definition"));
        const auto v = h.assemblyVirtual();
        auto t = regen::sectionRegion(k, regen::SectionModel::ofAssembly(*a, v.get()), *d, *s, regen::sectionFrame(k, *a));
        if (!t) return std::optional<Error>(t.error());
        return std::optional<Error>();
    }
    auto st = h.state(ref);
    if (!st) return st.error();
    const auto s = sectionFromDef(def);
    if (!s) return std::optional<Error>(invalidDefinition("section definition"));
    auto t = regen::sectionRegion(k, regen::SectionModel::ofPart(**st), *d, *s, regen::sectionFrame(k, **st));
    if (!t) return std::optional<Error>(t.error());
    return std::optional<Error>();
}

Result<Plane> Sections::sectionPlane(const Json& def, const StateRef& ref) const {
    const ThemeHost h(*s_);
    auto st = h.state(ref);
    if (!st) return st.error();
    const auto s = sectionFromDef(def);
    if (!s || !s->plane) return Error("SECTION_BAD_REF").with("ref", std::string("plane"));
    return regen::sectionPlaneFromRef(h.kernel(), regen::SectionModel::ofPart(**st), *h.document(), *s);
}

bool Sections::cutAwayBySections(const std::vector<Json>& defs, const Point3& p, const std::string& face) const {
    const ThemeHost h(*s_);
    const auto d = h.document();
    const kernel::Kernel& k = h.kernel();
    const bool assemblyActive = d->active().isAssembly();
    const regen::AssemblyPtr a = assemblyActive ? h.assembly() : nullptr;
    std::string top = assemblyActive ? regen::topInstanceOf(face) : std::string();
    if (a)
        if (const auto r = regen::parseAssemblyRef(*a, face); r.entry) top = r.entry->path;
    std::shared_ptr<const regen::PartState> held;
    if (!assemblyActive)
        if (auto st = h.state(StateRef::final())) held = *st;
    const regen::PartState* part = held.get();
    if (assemblyActive ? !a : !part) return false;
    const auto v = assemblyActive ? h.assemblyVirtual() : nullptr;
    const regen::SectionModel m = assemblyActive ? regen::SectionModel::ofAssembly(*a, v.get()) : regen::SectionModel::ofPart(*part);
    std::optional<regen::SectionFrame> fr;
    bool any = false;
    for (const auto& def : defs) {
        const auto s = sectionFromDef(def);
        if (!s || !regen::sectionCutsEntry(*s, top, a.get())) continue;
        if (!fr) fr = assemblyActive ? regen::sectionFrame(k, *a) : regen::sectionFrame(k, *part);
        auto cut = regen::sectionCutsPoint(k, m, *d, *s, *fr, p, SECTION_CUT_POINT_EPS);
        if (!cut) continue;
        if (!*cut) return false;
        any = true;
    }
    return any;
}

namespace {

struct CutRequest {
    std::shared_ptr<const regen::PartState> state;
    int bodyIndex = -1;
    std::vector<doc::Section> active;
    std::shared_ptr<const doc::Document> doc;
    std::string key;
};

Result<CutRequest> prepareCut(ThemeHost& h, const std::string& bodyId, const StateRef& ref, const kernel::TessParams& params,
                              const std::vector<Json>& defs) {
    auto st = h.state(ref);
    if (!st) return st.error();
    const auto& bodies = (*st)->bodies;
    auto it = std::find_if(bodies.begin(), bodies.end(), [&](const regen::Body& b) { return b.id == bodyId; });
    if (it == bodies.end()) return notFound(bodyId);
    CutRequest r;
    r.state = *st;
    r.bodyIndex = int(it - bodies.begin());
    std::vector<doc::Section> all;
    for (const auto& def : defs)
        if (auto s = sectionFromDef(def)) all.push_back(*s);
    r.active = regen::activeSections(all, {});
    if (r.active.empty()) return r;
    if (!(params.chordTol >= kernel::KERNEL_MIN_CHORD && params.chordTol <= kernel::KERNEL_MAX_CHORD))
        return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("chordTol")).with("actual", params.chordTol);
    r.doc = h.document();
    Json key = Json::array();
    key.push_back(std::to_string(reinterpret_cast<uintptr_t>(r.state.get())));
    key.push_back(bodyId);
    key.push_back(params.angleTol);
    for (const auto& s : r.active) key.push_back(doc::sectionToJsonValue(s));
    key.push_back(std::string(r.doc->lengthUnit()) + "/" + r.doc->angleUnit());
    for (const auto& v : r.doc->variables()) key.push_back(v.name + "=" + v.expr);
    r.key = key.dump();
    return r;
}

Result<std::optional<exchange::BodyMesh>> cutMesh(const kernel::Kernel& k, const CutRequest& r, const kernel::TessParams& params) {
    const regen::SectionFrame fr = regen::sectionFrame(k, *r.state);
    std::vector<kernel::Shape> tools;
    for (const auto& s : r.active)
        if (auto t = regen::sectionRegion(k, regen::SectionModel::ofPart(*r.state), *r.doc, s, fr)) tools.push_back(*t);
    const auto cutAway = regen::commonCutAway(k, tools);
    if (!cutAway) return std::optional<exchange::BodyMesh>{};
    auto m = api::sectionedBodyMesh(k, *r.state, r.bodyIndex, {*cutAway}, params);
    if (!m) return m.error();
    return std::optional<exchange::BodyMesh>(std::move(*m));
}

struct MeshJob {
    std::string key;
    double chordTol = 0;
    struct Result_ {
        std::mutex mu;
        std::optional<Result<std::optional<exchange::BodyMesh>>> value;
    };
    std::shared_ptr<Result_> result = std::make_shared<Result_>();
    std::shared_ptr<Cancel> cancel;
};

struct MeshJobs : ThemeData {
    std::map<std::string, MeshJob> bySlot;
    std::map<std::string, std::pair<std::string, exchange::BodyMesh>> shown;
    void cancelAll() {
        for (auto& [slot, j] : bySlot)
            if (j.cancel) j.cancel->requested = true;
        bySlot.clear();
        shown.clear();
    }
    void sessionClosing() override { cancelAll(); }
};

constexpr const char* MESH_JOBS = "sections.meshJobs";

MeshJobs& meshJobs(ThemeHost& h) {
    return static_cast<MeshJobs&>(h.themeData(MESH_JOBS, [] { return std::make_unique<MeshJobs>(); }));
}

struct MeshJobsHooks {
    MeshJobsHooks() {
        ThemeSessionHooks hooks;
        hooks.theme = MESH_JOBS;
        hooks.documentReplaced = [](Session& s) {
            if (auto* d = ThemeHost(s).themeData(MESH_JOBS)) static_cast<MeshJobs*>(d)->cancelAll();
        };
        registerThemeSessionHooks(std::move(hooks));
    }
    ~MeshJobsHooks() { unregisterThemeSessionHooks(MESH_JOBS); }
} meshJobsHooks;

}

Result<exchange::BodyMesh> Sections::sectionTessellation(const std::string& bodyId, const StateRef& ref,
                                                         const kernel::TessParams& params, const std::vector<Json>& defs,
                                                         double acceptChordTol) {
    ThemeHost h(*s_);
    auto r = prepareCut(h, bodyId, ref, params, defs);
    if (!r) return r.error();
    if (r->active.empty()) return h.tessellation(bodyId, ref, params, acceptChordTol);
    if (auto c = h.sectionMeshCached(r->key, params.chordTol, acceptChordTol)) return *c;
    auto m = cutMesh(h.kernel(), *r, params);
    if (!m) return m.error();
    if (!*m) return h.tessellation(bodyId, ref, params, acceptChordTol);
    h.putSectionMesh(r->key, params.chordTol, **m);
    return std::move(**m);
}

Result<SectionMesh> requestSectionTessellation(Session& s, const std::string& bodyId, const StateRef& ref, const kernel::TessParams& params,
                                               const std::vector<Json>& defs, double acceptChordTol) {
    ThemeHost h(s);
    auto r = prepareCut(h, bodyId, ref, params, defs);
    if (!r) return r.error();
    auto plain = [&](bool ready) -> Result<SectionMesh> {
        auto m = h.tessellation(bodyId, ref, params, acceptChordTol);
        if (!m) return m.error();
        return SectionMesh{std::move(*m), ready};
    };
    if (r->active.empty()) return plain(true);
    MeshJobs& jobs = meshJobs(h);
    const std::string slot = bodyId + "|" + std::to_string(int(ref.kind)) + "|" + ref.id;
    auto readyMesh = [&](exchange::BodyMesh m) -> Result<SectionMesh> {
        auto& sh = jobs.shown[slot];
        if (sh.first != r->key) sh = {r->key, m};
        return SectionMesh{std::move(m), true};
    };
    if (auto c = h.sectionMeshCached(r->key, params.chordTol, acceptChordTol)) return readyMesh(std::move(*c));
    auto waiting = [&]() -> Result<SectionMesh> {
        if (auto it = jobs.shown.find(slot); it != jobs.shown.end()) return SectionMesh{it->second.second, false};
        return plain(false);
    };
    if (auto it = jobs.bySlot.find(slot); it != jobs.bySlot.end()) {
        if (it->second.key == r->key && it->second.chordTol == params.chordTol) {
            std::optional<Result<std::optional<exchange::BodyMesh>>> done;
            {
                std::lock_guard lk(it->second.result->mu);
                done = it->second.result->value;
            }
            if (!done) return waiting();
            jobs.bySlot.erase(it);
            if (!*done) return done->error();
            if (!**done) return plain(true);
            h.putSectionMesh(r->key, params.chordTol, ***done);
            return readyMesh(std::move(***done));
        }
        if (it->second.cancel) it->second.cancel->requested = true;
        jobs.bySlot.erase(it);
    }
    MeshJob job;
    job.key = r->key;
    job.chordTol = params.chordTol;
    const kernel::Kernel* k = &h.kernel();
    job.cancel = h.runInBackground([k, req = *r, params, out = job.result](const Cancel*) {
        auto m = cutMesh(*k, req, params);
        std::lock_guard lk(out->mu);
        out->value = std::move(m);
    });
    jobs.bySlot.emplace(slot, std::move(job));
    return waiting();
}

int pendingSectionMeshes(const Session& s) {
    auto* d = ThemeHost(const_cast<Session&>(s)).themeData(MESH_JOBS);
    return d ? int(static_cast<MeshJobs*>(d)->bySlot.size()) : 0;
}

}
