// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/export_common.h"

#include "api/model_lookup.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"
#include "io_mesh/mesh_files.h"
#include "io_mesh/atomic_file.h"
#include "io_mesh/body_mesh.h"
#include "io_mesh/zip.h"
#include "io_mesh/exchange_report.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "base_geom/approx.h"
#include "base_json/json.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "kernel/kernel_fwd.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"

#include <algorithm>
#include <cctype>

namespace construe::api {

std::optional<std::string> partColor(const doc::Element& el) {
    if (el.color()) return *el.color();
    if (el.material() && el.material()->contains("color")) return (*el.material())["color"].get<std::string>();
    return std::nullopt;
}

std::vector<ResolvedFaceColor> resolvedFaceColors(const doc::Element& el, const regen::PartState& st) {
    std::vector<ResolvedFaceColor> out;
    for (const auto& [face, color] : el.faceColors()) {
        const auto rr = naming::resolve(face, naming::EntityKind::Face, st.names);
        if (naming::refFate(rr, true) != naming::RefFate::Resolved) continue;
        for (const auto& e : rr.entities) {
            const auto& fe = st.names.faces.at(e.index);
            out.push_back({fe.body, fe.face, fe.full, color});
        }
    }
    return out;
}

std::string instanceBaseName(const std::string& instanceName) {
    std::string base = instanceName;
    if (const auto lt = base.rfind(" <"); lt != std::string::npos && !base.empty() && base.back() == '>') base = base.substr(0, lt);
    return base;
}

std::string VariantKeys::of(const std::string& partKey, uint64_t stateKey) {
    auto& v = seen_[partKey];
    auto it = std::find(v.begin(), v.end(), stateKey);
    if (it == v.end()) it = v.insert(v.end(), stateKey);
    const size_t n = size_t(it - v.begin());
    return n == 0 ? partKey : partKey + "~" + std::to_string(n + 1);
}

regen::Motion3 assembledWorld(const regen::AssemblyState& a, const regen::InstanceEntry& e) {
    if (a.explodedMove.empty()) return e.world;
    return regen::inverse(a.explodedMoveOf(e.path)) * e.world;
}

regen::Motion3 outputWorld(const regen::AssemblyState& a, const regen::InstanceEntry& e, bool asShown) {
    return asShown ? e.world : assembledWorld(a, e);
}

std::string exclusionReason(const regen::AssemblyState& a, const regen::InstanceEntry& e) {
    if (e.suppressed) return "instanceSuppressed";
    if (e.error) return "instanceError";
    for (size_t p = e.path.find('/'); p != std::string::npos; p = e.path.find('/', p + 1))
        if (const auto* x = a.find(e.path.substr(0, p)); x && (x->suppressed || x->error)) return "ancestorExcluded";
    if (e.kind != "assembly" && !e.state) return "noState";
    return {};
}

namespace {

const doc::Instance* documentInstance(const doc::Document& d, const regen::AssemblyState& a, const regen::LinkMap* links,
                                      const regen::InstanceEntry& e) {
    const size_t slash = e.path.rfind('/');
    if (slash == std::string::npos) return findInstance(d.active(), e.instance);
    const regen::InstanceEntry* parent = a.find(e.path.substr(0, slash));
    if (!parent) return nullptr;
    const doc::Element* pe = entryElement(d, links, *parent);
    return pe ? findInstance(*pe, e.instance) : nullptr;
}

}

std::optional<std::string> instanceColor(const doc::Document& d, const regen::AssemblyState& a, const regen::LinkMap* links,
                                         const regen::InstanceEntry& e) {
    std::vector<const regen::InstanceEntry*> chain;
    for (size_t p = e.path.find('/'); p != std::string::npos; p = e.path.find('/', p + 1))
        if (const auto* x = a.find(e.path.substr(0, p))) chain.push_back(x);
    chain.push_back(&e);
    for (const regen::InstanceEntry* x : chain) {
        for (int guard = 0; x && guard < 64; ++guard) {
            if (const doc::Instance* in = documentInstance(d, a, links, *x); in && in->color()) return in->color();
            if (x->copyOf.empty()) break;
            x = a.find(x->copyOf);
        }
    }
    return std::nullopt;
}

bool selectedForOutput(const regen::AssemblyState& a, const regen::InstanceEntry& e, const OutputFilter& f) {
    const regen::InstanceEntry* o = &e;
    for (int guard = 0; guard < 64 && !o->copyOf.empty(); ++guard) {
        const regen::InstanceEntry* src = a.find(o->copyOf);
        if (!src) break;
        o = src;
    }
    if (!f.top.empty() || !f.instances) {
        const std::string head = o->path.substr(0, o->path.find('/'));
        const regen::InstanceEntry* h = a.find(head);
        const bool instance = h && h->depth == 0 && h->connection.empty() && h->frame.empty() && h->pattern.empty();
        if (instance && (!f.instances || (!f.top.empty() && !f.top.count(head)))) return false;
    }
    if (!o->connection.empty() && !f.fasteners) return false;
    if (!o->frame.empty() && !f.frames) return false;
    return true;
}

void reportFeatureErrors(const doc::Element& el, const regen::PartResult& r, exchange::Report& out) {
    for (const auto& f : el.features()) {
        const auto it = r.featureStatus.find(f->id());
        if (it == r.featureStatus.end() || it->second.status != regen::FeatureStatus::Error) continue;
        std::string why = "featureError";
        for (const auto& m : it->second.messages)
            if (m.error) {
                why += ":" + m.e.code;
                break;
            }
        out.push_back({f->id(), f->name(), doc::featureTypeName(f->type()), exchange::ReportKind::Skipped, {why}, {}});
    }
}

void flattenAssembly(const doc::Document& d, const regen::AssemblyState& a, const regen::LinkMap* links,
                     const std::function<void(const OutputLeaf&)>& fn, exchange::Report* skipped, const OutputFilter& filter) {
    flattenAssemblyPlaced(d, a, links, fn, skipped, filter, false);
}

void flattenAssemblyPlaced(const doc::Document& d, const regen::AssemblyState& a, const regen::LinkMap* links,
                           const std::function<void(const OutputLeaf&)>& fn, exchange::Report* skipped, const OutputFilter& filter,
                           bool asShown) {
    std::map<std::string, std::string> names;
    for (const auto& e : a.instances) names[e.path] = e.name;
    VariantKeys variants;
    for (const auto& e : a.instances) {
        if (!selectedForOutput(a, e, filter)) continue;
        if (const std::string why = exclusionReason(a, e); !why.empty()) {
            if (skipped) skipped->push_back({e.path, e.name, "instance", exchange::ReportKind::Skipped, {why}, {}});
            continue;
        }
        if (e.kind == "assembly") continue;
        OutputLeaf leaf;
        leaf.entry = &e;
        for (size_t p = 0;;) {
            const size_t q = e.path.find('/', p);
            leaf.chain += (leaf.chain.empty() ? "" : " / ") + names[e.path.substr(0, q)];
            if (q == std::string::npos) break;
            p = q + 1;
        }
        leaf.part = entryElement(d, links, e, &leaf.partDocument);
        leaf.baseName = leaf.part ? leaf.part->name() : instanceBaseName(e.name);
        leaf.partKey = e.file + "#" + e.element;
        leaf.variantKey = variants.of(leaf.partKey, e.stateKey);
        leaf.world = outputWorld(a, e, asShown);
        leaf.color = instanceColor(d, a, links, e);
        if (!leaf.color && leaf.part) leaf.color = partColor(*leaf.part);
        fn(leaf);
    }
}

std::string sanitizeFileName(const std::string& s) {
    std::string out;
    for (unsigned char c : s) out.push_back(c < 0x20 || std::string("\\/:*?\"<>|").find(char(c)) != std::string::npos ? '_' : char(c));
    const auto a = out.find_first_not_of(' '), b = out.find_last_not_of(' ');
    out = a == std::string::npos ? std::string() : out.substr(a, b - a + 1);
    return out.empty() ? std::string("export") : out;
}

std::string UniqueFileNames::take(const std::string& stem) {
    auto fold = [](std::string s) {
        for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    const std::string name = doc::uniqueName(stem, [&](const std::string& n) { return taken_.count(fold(n)) > 0; });
    taken_.insert(fold(name));
    return name;
}

Result<kernel::Motion> toCsysMotion(const regen::PartState& st, const std::string& csys) {
    kernel::Motion m;
    if (csys.empty()) return m;
    const auto it = st.csys.find(csys);
    if (it == st.csys.end()) return Error("API_NOT_FOUND").with("id", csys);
    const Plane& f = it->second;
    const Vec3 ax[3] = {f.x.normalized(), f.y.normalized(), f.normal.normalized()};
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) m.r[size_t(r * 3 + c)] = ax[r][c];
        m.t[r] = -ax[r].dot(f.origin);
    }
    return m;
}

void moveMesh(exchange::ExportMesh& e, const kernel::Motion& m) {
    std::array<double, 9> r{};
    std::array<double, 3> t{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j)
            for (int k = 0; k < 3; ++k) r[size_t(3 * i + j)] += m.r[size_t(3 * i + k)] * e.rotation[size_t(3 * k + j)];
        t[size_t(i)] = m.t[i];
        for (int k = 0; k < 3; ++k) t[size_t(i)] += m.r[size_t(3 * i + k)] * e.translation[size_t(k)];
    }
    e.rotation = r;
    e.translation = t;
}

}
