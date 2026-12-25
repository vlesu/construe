// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "io_sheet/vector_file.h"
#include "base_geom/constants.h"
#include "vector_geom.h"

#include "base_util/charconv.h"
#include "base_util/strings.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <string_view>

namespace construe::exchange {

namespace {

constexpr double DEG = PI / 180;
constexpr int DXF_INSERT_DEPTH = 32;
constexpr double DXF_TANGENT_TOL = 1e-6;
constexpr double DXF_PLANE_TOL = 1e-9;
constexpr double DXF_FULL_TURN_TOL = 1e-9;

struct Pair {
    int code = 0;
    std::string value;
    size_t line = 0;
};

Error parseError(size_t line, const std::string& what) {
    return Error("IO_DXF_PARSE").with("line", double(line)).with("detail", what);
}

constexpr char16_t CP1251[128] = {
    0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021, 0x20AC, 0x2030, 0x0409, 0x2039, 0x040A, 0x040C, 0x040B, 0x040F,
    0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0,      0x2122, 0x0459, 0x203A, 0x045A, 0x045C, 0x045B, 0x045F,
    0x00A0, 0x040E, 0x045E, 0x0408, 0x00A4, 0x0490, 0x00A6, 0x00A7, 0x0401, 0x00A9, 0x0404, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x0407,
    0x00B0, 0x00B1, 0x0406, 0x0456, 0x0491, 0x00B5, 0x00B6, 0x00B7, 0x0451, 0x2116, 0x0454, 0x00BB, 0x0458, 0x0405, 0x0455, 0x0457,
    0x0410, 0x0411, 0x0412, 0x0413, 0x0414, 0x0415, 0x0416, 0x0417, 0x0418, 0x0419, 0x041A, 0x041B, 0x041C, 0x041D, 0x041E, 0x041F,
    0x0420, 0x0421, 0x0422, 0x0423, 0x0424, 0x0425, 0x0426, 0x0427, 0x0428, 0x0429, 0x042A, 0x042B, 0x042C, 0x042D, 0x042E, 0x042F,
    0x0430, 0x0431, 0x0432, 0x0433, 0x0434, 0x0435, 0x0436, 0x0437, 0x0438, 0x0439, 0x043A, 0x043B, 0x043C, 0x043D, 0x043E, 0x043F,
    0x0440, 0x0441, 0x0442, 0x0443, 0x0444, 0x0445, 0x0446, 0x0447, 0x0448, 0x0449, 0x044A, 0x044B, 0x044C, 0x044D, 0x044E, 0x044F};
constexpr char16_t CP1252_LOW[32] = {0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
                                     0x2039, 0x0152, 0,      0x017D, 0,      0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
                                     0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178};

enum class Encoding { Utf8, Cp1251, Cp1252 };

std::string decodeText(const std::string& raw, Encoding enc) {
    std::string s;
    if (enc == Encoding::Utf8) {
        s = raw;
    } else {
        for (unsigned char b : raw) {
            if (b < 0x80) {
                s.push_back(char(b));
                continue;
            }
            char16_t cp = enc == Encoding::Cp1251 ? CP1251[b - 0x80] : (b < 0xA0 ? CP1252_LOW[b - 0x80] : char16_t(b));
            appendUtf8(s, cp ? cp : 0xFFFD);
        }
    }
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 6 < s.size() && (s[i + 1] == 'U' || s[i + 1] == 'u') && s[i + 2] == '+') {
            const std::string hex = s.substr(i + 3, 4);
            char* end = nullptr;
            const long v = std::strtol(hex.c_str(), &end, 16);
            if (end == hex.c_str() + 4) {
                appendUtf8(out, std::uint64_t(v));
                i += 6;
                continue;
            }
        }
        if (s[i] == '%' && i + 2 < s.size() && s[i + 1] == '%') {
            const char c = char(std::tolower(static_cast<unsigned char>(s[i + 2])));
            const char32_t sym = c == 'c' ? U'\u2300' : c == 'd' ? U'\u00B0' : c == 'p' ? U'\u00B1' : c == '%' ? U'%' : 0;
            if (sym) {
                appendUtf8(out, sym);
                i += 2;
                continue;
            }
        }
        out.push_back(s[i]);
    }
    return out;
}

