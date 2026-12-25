// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "doc/types.h"
#include "elastic/elastic.h"
#include "expr/variables.h"
#include "regen/regen_export.h"
#include "regen/results.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::regen {

struct ElasticEntry {
    elastic::Params params;
    elastic::Material material;
    std::optional<elastic::Spring> spring;
    std::optional<elastic::Working> working;
    std::vector<double> points;
    std::string state;
    std::optional<double> value;
    std::optional<elastic::State> current;
    std::vector<Message> messages;
};

CONSTRUE_REGEN_API std::optional<ElasticEntry> elasticOf(const doc::Document& d, const doc::Element& el,
                                                        const expr::VariableTable& vars);
CONSTRUE_REGEN_API std::string feaKey(const doc::Document& d, const doc::Element& el);
CONSTRUE_REGEN_API elastic::Wire wireOf(const std::string& name);
CONSTRUE_REGEN_API elastic::Ends endsOf(const std::string& name);

}
