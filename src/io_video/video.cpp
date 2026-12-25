// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "io_video/writers.h"

#include "base_util/files.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace construe::video {

VideoWriter::~VideoWriter() = default;

Result<std::unique_ptr<VideoWriter>> openVideo(const std::string& path, VideoFormat format, int width, int height, const VideoOptions& o) {
    if (width <= 0 || width > VIDEO_MAX_SIZE) return Error("VIDEO_BAD_SIZE").with("name", std::string("width")).with("actual", double(width));
    if (height <= 0 || height > VIDEO_MAX_SIZE) return Error("VIDEO_BAD_SIZE").with("name", std::string("height")).with("actual", double(height));
    if (!(o.fps > 0 && o.fps <= 120)) return Error("VIDEO_BAD_OPTIONS").with("name", std::string("fps")).with("actual", o.fps);
    if (o.gifDelayCs < 0) return Error("VIDEO_BAD_OPTIONS").with("name", std::string("gifDelayCs")).with("actual", double(o.gifDelayCs));
    return format == VideoFormat::Gif ? detail::openGif(path, width, height, o) : detail::openMp4(path, width, height, o);
}

namespace detail {

Status writeFileReplacing(const std::string& path, const std::string& bytes) {
    auto fail = [&](const char* d) { return Status(Error("IO_WRITE").with("detail", std::string(d)).with("file", path)); };
    const std::filesystem::path target = u8path(path);
    std::filesystem::path tmp = target;
    tmp += ".part";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return fail("open");
        f.write(bytes.data(), std::streamsize(bytes.size()));
        f.close();
        if (!f) {
            std::error_code ec;
            std::filesystem::remove(tmp, ec);
            return fail("write");
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, target, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return fail("rename");
    }
    return okStatus();
}

Status checkFrame(const Frame& f, int width, int height) {
    if (f.width != width || f.height != height || f.rgba.size() != size_t(width) * size_t(height) * 4)
        return Error("VIDEO_BAD_FRAME").with("width", double(f.width)).with("height", double(f.height)).with("actual", double(f.rgba.size()));
    return okStatus();
}

}
}
