// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_annotate/sheet.h"
#include "drawing_views/view_refs.h"
#include "kernel/queries.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::drawing::detail {

const doc::Element* annotatedModel(const doc::Document& d, const doc::DrawingView& base, const ModelProvider* models);

struct ModelFit {
    const Json* fit = nullptr;
    double nominal = 0;
    const Json* mate = nullptr;
};
std::optional<ModelFit> faceFit(const doc::Element& el, const kernel::Kernel& k, const regen::PartState& s, const std::vector<int>& faces,
                                double radius);
const Json* fitMate(const doc::Element& el, const kernel::Kernel& k, const regen::PartState& s, const Json& a,
                         const AnnotationFace& af);
const Json* holeWallTolerance(const doc::Element& el, const std::string& faceBase);
std::string toleranceText(const Json& fit, double nominal, const std::optional<std::string>& mode, bool angular = false);
std::string fitPairText(const Json& a, const Json& b, double nominal, const std::optional<std::string>& mode);

}
