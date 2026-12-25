// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/paint.h"
#include "io_sheet/dxf_writer.h"
#include "io_sheet/sheet_export.h"
#include "base_geom/constants.h"
#include "font/font.h"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace construe::exchange {

namespace {

using drawing::LineType;
using drawing::Primitive;
using drawing::PrimitiveKind;

constexpr double FULL_TURN_TOL = 1e-12;
constexpr const char* EDIT_LAYER = "TEXT-EDITABLE";
constexpr const char* TITLE_BLOCK = "TITLEBLOCK";
constexpr size_t MTEXT_CHUNK = 250;
constexpr double MTEXT_DEFAULT_SPACING = 5.0 / 3.0;

constexpr std::array<const char*, 25> LAYER_ORDER = {"TRIM",   "FRAME",  "TITLEBLOCK", "VISIBLE",  "HIDDEN",     "TANGENT",  "CENTER",
                                                     "THREAD", "HATCH",  "BOUNDARY",   "DESIGNATION", "DIM",     "PMI",
                                                     "CUT",    "ENGRAVE", "LABEL",    "TEXT",
                                                     "THICK",  "THIN",   "DASHED",     "DASHDOT",  "DASHDOTDOT", "WAVY",     "DASHDOTTHICK", EDIT_LAYER};
int layerColor(std::string_view layer) { return layer == "ENGRAVE" ? 1 : layer == "LABEL" ? 5 : 7; }

struct GostLtype {
    LineType type;
    const char* name;
    const char* description;
};
constexpr std::array<GostLtype, 5> GOST_LTYPES = {{{LineType::Dashed, "GOST_DASHED", "GOST 2.303 dashed"},
                                                   {LineType::DashDot, "GOST_DASHDOT", "GOST 2.303 dash-dot"},
                                                   {LineType::DashDotDot, "GOST_DASHDOTDOT", "GOST 2.303 dash-dot-dot"},
                                                   {LineType::Wavy, "GOST_WAVY", "GOST 2.303 wavy (solid)"},
                                                   {LineType::DashDotThick, "GOST_DASHDOTTHICK", "GOST 2.303 thick dash-dot"}}};

const char* ltypeName(LineType t) {
    for (const auto& g : GOST_LTYPES)
        if (g.type == t) return g.name;
    return "Continuous";
}

std::string layerOf(const Primitive& p) {
    const std::string& r = p.role;
    if (r == "trim") return "TRIM";
    if (r == "frame") return "FRAME";
    if (r == "titleBlock") return "TITLEBLOCK";
    if (r == "dim" || r.starts_with("dim:")) return "DIM";
    if (r.starts_with("pmi:")) return "PMI";
    if (r.starts_with("view:")) {
        if (r.find(":pmi:", 5) != std::string::npos) return "PMI";
        const std::string cls = r.substr(r.rfind(':') + 1);
        if (cls == "visible") return "VISIBLE";
        if (cls == "hidden") return "HIDDEN";
        if (cls == "tangent") return "TANGENT";
        if (cls == "center") return "CENTER";
        if (cls == "thread") return "THREAD";
        if (cls == "hatch") return "HATCH";
        if (cls == "boundary") return "BOUNDARY";
        if (cls == "label" || cls == "sectionLine" || cls == "detailMark") return "DESIGNATION";
        if (cls == "dim") return "DIM";
        if (cls == "cut") return "CUT";
        if (cls == "engrave") return "ENGRAVE";
        if (cls == "cutLabel") return "LABEL";
    }
    if (p.kind == PrimitiveKind::Text) return p.color.empty() ? "TEXT" : "LABEL";
    switch (p.lineType) {
        case LineType::Dashed: return "DASHED";
        case LineType::DashDot: return "DASHDOT";
        case LineType::DashDotDot: return "DASHDOTDOT";
        case LineType::Wavy: return "WAVY";
        case LineType::DashDotThick: return "DASHDOTTHICK";
        default: return p.weight == drawing::Weight::Thick || p.weight == drawing::Weight::Double ? "THICK" : "THIN";
    }
}

using dxf::codePoints;
std::string dxfText(const std::string& utf8) { return dxf::text(utf8); }

std::string fontFile(const Primitive& t) {
    std::string f = t.font.empty() ? std::string(drawing::DRAWING_DEFAULT_FONT) : t.font;
    for (char& c : f)
        if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) > 0x7E) c = '_';
    return f;
}
std::string styleName(const Primitive& t) {
    std::string f = t.font.empty() ? std::string(drawing::DRAWING_DEFAULT_FONT) : t.font;
    if (const auto dot = f.rfind('.'); dot != std::string::npos) f.resize(dot);
    for (char& c : f)
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) c = '_';
    return f;
}

