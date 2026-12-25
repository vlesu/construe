// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "kernel/operation_params.h"
#include "kernel/shape.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::kernel {

struct StepComponent {
    int product = 0;
    Motion motion;
    std::string name;
};
struct StepProduct {
    std::string name;
    std::optional<std::string> color;
    std::optional<Shape> shape;
    std::map<int, std::string> faceColors;
    std::vector<StepComponent> components;
};
struct StepModel {
    std::vector<StepProduct> products;
    int root = 0;
    int sewnBodies = 0;
    int openFaces = 0;
};
struct IgesWriteOptions {
    bool surfaces = false;
};

}
