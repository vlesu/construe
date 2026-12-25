// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "io_video/writers.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace construe::video::detail {

namespace {

void u16(std::string& o, int v) {
    o.push_back(char(v & 0xff));
    o.push_back(char((v >> 8) & 0xff));
}

struct Rgb {
    int r, g, b;
};

struct Box {
    std::vector<std::pair<uint16_t, uint32_t>> colours;
    int channelRange(int ch) const {
        int lo = 31, hi = 0;
        for (const auto& [c, n] : colours) {
            const int v = (c >> (10 - 5 * ch)) & 31;
            lo = std::min(lo, v), hi = std::max(hi, v);
        }
        return hi - lo;
    }
};

std::vector<Rgb> palette(const std::vector<uint8_t>& rgba, std::vector<uint16_t>& key15) {
    const size_t n = rgba.size() / 4;
    key15.resize(n);
    std::vector<uint32_t> hist(1 << 15, 0);
    for (size_t i = 0; i < n; ++i) {
        const uint16_t k = uint16_t(((rgba[4 * i] >> 3) << 10) | ((rgba[4 * i + 1] >> 3) << 5) | (rgba[4 * i + 2] >> 3));
        key15[i] = k;
        ++hist[k];
    }
    std::vector<Box> boxes(1);
    for (uint32_t c = 0; c < hist.size(); ++c)
        if (hist[c]) boxes[0].colours.push_back({uint16_t(c), hist[c]});
    while (boxes.size() < 256) {
        int best = -1, bestRange = 0, bestCh = 0;
        for (int i = 0; i < int(boxes.size()); ++i) {
            if (boxes[size_t(i)].colours.size() < 2) continue;
            for (int ch = 0; ch < 3; ++ch) {
                const int r = boxes[size_t(i)].channelRange(ch);
                if (r > bestRange) best = i, bestRange = r, bestCh = ch;
            }
        }
        if (best < 0) break;
        Box& b = boxes[size_t(best)];
        const int shift = 10 - 5 * bestCh;
        std::stable_sort(b.colours.begin(), b.colours.end(),
                         [shift](const auto& x, const auto& y) { return ((x.first >> shift) & 31) < ((y.first >> shift) & 31); });
        uint64_t total = 0, acc = 0;
        for (const auto& c : b.colours) total += c.second;
        size_t cut = 1;
        for (size_t i = 0; i + 1 < b.colours.size(); ++i) {
            acc += b.colours[i].second;
            cut = i + 1;
            if (2 * acc >= total) break;
        }
        Box other;
        other.colours.assign(b.colours.begin() + std::ptrdiff_t(cut), b.colours.end());
        b.colours.resize(cut);
        boxes.push_back(std::move(other));
    }
    std::vector<Rgb> pal;
    for (const auto& b : boxes) {
        uint64_t r = 0, g = 0, bl = 0, cnt = 0;
        for (const auto& [c, k] : b.colours) {
            r += uint64_t(k) * (((c >> 10) & 31) * 255 / 31);
            g += uint64_t(k) * (((c >> 5) & 31) * 255 / 31);
            bl += uint64_t(k) * ((c & 31) * 255 / 31);
            cnt += k;
        }
        if (cnt) pal.push_back({int((r + cnt / 2) / cnt), int((g + cnt / 2) / cnt), int((bl + cnt / 2) / cnt)});
    }
    if (pal.empty()) pal.push_back({0, 0, 0});
    return pal;
}

bool exactPalette(const std::vector<uint8_t>& rgba, std::vector<Rgb>& pal, std::vector<uint8_t>& index) {
    const size_t n = rgba.size() / 4;
    std::vector<std::pair<uint32_t, uint8_t>> seen;
    index.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const uint32_t c = (uint32_t(rgba[4 * i]) << 16) | (uint32_t(rgba[4 * i + 1]) << 8) | rgba[4 * i + 2];
        auto it = std::lower_bound(seen.begin(), seen.end(), std::make_pair(c, uint8_t(0)),
                                   [](const auto& a, const auto& b) { return a.first < b.first; });
        if (it == seen.end() || it->first != c) {
            if (pal.size() == 256) return false;
            it = seen.insert(it, {c, uint8_t(pal.size())});
            pal.push_back({int(c >> 16), int((c >> 8) & 0xff), int(c & 0xff)});
        }
        index[i] = it->second;
    }
    return true;
}

