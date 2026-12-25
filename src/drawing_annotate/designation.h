// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_annotate/specs.h"
#include "doc/types.h"
#include "expr/variables.h"

#include <optional>
#include <string>

namespace construe::drawing {

std::optional<std::string> effectiveDesignation(const doc::Document& X, const doc::Element& E,
                                                const expr::VariableTable* vars = nullptr);
std::string drawingModelId(const doc::Element& drawing);
const doc::Element* drawingModelOf(const doc::Document& d, const doc::Element& drawing);
struct DrawingModelRef {
    std::string file, element;
};
DrawingModelRef drawingModelRef(const doc::Element& drawing);
std::optional<std::string> documentDesignation(const doc::Document& d, const doc::Element& el, const doc::Element* model,
                                               const std::string& suffix = {}, const doc::Document* modelDoc = nullptr);

}
