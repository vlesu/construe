// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/core.h"
#include "api/theme_host.h"
#include "api_assembly/assembly.h"

#include "api/document_read.h"
#include "api/errors.h"
#include "api/units.h"
#include "base_util/files.h"
#include "doc/document_io.h"
#include "doc/element_copy.h"
#include "doc/traverse.h"
#include "io_mesh/atomic_file.h"
#include "io_mesh/body_mesh.h"
#include "version/version.h"
#include "regen/rebuild.h"
#include "regen/part_queries.h"
#include "regen/public_constants.h"
#include "regen/connections.h"
#include "regen/frame_profile.h"
#include "expr/expression.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <functional>
#include <map>
#include <set>

namespace construe::api {

std::optional<std::vector<doc::FrozenInstance>> contextSnapshot(const doc::Document& nd, const doc::Element& p);

namespace {

constexpr int PACK_MAX_LOCALIZE = 256;

const doc::DrawingView* baseOf(const doc::Element& drawing, const std::string& viewId, int depth = 0) {
    if (depth > 64) return nullptr;
    for (const auto& sh : drawing.sheets())
        for (const auto& v : sh.views())
            if (v.id() == viewId) return v.kind() == "base" ? &v : baseOf(drawing, v.parent(), depth + 1);
    return nullptr;
}

doc::DrawingView* findView(doc::Element& drawing, const std::string& id) {
    for (auto& sh : drawing.sheets())
        for (auto& v : sh.views())
            if (v.id() == id) return &v;
    return nullptr;
}

bool insertable(const std::string& kind) { return kind == "part" || kind == "body" || kind == "assembly"; }

doc::CopyOptions makeCopyOptions(const std::string& source, const std::string& own, const std::string& root, bool copyDeps) {
    doc::CopyOptions o;
    o.snapshot = [](const doc::Document& d, const doc::Element& p) { return contextSnapshot(d, p); };
    o.convertUnits = [](std::string& text, doc::ExprDim dim, const doc::Document& from, const doc::Document& to) {
        convertUnitless(text, dim, from, to);
    };
    o.roots = {root};
    o.copyDependencies = copyDeps;
    const std::string dir = regen::parentDir(own);
    if (!own.empty() && !source.empty()) o.sourceLink = relativeU8(source, dir);
    o.rebase = [source, own, dir](const std::string& file) -> std::optional<std::string> {
        if (own.empty()) return std::nullopt;
        const std::string abs = regen::linkPath(regen::parentDir(source), file);
        if (abs == own) return std::string();
        return relativeU8(abs, dir);
    };
    return o;
}

std::string specKey(const std::string& refFile, const std::string& refElement) {
    return refFile.empty() ? refElement : refFile + "#" + refElement;
}

void followSpecRowKey(doc::Document& nd, const std::string& asmId, const std::string& oldKey, const std::string& newKey,
                      bool keepOld) {
    if (oldKey == newKey) return;
    for (auto& el : nd.elements()) {
        if (!el.isSpecification() || el.specAssembly() != asmId) continue;
        auto& rows = el.specRows();
        const auto keyIs = [](const Json& r, const std::string& k) {
            return r.is_object() && r.contains("key") && r["key"].is_string() && r["key"].get<std::string>() == k;
        };
        if (std::any_of(rows.begin(), rows.end(), [&](const Json& r) { return keyIs(r, newKey); })) continue;
        const auto it = std::find_if(rows.begin(), rows.end(), [&](const Json& r) { return keyIs(r, oldKey); });
        if (it == rows.end()) continue;
        Json moved = *it;
        moved["key"] = newKey;
        if (keepOld) rows.push_back(std::move(moved));
        else *it = std::move(moved);
    }
}

bool othersRefer(const doc::Element& a, const std::string& except, const std::string& refFile, const std::string& refElement) {
    return std::any_of(a.instances().begin(), a.instances().end(), [&](const doc::Instance& x) {
        return x.id() != except && x.refFile() == refFile && x.refElement() == refElement;
    });
}

bool othersReferInTree(const doc::Document& nd, const std::string& top, const std::string& owner, const std::string& except,
                       const std::string& refFile, const std::string& refElement) {
    std::set<std::string> seen;
    std::function<bool(const std::string&)> walk = [&](const std::string& asmId) {
        if (!seen.insert(asmId).second) return false;
        const int i = nd.elementIndex(asmId);
        if (i < 0 || !nd.elements()[size_t(i)].isAssembly()) return false;
        for (const auto& x : nd.elements()[size_t(i)].instances()) {
            if (asmId == owner && x.id() == except) continue;
            if (x.refFile() == refFile && x.refElement() == refElement) return true;
            if (x.refFile().empty() && walk(x.refElement())) return true;
        }
        return false;
    };
    return walk(top);
}

std::vector<std::string> assembliesAbove(const doc::Document& nd, const std::string& asmId) {
    std::vector<std::string> out;
    for (const auto& el : nd.elements()) {
        if (!el.isAssembly() || el.id() == asmId) continue;
        std::set<std::string> seen;
        std::function<bool(const std::string&)> reaches = [&](const std::string& id) {
            if (!seen.insert(id).second) return false;
            const int i = nd.elementIndex(id);
            if (i < 0 || !nd.elements()[size_t(i)].isAssembly()) return false;
            for (const auto& x : nd.elements()[size_t(i)].instances())
                if (x.refFile().empty() && (x.refElement() == asmId || reaches(x.refElement()))) return true;
            return false;
        };
        if (reaches(el.id())) out.push_back(el.id());
    }
    return out;
}

void followSpecRowKeyAbove(doc::Document& nd, const std::string& owner, const std::string& except, const std::string& refFile,
                           const std::string& refElement, const std::string& newKey, bool copyWhenReferred) {
    for (const auto& top : assembliesAbove(nd, owner)) {
        const bool referred = othersReferInTree(nd, top, owner, except, refFile, refElement);
        if (referred && !copyWhenReferred) continue;
        followSpecRowKey(nd, top, specKey(refFile, refElement), newKey, referred);
    }
}

void rewriteInstanceRefs(doc::Document& nd, const std::string& asmId, const std::string& id,
                         const std::function<std::string(const std::string&)>& fn);

Result<std::string> localizeInstanceIn(doc::Document& nd, const std::string asmId, const std::string id, const std::string own) {
    const int ai = nd.elementIndex(asmId);
    if (ai < 0) return notFound(asmId);
    const doc::Instance* in = nullptr;
    for (const auto& x : nd.elements()[size_t(ai)].instances())
        if (x.id() == id) in = &x;
    if (!in) return notFound(id);
    if (in->refFile().empty() || doc::isLibraryRef(in->refFile())) return badArg("ref");
    const std::string oldFile = in->refFile(), oldElement = in->refElement();
    const std::string dir = regen::parentDir(own);
    const std::string abs = regen::linkPath(dir, in->refFile());
    const std::string sourceRoot = in->refElement();
    std::string local;
    std::optional<doc::CopyResult> copy;
    std::optional<doc::Document> src;
    if (abs == own) {
        local = sourceRoot;
    } else {
        auto rd = readDocument(abs);
        if (!rd) return rd.error();
        src = std::move(*rd);
        doc::CopyOptions o = makeCopyOptions(abs, own, sourceRoot, true);
        o.dedupeRoots = true;
        for (const auto& ov : in->overrides()) o.usedIds.push_back(ov.variable);
        for (const auto& vr : in->variantRows()) o.usedIds.push_back(vr.table);
        auto r = doc::copyElements(nd, *src, o);
        if (!r) return r.error();
        copy = std::move(*r);
        nd = std::move(copy->document);
        local = copy->roots.at(0);
    }
    doc::Element& a = nd.elements()[size_t(nd.elementIndex(asmId))];
    for (auto& x : a.instances()) {
        if (x.id() != id) continue;
        x.refFile().clear();
        x.refElement() = local;
        if (copy) {
            for (auto& ov : x.overrides())
                if (auto it = copy->ids.find(ov.variable); it != copy->ids.end()) ov.variable = it->second;
            for (auto& vr : x.variantRows())
                if (auto it = copy->ids.find(vr.table); it != copy->ids.end()) vr.table = it->second;
        }
    }
    if (copy) {
        const auto fn = [&](const std::string& rest) { return doc::rewriteReference(rest, *src, sourceRoot, *copy); };
        rewriteInstanceRefs(nd, asmId, id, fn);
        Json ids = Json::object();
        for (const auto& [from, to] : copy->ids) ids[from] = to;
        nd.elements()[size_t(nd.elementIndex(local))].origin() = Json{{"file", oldFile}, {"element", oldElement}, {"ids", ids}};
    }
    followSpecRowKey(nd, asmId, specKey(oldFile, oldElement), specKey("", local),
                     othersRefer(nd.elements()[size_t(nd.elementIndex(asmId))], id, oldFile, oldElement));
    followSpecRowKeyAbove(nd, asmId, id, oldFile, oldElement, specKey("", local), true);
    return local;
}

void rewriteInstanceRefs(doc::Document& nd, const std::string& asmId, const std::string& id,
                         const std::function<std::string(const std::string&)>& fn) {
    {
        for (auto& el : nd.elements()) {
            const bool owner = el.id() == asmId;
            const bool context = el.context() && !el.context()->detached() && el.context()->assembly() == asmId;
            bool drawing = false;
            for (const auto& sh : el.sheets())
                for (const auto& v : sh.views())
                    if (v.kind() == "base" && v.refFile().empty() && v.refElement() == asmId) drawing = true;
            if (!owner && !context && !drawing) continue;
            if (drawing && !owner && !context) {
                for (auto& sh : el.sheets())
                    for (auto& dim : sh.dimensions()) {
                        const doc::DrawingView* b = baseOf(el, dim.view);
                        if (!b || !b->refFile().empty() || b->refElement() != asmId) continue;
                        Json j = doc::dimensionToJsonValue(dim);
                        doc::rewritePrefixed(j["refs"], id, fn);
                        dim = doc::dimensionFromJsonValue(j);
                    }
                continue;
            }
            std::vector<std::string> rewritten;
            const std::string prefix = id + "/";
            if (owner)
                doc::rewriteInstanceReferences(el, [&](const doc::InstanceRefAt& at) -> std::optional<std::string> {
                    if (at.value.compare(0, prefix.size(), prefix) != 0) return std::nullopt;
                    rewritten.push_back(prefix + fn(at.value.substr(prefix.size())));
                    return std::string(1, '\x01') + std::to_string(rewritten.size() - 1);
                });
            Json j = doc::elementToJsonValue(el);
            doc::rewritePrefixed(j, id, fn);
            el = doc::elementFromJsonValue(j);
            if (!rewritten.empty())
                doc::rewriteInstanceReferences(el, [&](const doc::InstanceRefAt& at) -> std::optional<std::string> {
                    if (at.value.empty() || at.value[0] != '\x01') return std::nullopt;
                    return rewritten.at(size_t(std::stoul(at.value.substr(1))));
                });
        }
    }
}

Result<std::string> localizeViewIn(doc::Document& nd, const std::string drawingId, const std::string id, const std::string own) {
    const int di = nd.elementIndex(drawingId);
    if (di < 0) return notFound(drawingId);
    doc::DrawingView* v = findView(nd.elements()[size_t(di)], id);
    if (!v) return notFound(id);
    if (v->kind() != "base" || v->refFile().empty()) return badArg("ref");
    const std::string abs = regen::linkPath(regen::parentDir(own), v->refFile());
    const std::string sourceRoot = v->refElement();
    if (abs == own) {
        v->refFile().clear();
        return sourceRoot;
    }
    auto src = readDocument(abs);
    if (!src) return src.error();
    doc::CopyOptions o = makeCopyOptions(abs, own, sourceRoot, true);
    o.dedupeRoots = true;
    auto r = doc::copyElements(nd, *src, o);
    if (!r) return r.error();
    nd = std::move(r->document);
    const std::string local = r->roots.at(0);
    doc::Element& drawing = nd.elements()[size_t(nd.elementIndex(drawingId))];
    findView(drawing, id)->refFile().clear();
    findView(drawing, id)->refElement() = local;
    for (auto& sh : drawing.sheets())
        for (auto& dim : sh.dimensions()) {
            const doc::DrawingView* b = baseOf(drawing, dim.view);
            if (!b || b->id() != id) continue;
            for (auto& ref : dim.refs) {
                ref.name = doc::rewriteReference(ref.name, *src, sourceRoot, *r);
                if (!ref.name2.empty()) ref.name2 = doc::rewriteReference(ref.name2, *src, sourceRoot, *r);
            }
        }
    return local;
}

Status localizeFiles(doc::Document& nd, const std::vector<std::string>& ids, const std::string& own) {
    for (int step = 0;; ++step) {
        std::vector<std::string> closure;
        for (const auto& id : ids) {
            for (const auto& d : doc::allDependencies(nd, id)) closure.push_back(d);
            closure.push_back(id);
        }
        std::string owner, ref;
        for (const auto& eid : closure) {
            const int ei = nd.elementIndex(eid);
            if (ei < 0) continue;
            for (const auto& x : nd.elements()[size_t(ei)].instances())
                if (owner.empty() && !x.refFile().empty() && !doc::isLibraryRef(x.refFile())) owner = eid, ref = x.id();
            if (!owner.empty()) break;
        }
        if (owner.empty()) return okStatus();
        if (step >= PACK_MAX_LOCALIZE) return Error("ASM_CYCLE").with("ids", std::vector<std::string>{owner, ref});
        auto inner = localizeInstanceIn(nd, owner, ref, own);
        if (!inner) return inner.error();
    }
}

bool identifier(const std::string& n) {
    if (n.empty() || !(std::isalpha(static_cast<unsigned char>(n[0])) || n[0] == '_')) return false;
    return std::all_of(n.begin(), n.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; });
}

void separatePastedQualifiers(doc::Document& nd, const doc::Document& before, const doc::Document& src, const doc::CopyResult& r) {
    std::set<std::string> oldElements, oldVariables, oldTables, taken, ids;
    for (const auto& el : before.elements()) {
        oldElements.insert(el.id());
        for (const auto& in : el.instances()) taken.insert(in.name());
    }
    for (const auto& v : before.variables()) oldVariables.insert(v.id);
    for (const auto& t : before.variantTables()) oldTables.insert(t.id);
    for (const auto& el : nd.elements())
        for (const auto& in : el.instances()) ids.insert(in.id());
    std::set<std::string> allNames;
    for (const auto& el : nd.elements())
        for (const auto& in : el.instances()) allNames.insert(in.name());
    std::map<std::string, std::string> sourceOf;
    for (const auto& [from, to] : r.ids) sourceOf[to] = from;
    const auto srcQ = regen::instanceQualifiers(src);
    std::map<std::string, std::string> qBefore;
    bool renamed = false;
    for (auto& el : nd.elements()) {
        if (oldElements.count(el.id())) continue;
        for (auto& in : el.instances()) {
            if (auto s = sourceOf.find(in.id()); s != sourceOf.end())
                if (auto q = srcQ.find(s->second); q != srcQ.end()) qBefore[in.id()] = q->second == s->second ? in.id() : q->second;
            const bool clash = identifier(in.name()) && (taken.count(in.name()) || (ids.count(in.name()) && in.name() != in.id()));
            if (clash) {
                int n = 2;
                while (allNames.count(in.name() + "_" + std::to_string(n)) || ids.count(in.name() + "_" + std::to_string(n))) ++n;
                in.name() += "_" + std::to_string(n);
                allNames.insert(in.name());
                renamed = true;
            }
            taken.insert(in.name());
        }
    }
    if (!renamed) return;
    const auto after = regen::instanceQualifiers(nd);
    std::map<std::string, std::string> changed;
    for (const auto& [inst, q] : qBefore)
        if (auto it = after.find(inst); it != after.end() && it->second != q) changed[q] = it->second;
    if (changed.empty()) return;
    const auto fn = [&](const std::string& n) -> std::optional<std::string> {
        const size_t dot = n.find('.');
        if (dot == std::string::npos) return std::nullopt;
        auto it = changed.find(n.substr(0, dot));
        if (it == changed.end()) return std::nullopt;
        return it->second + n.substr(dot);
    };
    doc::Document part;
    for (const auto& v : nd.variables())
        if (!oldVariables.count(v.id)) part.variables().push_back(v);
    for (const auto& t : nd.variantTables())
        if (!oldTables.count(t.id)) part.variantTables().push_back(t);
    for (const auto& el : nd.elements())
        if (!oldElements.count(el.id())) part.elements().push_back(el);
    doc::visitExpressions(part, [&](std::string& t, doc::ExprDim) { t = expr::renameReferences(t, fn); });
    for (auto& v : nd.variables())
        for (const auto& p : part.variables())
            if (p.id == v.id) v = p;
    for (auto& t : nd.variantTables())
        for (const auto& p : part.variantTables())
            if (p.id == t.id) t = p;
    for (auto& el : nd.elements())
        for (const auto& p : part.elements())
            if (p.id() == el.id()) el = p;
}

}

