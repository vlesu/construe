// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "io_sheet/sheet_export.h"

#include "base_util/xml.h"
#include "base_util/number_format.h"

#include "drawing_views/paint.h"
#include "io_sheet/deflate.h"
#include "io_sheet/dxf_binary.h"
#include "io_sheet/file_write.h"
#include "base_geom/geom2.h"
#include "font/font.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cctype>
#include <functional>
#include <tuple>
#include <cstdio>
#include <numbers>
#include <map>
#include <optional>
#include <set>

namespace construe::exchange {

namespace {

constexpr double MM_TO_PT = 72.0 / 25.4;

double widthMm(drawing::Weight w) { return drawing::lineWidthMm(w); }

std::string pt(const Point2& p) { return sheetNumber(p.x()) + " " + sheetNumber(p.y()); }

void pdfBeziers(std::string& s, const std::vector<std::array<Point2, 4>>& bz) {
    for (const auto& b : bz) s += pt(b[1]) + " " + pt(b[2]) + " " + pt(b[3]) + " c\n";
}

std::string pdfDash(const std::vector<double>& d) {
    std::string s = "[";
    for (size_t i = 0; i < d.size(); ++i) s += (i ? " " : "") + sheetNumber(d[i]);
    return s + "] 0 d\n";
}

std::string primitiveRgb(const drawing::Primitive& p) {
    const std::string& c = p.color;
    if (c.size() != 7 || c[0] != '#' || !std::all_of(c.begin() + 1, c.end(), [](char ch) { return std::isxdigit(static_cast<unsigned char>(ch)); }))
        return {};
    std::string u = c;
    for (auto& ch : u) ch = char(std::toupper(static_cast<unsigned char>(ch)));
    return u == "#000000" ? std::string() : u;
}
std::tuple<double, double, double> rgbOf(const std::string& c) {
    if (c.empty()) return {0, 0, 0};
    auto ch = [&](size_t i) { return std::round(std::stoi(c.substr(i, 2), nullptr, 16) / 255.0 * 1000) / 1000; };
    return {ch(1), ch(3), ch(5)};
}

struct PdfGlyph {
    int glyph = 0;
    uint32_t codepoint = 0;
};
struct PdfFonts {
    std::vector<font::FontPtr> fonts;
    std::vector<std::map<int, PdfGlyph>> glyphs;
    size_t indexOf(const font::FontPtr& f) {
        for (size_t i = 0; i < fonts.size(); ++i)
            if (fonts[i] == f) return i;
        fonts.push_back(f);
        glyphs.emplace_back();
        return fonts.size() - 1;
    }
};

bool layerGlyph(const drawing::SheetGlyph& g) { return g.font && font::embeddingAllowed(*g.font) && g.em > 0; }

int pdfCode(const font::Font& f, int glyph) { return font::isCff(f) ? font::cffCid(f, glyph) : glyph; }

std::string hex4(int v) {
    char b[8];
    std::snprintf(b, sizeof b, "%04X", unsigned(v) & 0xFFFFu);
    return b;
}

void pdfTextLayer(std::string& s, const drawing::TextOutline& o, PdfFonts& fonts, std::set<size_t>& used) {
    const double ca = std::cos(o.angle), sa = std::sin(o.angle);
    std::string body;
    size_t i = 0;
    const auto& gl = o.glyphs;
    while (i < gl.size()) {
        if (!layerGlyph(gl[i])) {
            ++i;
            continue;
        }
        size_t j = i + 1;
        while (j < gl.size() && layerGlyph(gl[j]) && gl[j].font == gl[i].font && gl[j].line == gl[i].line && gl[j].em == gl[i].em) ++j;
        const size_t fi = fonts.indexOf(gl[i].font);
        used.insert(fi);
        const font::Font& f = *gl[i].font;
        const double size = gl[i].em, upm = font::unitsPerEm(f);
        body += "/F" + std::to_string(fi + 1) + " " + sheetNumber(size) + " Tf\n";
        body += sheetNumber(ca) + " " + sheetNumber(sa) + " " + sheetNumber(-sa) + " " + sheetNumber(ca) + " " + pt(gl[i].origin) + " Tm\n[";
        for (size_t k = i; k < j; ++k) {
            const int code = pdfCode(f, gl[k].glyph);
            fonts.glyphs[fi].emplace(code, PdfGlyph{gl[k].glyph, gl[k].codepoint});
            body += "<" + hex4(code) + ">";
            if (k + 1 < j) {
                const Point2 d = gl[k + 1].origin - gl[k].origin;
                const double actual = d.x() * ca + d.y() * sa;
                const double natural = font::glyphAdvance(f, gl[k].glyph) / upm * size;
                const std::string adj = sheetNumber(-(actual - natural) / size * 1000);
                if (adj != "0") body += " " + adj + " ";
            }
        }
        body += "] TJ\n";
        i = j;
    }
    if (!body.empty()) s += "BT\n3 Tr\n" + body + "ET\n";
}

Result<std::string> pdfContent(const drawing::SheetGraphics& g, std::vector<const drawing::RasterImage*>& images,
                               PdfFonts* fonts = nullptr, std::set<size_t>* used = nullptr) {
    using drawing::PrimitiveKind;
    std::string s = "2.8346457 0 0 2.8346457 0 0 cm\n0 J\n0 j\n0 g\n0 G\n";
    std::optional<double> width;
    std::optional<std::vector<double>> dash;
    std::string color;
    for (const auto& p0 : g.primitives) {
        const auto wavy = drawing::wavyPrimitive(p0);
        const drawing::Primitive& p = wavy ? *wavy : p0;
        if (p.penOnly) continue;
        auto setColor = [&] {
            if (const std::string c = primitiveRgb(p); c != color) {
                const auto [r, gr, b] = rgbOf(c);
                const std::string v = sheetNumber(r) + " " + sheetNumber(gr) + " " + sheetNumber(b);
                s += v + " rg\n" + v + " RG\n";
                color = c;
            }
        };
        if (p.kind == PrimitiveKind::Image) {
            if (!p.image || p.image->width <= 0 || p.image->height <= 0 || p.points.size() < 2) continue;
            images.push_back(p.image.get());
            const Point2 size = p.points[1] - p.points[0];
            s += "q\n" + sheetNumber(size.x()) + " 0 0 " + sheetNumber(size.y()) + " " + pt(p.points[0]) + " cm\n/Im" +
                 std::to_string(images.size()) + " Do\nQ\n";
            continue;
        }
        if (p.kind == PrimitiveKind::Text) {
            auto o = drawing::textOutline(p);
            if (!o) return o.error();
            if (!drawing::hasOutline(*o)) continue;
            setColor();
            for (const auto& c : o->contours) {
                if (c.empty()) continue;
                const auto oc = drawing::orientContour(c);
                s += pt(oc.front().from) + " m\n";
                for (const auto& cv : oc) {
                    if (!cv.arc) s += pt(cv.to) + " l\n";
                    else pdfBeziers(s, drawing::arcBeziers(cv));
                }
                s += "h\n";
            }
            s += "f\n";
            if (fonts) pdfTextLayer(s, *o, *fonts, *used);
            continue;
        }
        if ((p.kind == PrimitiveKind::Line || p.kind == PrimitiveKind::Polyline) && p.points.size() < 2) continue;
        setColor();
        const double w = widthMm(p.weight);
        if (!width || *width != w) {
            s += sheetNumber(w) + " w\n";
            width = w;
        }
        const auto d = drawing::dashPattern(p);
        if (!dash || *dash != d) {
            s += pdfDash(d);
            dash = d;
        }
        switch (p.kind) {
            case PrimitiveKind::Line:
                s += pt(p.points[0]) + " m\n" + pt(p.points[1]) + " l\n";
                break;
            case PrimitiveKind::Polyline:
                s += pt(p.points[0]) + " m\n";
                for (size_t i = 1; i < p.points.size(); ++i) s += pt(p.points[i]) + " l\n";
                if (p.closed && p.filled) {
                    s += "b\n";
                    continue;
                }
                if (p.closed) s += "h\n";
                break;
            case PrimitiveKind::Circle: {
                const auto bz = drawing::arcBeziers(p.center, p.radius, 0, TWO_PI);
                s += pt(bz.front()[0]) + " m\n";
                pdfBeziers(s, bz);
                s += "h\n";
                break;
            }
            case PrimitiveKind::Arc: {
                const auto bz = drawing::arcBeziers(p.center, p.radius, p.start, p.end);
                s += pt(bz.front()[0]) + " m\n";
                pdfBeziers(s, bz);
                break;
            }
            default: break;
        }
        s += "S\n";
    }
    return s;
}

std::string svgArc(double r, double sweep, const Point2& b, bool ccw = true) {
    return "A " + sheetNumber(r) + " " + sheetNumber(r) + " 0 " + (sweep > std::numbers::pi ? "1" : "0") + (ccw ? " 0 " : " 1 ") + pt(b);
}

}

std::string sheetNumber(double x) { return fixedTrimmed(x, 4); }

Result<std::string> sheetPdf(const drawing::SheetGraphics& g) { return sheetsPdf({g}); }

Result<std::string> sheetSvg(const drawing::SheetGraphics& g) { return sheetSvg(g, false); }

std::string pdfImageStream(const drawing::RasterImage& img, bool alpha) {
    const int W = img.width, H = img.height, C = alpha ? 1 : 3;
    std::string raw;
    raw.reserve(size_t(H) * (size_t(W) * size_t(C) + 1));
    for (int y = 0; y < H; ++y) {
        raw.push_back(char(2));
        for (int x = 0; x < W; ++x)
            for (int c = 0; c < C; ++c) {
                const size_t ch = alpha ? 3 : size_t(c);
                const uint8_t v = img.rgba[(size_t(y) * size_t(W) + size_t(x)) * 4 + ch];
                const uint8_t up = y > 0 ? img.rgba[(size_t(y - 1) * size_t(W) + size_t(x)) * 4 + ch] : 0;
                raw.push_back(char(uint8_t(v - up)));
            }
    }
    const std::string z = zlibCompress(raw);
    return "/Width " + std::to_string(W) + " /Height " + std::to_string(H) + " /ColorSpace " + (alpha ? "/DeviceGray" : "/DeviceRGB") +
           " /BitsPerComponent 8 /Filter /FlateDecode /DecodeParms << /Predictor 12 /Colors " + std::to_string(C) +
           " /BitsPerComponent 8 /Columns " + std::to_string(W) + " >> /Length " + std::to_string(z.size()) + " >>\nstream\n" + z +
           "\nendstream";
}

namespace {

std::string pdfFontName(const std::string& file) {
    std::string stem = file.substr(0, file.rfind('.'));
    const size_t slash = stem.find_last_of("/\\");
    if (slash != std::string::npos) stem = stem.substr(slash + 1);
    std::string out;
    for (char c : stem)
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '-') out += c;
    return out.empty() ? "Font" : out;
}

std::string utf16Hex(uint32_t cp) {
    if (cp < 0x10000) return hex4(int(cp));
    const uint32_t v = cp - 0x10000;
    return hex4(int(0xD800 + (v >> 10))) + hex4(int(0xDC00 + (v & 0x3FF)));
}

template <class Obj>
void pdfFontObjects(Obj& obj, size_t first, const font::Font& f, const std::map<int, PdfGlyph>& glyphs, bool compress) {
    const bool cff = font::isCff(f);
    const std::string name = "/" + pdfFontName(font::fontFileName(f));
    const double k = 1000.0 / font::unitsPerEm(f);
    auto u = [&](double v) { return sheetNumber(v * k); };
    auto ref = [&](size_t i) { return std::to_string(first + i) + " 0 R"; };
    obj("<< /Type /Font /Subtype /Type0 /BaseFont " + name + " /Encoding /Identity-H /DescendantFonts [" + ref(1) + "] /ToUnicode " + ref(4) + " >>");
    std::string w;
    for (const auto& [code, g] : glyphs) w += (w.empty() ? "" : " ") + std::to_string(code) + " [" + u(font::glyphAdvance(f, g.glyph)) + "]";
    obj(std::string("<< /Type /Font /Subtype ") + (cff ? "/CIDFontType0" : "/CIDFontType2") + " /BaseFont " + name +
        " /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> /FontDescriptor " + ref(2) + " /DW 1000 /W [" + w + "]" +
        (cff ? "" : " /CIDToGIDMap /Identity") + " >>");
    const auto m = font::fontMetrics(f);
    obj("<< /Type /FontDescriptor /FontName " + name + " /Flags 4 /FontBBox [" + u(m.xMin) + " " + u(m.yMin) + " " + u(m.xMax) + " " + u(m.yMax) +
        "] /ItalicAngle 0 /Ascent " + u(m.ascent) + " /Descent " + u(m.descent) + " /CapHeight " + u(font::capHeight(f)) + " /StemV 80 " + (cff ? "/FontFile3 " : "/FontFile2 ") +
        ref(3) + " >>");
    const auto& bytes = font::fontBytes(f);
    const std::string raw(bytes.begin(), bytes.end());
    const std::string ff = compress ? zlibCompress(raw) : raw;
    obj("<< /Length " + std::to_string(ff.size()) + (cff ? std::string(" /Subtype /OpenType") : " /Length1 " + std::to_string(raw.size())) +
        (compress ? " /Filter /FlateDecode" : "") + " >>\nstream\n" + ff + "\nendstream");
    std::string cmap = "/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n"
                       "/CMapName /Adobe-Identity-UCS def\n/CMapType 2 def\n1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n";
    std::vector<std::pair<int, uint32_t>> list;
    for (const auto& [code, g] : glyphs) list.emplace_back(code, g.codepoint);
    for (size_t i = 0; i < list.size(); i += 100) {
        const size_t e = std::min(list.size(), i + 100);
        cmap += std::to_string(e - i) + " beginbfchar\n";
        for (size_t j = i; j < e; ++j) cmap += "<" + hex4(list[j].first) + "> <" + utf16Hex(list[j].second) + ">\n";
        cmap += "endbfchar\n";
    }
    cmap += "endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n";
    const std::string cm = compress ? zlibCompress(cmap) : cmap;
    obj("<< /Length " + std::to_string(cm.size()) + (compress ? " /Filter /FlateDecode" : "") + " >>\nstream\n" + cm + "\nendstream");
}

}