std::string mtextValue(const std::string& utf8) {
    std::string out;
    for (const char32_t c : codePoints(utf8)) {
        if (c == '\n') out += "\\P";
        else if (c == '\\') out += "\\\\";
        else if (c == '{') out += "\\{";
        else if (c == '}') out += "\\}";
        else {
            std::string u;
            if (c < 0x80) u.push_back(char(c));
            else if (c < 0x800) u = {char(0xC0 | (c >> 6)), char(0x80 | (c & 0x3F))};
            else if (c < 0x10000) u = {char(0xE0 | (c >> 12)), char(0x80 | ((c >> 6) & 0x3F)), char(0x80 | (c & 0x3F))};
            else u = {char(0xF0 | (c >> 18)), char(0x80 | ((c >> 12) & 0x3F)), char(0x80 | ((c >> 6) & 0x3F)), char(0x80 | (c & 0x3F))};
            out += dxfText(u);
        }
    }
    return out;
}

struct Vertex {
    Point2 p;
    double bulge = 0;
};

std::vector<Vertex> contourVertices(const std::vector<font::Curve2>& c) {
    std::vector<Vertex> out;
    if (c.empty()) return out;
    auto bulge = [](const font::Curve2& cv, bool forward) {
        if (cv.kind != font::Curve2::Kind::Arc) return 0.0;
        const double a0 = std::atan2(cv.a.y() - cv.center.y(), cv.a.x() - cv.center.x());
        const double a1 = std::atan2(cv.b.y() - cv.center.y(), cv.b.x() - cv.center.x());
        const double b = std::tan(dxf::sweep(a0, a1) / 4);
        return forward ? b : -b;
    };
    bool forward = true;
    if (c.size() > 1) {
        const auto near = [&](const Point2& p) { return std::min((p - c[1].a).norm(), (p - c[1].b).norm()); };
        forward = near(c[0].b) <= near(c[0].a);
    }
    Point2 cur = forward ? c[0].b : c[0].a;
    out.push_back({forward ? c[0].a : c[0].b, bulge(c[0], forward)});
    for (size_t i = 1; i < c.size(); ++i) {
        const bool f = (c[i].a - cur).norm() <= (c[i].b - cur).norm();
        out.push_back({f ? c[i].a : c[i].b, bulge(c[i], f)});
        cur = f ? c[i].b : c[i].a;
    }
    return out;
}

constexpr int TEXT_DXF_ARC_CHORDS = 16;

struct Chords {
    std::vector<Point2> pts;
    double area = 0;
    Point2 probe = Point2::Zero(), lo = Point2::Zero(), hi = Point2::Zero();
};