std::string plainMtext(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '{' || c == '}') continue;
        if (c != '\\' || i + 1 >= s.size()) {
            out.push_back(c);
            continue;
        }
        const char k = s[++i];
        if (k == 'P') {
            out.push_back('\n');
        } else if (k == '~') {
            out.push_back(' ');
        } else if (k == '\\' || k == '{' || k == '}') {
            out.push_back(k);
        } else if (std::string_view("ACFfHQTWSp").find(k) != std::string_view::npos) {
            const size_t e = s.find(';', i);
            if (k == 'S' && e != std::string::npos) out += s.substr(i + 1, e - i - 1);
            i = e == std::string::npos ? s.size() : e;
        }
    }
    return out;
}

double num(const Pair& p) {
    double v = 0;
    const std::string t = trim(p.value);
    if (parseDouble(t.data(), t.data() + t.size(), v).ec != std::errc()) return 0;
    return v;
}

struct Entity {
    std::string type;
    std::vector<Pair> pairs;
    size_t line = 0;
    const Pair* first(int code) const {
        for (const auto& p : pairs)
            if (p.code == code) return &p;
        return nullptr;
    }
    double get(int code, double def = 0) const {
        const Pair* p = first(code);
        return p ? num(*p) : def;
    }
    std::string str(int code) const {
        const Pair* p = first(code);
        return p ? p->value : std::string();
    }
    std::vector<double> all(int code) const {
        std::vector<double> out;
        for (const auto& p : pairs)
            if (p.code == code) out.push_back(num(p));
        return out;
    }
};

struct Block {
    Point2 base = Point2::Zero();
    std::vector<Entity> entities;
};

class Reader {
public:
    explicit Reader(std::vector<Pair> pairs) : pairs_(std::move(pairs)) {}
    Result<VectorDrawing> run();

private:
    std::vector<Pair> pairs_;
    size_t at_ = 0;
    Encoding enc_ = Encoding::Utf8;
    std::map<std::string, Block> blocks_;
    VectorDrawing out_;

    std::string text(const std::string& raw) const { return decodeText(raw, enc_); }
    std::string layerOf(const Entity& e, const std::string& inherited) const {
        const std::string l = text(e.str(8));
        if (l.empty() || (l == "0" && !inherited.empty())) return inherited.empty() ? "0" : inherited;
        return l;
    }
    void skip(const std::string& what) { ++out_.skipped[what]; }
    Status header();
    void tables();
    std::vector<Entity> entities(const char* end);
    void emit(const std::vector<Entity>& list, const vec::Affine& m, const std::string& layer, std::vector<std::string>& stack);
    void entity(const Entity& e, const vec::Affine& m, const std::string& layer, std::vector<std::string>& stack);
    void add(VectorCurve c, const vec::Affine& m, const std::string& layer);
    void polyline(const std::vector<Point2>& pts, const std::vector<double>& bulges, bool closed, const vec::Affine& m,
                  const std::string& layer, const std::string& type);
    std::optional<vec::Affine> ocs(const Entity& e);
};

std::optional<vec::Affine> Reader::ocs(const Entity& e) {
    const double nx = e.get(210, 0), ny = e.get(220, 0), nz = e.get(230, 1);
    const double n = std::sqrt(nx * nx + ny * ny + nz * nz);
    if (n == 0 || std::abs(nx) / n > DXF_PLANE_TOL || std::abs(ny) / n > DXF_PLANE_TOL) return std::nullopt;
    return nz > 0 ? vec::Affine{} : vec::scale(-1, 1);
}

