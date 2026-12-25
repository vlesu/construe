// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_json/json.h"
#include "solutions/solutions.h"

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {

struct SolutionPlan {
    Json report;
    std::optional<Error> error;
    std::vector<Error> warnings;
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> options;
    std::map<std::string, std::vector<std::string>> suitable;
    std::map<std::string, std::vector<std::string>> unchecked;
    std::map<std::string, Json> values;
    std::map<std::string, std::map<std::string, Error>> reasons;
    bool packEndRequired = false;
    std::vector<solutions::FitPlan> fits;
};
struct SolutionRecordingOf {
    solutions::Recording recording;
    std::string dir;
};

}