Chords chordsOf(const std::vector<Vertex>& vs) {
    Chords c;
    for (size_t i = 0; i < vs.size(); ++i) {
        const Point2 a = vs[i].p, b = vs[(i + 1) % vs.size()].p;
        c.pts.push_back(a);
        if (vs[i].bulge == 0) continue;
        const double phi = 4 * std::atan(vs[i].bulge), chord = (b - a).norm();
        if (chord == 0) continue;
        const Point2 m = (a + b) / 2, d = (b - a) / chord, n(-d.y(), d.x());
        const Point2 center = m + n * (chord / 2 / std::tan(phi / 2));
        const double a0 = std::atan2(a.y() - center.y(), a.x() - center.x()), r = (a - center).norm();
        for (int k = 1; k < TEXT_DXF_ARC_CHORDS; ++k) {
            const double t = a0 + phi * k / TEXT_DXF_ARC_CHORDS;
            c.pts.push_back(center + Point2(std::cos(t), std::sin(t)) * r);
        }
    }
    c.lo = c.hi = c.pts.empty() ? Point2::Zero() : c.pts[0];
    for (size_t i = 0; i < c.pts.size(); ++i) {
        const Point2 &a = c.pts[i], &b = c.pts[(i + 1) % c.pts.size()];
        c.area += (a.x() * b.y() - b.x() * a.y()) / 2;
        c.lo = c.lo.cwiseMin(a), c.hi = c.hi.cwiseMax(a);
    }
    if (!c.pts.empty()) c.probe = (c.pts[0] + c.pts[1 % c.pts.size()]) / 2;
    return c;
}

int winding(const Chords& c, const Point2& p) {
    int w = 0;
    for (size_t i = 0; i < c.pts.size(); ++i) {
        const Point2 &a = c.pts[i], &b = c.pts[(i + 1) % c.pts.size()];
        const double side = (b.x() - a.x()) * (p.y() - a.y()) - (p.x() - a.x()) * (b.y() - a.y());
        if (a.y() <= p.y()) {
            if (b.y() > p.y() && side > 0) ++w;
        } else if (b.y() <= p.y() && side < 0) {
            --w;
        }
    }
    return w;
}

bool segmentsCross(const Point2& a, const Point2& b, const Point2& c, const Point2& d) {
    auto cross = [](const Point2& o, const Point2& u, const Point2& v) { return (u.x() - o.x()) * (v.y() - o.y()) - (u.y() - o.y()) * (v.x() - o.x()); };
    const double d1 = cross(c, d, a), d2 = cross(c, d, b), d3 = cross(a, b, c), d4 = cross(a, b, d);
    return ((d1 > 0 && d2 < 0) || (d1 < 0 && d2 > 0)) && ((d3 > 0 && d4 < 0) || (d3 < 0 && d4 > 0));
}

bool chainsCross(const Chords& x, const Chords& y) {
    for (size_t i = 0; i < x.pts.size(); ++i)
        for (size_t j = 0; j < y.pts.size(); ++j)
            if (segmentsCross(x.pts[i], x.pts[(i + 1) % x.pts.size()], y.pts[j], y.pts[(j + 1) % y.pts.size()])) return true;
    return false;
}