Result<std::string> sheetsPdf(const std::vector<drawing::SheetGraphics>& pages, bool compress, bool textLayer) {
    std::vector<std::string> contents;
    std::vector<std::vector<const drawing::RasterImage*>> images(pages.size());
    PdfFonts fonts;
    std::vector<std::set<size_t>> pageFonts(pages.size());
    for (size_t i = 0; i < pages.size(); ++i) {
        auto content = textLayer ? pdfContent(pages[i], images[i], &fonts, &pageFonts[i]) : pdfContent(pages[i], images[i]);
        if (!content) return content.error();
        contents.push_back(std::move(*content));
    }
    const size_t n = pages.size();
    const bool cffFonts = std::any_of(fonts.fonts.begin(), fonts.fonts.end(), [](const font::FontPtr& f) { return font::isCff(*f); });
    std::string out = std::string(cffFonts ? "%PDF-1.6" : "%PDF-1.4") + "\n%\xE2\xE3\xCF\xD3\n";
    std::vector<size_t> offsets;
    auto obj = [&](const std::string& body) {
        offsets.push_back(out.size());
        out += std::to_string(offsets.size()) + " 0 obj\n" + body + "\nendobj\n";
    };
    obj("<< /Type /Catalog /Pages 2 0 R >>");
    std::string kids;
    for (size_t i = 0; i < n; ++i) kids += (i ? " " : "") + std::to_string(3 + 2 * i) + " 0 R";
    obj("<< /Type /Pages /Kids [" + kids + "] /Count " + std::to_string(n) + " >>");
    size_t nextImage = 4 + 2 * n;
    size_t imageCount = 0;
    for (const auto& page : images) imageCount += page.size();
    const size_t firstFont = 4 + 2 * n + 2 * imageCount;
    for (size_t i = 0; i < n; ++i) {
        const auto& g = pages[i];
        std::string resources = "<< >>";
        if (!images[i].empty() || !pageFonts[i].empty()) {
            resources = "<<";
            if (!images[i].empty()) {
                resources += " /XObject <<";
                for (size_t j = 0; j < images[i].size(); ++j) resources += " /Im" + std::to_string(j + 1) + " " + std::to_string(nextImage + 2 * j) + " 0 R";
                resources += " >>";
                nextImage += 2 * images[i].size();
            }
            if (!pageFonts[i].empty()) {
                resources += " /Font <<";
                for (size_t fi : pageFonts[i]) resources += " /F" + std::to_string(fi + 1) + " " + std::to_string(firstFont + 5 * fi) + " 0 R";
                resources += " >>";
            }
            resources += " >>";
        }
        obj("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + sheetNumber(g.width * MM_TO_PT) + " " + sheetNumber(g.height * MM_TO_PT) +
            "] /Resources " + resources + " /Contents " + std::to_string(4 + 2 * i) + " 0 R >>");
        const std::string body = compress ? zlibCompress(contents[i]) : contents[i];
        obj("<< /Length " + std::to_string(body.size()) + (compress ? " /Filter /FlateDecode" : "") + " >>\nstream\n" + body + "\nendstream");
    }
    obj("<< /Producer (construe) >>");
    const size_t producer = offsets.size();
    for (const auto& page : images)
        for (const auto* img : page) {
            obj("<< /Type /XObject /Subtype /Image /SMask " + std::to_string(offsets.size() + 2) + " 0 R " + pdfImageStream(*img, false));
            obj("<< /Type /XObject /Subtype /Image " + pdfImageStream(*img, true));
        }
    for (size_t fi = 0; fi < fonts.fonts.size(); ++fi) pdfFontObjects(obj, offsets.size() + 1, *fonts.fonts[fi], fonts.glyphs[fi], compress);
    const size_t xref = out.size();
    out += "xref\n0 " + std::to_string(offsets.size() + 1) + "\n0000000000 65535 f \n";
    for (size_t o : offsets) {
        char line[32];
        std::snprintf(line, sizeof line, "%010zu 00000 n \n", o);
        out += line;
    }
    out += "trailer\n<< /Size " + std::to_string(offsets.size() + 1) + " /Root 1 0 R /Info " + std::to_string(producer) +
           " 0 R >>\nstartxref\n" + std::to_string(xref) + "\n%%EOF\n";
    return out;
}

