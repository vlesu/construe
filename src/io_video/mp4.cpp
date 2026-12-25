// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "io_video/writers.h"

#include <wels/codec_api.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace construe::video::detail {

namespace {

constexpr uint32_t MOVIE_TIMESCALE = 1000;
constexpr uint32_t SAMPLE_DELTA = 1000;

void be16(std::string& o, uint32_t v) {
    o.push_back(char((v >> 8) & 0xff));
    o.push_back(char(v & 0xff));
}
void be32(std::string& o, uint32_t v) {
    for (int s = 24; s >= 0; s -= 8) o.push_back(char((v >> s) & 0xff));
}
std::string box(const char* type, const std::string& body) {
    std::string o;
    be32(o, uint32_t(8 + body.size()));
    o.append(type, 4);
    return o + body;
}
std::string fullBox(const char* type, uint8_t version, uint32_t flags, const std::string& body) {
    std::string h;
    be32(h, (uint32_t(version) << 24) | flags);
    return box(type, h + body);
}
std::string matrix() {
    std::string o;
    for (uint32_t v : {0x00010000u, 0u, 0u, 0u, 0x00010000u, 0u, 0u, 0u, 0x40000000u}) be32(o, v);
    return o;
}

struct Sample {
    uint32_t size = 0, duration = SAMPLE_DELTA;
    bool sync = false;
};

class Mp4Writer final : public VideoWriter {
public:
    Mp4Writer(std::string path, int w, int h, const VideoOptions& o)
        : path_(std::move(path)), w_(w), h_(h), W_(w + (w & 1)), H_(h + (h & 1)), fps_(o.fps) {}
    ~Mp4Writer() override {
        if (enc_) {
            enc_->Uninitialize();
            WelsDestroySVCEncoder(enc_);
        }
    }
    Status start() {
        if (WelsCreateSVCEncoder(&enc_) != 0 || !enc_) return Error("VIDEO_ENCODER").with("detail", std::string("create"));
        int quiet = WELS_LOG_QUIET;
        enc_->SetOption(ENCODER_OPTION_TRACE_LEVEL, &quiet);
        SEncParamExt p;
        enc_->GetDefaultParams(&p);
        p.iUsageType = SCREEN_CONTENT_REAL_TIME;
        p.iPicWidth = W_, p.iPicHeight = H_;
        p.fMaxFrameRate = float(fps_);
        p.iRCMode = RC_QUALITY_MODE;
        p.iTargetBitrate = int(std::min(2.0e8, std::max(2.0e5, double(W_) * H_ * fps_ * 0.25)));
        p.iMaxBitrate = UNSPECIFIED_BIT_RATE;
        p.iMinQp = 12, p.iMaxQp = 32;
        p.bEnableFrameSkip = false;
        p.uiIntraPeriod = uint32_t(std::max(1L, std::lround(2 * fps_)));
        p.iMultipleThreadIdc = 1;
        p.eSpsPpsIdStrategy = CONSTANT_ID;
        p.iSpatialLayerNum = 1;
        p.iTemporalLayerNum = 1;
        p.bEnableDenoise = false;
        p.bEnableBackgroundDetection = false;
        p.bEnableAdaptiveQuant = false;
        p.bEnableSceneChangeDetect = true;
        p.sSpatialLayers[0].iVideoWidth = W_;
        p.sSpatialLayers[0].iVideoHeight = H_;
        p.sSpatialLayers[0].fFrameRate = float(fps_);
        p.sSpatialLayers[0].iSpatialBitrate = p.iTargetBitrate;
        p.sSpatialLayers[0].iMaxSpatialBitrate = UNSPECIFIED_BIT_RATE;
        p.sSpatialLayers[0].sSliceArgument.uiSliceMode = SM_SINGLE_SLICE;
        if (enc_->InitializeExt(&p) != 0) return Error("VIDEO_ENCODER").with("detail", std::string("initialize"));
        int fmt = videoFormatI420;
        enc_->SetOption(ENCODER_OPTION_DATAFORMAT, &fmt);
        return okStatus();
    }
    Status add(const Frame& f) override {
        if (failed_) return Error("VIDEO_BAD_FRAME").with("detail", std::string("failed"));
        if (auto s = checkFrame(f, w_, h_); !s) {
            failed_ = true;
            return s;
        }
        toI420(f);
        SSourcePicture pic;
        std::memset(&pic, 0, sizeof pic);
        pic.iColorFormat = videoFormatI420;
        pic.iPicWidth = W_, pic.iPicHeight = H_;
        pic.iStride[0] = W_, pic.iStride[1] = pic.iStride[2] = W_ / 2;
        pic.pData[0] = y_.data(), pic.pData[1] = u_.data(), pic.pData[2] = v_.data();
        pic.uiTimeStamp = (long long)std::llround(1000.0 * double(frames_) / fps_);
        SFrameBSInfo info;
        std::memset(&info, 0, sizeof info);
        if (enc_->EncodeFrame(&pic, &info) != cmResultSuccess) {
            failed_ = true;
            return Error("VIDEO_ENCODER").with("detail", std::string("encode"));
        }
        ++frames_;
        if (info.eFrameType == videoFrameTypeSkip || info.eFrameType == videoFrameTypeInvalid) {
            if (samples_.empty()) {
                failed_ = true;
                return Error("VIDEO_ENCODER").with("detail", std::string("skip"));
            }
            samples_.back().duration += SAMPLE_DELTA;
            return okStatus();
        }
        Sample s;
        for (int l = 0; l < info.iLayerNum; ++l) {
            const SLayerBSInfo& L = info.sLayerInfo[l];
            const unsigned char* p = L.pBsBuf;
            for (int n = 0; n < L.iNalCount; ++n) {
                const int len = L.pNalLengthInByte[n];
                int sc = 0;
                while (sc < len && p[sc] == 0) ++sc;
                if (sc < len && p[sc] == 1) ++sc;
                const unsigned char* nal = p + sc;
                const int nl = len - sc;
                p += len;
                if (nl <= 0) continue;
                const int type = nal[0] & 0x1f;
                if (type == 7) {
                    if (sps_.empty()) sps_.assign(reinterpret_cast<const char*>(nal), size_t(nl));
                    continue;
                }
                if (type == 8) {
                    if (pps_.empty()) pps_.assign(reinterpret_cast<const char*>(nal), size_t(nl));
                    continue;
                }
                if (type == 5) s.sync = true;
                be32(mdat_, uint32_t(nl));
                mdat_.append(reinterpret_cast<const char*>(nal), size_t(nl));
                s.size += uint32_t(4 + nl);
            }
        }
        samples_.push_back(s);
        return okStatus();
    }
    Status finish() override {
        if (failed_) return Error("VIDEO_BAD_FRAME").with("detail", std::string("failed"));
        if (samples_.empty()) return Error("VIDEO_BAD_FRAME").with("detail", std::string("noFrames"));
        if (sps_.size() < 4 || pps_.empty()) return Error("VIDEO_ENCODER").with("detail", std::string("parameterSets"));
        std::string ftyp;
        ftyp.append("isom", 4);
        be32(ftyp, 0x200);
        ftyp.append("isomiso2avc1mp41", 16);
        const std::string ft = box("ftyp", ftyp);
        std::string moov = moovBox(0);
        moov = moovBox(uint32_t(ft.size() + moov.size() + 8));
        return writeFileReplacing(path_, ft + moov + box("mdat", mdat_));
    }
    int fileWidth() const override { return W_; }
    int fileHeight() const override { return H_; }

private:
    void toI420(const Frame& f) {
        y_.assign(size_t(W_) * H_, 0);
        u_.assign(size_t(W_ / 2) * (H_ / 2), 0);
        v_.assign(u_.size(), 0);
        auto px = [&](int x, int y) {
            x = std::min(x, w_ - 1), y = std::min(y, h_ - 1);
            return &f.rgba[(size_t(y) * w_ + x) * 4];
        };
        for (int y = 0; y < H_; ++y)
            for (int x = 0; x < W_; ++x) {
                const uint8_t* c = px(x, y);
                y_[size_t(y) * W_ + x] = uint8_t(((66 * c[0] + 129 * c[1] + 25 * c[2] + 128) >> 8) + 16);
            }
        for (int y = 0; y < H_ / 2; ++y)
            for (int x = 0; x < W_ / 2; ++x) {
                int r = 0, g = 0, b = 0;
                for (int dy = 0; dy < 2; ++dy)
                    for (int dx = 0; dx < 2; ++dx) {
                        const uint8_t* c = px(2 * x + dx, 2 * y + dy);
                        r += c[0], g += c[1], b += c[2];
                    }
                r = (r + 2) / 4, g = (g + 2) / 4, b = (b + 2) / 4;
                u_[size_t(y) * (W_ / 2) + x] = uint8_t(((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128);
                v_[size_t(y) * (W_ / 2) + x] = uint8_t(((112 * r - 94 * g - 18 * b + 128) >> 8) + 128);
            }
    }
    std::string moovBox(uint32_t mdatOffset) const {
        const uint32_t timescale = uint32_t(std::max(1L, std::lround(fps_ * 1000)));
        uint64_t total = 0;
        for (const auto& s : samples_) total += s.duration;
        const uint32_t movieDur = uint32_t((total * MOVIE_TIMESCALE + timescale / 2) / timescale);
        std::string b;
        be32(b, 0), be32(b, 0), be32(b, MOVIE_TIMESCALE), be32(b, movieDur);
        be32(b, 0x00010000), be16(b, 0x0100), b.append(10, '\0');
        b += matrix();
        b.append(24, '\0');
        be32(b, 2);
        const std::string mvhd = fullBox("mvhd", 0, 0, b);
        b.clear();
        be32(b, 0), be32(b, 0), be32(b, 1), be32(b, 0), be32(b, movieDur);
        b.append(8, '\0');
        be16(b, 0), be16(b, 0), be16(b, 0), be16(b, 0);
        b += matrix();
        be32(b, uint32_t(W_) << 16), be32(b, uint32_t(H_) << 16);
        const std::string tkhd = fullBox("tkhd", 0, 3, b);
        b.clear();
        be32(b, 0), be32(b, 0), be32(b, timescale), be32(b, uint32_t(total));
        be16(b, 0x55c4), be16(b, 0);
        const std::string mdhd = fullBox("mdhd", 0, 0, b);
        b.clear();
        be32(b, 0);
        b.append("vide", 4);
        b.append(12, '\0');
        b.append("VideoHandler", 12);
        b.push_back('\0');
        const std::string hdlr = fullBox("hdlr", 0, 0, b);
        b.clear();
        be16(b, 0), be16(b, 0), be16(b, 0), be16(b, 0);
        const std::string vmhd = fullBox("vmhd", 0, 1, b);
        b.clear();
        be32(b, 1);
        b += fullBox("url ", 0, 1, std::string());
        const std::string dinf = box("dinf", fullBox("dref", 0, 0, b));
        std::string avcc;
        avcc.push_back(1), avcc.push_back(sps_[1]), avcc.push_back(sps_[2]), avcc.push_back(sps_[3]);
        avcc.push_back(char(0xff)), avcc.push_back(char(0xe1));
        be16(avcc, uint32_t(sps_.size()));
        avcc += sps_;
        avcc.push_back(1);
        be16(avcc, uint32_t(pps_.size()));
        avcc += pps_;
        b.clear();
        b.append(6, '\0');
        be16(b, 1);
        b.append(16, '\0');
        be16(b, uint32_t(W_)), be16(b, uint32_t(H_));
        be32(b, 0x00480000), be32(b, 0x00480000), be32(b, 0);
        be16(b, 1);
        b.append(32, '\0');
        be16(b, 0x0018), be16(b, 0xffff);
        b += box("avcC", avcc);
        std::string stsdBody;
        be32(stsdBody, 1);
        stsdBody += box("avc1", b);
        const std::string stsd = fullBox("stsd", 0, 0, stsdBody);
        std::vector<std::pair<uint32_t, uint32_t>> runs;
        for (const auto& s : samples_) {
            if (!runs.empty() && runs.back().second == s.duration) ++runs.back().first;
            else runs.push_back({1, s.duration});
        }
        b.clear();
        be32(b, uint32_t(runs.size()));
        for (const auto& [n, d] : runs) be32(b, n), be32(b, d);
        const std::string stts = fullBox("stts", 0, 0, b);
        b.clear();
        uint32_t syncs = 0;
        for (const auto& s : samples_) syncs += s.sync;
        be32(b, syncs);
        for (size_t i = 0; i < samples_.size(); ++i)
            if (samples_[i].sync) be32(b, uint32_t(i + 1));
        const std::string stss = fullBox("stss", 0, 0, b);
        b.clear();
        be32(b, 1), be32(b, 1), be32(b, uint32_t(samples_.size())), be32(b, 1);
        const std::string stsc = fullBox("stsc", 0, 0, b);
        b.clear();
        be32(b, 0), be32(b, uint32_t(samples_.size()));
        for (const auto& s : samples_) be32(b, s.size);
        const std::string stsz = fullBox("stsz", 0, 0, b);
        b.clear();
        be32(b, 1), be32(b, mdatOffset);
        const std::string stco = fullBox("stco", 0, 0, b);
        const std::string stbl = box("stbl", stsd + stts + stss + stsc + stsz + stco);
        const std::string minf = box("minf", vmhd + dinf + stbl);
        const std::string mdia = box("mdia", mdhd + hdlr + minf);
        return box("moov", mvhd + box("trak", tkhd + mdia));
    }

    std::string path_;
    int w_, h_, W_, H_;
    double fps_;
    ISVCEncoder* enc_ = nullptr;
    std::vector<uint8_t> y_, u_, v_;
    std::vector<Sample> samples_;
    std::string mdat_, sps_, pps_;
    int frames_ = 0;
    bool failed_ = false;
};

}

Result<std::unique_ptr<VideoWriter>> openMp4(const std::string& path, int width, int height, const VideoOptions& o) {
    auto w = std::make_unique<Mp4Writer>(path, width, height, o);
    if (auto s = w->start(); !s) return s.error();
    return std::unique_ptr<VideoWriter>(std::move(w));
}

}
