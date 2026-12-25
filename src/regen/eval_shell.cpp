// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "regen/regen.h"

#include <map>
#include <set>

namespace construe::regen {

using namespace detail;

EvalPtr RegenEngine::evalShellDraft(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    [[maybe_unused]] const doc::Feature& f = c.f;
    [[maybe_unused]] const Cancel* cancel = c.cancel;
    const Json& d = f.pattern()->def();
    std::map<int, std::vector<int>> perBody;
    const auto resolved = resolveMany(c, *input, d["faces"].get<std::vector<std::string>>(), naming::EntityKind::Face, "/faces");
    for (const auto& ref : resolved.refs)
        for (const auto& e : ref.entities) {
            const auto& fe = input->names.faces.at(e.index);
            auto& lst = perBody[fe.body];
            if (std::find(lst.begin(), lst.end(), fe.face) == lst.end()) lst.push_back(fe.face);
        }
    if (c.hasError()) return finish(c, input);
    std::function<Result<kernel::OpResult>(const Body&, const std::vector<int>&)> op;
    std::vector<std::string> draftWall;
    if (f.type() == doc::FeatureType::Draft) {
        const auto pl = refPlane(c, *input, d["neutral"], "/neutral");
        const auto a = c.field(d["angle"].get<std::string>(), expr::ANGLE, "/angle");
        if (a && !(*a > 0 && *a < PI / 2)) {
            c.badValue("angle", *a, "/angle");
            return finish(c, input);
        }
        if (!pl || !a) return finish(c, input);
        const Vec3 pull = pl->normal.normalized() * (d.contains("reverse") && d["reverse"].get<bool>() ? -1.0 : 1.0);
        const Point3 p0 = pl->origin;
        const double ang = *a;
        op = [this, pull, p0, ang, cancel](const Body& b, const std::vector<int>& faces) {
            return kernel::build(k_).draft(b.shape, faces, p0, pull, ang, cancel);
        };
        std::map<int, std::set<std::string>> walled;
        for (const auto& fe : input->names.faces)
            if (auto o = naming::outerBaseOfInner(fe.base)) walled[fe.body].insert(*o);
        std::vector<std::string> ids;
        for (const auto& ref : resolved.refs)
            for (const auto& e : ref.entities) {
                const auto& fe = input->names.faces.at(e.index);
                const bool wall = naming::outerBaseOfInner(fe.base) || (walled.count(fe.body) && walled.at(fe.body).count(fe.base));
                if (wall && std::find(ids.begin(), ids.end(), ref.name) == ids.end()) ids.push_back(ref.name);
            }
        draftWall = std::move(ids);
    }
    if (!op) {
        const auto t = c.field(d["thickness"].get<std::string>(), expr::LENGTH, "/thickness");
        if (!t) return finish(c, input);
        if (*t <= 0) {
            c.badValue("thickness", *t, "/thickness");
            return finish(c, input);
        }
        const bool outward = d.contains("outward") && d["outward"].get<bool>();
        const double th = *t;
        op = [this, th, outward, cancel](const Body& b, const std::vector<int>& faces) {
            return kernel::build(k_).shell(b.shape, faces, th, outward, cancel);
        };
    }
    for (auto& [bi, faces] : perBody) {
        if (cancelled(c.cancel)) return cancelledResult(cancelledOut);
        Body& b = st->bodies.at(bi);
        auto r = op(b, faces);
        if (!r) {
            c.kernelError(r.error());
            return fail(c, input, cancelledOut);
        }
        c.kernelWarnings(r->warnings);
        naming::InputNames in = bodyInputNames(*input, bi, b.bases);
        std::vector<Error> nw;
        b.bases = naming::assignBases(naming::OpKind::Boolean, f.id(), *r, {in}, &nw);
        for (auto& w : nw) c.warning(w);
        if (!noSelfIntersection(c, r->shape, b.bases)) return fail(c, input, cancelledOut);
        b.shape = r->shape;
    }
    if (!draftWall.empty()) c.warning(Error("REGEN_DRAFT_WALL").with("ids", draftWall));
    rename(k_, *st);
    nameTableMessages(c, *input, *st);
    return finish(c, st);
}

}