namespace {

std::string svgTextLayer(const drawing::TextOutline& o, double H, const std::string& role) {
    std::string out;
    size_t i = 0;
    const auto& gl = o.glyphs;
    const std::string rot = std::abs(o.angle) > 0 ? sheetNumber(-o.angle * 180 / std::numbers::pi) : std::string();
    while (i < gl.size()) {
        size_t j = i + 1;
        while (j < gl.size() && gl[j].line == gl[i].line) ++j;
        std::string xs, ys, rs, text;
        for (size_t k = i; k < j; ++k) {
            xs += (k > i ? " " : "") + sheetNumber(gl[k].origin.x());
            ys += (k > i ? " " : "") + sheetNumber(H - gl[k].origin.y());
            if (!rot.empty()) rs += (k > i ? " " : "") + rot;
            std::string ch;
            const uint32_t c = gl[k].codepoint;
            if (c < 0x80) ch = char(c);
            else if (c < 0x800) ch = {char(0xC0 | (c >> 6)), char(0x80 | (c & 0x3F))};
            else if (c < 0x10000) ch = {char(0xE0 | (c >> 12)), char(0x80 | ((c >> 6) & 0x3F)), char(0x80 | (c & 0x3F))};
            else ch = {char(0xF0 | (c >> 18)), char(0x80 | ((c >> 12) & 0x3F)), char(0x80 | ((c >> 6) & 0x3F)), char(0x80 | (c & 0x3F))};
            text += ch;
        }
        std::string family = gl[i].font ? font::familyName(*gl[i].font) : std::string();
        if (family.empty() && gl[i].font) family = pdfFontName(font::fontFileName(*gl[i].font));
        out += "<text xml:space=\"preserve\" x=\"" + xs + "\" y=\"" + ys + "\"" + (rs.empty() ? "" : " rotate=\"" + rs + "\"") + " font-family=\"" +
               xml::escape(family) + "\" font-size=\"" + sheetNumber(gl[i].em) + "\" fill=\"#000000\" fill-opacity=\"0\" stroke=\"none\"" + role +
               xml::escape(text) + "</text>\n";
        i = j;
    }
    return out;
}

}