void lzw(std::string& out, const std::vector<uint8_t>& idx, int minCode) {
    out.push_back(char(minCode));
    const int clear = 1 << minCode, end = clear + 1;
    std::string data;
    uint32_t acc = 0;
    int bits = 0, size = minCode + 1, next = end + 1;
    auto emit = [&](int code) {
        acc |= uint32_t(code) << bits;
        bits += size;
        while (bits >= 8) {
            data.push_back(char(acc & 0xff));
            acc >>= 8;
            bits -= 8;
        }
    };
    std::vector<int> dict(size_t(4096) * 256, -1);
    emit(clear);
    int prefix = -1;
    for (uint8_t c : idx) {
        if (prefix < 0) {
            prefix = c;
            continue;
        }
        const size_t k = size_t(prefix) * 256 + c;
        if (dict[k] >= 0) {
            prefix = dict[k];
            continue;
        }
        emit(prefix);
        if (next < 4096) {
            dict[k] = next++;
            if (next > (1 << size) && size < 12) ++size;
        } else {
            emit(clear);
            std::fill(dict.begin(), dict.end(), -1);
            size = minCode + 1, next = end + 1;
        }
        prefix = c;
    }
    if (prefix >= 0) emit(prefix);
    emit(end);
    if (bits > 0) data.push_back(char(acc & 0xff));
    for (size_t i = 0; i < data.size(); i += 255) {
        const size_t len = std::min<size_t>(255, data.size() - i);
        out.push_back(char(len));
        out.append(data, i, len);
    }
    out.push_back(0);
}

class GifWriter final : public VideoWriter {
public:
    GifWriter(std::string path, int w, int h, const VideoOptions& o) : path_(std::move(path)), w_(w), h_(h) {
        delay_ = o.gifDelayCs > 0 ? o.gifDelayCs : std::max(1, int(std::lround(100 / o.fps)));
        out_ = "GIF89a";
        u16(out_, w), u16(out_, h);
        out_.push_back(0);
        out_.push_back(0), out_.push_back(0);
        if (o.gifLoop) {
            out_ += "\x21\xff\x0bNETSCAPE2.0\x03\x01";
            u16(out_, 0);
            out_.push_back(0);
        }
    }
    Status add(const Frame& f) override {
        if (failed_) return Error("VIDEO_BAD_FRAME").with("detail", std::string("failed"));
        if (auto s = checkFrame(f, w_, h_); !s) {
            failed_ = true;
            return s;
        }
        std::vector<Rgb> pal;
        std::vector<uint8_t> index;
        if (!exactPalette(f.rgba, pal, index)) {
            pal.clear();
            std::vector<uint16_t> key;
            pal = palette(f.rgba, key);
            std::vector<int16_t> near(1 << 15, -1);
            for (size_t i = 0; i < key.size(); ++i) {
                int16_t& m = near[key[i]];
                if (m < 0) {
                    const int r = ((key[i] >> 10) & 31) * 255 / 31, g = ((key[i] >> 5) & 31) * 255 / 31, b = (key[i] & 31) * 255 / 31;
                    int best = 0, bestD = 1 << 30;
                    for (int j = 0; j < int(pal.size()); ++j) {
                        const int d = (pal[size_t(j)].r - r) * (pal[size_t(j)].r - r) + (pal[size_t(j)].g - g) * (pal[size_t(j)].g - g) +
                                      (pal[size_t(j)].b - b) * (pal[size_t(j)].b - b);
                        if (d < bestD) best = j, bestD = d;
                    }
                    m = int16_t(best);
                }
                index[i] = uint8_t(m);
            }
        }
        int bitsPal = 1;
        while ((1 << bitsPal) < int(pal.size())) ++bitsPal;
        out_ += "\x21\xf9\x04";
        out_.push_back(0);
        u16(out_, delay_);
        out_.push_back(0), out_.push_back(0);
        out_.push_back(0x2c);
        u16(out_, 0), u16(out_, 0), u16(out_, w_), u16(out_, h_);
        out_.push_back(char(0x80 | (bitsPal - 1)));
        for (int j = 0; j < (1 << bitsPal); ++j) {
            const Rgb c = j < int(pal.size()) ? pal[size_t(j)] : Rgb{0, 0, 0};
            out_.push_back(char(c.r)), out_.push_back(char(c.g)), out_.push_back(char(c.b));
        }
        lzw(out_, index, std::max(2, bitsPal));
        ++frames_;
        return okStatus();
    }
    Status finish() override {
        if (failed_) return Error("VIDEO_BAD_FRAME").with("detail", std::string("failed"));
        if (frames_ == 0) return Error("VIDEO_BAD_FRAME").with("detail", std::string("noFrames"));
        out_.push_back(0x3b);
        return writeFileReplacing(path_, out_);
    }
    int fileWidth() const override { return w_; }
    int fileHeight() const override { return h_; }

private:
    std::string path_;
    int w_, h_, delay_ = 3, frames_ = 0;
    bool failed_ = false;
    std::string out_;
};

}

Result<std::unique_ptr<VideoWriter>> openGif(const std::string& path, int width, int height, const VideoOptions& o) {
    return std::unique_ptr<VideoWriter>(new GifWriter(path, width, height, o));
}

}
