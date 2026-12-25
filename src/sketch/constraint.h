// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace construe::sketch {

struct Branch {
    enum class Kind { Side, Contact, Angle };
    Kind kind = Kind::Side;
    int side = 1;
    std::string contact = "External";
    int sign = 1;
    bool supplementary = false;
    bool operator==(const Branch&) const = default;
};

struct Constraint {
    std::string id;
    std::string type;
    std::vector<std::string> refs;
    std::vector<double> target;
    std::optional<std::array<double, 2>> vector;
    std::optional<double> rotation;
    std::optional<std::string> value;
    std::optional<bool> driving;
    std::optional<std::string> name;
    std::optional<std::string> arc;
    bool diametral = false;
    std::optional<Branch> branch;
    std::optional<std::array<double, 2>> labelOffset;
    std::optional<std::array<double, 2>> glyphOffset;
    bool automatic = false;
    std::vector<Constraint> yielded;
    std::optional<std::string> bound;
};

}
