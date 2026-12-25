// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_json/json.h"
#include "base_geom/math.h"
#include "appearance/appearance_export.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace construe::appearance {

using Json = construe::Json;

inline constexpr double TEXTURE_DEFAULT_SCALE_MM = 100.0;
inline constexpr double DEFAULT_ROUGHNESS = 0.5;
inline constexpr int IMAGE_MAX_SIDE = 2048;
inline constexpr std::size_t IMAGE_MAX_BYTES = std::size_t{8} << 20;
inline constexpr std::size_t IMAGES_MAX_COUNT = 64;
inline constexpr std::size_t IMAGES_MAX_TOTAL_BYTES = std::size_t{64} << 20;

struct Projection {
    enum class Kind { Box, Planar, Cylindrical };
    Kind kind = Kind::Box;
    Point3 origin = Point3::Zero();
    Vec3 u = Vec3::UnitX(), v = Vec3::UnitY();
    double scale = TEXTURE_DEFAULT_SCALE_MM;
    double rotation = 0;
    double du = 0, dv = 0;
    std::optional<double> radius;
    Vec3 w() const { return u.cross(v); }
};

CONSTRUE_APPEARANCE_API const char* kindName(Projection::Kind k);
CONSTRUE_APPEARANCE_API std::optional<Projection::Kind> kindFromName(const std::string& n);

struct Library {
    std::string id;
    int version = 1;
};

struct Appearance {
    std::string name;
    std::optional<Library> library;
    std::array<uint8_t, 3> baseColor{0xC3, 0xCC, 0xD6};
    std::string baseTexture, normalMap, roughnessMap;
    double metallic = 0, roughness = DEFAULT_ROUGHNESS, opacity = 1;
    std::optional<double> normalStrength;
    std::optional<Projection> projection;
    bool textured() const { return !baseTexture.empty() || !normalMap.empty() || !roughnessMap.empty(); }
};

CONSTRUE_APPEARANCE_API std::string hexColor(const std::array<uint8_t, 3>& c);
CONSTRUE_APPEARANCE_API std::optional<std::array<uint8_t, 3>> parseHexColor(const std::string& s);

CONSTRUE_APPEARANCE_API Appearance colorAppearance(const std::array<uint8_t, 3>& rgb);

CONSTRUE_APPEARANCE_API Json toJson(const Appearance& a);
CONSTRUE_APPEARANCE_API Result<Appearance> fromJson(const Json& j, const std::string& path = "");
CONSTRUE_APPEARANCE_API std::string canonical(const Appearance& a);
inline bool sameAppearance(const Appearance& a, const Appearance& b) { return canonical(a) == canonical(b); }

CONSTRUE_APPEARANCE_API Projection initialBinding(Projection::Kind kind, const BBox3& box, double scale);

}
