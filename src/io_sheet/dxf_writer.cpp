// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "io_sheet/dxf_writer.h"

#include "base_geom/geom2.h"
#include "base_util/number_format.h"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <utility>

namespace construe::exchange::dxf {

namespace {
}

std::string num(double x, int digits) { return fixedTrimmed(x, digits); }

std::string degrees(double rad) {
    double d = std::fmod(rad * RAD_TO_DEG, 360.0);
    if (d < 0) d += 360.0;
    std::string s = num(d);
    return s == "360" ? "0" : s;
}

double sweep(double a0, double a1) { return geom2::ccwSweepPositive(a0, a1); }

void Writer::pair(int code, std::string_view v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%3d\r\n", code);
    s_ += buf;
    s_ += v;
    s_ += "\r\n";
}

void Writer::point(int code, const Point2& p, bool z) {
    number(code, p.x());
    number(code + 10, p.y());
    if (z) number(code + 20, 0);
}

std::string Writer::handle(int code) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%X", next_++);
    pair(code, buf);
    return buf;
}

namespace {
constexpr const char* MODEL_LAYOUT_TOKEN = "\x01M";
constexpr const char* PAPER_LAYOUT_TOKEN = "\x01P";
}

File::File(double width, double height, const Tables& tables, const PaperSpace* paper)
    : paper_(paper != nullptr), width_(width), height_(height), layoutName_(paper ? paper->layoutName : std::string()) {
    Writer& w = w_;
    const double W = width, H = height;
    w.pair(0, "SECTION");
    w.pair(2, "CLASSES");
    w.pair(0, "ENDSEC");

    w.pair(0, "SECTION");
    w.pair(2, "TABLES");
    auto table = [&](const char* name, int count, bool dimstyle = false) {
        w.pair(0, "TABLE");
        w.pair(2, name);
        const std::string h = w.handle();
        w.pair(330, "0");
        w.pair(100, "AcDbSymbolTable");
        w.integer(70, count);
        if (dimstyle) {
            w.pair(100, "AcDbDimStyleTable");
            w.integer(71, 0);
        }
        return h;
    };
    auto record = [&](const char* type, const std::string& owner, const char* subclass, const std::string& name, bool flags = true,
                      int handleCode = 5) {
        w.pair(0, type);
        w.handle(handleCode);
        w.pair(330, owner);
        w.pair(100, "AcDbSymbolTableRecord");
        w.pair(100, subclass);
        w.pair(2, name);
        if (flags) w.integer(70, 0);
    };
    {
        const std::string t = table("VPORT", 1);
        record("VPORT", t, "AcDbViewportTableRecord", "*ACTIVE");
        w.point(10, Point2(0, 0), false);
        w.point(11, Point2(1, 1), false);
        w.point(12, Point2(W / 2, H / 2), false);
        w.point(13, Point2(0, 0), false);
        w.point(14, Point2(10, 10), false);
        w.point(15, Point2(10, 10), false);
        w.number(16, 0), w.number(26, 0), w.number(36, 1);
        w.number(17, 0), w.number(27, 0), w.number(37, 0);
        w.number(40, 1.05 * H);
        w.number(41, H > 0 ? W / H : 1);
        w.number(42, 50), w.number(43, 0), w.number(44, 0), w.number(50, 0), w.number(51, 0);
        for (const auto& [code, v] : std::array<std::pair<int, int>, 8>{{{71, 0}, {72, 100}, {73, 1}, {74, 3}, {75, 0}, {76, 0}, {77, 0}, {78, 0}}})
            w.integer(code, v);
        w.pair(0, "ENDTAB");
    }
    {
        const std::string t = table("LTYPE", int(3 + tables.linetypes.size()));
        auto ltype = [&](const std::string& name, const std::string& descr, const std::vector<double>& dash) {
            record("LTYPE", t, "AcDbLinetypeTableRecord", name);
            w.pair(3, descr);
            w.integer(72, 65);
            w.integer(73, int(dash.size()));
            double total = 0;
            for (double d : dash) total += d;
            w.number(40, total);
            for (size_t i = 0; i < dash.size(); ++i) {
                w.number(49, i % 2 ? -dash[i] : dash[i]);
                w.integer(74, 0);
            }
        };
        ltype("ByBlock", "", {});
        ltype("ByLayer", "", {});
        ltype("Continuous", "Solid line", {});
        for (const auto& lt : tables.linetypes) ltype(lt.name, lt.description, lt.dash);
        w.pair(0, "ENDTAB");
    }
    {
        const std::string t = table("LAYER", int(1 + tables.layers.size()));
        auto layer = [&](const Layer& l) {
            record("LAYER", t, "AcDbLayerTableRecord", l.name);
            w.integer(62, l.off ? -l.color : l.color);
            w.pair(6, l.linetype);
            if (l.off) w.integer(290, 0);
            w.integer(370, -3);
        };
        layer(Layer{"0"});
        for (const auto& l : tables.layers) layer(l);
        w.pair(0, "ENDTAB");
    }
    {
        const std::string t = table("STYLE", int(1 + tables.styles.size()));
        auto style = [&](const std::string& name, const std::string& file) {
            record("STYLE", t, "AcDbTextStyleTableRecord", name);
            w.number(40, 0);
            w.number(41, 1);
            w.number(50, 0);
            w.integer(71, 0);
            w.number(42, 2.5);
            w.pair(3, file);
            w.pair(4, "");
        };
        style("Standard", "txt");
        for (const auto& st : tables.styles) style(st.name, st.file);
        w.pair(0, "ENDTAB");
    }
    table("VIEW", 0);
    w.pair(0, "ENDTAB");
    table("UCS", 0);
    w.pair(0, "ENDTAB");
    {
        const std::string t = table("APPID", 1);
        record("APPID", t, "AcDbRegAppTableRecord", "ACAD");
        w.pair(0, "ENDTAB");
    }
    {
        const std::string t = table("DIMSTYLE", 1, true);
        record("DIMSTYLE", t, "AcDbDimStyleTableRecord", "Standard", true, 105);
        w.pair(0, "ENDTAB");
    }
    std::string paperSpace, block;
    const bool withBlock = paper && !paper->blockName.empty();
    {
        const std::string t = table("BLOCK_RECORD", 2 + (withBlock ? 1 : 0));
        auto br = [&](const std::string& name, const char* layout) {
            w.pair(0, "BLOCK_RECORD");
            const std::string h = w.handle();
            w.pair(330, t);
            w.pair(100, "AcDbSymbolTableRecord");
            w.pair(100, "AcDbBlockTableRecord");
            w.pair(2, name);
            if (layout) w.pair(340, layout);
            return h;
        };
        modelSpace_ = br("*Model_Space", paper ? MODEL_LAYOUT_TOKEN : nullptr);
        paperSpace = br("*Paper_Space", paper ? PAPER_LAYOUT_TOKEN : nullptr);
        if (withBlock) block = br(paper->blockName, nullptr);
        w.pair(0, "ENDTAB");
    }
    paperSpace_ = paperSpace;
    w.pair(0, "ENDSEC");

    w.pair(0, "SECTION");
    w.pair(2, "BLOCKS");
    std::vector<std::pair<std::string, std::string>> blocks = {{"*Model_Space", modelSpace_}, {"*Paper_Space", paperSpace}};
    if (withBlock) blocks.emplace_back(paper->blockName, block);
    for (const auto& [name, rec] : blocks) {
        const bool ps = paper_ && name == "*Paper_Space";
        w.pair(0, "BLOCK");
        w.handle();
        w.pair(330, rec);
        w.pair(100, "AcDbEntity");
        if (ps) w.integer(67, 1);
        w.pair(8, "0");
        w.pair(100, "AcDbBlockBegin");
        w.pair(2, name);
        w.integer(70, 0);
        w.point(10, Point2(0, 0));
        w.pair(3, name);
        w.pair(1, "");
        if (withBlock && rec == block && paper->writeBlock) {
            owner_ = block;
            inBlock_ = true;
            paper->writeBlock(*this);
            inBlock_ = false;
        }
        w.pair(0, "ENDBLK");
        w.handle();
        w.pair(330, rec);
        w.pair(100, "AcDbEntity");
        if (ps) w.integer(67, 1);
        w.pair(8, "0");
        w.pair(100, "AcDbBlockEnd");
    }
    w.pair(0, "ENDSEC");

    w.pair(0, "SECTION");
    w.pair(2, "ENTITIES");
    owner_ = paper_ ? paperSpace_ : modelSpace_;
    if (paper_) mainViewport();
}

