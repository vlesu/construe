// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/widgets.h"
#include "app_features/feature_dims.h"
#include "app_features/length_manipulator.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "kernel/tolerances.h"
#include "api/core.h"
#include "api_variables/variables.h"

#include <algorithm>
#include <numbers>
#include <optional>
#include <string>

namespace construe::app {

inline std::optional<FeatureDimArrow> dimManipulatorArrow(const api::Session& s, const Json& def, const std::optional<std::string>& editing,
                                                         const std::string& param) {
    if (param.empty()) return std::nullopt;
    const auto d = featureDimOf(s, def, editing.value_or(std::string()), param);
    return d ? featureDimArrow(*d) : std::nullopt;
}

inline std::optional<LengthManipulatorSource::Axis> dimManipulatorAxis(const std::optional<FeatureDimArrow>& a) {
    if (!a) return std::nullopt;
    return LengthManipulatorSource::Axis{a->base, a->dir};
}

inline std::optional<double> dimManipulatorValue(const api::Session& s, const ExprField* field, bool angular) {
    if (!field) return std::nullopt;
    const auto q = api_variables::of(s).checkExpression(field->expression(), angular ? expr::ANGLE : expr::LENGTH);
    if (!q) return std::nullopt;
    return angular ? q->value * 180 / std::numbers::pi : q->value;
}

inline void dimManipulatorSet(const api::Session& s, ExprField* field, bool angular, double v0, double along) {
    if (!field) return;
    const auto u = api_variables::of(s).units();
    if (angular) {
        const double deg = std::clamp(v0 + along, MANIP_ANGLE_MIN_DEG, MANIP_ANGLE_MAX_DEG);
        field->widget()->setText(plainNumber(deg * std::numbers::pi / 180 / expr::angleFactor(u.angle)));
    } else {
        field->widget()->setText(plainNumber(std::max(v0 + along, kernel::KERNEL_MIN_DIMENSION) / expr::lengthFactor(u.length)));
    }
}

}
