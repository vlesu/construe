// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "cam/cam_export.h"
#include "cam/library.h"
#include "cam/machining.h"
#include "cam/planning.h"

#include "base_error/error.h"
#include "base_json/json.h"

#include <string>
#include <vector>

namespace construe::cam {

struct ProgramInput {
    std::string name;
    int number = 1;
    const Machining* machining = nullptr;
    size_t setup = 0;
    std::vector<OperationPath> paths;
    SetupFrame frame;
};

CONSTRUE_CAM_API Result<std::string> postProgram(const ProgramInput& in, const Post& post, const Json& params);

CONSTRUE_CAM_API std::string setupSheet(const std::vector<ProgramInput>& setups, const std::string& pngBase64, const std::string& language);

}
