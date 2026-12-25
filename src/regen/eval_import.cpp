// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"
#include "kernel/kernel_face_copy.h"
#include "kernel/kernel_exchange.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_healing.h"
#include "kernel/kernel_topology.h"
#include "regen/regen.h"

namespace construe::regen {

using namespace detail;

EvalPtr RegenEngine::evalImport(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& ) {
    [[maybe_unused]] const doc::Feature& f = c.f;
    const Json& d = f.pattern()->def();
    auto shape = exchange(k_).shapeFromBrep(d.value("brep", std::string()));
    if (!shape) {
        c.error(shape.error(), "/brep");
        return finish(c, input);
    }
    if (const auto v = healing(k_).checkValidity(*shape); !v.valid) {
        std::string issues;
        for (const auto& i : v.issues) issues += (issues.empty() ? "" : ", ") + i;
        c.warning(Error("REGEN_IMPORT_INVALID").with("detail", issues));
    }
    const int nf = topology(k_).counts(*shape).faces;
    std::vector<std::string> bases;
    for (int i = 0; i < nf; ++i) bases.push_back(f.id() + ".face(" + std::to_string(i + 1) + ")");
    st->tools[f.id()] = ToolEntry{*shape, bases, "add", {}, {}, {}, {}};
    auto parts = split(k_, *shape, bases);
    assignIds(k_, parts, "body:" + f.id(), false, true);
    for (auto& p : parts) st->bodies.push_back(p);
    rename(k_, *st);
    nameTableMessages(c, *input, *st);
    return finish(c, st);
}

EvalPtr RegenEngine::evalSurfaceCopy(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& ) {
    const auto* fc = faceCopies(k_);
    if (!fc) {
        c.error(Error("KERNEL_NOT_SUPPORTED").with("name", std::string("faceFromBrep")), "/brep");
        return finish(c, input);
    }
    if (auto face = fc->faceFromBrep(c.f.pattern()->def().value("brep", std::string())); !face) c.error(face.error(), "/brep");
    return finish(c, input);
}

}
