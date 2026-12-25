// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "font/font.h"
#include "font/fallback_version.h"
#include "font/outline_union.h"

#include "base_util/files.h"
#include "base_util/program_dir.h"
#include "base_util/strings.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <tuple>

namespace construe::font {

class Font {
public:
    std::string name;
    std::vector<uint8_t> data;
    struct Table {
        uint32_t off = 0, len = 0;
    };
    std::map<std::string, Table> tables;
    int unitsPerEm = 1000;
    int locFormat = 0;
    int numGlyphs = 0;
    int numHMetrics = 0;
    double capHeight = 700;
    uint32_t cmapOff = 0;
    int cmapFormat = 0;
    struct Index {
        uint32_t count = 0, offSize = 0, offsets = 0, data = 0;
        bool valid = false;
    };
    bool cff = false;
    Index charStrings, globalSubrs;
    std::vector<Index> localSubrs;
    uint32_t fdSelect = 0;
    bool ros = false;
    bool cff2 = false;
    std::vector<int> regionCounts;
    uint32_t charset = 0;
    std::vector<uint32_t> gposPairs;
    std::vector<uint32_t> kernPairs;
    std::vector<uint32_t> ligatureSubtables;

    bool in(uint32_t off, uint32_t len) const { return off <= data.size() && len <= data.size() - off; }
    uint16_t u16(uint32_t off) const { return in(off, 2) ? uint16_t(data[off] << 8 | data[off + 1]) : 0; }
    int16_t s16(uint32_t off) const { return int16_t(u16(off)); }
    uint32_t u32(uint32_t off) const { return in(off, 4) ? uint32_t(u16(off)) << 16 | u16(off + 2) : 0; }
    const Table* table(const char* tag) const {
        auto it = tables.find(tag);
        return it != tables.end() ? &it->second : nullptr;
    }
};

namespace {

Error unsupported(const std::string& font, const std::string& detail) {
    return Error("FONT_UNSUPPORTED").with("font", font).with("detail", detail);
}

std::mutex& libMutex() {
    static std::mutex m;
    return m;
}

std::vector<std::string> builtinDirs() {
    std::vector<std::string> d;
    auto addList = [&d](const std::string& s) {
        for (auto& part : splitPathList(s)) d.push_back(std::move(part));
    };
    if (const char* env = std::getenv("CONSTRUE_FONTS_DIR")) addList(env);
    const std::string exeDir = executableDirectory();
    for (const char* sub : {"assets/trafonts", "assets/fonts"}) {
        const std::string dir = assetDirectory(exeDir, sub, "");
        if (!dir.empty()) d.push_back(dir);
    }
    return d;
}

std::vector<std::string>& dirsRef() {
    static std::vector<std::string> dirs = builtinDirs();
    return dirs;
}

std::vector<std::string>& licensedDirsRef() {
    static std::vector<std::string> dirs = builtinDirs();
    return dirs;
}

std::string& preferredRef() {
    static std::string p;
    return p;
}

std::map<std::string, FontPtr>& cacheRef() {
    static std::map<std::string, FontPtr> c;
    return c;
}

std::string lowerAscii(std::string s) {
    for (auto& ch : s)
        if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');
    return s;
}

int glyphOf(const Font& f, uint32_t c) {
    const uint32_t o = f.cmapOff;
    if (f.cmapFormat == 4) {
        if (c > 0xFFFF) return 0;
        const int segX2 = f.u16(o + 6);
        const uint32_t ends = o + 14, starts = ends + segX2 + 2, deltas = starts + segX2, ranges = deltas + segX2;
        for (int i = 0; i < segX2 / 2; ++i) {
            const uint16_t end = f.u16(ends + 2 * i);
            if (c > end) continue;
            const uint16_t start = f.u16(starts + 2 * i);
            if (c < start) return 0;
            const uint16_t delta = f.u16(deltas + 2 * i), ro = f.u16(ranges + 2 * i);
            if (ro == 0) return int((c + delta) & 0xFFFF);
            const uint32_t addr = ranges + 2 * i + ro + 2 * (c - start);
            const uint16_t g = f.u16(addr);
            return g ? int((g + delta) & 0xFFFF) : 0;
        }
        return 0;
    }
    if (f.cmapFormat == 12) {
        const uint32_t n = f.u32(o + 12);
        for (uint32_t i = 0; i < n; ++i) {
            const uint32_t g = o + 16 + 12 * i, s = f.u32(g), e = f.u32(g + 4);
            if (c >= s && c <= e) return int(f.u32(g + 8) + (c - s));
        }
    }
    return 0;
}

int advanceOf(const Font& f, int g) {
    const auto* t = f.table("hmtx");
    const int i = std::min(g, f.numHMetrics - 1);
    return t ? f.u16(t->off + 4 * uint32_t(std::max(i, 0))) : 0;
}

struct GPoint {
    double x = 0, y = 0;
    bool on = true;
    bool cubic = false;
};
using GContour = std::vector<GPoint>;

int coverageIndex(const Font& f, uint32_t o, int g) {
    const int fmt = f.u16(o);
    if (fmt == 1) {
        const int n = f.u16(o + 2);
        for (int i = 0; i < n; ++i)
            if (f.u16(o + 4 + 2 * uint32_t(i)) == g) return i;
    } else if (fmt == 2) {
        const int n = f.u16(o + 2);
        for (int i = 0; i < n; ++i) {
            const uint32_t r = o + 4 + 6 * uint32_t(i);
            const int s = f.u16(r), e = f.u16(r + 2);
            if (g >= s && g <= e) return f.u16(r + 4) + (g - s);
        }
    }
    return -1;
}

int classOf(const Font& f, uint32_t o, int g) {
    const int fmt = f.u16(o);
    if (fmt == 1) {
        const int start = f.u16(o + 2), n = f.u16(o + 4);
        if (g >= start && g < start + n) return f.u16(o + 6 + 2 * uint32_t(g - start));
    } else if (fmt == 2) {
        const int n = f.u16(o + 2);
        for (int i = 0; i < n; ++i) {
            const uint32_t r = o + 4 + 6 * uint32_t(i);
            if (g >= f.u16(r) && g <= f.u16(r + 2)) return f.u16(r + 4);
        }
    }
    return 0;
}

int valueRecordSize(int format) {
    int n = 0;
    for (int b = 0; b < 8; ++b)
        if (format & (1 << b)) n += 2;
    return n;
}

double xAdvance(const Font& f, uint32_t o, int format) {
    if (!(format & 4)) return 0;
    uint32_t q = o;
    if (format & 1) q += 2;
    if (format & 2) q += 2;
    return f.s16(q);
}

std::optional<double> pairAdjust(const Font& f, uint32_t o, int left, int right) {
    const int fmt = f.u16(o);
    const int ci = coverageIndex(f, o + f.u16(o + 2), left);
    if (ci < 0) return std::nullopt;
    const int vf1 = f.u16(o + 4), vf2 = f.u16(o + 6);
    const int s1 = valueRecordSize(vf1), s2 = valueRecordSize(vf2);
    if (fmt == 1) {
        if (ci >= f.u16(o + 8)) return std::nullopt;
        const uint32_t set = o + f.u16(o + 10 + 2 * uint32_t(ci));
        const int n = f.u16(set);
        for (int i = 0; i < n; ++i) {
            const uint32_t r = set + 2 + uint32_t(i) * uint32_t(2 + s1 + s2);
            if (f.u16(r) == right) return xAdvance(f, r + 2, vf1);
        }
        return std::nullopt;
    }
    if (fmt == 2) {
        const uint32_t cd1 = o + f.u16(o + 8), cd2 = o + f.u16(o + 10);
        const int n1 = f.u16(o + 12), n2 = f.u16(o + 14);
        const int c1 = classOf(f, cd1, left), c2 = classOf(f, cd2, right);
        if (c1 >= n1 || c2 >= n2) return std::nullopt;
        const uint32_t r = o + 16 + (uint32_t(c1) * uint32_t(n2) + uint32_t(c2)) * uint32_t(s1 + s2);
        return xAdvance(f, r, vf1);
    }
    return std::nullopt;
}

void parseKerning(Font& f) {
    if (const auto* t = f.table("GPOS"); t && t->len >= 10) {
        const uint32_t g = t->off;
        const uint32_t features = g + f.u16(g + 6), lookups = g + f.u16(g + 8);
        std::set<int> indices;
        const int nf = f.u16(features);
        for (int i = 0; i < nf; ++i) {
            const uint32_t r = features + 2 + 6 * uint32_t(i);
            if (!f.in(r, 6) || std::string(reinterpret_cast<const char*>(&f.data[r]), 4) != "kern") continue;
            const uint32_t fe = features + f.u16(r + 4);
            const int nl = f.u16(fe + 2);
            for (int k = 0; k < nl; ++k) indices.insert(f.u16(fe + 4 + 2 * uint32_t(k)));
        }
        const int nl = f.u16(lookups);
        for (int li : indices) {
            if (li >= nl) continue;
            const uint32_t lk = lookups + f.u16(lookups + 2 + 2 * uint32_t(li));
            const int type = f.u16(lk), ns = f.u16(lk + 4);
            for (int k = 0; k < ns; ++k) {
                uint32_t sub = lk + f.u16(lk + 6 + 2 * uint32_t(k));
                int st = type;
                if (type == 9) {
                    st = f.u16(sub + 2);
                    sub += f.u32(sub + 4);
                }
                if (st == 2 && f.in(sub, 16)) f.gposPairs.push_back(sub);
            }
            f.gposPairs.push_back(0);
        }
        if (std::any_of(f.gposPairs.begin(), f.gposPairs.end(), [](uint32_t o) { return o != 0; })) return;
        f.gposPairs.clear();
    }
    if (const auto* t = f.table("kern"); t && t->len >= 4 && f.u16(t->off) == 0) {
        const int n = f.u16(t->off + 2);
        uint32_t q = t->off + 4;
        for (int i = 0; i < n && f.in(q, 6); ++i) {
            const int len = f.u16(q + 2), cov = f.u16(q + 4);
            if ((cov >> 8) == 0 && (cov & 1) && !(cov & 2) && !(cov & 4)) f.kernPairs.push_back(q + 6);
            q += uint32_t(std::max(len, 6));
        }
    }
}

void parseLigatures(Font& f) {
    const auto* t = f.table("GSUB");
    if (!t || t->len < 10) return;
    const uint32_t g = t->off;
    const uint32_t scripts = g + f.u16(g + 4), features = g + f.u16(g + 6), lookups = g + f.u16(g + 8);
    auto tagAt = [&](uint32_t o) { return f.in(o, 4) ? std::string(reinterpret_cast<const char*>(&f.data[o]), 4) : std::string(); };
    const int ns = f.u16(scripts);
    uint32_t script = 0;
    for (const char* want : {"DFLT", "latn", ""})
        for (int i = 0; i < ns && !script; ++i) {
            const uint32_t r = scripts + 2 + 6 * uint32_t(i);
            if (*want == 0 || tagAt(r) == want) script = scripts + f.u16(r + 4);
        }
    if (!script || f.u16(script) == 0) return;
    const uint32_t lang = script + f.u16(script);
    std::set<int> indices;
    auto feature = [&](int fi) {
        if (fi < 0 || fi >= f.u16(features)) return;
        const uint32_t r = features + 2 + 6 * uint32_t(fi);
        const std::string tg = tagAt(r);
        if (tg != "liga" && tg != "rlig") return;
        const uint32_t fe = features + f.u16(r + 4);
        const int nl = f.u16(fe + 2);
        for (int k = 0; k < nl; ++k) indices.insert(f.u16(fe + 4 + 2 * uint32_t(k)));
    };
    if (const int req = f.u16(lang + 2); req != 0xFFFF) feature(req);
    const int nf = f.u16(lang + 4);
    for (int i = 0; i < nf; ++i) feature(f.u16(lang + 6 + 2 * uint32_t(i)));
    const int nl = f.u16(lookups);
    for (int li : indices) {
        if (li >= nl) continue;
        const uint32_t lk = lookups + f.u16(lookups + 2 + 2 * uint32_t(li));
        const int type = f.u16(lk), nsub = f.u16(lk + 4);
        for (int k = 0; k < nsub; ++k) {
            uint32_t sub = lk + f.u16(lk + 6 + 2 * uint32_t(k));
            int st = type;
            if (type == 7) {
                st = f.u16(sub + 2);
                sub += f.u32(sub + 4);
            }
            if (st == 4 && f.in(sub, 6) && f.u16(sub) == 1) f.ligatureSubtables.push_back(sub);
        }
    }
}

std::pair<int, int> ligatureAt(const Font& f, const std::vector<int>& glyphs) {
    if (glyphs.size() < 2) return {0, 0};
    for (uint32_t sub : f.ligatureSubtables) {
        const int ci = coverageIndex(f, sub + f.u16(sub + 2), glyphs[0]);
        if (ci < 0 || ci >= f.u16(sub + 4)) continue;
        const uint32_t set = sub + f.u16(sub + 6 + 2 * uint32_t(ci));
        const int nl = f.u16(set);
        for (int i = 0; i < nl; ++i) {
            const uint32_t lig = set + f.u16(set + 2 + 2 * uint32_t(i));
            const int liga = f.u16(lig), count = f.u16(lig + 2);
            if (count < 2 || size_t(count) > glyphs.size() || !f.in(lig + 4, 2 * uint32_t(count - 1))) continue;
            bool match = true;
            for (int k = 1; k < count && match; ++k) match = f.u16(lig + 4 + 2 * uint32_t(k - 1)) == glyphs[size_t(k)];
            if (match) return {liga, count};
        }
    }
    return {0, 0};
}

double kernPair(const Font& f, int left, int right) {
    double sum = 0;
    if (!f.gposPairs.empty()) {
        bool found = false;
        for (uint32_t o : f.gposPairs) {
            if (o == 0) {
                found = false;
                continue;
            }
            if (found) continue;
            if (auto v = pairAdjust(f, o, left, right)) sum += *v, found = true;
        }
        return sum;
    }
    const uint32_t key = uint32_t(left) << 16 | uint32_t(right);
    for (uint32_t o : f.kernPairs) {
        int lo = 0, hi = f.u16(o) - 1;
        while (lo <= hi) {
            const int mid = (lo + hi) / 2;
            const uint32_t r = o + 8 + 6 * uint32_t(mid);
            const uint32_t k = f.u32(r);
            if (k == key) {
                sum += f.s16(r + 4);
                break;
            }
            if (k < key) lo = mid + 1;
            else hi = mid - 1;
        }
    }
    return sum;
}

Font::Index readIndex(const Font& f, uint32_t o, uint32_t* end = nullptr, bool wide = false) {
    Font::Index ix;
    const uint32_t cs = wide ? 4 : 2;
    if (!f.in(o, cs)) return ix;
    ix.count = wide ? f.u32(o) : f.u16(o);
    if (ix.count == 0) {
        ix.valid = true;
        if (end) *end = o + cs;
        return ix;
    }
    if (!f.in(o + cs, 1)) return ix;
    ix.offSize = f.data[o + cs];
    if (ix.offSize < 1 || ix.offSize > 4) return ix;
    if (ix.count > f.data.size()) return ix;
    ix.offsets = o + cs + 1;
    if (!f.in(ix.offsets, (ix.count + 1) * ix.offSize)) return ix;
    ix.data = ix.offsets + (ix.count + 1) * ix.offSize - 1;
    ix.valid = true;
    if (end) {
        uint32_t last = 0;
        for (uint32_t k = 0; k < ix.offSize; ++k) last = last << 8 | f.data[ix.offsets + ix.count * ix.offSize + k];
        *end = ix.data + last;
    }
    return ix;
}

bool indexObject(const Font& f, const Font::Index& ix, uint32_t i, uint32_t& start, uint32_t& len) {
    if (!ix.valid || i >= ix.count) return false;
    auto off = [&](uint32_t k) {
        uint32_t v = 0;
        for (uint32_t b = 0; b < ix.offSize; ++b) v = v << 8 | f.data[ix.offsets + k * ix.offSize + b];
        return v;
    };
    const uint32_t a = off(i), b = off(i + 1);
    if (a < 1 || b < a) return false;
    start = ix.data + a;
    len = b - a;
    return f.in(start, len);
}

std::map<int, std::vector<double>> readDict(const Font& f, uint32_t start, uint32_t len, const std::vector<int>* regions = nullptr) {
    std::map<int, std::vector<double>> out;
    std::vector<double> ops;
    uint32_t q = start;
    const uint32_t end = start + len;
    int vsindex = 0;
    while (q < end) {
        const int b0 = f.data[q];
        if (b0 <= 24) {
            int op = b0;
            ++q;
            if (b0 == 12) {
                if (q >= end) break;
                op = 1200 + f.data[q++];
            }
            if (regions && op == 22) {
                if (!ops.empty()) vsindex = int(ops.back());
                ops.clear();
                continue;
            }
            if (regions && op == 23) {
                if (ops.empty()) break;
                const size_t n = size_t(std::max(0.0, ops.back()));
                ops.pop_back();
                const size_t k = vsindex >= 0 && size_t(vsindex) < regions->size() ? size_t((*regions)[size_t(vsindex)]) : 0;
                if (ops.size() < n * (k + 1)) break;
                ops.resize(ops.size() - n * k);
                continue;
            }
            out[op] = ops;
            ops.clear();
        } else if (b0 == 28) {
            if (q + 3 > end) break;
            ops.push_back(f.s16(q + 1));
            q += 3;
        } else if (b0 == 29) {
            if (q + 5 > end) break;
            ops.push_back(double(int32_t(f.u32(q + 1))));
            q += 5;
        } else if (b0 == 30) {
            std::string txt;
            ++q;
            bool done = false;
            while (q < end && !done) {
                const int byte = f.data[q++];
                for (int nib : {byte >> 4, byte & 15}) {
                    if (nib <= 9) txt += char('0' + nib);
                    else if (nib == 10) txt += '.';
                    else if (nib == 11) txt += 'E';
                    else if (nib == 12) txt += "E-";
                    else if (nib == 14) txt += '-';
                    else if (nib == 15) {
                        done = true;
                        break;
                    }
                }
            }
            ops.push_back(std::strtod(txt.c_str(), nullptr));
        } else if (b0 >= 32 && b0 <= 246) {
            ops.push_back(b0 - 139);
            ++q;
        } else if (b0 >= 247 && b0 <= 250) {
            if (q + 2 > end) break;
            ops.push_back((b0 - 247) * 256 + f.data[q + 1] + 108);
            q += 2;
        } else if (b0 >= 251 && b0 <= 254) {
            if (q + 2 > end) break;
            ops.push_back(-(b0 - 251) * 256 - f.data[q + 1] - 108);
            q += 2;
        } else {
            ++q;
        }
    }
    return out;
}

Font::Index privateSubrs(const Font& f, uint32_t cffOff, const std::vector<double>& priv, bool cff2 = false) {
    if (priv.size() < 2) return {};
    const uint32_t size = uint32_t(priv[0]), off = cffOff + uint32_t(priv[1]);
    if (!f.in(off, size)) return {};
    const auto d = readDict(f, off, size, cff2 ? &f.regionCounts : nullptr);
    auto it = d.find(19);
    if (it == d.end() || it->second.empty()) {
        Font::Index none;
        none.valid = true;
        return none;
    }
    return readIndex(f, off + uint32_t(it->second[0]), nullptr, cff2);
}

bool parseCff2(Font& f) {
    const auto* t = f.table("CFF2");
    if (!t || !f.in(t->off, 5)) return false;
    const uint32_t c = t->off;
    if (f.data[c] != 2) return false;
    const uint32_t topOff = c + f.data[c + 2], topLen = f.u16(c + 3);
    if (!f.in(topOff, topLen)) return false;
    f.cff2 = true;
    const auto dict = readDict(f, topOff, topLen);
    uint32_t end = 0;
    f.globalSubrs = readIndex(f, topOff + topLen, &end, true);
    if (!f.globalSubrs.valid) return false;
    if (auto vs = dict.find(24); vs != dict.end() && !vs->second.empty()) {
        const uint32_t store = c + uint32_t(vs->second[0]) + 2;
        if (!f.in(store, 8)) return false;
        const int n = f.u16(store + 6);
        for (int i = 0; i < n; ++i) {
            const uint32_t d = store + f.u32(store + 8 + 4 * uint32_t(i));
            if (!f.in(d, 6)) return false;
            f.regionCounts.push_back(f.u16(d + 4));
        }
    }
    auto cs = dict.find(17);
    if (cs == dict.end() || cs->second.empty()) return false;
    f.charStrings = readIndex(f, c + uint32_t(cs->second[0]), nullptr, true);
    if (!f.charStrings.valid || f.charStrings.count == 0) return false;
    auto fa = dict.find(1236);
    if (fa == dict.end() || fa->second.empty()) return false;
    const auto fds = readIndex(f, c + uint32_t(fa->second[0]), nullptr, true);
    if (!fds.valid || fds.count == 0) return false;
    for (uint32_t i = 0; i < fds.count; ++i) {
        uint32_t s = 0, l = 0;
        if (!indexObject(f, fds, i, s, l)) return false;
        const auto fd = readDict(f, s, l, &f.regionCounts);
        auto pr = fd.find(18);
        f.localSubrs.push_back(pr == fd.end() ? Font::Index{0, 0, 0, 0, true} : privateSubrs(f, c, pr->second, true));
        if (!f.localSubrs.back().valid) return false;
    }
    if (auto fs = dict.find(1237); fs != dict.end() && !fs->second.empty()) {
        f.fdSelect = c + uint32_t(fs->second[0]);
        if (!f.in(f.fdSelect, 1)) return false;
        const int fmt = f.data[f.fdSelect];
        if (fmt != 0 && fmt != 3 && fmt != 4) return false;
    } else if (fds.count != 1) {
        return false;
    }
    f.cff = true;
    return true;
}

bool parseCff(Font& f) {
    const auto* t = f.table("CFF ");
    if (!t || !f.in(t->off, 4)) return false;
    const uint32_t c = t->off;
    if (f.data[c] != 1) return false;
    uint32_t q = c + f.data[c + 2];
    uint32_t end = 0;
    const auto names = readIndex(f, q, &end);
    if (!names.valid || names.count < 1) return false;
    const auto top = readIndex(f, end, &end);
    if (!top.valid || top.count < 1) return false;
    const auto strings = readIndex(f, end, &end);
    if (!strings.valid) return false;
    f.globalSubrs = readIndex(f, end, &end);
    if (!f.globalSubrs.valid) return false;
    uint32_t ts = 0, tl = 0;
    if (!indexObject(f, top, 0, ts, tl)) return false;
    const auto dict = readDict(f, ts, tl);
    auto cs = dict.find(17);
    if (cs == dict.end() || cs->second.empty()) return false;
    f.charStrings = readIndex(f, c + uint32_t(cs->second[0]));
    if (!f.charStrings.valid || f.charStrings.count == 0) return false;
    if (dict.count(1230)) {
        f.ros = true;
        auto fa = dict.find(1236), fs = dict.find(1237);
        if (fa == dict.end() || fs == dict.end() || fa->second.empty() || fs->second.empty()) return false;
        const auto fds = readIndex(f, c + uint32_t(fa->second[0]));
        if (!fds.valid) return false;
        for (uint32_t i = 0; i < fds.count; ++i) {
            uint32_t s = 0, l = 0;
            if (!indexObject(f, fds, i, s, l)) return false;
            const auto fd = readDict(f, s, l);
            auto pr = fd.find(18);
            f.localSubrs.push_back(pr == fd.end() ? Font::Index{0, 0, 0, 0, true} : privateSubrs(f, c, pr->second));
            if (!f.localSubrs.back().valid) return false;
        }
        f.fdSelect = c + uint32_t(fs->second[0]);
        if (!f.in(f.fdSelect, 1)) return false;
        if (f.data[f.fdSelect] != 0 && f.data[f.fdSelect] != 3) return false;
        if (auto cs15 = dict.find(15); cs15 != dict.end() && !cs15->second.empty() && cs15->second[0] > 2) {
            f.charset = c + uint32_t(cs15->second[0]);
            if (!f.in(f.charset, 1)) f.charset = 0;
        }
    } else {
        auto pr = dict.find(18);
        f.localSubrs.push_back(pr == dict.end() ? Font::Index{0, 0, 0, 0, true} : privateSubrs(f, c, pr->second));
        if (!f.localSubrs.back().valid) return false;
    }
    f.cff = true;
    return true;
}

int fdOf(const Font& f, int g) {
    if (!f.fdSelect) return 0;
    const uint32_t o = f.fdSelect;
    const int fmt = f.data[o];
    if (fmt == 0) return f.in(o + 1 + uint32_t(g), 1) ? f.data[o + 1 + uint32_t(g)] : -1;
    if (fmt == 3) {
        const int n = f.u16(o + 1);
        for (int i = 0; i < n; ++i) {
            const uint32_t r = o + 3 + 3 * uint32_t(i);
            const int first = f.u16(r), next = f.u16(r + 3);
            if (g >= first && g < next) return f.data[r + 2];
        }
    }
    if (fmt == 4) {
        const uint32_t n = f.u32(o + 1);
        if (!f.in(o + 5, n * 6 + 4)) return -1;
        for (uint32_t i = 0; i < n; ++i) {
            const uint32_t r = o + 5 + 6 * i;
            const uint32_t first = f.u32(r), next = f.u32(r + 6);
            if (uint32_t(g) >= first && uint32_t(g) < next) return f.u16(r + 4);
        }
    }
    return -1;
}

int subrBias(uint32_t count) { return count < 1240 ? 107 : count < 33900 ? 1131 : 32768; }

enum class Arith { NotArithmetic, Done, Fail };
Arith arithmetic(int op, std::vector<double>& st, std::array<double, 32>& transient) {
    auto need = [&](size_t n) { return st.size() >= n; };
    auto pop = [&] {
        const double v = st.back();
        st.pop_back();
        return v;
    };
    auto push = [&](double v) {
        if (!std::isfinite(v)) return Arith::Fail;
        st.push_back(v);
        return Arith::Done;
    };
    switch (op) {
        case 3: case 4: {
            if (!need(2)) return Arith::Fail;
            const double b = pop(), a = pop();
            return push(op == 3 ? (a != 0 && b != 0) : (a != 0 || b != 0));
        }
        case 5:
            if (!need(1)) return Arith::Fail;
            return push(pop() == 0 ? 1 : 0);
        case 9:
            if (!need(1)) return Arith::Fail;
            return push(std::abs(pop()));
        case 10: case 11: case 12: case 24: case 15: {
            if (!need(2)) return Arith::Fail;
            const double b = pop(), a = pop();
            if (op == 12 && b == 0) return Arith::Fail;
            return push(op == 10 ? a + b : op == 11 ? a - b : op == 12 ? a / b : op == 24 ? a * b : (a == b ? 1 : 0));
        }
        case 14:
            if (!need(1)) return Arith::Fail;
            return push(-pop());
        case 26: {
            if (!need(1)) return Arith::Fail;
            const double a = pop();
            if (a < 0) return Arith::Fail;
            return push(std::sqrt(a));
        }
        case 18:
            if (!need(1)) return Arith::Fail;
            pop();
            return Arith::Done;
        case 27:
            if (!need(1)) return Arith::Fail;
            return push(st.back());
        case 28:
            if (!need(2)) return Arith::Fail;
            std::swap(st[st.size() - 1], st[st.size() - 2]);
            return Arith::Done;
        case 29: {
            if (!need(1)) return Arith::Fail;
            const double iv = pop();
            if (st.empty()) return Arith::Fail;
            const long i = iv < 0 ? 0 : long(iv);
            if (size_t(i) >= st.size()) return Arith::Fail;
            return push(st[st.size() - 1 - size_t(i)]);
        }
        case 30: {
            if (!need(2)) return Arith::Fail;
            const double jv = pop(), nv = pop();
            if (nv < 0 || size_t(nv) > st.size()) return Arith::Fail;
            const long n = long(nv);
            if (n == 0) return Arith::Done;
            long j = long(jv) % n;
            if (j < 0) j += n;
            std::rotate(st.end() - n, st.end() - j, st.end());
            return Arith::Done;
        }
        case 20: {
            if (!need(2)) return Arith::Fail;
            const double iv = pop(), v = pop();
            if (iv < 0 || iv >= double(transient.size())) return Arith::Fail;
            transient[size_t(iv)] = v;
            return Arith::Done;
        }
        case 21: {
            if (!need(1)) return Arith::Fail;
            const double iv = pop();
            if (iv < 0 || iv >= double(transient.size())) return Arith::Fail;
            return push(transient[size_t(iv)]);
        }
        case 22: {
            if (!need(4)) return Arith::Fail;
            const double v2 = pop(), v1 = pop(), s2 = pop(), s1 = pop();
            return push(v1 <= v2 ? s1 : s2);
        }
        case 23:
            return Arith::Fail;
        default:
            return Arith::NotArithmetic;
    }
}

bool cffGlyph(const Font& f, int g, std::vector<GContour>& out) {
    uint32_t start = 0, len = 0;
    if (!indexObject(f, f.charStrings, uint32_t(g), start, len)) return false;
    const int fd = fdOf(f, g);
    if (fd < 0 || size_t(fd) >= f.localSubrs.size()) return false;
    const Font::Index& local = f.localSubrs[size_t(fd)];
    std::vector<double> st;
    std::array<double, 32> transient{};
    const size_t maxStack = f.cff2 ? 513 : 48;
    int vsindex = 0;
    int stems = 0;
    bool widthDone = f.cff2, ended = false;
    double x = 0, y = 0;
    GContour cur;
    auto close = [&] {
        if (cur.size() > 1) {
            if (cur.back().on && cur.back().x == cur.front().x && cur.back().y == cur.front().y) cur.pop_back();
            out.push_back(cur);
        }
        cur.clear();
    };
    auto moveTo = [&](double dx, double dy) {
        close();
        x += dx, y += dy;
        cur.push_back({x, y, true, false});
    };
    auto lineTo = [&](double dx, double dy) {
        x += dx, y += dy;
        cur.push_back({x, y, true, false});
    };
    auto curveTo = [&](double a, double b, double c, double d, double e, double h) {
        const double x1 = x + a, y1 = y + b, x2 = x1 + c, y2 = y1 + d;
        x = x2 + e, y = y2 + h;
        cur.push_back({x1, y1, false, true});
        cur.push_back({x2, y2, false, true});
        cur.push_back({x, y, true, false});
    };
    auto width = [&](size_t expectedParity) {
        if (!widthDone && st.size() % 2 != expectedParity) st.erase(st.begin());
        widthDone = true;
    };
    std::function<bool(uint32_t, uint32_t, int)> run = [&](uint32_t p, uint32_t e, int depth) -> bool {
        if (depth > 10) return false;
        while (p < e && !ended) {
            const int b0 = f.data[p];
            if (b0 >= 32 || b0 == 28) {
                if (b0 == 28) {
                    if (p + 3 > e) return false;
                    st.push_back(f.s16(p + 1));
                    p += 3;
                } else if (b0 <= 246) {
                    st.push_back(b0 - 139);
                    ++p;
                } else if (b0 <= 250) {
                    if (p + 2 > e) return false;
                    st.push_back((b0 - 247) * 256 + f.data[p + 1] + 108);
                    p += 2;
                } else if (b0 <= 254) {
                    if (p + 2 > e) return false;
                    st.push_back(-(b0 - 251) * 256 - f.data[p + 1] - 108);
                    p += 2;
                } else {
                    if (p + 5 > e) return false;
                    st.push_back(int32_t(f.u32(p + 1)) / 65536.0);
                    p += 5;
                }
                if (st.size() > maxStack) return false;
                continue;
            }
            ++p;
            switch (b0) {
                case 1: case 3: case 18: case 23:
                    width(0);
                    stems += int(st.size() / 2);
                    st.clear();
                    break;
                case 19: case 20: {
                    width(0);
                    stems += int(st.size() / 2);
                    st.clear();
                    p += uint32_t((stems + 7) / 8);
                    break;
                }
                case 21:
                    width(0);
                    if (st.size() < 2) return false;
                    moveTo(st[st.size() - 2], st[st.size() - 1]);
                    st.clear();
                    break;
                case 22:
                    width(1);
                    if (st.empty()) return false;
                    moveTo(st.back(), 0);
                    st.clear();
                    break;
                case 4:
                    width(1);
                    if (st.empty()) return false;
                    moveTo(0, st.back());
                    st.clear();
                    break;
                case 5:
                    for (size_t i = 0; i + 1 < st.size(); i += 2) lineTo(st[i], st[i + 1]);
                    st.clear();
                    break;
                case 6: case 7: {
                    bool h = b0 == 6;
                    for (double v : st) {
                        h ? lineTo(v, 0) : lineTo(0, v);
                        h = !h;
                    }
                    st.clear();
                    break;
                }
                case 8:
                    for (size_t i = 0; i + 5 < st.size(); i += 6) curveTo(st[i], st[i + 1], st[i + 2], st[i + 3], st[i + 4], st[i + 5]);
                    st.clear();
                    break;
                case 24: {
                    size_t i = 0;
                    for (; i + 7 < st.size(); i += 6) curveTo(st[i], st[i + 1], st[i + 2], st[i + 3], st[i + 4], st[i + 5]);
                    if (i + 1 < st.size()) lineTo(st[i], st[i + 1]);
                    st.clear();
                    break;
                }
                case 25: {
                    size_t i = 0;
                    for (; i + 7 < st.size(); i += 2) lineTo(st[i], st[i + 1]);
                    if (i + 5 < st.size()) curveTo(st[i], st[i + 1], st[i + 2], st[i + 3], st[i + 4], st[i + 5]);
                    st.clear();
                    break;
                }
                case 26: {
                    size_t i = 0;
                    double dx1 = 0;
                    if (st.size() % 4 == 1) dx1 = st[0], i = 1;
                    for (; i + 3 < st.size(); i += 4) {
                        curveTo(dx1, st[i], st[i + 1], st[i + 2], 0, st[i + 3]);
                        dx1 = 0;
                    }
                    st.clear();
                    break;
                }
                case 27: {
                    size_t i = 0;
                    double dy1 = 0;
                    if (st.size() % 4 == 1) dy1 = st[0], i = 1;
                    for (; i + 3 < st.size(); i += 4) {
                        curveTo(st[i], dy1, st[i + 1], st[i + 2], st[i + 3], 0);
                        dy1 = 0;
                    }
                    st.clear();
                    break;
                }
                case 30: case 31: {
                    bool h = b0 == 31;
                    for (size_t i = 0; i + 3 < st.size(); i += 4) {
                        const bool lastPair = i + 4 == st.size() - 1;
                        const double fin = lastPair ? st[i + 4] : 0;
                        if (h) curveTo(st[i], 0, st[i + 1], st[i + 2], fin, st[i + 3]);
                        else curveTo(0, st[i], st[i + 1], st[i + 2], st[i + 3], fin);
                        h = !h;
                    }
                    st.clear();
                    break;
                }
                case 10: case 29: {
                    if (st.empty()) return false;
                    const Font::Index& ix = b0 == 10 ? local : f.globalSubrs;
                    const int n = int(st.back()) + subrBias(ix.count);
                    st.pop_back();
                    uint32_t s0 = 0, l0 = 0;
                    if (n < 0 || !indexObject(f, ix, uint32_t(n), s0, l0)) return false;
                    if (!run(s0, s0 + l0, depth + 1)) return false;
                    break;
                }
                case 11:
                    if (f.cff2) return false;
                    return true;
                case 15:
                    if (!f.cff2 || st.empty()) return false;
                    vsindex = int(st.back());
                    st.pop_back();
                    break;
                case 16: {
                    if (!f.cff2 || st.empty()) return false;
                    const double nv = st.back();
                    st.pop_back();
                    if (nv < 0 || vsindex < 0 || size_t(vsindex) >= std::max<size_t>(f.regionCounts.size(), 1)) return false;
                    const size_t n = size_t(nv), k = f.regionCounts.empty() ? 0 : size_t(f.regionCounts[size_t(vsindex)]);
                    if (st.size() < n * (k + 1)) return false;
                    st.resize(st.size() - n * k);
                    break;
                }
                case 14:
                    if (f.cff2) return false;
                    width(0);
                    if (st.size() >= 4) return false;
                    close();
                    ended = true;
                    return true;
                case 12: {
                    if (p >= e) return false;
                    const int b1 = f.data[p++];
                    if (auto r = arithmetic(b1, st, transient); r != Arith::NotArithmetic) {
                        if (r == Arith::Fail || st.size() > maxStack) return false;
                        break;
                    }
                    if (b1 == 35 && st.size() >= 13) {
                        curveTo(st[0], st[1], st[2], st[3], st[4], st[5]);
                        curveTo(st[6], st[7], st[8], st[9], st[10], st[11]);
                    } else if (b1 == 34 && st.size() >= 7) {
                        const double y0 = y;
                        curveTo(st[0], 0, st[1], st[2], st[3], 0);
                        curveTo(st[4], 0, st[5], y0 - (y), st[6], 0);
                    } else if (b1 == 36 && st.size() >= 9) {
                        const double y0 = y;
                        curveTo(st[0], st[1], st[2], st[3], st[4], 0);
                        curveTo(st[5], 0, st[6], st[7], st[8], y0 - (y + st[7]));
                    } else if (b1 == 37 && st.size() >= 11) {
                        const double x0 = x, y0 = y;
                        double dx = 0, dy = 0;
                        for (int k = 0; k < 10; k += 2) dx += st[size_t(k)], dy += st[size_t(k + 1)];
                        const bool horizontal = std::abs(dx) > std::abs(dy);
                        curveTo(st[0], st[1], st[2], st[3], st[4], st[5]);
                        const double c1x = x + st[6], c1y = y + st[7], c2x = c1x + st[8], c2y = c1y + st[9];
                        const double endX = horizontal ? x0 + dx + st[10] : x0;
                        const double endY = horizontal ? y0 : y0 + dy + st[10];
                        curveTo(st[6], st[7], st[8], st[9], endX - c2x, endY - c2y);
                    } else {
                        return false;
                    }
                    st.clear();
                    break;
                }
                default:
                    return false;
            }
        }
        return true;
    };
    if (!run(start, start + len, 0)) return false;
    close();
    return true;
}

bool glyphContours(const Font& f, int g, std::vector<GContour>& out, int depth) {
    if (depth > 8 || g < 0 || g >= f.numGlyphs) return false;
    if (f.cff) return cffGlyph(f, g, out);
    const auto* loca = f.table("loca");
    const auto* glyf = f.table("glyf");
    uint32_t a, b;
    if (f.locFormat == 0) a = 2u * f.u16(loca->off + 2 * g), b = 2u * f.u16(loca->off + 2 * (g + 1));
    else a = f.u32(loca->off + 4 * g), b = f.u32(loca->off + 4 * (g + 1));
    if (b <= a) return true;
    const uint32_t p = glyf->off + a;
    if (!f.in(p, b - a)) return false;
    const int nc = f.s16(p);
    if (nc >= 0) {
        std::vector<int> endPts(static_cast<size_t>(nc));
        for (int i = 0; i < nc; ++i) endPts[size_t(i)] = f.u16(p + 10 + 2 * i);
        const int nPts = nc ? endPts.back() + 1 : 0;
        uint32_t q = p + 10 + 2 * nc;
        q += 2 + f.u16(q);
        std::vector<uint8_t> flags;
        while (int(flags.size()) < nPts) {
            if (!f.in(q, 1)) return false;
            const uint8_t fl = f.data[q++];
            flags.push_back(fl);
            if (fl & 8) {
                if (!f.in(q, 1)) return false;
                for (int r = f.data[q++]; r > 0 && int(flags.size()) < nPts; --r) flags.push_back(fl);
            }
        }
        std::vector<GPoint> pts(static_cast<size_t>(nPts));
        int v = 0;
        for (int i = 0; i < nPts; ++i) {
            const uint8_t fl = flags[size_t(i)];
            if (fl & 2) {
                if (!f.in(q, 1)) return false;
                const int d = f.data[q++];
                v += (fl & 16) ? d : -d;
            } else if (!(fl & 16)) {
                v += f.s16(q);
                q += 2;
            }
            pts[size_t(i)].x = v;
            pts[size_t(i)].on = fl & 1;
        }
        v = 0;
        for (int i = 0; i < nPts; ++i) {
            const uint8_t fl = flags[size_t(i)];
            if (fl & 4) {
                if (!f.in(q, 1)) return false;
                const int d = f.data[q++];
                v += (fl & 32) ? d : -d;
            } else if (!(fl & 32)) {
                v += f.s16(q);
                q += 2;
            }
            pts[size_t(i)].y = v;
        }
        int s = 0;
        for (int e : endPts) {
            if (e < s || e >= nPts) return false;
            out.emplace_back(pts.begin() + s, pts.begin() + e + 1);
            s = e + 1;
        }
        return true;
    }
    uint32_t q = p + 10;
    for (;;) {
        const uint16_t fl = f.u16(q), gi = f.u16(q + 2);
        q += 4;
        if (!f.in(q, (fl & 1) ? 4 : 2)) return false;
        double dx, dy;
        const bool xy = fl & 2;
        if (fl & 1) dx = xy ? double(f.s16(q)) : double(f.u16(q)), dy = xy ? double(f.s16(q + 2)) : double(f.u16(q + 2)), q += 4;
        else dx = xy ? double(int8_t(f.data[q])) : double(f.data[q]), dy = xy ? double(int8_t(f.data[q + 1])) : double(f.data[q + 1]), q += 2;
        double m[4] = {1, 0, 0, 1};
        auto f2 = [&](uint32_t o) { return f.s16(o) / 16384.0; };
        if (fl & 8) m[0] = m[3] = f2(q), q += 2;
        else if (fl & 64) m[0] = f2(q), m[3] = f2(q + 2), q += 4;
        else if (fl & 128) m[0] = f2(q), m[1] = f2(q + 2), m[2] = f2(q + 4), m[3] = f2(q + 6), q += 8;
        std::vector<GContour> sub;
        if (!glyphContours(f, gi, sub, depth + 1)) return false;
        for (auto& c : sub)
            for (auto& pt : c) {
                const double x = pt.x, y = pt.y;
                pt.x = m[0] * x + m[2] * y;
                pt.y = m[1] * x + m[3] * y;
            }
        if (!xy) {
            auto nth = [](const std::vector<GContour>& cs, size_t k) -> const GPoint* {
                for (const auto& c : cs) {
                    if (k < c.size()) return &c[k];
                    k -= c.size();
                }
                return nullptr;
            };
            const GPoint* parent = nth(out, size_t(dx));
            const GPoint* child = nth(sub, size_t(dy));
            if (!parent || !child) return false;
            dx = parent->x - child->x;
            dy = parent->y - child->y;
        }
        for (auto& c : sub) {
            for (auto& pt : c) pt.x += dx, pt.y += dy;
            out.push_back(std::move(c));
        }
        if (!(fl & 32)) break;
    }
    return true;
}

struct QSeg {
    bool quad = false;
    Point2 p0, p1, p2;
    bool cubic = false;
    Point2 p3 = Point2::Zero();
    const Point2& end() const { return cubic ? p3 : p2; }
};

std::vector<QSeg> cubicSegments(const GContour& c) {
    std::vector<QSeg> out;
    const size_t n = c.size();
    auto P = [&](size_t i) { return Point2(c[i % n].x, c[i % n].y); };
    Point2 cur = P(0);
    for (size_t i = 1; i <= n;) {
        if (c[i % n].cubic) {
            const Point2 a = P(i), b = P(i + 1), e = P(i + 2);
            QSeg sg;
            sg.cubic = true;
            sg.p0 = cur, sg.p1 = a, sg.p2 = b, sg.p3 = e;
            out.push_back(sg);
            cur = e;
            i += 3;
        } else {
            const Point2 p = P(i);
            if ((p - cur).norm() > 0) out.push_back({false, cur, cur, p});
            cur = p;
            ++i;
        }
    }
    return out;
}

std::vector<QSeg> toSegments(const GContour& c) {
    std::vector<QSeg> out;
    const size_t n = c.size();
    if (n < 2) return out;
    if (std::any_of(c.begin(), c.end(), [](const GPoint& p) { return p.cubic; })) return cubicSegments(c);
    auto P = [&](size_t i) { return Point2(c[i % n].x, c[i % n].y); };
    size_t first = n;
    for (size_t i = 0; i < n; ++i)
        if (c[i].on) {
            first = i;
            break;
        }
    Point2 start;
    size_t i0;
    if (first < n) start = P(first), i0 = first + 1;
    else start = (P(0) + P(1)) / 2, i0 = 1;
    Point2 cur = start;
    std::optional<Point2> ctrl;
    for (size_t k = 0; k < n; ++k) {
        const size_t i = i0 + k;
        const Point2 p = P(i);
        const bool on = c[i % n].on;
        const bool last = k == n - 1;
        if (on) {
            if (ctrl) out.push_back({true, cur, *ctrl, p}), ctrl.reset();
            else if ((p - cur).norm() > 0) out.push_back({false, cur, cur, p});
            cur = p;
        } else {
            if (ctrl) {
                const Point2 mid = (*ctrl + p) / 2;
                out.push_back({true, cur, *ctrl, mid});
                cur = mid;
            }
            ctrl = p;
        }
        if (last) {
            if (ctrl) out.push_back({true, cur, *ctrl, start});
            else if ((start - cur).norm() > 0) out.push_back({false, cur, cur, start});
        }
    }
    return out;
}

Point2 quadAt(const QSeg& s, double t) {
    if (s.cubic) {
        const double u = 1 - t;
        return u * u * u * s.p0 + 3 * u * u * t * s.p1 + 3 * u * t * t * s.p2 + t * t * t * s.p3;
    }
    return (1 - t) * (1 - t) * s.p0 + 2 * (1 - t) * t * s.p1 + t * t * s.p2;
}

double chordDist(const Point2& p, const Point2& a, const Point2& b) {
    const Point2 d = b - a;
    const double l = d.norm();
    if (l <= 0) return (p - a).norm();
    return std::abs(d.x() * (p - a).y() - d.y() * (p - a).x()) / l;
}

bool onChord(const std::vector<Point2>& P) {
    const Point2 a = P.front(), d = P.back() - a;
    const double l2 = d.squaredNorm();
    for (size_t i = 1; i + 1 < P.size(); ++i) {
        const Point2 v = P[i] - a;
        if (d.x() * v.y() - d.y() * v.x() != 0) return false;
        const double t = l2 > 0 ? v.dot(d) / l2 : (v.norm() > 0 ? -1.0 : 0.0);
        if (t < 0 || t > 1) return false;
    }
    return true;
}

double bezierArea2(const std::vector<Point2>& P) {
    const int n = int(P.size()) - 1;
    auto pt = [&](double t, Point2& c, Point2& dc) {
        std::vector<Point2> q(P.begin(), P.end());
        std::vector<Point2> d;
        for (int r = n; r >= 1; --r) {
            if (r == 1) d = {q[0], q[1]};
            for (int i = 0; i < r; ++i) q[size_t(i)] = (1 - t) * q[size_t(i)] + t * q[size_t(i) + 1];
        }
        c = q[0];
        dc = double(n) * (d[1] - d[0]);
    };
    static const double X[3] = {-0.7745966692414834, 0.0, 0.7745966692414834}, W[3] = {5.0 / 9, 8.0 / 9, 5.0 / 9};
    double sum = 0;
    for (int k = 0; k < 3; ++k) {
        Point2 c, dc;
        pt((X[k] + 1) / 2, c, dc);
        sum += W[k] / 2 * (c.x() * dc.y() - c.y() * dc.x());
    }
    return sum;
}

void approx(const QSeg& s, double t0, double t1, const Point2& P0, const Point2& P1, int depth, double tol, std::vector<Curve2>& out) {
    auto line = [&] { out.push_back({Curve2::Kind::Line, P0, P1, Point2::Zero(), {}}); };
    if ((P1 - P0).norm() <= tol || depth >= TEXT_APPROX_DEPTH) return line();
    const double tm = (t0 + t1) / 2;
    const Point2 Pm = quadAt(s, tm);
    const Point2 qa = quadAt(s, (t0 + tm) / 2), qb = quadAt(s, (tm + t1) / 2);
    if (chordDist(Pm, P0, P1) <= tol / 4 && chordDist(qa, P0, P1) <= tol && chordDist(qb, P0, P1) <= tol) return line();
    const Point2 a = P0, b = Pm, c = P1;
    const double d = 2 * (a.x() * (b.y() - c.y()) + b.x() * (c.y() - a.y()) + c.x() * (a.y() - b.y()));
    if (std::abs(d) > 1e-300) {
        const double a2 = a.squaredNorm(), b2 = b.squaredNorm(), c2 = c.squaredNorm();
        const Point2 ctr((a2 * (b.y() - c.y()) + b2 * (c.y() - a.y()) + c2 * (a.y() - b.y())) / d,
                         (a2 * (c.x() - b.x()) + b2 * (a.x() - c.x()) + c2 * (b.x() - a.x())) / d);
        const double r = (a - ctr).norm();
        if (std::abs((qa - ctr).norm() - r) <= tol && std::abs((qb - ctr).norm() - r) <= tol) {
            const Point2 u = Pm - P0, v = P1 - P0;
            const bool ccw = u.x() * v.y() - u.y() * v.x() > 0;
            if (ccw) out.push_back({Curve2::Kind::Arc, P0, P1, ctr, {}});
            else out.push_back({Curve2::Kind::Arc, P1, P0, ctr, {}});
            return;
        }
    }
    approx(s, t0, tm, P0, Pm, depth + 1, tol, out);
    approx(s, tm, t1, Pm, P1, depth + 1, tol, out);
}

std::vector<uint32_t> utf8(const std::string& s) {
    std::vector<uint32_t> out;
    for (size_t i = 0; i < s.size();) {
        const uint8_t c = uint8_t(s[i]);
        int n = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
        if (n < 0 || i + size_t(n) >= s.size() + (n == 0 ? 1 : 0)) {
            out.push_back(0xFFFD);
            ++i;
            continue;
        }
        uint32_t cp = n == 0 ? c : c & (0x3F >> n);
        bool ok = true;
        for (int k = 1; k <= n; ++k) {
            if (i + size_t(k) >= s.size() || (uint8_t(s[i + size_t(k)]) & 0xC0) != 0x80) ok = false;
            else cp = cp << 6 | (uint8_t(s[i + size_t(k)]) & 0x3F);
        }
        out.push_back(ok ? cp : 0xFFFD);
        i += ok ? size_t(n) + 1 : 1;
    }
    return out;
}

}

void setFontDirectories(std::vector<std::string> dirs) {
    std::lock_guard<std::mutex> lk(libMutex());
    dirsRef() = std::move(dirs);
}

std::vector<std::string> fontDirectories() {
    std::lock_guard<std::mutex> lk(libMutex());
    return dirsRef();
}

std::vector<std::string> defaultFontDirectories() { return builtinDirs(); }

void setLicensedFontDirectories(std::vector<std::string> dirs) {
    std::lock_guard<std::mutex> lk(libMutex());
    licensedDirsRef() = std::move(dirs);
}

std::vector<std::string> licensedFontDirectories() {
    std::lock_guard<std::mutex> lk(libMutex());
    return licensedDirsRef();
}

bool isExcludedFont(const std::string& name) {
    for (const auto& x : EXCLUDED_FONTS)
        if (lowerAscii(x) == lowerAscii(name)) return true;
    return false;
}

std::vector<std::string> availableFonts() {
    const auto norm = [](const std::string& d) {
        const auto g = std::filesystem::u8path(d).lexically_normal().generic_u8string();
        std::string r(g.begin(), g.end());
        while (r.size() > 1 && r.back() == '/') r.pop_back();
        return r;
    };
    std::set<std::string> licensed;
    for (const auto& d : licensedFontDirectories()) licensed.insert(norm(d));
    std::set<std::string> names;
    std::set<std::string> decided;
    for (const auto& d : fontDirectories()) {
        std::error_code ec;
        std::vector<std::string> fonts;
        std::set<std::string> files;
        for (const auto& e : std::filesystem::directory_iterator(std::filesystem::u8path(d), ec)) {
            if (!e.is_regular_file()) continue;
            const std::string n = u8str(e.path().filename());
            files.insert(lowerAscii(n));
            if (const std::string ext = lowerAscii(u8str(e.path().extension())); ext == ".ttf" || ext == ".otf") fonts.push_back(n);
        }
        const bool needLicense = licensed.count(norm(d)) > 0;
        std::sort(fonts.begin(), fonts.end());
        for (const auto& n : fonts) {
            if (!decided.insert(lowerAscii(n)).second) continue;
            if (!isExcludedFont(n) && (!needLicense || files.count(lowerAscii(n.substr(0, n.size() - 4)) + ".license.txt")))
                names.insert(n);
        }
    }
    return {names.begin(), names.end()};
}

Result<FontPtr> parseFont(std::vector<uint8_t> bytes, const std::string& name) {
    auto f = std::make_shared<Font>();
    f->name = name;
    f->data = std::move(bytes);
    if (f->data.size() < 12) return unsupported(name, "format");
    const uint32_t sig = f->u32(0);
    const bool otto = sig == 0x4F54544F;
    if (!otto && sig != 0x00010000 && sig != 0x74727565) return unsupported(name, "format");
    const int n = f->u16(4);
    for (int i = 0; i < n; ++i) {
        const uint32_t r = 12 + 16 * uint32_t(i);
        if (!f->in(r, 16)) return unsupported(name, "format");
        std::string tag(reinterpret_cast<const char*>(&f->data[r]), 4);
        const uint32_t off = f->u32(r + 8), len = f->u32(r + 12);
        if (!f->in(off, len)) return unsupported(name, "format");
        f->tables[tag] = {off, len};
    }
    const bool cff = otto || ((f->table("CFF ") || f->table("CFF2")) && !f->table("glyf"));
    if (cff && !(f->table("CFF ") ? parseCff(*f) : f->table("CFF2") && parseCff2(*f))) return unsupported(name, "cff");
    for (const char* t : {"head", "maxp", "hhea", "hmtx", "cmap"})
        if (!f->table(t)) return unsupported(name, std::string("table ") + t);
    if (!cff)
        for (const char* t : {"loca", "glyf"})
            if (!f->table(t)) return unsupported(name, std::string("table ") + t);
    f->unitsPerEm = std::max<int>(1, f->u16(f->table("head")->off + 18));
    f->locFormat = f->s16(f->table("head")->off + 50);
    f->numGlyphs = f->u16(f->table("maxp")->off + 4);
    f->numHMetrics = std::max<int>(1, f->u16(f->table("hhea")->off + 34));
    f->capHeight = 0.7 * f->unitsPerEm;
    if (const auto* os2 = f->table("OS/2"); os2 && os2->len >= 90)
        if (const int ch = f->s16(os2->off + 88); ch > 0) f->capHeight = ch;
    const uint32_t cm = f->table("cmap")->off;
    const int nsub = f->u16(cm + 2);
    const std::pair<int, int> pref[] = {{3, 10}, {0, 4}, {3, 1}, {0, 3}};
    const int prefFmt[] = {12, 12, 4, 4};
    for (int k = 0; k < 4 && !f->cmapOff; ++k)
        for (int i = 0; i < nsub; ++i) {
            const uint32_t r = cm + 4 + 8 * uint32_t(i);
            if (f->u16(r) != pref[k].first || f->u16(r + 2) != pref[k].second) continue;
            const uint32_t o = cm + f->u32(r + 4);
            if (f->u16(o) != prefFmt[k]) continue;
            f->cmapOff = o;
            f->cmapFormat = prefFmt[k];
            break;
        }
    if (!f->cmapOff) return unsupported(name, "table cmap");
    parseKerning(*f);
    parseLigatures(*f);
    return FontPtr(f);
}

Result<FontPtr> loadFont(const std::string& name) {
    std::filesystem::path found;
    for (const auto& d : fontDirectories()) {
        const auto dir = std::filesystem::u8path(d);
        std::error_code ec;
        if (std::filesystem::is_regular_file(dir / std::filesystem::u8path(name), ec)) {
            found = dir / std::filesystem::u8path(name);
            break;
        }
        std::string best;
        for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
            if (!e.is_regular_file()) continue;
            const std::string file = u8str(e.path().filename());
            if (lowerAscii(file) == lowerAscii(name) && (best.empty() || file < best)) best = file, found = e.path();
        }
        if (!found.empty()) break;
    }
    if (found.empty()) return Error("FONT_NOT_FOUND").with("font", name);
    const std::string key = u8str(found);
    {
        std::lock_guard<std::mutex> lk(libMutex());
        if (auto it = cacheRef().find(key); it != cacheRef().end()) return it->second;
    }
    std::ifstream in(found, std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto f = parseFont(std::move(bytes), name);
    if (!f) return f.error();
    std::lock_guard<std::mutex> lk(libMutex());
    cacheRef()[key] = *f;
    return *f;
}

namespace {
std::vector<uint32_t> glyphSubstitutes(uint32_t cp) {
    switch (cp) {
        case 0x00D8: return {0x2300, 0x2205};
        case 0x2300: return {0x00D8, 0x2205};
        case 0x2205: return {0x2300, 0x00D8};
        default: return {};
    }
}

int usableGlyph(const Font& f, uint32_t cp, std::vector<GContour>& contours) {
    std::vector<uint32_t> tries{cp};
    for (uint32_t x : glyphSubstitutes(cp)) tries.push_back(x);
    for (uint32_t c : tries) {
        contours.clear();
        const int g = glyphOf(f, c);
        if (g != 0 && glyphContours(f, g, contours, 0)) return g;
    }
    contours.clear();
    return 0;
}
}

namespace {

void embolden(std::vector<GContour>& contours, double d) {
    double area = 0;
    for (const auto& c : contours)
        for (size_t i = 0; i < c.size(); ++i) {
            const GPoint& a = c[i];
            const GPoint& b = c[(i + 1) % c.size()];
            area += a.x * b.y - b.x * a.y;
        }
    const double side = area < 0 ? 1.0 : -1.0;
    for (auto& c : contours) {
        const size_t n = c.size();
        if (n < 3) continue;
        std::vector<GPoint> out = c;
        auto P = [&](size_t i) { return Point2(c[i % n].x, c[i % n].y); };
        for (size_t i = 0; i < n; ++i) {
            const Point2 p = P(i);
            Point2 prev = p, next = p;
            for (size_t k = 1; k < n && (prev - p).norm() == 0; ++k) prev = P(i + n - k);
            for (size_t k = 1; k < n && (next - p).norm() == 0; ++k) next = P(i + k);
            const Point2 e1 = p - prev, e2 = next - p;
            if (e1.norm() == 0 || e2.norm() == 0) continue;
            const Point2 u1 = e1.normalized(), u2 = e2.normalized();
            const Point2 n1 = side * Point2(-u1.y(), u1.x()), n2 = side * Point2(-u2.y(), u2.x());
            const double den = 1 + n1.dot(n2);
            Point2 shift = den < 1e-6 ? Point2(d * n1) : Point2(d * (n1 + n2) / den);
            if (shift.norm() > TEXT_BOLD_MAX_MITER * d) shift = shift.normalized() * (TEXT_BOLD_MAX_MITER * d);
            out[i].x += shift.x(), out[i].y += shift.y();
        }
        c = std::move(out);
    }
}

}

std::vector<FontPtr> fallbackFonts(int version) {
    if (version <= 0) return {};
    const size_t v = std::min(size_t(version), TEXT_FALLBACK_CHAINS.size() - 1);
    static std::mutex m;
    static std::map<size_t, std::pair<std::vector<std::string>, std::vector<FontPtr>>> last;
    const auto dirs = fontDirectories();
    {
        std::lock_guard<std::mutex> lk(m);
        if (auto it = last.find(v); it != last.end() && it->second.first == dirs) return it->second.second;
    }
    std::vector<FontPtr> out;
    for (const auto& n : TEXT_FALLBACK_CHAINS[v])
        if (auto f = loadFont(n)) out.push_back(*f);
    std::lock_guard<std::mutex> lk(m);
    last[v] = {dirs, out};
    return out;
}

namespace {

std::vector<Contour> unionOverlaps(std::vector<Contour> contours, const std::vector<int>& groupOf) {
    std::vector<int> order;
    std::map<int, std::vector<Contour>> byGroup;
    for (size_t i = 0; i < contours.size(); ++i) {
        if (!byGroup.count(groupOf[i])) order.push_back(groupOf[i]);
        byGroup[groupOf[i]].push_back(std::move(contours[i]));
    }
    std::set<int> united;
    for (int g : order) {
        auto& cs = byGroup[g];
        if (cs.empty() || !contoursIntersect(cs)) continue;
        auto u = unionNonzero(cs);
        if (!u) continue;
        cs = std::move(*u);
        united.insert(g);
    }
    std::map<int, std::array<double, 4>> boxes;
    for (int g : order) {
        std::array<double, 4> b{1e300, 1e300, -1e300, -1e300};
        auto add = [&](const Point2& p, double r) {
            b[0] = std::min(b[0], p.x() - r), b[1] = std::min(b[1], p.y() - r), b[2] = std::max(b[2], p.x() + r), b[3] = std::max(b[3], p.y() + r);
        };
        for (const auto& c : byGroup[g])
            for (const auto& k : c) {
                add(k.a, 0), add(k.b, 0);
                for (const auto& p : k.poles) add(p, 0);
                if (k.kind == Curve2::Kind::Arc) add(k.center, (k.a - k.center).norm());
            }
        boxes[g] = b;
    }
    auto apart = [&](int x, int y) {
        const auto &a = boxes[x], &b = boxes[y];
        return a[2] < b[0] || b[2] < a[0] || a[3] < b[1] || b[3] < a[1];
    };
    std::map<int, int> parent;
    for (int g : order) parent[g] = g;
    std::function<int(int)> root = [&](int g) { return parent[g] == g ? g : parent[g] = root(parent[g]); };
    for (size_t i = 0; i < order.size(); ++i)
        for (size_t j = i + 1; j < order.size(); ++j)
            if (!apart(order[i], order[j]) && root(order[i]) != root(order[j]) && contoursIntersect(byGroup[order[i]], byGroup[order[j]]))
                parent[root(order[j])] = root(order[i]);
    std::map<int, std::vector<int>> members;
    for (int g : order) members[root(g)].push_back(g);
    std::vector<Contour> out;
    std::set<int> done;
    for (int g : order) {
        const int r = root(g);
        if (done.count(r)) continue;
        done.insert(r);
        const auto& ms = members[r];
        if (ms.size() == 1) {
            for (auto& c : byGroup[g]) out.push_back(std::move(c));
            continue;
        }
        std::vector<Contour> all;
        for (int m : ms) {
            const bool flip = !united.count(m) && signedArea(byGroup[m]) < 0;
            for (const auto& c : byGroup[m]) all.push_back(flip ? reversed(c) : c);
        }
        if (auto u = unionNonzero(all)) {
            for (auto& c : *u) out.push_back(std::move(c));
        } else {
            for (int m : ms)
                for (auto& c : byGroup[m]) out.push_back(std::move(c));
        }
    }
    return out;
}

}

namespace {

Layout layoutWith(const Font& f, const std::string& text, double height, const std::function<Point2(const Point2&, double)>& placeAt,
                  bool perGlyph, const std::vector<StyleSpan>& spans, const std::vector<FontPtr>& fallbacks, const LayoutOptions& options) {
    Layout out;
    const double s = height / f.capHeight;
    double lineShift = 0;
    std::vector<double> groupX;
    int currentGroup = 0;
    auto place = [&](const Point2& p) { return placeAt(p, groupX[size_t(currentGroup)] + lineShift); };
    const double tol = std::max(TEXT_CURVE_TOL_REL * height, TEXT_CURVE_TOL_MIN);
    const double cap = f.capHeight;
    double pen = 0, baseline = 0;
    std::set<uint32_t> warned;
    std::vector<std::pair<double, double>> under;
    double lowest = 0;
    std::vector<int> groupOf;
    auto addContour = [&](const GContour& c, int group) {
        currentGroup = group;
        const auto segs = toSegments(c);
        if (segs.size() < 2) return;
        std::vector<Curve2> cur;
        for (const auto& sg : segs) {
            const Point2 a = place(sg.p0), b = place(sg.end());
            if (!sg.quad && !sg.cubic) {
                if ((b - a).norm() > 0) cur.push_back({Curve2::Kind::Line, a, b, Point2::Zero(), {}});
                continue;
            }
            QSeg w{true, a, place(sg.p1), sg.cubic ? place(sg.p2) : b};
            if (sg.cubic) w.quad = false, w.cubic = true, w.p3 = b;
            if (options.exactCurves) {
                std::vector<Point2> raw{sg.p0, sg.p1};
                if (sg.cubic) raw.push_back(sg.p2);
                raw.push_back(sg.end());
                std::vector<Point2> poles{a, w.p1};
                if (sg.cubic) poles.push_back(w.p2);
                poles.push_back(b);
                if (onChord(raw)) {
                    if ((b - a).norm() > 0) cur.push_back({Curve2::Kind::Line, a, b, Point2::Zero(), {}});
                } else {
                    cur.push_back({Curve2::Kind::Bezier, a, b, Point2::Zero(), std::move(poles)});
                }
                continue;
            }
            approx(w, 0, 1, a, b, 0, tol, cur);
        }
        double area = 0;
        for (const auto& k : cur) area += k.kind == Curve2::Kind::Bezier ? bezierArea2(k.poles) : k.a.x() * k.b.y() - k.b.x() * k.a.y();
        if (cur.size() >= 2 && std::abs(area) > 0) out.contours.push_back(std::move(cur)), groupOf.push_back(group);
    };
    std::vector<GContour> line;
    std::vector<int> lineGroup;
    int groups = 0;
    struct Pending {
        PlacedGlyph g;
        double pen = 0, advance = 0, em = 0;
    };
    std::vector<Pending> lineGlyphs;
    std::vector<double> linePens;
    int lineNo = 0;
    auto finishLine = [&] {
        const double top = std::min(-TEXT_UNDERLINE_TOP * cap, lowest - TEXT_UNDERLINE_GAP * cap);
        const double bottom = top - TEXT_UNDERLINE_THICKNESS * cap;
        for (const auto& [u0, u1] : under) {
            if (!(u1 > u0)) continue;
            std::vector<double> cuts{u0};
            if (perGlyph)
                for (double x : linePens)
                    if (x > u0 && x < u1) cuts.push_back(x);
            cuts.push_back(u1);
            std::sort(cuts.begin(), cuts.end());
            for (size_t k = 0; k + 1 < cuts.size(); ++k) {
                const double x0 = cuts[k], x1 = cuts[k + 1];
                if (!(x1 > x0)) continue;
                line.push_back({{x0, baseline + bottom, true}, {x1, baseline + bottom, true}, {x1, baseline + top, true}, {x0, baseline + top, true}});
                lineGroup.push_back(groups++);
                groupX.push_back(x0);
            }
        }
        const double shift = options.align == TextAlign::Right ? -pen : options.align == TextAlign::Center ? -pen / 2 : 0.0;
        lineShift = shift;
        for (size_t i = 0; i < line.size(); ++i) {
            if (shift != 0)
                for (auto& p : line[i]) p.x += shift;
            addContour(line[i], lineGroup[i]);
        }
        for (auto& pg : lineGlyphs) {
            pg.g.origin = placeAt(Point2(pg.pen + shift, baseline), pg.pen + shift);
            pg.g.advance = s * pg.advance;
            pg.g.em = s * pg.em;
            out.glyphs.push_back(pg.g);
        }
        lineGlyphs.clear();
        linePens.clear();
        line.clear();
        lineGroup.clear();
        under.clear();
        lowest = 0;
    };
    bool underRun = false;
    auto placeGlyph = [&](std::vector<GContour>& contours, const StyleSpan& synth, double advance, uint32_t cp, int fontIndex, int glyph,
                          double em) {
        const double grow = synth.bold ? TEXT_BOLD_SHIFT * cap : 0;
        if (synth.bold) embolden(contours, grow);
        const int group = groups++;
        groupX.push_back(pen);
        linePens.push_back(pen);
        for (auto& c : contours) {
            for (auto& p : c) {
                if (synth.italic) p.x += TEXT_ITALIC_SLANT * p.y;
                p.x += pen + grow;
                lowest = std::min(lowest, p.y);
                p.y += baseline;
            }
            line.push_back(std::move(c));
            lineGroup.push_back(group);
        }
        const double adv = advance + 2 * grow;
        if (glyph != 0) lineGlyphs.push_back({PlacedGlyph{fontIndex, glyph, cp, lineNo, Point2::Zero(), 0, 0}, pen, adv, em});
        if (synth.underline) {
            if (!under.empty() && (underRun || under.back().second == pen)) under.back().second = pen + adv;
            else under.emplace_back(pen, pen + adv);
        }
        underRun = synth.underline;
        pen += adv;
    };
    int prevGlyph = 0;
    const std::vector<uint32_t> cps = utf8(text);
    auto styleAt = [&](int at) {
        StyleSpan st;
        for (const auto& sp : spans)
            if (at >= sp.from && at < sp.to) st.bold |= sp.bold, st.italic |= sp.italic, st.underline |= sp.underline;
        return st;
    };
    for (size_t ci = 0; ci < cps.size(); ++ci) {
        const uint32_t cp = cps[ci];
        const int at = int(ci);
        if (cp == '\n') {
            finishLine();
            prevGlyph = 0;
            underRun = false;
            pen = 0;
            baseline -= TEXT_LINE_SPACING * cap;
            ++lineNo;
            continue;
        }
        const StyleSpan st = styleAt(at);
        std::vector<GContour> contours;
        if (options.styleFiles && (st.bold || st.italic)) {
            FontPtr sf = styleFont(f, st.bold, st.italic);
            if (!sf && st.bold && st.italic) sf = styleFont(f, true, false);
            if (!sf && st.bold && st.italic) sf = styleFont(f, false, true);
            if (sf) {
                std::vector<GContour> sc;
                if (const int sg = usableGlyph(*sf, cp, sc); sg != 0) {
                    const FileStyle fs = fileStyle(*sf);
                    const double m = cap / sf->capHeight;
                    for (auto& c : sc)
                        for (auto& p : c) p.x *= m, p.y *= m;
                    StyleSpan rest = st;
                    rest.bold = st.bold && !fs.bold;
                    rest.italic = st.italic && !fs.italic;
                    std::vector<GContour> unused;
                    placeGlyph(sc, rest, advanceOf(*sf, sg) * m, cp, 0, usableGlyph(f, cp, unused), f.unitsPerEm);
                    prevGlyph = 0;
                    continue;
                }
            }
        }
        int g = usableGlyph(f, cp, contours);
        double advance = g != 0 ? double(advanceOf(f, g)) : 0;
        const bool own = g != 0;
        if (own && options.ligatures && !f.ligatureSubtables.empty() && !(options.styleFiles && (st.bold || st.italic))) {
            std::vector<int> run{g};
            std::vector<GContour> unused;
            for (size_t j = ci + 1; j < cps.size() && run.size() < 16 && cps[j] != '\n' && styleAt(int(j)) == st; ++j) {
                const int gj = usableGlyph(f, cps[j], unused);
                if (gj == 0) break;
                run.push_back(gj);
            }
            if (const auto [lg, n] = ligatureAt(f, run); lg != 0) {
                std::vector<GContour> lc;
                if (glyphContours(f, lg, lc, 0)) {
                    g = lg;
                    contours = std::move(lc);
                    advance = double(advanceOf(f, g));
                    ci += size_t(n - 1);
                }
            }
        }
        if (own && options.kerning && prevGlyph != 0) pen += kernPair(f, prevGlyph, g);
        prevGlyph = own ? g : 0;
        int fontIndex = 0;
        double em = f.unitsPerEm;
        for (size_t k = 0; g == 0 && k < fallbacks.size(); ++k) {
            if (!fallbacks[k]) continue;
            const Font& fb = *fallbacks[k];
            g = usableGlyph(fb, cp, contours);
            if (g == 0) continue;
            const double m = cap / fb.capHeight;
            for (auto& c : contours)
                for (auto& p : c) p.x *= m, p.y *= m;
            advance = advanceOf(fb, g) * m;
            fontIndex = int(k) + 1;
            em = fb.unitsPerEm * m;
        }
        if (g == 0) {
            if (warned.insert(cp).second) out.warnings.push_back(Error("FONT_MISSING_GLYPH").with("char", utf8Of(cp)));
            prevGlyph = 0;
            continue;
        }
        placeGlyph(contours, st, advance, cp, fontIndex, g, em);
    }
    finishLine();
    out.contours = unionOverlaps(std::move(out.contours), groupOf);
    return out;
}

}

Layout layoutText(const Font& f, const std::string& text, double height, const Point2& anchor, double angle,
                  const std::vector<StyleSpan>& spans, const std::vector<FontPtr>& fallbacks, const LayoutOptions& options) {
    const double s = height / f.capHeight;
    const double ca = std::cos(angle), sa = std::sin(angle);
    auto place = [&](const Point2& p, double) {
        return Point2(anchor.x() + s * (ca * p.x() - sa * p.y()), anchor.y() + s * (sa * p.x() + ca * p.y()));
    };
    return layoutWith(f, text, height, place, false, spans, fallbacks, options);
}

Layout layoutTextOnPath(const Font& f, const std::string& text, double height, const TextPath& path, const std::vector<StyleSpan>& spans,
                        const std::vector<FontPtr>& fallbacks, const LayoutOptions& options) {
    if (!(path.length > 0) || !path.at) return {};
    const double s = height / f.capHeight;
    auto frame = [&](double u) {
        if (path.closed) {
            u = std::fmod(u, path.length);
            if (u < 0) u += path.length;
            return path.at(u);
        }
        if (u < 0) {
            PathPoint p = path.at(0);
            p.point += u * p.tangent;
            return p;
        }
        if (u > path.length) {
            PathPoint p = path.at(path.length);
            p.point += (u - path.length) * p.tangent;
            return p;
        }
        return path.at(u);
    };
    auto place = [&](const Point2& p, double ox) {
        const PathPoint q = frame(path.start + s * ox);
        const Point2 n(-q.tangent.y(), q.tangent.x());
        return Point2(q.point + s * ((p.x() - ox) * q.tangent + p.y() * n));
    };
    return layoutWith(f, text, height, place, true, spans, fallbacks, options);
}

std::optional<double> advanceWidth(const Font& f, uint32_t codepoint) {
    std::vector<GContour> contours;
    const int g = usableGlyph(f, codepoint, contours);
    if (g == 0) return std::nullopt;
    return double(advanceOf(f, g));
}

double kerning(const Font& f, uint32_t left, uint32_t right) {
    std::vector<GContour> a, b;
    const int gl = usableGlyph(f, left, a), gr = usableGlyph(f, right, b);
    return gl && gr ? kernPair(f, gl, gr) : 0.0;
}

bool isCff(const Font& f) { return f.cff; }

bool cffCidKeyed(const Font& f) { return f.cff && f.ros; }

int cffCid(const Font& f, int glyph) {
    if (!f.charset || glyph <= 0 || glyph >= f.numGlyphs) return glyph;
    const uint32_t o = f.charset;
    const int fmt = f.data[o];
    if (fmt == 0) {
        const uint32_t at = o + 1 + 2 * uint32_t(glyph - 1);
        return f.in(at, 2) ? f.u16(at) : glyph;
    }
    if (fmt == 1 || fmt == 2) {
        const uint32_t rec = fmt == 1 ? 3 : 4;
        int g = 1;
        for (uint32_t r = o + 1; f.in(r, rec) && g < f.numGlyphs; r += rec) {
            const int first = f.u16(r), left = fmt == 1 ? f.data[r + 2] : f.u16(r + 2);
            if (glyph <= g + left) return first + (glyph - g);
            g += left + 1;
        }
    }
    return glyph;
}

int unitsPerEm(const Font& f) { return f.unitsPerEm; }

const std::vector<uint8_t>& fontBytes(const Font& f) { return f.data; }
const std::string& fontFileName(const Font& f) { return f.name; }

bool embeddingAllowed(const Font& f) {
    const auto* os2 = f.table("OS/2");
    if (!os2 || os2->len < 10) return true;
    const uint16_t t = f.u16(os2->off + 8);
    if (t & 0x0200) return false;
    return !((t & 0x000F) == 0x0002);
}

int glyphCount(const Font& f) { return f.numGlyphs; }

FontMetrics fontMetrics(const Font& f) {
    FontMetrics m;
    if (const auto* h = f.table("head"); h && h->len >= 44)
        m.xMin = f.s16(h->off + 36), m.yMin = f.s16(h->off + 38), m.xMax = f.s16(h->off + 40), m.yMax = f.s16(h->off + 42);
    if (const auto* h = f.table("hhea"); h && h->len >= 8) m.ascent = f.s16(h->off + 4), m.descent = f.s16(h->off + 6);
    return m;
}

int glyphAdvance(const Font& f, int glyph) { return glyph >= 0 && glyph < f.numGlyphs ? advanceOf(f, glyph) : 0; }
double capHeight(const Font& f) { return f.capHeight; }

namespace {
std::string firstPresent(const std::vector<std::string>& names, const std::vector<std::string>& wanted) {
    for (const auto& n : wanted)
        for (const auto& x : names)
            if (lowerAscii(x) == lowerAscii(n)) return x;
    return {};
}
}

void setPreferredFont(std::string name) {
    std::lock_guard<std::mutex> lk(libMutex());
    preferredRef() = std::move(name);
}

std::string preferredFont() {
    std::lock_guard<std::mutex> lk(libMutex());
    return preferredRef();
}

std::string builtinDefaultFont() {
    const auto names = availableFonts();
    if (auto n = firstPresent(names, TEXT_DEFAULT_FONTS); !n.empty()) return n;
    return names.empty() ? std::string() : names.front();
}

std::string defaultFont() {
    if (const std::string p = preferredFont(); !p.empty())
        if (auto n = firstPresent(availableFonts(), {p}); !n.empty()) return n;
    return builtinDefaultFont();
}

const std::vector<std::string>& drawingDefaultFonts(DrawingStandard s) {
    return s == DrawingStandard::Iso ? DRAWING_DEFAULT_FONTS_ISO : DRAWING_DEFAULT_FONTS_GOST;
}

std::string defaultDrawingFont(DrawingStandard s) {
    const auto names = availableFonts();
    if (auto n = firstPresent(names, drawingDefaultFonts(s)); !n.empty()) return n;
    return names.empty() ? std::string() : names.front();
}

namespace {
std::string nameRecord(const Font& f, int wanted) {
    const auto* t = f.table("name");
    if (!t) return {};
    const uint32_t base = t->off;
    const uint64_t tableEnd = uint64_t(base) + t->len;
    const int count = f.u16(base + 2);
    const uint32_t strings = base + f.u16(base + 4);
    std::string mac;
    for (int i = 0; i < count; ++i) {
        const uint32_t r = base + 6 + 12 * uint32_t(i);
        const int platform = f.u16(r), encoding = f.u16(r + 2), nameId = f.u16(r + 6);
        const uint32_t len = f.u16(r + 8), off = strings + f.u16(r + 10);
        if (nameId != wanted || !f.in(off, len) || uint64_t(r) + 12 > tableEnd || uint64_t(off) + len > tableEnd) continue;
        if ((platform == 3 && (encoding == 1 || encoding == 10)) || platform == 0) {
            std::string out;
            for (uint32_t k = 0; k + 1 < len; k += 2) {
                uint32_t c = f.u16(off + k);
                if (c >= 0xD800 && c < 0xDC00 && k + 3 < len) {
                    const uint32_t lo = f.u16(off + k + 2);
                    c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
                    k += 2;
                }
                appendUtf8(out, c);
            }
            return out;
        }
        if (platform == 1 && mac.empty())
            for (uint32_t k = 0; k < len; ++k)
                if (f.data[off + k] < 0x80) mac += char(f.data[off + k]);
    }
    return mac;
}
}

std::string familyName(const Font& f) { return nameRecord(f, 1); }

FileStyle fileStyle(const Font& f) {
    if (const auto* os2 = f.table("OS/2"); os2 && os2->len >= 64) {
        const int sel = f.u16(os2->off + 62);
        return {(sel & 0x20) != 0, (sel & 0x01) != 0};
    }
    const std::string sub = lowerAscii(nameRecord(f, 2));
    return {sub.find("bold") != std::string::npos, sub.find("italic") != std::string::npos || sub.find("oblique") != std::string::npos};
}

FontPtr styleFont(const Font& f, bool bold, bool italic) {
    static std::mutex m;
    static std::vector<std::string> cachedDirs;
    static std::map<std::tuple<std::string, bool, bool>, FontPtr> cache;
    const auto dirs = fontDirectories();
    const auto key = std::make_tuple(lowerAscii(f.name), bold, italic);
    {
        std::lock_guard<std::mutex> lk(m);
        if (cachedDirs != dirs) cache.clear(), cachedDirs = dirs;
        if (auto it = cache.find(key); it != cache.end()) return it->second;
    }
    FontPtr out;
    const std::string family = familyName(f);
    std::set<std::string> seen;
    for (size_t di = 0; !family.empty() && !out && di < dirs.size(); ++di) {
        std::error_code ec;
        std::vector<std::string> names;
        for (const auto& e : std::filesystem::directory_iterator(construe::u8path(dirs[di]), ec)) {
            if (!e.is_regular_file()) continue;
            const std::string ext = lowerAscii(u8str(e.path().extension()));
            if (ext == ".ttf" || ext == ".otf") names.push_back(u8str(e.path().filename()));
        }
        std::sort(names.begin(), names.end());
        for (const auto& n : names) {
            if (!seen.insert(lowerAscii(n)).second || lowerAscii(n) == lowerAscii(f.name)) continue;
            auto g = loadFont(n);
            if (!g || familyName(**g) != family || !(fileStyle(**g) == FileStyle{bold, italic})) continue;
            out = *g;
            break;
        }
    }
    std::lock_guard<std::mutex> lk(m);
    if (cachedDirs == dirs) cache[key] = out;
    return out;
}

int textFallbackVersion() { return TEXT_FALLBACK_VERSION; }

const std::vector<std::string>& textFallbackFonts() { return TEXT_FALLBACK_CHAINS[TEXT_FALLBACK_VERSION]; }

}
