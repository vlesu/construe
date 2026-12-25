// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_view/place_pick.h"

#include "api_assembly/assembly_state.h"

namespace construe::app {

Result<PlacePick> placeFaceOf(api::Session& s, PickTarget::Kind kind, const std::string& ref, const std::string& preferFace) {
    using K = PickTarget::Kind;
    std::string face;
    if (kind == K::Face) {
        face = ref;
    } else if (kind == K::Plane) {
        auto f = api_assembly::of(s).planeFace(ref);
        if (!f) return f.error();
        face = *f;
    } else if (kind == K::Edge || kind == K::Axis || kind == K::SketchEntity || kind == K::Vertex || kind == K::Origin) {
        auto f = api_assembly::of(s).holeAxisFaces(ref, preferFace);
        if (!f) return f.error();
        face = f->front();
    } else {
        return Error("SOL_AXIS_NO_HOLE").with("name", ref);
    }
    PlacePick out;
    out.ref = face;
    if (const auto si = api_assembly::of(s).assemblyFaceSurface(face)) {
        out.kind = si->kind;
        if (si->kind == kernel::SurfaceInfo::Kind::Cylinder) out.diameter = 2 * si->radius;
    }
    return out;
}

std::vector<PickTarget::Kind> placePickKinds() {
    using K = PickTarget::Kind;
    return {K::Face, K::Edge, K::Vertex, K::Plane, K::Axis, K::SketchEntity};
}

}
