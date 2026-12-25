// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_catalog/codec_hand.h"

#include "api/session_types.h"

namespace construe::api::catalog {

template <>
struct Fields<construe::api::EditContext> {
    static constexpr const char* title = "api::EditContext";
    static constexpr auto list = std::make_tuple(field("sketch", &construe::api::EditContext::sketch));
};
template <>
struct Fields<construe::api::UndoLabel> {
    static constexpr const char* title = "api::UndoLabel";
    static constexpr auto list = std::make_tuple(field("key", &construe::api::UndoLabel::key), field("params", &construe::api::UndoLabel::params));
};
template <>
struct Fields<construe::spline::Curve> {
    static constexpr const char* title = "spline::Curve";
    static constexpr auto list = std::make_tuple(field("degree", &construe::spline::Curve::degree), field("poles", &construe::spline::Curve::poles), field("weights", &construe::spline::Curve::weights), field("knots", &construe::spline::Curve::knots), field("mults", &construe::spline::Curve::mults), field("periodic", &construe::spline::Curve::periodic));
};

}
