// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "fcstd/fcstd_export.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace construe::fcstd::xml {

struct CONSTRUE_FCSTD_API Element {
    std::string name;
    std::vector<std::pair<std::string, std::string>> attrs;
    std::vector<Element> children;
    int line = 0;

    const std::string* attr(const std::string& key) const;
    std::string attrOr(const std::string& key, const std::string& fallback = {}) const;
    const Element* child(const std::string& n) const;
};

CONSTRUE_FCSTD_API Result<Element> parse(const std::string& text);

}