std::vector<std::vector<size_t>> hatchGroups(const std::vector<std::vector<Vertex>>& loops) {
    std::vector<size_t> idx;
    std::vector<Chords> ch;
    for (size_t i = 0; i < loops.size(); ++i)
        if (!loops[i].empty()) idx.push_back(i), ch.push_back(chordsOf(loops[i]));
    if (idx.size() < 2) return {idx};
    size_t big = 0;
    for (size_t k = 1; k < ch.size(); ++k)
        if (std::abs(ch[k].area) > std::abs(ch[big].area)) big = k;
    const bool outerPositive = ch[big].area > 0;
    std::vector<int> groupOf(ch.size(), -1);
    std::vector<size_t> outers;
    for (size_t k = 0; k < ch.size(); ++k)
        if ((ch[k].area > 0) == outerPositive) groupOf[k] = int(outers.size()), outers.push_back(k);
    for (size_t k = 0; k < ch.size(); ++k) {
        if (groupOf[k] >= 0) continue;
        int best = -1;
        for (size_t g = 0; g < outers.size(); ++g)
            if (winding(ch[outers[g]], ch[k].probe) != 0 && (best < 0 || std::abs(ch[outers[g]].area) < std::abs(ch[outers[size_t(best)]].area)))
                best = int(g);
        if (best >= 0) groupOf[k] = best;
    }
    for (size_t k = 0; k < ch.size(); ++k)
        if (groupOf[k] < 0) groupOf[k] = int(outers.size()), outers.push_back(k);
    bool overlap = false;
    for (size_t g = 0; g < outers.size() && !overlap; ++g)
        for (size_t h = g + 1; h < outers.size() && !overlap; ++h) {
            const Chords &x = ch[outers[g]], &y = ch[outers[h]];
            if ((x.hi.array() < y.lo.array()).any() || (y.hi.array() < x.lo.array()).any()) continue;
            overlap = winding(x, y.probe) != 0 || winding(y, x.probe) != 0 || chainsCross(x, y);
        }
    if (!overlap) return {idx};
    std::vector<std::vector<size_t>> out;
    std::vector<int> slot(outers.size(), -1);
    for (size_t k = 0; k < ch.size(); ++k) {
        const int g = groupOf[k];
        if (slot[size_t(g)] < 0) slot[size_t(g)] = int(out.size()), out.emplace_back();
        out[size_t(slot[size_t(g)])].push_back(idx[k]);
    }
    return out;
}

struct Prepared {
    std::string layer;
    std::optional<drawing::TextOutline> outline;
    double width = 0;
};

}

Result<std::string> sheetDxf(const drawing::SheetGraphics& g) { return sheetDxf(g, false); }

