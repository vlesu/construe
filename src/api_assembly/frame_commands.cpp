// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/core.h"
#include "api/theme_host.h"
#include "api_assembly/assembly.h"
#include "api/errors.h"

#include "regen/assembly_model.h"
#include "regen/part_model.h"
#include "regen/refs.h"
#include "regen/names.h"
#include "regen/tables.h"
#include "regen/results.h"
#include "regen/part_queries.h"
#include "regen_assembly/assembly_solve.h"
#include "kernel/kernel_exchange.h"
#include "kernel/kernel_fwd.h"
#include "regen/rebuild.h"
#include "regen/public_constants.h"
#include "regen/connections.h"
#include "regen/frame_profile.h"
#include "doc/document_io.h"

#include <Eigen/Geometry>

#include <algorithm>
#include <cmath>

namespace construe::api {

Result<std::string> AssemblyApi::extractFrameMember(const std::string& path) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireAssembly(); !s) return s.error();
    const doc::Element& el = self().doc().active();
    const size_t slash = path.find('/');
    if (slash == std::string::npos) return notFound(path);
    const std::string frame = path.substr(0, slash), mid = path.substr(slash + 1);
    const auto f = el.find(frame);
    if (!f || f->type() != doc::FeatureType::Frame || !f->pattern()) return notFound(path);
    PartResultPtr pr = self().regenResult();
    if (!pr) return Error("API_STATE_UNAVAILABLE");
    const auto after = pr->after.find(frame);
    if (after == pr->after.end() || !after->second) return Error("API_STATE_UNAVAILABLE");
    const auto fe = after->second->frames.find(frame);
    if (fe == after->second->frames.end()) return notFound(path);
    std::shared_ptr<const regen::PartState> ms;
    for (const auto& [id, s] : fe->second.members)
        if (id == mid) ms = s;
    const Json* rec = nullptr;
    for (const char* key : {"members", "plates"})
        if (fe->second.report.contains(key))
            for (const auto& r : fe->second.report[key])
                if (r.value("id", std::string()) == mid) rec = &r;
    if (!ms || !rec || ms->bodies.size() != 1 || !rec->contains("world")) return notFound(path);
    const bool plate = rec->contains("kind");
    const auto a = self().assembly();
    if (!a) return Error("API_STATE_UNAVAILABLE");
    const regen::InstanceEntry* derived = nullptr;
    for (const auto& e : a->instances)
        if (e.frame == frame && e.instance == mid) derived = &e;
    if (!derived) return notFound(path);
    Eigen::Matrix3d R;
    const auto& w = (*rec)["world"];
    for (int i = 0; i < 9; ++i) R(i / 3, i % 3) = w[size_t(i)].get<double>();
    if (R.determinant() < 0) return Error("API_STATE_UNAVAILABLE");
    auto brep = kernel::exchange(self().k_).shapeToBrep(ms->bodies.front().shape);
    if (!brep) return Error("API_STATE_UNAVAILABLE");

    doc::Document nd = self().doc();
    doc::Element part;
    part.id() = doc::allocate(nd, doc::IdKind::Element);
    part.kind() = "part";
    part.name() = doc::uniqueElementName(nd, derived->name);
    if (rec->contains("library"))
        if (const doc::LibraryPart* lp = nd.libraryPart((*rec)["library"].get<std::string>()); lp && lp->document) {
            const int pi = lp->document->elementIndex(rec->value("element", regen::libraryCopyElement(*lp)));
            if (pi >= 0) part.material() = lp->document->elements()[size_t(pi)].material();
        }
    if (rec->contains("material") && (*rec)["material"].is_object()) part.material() = (*rec)["material"];
    auto imp = std::make_shared<doc::Feature>();
    imp->id() = doc::allocate(nd, doc::IdKind::Feature);
    imp->type() = doc::FeatureType::Import;
    imp->name() = doc::defaultFeatureName(part, doc::FeatureType::Import);
    doc::PatternData pd;
    pd.def() = Json{{"brep", *brep}};
    imp->data() = std::move(pd);
    part.features().push_back(imp);
    part.rollback() = {doc::Rollback::Kind::End, {}};
    const std::string partId = part.id(), partName = part.name();
    const size_t asmIndex = size_t(nd.elementIndex(el.id()));
    nd.elements().push_back(std::move(part));
    doc::Element& as = nd.elements()[asmIndex];
    doc::Instance in;
    in.id() = doc::allocate(nd, doc::IdKind::Instance);
    in.name() = partName + " <1>";
    in.refElement() = partId;
    const Eigen::Quaterniond q(R);
    in.rotation() = {q.w(), q.x(), q.y(), q.z()};
    for (int i = 0; i < 3; ++i) in.position()[size_t(i)] = w[size_t(9 + i)].get<double>();
    in.fixed() = true;
    const std::string instanceId = in.id();
    as.instances().push_back(in);
    for (auto& fp : as.features()) {
        if (fp->id() != frame) continue;
        auto nf = std::make_shared<doc::Feature>(*fp);
        Json& def = std::get<doc::PatternData>(nf->data()).def();
        if (plate) {
            for (auto& p : def["plates"])
                if (p.value("id", std::string()) == mid) p["extracted"] = true;
        } else {
            const std::string group = rec->value("group", std::string()), segment = rec->value("segment", std::string());
            for (auto& g : def["groups"])
                if (g.value("id", std::string()) == group) g["members"][segment]["extracted"] = true;
        }
        fp = nf;
    }
    for (auto& fp : as.features()) {
        if (fp->type() == doc::FeatureType::Frame) continue;
        auto nf = std::make_shared<doc::Feature>(*fp);
        std::vector<std::string>* t = nullptr;
        Json* jt = nullptr;
        if (auto* x = std::get_if<doc::ExtrudeData>(&nf->data())) t = &x->targets();
        else if (auto* r = std::get_if<doc::RevolveData>(&nf->data())) t = &r->targets();
        else if (auto* p = std::get_if<doc::PatternData>(&nf->data()); p && p->def().contains("targets") && p->def()["targets"].is_array())
            jt = &p->def()["targets"];
        const bool hit = (t && std::find(t->begin(), t->end(), path) != t->end()) ||
                         (jt && std::find(jt->begin(), jt->end(), Json(path)) != jt->end());
        if (!hit) continue;
        if (t) {
            for (auto& s : *t)
                if (s == path) s = instanceId;
        } else {
            for (auto& s : *jt)
                if (s == path) s = instanceId;
        }
        fp = nf;
    }
    if (auto s = self().commit(std::move(nd), "undo.extractFrameMember", {}, instanceId); !s) return s.error();
    return instanceId;
}

}
