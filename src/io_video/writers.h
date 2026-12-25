// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "io_video/video.h"

#include <string>

namespace construe::video::detail {

Result<std::unique_ptr<VideoWriter>> openGif(const std::string& path, int width, int height, const VideoOptions& o);
Result<std::unique_ptr<VideoWriter>> openMp4(const std::string& path, int width, int height, const VideoOptions& o);

Status writeFileReplacing(const std::string& path, const std::string& bytes);

Status checkFrame(const Frame& f, int width, int height);

}
