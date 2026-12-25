// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/errors.h"
#include "api/theme_host.h"
#include "api_assembly/assembly.h"
#include "doc/document.h"
#include "doc/document_io.h"
#include "doc/naming.h"
#include "doc/traverse.h"
#include "regen/assembly_model.h"
#include "regen/part_queries.h"

#include <Eigen/Geometry>

#include <algorithm>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {

namespace {

std::string topOf(const doc::InstanceRefAt& r) {
    if (r.path) return regen::refTopInstance(r.value);
    const auto slash = r.value.find('/');
    return slash == std::string::npos ? r.value : r.value.substr(0, slash);
}

struct Inside {
    bool any = false, all = true;
};

std::map<std::string, Inside> referencesInside(const doc::Element& a, doc::InstanceRefSite site, const std::set<std::string>& roots) {
    std::map<std::string, Inside> out;
    doc::forEachInstanceReference(a, [&](const doc::InstanceRefAt& r) {
        if (r.site != site) return;
        Inside& x = out[r.owner];
        const bool in = roots.count(topOf(r)) > 0;
        x.any = x.any || in;
        x.all = x.all && in;
    });
    return out;
}

std::string weldId(const Json& w) { return w.value("id", std::string()); }

class AssemblyPaths {
public:
    using Edit = std::function<bool(std::vector<std::string>& segments, size_t k)>;

    AssemblyPaths(const doc::Document& d, std::string assembly) : asm_(std::move(assembly)) {
        for (const auto& e : d.elements())
            for (const auto& in : e.instances())
                if (in.refFile().empty()) refOf_[in.id()] = in.refElement();
    }

    std::optional<std::string> apply(const std::string& v, bool base, const Edit& edit) const {
        if (v.empty()) return std::nullopt;
        std::vector<std::string> seg;
        for (size_t from = 0;;) {
            const size_t slash = v.find('/', from);
            seg.push_back(v.substr(from, slash == std::string::npos ? std::string::npos : slash - from));
            if (slash == std::string::npos) break;
            from = slash + 1;
        }
        for (size_t k = 0; k < seg.size(); ++k) {
            const auto it = k == 0 ? refOf_.end() : refOf_.find(seg[k - 1]);
            const bool inAsm = k == 0 ? base : it != refOf_.end() && it->second == asm_;
            if (!inAsm || !edit(seg, k)) continue;
            std::string out;
            for (size_t i = 0; i < seg.size(); ++i) out += (i ? "/" : "") + seg[i];
            return out;
        }
        return std::nullopt;
    }

    void rewrite(doc::Document& nd, const std::string& skip, const Edit& edit) const {
        for (auto& e : nd.elements()) {
            if (e.id() == skip || (!e.isAssembly() && !e.isDrawing())) continue;
            bool base = e.id() == asm_;
            if (e.isDrawing())
                doc::forEachObjectRef(std::as_const(e), [&](const doc::ConstObjectRef& r) {
                    base = base || (!r.instance && r.file.empty() && r.element == asm_);
                });
            Json j = doc::elementToJsonValue(e);
            bool changed = false;
            auto walk = [&](auto&& self, Json& x) -> void {
                if (x.is_string()) {
                    if (auto n = apply(x.get_ref<const std::string&>(), base, edit)) {
                        x = *n;
                        changed = true;
                    }
                } else if (x.is_array()) {
                    for (auto& y : x) self(self, y);
                } else if (x.is_object()) {
                    for (auto it = x.begin(); it != x.end(); ++it)
                        if (it.key() != "form" && it.key() != "instanceAppearances") self(self, it.value());
                }
            };
            walk(walk, j);
            if (changed) e = doc::elementFromJsonValue(j);
            for (auto& in : e.instances())
                if (in.refFile().empty() && in.refElement() == asm_)
                    for (auto& fp : in.form())
                        if (auto n = apply(fp.path, true, edit)) fp.path = *n;
            for (auto& [path, appearance] : e.instanceAppearances()) {
                std::string v;
                for (size_t i = 0; i < path.size(); ++i) v += (i ? "/" : "") + path[i];
                if (auto n = apply(v, base, edit)) {
                    path.clear();
                    for (size_t from = 0;;) {
                        const size_t slash = n->find('/', from);
                        path.push_back(n->substr(from, slash == std::string::npos ? std::string::npos : slash - from));
                        if (slash == std::string::npos) break;
                        from = slash + 1;
                    }
                }
            }
        }
    }