Result<Json> AssemblyApi::copyElement(const std::string& id, const std::vector<std::string>& others) const {
    const doc::Document& d = self().doc();
    std::vector<std::string> ids{id};
    ids.insert(ids.end(), others.begin(), others.end());
    std::vector<int> picked;
    for (const auto& id : ids) {
        const int i = d.elementIndex(id);
        if (i < 0) return notFound(id);
        if (d.elements()[size_t(i)].isSpecification()) continue;
        if (std::find(picked.begin(), picked.end(), i) == picked.end()) picked.push_back(i);
    }
    if (picked.empty()) return badArg("element");
    std::sort(picked.begin(), picked.end());
    Json elements = Json::array();
    std::set<std::string> roots, deps;
    for (int i : picked) roots.insert(d.elements()[size_t(i)].id());
    for (int i : picked) {
        const doc::Element& e = d.elements()[size_t(i)];
        elements.push_back(Json{{"element", e.id()}, {"kind", e.kind()}, {"name", e.name()}});
        for (const auto& dep : doc::allDependencies(d, e.id()))
            if (!roots.count(dep)) deps.insert(dep);
    }
    return Json{{"format", "construe-element"},
                {"version", 2},
                {"source", self().selfPath()},
                {"elements", elements},
                {"dependencies", deps.size()},
                {"document", doc::documentToJsonValue(d)}};
}

