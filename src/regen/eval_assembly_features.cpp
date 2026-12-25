// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"

#include "base_ids/hash.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_measure.h"
#include "regen/regen.h"

namespace construe::regen {

namespace {

std::vector<std::string> featureTargets(const doc::Feature& f) {
    if (const auto* x = f.extrude()) return x->targets();
    if (const auto* r = f.revolve()) return r->targets();
    std::vector<std::string> out;
    if (const auto* p = f.pattern(); p && p->def().contains("targets") && p->def()["targets"].is_array())
        for (const auto& t : p->def()["targets"])
            if (t.is_string()) out.push_back(t.get<std::string>());
    return out;
}

bool covers(const std::string& target, const std::string& path) {
    return path == target || (path.size() > target.size() && path.compare(0, target.size(), target) == 0 && path[target.size()] == '/');
}

bool isTarget(const std::vector<std::string>& targets, const std::string& path) {
    if (targets.empty()) return true;
    for (const auto& t : targets)
        if (covers(t, path)) return true;
    return false;
}

struct FrameTarget {
    std::string path;
    FrameEntry* entry = nullptr;
    size_t index = 0;
    Json* record = nullptr;
    Motion3 world;
};

std::vector<FrameTarget> frameTargets(const doc::Document& d, PartState& st) {
    std::vector<FrameTarget> out;
    if (st.frames.empty()) return out;
    for (const auto& f : d.active().features()) {
        auto it = st.frames.find(f->id());
        if (it == st.frames.end()) continue;
        FrameEntry& fe = it->second;
        std::map<std::string, Json*> recs;
        for (const char* key : {"members", "plates"})
            if (fe.report.contains(key))
                for (auto& m : fe.report[key])
                    if (m.contains("id") && m.contains("world")) recs[m["id"].get<std::string>()] = &m;
        for (size_t i = 0; i < fe.members.size(); ++i) {
            auto r = recs.find(fe.members[i].first);
            if (r == recs.end() || !fe.members[i].second) continue;
            FrameTarget t;
            t.path = f->id() + "/" + fe.members[i].first;
            t.entry = &fe;
            t.index = i;
            t.record = r->second;
            const auto& w = (*r->second)["world"];
            for (int k = 0; k < 9; ++k) t.world.R(k / 3, k % 3) = w[size_t(k)].get<double>();
            for (int k = 0; k < 3; ++k) t.world.t[k] = w[size_t(9 + k)].get<double>();
            out.push_back(t);
        }
    }
    return out;
}

bool separated(const BBox3& a, const BBox3& b) {
    if (a.isEmpty() || b.isEmpty()) return true;
    for (int k = 0; k < 3; ++k)
        if (a.max()(k) + REGEN_TOOL_GAP < b.min()(k) || b.max()(k) + REGEN_TOOL_GAP < a.min()(k)) return true;
    return false;
}

}

void rebuildAssemblyState(const kernel::Kernel& k, PartState& v, const std::map<std::string, kernel::Shape>& world) {
    v.bodies.clear();
    v.names = naming::NameTable{};
    for (const auto& p : v.assemblyParts) appendInstanceState(k, v, p.path, *p.local, p.world, &world);
}

AssemblyPtr assemblyWithFeatures(const AssemblyPtr& a, const PartState& final, uint64_t finalKey) {
    if (!a) return a;
    std::shared_ptr<AssemblyState> out;
    for (size_t i = 0; i < a->instances.size(); ++i) {
        const InstanceEntry& e = a->instances[i];
        if (!e.state) continue;
        for (const auto& p : final.assemblyParts) {
            if (p.path != e.path || p.local == e.state) continue;
            if (!out) out = std::make_shared<AssemblyState>(*a);
            out->instances[i].state = p.local;
            out->instances[i].stateKey = construe::hashCombine(e.stateKey, finalKey);
        }
    }
    return out ? AssemblyPtr(out) : a;
}

namespace detail {

void targetWarnings(Ctx& c, const PartState& st, const std::vector<std::string>& targets) {
    for (const auto& m : c.messages)
        if (m.e.code == "ASM_TARGET_NOT_FOUND") return;
    auto off = [&](const std::string& t) {
        for (const auto& in : c.d.active().instances())
            if (in.suppressed() && covers(in.id(), t)) return true;
        return false;
    };
    std::vector<std::string> members;
    for (const auto& m : frameTargets(c.d, const_cast<PartState&>(st))) members.push_back(m.path);
    for (const auto& t : targets) {
        bool found = false;
        for (const auto& p : st.assemblyParts) found = found || covers(t, p.path);
        for (const auto& m : members) found = found || covers(t, m);
        if (!found && !off(t)) c.warning(Error("ASM_TARGET_NOT_FOUND").with("ref", t));
    }
}

std::vector<kernel::Shape> operationBounds(Ctx& c, const PartState& st) {
    std::vector<kernel::Shape> out;
    if (st.assemblyParts.empty() && st.frames.empty()) {
        for (const auto& b : st.bodies) out.push_back(b.shape);
        return out;
    }
    const auto targets = featureTargets(c.f);
    targetWarnings(c, st, targets);
    for (const auto& b : st.bodies)
        if (isTarget(targets, refParent(b.id))) out.push_back(b.shape);
    for (const auto& m : frameTargets(c.d, const_cast<PartState&>(st))) {
        if (!isTarget(targets, m.path)) continue;
        for (const auto& b : m.entry->members[m.index].second->bodies)
            if (auto w = kernel::build(c.k).transform(b.shape, toKernel(m.world))) out.push_back(w->shape);
    }
    return out;
}

bool applyAssemblyOperation(Ctx& c, PartState& st, const std::string& operation, const ToolBuild& tool) {
    const auto targets = featureTargets(c.f);
    targetWarnings(c, st, targets);
    std::vector<std::string> changed;
    if (!applyPartsOperation(c, st, operation, tool, [&](const std::string& path) { return isTarget(targets, path); }, changed)) return false;
    if (changed.empty()) c.warning(Error("REGEN_NO_EFFECT").with("name", operation));
    return true;
}

bool applyPartsOperation(Ctx& c, PartState& st, const std::string& operation, const ToolBuild& tool,
                         const std::function<bool(const std::string&)>& target, std::vector<std::string>& changedOut) {
    std::set<std::string> changed;
    auto cutLocal = [&](const Motion3& world, std::shared_ptr<const PartState>& partLocal) -> int {
        auto tl = kernel::build(c.k).transform(tool.shape, toKernel(inverse(world)));
        if (!tl) {
            c.kernelError(tl.error());
            return -1;
        }
        BBox3 box;
        for (const auto& b : partLocal->bodies) box.extend(kernel::measure(c.k).bbox(b.shape));
        std::shared_ptr<KnurlTool> knurl;
        if (tool.knurl) {
            const Motion3 m = inverse(world);
            knurl = std::make_shared<KnurlTool>(*tool.knurl);
            knurl->spec.origin = m.apply(tool.knurl->spec.origin);
            knurl->spec.axis = m.applyDir(tool.knurl->spec.axis);
            knurl->spec.xDir = m.applyDir(tool.knurl->spec.xDir);
            knurl->motion = m * tool.knurl->motion;
        }
        if (separated(knurl ? knurlBox(knurl->spec) : kernel::measure(c.k).bbox(tl->shape), box)) return 0;
        auto local = std::make_shared<PartState>(*partLocal);
        Ctx sub{c.k, c.d, c.f, c.fpath, c.vars, c.units, c.cancel, {}, false};
        ToolBuild tb;
        tb.shape = tl->shape;
        tb.bases = tool.bases;
        tb.ok = true;
        tb.knurl = knurl;
        const bool ok = applyOperation(sub, *local, operation, tb);
        bool noEffect = false;
        for (auto& m : sub.messages) {
            if (m.e.code == "REGEN_NO_EFFECT" || m.e.code == "REGEN_NO_TARGET") {
                noEffect = true;
                continue;
            }
            c.messages.push_back(std::move(m));
        }
        if (sub.cancelled) {
            c.cancelled = true;
            return -1;
        }
        if (!ok && !noEffect) return -1;
        if (noEffect) return 0;
        rename(c.k, *local);
        nameTableMessages(c, *partLocal, *local);
        partLocal = local;
        return 1;
    };
    for (auto& part : st.assemblyParts) {
        if (!target(part.path)) continue;
        const int r = cutLocal(part.world, part.local);
        if (r < 0) return false;
        if (r == 0) continue;
        changed.insert(part.path);
        changedOut.push_back(part.path);
    }
    for (auto& m : frameTargets(c.d, st)) {
        if (!target(m.path)) continue;
        const int r = cutLocal(m.world, m.entry->members[m.index].second);
        if (r < 0) return false;
        if (r == 0) continue;
        auto& cuts = (*m.record)["cuts"];
        if (!cuts.is_array()) cuts = Json::array();
        if (std::find(cuts.begin(), cuts.end(), c.f.id()) == cuts.end()) cuts.push_back(c.f.id());
        changedOut.push_back(m.path);
    }
    std::map<std::string, kernel::Shape> world;
    for (const auto& b : st.bodies)
        if (!changed.count(refParent(b.id))) world[b.id] = b.shape;
    rebuildAssemblyState(c.k, st, world);
    return true;
}

bool applyPartsHoleOperation(Ctx& c, PartState& st, const ToolBuild& tool, std::vector<std::string>& sources,
                             std::vector<std::string>& changedAll) {
    const auto targets = featureTargets(c.f);
    targetWarnings(c, st, targets);
    if (!applyPartsOperation(c, st, "cut", tool, [&](const std::string& path) { return isTarget(targets, path); }, sources)) return false;
    if (sources.empty()) c.warning(Error("REGEN_NO_EFFECT").with("name", std::string("cut")));
    changedAll = sources;
    const std::vector<AssemblyPart> parts = st.assemblyParts;
    for (const auto& src : sources) {
        const auto sp = std::find_if(parts.begin(), parts.end(), [&](const AssemblyPart& a) { return a.path == src; });
        if (sp == parts.end() || doc::isLibraryRef(sp->file)) continue;
        for (const auto& q : parts) {
            if (q.element != sp->element || q.file != sp->file) continue;
            if (std::find(changedAll.begin(), changedAll.end(), q.path) != changedAll.end()) continue;
            auto moved = kernel::build(c.k).transform(tool.shape, toKernel(q.world * inverse(sp->world)));
            if (!moved) {
                c.kernelError(moved.error());
                return false;
            }
            ToolBuild tb = tool;
            tb.shape = moved->shape;
            std::vector<std::string> ch;
            if (!applyPartsOperation(c, st, "cut", tb, [&](const std::string& path) { return path == q.path; }, ch)) return false;
            for (const auto& x : ch) changedAll.push_back(x);
        }
    }
    return true;
}

}

}
