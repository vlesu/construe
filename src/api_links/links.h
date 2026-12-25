// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_links/api_links_export.h"

#include "api/session_types.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {

class Session;

}

namespace construe::api_links {

using namespace construe::api;

class CONSTRUE_API_LINKS_API Links {
public:
    explicit Links(Session& s);

    std::vector<std::string> linkChanges() const;
    std::vector<std::pair<std::string, std::optional<Error>>> linkedFiles() const;
    Result<std::vector<std::string>> refreshLinks();
    static Result<std::vector<ElementSummary>> fileElements(const std::string& path);
    static std::vector<std::string> referencedFiles(const std::string& text, const std::string& path, int room,
                                                    std::uintmax_t maxBytes);

private:
    Session* s_;
};

CONSTRUE_API_LINKS_API Links of(Session& s);
CONSTRUE_API_LINKS_API const Links of(const Session& s);

}