Result<std::string> AssemblyApi::pasteElement(const Json& data, const std::string& mode, bool withFiles) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (self().ctx_) return Error("API_SKETCH_OPEN").with("id", *self().ctx_);
    if (mode != "copy" && mode != "link") return badArg("mode");
    if (!data.is_object() || data.value("format", std::string()) != "construe-element" || !data.contains("document") ||
        !data["document"].is_object() || !data.contains("source") || !data["source"].is_string())
        return badArg("data");
    std::vector<std::string> roots;
    const int version = data.value("version", 0);
    if (version == 1) {
        if (!data.contains("element") || !data["element"].is_string()) return badArg("data");
        roots.push_back(data["element"].get<std::string>());
    } else if (version == 2) {
        if (!data.contains("elements") || !data["elements"].is_array() || data["elements"].empty()) return badArg("data");
        for (const auto& x : data["elements"]) {
            if (!x.is_object() || !x.contains("element") || !x["element"].is_string()) return badArg("data");
            roots.push_back(x["element"].get<std::string>());
        }
    } else {
        return badArg("data");
    }
    auto src = readDocumentData(data["document"]);
    if (!src) return badArg("data");
    const std::string source = data["source"].get<std::string>().empty() ? std::string() : absoluteU8(data["source"]);
    const std::string own = self().selfPath();
    doc::CopyOptions o = makeCopyOptions(source, own, roots.front(), mode == "copy");
    o.roots = roots;
    o.sameDocument = !own.empty() && source == own;
    auto r = doc::copyElements(self().doc(), *src, o);
    if (!r) return r.error();
    doc::Document nd = std::move(r->document);
    const std::string id = r->roots.at(0);
    separatePastedQualifiers(nd, self().doc(), *src, *r);
    if (withFiles && mode == "copy") {
        if (auto s = localizeFiles(nd, r->roots, own); !s) return s.error();
        if (auto s = doc::validate(nd); !s) return s.error();
    }
    nd.activeElement() = id;
    if (auto s = self().commit(std::move(nd), "undo.pasteElement", {}, id); !s) return s.error();
    return id;
}

