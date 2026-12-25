// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "appearance/library.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>

namespace construe::appearance {

namespace {

const unsigned char LIBRARY_DATA[] = {
#include "appearance/appearances_data.inc"
};

double hash01(int x, int y, int seed) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + uint32_t(seed) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (h & 0xffffff) / double(0x1000000);
}

double smooth(double t) { return t * t * (3 - 2 * t); }

double valueNoise(double x, double y, int cells, int seed) {
    const double fx = x * cells, fy = y * cells;
    const int x0 = int(std::floor(fx)), y0 = int(std::floor(fy));
    const double tx = smooth(fx - x0), ty = smooth(fy - y0);
    auto at = [&](int i, int j) { return hash01(((i % cells) + cells) % cells, ((j % cells) + cells) % cells, seed); };
    const double a = at(x0, y0), b = at(x0 + 1, y0), c = at(x0, y0 + 1), d = at(x0 + 1, y0 + 1);
    return (a * (1 - tx) + b * tx) * (1 - ty) + (c * (1 - tx) + d * tx) * ty;
}

double fractal(double x, double y, int octaves, int seed) {
    double v = 0, amp = 0.5, norm = 0;
    for (int o = 0; o < octaves; ++o) {
        v += amp * valueNoise(x, y, 4 << o, seed + o);
        norm += amp;
        amp *= 0.5;
    }
    return v / norm;
}

std::array<uint8_t, 3> colorParam(const Json& p, const char* key, std::array<uint8_t, 3> dflt) {
    if (!p.contains(key) || !p[key].is_string()) return dflt;
    const auto c = parseHexColor(p[key].get<std::string>());
    return c ? *c : dflt;
}

Image grayToColor(const std::vector<double>& h, int size, const std::array<uint8_t, 3>& c0, const std::array<uint8_t, 3>& c1) {
    Image im;
    im.width = im.height = size;
    im.rgba.resize(size_t(size) * size_t(size) * 4);
    for (size_t i = 0; i < h.size(); ++i) {
        const double t = std::clamp(h[i], 0.0, 1.0);
        for (size_t c = 0; c < 3; ++c) im.rgba[4 * i + c] = uint8_t(std::lround(c0[c] * (1 - t) + c1[c] * t));
        im.rgba[4 * i + 3] = 255;
    }
    return im;
}

Image generate(const LibraryTexture& t);

std::vector<double> heightOf(const Image& im) {
    std::vector<double> h(size_t(im.width) * size_t(im.height));
    for (size_t i = 0; i < h.size(); ++i)
        h[i] = (0.2126 * im.rgba[4 * i] + 0.7152 * im.rgba[4 * i + 1] + 0.0722 * im.rgba[4 * i + 2]) / 255.0;
    return h;
}

Image generate(const LibraryTexture& t) {
    const Json& p = t.params;
    const int n = t.size;
    const auto c0 = colorParam(p, "color0", {0, 0, 0}), c1 = colorParam(p, "color1", {255, 255, 255});
    std::vector<double> h(size_t(n) * size_t(n));
    auto num = [&](const char* k, double d) { return p.contains(k) && p[k].is_number() ? p[k].get<double>() : d; };
    if (t.generator == "noise") {
        const int oct = int(num("octaves", 4));
        const double contrast = num("contrast", 1);
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
                h[size_t(y) * size_t(n) + size_t(x)] = 0.5 + (fractal(double(x) / n, double(y) / n, oct, 11) - 0.5) * 2 * contrast;
    } else if (t.generator == "brushed") {
        const int streaks = int(num("streaks", 64));
        const double contrast = num("contrast", 0.3);
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) {
                const double row = valueNoise(0.0, double(y) / n, streaks, 3) * 0.7 + valueNoise(double(x) / n, double(y) / n, 4, 5) * 0.3;
                h[size_t(y) * size_t(n) + size_t(x)] = 0.5 + (row - 0.5) * 2 * contrast;
            }
    } else if (t.generator == "wood") {
        const double rings = num("rings", 8), grain = num("grain", 0.5);
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) {
                const double fx = double(x) / n, fy = double(y) / n;
                const double r = fy * rings + grain * (fractal(fx, fy, 3, 7) - 0.5) * 2;
                const double ring = std::pow(0.5 + 0.5 * std::cos(2 * 3.14159265358979323846 * r), 3);
                const double fibre = valueNoise(fx, fy, 64, 9) * 0.15;
                h[size_t(y) * size_t(n) + size_t(x)] = std::clamp(ring * 0.85 + fibre, 0.0, 1.0);
            }
    } else if (t.generator == "checker") {
        const int cells = std::max(1, int(num("cells", 8)));
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) h[size_t(y) * size_t(n) + size_t(x)] = ((x * cells / n + y * cells / n) % 2) ? 1.0 : 0.0;
    } else if (t.generator == "normalFromHeight") {
        const std::string src = p.contains("source") && p["source"].is_string() ? p["source"].get<std::string>() : "";
        const double k = num("strength", 1.0);
        const auto base = libraryImage(src);
        Image im;
        im.width = im.height = n;
        im.rgba.resize(size_t(n) * size_t(n) * 4, 255);
        if (!base) return im;
        const auto hs = heightOf(*base);
        const int bw = base->width, bh = base->height;
        auto H = [&](int x, int y) {
            x = ((x % bw) + bw) % bw, y = ((y % bh) + bh) % bh;
            return hs[size_t(y) * size_t(bw) + size_t(x)];
        };
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) {
                const int sx = x * bw / n, sy = y * bh / n;
                const double dU = (H(sx + 1, sy) - H(sx - 1, sy)) * 0.5 * bw / 16.0;
                const double dV = -(H(sx, sy + 1) - H(sx, sy - 1)) * 0.5 * bh / 16.0;
                Vec3 nn(-dU * k, -dV * k, 1.0);
                nn.normalize();
                uint8_t* d = im.rgba.data() + 4 * (size_t(y) * size_t(n) + size_t(x));
                for (int c = 0; c < 3; ++c) d[c] = uint8_t(std::lround((nn[c] * 0.5 + 0.5) * 255));
                d[3] = 255;
            }
        return im;
    }
    return grayToColor(h, n, c0, c1);
}

