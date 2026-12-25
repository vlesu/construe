// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "appearance/resolve.h"

namespace construe::appearance {

const char* levelName(Level l) {
    switch (l) {
    case Level::Instance: return "instance";
    case Level::Face: return "face";
    case Level::Body: return "body";
    case Level::Part: return "part";
    case Level::Material: return "material";
    case Level::Default: return "default";
    }
    return "default";
}

Appearance defaultAppearance() { return colorAppearance({0xC3, 0xCC, 0xD6}); }

Resolved resolve(const Appearance* instance, const std::optional<Rgb>& instanceColor, const PartLevels& part) {
    if (instance) return {*instance, Level::Instance};
    if (instanceColor) return {colorAppearance(*instanceColor), Level::Instance};
    if (part.face) return {*part.face, Level::Face};
    if (part.faceColor) {
        for (const Appearance* below : {part.body, part.part})
            if (below) {
                if (!below->textured()) break;
                Appearance a = *below;
                a.baseColor = *part.faceColor;
                return {a, Level::Face};
            }
        return {colorAppearance(*part.faceColor), Level::Face};
    }
    if (part.body) return {*part.body, Level::Body};
    if (part.part) return {*part.part, Level::Part};
    if (part.partColor) return {colorAppearance(*part.partColor), Level::Part};
    if (part.material) return {*part.material, Level::Material};
    if (part.materialColor) return {colorAppearance(*part.materialColor), Level::Material};
    return {defaultAppearance(), Level::Default};
}

}
