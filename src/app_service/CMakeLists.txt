# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

if(NOT CONSTRUE_BUILD_APP)
  return()
endif()

set(CMAKE_AUTOMOC ON)
construe_add_module(app_service SHARED
  SOURCES
    about_window.cpp
    about_window.h
    app_settings_window.cpp
    app_settings_window.h
    basic_settings_fields.cpp
    basic_settings_fields.h
    constraint_commands.h
    contract.cpp
    crash_handler.cpp
    crash_handler.h
    fcstd_report.cpp
    fcstd_report.h
    hang_watchdog.cpp
    hang_watchdog.h
    help_content.cpp
    help_content.h
    help_window.cpp
    help_window.h
    initial_setup.h
    initial_setup_window.cpp
    initial_setup_window.h
    key_bindings_editor.cpp
    key_bindings_editor.h
    key_map.cpp
    key_map.h
    problem_report.cpp
    problem_report.h
    rec_report.cpp
    recovery_list.cpp
    rec_report.h
    report_window.cpp
    report_window.h
    settings.h
    settings_pages.cpp
    settings_pages.h
    settings_panel.cpp
    settings_panel.h
    startup.h
    update_check.cpp
    update_check.h
    update_window.cpp
    update_window.h
    windows.h
  DEPS
    construe::app_widgets
    construe::api_reconstruct
    construe::io_mesh
    construe::library
    Qt6::Core Qt6::Gui Qt6::Widgets
  PRIVATE_DEPS
    construe::app_view
    construe::app_library
    construe::api_links
    construe::api_drawing
    construe::api_local
    construe::drawing_views
    construe::base_util
    construe::version
    Qt6::Network
)
target_precompile_headers(construe_app_service PRIVATE
  <QtWidgets> <QtGui> <nlohmann/json.hpp>
  <algorithm> <functional> <map> <memory> <optional> <set> <string> <vector>)
if(WIN32)
  target_link_libraries(construe_app_service PRIVATE Dbghelp)
endif()