Result<std::string> sheetDxf(const drawing::SheetGraphics& g, bool paperSpace) {
    std::vector<Prepared> prep;
    prep.reserve(g.primitives.size());
    std::vector<bool> layerUsed(LAYER_ORDER.size(), false);
    std::vector<std::pair<std::string, std::string>> styles;
    auto useLayer = [&](const std::string& name) {
        for (size_t i = 0; i < LAYER_ORDER.size(); ++i)
            if (name == LAYER_ORDER[i]) layerUsed[i] = true;
    };
    for (const auto& p0 : g.primitives) {
        auto wavy = drawing::wavyPrimitive(p0);
        if (wavy) wavy->lineType = drawing::LineType::Wavy;
        const drawing::Primitive& p = wavy ? *wavy : p0;
        Prepared pr;
        if (p.kind == PrimitiveKind::Image) {
            prep.push_back({});
            continue;
        }
        pr.layer = layerOf(p);
        if (p.kind == PrimitiveKind::Text) {
            auto o = drawing::textOutline(p);
            if (!o) return o.error();
            bool any = false;
            for (const auto& c : o->contours) any = any || !c.empty();
            if (!any) {
                prep.push_back({});
                continue;
            }
            pr.outline = std::move(*o);
            if (p.text.find('\n') != std::string::npos) {
                auto tw = drawing::textWidth(p.text, p.height, p.font, p.styles);
                if (!tw) return tw.error();
                pr.width = *tw;
            }
            useLayer(pr.layer);
            useLayer(EDIT_LAYER);
            const std::string sn = styleName(p);
            bool known = false;
            for (const auto& st : styles) known = known || st.first == sn;
            if (!known) styles.emplace_back(sn, fontFile(p));
        } else if ((p.kind != PrimitiveKind::Line && p.kind != PrimitiveKind::Polyline) || p.points.size() >= 2) {
            useLayer(pr.layer);
        } else {
            prep.push_back({});
            continue;
        }
        prep.push_back(std::move(pr));
    }

    dxf::Tables tables;
    for (const auto& gl : GOST_LTYPES) tables.linetypes.push_back({gl.name, gl.description, drawing::dashPattern(gl.type)});
    for (size_t i = 0; i < LAYER_ORDER.size(); ++i)
        if (layerUsed[i]) {
            const bool edit = std::string_view(LAYER_ORDER[i]) == EDIT_LAYER;
            tables.layers.push_back({LAYER_ORDER[i], layerColor(LAYER_ORDER[i]), "Continuous", edit});
        }
    for (const auto& [name, file] : styles) tables.styles.push_back({name, file});
    auto emit = [&](dxf::File& file, size_t i) {
        dxf::Writer& w = file.w();
        auto begin = [&](const char* type, const std::string& layer) { file.entity(type, layer); };
        auto stroke = [&](const Primitive& p) {
            w.pair(6, ltypeName(p.lineType));
            w.integer(370, std::lround(drawing::lineWidthMm(p.weight) * 100));
        };
        auto wavy = drawing::wavyPrimitive(g.primitives[i]);
        if (wavy) wavy->lineType = drawing::LineType::Wavy;
        const Primitive& p = wavy ? *wavy : g.primitives[i];
        const Prepared& pr = prep[i];
        if (pr.layer.empty()) return;
        switch (p.kind) {
            case PrimitiveKind::Line:
                begin("LINE", pr.layer);
                stroke(p);
                w.pair(100, "AcDbLine");
                w.point(10, p.points[0]);
                w.point(11, p.points[1]);
                break;
            case PrimitiveKind::Polyline:
                if (p.closed && p.filled) {
                    begin("HATCH", pr.layer);
                    w.pair(100, "AcDbHatch");
                    w.point(10, Point2(0, 0));
                    w.number(210, 0), w.number(220, 0), w.number(230, 1);
                    w.pair(2, "SOLID");
                    w.integer(70, 1);
                    w.integer(71, 0);
                    w.integer(91, 1);
                    w.integer(92, 2);
                    w.integer(72, 0);
                    w.integer(73, 1);
                    w.integer(93, int(p.points.size()));
                    for (const auto& q : p.points) w.point(10, q, false);
                    w.integer(97, 0);
                    w.integer(75, 0);
                    w.integer(76, 1);
                    w.integer(98, 0);
                }
                begin("LWPOLYLINE", pr.layer);
                stroke(p);
                w.pair(100, "AcDbPolyline");
                w.integer(90, int(p.points.size()));
                w.integer(70, p.closed ? 1 : 0);
                for (const auto& q : p.points) w.point(10, q, false);
                break;
            case PrimitiveKind::Circle:
            case PrimitiveKind::Arc: {
                const bool full = p.kind == PrimitiveKind::Circle || dxf::sweep(p.start, p.end) >= TWO_PI - FULL_TURN_TOL;
                begin(full ? "CIRCLE" : "ARC", pr.layer);
                stroke(p);
                w.pair(100, "AcDbCircle");
                w.point(10, p.center);
                w.number(40, p.radius);
                if (!full) {
                    w.pair(100, "AcDbArc");
                    w.pair(50, dxf::degrees(p.start));
                    w.pair(51, dxf::degrees(p.start + dxf::sweep(p.start, p.end)));
                }
                break;
            }
            case PrimitiveKind::Text: {
                std::vector<std::vector<Vertex>> loops;
                for (const auto& c : pr.outline->contours) loops.push_back(contourVertices(c));
                for (const auto& group : hatchGroups(loops)) {
                    begin("HATCH", pr.layer);
                    w.pair(100, "AcDbHatch");
                    w.point(10, Point2(0, 0));
                    w.number(210, 0), w.number(220, 0), w.number(230, 1);
                    w.pair(2, "SOLID");
                    w.integer(70, 1);
                    w.integer(71, 0);
                    w.integer(91, int(group.size()));
                    for (size_t li : group) {
                        const auto& vs = loops[li];
                        w.integer(92, 2);
                        w.integer(72, 1);
                        w.integer(73, 1);
                        w.integer(93, int(vs.size()));
                        for (const auto& v : vs) {
                            w.point(10, v.p, false);
                            w.number(42, v.bulge);
                        }
                        w.integer(97, 0);
                    }
                    w.integer(75, 0);
                    w.integer(76, 1);
                    w.integer(98, 0);
                }
                int h = 0, v = 0;
                for (size_t a = 0, b; a < p.align.size(); a = b + 1) {
                    b = p.align.find(' ', a);
                    if (b == std::string::npos) b = p.align.size();
                    const std::string word = p.align.substr(a, b - a);
                    if (word == "left") h = 0;
                    else if (word == "center") h = 1;
                    else if (word == "right") h = 2;
                    else if (word == "bottom") v = 0;
                    else if (word == "middle") v = 2;
                    else if (word == "top") v = 3;
                }
                if (p.text.find('\n') != std::string::npos) {
                    const double dx = h == 0 ? 0 : h == 1 ? -pr.width / 2 : -pr.width;
                    const double dy = v == 0 ? 0 : v == 2 ? -p.height / 2 : -p.height;
                    const double ca = std::cos(p.angle), sa = std::sin(p.angle);
                    const Point2 local(dx, dy + p.height);
                    const Point2 at = p.position + Point2(ca * local.x() - sa * local.y(), sa * local.x() + ca * local.y());
                    begin("MTEXT", EDIT_LAYER);
                    w.pair(100, "AcDbMText");
                    w.point(10, at);
                    w.number(40, p.height);
                    w.number(41, 0);
                    w.integer(71, 1);
                    w.integer(72, 1);
                    std::string value = mtextValue(p.text);
                    while (value.size() > MTEXT_CHUNK) {
                        size_t cut = MTEXT_CHUNK;
                        while (cut > 0 && (static_cast<unsigned char>(value[cut]) & 0xC0) == 0x80) --cut;
                        w.pair(3, value.substr(0, cut));
                        value.erase(0, cut);
                    }
                    w.pair(1, value);
                    w.pair(7, styleName(p));
                    w.point(11, Point2(ca, sa));
                    w.integer(73, 2);
                    w.number(44, font::TEXT_LINE_SPACING / MTEXT_DEFAULT_SPACING);
                    break;
                }
                begin("TEXT", EDIT_LAYER);
                w.pair(100, "AcDbText");
                w.point(10, p.position);
                w.number(40, p.height);
                w.pair(1, dxfText(p.text));
                w.pair(50, dxf::degrees(p.angle));
                if (p.slant != 0) w.pair(51, dxf::degrees(std::atan(p.slant)));
                w.pair(7, styleName(p));
                w.integer(72, h);
                w.point(11, p.position);
                w.pair(100, "AcDbText");
                w.integer(73, v);
                break;
            }
        }
    };
    auto titleBlock = [&](size_t i) { return paperSpace && g.primitives[i].role == "titleBlock" && !prep[i].layer.empty(); };
    bool anyTitle = false;
    for (size_t i = 0; i < g.primitives.size(); ++i) anyTitle = anyTitle || titleBlock(i);
    dxf::PaperSpace ps;
    if (anyTitle) {
        ps.blockName = TITLE_BLOCK;
        ps.writeBlock = [&](dxf::File& f) {
            for (size_t i = 0; i < g.primitives.size(); ++i)
                if (titleBlock(i)) emit(f, i);
        };
    }
    dxf::File file(g.width, g.height, tables, paperSpace ? &ps : nullptr);
    bool inserted = false;
    for (size_t i = 0; i < g.primitives.size(); ++i) {
        if (!titleBlock(i)) {
            emit(file, i);
            continue;
        }
        if (inserted) continue;
        inserted = true;
        file.entity("INSERT", "TITLEBLOCK");
        file.w().pair(100, "AcDbBlockReference");
        file.w().pair(2, TITLE_BLOCK);
        file.w().point(10, Point2(0, 0));
    }
    return file.finish();
}

}
