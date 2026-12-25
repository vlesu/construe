// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sheet/sheet.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_exchange.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"

#include <cmath>

namespace construe::api {

using namespace sheet_detail;

Result<FormToolBody> SheetApi::formTool(const std::string& element) {
    const int ei = self().doc().elementIndex(element);
    if (ei < 0 || self().doc().elements()[size_t(ei)].kind() != "part") return notFound(element);
    auto d = self().exportDocument(element);
    if (!d) return d.error();
    auto pr = self().elementResult(*d);
    if (!pr) return pr.error();
    if (!(*pr)->final || (*pr)->final->bodies.size() != 1)
        return Error("SHEET_FORM_TOOL").with("id", element).with("detail", std::string("bodies"));
    kernel::Motion toTool;
    toTool.r = {1, 0, 0, 0, 0, -1, 0, 1, 0};
    auto moved = kernel::build(self().kernel()).transform((*pr)->final->bodies.front().shape, toTool);
    if (!moved) return moved.error();
    const kernel::Shape& s = moved->shape;
    FormToolBody out;
    const int nf = kernel::topology(self().kernel()).counts(s).faces;
    for (int i = 0; i < nf && !out.base; ++i) {
        const auto si = kernel::geometry(self().kernel()).faceSurface(s, i);
        if (si.kind != kernel::SurfaceInfo::Kind::Plane || std::abs(si.point.z()) > 1e-6) continue;
        const Point3 c = kernel::measure(self().kernel()).faceCentroid(s, i);
        if (std::abs(c.z()) > 1e-6) continue;
        if (kernel::geometry(self().kernel()).faceNormalAt(s, i, c).z() < -1 + 1e-9) out.base = i + 1;
    }
    if (!out.base) return Error("SHEET_FORM_TOOL").with("id", element).with("detail", std::string("base"));
    auto b = kernel::exchange(self().kernel()).shapeToBrep(s);
    if (!b) return b.error();
    out.brep = std::move(*b);
    return out;
}

}
