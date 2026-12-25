// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"
#include "regen/naming.h"

#include "kernel/kernel_sheet.h"
#include "kernel/kernel_topology.h"
#include "regen/regen.h"

#include <set>

namespace construe::regen::detail {

namespace {

struct Sheet {
    kernel::SheetSpec spec;
    int body = -1;
    std::vector<std::string> bases;
};

std::optional<Sheet> sheetOf(Ctx& c, const PartState& in, const Json& d) {
    Sheet s;
    if (d.contains("surface")) {
        const std::string id = d["surface"].get<std::string>();
        auto it = in.surfaces.find(id);
        if (it == in.surfaces.end()) {
            c.error(Error("REGEN_INPUT_ERROR").with("id", id), "/surface");
            return std::nullopt;
        }
        const approx::Surface3& g = it->second;
        s.spec.surface = kernel::BSplineSurfaceSpec{g.pu, g.pv, g.nu, g.nv, g.Uu, g.Uv, g.P};
        s.bases = {c.f.id() + ".surface"};
        return s;
    }
    const auto resolved = resolveMany(c, in, d["faces"].get<std::vector<std::string>>(), naming::EntityKind::Face, "/faces");
    if (c.hasError()) return std::nullopt;
    for (const auto& ref : resolved.refs)
        for (const auto& e : ref.entities) {
            const auto& fe = in.names.faces.at(e.index);
            if (s.body >= 0 && fe.body != s.body) {
                c.error(refGeometry("faces", "faces of several bodies"), "/faces");
                return std::nullopt;
            }
            s.body = fe.body;
            if (std::find(s.spec.faces.begin(), s.spec.faces.end(), fe.face) != s.spec.faces.end()) continue;
            s.spec.faces.push_back(fe.face);
            s.bases.push_back(in.bodies.at(size_t(fe.body)).bases.at(size_t(fe.face)));
        }
    s.spec.body = in.bodies.at(size_t(s.body)).shape;
    return s;
}

void sheetError(Ctx& c, const Error& e, double thickness) {
    const std::string* detail = e.stringParam("detail");
    auto place = [&]() -> std::string {
        const auto it = e.params.find("point");
        if (it == e.params.end()) return {};
        const auto* p = std::get_if<std::vector<std::string>>(&it->second);
        if (!p || p->size() != 3) return {};
        return pointText(Point3(std::stod((*p)[0]), std::stod((*p)[1]), std::stod((*p)[2])));
    };
    if (e.code == "KERNEL_BUILD_FAILED" && detail && *detail == "curvature") {
        Error out("REGEN_BAD_VALUE");
        out.with("name", std::string("thickness")).with("actual", thickness).with("detail", std::string("curvature")).with("at", place());
        if (const auto it = e.params.find("radius"); it != e.params.end()) out.with("expected", it->second);
        c.error(out, "/thickness");
        return;
    }
    if (e.code == "KERNEL_BUILD_FAILED" && detail && *detail == "self-intersection") {
        c.error(Error("REGEN_SELF_INTERSECTION").with("at", place()), c.f.pattern()->def().contains("surface") ? "/surface" : "/faces");
        return;
    }
    c.kernelError(e);
}

}

EvalPtr evalThicken(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const Json& d = c.f.pattern()->def();
    ToolBuild tool;
    const auto t = c.field(d["thickness"].get<std::string>(), expr::LENGTH, "/thickness");
    if (t && *t <= 0) c.badValue("thickness", *t, "/thickness");
    const auto sheet = sheetOf(c, *input, d);
    if (t && *t > 0 && sheet) {
        const std::string side = d.value("side", std::string("normal"));
        const kernel::SheetSide sd = side == "reverse" ? kernel::SheetSide::Reverse : side == "symmetric" ? kernel::SheetSide::Symmetric : kernel::SheetSide::Normal;
        auto r = kernel::thickenSheet(c.k, sheet->spec, *t, sd, c.cancel);
        if (!r) {
            sheetError(c, r.error(), *t);
        } else {
            tool.shape = r->shape;
            std::vector<std::optional<kernel::Origin::Kind>> kinds;
            for (const auto& o : r->history.faceOrigins) kinds.push_back(o.empty() ? std::nullopt : std::optional(o.front().kind));
            tool.bases = naming::thickenBases(c.f.id(), kinds);
            tool.ok = true;
        }
    }
    return commitTool(c, input, st, d.value("operation", std::string("new")), tool, cancelledOut);
}

EvalPtr evalSurfaceTrim(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const Json& d = c.f.pattern()->def();
    const auto sheet = sheetOf(c, *input, d);
    if (!sheet) return finish(c, input);
    const bool keepNormal = d.value("keep", std::string("normal")) != "reverse";
    naming::InputNames sheetNames;
    sheetNames.bases = sheet->bases;
    int divided = 0;
    for (size_t bi = 0; bi < st->bodies.size(); ++bi) {
        if (cancelled(c.cancel)) return cancelledResult(cancelledOut);
        if (int(bi) == sheet->body) continue;
        Body& b = st->bodies[bi];
        auto r = kernel::trimBySheet(c.k, b.shape, sheet->spec, keepNormal, c.cancel);
        if (!r) {
            const std::string* detail = r.error().stringParam("detail");
            if (r.error().code == "KERNEL_BUILD_FAILED" && detail && *detail == "not divided") continue;
            sheetError(c, r.error(), 0);
            return fail(c, input, cancelledOut);
        }
        std::vector<Error> nw;
        b.bases = naming::assignBases(naming::OpKind::Boolean, c.f.id(), *r, {bodyInputNames(*input, int(bi), b.bases), sheetNames}, &nw);
        for (auto& w : nw) c.warning(w);
        b.shape = r->shape;
        ++divided;
    }
    if (!divided) {
        c.error(refGeometry(d.contains("surface") ? "surface" : "faces", "does not divide a body"), d.contains("surface") ? "/surface" : "/faces");
        return finish(c, input);
    }
    rename(c.k, *st);
    nameTableMessages(c, *input, *st);
    return finish(c, st);
}

}