Status Reader::header() {
    std::string version, codepage;
    while (at_ < pairs_.size() && !(pairs_[at_].code == 0 && pairs_[at_].value == "ENDSEC")) {
        const Pair& p = pairs_[at_++];
        if (p.code != 9) continue;
        const std::string name = p.value;
        if (at_ >= pairs_.size()) break;
        const Pair& v = pairs_[at_];
        if (name == "$ACADVER") version = trim(v.value);
        if (name == "$DWGCODEPAGE") codepage = trim(v.value);
        if (name == "$INSUNITS") {
            static const std::map<int, double> UNITS = {{1, 25.4}, {2, 304.8}, {3, 1609344}, {4, 1},     {5, 10},
                                                        {6, 1000}, {7, 1e6},   {8, 2.54e-5}, {9, 0.0254}, {10, 914.4},
                                                        {13, 1e-3}, {14, 100}};
            const auto it = UNITS.find(int(num(v)));
            if (it != UNITS.end()) out_.unitMm = it->second, out_.unitsFromFile = true;
        }
    }
    const bool utf8 = version.size() == 6 && version.compare(0, 2, "AC") == 0 && std::atoi(version.c_str() + 2) >= 1021;
    if (!utf8) {
        std::string cp;
        for (char c : codepage) cp.push_back(char(std::toupper(static_cast<unsigned char>(c))));
        if (cp.find("1251") != std::string::npos) enc_ = Encoding::Cp1251;
        else if (cp.find("1252") != std::string::npos || cp.find("ISO8859_1") != std::string::npos) enc_ = Encoding::Cp1252;
    }
    return okStatus();
}

void Reader::tables() {
    while (at_ < pairs_.size() && !(pairs_[at_].code == 0 && pairs_[at_].value == "ENDSEC")) {
        if (pairs_[at_].code == 0 && pairs_[at_].value == "LAYER") {
            ++at_;
            VectorLayer layer;
            int color = 7, flags = 0;
            while (at_ < pairs_.size() && pairs_[at_].code != 0) {
                const Pair& p = pairs_[at_++];
                if (p.code == 2) layer.name = text(p.value);
                if (p.code == 62) color = int(num(p));
                if (p.code == 70) flags = int(num(p));
            }
            layer.visible = color >= 0 && !(flags & 1);
            if (!layer.name.empty()) out_.layers.push_back(layer);
            continue;
        }
        ++at_;
    }
}

std::vector<Entity> Reader::entities(const char* end) {
    std::vector<Entity> out;
    while (at_ < pairs_.size()) {
        const Pair& head = pairs_[at_];
        if (head.code != 0) {
            ++at_;
            continue;
        }
        if (head.value == end || head.value == "ENDSEC" || head.value == "EOF") break;
        Entity e;
        e.type = head.value;
        e.line = head.line;
        ++at_;
        while (at_ < pairs_.size() && pairs_[at_].code != 0) e.pairs.push_back(pairs_[at_++]);
        out.push_back(std::move(e));
    }
    return out;
}

void Reader::add(VectorCurve c, const vec::Affine& m, const std::string& layer) {
    if (!vec::transform(c, m)) {
        skip("degenerate");
        return;
    }
    c.layer = layer;
    out_.curves.push_back(std::move(c));
}

