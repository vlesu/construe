# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
# Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

construe_add_module(base_util SHARED
  SOURCES
    base64.cpp
    charconv.cpp
    files.cpp
    long_path.cpp
    number_format.cpp
    package_fs.cpp
    program_dir.cpp
    session_temp.cpp
    strings.cpp
    thread.cpp
    xml.cpp
  DEPS
    construe::base_error
)
