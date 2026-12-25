// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "doc/model.h"
#include "doc/types.h"

#include <set>
#include <string>
#include <vector>

namespace construe::api_variables {

Status checkVariableName(const doc::Document& d, const std::string& name, const std::string& id = {});
std::set<std::string> localQualifiers(const doc::Document& d);
void renameVariableReferences(doc::Document& d, const std::string& id, const std::string& name);
int variableReferenceCount(const doc::Document& d, const std::string& id);
void convertUnitless(std::string& text, doc::ExprDim dim, const std::string& fromLength, const std::string& fromAngle,
                     const std::string& toLength, const std::string& toAngle);
Status checkVariableType(const std::string& type, const std::vector<std::string>& values);
bool setVariantCell(doc::Document& d, const std::string& variableId, const std::string& text);
void removeVariantColumn(doc::Document& d, const std::string& variableId);

}