void Reader::polyline(const std::vector<Point2>& pts, const std::vector<double>& bulges, bool closed, const vec::Affine& m,
                      const std::string& layer, const std::string& type) {
    const size_t n = pts.size();
    if (n < 2) {
        skip(type + ":empty");
        return;
    }
    struct Seg {
        size_t index;
        Point2 dirStart, dirEnd;
    };
    std::vector<Seg> segs;
    const size_t count = closed ? n : n - 1;
    for (size_t i = 0; i < count; ++i) {
        const Point2 a = pts[i], b = pts[(i + 1) % n];
        const double bulge = i < bulges.size() ? bulges[i] : 0;
        const Point2 chord = b - a;
        const double L = chord.norm();
        if (L < 1e-12) continue;
        VectorCurve c;
        Point2 d0, d1;
        if (std::abs(bulge) < 1e-12) {
            c.kind = VectorKind::Line;
            c.points = {a, b};
            d0 = d1 = chord / L;
        } else {
            const Point2 left(-chord.y() / L, chord.x() / L);
            const Point2 center = (a + b) / 2 + left * (L / 2) * (1 - bulge * bulge) / (2 * bulge);
            c.kind = VectorKind::Arc;
            c.center = center;
            c.r = (a - center).norm();
            const double aa = std::atan2(a.y() - center.y(), a.x() - center.x());
            const double ab = std::atan2(b.y() - center.y(), b.x() - center.x());
            const Point2 ra = (a - center).normalized(), rb = (b - center).normalized();
            if (bulge > 0) {
                c.a0 = vec::norm2pi(aa), c.a1 = vec::norm2pi(ab);
                d0 = Point2(-ra.y(), ra.x()), d1 = Point2(-rb.y(), rb.x());
            } else {
                c.a0 = vec::norm2pi(ab), c.a1 = vec::norm2pi(aa);
                d0 = Point2(ra.y(), -ra.x()), d1 = Point2(rb.y(), -rb.x());
            }
        }
        const size_t before = out_.curves.size();
        add(c, m, layer);
        if (out_.curves.size() > before) segs.push_back({before, d0, d1});
    }
    auto isArc = [&](size_t k) { return out_.curves[segs[k].index].kind != VectorKind::Line; };
    auto smooth = [&](size_t k, size_t l) {
        if (!isArc(k) && !isArc(l)) return;
        const double cross = segs[k].dirEnd.x() * segs[l].dirStart.y() - segs[k].dirEnd.y() * segs[l].dirStart.x();
        if (std::abs(cross) < DXF_TANGENT_TOL && segs[k].dirEnd.dot(segs[l].dirStart) > 0)
            out_.tangents.emplace_back(segs[k].index, segs[l].index);
    };
    for (size_t k = 0; k + 1 < segs.size(); ++k) smooth(k, k + 1);
    if (closed && segs.size() > 2) smooth(segs.size() - 1, 0);
}

void Reader::emit(const std::vector<Entity>& list, const vec::Affine& m, const std::string& layer, std::vector<std::string>& stack) {
    for (size_t i = 0; i < list.size(); ++i) {
        const Entity& e = list[i];
        if (e.type == "POLYLINE") {
            std::vector<Point2> pts;
            std::vector<double> bulges;
            size_t j = i + 1;
            for (; j < list.size() && list[j].type == "VERTEX"; ++j) {
                pts.emplace_back(list[j].get(10), list[j].get(20));
                bulges.push_back(list[j].get(42));
            }
            if (j < list.size() && list[j].type == "SEQEND") ++j;
            i = j - 1;
            const int flags = int(e.get(70));
            if (flags & (8 | 16 | 64)) {
                skip("POLYLINE:3d");
                continue;
            }
            const auto o = ocs(e);
            if (!o) {
                skip("POLYLINE:plane");
                continue;
            }
            polyline(pts, bulges, flags & 1, o->then(m), layerOf(e, layer), "POLYLINE");
            continue;
        }
        entity(e, m, layer, stack);
    }
}

