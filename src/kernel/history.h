// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "kernel/profile.h"
#include "kernel/shape.h"

#include <vector>

namespace construe::kernel {

enum class ProfileRole { Side, CapStart, CapEnd };

struct InputFace {
    int operand = 0;
    int face = 0;
    bool operator==(const InputFace&) const = default;
};

struct Origin {
    enum class Kind { Profile, FromFace, FromEdge, FromVertex, Offset };
    Kind kind = Kind::Profile;
    ProfileRole role = ProfileRole::Side;
    SegmentId segment;
    InputFace input;
    bool modified = false;
    int operand = 0;
    std::vector<int> edges;
    int vertex = 0;
};

struct History {
    std::vector<std::vector<Origin>> faceOrigins;
    std::vector<InputFace> deletedFaces;
};

struct OpResult {
    Shape shape;
    History history;
    std::vector<Error> warnings;
};

struct FaceBlend {
    OpResult tool;
    bool cut = true;
    OpResult sector;
};

}
