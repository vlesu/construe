// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_solutions/solution_catalog.h"

#include "api/theme_host.h"

namespace construe::api_solutions {

SolutionCatalog::SolutionCatalog(Session& s) : s_(&s) {}

SolutionCatalog catalogOf(Session& s) {
    return SolutionCatalog(s);
}

const SolutionCatalog catalogOf(const Session& s) {
    return SolutionCatalog(const_cast<Session&>(s));
}

std::shared_ptr<const solutions::Catalog> SolutionCatalog::solutionCatalog() const {
    return ThemeHost(*s_).solutionCatalog();
}

}