Result<std::string> AssemblyApi::localizeInstance(const std::string& id, bool withFiles) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireAssembly(); !s) return s.error();
    self().syncAssemblyPositions();
    doc::Document nd = self().doc();
    auto local = localizeInstanceIn(nd, nd.active().id(), id, self().selfPath());
    if (!local) return local.error();
    if (withFiles)
        if (auto s = localizeFiles(nd, {*local}, self().selfPath()); !s) return s.error();
    if (auto s = doc::validate(nd); !s) return s.error();
    if (auto s = self().commit(std::move(nd), "undo.localize", {}, id); !s) return s.error();
    return *local;
}

Result<std::string> AssemblyApi::localizeView(const std::string& id) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireDrawing(); !s) return s.error();
    doc::Document nd = self().doc();
    auto local = localizeViewIn(nd, nd.active().id(), id, self().selfPath());
    if (!local) return local.error();
    if (auto s = doc::validate(nd); !s) return s.error();
    if (auto s = self().commit(std::move(nd), "undo.localize", {}, id); !s) return s.error();
    return *local;
}

Result<Json> AssemblyApi::packElements(const std::vector<std::string>& roots, const std::string& path0) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (path0.empty()) return badArg("path");
    auto out = ThemeHost(s_).outputPath(path0);
    if (!out) return out.error();
    const std::string& path = *out;
    const std::string own = self().selfPath();
    const std::string target = absoluteU8(path);
    if (!own.empty() && absoluteU8(own) == target) return badArg("path");
    if (roots.empty()) return badArg("roots");
    self().syncAssemblyPositions();
    const doc::Document& src = self().doc();
    std::vector<std::string> picked;
    for (const auto& id : roots) {
        const int i = src.elementIndex(id);
        if (i < 0) return notFound(id);
        if (src.elements()[size_t(i)].isSpecification()) return badArg("element");
        if (std::find(picked.begin(), picked.end(), id) == picked.end()) picked.push_back(id);
    }
    std::set<std::string> models;
    for (const auto& id : picked) {
        if (src.elements()[size_t(src.elementIndex(id))].isDrawing()) continue;
        models.insert(id);
        for (const auto& d : doc::allDependencies(src, id)) models.insert(d);
    }
    int drawings = 0;
    for (const auto& el : src.elements()) {
        if (!el.isDrawing() || std::find(picked.begin(), picked.end(), el.id()) != picked.end()) continue;
        int baseViews = 0;
        bool all = true;
        for (const auto& sh : el.sheets())
            for (const auto& v : sh.views()) {
                if (v.kind() != "base") continue;
                ++baseViews;
                if (!v.refFile().empty() || !models.count(v.refElement())) all = false;
            }
        if (baseViews > 0 && all) {
            picked.push_back(el.id());
            ++drawings;
        }
    }
    doc::Document t;
    t.schemaRevision() = src.schemaRevision();
    t.lengthUnit() = src.lengthUnit();
    t.angleUnit() = src.angleUnit();
    t.sketchGridStep() = src.sketchGridStep();
    t.counters() = src.counters();
    t.elementGroups() = src.elementGroups();
    doc::CopyOptions o = makeCopyOptions(own, target, picked.front(), true);
    o.roots = picked;
    o.sourceLink.clear();
    auto r = doc::copyElements(t, src, o);
    if (!r) return r.error();
    t = std::move(r->document);
    for (auto& el : t.elements()) el.group().clear();
    t.elementGroups().clear();
    std::vector<std::string> rootCopies(r->roots.begin(), r->roots.begin() + std::ptrdiff_t(picked.size() - size_t(drawings)));
    std::vector<std::string> files;
    for (int step = 0;; ++step) {
        std::string owner, ref;
        bool view = false;
        for (const auto& el : t.elements()) {
            for (const auto& x : el.instances())
                if (owner.empty() && !x.refFile().empty() && !doc::isLibraryRef(x.refFile())) owner = el.id(), ref = x.id(), view = false;
            for (const auto& sh : el.sheets())
                for (const auto& v : sh.views())
                    if (owner.empty() && v.kind() == "base" && !v.refFile().empty() && !doc::isLibraryRef(v.refFile()))
                        owner = el.id(), ref = v.id(), view = true;
            if (!owner.empty()) break;
        }
        if (owner.empty()) break;
        if (step >= PACK_MAX_LOCALIZE) return Error("ASM_CYCLE").with("ids", std::vector<std::string>{owner, ref});
        std::string file;
        const doc::Element& el = t.elements()[size_t(t.elementIndex(owner))];
        for (const auto& x : el.instances())
            if (x.id() == ref) file = x.refFile();
        for (const auto& sh : el.sheets())
            for (const auto& v : sh.views())
                if (v.id() == ref) file = v.refFile();
        const std::string abs = regen::linkPath(regen::parentDir(target), file);
        auto local = view ? localizeViewIn(t, owner, ref, target) : localizeInstanceIn(t, owner, ref, target);
        if (!local) return local.error();
        if (std::find(files.begin(), files.end(), abs) == files.end()) files.push_back(abs);
    }
    {
        std::vector<doc::Element> first, rest;
        for (const auto& id : r->roots)
            if (const int i = t.elementIndex(id); i >= 0) first.push_back(t.elements()[size_t(i)]);
        for (const auto& el : t.elements())
            if (std::find(r->roots.begin(), r->roots.end(), el.id()) == r->roots.end()) rest.push_back(el);
        first.insert(first.end(), rest.begin(), rest.end());
        t.elements() = std::move(first);
    }
    t.activeElement() = rootCopies.empty() ? r->roots.front() : rootCopies.front();
    if (auto s = doc::validate(t); !s) return s.error();
    t.savedBy() = doc::SavedBy{"construe", construe::version::number()};
    if (auto s = exchange::writeFileAtomic(target, doc::serialize(t)); !s) return s.error();
    Json rootsJson = Json::array();
    for (const auto& id : r->roots) rootsJson.push_back(id);
    return Json{{"path", target}, {"elements", t.elements().size()}, {"roots", rootsJson}, {"drawings", drawings}, {"files", files}};
}