    bool touchesContext(const doc::Document& d, const Edit& edit) const {
        for (const auto& e : d.elements()) {
            if (!e.context()) continue;
            for (const auto& r : regen::contextRefs(e))
                if (apply(r, e.context()->assembly() == asm_, edit)) return true;
        }
        return false;
    }

private:
    std::string asm_;
    std::map<std::string, std::string> refOf_;
};

}

Result<std::string> AssemblyApi::extractSubassembly(const std::vector<std::string>& ids, const std::string& name) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireAssembly(); !s) return s.error();
    if (ids.empty()) return badArg("ids");
    self().syncAssemblyPositions();
    doc::Document nd = self().doc();
    doc::Element& a = nd.active();
    const std::string asmId = a.id();
    std::set<std::string> roots;
    for (const auto& id : ids) {
        if (!roots.insert(id).second) return badArg("ids");
        if (std::none_of(a.instances().begin(), a.instances().end(), [&](const doc::Instance& in) { return in.id() == id; })) return notFound(id);
    }
    for (const auto& p : a.patterns())
        if (roots.count(p.source())) roots.insert(p.id());
    for (const auto& [pid, x] : referencesInside(a, doc::InstanceRefSite::PatternRef, roots))
        if (roots.count(pid) && !x.all) return Error("API_SUBASSEMBLY_PATTERN").with("id", pid);
    for (const auto& p : a.patterns())
        if (!roots.count(p.id()) && roots.count(p.source())) return Error("API_SUBASSEMBLY_PATTERN").with("id", p.id());
    const AssemblyPaths paths(nd, asmId);
    std::string newInstance;
    const AssemblyPaths::Edit intoSub = [&](std::vector<std::string>& seg, size_t k) {
        if (!roots.count(seg[k])) return false;
        seg.insert(seg.begin() + std::ptrdiff_t(k), newInstance);
        return true;
    };
    for (const auto& e : nd.elements())
        if (e.context() && e.context()->assembly() == asmId && roots.count(e.context()->instance()) && !regen::contextRefs(e).empty())
            return Error("API_SUBASSEMBLY_CONTEXT").with("id", e.id());
    for (const auto& e : nd.elements())
        if (e.context())
            for (const auto& r : regen::contextRefs(e))
                if (paths.apply(r, e.context()->assembly() == asmId, [&](std::vector<std::string>& seg, size_t k) { return roots.count(seg[k]) > 0; }))
                    return Error("API_SUBASSEMBLY_CONTEXT").with("id", e.id());

    doc::Element sub;
    sub.id() = doc::allocate(nd, doc::IdKind::Element);
    sub.kind() = "assembly";
    const std::string trimmed = [&] {
        const auto b = name.find_first_not_of(" \t");
        const auto e = name.find_last_not_of(" \t");
        return b == std::string::npos ? std::string() : name.substr(b, e - b + 1);
    }();
    sub.name() = trimmed.empty() ? doc::defaultElementName(nd, "assembly") : trimmed;
    doc::Instance si;
    si.id() = doc::allocate(nd, doc::IdKind::Instance);
    si.refElement() = sub.id();
    si.name() = sub.name() + " <1>";
    newInstance = si.id();

    const auto mateIn = referencesInside(a, doc::InstanceRefSite::Mate, roots);
    const auto weldIn = referencesInside(a, doc::InstanceRefSite::Weld, roots);
    const auto connIn = referencesInside(a, doc::InstanceRefSite::Connection, roots);
    auto movesWith = [](const std::map<std::string, Inside>& m, const std::string& id) {
        const auto it = m.find(id);
        return it != m.end() && it->second.any && it->second.all;
    };
    size_t firstAt = a.instances().size();
    for (size_t i = 0; i < a.instances().size(); ++i)
        if (roots.count(a.instances()[i].id())) {
            firstAt = std::min(firstAt, i);
            si.fixed() = si.fixed() || a.instances()[i].fixed();
            sub.instances().push_back(a.instances()[i]);
        }
    std::erase_if(a.instances(), [&](const doc::Instance& in) { return roots.count(in.id()) > 0; });
    for (const auto& p : a.patterns())
        if (roots.count(p.id())) sub.patterns().push_back(p);
    std::erase_if(a.patterns(), [&](const doc::InstancePattern& p) { return roots.count(p.id()) > 0; });
    std::set<std::string> movedMates, movedConnections;
    for (const auto& m : a.mates())
        if (movesWith(mateIn, m.id())) {
            sub.mates().push_back(m);
            movedMates.insert(m.id());
        }
    std::erase_if(a.mates(), [&](const doc::Mate& m) { return movedMates.count(m.id()) > 0; });
    for (const auto& w : a.welds())
        if (movesWith(weldIn, weldId(w))) sub.welds().push_back(w);
    std::erase_if(a.welds(), [&](const Json& w) { return movesWith(weldIn, weldId(w)); });
    for (const auto& f : a.features())
        if (f->type() == doc::FeatureType::Connection && movesWith(connIn, f->id())) {
            sub.features().push_back(f);
            movedConnections.insert(f->id());
        }
    std::erase_if(a.features(), [&](const doc::FeaturePtr& f) { return movedConnections.count(f->id()) > 0; });
    for (auto& e : nd.elements())
        for (auto& fp : e.features())
            if (const auto* g = fp->pattern(); fp->type() == doc::FeatureType::ConnectionCut && g && g->def().contains("owner") &&
                                               g->def()["owner"].value("assembly", std::string()) == asmId &&
                                               movedConnections.count(g->def()["owner"].value("connection", std::string()))) {
                doc::Feature nf = *fp;
                std::get<doc::PatternData>(nf.data()).def()["owner"]["assembly"] = sub.id();
                fp = std::make_shared<const doc::Feature>(std::move(nf));
            }
    auto recordMoved = [&](const std::string& path) {
        const std::string head = path.substr(0, path.find('/'));
        return roots.count(head) > 0 || movedConnections.count(head) > 0;
    };
    for (auto& x : a.explodedViews()) {
        doc::Exploded se;
        se.id() = "ev" + std::to_string(nd.counters().explodedView++);
        se.name() = x.name();
        if (x.placements()) {
            se.placements().emplace();
            for (const auto& p : *x.placements())
                if (recordMoved(p.instance)) se.placements()->push_back(p);
            std::erase_if(*x.placements(), [&](const doc::ExplodedPlacement& p) { return recordMoved(p.instance); });
        }
        for (const auto& m : x.suppressedMates())
            if (movedMates.count(m)) se.suppressedMates().push_back(m);
        std::erase_if(x.suppressedMates(), [&](const std::string& m) { return movedMates.count(m) > 0; });
        if (x.knownMates()) {
            se.knownMates().emplace();
            for (const auto& m : *x.knownMates())
                if (movedMates.count(m)) se.knownMates()->push_back(m);
            std::erase_if(*x.knownMates(), [&](const std::string& m) { return movedMates.count(m) > 0; });
        }
        for (const auto& l : x.linePoints())
            if (recordMoved(l.instance)) se.linePoints().push_back(l);
        std::erase_if(x.linePoints(), [&](const doc::ExplodeLinePoints& l) { return recordMoved(l.instance); });
        sub.explodedViews().push_back(std::move(se));
    }
    doc::rewriteInstanceReferences(a, [&](const doc::InstanceRefAt& r) -> std::optional<std::string> {
        if (!roots.count(topOf(r))) return std::nullopt;
        if (r.site == doc::InstanceRefSite::SectionExclude) return si.id();
        return si.id() + "/" + r.value;
    });
    for (auto& sec : a.sections()) {
        std::set<std::string> seen;
        std::erase_if(sec.exclude, [&](const std::string& x) { return !seen.insert(x).second; });
    }
    for (auto& e : nd.elements())
        if (e.context() && e.context()->assembly() == asmId && roots.count(e.context()->instance())) e.context()->assembly() = sub.id();
    a.instances().insert(a.instances().begin() + std::ptrdiff_t(firstAt), si);
    const std::string iid = si.id(), subId = sub.id();
    const int ai = nd.elementIndex(asmId);
    nd.elements().insert(nd.elements().begin() + ai + 1, std::move(sub));
    paths.rewrite(nd, subId, intoSub);
    if (auto s = self().commit(std::move(nd), "undo.extractSubassembly", {}, iid); !s) return s.error();
    return iid;
}

