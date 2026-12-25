// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "appearance/appearance.h"
#include "appearance/appearance_export.h"

#include <array>
#include <optional>

namespace construe::appearance {

enum class Level { Instance, Face, Body, Part, Material, Default };
CONSTRUE_APPEARANCE_API const char* levelName(Level l);

struct Resolved {
    Appearance appearance;
    Level level = Level::Default;
};

using Rgb = std::array<uint8_t, 3>;

struct PartLevels {
    const Appearance* face = nullptr;
    std::optional<Rgb> faceColor;
    const Appearance* body = nullptr;
    const Appearance* part = nullptr;
    std::optional<Rgb> partColor;
    const Appearance* material = nullptr;
    std::optional<Rgb> materialColor;
};

CONSTRUE_APPEARANCE_API Appearance defaultAppearance();

CONSTRUE_APPEARANCE_API Resolved resolve(const Appearance* instance, const std::optional<Rgb>& instanceColor, const PartLevels& part);

}