void Reader::entity(const Entity& e, const vec::Affine& m, const std::string& inherited, std::vector<std::string>& stack) {
    const std::string layer = layerOf(e, inherited);
    if (int(e.get(60)) == 1) {
        skip(e.type + ":invisible");
        return;
    }
    const std::string& t = e.type;
    if (t == "LINE") {
        VectorCurve c;
        c.points = {Point2(e.get(10), e.get(20)), Point2(e.get(11), e.get(21))};
        if ((c.points[1] - c.points[0]).norm() < 1e-12) return skip("LINE:zero");
        return add(c, m, layer);
    }
    if (t == "POINT") {
        VectorCurve c;
        c.kind = VectorKind::Point;
        c.points = {Point2(e.get(10), e.get(20))};
        return add(c, m, layer);
    }
    if (t == "CIRCLE" || t == "ARC") {
        const auto o = ocs(e);
        if (!o) return skip(t + ":plane");
        VectorCurve c;
        c.center = Point2(e.get(10), e.get(20));
        c.r = e.get(40);
        if (!(c.r > 0)) return skip(t + ":zero");
        c.kind = VectorKind::Circle;
        if (t == "ARC") {
            c.a0 = vec::norm2pi(e.get(50) * DEG);
            c.a1 = vec::norm2pi(e.get(51) * DEG);
            const double sweep = vec::norm2pi(c.a1 - c.a0);
            if (sweep > DXF_FULL_TURN_TOL && sweep < 2 * PI - DXF_FULL_TURN_TOL) c.kind = VectorKind::Arc;
            else c.a0 = c.a1 = 0;
        }
        return add(c, o->then(m), layer);
    }
    if (t == "ELLIPSE") {
        const auto o = ocs(e);
        if (!o) return skip(t + ":plane");
        const Point2 major(e.get(11), e.get(21));
        VectorCurve c;
        c.center = Point2(e.get(10), e.get(20));
        c.rx = major.norm();
        c.ry = c.rx * e.get(40, 1);
        if (!(c.rx > 0) || !(c.ry > 0)) return skip(t + ":zero");
        c.angle = vec::norm2pi(std::atan2(major.y(), major.x()));
        c.a0 = vec::norm2pi(e.get(41, 0));
        c.a1 = vec::norm2pi(e.get(42, 2 * PI));
        const double sweep = vec::norm2pi(c.a1 - c.a0);
        c.kind = sweep > DXF_FULL_TURN_TOL && sweep < 2 * PI - DXF_FULL_TURN_TOL ? VectorKind::EllipseArc : VectorKind::Ellipse;
        if (c.kind == VectorKind::Ellipse) c.a0 = c.a1 = 0;
        vec::Affine w;
        if (e.get(230, 1) < 0) {
            const vec::Affine back = vec::translate(-c.center.x(), -c.center.y()).then(vec::rotate(-c.angle));
            const vec::Affine forth = vec::rotate(c.angle).then(vec::translate(c.center.x(), c.center.y()));
            w = back.then(vec::scale(1, -1)).then(forth);
        }
        return add(c, w.then(m), layer);
    }
    if (t == "LWPOLYLINE") {
        const auto o = ocs(e);
        if (!o) return skip(t + ":plane");
        std::vector<Point2> pts;
        std::vector<double> bulges;
        for (const auto& p : e.pairs) {
            if (p.code == 10) pts.emplace_back(num(p), 0), bulges.push_back(0);
            else if (p.code == 20 && !pts.empty()) pts.back().y() = num(p);
            else if (p.code == 42 && !bulges.empty()) bulges.back() = num(p);
        }
        return polyline(pts, bulges, int(e.get(70)) & 1, o->then(m), layer, t);
    }
    if (t == "SPLINE") {
        const int flags = int(e.get(70)), degree = int(e.get(71));
        const auto xs = e.all(10), ys = e.all(20), fx = e.all(11), fy = e.all(21);
        std::vector<double> U = e.all(40), w = e.all(41);
        VectorCurve c;
        if (xs.empty() && fx.size() >= 2 && fx.size() == fy.size()) {
            c.kind = VectorKind::FitSpline;
            for (size_t i = 0; i < fx.size(); ++i) c.points.emplace_back(fx[i], fy[i]);
            c.periodic = flags & 1;
            if (c.periodic && c.points.size() > 1 && (c.points.front() - c.points.back()).norm() < 1e-12) c.points.pop_back();
            return add(c, m, layer);
        }
        const size_t n = xs.size();
        if (n < 2 || ys.size() != n || degree < 1 || U.size() != n + size_t(degree) + 1 || (!w.empty() && w.size() != n))
            return skip("SPLINE:form");
        for (size_t i = 0; i + 1 < U.size(); ++i)
            if (U[i + 1] < U[i]) return skip("SPLINE:form");
        for (size_t i = 0; i < n; ++i) c.points.emplace_back(xs[i], ys[i]);
        if (!w.empty()) {
            bool ones = true;
            for (double x : w) {
                if (!(x > 0)) return skip("SPLINE:form");
                ones = ones && std::abs(x - 1) < 1e-15;
            }
            if (!ones) c.weights = w;
        }
        const size_t p = size_t(degree);
        auto compress = [&](const std::vector<double>& flat) {
            c.knots.clear(), c.mults.clear();
            for (double u : flat) {
                if (!c.knots.empty() && std::abs(u - c.knots.back()) <= 1e-12 * std::max(1.0, std::abs(u))) ++c.mults.back();
                else c.knots.push_back(u), c.mults.push_back(1);
            }
        };
        c.kind = VectorKind::BSpline;
        c.degree = degree;
        compress(U);
        const bool clamped = c.mults.size() >= 2 && c.mults.front() == degree + 1 && c.mults.back() == degree + 1;
        bool inner = true;
        for (size_t i = 1; i + 1 < c.mults.size(); ++i) inner = inner && c.mults[i] <= degree;
        if (clamped && inner) return add(c, m, layer);
        if ((flags & 2) && n > 2 * p) {
            bool wraps = true;
            for (size_t i = 0; i < p; ++i) wraps = wraps && (c.points[n - p + i] - c.points[i]).norm() < 1e-9;
            const size_t m0 = n - p;
            std::vector<double> k(U.begin() + long(p), U.begin() + long(p + m0 + 1));
            const double T = k.back() - k.front();
            for (size_t i = 0; wraps && i < U.size(); ++i) {
                const long j = long(i) - long(p);
                const long q = (j % long(m0) + long(m0)) % long(m0);
                const double expect = k[size_t(q)] + double((j - q) / long(m0)) * T;
                wraps = std::abs(U[i] - expect) <= 1e-9 * std::max(1.0, std::abs(expect));
            }
            if (wraps && T > 0) {
                c.points.resize(m0);
                if (!c.weights.empty()) c.weights.resize(m0);
                compress(k);
                c.periodic = true;
                inner = true;
                for (int mu : c.mults) inner = inner && mu <= degree;
                if (inner && c.mults.front() == c.mults.back()) return add(c, m, layer);
            }
        }
        return skip("SPLINE:form");
    }
    if (t == "TEXT" || t == "MTEXT") {
        const auto o = ocs(e);
        if (!o && t == "TEXT") return skip(t + ":plane");
        VectorCurve c;
        c.kind = VectorKind::Text;
        c.points = {Point2(e.get(10), e.get(20))};
        c.height = e.get(40);
        if (t == "TEXT") {
            c.text = text(e.str(1));
            c.angle = vec::norm2pi(e.get(50) * DEG);
        } else {
            std::string raw;
            for (const auto& p : e.pairs)
                if (p.code == 3) raw += p.value;
            raw += e.str(1);
            c.text = plainMtext(text(raw));
            if (e.first(11)) c.angle = vec::norm2pi(std::atan2(e.get(21), e.get(11)));
            else c.angle = vec::norm2pi(e.get(50) * DEG);
        }
        while (!c.text.empty() && c.text.back() == '\n') c.text.pop_back();
        std::string clean;
        for (unsigned char ch : c.text)
            if (ch >= 32 || ch == '\n') clean.push_back(char(ch));
        c.text = clean;
        if (c.text.empty() || !(c.height > 0)) return skip(t + ":empty");
        return add(c, (o ? *o : vec::Affine{}).then(m), layer);
    }
    if (t == "INSERT") {
        const std::string name = text(e.str(2));
        const auto b = blocks_.find(name);
        if (b == blocks_.end()) return skip("INSERT:block");
        if (int(stack.size()) >= DXF_INSERT_DEPTH || std::find(stack.begin(), stack.end(), name) != stack.end())
            return skip("INSERT:cycle");
        const auto o = ocs(e);
        if (!o) return skip(t + ":plane");
        const double sx = e.get(41, 1), sy = e.get(42, 1), rot = e.get(50) * DEG;
        const int cols = std::max(1, int(e.get(70, 1))), rows = std::max(1, int(e.get(71, 1)));
        const double dx = e.get(44), dy = e.get(45);
        const Point2 at(e.get(10), e.get(20));
        stack.push_back(name);
        for (int r = 0; r < rows; ++r)
            for (int k = 0; k < cols; ++k) {
                const Point2 off = vec::rotate(rot).A * Point2(k * dx, r * dy);
                const vec::Affine place = vec::translate(-b->second.base.x(), -b->second.base.y())
                                              .then(vec::scale(sx, sy))
                                              .then(vec::rotate(rot))
                                              .then(vec::translate(at.x() + off.x(), at.y() + off.y()));
                emit(b->second.entities, place.then(*o).then(m), layer, stack);
            }
        stack.pop_back();
        return;
    }
    skip(t);
}

