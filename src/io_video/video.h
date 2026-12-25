// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "io_video/io_video_export.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace construe::video {

enum class VideoFormat { Gif, Mp4 };

struct Frame {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
};

struct VideoOptions {
    double fps = 30;
    int gifDelayCs = 0;
    bool gifLoop = true;
};

class CONSTRUE_IO_VIDEO_API VideoWriter {
public:
    virtual ~VideoWriter();
    virtual Status add(const Frame& frame) = 0;
    virtual Status finish() = 0;
    virtual int fileWidth() const = 0;
    virtual int fileHeight() const = 0;
};

CONSTRUE_IO_VIDEO_API Result<std::unique_ptr<VideoWriter>> openVideo(const std::string& path, VideoFormat format, int width, int height,
                                                                     const VideoOptions& options = {});

inline constexpr int VIDEO_MAX_SIZE = 8192;

}
