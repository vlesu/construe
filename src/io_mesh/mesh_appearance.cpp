// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "io_mesh/mesh_appearance.h"

#include "appearance/shading.h"
#include "io_mesh/png_write.h"

#include <cmath>
#include <map>
#include <numbers>
#include <tuple>

namespace construe::exchange::detail {

std::vector<const appearance::Appearance*> triangleAppearances(const ExportMesh& e) {
    if (!e.looks || e.look < 0 || size_t(e.look) >= e.looks->bodies.size()) return {};
    const appearance::BodyLook& bl = e.looks->bodies[size_t(e.look)];
    std::vector<const appearance::Appearance*> out(e.mesh.triangles.size() / 3, &bl.body);
    for (const auto& fr : e.mesh.faceRanges) {
        const appearance::Appearance* a = &bl.faceAppearance(fr.name);
        for (uint32_t t = fr.firstTriangle; t < fr.firstTriangle + fr.count && t < out.size(); ++t) out[t] = a;
    }
    if (!anyBeyondColor(out)) return {};
    return out;
}

bool anyTextured(const std::vector<const appearance::Appearance*>& per) {
    for (const auto* a : per)
        if (a && a->textured()) return true;
    return false;
}

bool anyBeyondColor(const std::vector<const appearance::Appearance*>& per) {
    for (const auto* a : per)
        if (a && (a->textured() || a->metallic != 0 || a->roughness != appearance::DEFAULT_ROUGHNESS || a->opacity < 1)) return true;
    return false;
}

UvMesh uvMesh(const ExportMesh& e, const std::vector<const appearance::Appearance*>& per) {
    UvMesh out;
    const BodyMesh& m = e.mesh;
    std::map<std::tuple<uint32_t, double, double>, uint32_t> at;
    auto point = [&](uint32_t i) { return Point3(m.positions[3 * size_t(i)], m.positions[3 * size_t(i) + 1], m.positions[3 * size_t(i) + 2]); };
    for (size_t t = 0; t * 3 + 2 < m.triangles.size(); ++t) {
        const uint32_t v[3] = {m.triangles[3 * t], m.triangles[3 * t + 1], m.triangles[3 * t + 2]};
        double U[3] = {0, 0, 0}, V[3] = {0, 0, 0};
        const appearance::Appearance* a = t < per.size() ? per[t] : nullptr;
        if (a && a->projection) {
            const appearance::Projection& pr = *a->projection;
            const Point3 P[3] = {point(v[0]), point(v[1]), point(v[2])};
            if (pr.kind == appearance::Projection::Kind::Cylindrical) {
                double phi[3];
                for (int k = 0; k < 3; ++k) phi[k] = appearance::cylinderAngle(pr, P[k]);
                const double lo = std::min({phi[0], phi[1], phi[2]}), hi = std::max({phi[0], phi[1], phi[2]});
                const bool across = lo < 0 && hi >= 0 && hi - lo > std::numbers::pi;
                for (int k = 0; k < 3; ++k) {
                    const auto c = appearance::cylinderCoord(pr, P[k], across && phi[k] < 0 ? phi[k] + 2 * std::numbers::pi : phi[k]);
                    U[k] = c.U, V[k] = c.V;
                }
            } else {
                const Vec3 tn = (P[1] - P[0]).cross(P[2] - P[0]);
                const int plane = appearance::dominantPlane(pr, tn.norm() > 0 ? Vec3(tn.normalized()) : pr.w());
                for (int k = 0; k < 3; ++k) {
                    const auto c = appearance::planeCoord(pr, P[k], plane);
                    U[k] = c.U, V[k] = c.V;
                }
            }
        }
        for (int k = 0; k < 3; ++k) {
            const auto key = std::make_tuple(v[k], U[k], V[k]);
            auto it = at.find(key);
            if (it == at.end()) {
                it = at.emplace(key, uint32_t(out.source.size())).first;
                out.source.push_back(v[k]);
                out.uv.push_back(U[k]);
                out.uv.push_back(V[k]);
            }
            out.triangles.push_back(it->second);
        }
    }
    return out;
}

std::string picturePng(const appearance::Looks& looks, const std::string& ref) {
    auto it = looks.images.find(ref);
    if (it == looks.images.end() || !it->second) return {};
    return encodePng(it->second->width, it->second->height, it->second->rgba);
}

std::string metallicRoughnessPng(const appearance::Looks& looks, const std::string& ref) {
    auto it = looks.images.find(ref);
    if (it == looks.images.end() || !it->second) return {};
    std::vector<uint8_t> rgba = it->second->rgba;
    for (size_t i = 0; i + 3 < rgba.size(); i += 4) rgba[i] = 0, rgba[i + 2] = 255, rgba[i + 3] = 255;
    return encodePng(it->second->width, it->second->height, rgba);
}

}