void File::entity(const char* type, const std::string& layer) {
    w_.pair(0, type);
    w_.handle();
    w_.pair(330, owner_);
    w_.pair(100, "AcDbEntity");
    if (paper_ && !inBlock_) w_.integer(67, 1);
    w_.pair(8, layer);
}

void File::mainViewport() {
    Writer& w = w_;
    const double W = width_, H = height_;
    w.pair(0, "VIEWPORT");
    viewport_ = w.handle();
    w.pair(330, paperSpace_);
    w.pair(100, "AcDbEntity");
    w.integer(67, 1);
    w.pair(8, "0");
    w.pair(100, "AcDbViewport");
    w.point(10, Point2(W / 2, H / 2));
    w.number(40, W);
    w.number(41, H);
    w.integer(68, 1);
    w.integer(69, 1);
    w.point(12, Point2(W / 2, H / 2), false);
    w.point(13, Point2(0, 0), false);
    w.point(14, Point2(10, 10), false);
    w.point(15, Point2(10, 10), false);
    w.number(16, 0), w.number(26, 0), w.number(36, 1);
    w.number(17, 0), w.number(27, 0), w.number(37, 0);
    w.number(42, 50), w.number(43, 0), w.number(44, 0);
    w.number(45, H);
    w.number(50, 0), w.number(51, 0);
    w.integer(72, 100);
    w.integer(90, 32864);
    w.pair(1, "");
    w.integer(281, 0);
    w.integer(71, 1);
    w.integer(74, 0);
    w.number(110, 0), w.number(120, 0), w.number(130, 0);
    w.number(111, 1), w.number(121, 0), w.number(131, 0);
    w.number(112, 0), w.number(122, 1), w.number(132, 0);
    w.integer(79, 0);
    w.number(146, 0);
}

