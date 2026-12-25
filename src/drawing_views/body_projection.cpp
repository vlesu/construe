// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/body_projection.h"

#include "kernel/kernel.h"
#include "kernel/kernel_hlr_select.h"
#include "kernel/kernel_measure.h"

#include <algorithm>

namespace construe::drawing {

ViewFrame viewFrame(const BBox3& box, const kernel::Motion& m, const kernel::ViewDirection& view) {
    ViewFrame f;
    if (box.isEmpty()) return f;
    const Vec3 right = view.up.cross(view.toViewer);
    Eigen::Matrix3d R;
    R << m.r[0], m.r[1], m.r[2], m.r[3], m.r[4], m.r[5], m.r[6], m.r[7], m.r[8];
    for (int c = 0; c < 8; ++c) {
        const Vec3 corner((c & 1) ? box.max().x() : box.min().x(), (c & 2) ? box.max().y() : box.min().y(), (c & 4) ? box.max().z() : box.min().z());
        const Vec3 p = R * corner + m.t;
        const double u = p.dot(right), v = p.dot(view.up), w = p.dot(view.toViewer);
        f.x0 = std::min(f.x0, u), f.x1 = std::max(f.x1, u), f.y0 = std::min(f.y0, v), f.y1 = std::max(f.y1, v);
        if (c == 0) f.z0 = f.z1 = w;
        f.z0 = std::min(f.z0, w), f.z1 = std::max(f.z1, w);
    }
    return f;
}

std::vector<std::vector<int>> bodyScenes(const std::vector<ViewFrame>& frames) {
    auto hides = [](const ViewFrame& a, const ViewFrame& b) {
        return !a.empty() && !b.empty() && a.x0 <= b.x1 && b.x0 <= a.x1 && a.y0 <= b.y1 && b.y0 <= a.y1 && b.z1 > a.z0;
    };
    std::vector<std::vector<int>> out(frames.size());
    for (size_t i = 0; i < frames.size(); ++i) {
        out[i].push_back(int(i));
        for (size_t j = 0; j < frames.size(); ++j)
            if (j != i && hides(frames[i], frames[j])) out[i].push_back(int(j));
    }
    return out;
}

kernel::HlrProjection assembleProjection(const std::vector<std::shared_ptr<const kernel::HlrProjection>>& parts) {
    kernel::HlrProjection out;
    auto add = [](std::vector<kernel::ViewCurve>& to, const std::vector<kernel::ViewCurve>& from) { to.insert(to.end(), from.begin(), from.end()); };
    for (const auto& p : parts) {
        if (!p) continue;
        add(out.visible, p->visible);
        add(out.hidden, p->hidden);
        add(out.visibleSmooth, p->visibleSmooth);
        add(out.hiddenSmooth, p->hiddenSmooth);
        out.warnings.insert(out.warnings.end(), p->warnings.begin(), p->warnings.end());
    }
    kernel::promoteOuterContour(out);
    return out;
}

Result<kernel::HlrProjection> projectByBodies(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                                              const kernel::ViewDirection& view, const kernel::HlrParams& params, const Cancel* cancel) {
    std::vector<ViewFrame> frames;
    for (const auto& b : bodies) frames.push_back(b.shape.null() ? ViewFrame{} : viewFrame(kernel::measure(k).bbox(b.shape), b.motion, view));
    const auto scenes = bodyScenes(frames);
    std::vector<std::shared_ptr<const kernel::HlrProjection>> parts;
    for (const auto& sc : scenes) {
        std::vector<kernel::PlacedShape> scene;
        for (int j : sc) scene.push_back(bodies[size_t(j)]);
        auto r = kernel::hiddenLineProjectionOf(k, scene, {0}, view, params, cancel);
        if (!r) return r.error();
        parts.push_back(std::make_shared<const kernel::HlrProjection>(std::move(*r)));
    }
    return assembleProjection(parts);
}

}