Result<VectorDrawing> Reader::run() {
    std::vector<Entity> model;
    bool any = false;
    while (at_ < pairs_.size()) {
        const Pair& p = pairs_[at_];
        if (p.code == 0 && p.value == "EOF") break;
        if (p.code != 0 || p.value != "SECTION") {
            ++at_;
            continue;
        }
        if (++at_ >= pairs_.size() || pairs_[at_].code != 2) return parseError(p.line, "SECTION without a name");
        const std::string name = pairs_[at_++].value;
        any = true;
        if (name == "HEADER") {
            if (auto s = header(); !s) return s.error();
        } else if (name == "TABLES") {
            tables();
        } else if (name == "BLOCKS") {
            while (at_ < pairs_.size() && !(pairs_[at_].code == 0 && pairs_[at_].value == "ENDSEC")) {
                if (pairs_[at_].code == 0 && pairs_[at_].value == "BLOCK") {
                    ++at_;
                    std::string bname;
                    Block b;
                    while (at_ < pairs_.size() && pairs_[at_].code != 0) {
                        const Pair& q = pairs_[at_++];
                        if (q.code == 2) bname = text(q.value);
                        if (q.code == 10) b.base.x() = num(q);
                        if (q.code == 20) b.base.y() = num(q);
                    }
                    b.entities = entities("ENDBLK");
                    if (at_ < pairs_.size()) ++at_;
                    while (at_ < pairs_.size() && pairs_[at_].code != 0) ++at_;
                    blocks_[bname] = std::move(b);
                    continue;
                }
                ++at_;
            }
        } else if (name == "ENTITIES") {
            model = entities("ENDSEC");
        }
        while (at_ < pairs_.size() && !(pairs_[at_].code == 0 && pairs_[at_].value == "ENDSEC")) ++at_;
        if (at_ >= pairs_.size()) return parseError(p.line, "section " + name + " without ENDSEC");
        ++at_;
    }
    if (!any) return parseError(pairs_.empty() ? 1 : pairs_.front().line, "no SECTION");
    std::vector<std::string> stack;
    emit(model, vec::Affine{}, std::string(), stack);
    return std::move(out_);
}

}