std::string File::finish() {
    Writer& w = w_;
    w.pair(0, "ENDSEC");

    w.pair(0, "SECTION");
    w.pair(2, "OBJECTS");
    w.pair(0, "DICTIONARY");
    const std::string root = w.handle();
    w.pair(330, "0");
    w.pair(100, "AcDbDictionary");
    w.integer(281, 1);
    auto hex = [](unsigned h) {
        char b[32];
        std::snprintf(b, sizeof b, "%X", h);
        return std::string(b);
    };
    w.pair(3, "ACAD_GROUP");
    w.pair(350, hex(next_));
    if (paper_) {
        w.pair(3, "ACAD_LAYOUT");
        w.pair(350, hex(next_ + 1));
    }
    w.pair(0, "DICTIONARY");
    w.handle();
    w.pair(330, root);
    w.pair(100, "AcDbDictionary");
    w.integer(281, 1);
    if (paper_) {
        const double W = width_, H = height_;
        w.pair(0, "DICTIONARY");
        const std::string dict = w.handle();
        w.pair(330, root);
        w.pair(100, "AcDbDictionary");
        w.integer(281, 1);
        const std::string model = hex(next_), sheet = hex(next_ + 1);
        w.pair(3, "Model");
        w.pair(350, model);
        w.pair(3, layoutName_);
        w.pair(350, sheet);
        auto layout = [&](const std::string& name, int tab, const std::string& record, const std::string& viewport) {
            w.pair(0, "LAYOUT");
            w.handle();
            w.pair(330, dict);
            w.pair(100, "AcDbPlotSettings");
            w.pair(1, "");
            w.pair(2, "none_device");
            w.pair(4, "");
            w.pair(6, "");
            for (int c = 40; c <= 43; ++c) w.number(c, 0);
            w.number(44, W), w.number(45, H);
            for (int c = 46; c <= 49; ++c) w.number(c, 0);
            w.number(140, 0), w.number(141, 0), w.number(142, 1), w.number(143, 1);
            w.integer(70, 688);
            w.integer(72, 1);
            w.integer(73, 0);
            w.integer(74, 5);
            w.pair(7, "");
            w.integer(75, 16);
            w.number(147, 1), w.number(148, 0), w.number(149, 0);
            w.pair(100, "AcDbLayout");
            w.pair(1, name);
            w.integer(70, 1);
            w.integer(71, tab);
            w.point(10, Point2(0, 0), false);
            w.point(11, Point2(W, H), false);
            w.point(12, Point2(0, 0));
            w.point(14, Point2(0, 0));
            w.point(15, Point2(W, H));
            w.number(146, 0);
            w.point(13, Point2(0, 0));
            w.number(16, 1), w.number(26, 0), w.number(36, 0);
            w.number(17, 0), w.number(27, 1), w.number(37, 0);
            w.integer(76, 1);
            w.pair(330, record);
            w.pair(331, viewport.empty() ? std::string("0") : viewport);
        };
        layout("Model", 0, modelSpace_, {});
        layout(layoutName_, 1, paperSpace_, viewport_);
        std::string& s = w.str();
        for (const auto& [token, value] : {std::pair<std::string, std::string>{MODEL_LAYOUT_TOKEN, model}, {PAPER_LAYOUT_TOKEN, sheet}})
            for (size_t at = s.find(token); at != std::string::npos; at = s.find(token, at)) s.replace(at, token.size(), value);
    }
    w.pair(0, "ENDSEC");
    w.pair(0, "EOF");

    const double W = width_, H = height_;
    unsigned unused = 0;
    Writer hd(unused);
    hd.pair(0, "SECTION");
    hd.pair(2, "HEADER");
    auto var = [&](const char* name) { hd.pair(9, name); };
    var("$ACADVER"), hd.pair(1, "AC1015");
    var("$DWGCODEPAGE"), hd.pair(3, "ANSI_1252");
    var("$INSBASE"), hd.point(10, Point2(0, 0));
    var("$EXTMIN"), hd.point(10, Point2(0, 0));
    var("$EXTMAX"), hd.point(10, Point2(W, H));
    var("$LIMMIN"), hd.point(10, Point2(0, 0), false);
    var("$LIMMAX"), hd.point(10, Point2(W, H), false);
    var("$LTSCALE"), hd.number(40, 1);
    var("$INSUNITS"), hd.integer(70, 4);
    var("$MEASUREMENT"), hd.integer(70, 1);
    var("$LWDISPLAY"), hd.integer(290, 1);
    if (paper_) var("$TILEMODE"), hd.integer(70, 0);
    var("$HANDSEED");
    char seed[32];
    std::snprintf(seed, sizeof seed, "%X", next_);
    hd.pair(5, seed);
    hd.pair(0, "ENDSEC");
    return hd.str() + w.str();
}

