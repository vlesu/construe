// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_agent/app_agent_export.h"
#include "base_error/error.h"
#include "base_json/json.h"

namespace construe::api {
class Session;
}

namespace construe::app_agent {

inline constexpr int AGENT_IMAGE_WIDTH = 800;
inline constexpr int AGENT_IMAGE_HEIGHT = 600;
inline constexpr int AGENT_IMAGE_MAX = 2048;
inline constexpr double AGENT_EDGE_DEPTH_TOL = 2e-3;
inline constexpr double AGENT_EDGE_DEPTH_PX = 1.5;
inline constexpr double AGENT_LIGHT_UP = 0.6;
inline constexpr double AGENT_LIGHT_RIGHT = 0.3;

CONSTRUE_APP_AGENT_API Result<Json> renderForAgent(api::Session& s, const Json& params);

}
