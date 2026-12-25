// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/rename_refs.h"

#include "base_util/strings.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "base_geom/approx.h"
#include "base_error/cancel.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"
#include "kernel/kernel_fwd.h"
#include "kernel/operation_params.h"
#include "kernel/profile.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "regen/public_constants.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "base_json/json.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"
#include "regen/frame_profile.h"
#include "sketch/sketch.h"
#include "regen/connections.h"
#include "regen/part_queries.h"
#include "regen/rebuild.h"
#include "sketch/formula_curve.h"
#include "solutions/solutions.h"

#include <algorithm>
#include <regex>
#include <set>

namespace construe::api {

Result<std::string> checkedObjectName(const std::string& name) {
    std::string n = trim(name);
    if (n.empty()) return Error("API_INVALID_NAME").with("name", name);
    return n;
}

std::set<std::string> localQualifiers(const doc::Document& d) {
    const auto q = regen::instanceQualifiers(d);
    std::set<std::string> out;
    for (const auto& el : d.elements())
        for (const auto& in : el.instances())
            if (in.refFile().empty())
                if (auto it = q.find(in.id()); it != q.end()) out.insert(it->second);
    return out;
}

int rewriteInstanceQualifiers(doc::Document& d, const std::map<std::string, std::string>& before) {
    const auto after = regen::instanceQualifiers(d);
    std::map<std::string, std::string> changed;
    for (const auto& [inst, q] : before)
        if (auto it = after.find(inst); it != after.end() && it->second != q) changed[q] = it->second;
    if (changed.empty()) return 0;
    const auto fn = [&](const std::string& n) -> std::optional<std::string> {
        const size_t dot = n.find('.');
        if (dot == std::string::npos) return std::nullopt;
        auto it = changed.find(n.substr(0, dot));
        if (it == changed.end()) return std::nullopt;
        return it->second + n.substr(dot);
    };
    int count = 0;
    doc::visitExpressions(d, [&](std::string& t, doc::ExprDim) {
        std::string r = expr::renameReferences(t, fn);
        if (r != t) t = std::move(r), ++count;
    });
    return count;
}

}
