// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"

#include <optional>

namespace construe::app {

inline constexpr const char* ELEMENT_MIME_TYPE = "application/x-construe-element";

class ElementClipboard {
public:
    static void put(const Json& data);
    static std::optional<Json> get();
    static const std::optional<Json>& internal();
    static void clear();
};

}
