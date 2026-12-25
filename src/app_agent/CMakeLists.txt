# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

if(NOT CONSTRUE_BUILD_APP)
  return()
endif()

set(CMAKE_AUTOMOC ON)
construe_add_module(app_agent SHARED
  SOURCES
    access.h
    agent_host.cpp
    agent_host.h
    agent_permissions.cpp
    agent_permissions.h
    agent_render.cpp
    agent_render.h
    agent_report.cpp
    agent_report.h
    agent_settings_widget.cpp
    agent_settings_widget.h
    agent_sheet.cpp
    agent_sheet.h
    agent_shown.cpp
    agent_shown.h
    agent_window.cpp
    agent_window.h
    api_server.cpp
    api_server.h
    contract.cpp
    harness.h
    harness_config.cpp
    harness_config.h
    headless.cpp
    headless.h
    human_log.cpp
    human_log.h
    mcp_bridge.cpp
    mcp_bridge.h
    mcp_replay.cpp
    mcp_replay.h
    modes.h
    permissions.h
    program_hooks.cpp
    program_hooks.h
    render.h
    settings.h
  DEPS
    construe::api_net
    construe::app_view
    Qt6::Core Qt6::Gui Qt6::Widgets
  PRIVATE_DEPS
    construe::api_local
    construe::api_catalog
    construe::api_mcp
    construe::api_drawing
    construe::api_features
    construe::api_sketch
    construe::app_sketch
    construe::app_widgets
    construe::app_drawing
    construe::app_service
    Qt6::Network
)
target_precompile_headers(construe_app_agent PRIVATE
  <QtWidgets> <QtGui> <nlohmann/json.hpp> <Eigen/Core> <Eigen/Geometry>
  <algorithm> <functional> <map> <memory> <optional> <set> <string> <vector>)
