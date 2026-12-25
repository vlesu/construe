// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_solutions/api_solutions_export.h"

#include "solutions/solutions.h"

#include <memory>

namespace construe::api {

class Session;

}

namespace construe::api_solutions {

using namespace construe::api;

class CONSTRUE_API_SOLUTIONS_API SolutionCatalog {
public:
    explicit SolutionCatalog(Session& s);

    std::shared_ptr<const solutions::Catalog> solutionCatalog() const;

private:
    Session* s_;
};

CONSTRUE_API_SOLUTIONS_API SolutionCatalog catalogOf(Session& s);
CONSTRUE_API_SOLUTIONS_API const SolutionCatalog catalogOf(const Session& s);

}