Status AssemblyApi::replaceInstance(const std::string& id, const Json& ref) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s.error();
    self().syncAssemblyPositions();
    bool found = false;
    for (const auto& x : self().doc().active().instances()) found = found || x.id() == id;
    if (!found) return notFound(id);
    auto rr = resolveRef(ref, true);
    if (!rr) return rr.error();
    if (!insertable(rr->kind)) return Error("API_NOT_COMPONENT").with("id", rr->element);
    doc::Document nd = self().doc();
    int back = -1;
    for (auto& x : nd.active().instances()) {
        if (x.id() != id) continue;
        if (!othersRefer(nd.active(), id, x.refFile(), x.refElement()))
            followSpecRowKey(nd, nd.active().id(), specKey(x.refFile(), x.refElement()), specKey(rr->file, rr->element), false);
        followSpecRowKeyAbove(nd, nd.active().id(), id, x.refFile(), x.refElement(), specKey(rr->file, rr->element), false);
        const bool otherDocument = x.refFile() != rr->file;
        if (otherDocument || x.refElement() != rr->element) x.form().clear();
        if (x.refFile().empty() && !rr->file.empty())
            if (const int ci = nd.elementIndex(x.refElement()); ci >= 0)
                if (const auto& o = nd.elements()[size_t(ci)].origin();
                    o && o->value("file", std::string()) == rr->file && o->value("element", std::string()) == rr->element)
                    back = ci;
        x.refFile() = rr->file;
        x.refElement() = rr->element;
        if (otherDocument) {
            x.overrides().clear();
            x.variantRows().clear();
        }
    }
    if (back >= 0) {
        const doc::Element& copyEl = nd.elements()[size_t(back)];
        doc::CopyResult inv;
        for (const auto& [from, to] : (*copyEl.origin())["ids"].items())
            if (to.is_string() && !inv.ids.count(to.get<std::string>())) inv.ids[to.get<std::string>()] = from;
        const doc::Document here = nd;
        const std::string copyId = copyEl.id();
        rewriteInstanceRefs(nd, nd.active().id(), id, [&](const std::string& rest) { return doc::rewriteReference(rest, here, copyId, inv); });
    }
    return self().commit(std::move(nd), "undo.replaceRef", {}, id);
}

Status AssemblyApi::replaceView(const std::string& id, const Json& ref) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireDrawing(); !s) return s.error();
    doc::Document nd = self().doc();
    doc::DrawingView* v = findView(nd.active(), id);
    if (!v) return notFound(id);
    if (v->kind() != "base") return badArg("id");
    auto rr = resolveRef(ref, false);
    if (!rr) return rr.error();
    if (!insertable(rr->kind)) return Error("API_NOT_COMPONENT").with("id", rr->element);
    v->refFile() = rr->file;
    v->refElement() = rr->element;
    return self().commit(std::move(nd), "undo.replaceRef", {}, id);
}

}
