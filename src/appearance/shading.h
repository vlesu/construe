// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "appearance/appearance.h"
#include "appearance/appearance_export.h"
#include "appearance/png.h"

#include <array>
#include <memory>
#include <vector>

namespace construe::appearance {

inline constexpr double AMBIENT = 0.35;

struct Texture {
    std::vector<Image> levels;
    bool srgb = true;
};
CONSTRUE_APPEARANCE_API std::shared_ptr<const Texture> makeTexture(Image img, bool srgb);
CONSTRUE_APPEARANCE_API std::array<double, 4> sample(const Texture& t, double U, double V, double lod);

CONSTRUE_APPEARANCE_API double srgbToLinear(double c);
CONSTRUE_APPEARANCE_API double linearToSrgb(double c);

struct PlaneCoord {
    double U = 0, V = 0;
    Vec3 tangent = Vec3::UnitX(), bitangent = Vec3::UnitY();
    double weight = 1;
};
CONSTRUE_APPEARANCE_API std::vector<PlaneCoord> project(const Projection& pr, const Point3& p, const Vec3& n);
CONSTRUE_APPEARANCE_API int dominantPlane(const Projection& pr, const Vec3& triangleNormal);
CONSTRUE_APPEARANCE_API PlaneCoord planeCoord(const Projection& pr, const Point3& p, int plane);
CONSTRUE_APPEARANCE_API double cylinderAngle(const Projection& pr, const Point3& p);
CONSTRUE_APPEARANCE_API PlaneCoord cylinderCoord(const Projection& pr, const Point3& p, double phi);

struct Textures {
    std::shared_ptr<const Texture> base, normal, roughness;
};

struct ShadeInput {
    const Appearance* appearance = nullptr;
    const Textures* textures = nullptr;
    Point3 p = Point3::Zero();
    Vec3 n = Vec3::UnitZ();
    Vec3 view = Vec3::UnitZ();
    double mmPerPixel = 0;
};
CONSTRUE_APPEARANCE_API std::array<double, 4> shade(const ShadeInput& in);

}