Result<std::string> sheetSvg(const drawing::SheetGraphics& g, bool textLayer) {
    using drawing::PrimitiveKind;
    const double H = g.height;
    auto P = [&](const Point2& p) { return Point2(p.x(), H - p.y()); };
    auto xy = [&](const char* xn, const char* yn, const Point2& p) {
        const Point2 q = P(p);
        return std::string(" ") + xn + "=\"" + sheetNumber(q.x()) + "\" " + yn + "=\"" + sheetNumber(q.y()) + "\"";
    };
    std::string s = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    s += "<svg xmlns=\"http://www.w3.org/2000/svg\" version=\"1.1\" width=\"" + sheetNumber(g.width) + "mm\" height=\"" + sheetNumber(H) +
         "mm\" viewBox=\"0 0 " + sheetNumber(g.width) + " " + sheetNumber(H) + "\">\n";
    s += "<g fill=\"none\" stroke=\"#000000\" stroke-linecap=\"butt\" stroke-linejoin=\"miter\">\n";
    for (const auto& p0 : g.primitives) {
        const auto wavy = drawing::wavyPrimitive(p0);
        const drawing::Primitive& p = wavy ? *wavy : p0;
        const std::string role = " data-role=\"" + xml::escape(p.role) + "\"/>\n";
        if (p.kind == PrimitiveKind::Text) {
            auto o = drawing::textOutline(p);
            if (!o) return o.error();
            std::string d;
            for (const auto& c : o->contours) {
                if (c.empty()) continue;
                const auto oc = drawing::orientContour(c);
                d += (d.empty() ? "M " : " M ") + pt(P(oc.front().from));
                for (const auto& cv : oc) {
                    if (!cv.arc) {
                        d += " L " + pt(P(cv.to));
                    } else {
                        const Point2 s0 = cv.ccw ? cv.from : cv.to, s1 = cv.ccw ? cv.to : cv.from;
                        const double r = (s0 - cv.center).norm();
                        const double sw = geom2::ccwSweepPositive(std::atan2(s0.y() - cv.center.y(), s0.x() - cv.center.x()),
                                                                  std::atan2(s1.y() - cv.center.y(), s1.x() - cv.center.x()));
                        d += " " + svgArc(r, sw, P(cv.to), cv.ccw);
                    }
                }
                d += " Z";
            }
            if (d.empty()) continue;
            const std::string tc = primitiveRgb(p);
            s += "<path d=\"" + d + "\" fill=\"" + (tc.empty() ? std::string("#000000") : tc) + "\" stroke=\"none\"" + role;
            if (textLayer) s += svgTextLayer(*o, H, " data-role=\"" + xml::escape(p.role) + "\">");
            continue;
        }
        if (p.kind == PrimitiveKind::Image) continue;
        std::string stroke = " stroke-width=\"" + sheetNumber(widthMm(p.weight)) + "\"";
        if (const std::string c = primitiveRgb(p); !c.empty()) stroke += " stroke=\"" + c + "\"";
        if (const auto dp = drawing::dashPattern(p); !dp.empty()) {
            stroke += " stroke-dasharray=\"";
            for (size_t i = 0; i < dp.size(); ++i) stroke += (i ? " " : "") + sheetNumber(dp[i]);
            stroke += "\"";
        }
        switch (p.kind) {
            case PrimitiveKind::Line:
                if (p.points.size() < 2) continue;
                s += "<line" + xy("x1", "y1", p.points[0]) + xy("x2", "y2", p.points[1]) + stroke + role;
                break;
            case PrimitiveKind::Polyline: {
                if (p.points.size() < 2) continue;
                std::string pts;
                for (const auto& q : p.points) {
                    const Point2 v = P(q);
                    pts += (pts.empty() ? "" : " ") + sheetNumber(v.x()) + "," + sheetNumber(v.y());
                }
                s += std::string(p.closed ? "<polygon" : "<polyline") + " points=\"" + pts + "\"" +
                     (p.closed && p.filled ? " fill=\"#000000\"" : "") + stroke + role;
                break;
            }
            case PrimitiveKind::Circle:
                s += "<circle" + xy("cx", "cy", p.center) + " r=\"" + sheetNumber(p.radius) + "\"" + stroke + role;
                break;
            case PrimitiveKind::Arc: {
                const double sw = geom2::ccwSweepPositive(p.start, p.end);
                const Point2 a = p.center + p.radius * Point2(std::cos(p.start), std::sin(p.start));
                const Point2 b = p.center + p.radius * Point2(std::cos(p.start + sw), std::sin(p.start + sw));
                std::string d = "M " + pt(P(a)) + " ";
                if (sw >= TWO_PI - 1e-12) {
                    const Point2 m = p.center + p.radius * Point2(std::cos(p.start + sw / 2), std::sin(p.start + sw / 2));
                    d += svgArc(p.radius, sw / 2, P(m)) + " " + svgArc(p.radius, sw / 2, P(b));
                } else {
                    d += svgArc(p.radius, sw, P(b));
                }
                s += "<path d=\"" + d + "\"" + stroke + role;
                break;
            }
            default: break;
        }
    }
    s += "</g>\n</svg>\n";
    return s;
}

