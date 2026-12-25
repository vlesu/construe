// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_exchange_brep/brep.h"
#include "api/errors.h"
#include "api/theme_host.h"
#include "kernel/kernel_exchange.h"
#include "kernel/kernel_healing.h"
#include "kernel/kernel_topology.h"
#include "kernel/tolerances.h"
#include "doc/model.h"
#include "regen/names.h"
#include "regen/part_model.h"
#include "regen/results.h"

#include <algorithm>

namespace construe::api_exchange_brep {

namespace {

Status requirePartOrBody(const doc::Document& d) {
    const doc::Element& a = d.active();
    if (a.kind() != "part" && !a.isBody()) return notPart(a.id());
    return okStatus();
}

}

Result<std::vector<ModelDefect>> Brep::checkModel() {
    if (auto s = requirePartOrBody(*ThemeHost(*s_).document()); !s) return s.error();
    const doc::DocumentPtr held = ThemeHost(*s_).document();
    auto pr = ThemeHost(*s_).elementResult(*held);
    if (!pr) return pr.error();
    if (!*pr || !(*pr)->final) return Error("API_STATE_UNAVAILABLE");
    const regen::PartState& st = *(*pr)->final;
    const auto& heal = kernel::healing(ThemeHost(*s_).kernel());
    std::vector<ModelDefect> out;
    for (size_t b = 0; b < st.bodies.size(); ++b) {
        const regen::Body& body = st.bodies[b];
        auto defects = heal.analyzeShape(body.shape);
        if (!defects) return defects.error();
        if (defects->empty() && !heal.checkValidity(body.shape).valid) defects->push_back(kernel::ShapeDefect{"invalid", Point3::Zero(), {}});
        for (const auto& d : *defects) {
            ModelDefect m;
            m.body = body.id;
            m.kind = d.kind;
            m.at = d.at;
            for (const int f : d.faces)
                for (const auto& fe : st.names.faces)
                    if (fe.body == int(b) && fe.face == f) m.faces.push_back(fe.full);
            m.error = Error("MODEL_DEFECT");
            m.error.with("detail", d.kind).with("body", body.id).with("x", d.at.x()).with("y", d.at.y()).with("z", d.at.z());
            if (!d.faces.empty()) naming::setFacePlace(m.error, st.names, int(b), d.faces.front());
            out.push_back(std::move(m));
        }
    }
    return out;
}

Result<HealImportResult> Brep::healImport(const std::string& feature) {
    if (auto s = ThemeHost(*s_).checkNoDrag(); !s) return s.error();
    if (auto s = requirePartOrBody(*ThemeHost(*s_).document()); !s) return s.error();
    doc::Document nd = (*ThemeHost(*s_).document());
    const doc::FeaturePtr f = nd.active().find(feature);
    if (!f) return notFound(feature);
    if (f->type() != doc::FeatureType::Import || !f->pattern() || !f->pattern()->def().contains("brep") || !f->pattern()->def()["brep"].is_string())
        return Error("API_INVALID_ARGUMENT").with("name", std::string("feature")).with("actual", feature);
    const auto& ex = kernel::exchange(ThemeHost(*s_).kernel());
    auto shape = ex.shapeFromBrep(f->pattern()->def()["brep"].get<std::string>());
    if (!shape) return shape.error();
    const auto& heal = kernel::healing(ThemeHost(*s_).kernel());
    auto probe = heal.healShape(*shape, 0);
    if (!probe) return probe.error();
    HealImportResult r;
    r.toleranceBefore = r.toleranceAfter = probe->toleranceBefore;
    auto h = heal.healShape(*shape, 2 * std::max(probe->toleranceBefore, kernel::KERNEL_MAX_ENTITY_TOL));
    if (!h) return h.error();
    const auto& topo = kernel::topology(ThemeHost(*s_).kernel());
    if (!h->healed || topo.counts(h->shape).faces != topo.counts(*shape).faces) return r;
    auto brep = ex.shapeToBrep(h->shape);
    if (!brep) return brep.error();
    auto nf = std::make_shared<doc::Feature>(*f);
    doc::PatternData p = *f->pattern();
    p.def()["brep"] = *brep;
    nf->data() = std::move(p);
    for (auto& x : nd.active().features())
        if (x->id() == feature) x = nf;
    if (auto s = ThemeHost(*s_).commit(std::move(nd), "undo.healImport", CommitOptions{.subject = feature, .changed = true}); !s) return s.error();
    r.healed = true;
    r.toleranceAfter = h->toleranceAfter;
    return r;
}

}
