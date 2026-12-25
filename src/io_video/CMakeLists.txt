# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(io_video SHARED
  SOURCES
    video.cpp
    gif.cpp
    mp4.cpp
  DEPS
    construe::base_error
  PRIVATE_DEPS
    construe::base_util
)
if(WIN32)
  find_path(OPENH264_INCLUDE_DIR wels/codec_api.h REQUIRED)
  find_library(OPENH264_LIBRARY NAMES openh264 REQUIRED)
  add_library(PkgConfig::OPENH264 UNKNOWN IMPORTED GLOBAL)
  set_target_properties(PkgConfig::OPENH264 PROPERTIES IMPORTED_LOCATION "${OPENH264_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${OPENH264_INCLUDE_DIR}")
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(OPENH264 REQUIRED IMPORTED_TARGET GLOBAL openh264)
endif()
target_link_libraries(construe_io_video PRIVATE PkgConfig::OPENH264)