Status writeSheetsPdf(const std::string& path, const std::vector<drawing::SheetGraphics>& pages, const SheetFileOptions& options) {
    auto bytes = sheetsPdf(pages, options.pdfCompress, options.textLayer);
    if (!bytes) return bytes.error();
    return writeFileAtomic(path, *bytes);
}

std::string sheetFilePath(const std::string& path, size_t i) {
    if (i == 0) return path;
    const size_t slash = path.find_last_of("/\\");
    const size_t start = slash == std::string::npos ? 0 : slash + 1;
    size_t dot = path.rfind('.');
    if (dot == std::string::npos || dot < start || dot == start) dot = path.size();
    return path.substr(0, dot) + "-" + std::to_string(i + 1) + path.substr(dot);
}

namespace {

Status writeSheetsByFile(const std::string& path, const std::vector<drawing::SheetGraphics>& sheets,
                         const std::function<Result<std::string>(const drawing::SheetGraphics&)>& bytesOf) {
    std::vector<std::string> files;
    for (const auto& g : sheets) {
        auto bytes = bytesOf(g);
        if (!bytes) return bytes.error();
        files.push_back(std::move(*bytes));
    }
    for (size_t i = 0; i < files.size(); ++i)
        if (auto s = writeFileAtomic(sheetFilePath(path, i), files[i]); !s) return s;
    return okStatus();
}

}

