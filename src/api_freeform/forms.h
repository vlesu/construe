// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_freeform/api_freeform_export.h"

#include "api_freeform/freeform.h"
#include "base_error/error.h"
#include "base_json/json.h"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace construe::api {

class Session;

}

namespace construe::api_freeform {

using api::Session;

using NodeMoves = std::map<std::string, std::array<double, 3>>;

class CONSTRUE_API_FREEFORM_API Forms {
public:
    explicit Forms(Session& s);

    Result<std::string> addFreeform(const Json& def);
    Status freeformMoveNodes(const std::string& id, const NodeMoves& moves);
    Result<std::string> freeformAddCell(const std::string& id, const std::string& side, double depth);
    Status freeformRemoveCell(const std::string& id, const std::string& cell);
    Status freeformSetCrease(const std::string& id, const std::vector<std::string>& nodes, bool sharp);
    Status freeformEnableSymmetry(const std::string& id, const Json& plane);
    Status freeformDisableSymmetry(const std::string& id, int index);
    Result<std::string> freeformAddBinding(const std::string& id, const Json& binding);
    Status freeformRemoveBinding(const std::string& id, const std::string& bindingId);
    Status reassignSupport(const std::string& id, const std::string& bindingId, const Json& target);
    Result<FreeformInfo> freeformState(const std::string& id) const;
    Result<FreeformMesh> freeformPreview(const std::string& id, const NodeMoves& moves) const;
    Result<FreeformPick> freeformPickSide(const std::string& id, const std::array<double, 3>& point) const;

private:
    Session* s_;
};

CONSTRUE_API_FREEFORM_API Forms of(Session& s);
CONSTRUE_API_FREEFORM_API const Forms of(const Session& s);

}