std::vector<char32_t> codePoints(std::string_view s) {
    std::vector<char32_t> out;
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        const int n = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
        if (n < 0 || i + size_t(n) >= s.size()) {
            out.push_back(0xFFFD);
            ++i;
            continue;
        }
        char32_t cp = n == 0 ? c : n == 1 ? (c & 0x1F) : n == 2 ? (c & 0x0F) : (c & 0x07);
        bool ok = true;
        for (int k = 1; k <= n; ++k) {
            const auto cc = static_cast<unsigned char>(s[i + size_t(k)]);
            if ((cc & 0xC0) != 0x80) {
                ok = false;
                break;
            }
            cp = (cp << 6) | (cc & 0x3F);
        }
        if (!ok) {
            out.push_back(0xFFFD);
            ++i;
            continue;
        }
        out.push_back(cp);
        i += size_t(n) + 1;
    }
    return out;
}

std::string text(const std::string& utf8) {
    std::string out;
    for (const char32_t c : codePoints(utf8)) {
        if (c < 0x20) out.push_back(' ');
        else if (c == '%') out += "%%%";
        else if (c < 0x7F) out.push_back(char(c));
        else if (c <= 0xFFFF) {
            char buf[16];
            std::snprintf(buf, sizeof buf, "\\U+%04X", unsigned(c));
            out += buf;
        } else out.push_back('?');
    }
    return out;
}

}