Status writeSheetsDxf(const std::string& path, const std::vector<drawing::SheetGraphics>& sheets, const SheetFileOptions& options) {
    return writeSheetsByFile(path, sheets, [&](const drawing::SheetGraphics& g) { return sheetDxfFile(g, options.dxfBinary, options.dxfPaperSpace); });
}

Status writeSheetsSvg(const std::string& path, const std::vector<drawing::SheetGraphics>& sheets, const SheetFileOptions& options) {
    return writeSheetsByFile(path, sheets, [&](const drawing::SheetGraphics& g) { return sheetSvg(g, options.textLayer); });
}

Result<std::string> sheetDxfFile(const drawing::SheetGraphics& g, bool binary, bool paperSpace) {
    auto ascii = sheetDxf(g, paperSpace);
    if (!ascii || !binary) return ascii;
    auto b = dxf::toBinary(*ascii);
    if (!b) return Error("IO_WRITE").with("detail", "binary DXF");
    return *b;
}

Status writeSheetFile(const std::string& path, const drawing::SheetGraphics& g, SheetFileFormat format, const SheetFileOptions& options) {
    auto bytes = format == SheetFileFormat::Pdf   ? sheetsPdf({g}, options.pdfCompress, options.textLayer)
                 : format == SheetFileFormat::Svg ? sheetSvg(g, options.textLayer)
                                                  : sheetDxfFile(g, options.dxfBinary, options.dxfPaperSpace);
    if (!bytes) return bytes.error();
    return writeFileAtomic(path, *bytes);
}

}