Status AssemblyApi::dissolveSubassembly(const std::string& id) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s;
    self().syncAssemblyPositions();
    doc::Document nd = self().doc();
    const std::string asmId = nd.active().id();
    const auto& ins = nd.active().instances();
    const auto it = std::find_if(ins.begin(), ins.end(), [&](const doc::Instance& in) { return in.id() == id; });
    if (it == ins.end()) return notFound(id);
    const doc::Instance si = *it;
    const int ei = si.refFile().empty() ? nd.elementIndex(si.refElement()) : -1;
    if (ei < 0 || !nd.elements()[size_t(ei)].isAssembly()) return Error("API_NOT_SUBASSEMBLY").with("id", id);
    const doc::Element sub = nd.elements()[size_t(ei)];
    doc::Element& a = nd.active();

    bool referenced = false;
    for (const auto& e : nd.elements())
        doc::forEachObjectRef(e, [&](const doc::ConstObjectRef& r) {
            referenced = referenced || (r.file.empty() && r.element == sub.id() && !(e.id() == asmId && r.instance));
        });
    for (const auto& in : a.instances())
        referenced = referenced || (in.id() != id && in.refFile().empty() && in.refElement() == sub.id());
    if (referenced && std::any_of(sub.features().begin(), sub.features().end(), [](const doc::FeaturePtr& f) { return f->type() == doc::FeatureType::Connection; }))
        return Error("API_SUBASSEMBLY_SHARED").with("id", sub.id());

    const AssemblyPaths paths(nd, asmId);
    const AssemblyPaths::Edit throughSub = [&](std::vector<std::string>& seg, size_t k) { return seg[k] == id && k + 1 < seg.size(); };
    if (paths.touchesContext(nd, throughSub)) {
        for (const auto& e : nd.elements())
            if (e.context())
                for (const auto& r : regen::contextRefs(e))
                    if (paths.apply(r, e.context()->assembly() == asmId, throughSub)) return Error("API_SUBASSEMBLY_CONTEXT").with("id", e.id());
    }

    std::map<std::string, std::string> renamed;
    auto fresh = [&](const std::string& old, bool used, doc::IdKind kind) {
        if (used) renamed[old] = doc::allocate(nd, kind);
    };
    auto hasInstance = [&](const std::string& x) {
        return std::any_of(a.instances().begin(), a.instances().end(), [&](const doc::Instance& in) { return in.id() == x; }) || a.patternIndex(x) >= 0;
    };
    for (const auto& in : sub.instances()) fresh(in.id(), hasInstance(in.id()), doc::IdKind::Instance);
    for (const auto& p : sub.patterns()) fresh(p.id(), hasInstance(p.id()), doc::IdKind::Pattern);
    auto top = [&](const std::string& v) {
        const auto slash = v.find('/');
        const std::string head = slash == std::string::npos ? v : v.substr(0, slash);
        const auto r = renamed.find(head);
        return r == renamed.end() ? v : r->second + (slash == std::string::npos ? std::string() : v.substr(slash));
    };

    const Eigen::Quaterniond qs(si.rotation()[0], si.rotation()[1], si.rotation()[2], si.rotation()[3]);
    const Eigen::Vector3d ps(si.position()[0], si.position()[1], si.position()[2]);
    doc::Element moved = sub;
    for (auto& in : moved.instances()) {
        std::array<double, 3> pos = in.position();
        std::array<double, 4> rot = in.rotation();
        for (const auto& fp : si.form())
            if (fp.path == in.id()) {
                pos = fp.position;
                rot = fp.rotation;
            }
        const Eigen::Quaterniond q = (qs * Eigen::Quaterniond(rot[0], rot[1], rot[2], rot[3])).normalized();
        const Eigen::Vector3d p = ps + qs * Eigen::Vector3d(pos[0], pos[1], pos[2]);
        in.position() = {p.x(), p.y(), p.z()};
        in.rotation() = {q.w(), q.x(), q.y(), q.z()};
        in.fixed() = in.fixed() && si.fixed();
        in.id() = top(in.id());
    }
    for (auto& p : moved.patterns()) {
        p.id() = top(p.id());
        if (p.def().contains("source") && p.def()["source"].is_string()) p.def()["source"] = top(p.def()["source"].get<std::string>());
    }
    doc::rewriteInstanceReferences(moved, [&](const doc::InstanceRefAt& r) -> std::optional<std::string> {
        const std::string v = top(r.value);
        return v == r.value ? std::nullopt : std::optional<std::string>(v);
    });
    std::set<std::string> mateIds, weldIds, featureIds;
    for (const auto& m : a.mates()) mateIds.insert(m.id());
    for (const auto& w : a.welds()) weldIds.insert(weldId(w));
    for (const auto& f : a.features()) featureIds.insert(f->id());
    for (auto& m : moved.mates())
        if (mateIds.count(m.id())) m.id() = doc::allocate(nd, doc::IdKind::Mate);
    for (auto& w : moved.welds())
        if (weldIds.count(weldId(w))) w["id"] = doc::allocate(nd, doc::IdKind::Weld);

    const std::string prefix = id + "/";
    doc::rewriteInstanceReferences(a, [&](const doc::InstanceRefAt& r) -> std::optional<std::string> {
        if (r.value.rfind(prefix, 0) != 0) return std::nullopt;
        return top(r.value.substr(prefix.size()));
    });
    std::set<std::string> movedConnections;
    for (const auto& f : moved.features())
        if (f->type() == doc::FeatureType::Connection && !featureIds.count(f->id())) movedConnections.insert(f->id());
    const auto at = std::find_if(a.instances().begin(), a.instances().end(), [&](const doc::Instance& in) { return in.id() == id; });
    const auto pos = a.instances().erase(at);
    a.instances().insert(pos, moved.instances().begin(), moved.instances().end());
    a.patterns().insert(a.patterns().end(), moved.patterns().begin(), moved.patterns().end());
    a.mates().insert(a.mates().end(), moved.mates().begin(), moved.mates().end());
    a.welds().insert(a.welds().end(), moved.welds().begin(), moved.welds().end());
    for (const auto& f : moved.features())
        if (movedConnections.count(f->id())) a.features().push_back(f);
    for (size_t k = 0; k < a.explodedViews().size(); ++k) {
        auto& x = a.explodedViews()[k];
        if (x.placements()) std::erase_if(*x.placements(), [&](const doc::ExplodedPlacement& p) { return p.instance == id; });
        std::erase_if(x.linePoints(), [&](const doc::ExplodeLinePoints& l) { return l.instance == id; });
        if (k >= sub.explodedViews().size()) continue;
        const auto& sx = sub.explodedViews()[k];
        if (x.placements() && sx.placements())
            for (auto p : *sx.placements()) {
                const Eigen::Quaterniond q = (qs * Eigen::Quaterniond(p.rotation[0], p.rotation[1], p.rotation[2], p.rotation[3])).normalized();
                const Eigen::Vector3d t = ps + qs * Eigen::Vector3d(p.position[0], p.position[1], p.position[2]);
                p.instance = top(p.instance);
                p.position = {t.x(), t.y(), t.z()};
                p.rotation = {q.w(), q.x(), q.y(), q.z()};
                x.placements()->push_back(p);
            }
        for (auto l : sx.linePoints()) {
            l.instance = top(l.instance);
            for (auto& pt : l.points) {
                const Eigen::Vector3d t = ps + qs * Eigen::Vector3d(pt[0], pt[1], pt[2]);
                pt = {t.x(), t.y(), t.z()};
            }
            x.linePoints().push_back(l);
        }
    }
    for (auto& e : nd.elements()) {
        if (e.context() && e.context()->assembly() == sub.id()) e.context()->assembly() = asmId;
        for (auto& fp : e.features())
            if (const auto* g = fp->pattern(); fp->type() == doc::FeatureType::ConnectionCut && g && g->def().contains("owner") &&
                                               g->def()["owner"].value("assembly", std::string()) == sub.id() &&
                                               movedConnections.count(g->def()["owner"].value("connection", std::string()))) {
                doc::Feature nf = *fp;
                std::get<doc::PatternData>(nf.data()).def()["owner"]["assembly"] = asmId;
                fp = std::make_shared<const doc::Feature>(std::move(nf));
            }
    }
    paths.rewrite(nd, sub.id(), [&](std::vector<std::string>& seg, size_t k) {
        if (seg[k] != id || k + 1 >= seg.size()) return false;
        seg.erase(seg.begin() + std::ptrdiff_t(k));
        if (const auto r = renamed.find(seg[k]); r != renamed.end()) seg[k] = r->second;
        return true;
    });
    if (!referenced) nd.elements().erase(nd.elements().begin() + nd.elementIndex(sub.id()));
    return self().commit(std::move(nd), "undo.dissolveSubassembly", {}, id);
}

}
