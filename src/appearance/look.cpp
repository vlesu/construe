// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "appearance/look.h"

namespace construe::appearance {

const Appearance& BodyLook::faceAppearance(const std::string& face) const {
    auto it = faces.find(face);
    return it == faces.end() ? body : it->second;
}

const Appearance& BodyLook::faceAppearance(int faceIndex) const {
    auto it = faceNames.find(faceIndex);
    return it == faceNames.end() ? body : faceAppearance(it->second);
}

const BodyLook* Looks::find(const std::string& bodyId) const {
    for (const auto& b : bodies)
        if (b.bodyId == bodyId) return &b;
    return nullptr;
}

bool Looks::textured() const {
    for (const auto& b : bodies) {
        if (b.body.textured()) return true;
        for (const auto& [_, a] : b.faces)
            if (a.textured()) return true;
    }
    return false;
}

Textures Looks::textures(const Appearance& a) const {
    const auto get = [&](const std::string& ref, bool srgb) -> std::shared_ptr<const Texture> {
        if (ref.empty()) return nullptr;
        const std::string key = ref + (srgb ? "#s" : "#l");
        std::lock_guard<std::mutex> g(*lock_);
        if (auto it = made_.find(key); it != made_.end()) return it->second;
        auto im = images.find(ref);
        std::shared_ptr<const Texture> t = im == images.end() || !im->second ? nullptr : makeTexture(*im->second, srgb);
        made_[key] = t;
        return t;
    };
    return {get(a.baseTexture, true), get(a.normalMap, false), get(a.roughnessMap, false)};
}

}
