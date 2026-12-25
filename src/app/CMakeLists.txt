# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

if(NOT CONSTRUE_BUILD_APP)
  return()
endif()

set(CMAKE_AUTOMOC ON)
add_library(construe_app_lib STATIC
  action_tracker.cpp
  action_tracker.h
  app_data.cpp
  app_data.h
  app_model.cpp
  app_model.h
  autosave_versions.h
  changes_editor.cpp
  changes_editor.h
  command_availability.cpp
  command_availability.h
  command_feedback.cpp
  command_feedback.h
  command_search.cpp
  command_search.h
  conflict_panel.cpp
  conflict_panel.h
  context_bar.cpp
  context_bar.h
  document_hub.h
  element_clipboard.cpp
  element_clipboard.h
  file_open_events.cpp
  file_open_events.h
  last_command.cpp
  last_command.h
  launch.cpp
  launch.h
  long_operation.cpp
  long_operation.h
  main_window.cpp
  main_window.h
  main_window_agents.cpp
  main_window_analysis.cpp
  main_window_assembly.cpp
  main_window_drawing.cpp
  main_window_drawing_extra.cpp
  main_window_features.cpp
  main_window_freeform.cpp
  main_window_import.cpp
  main_window_kernel_fault.cpp
  main_window_keys.cpp
  main_window_layout.cpp
  main_window_library.cpp
  main_window_mold.cpp
  main_window_motion.cpp
  main_window_patterns.cpp
  main_window_pick_keys.cpp
  main_window_pmi.cpp
  main_window_repair.cpp
  main_window_ribbon.cpp
  main_window_search.cpp
  main_window_selection.cpp
  main_window_solutions.cpp
  main_window_spec.cpp
  main_window_theme.cpp
  main_window_ui.cpp
  main_window_welds.cpp
  main_window_xref.cpp
  mode_layout.cpp
  mode_layout.h
  part_tool.cpp
  part_tool.h
  shell_test.cpp
  shell_test.h
  startup_guard.cpp
  startup_guard.h
  status_text.cpp
  status_text.h
  toast_host.cpp
  toast_host.h
  toasts.h
  window_layout.cpp
  window_layout.h
  window_placement.cpp
  window_placement.h
)
target_include_directories(construe_app_lib PUBLIC ${PROJECT_SOURCE_DIR}/src)
set_target_properties(construe_app_lib PROPERTIES POSITION_INDEPENDENT_CODE ON)
set_target_properties(construe_app_lib PROPERTIES AUTOGEN_ORIGIN_DEPENDS OFF)
set(CONSTRUE_BUILD_NUMBER "" CACHE STRING "Номер сборки (пусто — время коммита HEAD в UTC, YYYYMMDDhhmm)")
if(WIN32)
  set(_update_os windows)
  set(_package_format setup)
elseif(APPLE)
  set(_update_os macos)
  set(_package_format none)
else()
  set(_update_os linux)
  set(_package_format none)
endif()
set(CONSTRUE_UPDATE_OS "${_update_os}" CACHE STRING "Система обновлений: windows, linux, macos (spec/update.md §2а)")
set(CONSTRUE_PACKAGE_FORMAT "${_package_format}" CACHE STRING "Формат пакета: setup, appimage, flatpak, dmg, none (spec/update.md §2а)")
set_property(CACHE CONSTRUE_UPDATE_OS PROPERTY STRINGS windows linux macos)
set_property(CACHE CONSTRUE_PACKAGE_FORMAT PROPERTY STRINGS setup appimage flatpak dmg none)
set(_format_os_setup windows)
set(_format_os_appimage linux)
set(_format_os_flatpak linux)
set(_format_os_dmg macos)
if(NOT CONSTRUE_UPDATE_OS MATCHES "^(windows|linux|macos)$")
  message(FATAL_ERROR "CONSTRUE_UPDATE_OS=${CONSTRUE_UPDATE_OS}: допустимо windows, linux, macos (spec/update.md §2а)")
endif()
if(NOT CONSTRUE_PACKAGE_FORMAT MATCHES "^(setup|appimage|flatpak|dmg|none)$")
  message(FATAL_ERROR "CONSTRUE_PACKAGE_FORMAT=${CONSTRUE_PACKAGE_FORMAT}: допустимо setup, appimage, flatpak, dmg, none (spec/update.md §2а)")
endif()
if(NOT CONSTRUE_PACKAGE_FORMAT STREQUAL "none" AND NOT _format_os_${CONSTRUE_PACKAGE_FORMAT} STREQUAL CONSTRUE_UPDATE_OS)
  message(FATAL_ERROR "формат ${CONSTRUE_PACKAGE_FORMAT} не для системы ${CONSTRUE_UPDATE_OS} (spec/update.md §2а)")
