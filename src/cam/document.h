// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "cam/cam_export.h"
#include "cam/machining.h"

#include "base_error/error.h"

#include <string>
#include <vector>

namespace construe::doc {
struct Document;
struct Element;
}

namespace construe::cam {

CONSTRUE_CAM_API Result<Machining> machiningOf(const doc::Document& d, const std::string& machiningId);

struct ThreadRef {
    std::string designation, face;
    bool left = false;
};
CONSTRUE_CAM_API std::vector<ThreadRef> threadRefs(const doc::Element& part);

}
