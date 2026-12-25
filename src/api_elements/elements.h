// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_elements/api_elements_export.h"

#include "api/elements_types.h"
#include "doc/types.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {

class Session;

}

namespace construe::api_elements {

using namespace construe::api;

class CONSTRUE_API_ELEMENTS_API Elements {
public:
    explicit Elements(Session& s);

    Result<std::string> addElement(const std::string& kind = "part");
    Status renameElement(const std::string& id, const std::string& name);
    Status deleteElement(const std::string& id);
    Status moveElement(const std::string& id, int index);
    Result<std::string> createElementGroup(const std::vector<std::string>& elementIds, const std::string& name = {});
    Status renameElementGroup(const std::string& id, const std::string& name);
    Status dissolveElementGroup(const std::string& id);
    Status placeElement(const std::string& id, const std::string& group, const std::string& before);
    Status moveElementGroup(const std::string& id, const std::string& before);
    Status setActiveElement(const std::string& id);
    Status setElementProperties(const std::string& id, const Json& props);
    Status convertPart(const std::string& id, const std::string& kind);
    Status sheetConvertCheck() const;
    Status setFaceColor(const std::string& face, const std::optional<std::string>& color);
    Result<std::vector<FaceColor>> faceColors(const StateRef& ref) const;

private:
    Session* s_;
};

CONSTRUE_API_ELEMENTS_API Elements of(Session& s);
CONSTRUE_API_ELEMENTS_API const Elements of(const Session& s);

}