struct Data {
    std::vector<LibraryEntry> entries;
    std::vector<LibraryTexture> textures;
};

const Data& data() {
    static const Data d = [] {
        Data out;
        const Json j = Json::parse(std::string(reinterpret_cast<const char*>(LIBRARY_DATA), sizeof(LIBRARY_DATA)));
        for (const auto& t : j["textures"]) {
            LibraryTexture x;
            x.name = t["name"].get<std::string>();
            x.generator = t["generator"].get<std::string>();
            x.params = t["params"];
            x.size = t["size"].get<int>();
            x.srgb = t["colorSpace"].get<std::string>() == "srgb";
            x.origin = t["origin"].get<std::string>();
            x.license = t["license"].get<std::string>();
            out.textures.push_back(std::move(x));
        }
        for (const auto& e : j["appearances"]) {
            LibraryEntry x;
            x.id = e["id"].get<std::string>();
            x.version = e["version"].get<int>();
            x.nameRu = e["name"]["ru"].get<std::string>();
            x.nameEn = e["name"]["en"].get<std::string>();
            x.category = e["category"].get<std::string>();
            x.scale = e["scale"].get<double>();
            x.kind = *kindFromName(e["projection"].get<std::string>());
            Json a = e["appearance"];
            a["projection"] = Json{{"kind", "box"}, {"origin", {0, 0, 0}}, {"u", {1, 0, 0}}, {"v", {0, 1, 0}}, {"scale", 1}, {"rotation", 0}, {"offset", {0, 0}}};
            auto parsed = fromJson(a);
            if (parsed) {
                x.appearance = *parsed;
                x.appearance.projection.reset();
                out.entries.push_back(std::move(x));
            }
        }
        return out;
    }();
    return d;
}

}

const std::vector<LibraryEntry>& libraryEntries() { return data().entries; }
const std::vector<LibraryTexture>& libraryTextures() { return data().textures; }

const LibraryEntry* libraryEntry(const std::string& id) {
    for (const auto& e : data().entries)
        if (e.id == id) return &e;
    return nullptr;
}

std::shared_ptr<const Image> libraryImage(const std::string& name) {
    static std::mutex m;
    static std::map<std::string, std::shared_ptr<const Image>> cache;
    {
        std::lock_guard<std::mutex> lock(m);
        if (auto it = cache.find(name); it != cache.end()) return it->second;
    }
    const LibraryTexture* t = nullptr;
    for (const auto& x : data().textures)
        if (x.name == name) t = &x;
    if (!t) return nullptr;
    auto img = std::make_shared<const Image>(generate(*t));
    std::lock_guard<std::mutex> lock(m);
    return cache.emplace(name, img).first->second;
}

Appearance fromLibrary(const LibraryEntry& e, const BBox3& box) {
    Appearance a = e.appearance;
    a.name = e.id;
    a.library = Library{e.id, e.version};
    a.projection = initialBinding(e.kind, box, e.scale);
    return a;
}

bool libraryChanged(const Appearance& a) {
    if (!a.library) return false;
    const LibraryEntry* e = libraryEntry(a.library->id);
    return !e || e->version != a.library->version;
}

}
