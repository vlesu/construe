# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

set(CONSTRUE_AGENT_GUIDE ${PROJECT_SOURCE_DIR}/src/api_mcp/agent-guide.md)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CONSTRUE_AGENT_GUIDE})
file(READ ${CONSTRUE_AGENT_GUIDE} CONSTRUE_AGENT_GUIDE_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," CONSTRUE_AGENT_GUIDE_HEX "${CONSTRUE_AGENT_GUIDE_HEX}")
construe_write_if_changed(${CMAKE_BINARY_DIR}/generated/api_mcp/agent_guide_data.inc "${CONSTRUE_AGENT_GUIDE_HEX}")
construe_add_module(api_mcp SHARED
  SOURCES
    guide.cpp
    bridge.cpp
    bounded.cpp
    record.cpp
    replay.cpp
    contract.cpp
  DEPS
    construe::base_json
    construe::base_util
    nlohmann_json::nlohmann_json
)
target_include_directories(construe_api_mcp PRIVATE ${CMAKE_BINARY_DIR}/generated)
