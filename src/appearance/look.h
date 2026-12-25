// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "appearance/appearance.h"
#include "appearance/appearance_export.h"
#include "appearance/png.h"
#include "appearance/resolve.h"
#include "appearance/shading.h"

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace construe::appearance {

struct CONSTRUE_APPEARANCE_API BodyLook {
    std::string bodyId;
    Appearance body;
    Level level = Level::Default;
    std::map<std::string, Appearance> faces;
    std::map<int, std::string> faceNames;
    Mat3 linear = Mat3::Identity();
    Vec3 shift = Vec3::Zero();
    const Appearance& faceAppearance(const std::string& face) const;
    const Appearance& faceAppearance(int faceIndex) const;
};

struct CONSTRUE_APPEARANCE_API Looks {
    std::vector<BodyLook> bodies;
    std::map<std::string, std::shared_ptr<const Image>> images;
    const BodyLook* find(const std::string& bodyId) const;
    bool textured() const;
    Textures textures(const Appearance& a) const;

private:
    mutable std::map<std::string, std::shared_ptr<const Texture>> made_;
    std::shared_ptr<std::mutex> lock_ = std::make_shared<std::mutex>();
};

}