endif()
set(_build_info ${CMAKE_BINARY_DIR}/generated/construe_build_info.h)
add_custom_target(construe_build_info
  COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR} -DOUTPUT=${_build_info} -DBUILD_NUMBER=${CONSTRUE_BUILD_NUMBER}
          -DUPDATE_OS=${CONSTRUE_UPDATE_OS} -DPACKAGE_FORMAT=${CONSTRUE_PACKAGE_FORMAT}
          -P ${PROJECT_SOURCE_DIR}/cmake/build_info.cmake
  BYPRODUCTS ${_build_info}
  COMMENT "Build number (cmake/build_info.cmake)"
  VERBATIM)
add_library(construe_build_stamp STATIC build_stamp.cpp build_stamp.h)
target_include_directories(construe_build_stamp PRIVATE ${PROJECT_SOURCE_DIR}/src ${CMAKE_BINARY_DIR}/generated)
add_dependencies(construe_build_stamp construe_build_info)
set_target_properties(construe_build_stamp PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_library(construe_build_stamp_fixed STATIC build_stamp_fixed.cpp build_stamp.h)
target_include_directories(construe_build_stamp_fixed PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_compile_definitions(construe_build_stamp_fixed PRIVATE CONSTRUE_STAMP_UPDATE_OS="${CONSTRUE_UPDATE_OS}"
                           CONSTRUE_STAMP_PACKAGE_FORMAT="${CONSTRUE_PACKAGE_FORMAT}")
target_link_libraries(construe_app_lib PUBLIC
  construe::app_widgets
  construe::app_view
  construe::app_sketch
  construe::app_features
  construe::app_assembly
  construe::app_drawing
  construe::app_library
  construe::app_cam
  construe::app_service
  construe::app_agent
  construe::api
  construe::api_analysis
  construe::api_annotations
  construe::api_assembly
  construe::api_cam
  construe::api_drawing
  construe::api_elements
  construe::api_exchange_brep
  construe::api_exchange_freecad
  construe::api_exchange_mesh
  construe::api_features
  construe::api_freeform
  construe::api_geometry
  construe::api_library
  construe::api_links
  construe::api_local
  construe::api_net
  construe::api_reconstruct
  construe::api_sections
  construe::api_sheet
  construe::api_sketch
  construe::api_solutions
  construe::api_variables
  construe::base_error
  construe::base_geom
  construe::base_json
  construe::base_util
  construe::doc
  construe::drawing_annotate
  construe::drawing_cut
  construe::drawing_views
  construe::expr
  construe::io_mesh
  construe::io_sheet
  construe::pmi
  construe::sketch
  Qt6::Core Qt6::Gui Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets Qt6::Network Qt6::PrintSupport)
if(WIN32)
  target_link_libraries(construe_app_lib PUBLIC Dbghelp dwmapi)
endif()
target_precompile_headers(construe_app_lib PRIVATE
  <QtWidgets> <QtGui> <QOpenGLFunctions> <nlohmann/json.hpp> <Eigen/Core> <Eigen/Geometry>
  <algorithm> <functional> <map> <memory> <optional> <set> <string> <vector>)
set(CONSTRUE_RC "")
if(WIN32)
  set(CONSTRUE_RC ${CMAKE_CURRENT_BINARY_DIR}/construe.rc)
  file(CONFIGURE OUTPUT ${CONSTRUE_RC} CONTENT "IDI_APP ICON \"${PROJECT_SOURCE_DIR}/src/app_widgets/icons/construe.ico\"\n")
endif()
construe_add_module(app SHARED
  SOURCES
    app_export.h
    shell.cpp
    shell.h
  PRIVATE_DEPS
    construe_app_lib
    construe_build_stamp)
add_executable(construe WIN32 main.cpp ${CONSTRUE_RC})
construe_long_paths(construe)
target_link_libraries(construe PRIVATE construe::app)
set_target_properties(construe PROPERTIES WIN32_EXECUTABLE ON)
add_custom_command(TARGET construe POST_BUILD
  COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${PROJECT_SOURCE_DIR} -DDEST=$<TARGET_FILE_DIR:construe>
          -P ${PROJECT_SOURCE_DIR}/tools/program_files.cmake
  VERBATIM)
if(WIN32)
  target_link_libraries(construe PRIVATE Qt6::EntryPointPrivate)
  if(NOT QT6_INSTALL_PREFIX)
    message(FATAL_ERROR "no QT6_INSTALL_PREFIX: the Qt of the build is unknown, its DLLs cannot go next to construe")
  endif()
  add_custom_command(TARGET construe POST_BUILD
    COMMAND ${CMAKE_COMMAND} -DQT_DIR=${QT6_INSTALL_PREFIX} -DDEST=$<TARGET_FILE_DIR:construe>
            -DQT_BUILD=$<IF:$<CONFIG:Debug>,debug,release> -P ${PROJECT_SOURCE_DIR}/tools/qt_deploy.cmake
    VERBATIM)
endif()