Result<VectorDrawing> readDxf(const std::string& bytes) {
    if (bytes.compare(0, 18, "AutoCAD Binary DXF") == 0) return Error("IO_DXF_BINARY");
    if (bytes.size() >= 6 && bytes.compare(0, 4, "AC10") == 0 && std::isdigit(static_cast<unsigned char>(bytes[4])))
        return Error("IO_DWG");
    std::vector<Pair> pairs;
    size_t i = bytes.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0, line = 1;
    auto next = [&](std::string& out) {
        if (i >= bytes.size()) return false;
        size_t e = bytes.find('\n', i);
        if (e == std::string::npos) e = bytes.size();
        out = bytes.substr(i, e - i);
        if (!out.empty() && out.back() == '\r') out.pop_back();
        i = e + 1;
        return true;
    };
    std::string code, value;
    while (next(code)) {
        const size_t codeLine = line++;
        const std::string c = trim(code);
        if (c.empty() && i >= bytes.size()) break;
        if (!next(value)) return parseError(codeLine, "a code without a value");
        ++line;
        char* end = nullptr;
        const long v = std::strtol(c.c_str(), &end, 10);
        if (c.empty() || *end != 0) return parseError(codeLine, "not a group code: " + c.substr(0, 20));
        pairs.push_back({int(v), value, codeLine});
    }
    if (pairs.empty()) return parseError(1, "empty file");
    return Reader(std::move(pairs)).run();
}

}
