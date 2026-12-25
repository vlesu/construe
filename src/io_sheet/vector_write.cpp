// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "io_sheet/vector_file.h"
#include "base_geom/constants.h"

#include "dxf_writer.h"
#include "file_write.h"
#include "vector_geom.h"

#include "base_util/files.h"
#include "base_util/strings.h"
#include "base_util/xml.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>

namespace construe::exchange {

namespace {

constexpr double VECTOR_SVG_MARGIN = 1;
constexpr int VECTOR_SVG_SPLINE_SEGMENTS = 64;
const char* const VECTOR_LAYER = "SKETCH";

std::string ext(const std::string& path) {
    const std::string name = fileNameU8(path);
    const size_t d = name.rfind('.');
    std::string e = d == std::string::npos ? std::string() : name.substr(d + 1);
    for (char& c : e) c = char(std::tolower(static_cast<unsigned char>(c)));
    return e;
}

Point2 onEllipse(const VectorCurve& c, double t) {
    const double ca = std::cos(c.angle), sa = std::sin(c.angle);
    const Point2 l(c.rx * std::cos(t), c.ry * std::sin(t));
    return c.center + Point2(ca * l.x() - sa * l.y(), sa * l.x() + ca * l.y());
}

struct Flat {
    std::vector<double> U, w;
    std::vector<Point2> poles;
};
Flat flatten(const VectorCurve& c) {
    Flat f;
    const size_t p = size_t(std::max(1, c.degree));
    if (!c.periodic) {
        for (size_t i = 0; i < c.knots.size(); ++i) f.U.insert(f.U.end(), size_t(c.mults[i]), c.knots[i]);
        f.poles = c.points;
        f.w = c.weights;
        return f;
    }
    const size_t n = c.points.size();
    std::vector<double> k;
    for (size_t i = 0; i + 1 < c.knots.size(); ++i) k.insert(k.end(), size_t(c.mults[i]), c.knots[i]);
    const double T = c.knots.back() - c.knots.front();
    for (size_t i = 0; i <= n + 2 * p; ++i) {
        const long j = long(i) - long(p);
        const long q = (j % long(n) + long(n)) % long(n);
        f.U.push_back(k[size_t(q)] + double((j - q) / long(n)) * T);
    }
    for (size_t i = 0; i < n + p; ++i) {
        f.poles.push_back(c.points[i % n]);
        if (!c.weights.empty()) f.w.push_back(c.weights[i % n]);
    }
    return f;
}

std::vector<Point2> sampled(const VectorCurve& c) {
    const Flat f = flatten(c);
    const int p = std::max(1, c.degree);
    const size_t n = f.poles.size();
    std::vector<Point2> out;
    auto at = [&](double u) {
        size_t s = size_t(p);
        while (s + 1 < n && f.U[s + 1] <= u) ++s;
        std::vector<Eigen::Vector3d> d;
        for (int j = 0; j <= p; ++j) {
            const size_t i = s - size_t(p) + size_t(j);
            const double w = f.w.empty() ? 1 : f.w[i];
            d.emplace_back(f.poles[i].x() * w, f.poles[i].y() * w, w);
        }
        for (int r = 1; r <= p; ++r)
            for (int j = p; j >= r; --j) {
                const size_t i = s - size_t(p) + size_t(j);
                const double den = f.U[i + size_t(p) + 1 - size_t(r)] - f.U[i];
                const double a = den > 0 ? (u - f.U[i]) / den : 0;
                d[size_t(j)] = (1 - a) * d[size_t(j) - 1] + a * d[size_t(j)];
            }
        const Eigen::Vector3d q = d[size_t(p)];
        return Point2(q.x() / q.z(), q.y() / q.z());
    };
    const double a = f.U[size_t(p)], b = f.U[n];
    std::vector<double> spans;
    for (size_t i = size_t(p); i <= n; ++i)
        if (spans.empty() || f.U[i] > spans.back()) spans.push_back(f.U[i]);
    for (size_t s = 0; s + 1 < spans.size(); ++s)
        for (int k = 0; k < VECTOR_SVG_SPLINE_SEGMENTS; ++k)
            out.push_back(at(spans[s] + (spans[s + 1] - spans[s]) * k / VECTOR_SVG_SPLINE_SEGMENTS));
    out.push_back(at(std::min(b, std::nextafter(b, a))));
    if (c.periodic) out.push_back(out.front());
    return out;
}

void box(const std::vector<VectorCurve>& curves, Point2& lo, Point2& hi) {
    lo = Point2::Constant(std::numeric_limits<double>::infinity());
    hi = -lo;
    auto add = [&](const Point2& p) { lo = lo.cwiseMin(p), hi = hi.cwiseMax(p); };
    for (const auto& c : curves) {
        for (const auto& p : c.points) add(p);
        if (c.kind == VectorKind::Circle || c.kind == VectorKind::Arc) add(c.center - Point2(c.r, c.r)), add(c.center + Point2(c.r, c.r));
        if (c.kind == VectorKind::Ellipse || c.kind == VectorKind::EllipseArc) {
            const double r = std::max(c.rx, c.ry);
            add(c.center - Point2(r, r)), add(c.center + Point2(r, r));
        }
    }
    if (!std::isfinite(lo.x())) lo = hi = Point2::Zero();
}

std::string n6(double x) { return dxf::num(x); }

}

std::string vectorDxf(const std::vector<VectorCurve>& curves) {
    Point2 lo, hi;
    box(curves, lo, hi);
    dxf::Tables tables;
    tables.layers.push_back({VECTOR_LAYER});
    dxf::File file(std::max(hi.x(), 0.0), std::max(hi.y(), 0.0), tables);
    dxf::Writer& w = file.w();
    for (const auto& c : curves) {
        switch (c.kind) {
            case VectorKind::Point:
                file.entity("POINT", VECTOR_LAYER);
                w.pair(100, "AcDbPoint");
                w.point(10, c.points.at(0));
                break;
            case VectorKind::Line:
                file.entity("LINE", VECTOR_LAYER);
                w.pair(100, "AcDbLine");
                w.point(10, c.points.at(0));
                w.point(11, c.points.at(1));
                break;
            case VectorKind::Circle:
            case VectorKind::Arc:
                file.entity(c.kind == VectorKind::Arc ? "ARC" : "CIRCLE", VECTOR_LAYER);
                w.pair(100, "AcDbCircle");
                w.point(10, c.center);
                w.number(40, c.r);
                if (c.kind == VectorKind::Arc) {
                    w.pair(100, "AcDbArc");
                    w.pair(50, dxf::degrees(c.a0));
                    w.pair(51, dxf::degrees(c.a1));
                }
                break;
            case VectorKind::Ellipse:
            case VectorKind::EllipseArc: {
                const bool swap = c.ry > c.rx;
                const double a = swap ? c.angle + PI / 2 : c.angle, R = swap ? c.ry : c.rx, ratio = swap ? c.rx / c.ry : c.ry / c.rx;
                file.entity("ELLIPSE", VECTOR_LAYER);
                w.pair(100, "AcDbEllipse");
                w.point(10, c.center);
                w.point(11, Point2(R * std::cos(a), R * std::sin(a)));
                w.pair(40, dxf::num(ratio, 12));
                const double s = c.kind == VectorKind::Ellipse ? 0 : vec::norm2pi(c.a0 - (swap ? PI / 2 : 0));
                double e = c.kind == VectorKind::Ellipse ? 2 * PI : vec::norm2pi(c.a1 - (swap ? PI / 2 : 0));
                if (c.kind == VectorKind::EllipseArc && e <= s) e += 2 * PI;
                w.pair(41, dxf::num(s, 12));
                w.pair(42, dxf::num(e, 12));
                break;
            }
            case VectorKind::Bezier:
            case VectorKind::BSpline:
            case VectorKind::FitSpline: {
                VectorCurve b = c;
                if (c.kind != VectorKind::BSpline) {
                    b.degree = int(c.points.size()) - 1;
                    b.knots = {0, 1};
                    b.mults = {int(c.points.size()), int(c.points.size())};
                    b.periodic = false;
                }
                const Flat f = flatten(b);
                const bool rational = !f.w.empty();
                file.entity("SPLINE", VECTOR_LAYER);
                w.pair(100, "AcDbSpline");
                w.integer(70, 8 | (rational ? 4 : 0) | (b.periodic ? 1 | 2 : 0));
                w.integer(71, b.degree);
                w.integer(72, long(f.U.size()));
                w.integer(73, long(f.poles.size()));
                w.integer(74, 0);
                for (double u : f.U) w.pair(40, dxf::num(u, 12));
                for (double x : f.w) w.pair(41, dxf::num(x, 12));
                for (const auto& p : f.poles) w.point(10, p);
                break;
            }
            case VectorKind::Text: {
                const bool lines = c.text.find('\n') != std::string::npos;
                file.entity(lines ? "MTEXT" : "TEXT", VECTOR_LAYER);
                w.pair(100, lines ? "AcDbMText" : "AcDbText");
                w.point(10, c.points.at(0));
                w.number(40, c.height);
                if (lines) {
                    std::string t;
                    for (char ch : c.text) t += ch == '\n' ? std::string("\\P") : std::string(1, ch);
                    w.integer(71, 7);
                    w.pair(1, dxf::text(t));
                    w.point(11, Point2(std::cos(c.angle), std::sin(c.angle)));
                } else {
                    w.pair(1, dxf::text(c.text));
                    if (c.angle != 0) w.pair(50, dxf::degrees(c.angle));
                    w.pair(100, "AcDbText");
                }
                break;
            }
        }
    }
    return file.finish();
}

std::string vectorSvg(const std::vector<VectorCurve>& curves) {
    Point2 lo, hi;
    box(curves, lo, hi);
    lo -= Point2::Constant(VECTOR_SVG_MARGIN), hi += Point2::Constant(VECTOR_SVG_MARGIN);
    const double W = hi.x() - lo.x(), H = hi.y() - lo.y();
    auto P = [](const Point2& p) { return n6(p.x()) + " " + n6(-p.y()); };
    std::string s = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    s += "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" + n6(W) + "mm\" height=\"" + n6(H) + "mm\" viewBox=\"" + n6(lo.x()) +
         " " + n6(-hi.y()) + " " + n6(W) + " " + n6(H) + "\">\n";
    s += "<g fill=\"none\" stroke=\"black\" stroke-width=\"0.25\">\n";
    for (const auto& c : curves) {
        switch (c.kind) {
            case VectorKind::Point:
                s += "<circle cx=\"" + n6(c.points[0].x()) + "\" cy=\"" + n6(-c.points[0].y()) + "\" r=\"0.25\" fill=\"black\"/>\n";
                break;
            case VectorKind::Line:
                s += "<path d=\"M " + P(c.points[0]) + " L " + P(c.points[1]) + "\"/>\n";
                break;
            case VectorKind::Circle:
                s += "<circle cx=\"" + n6(c.center.x()) + "\" cy=\"" + n6(-c.center.y()) + "\" r=\"" + n6(c.r) + "\"/>\n";
                break;
            case VectorKind::Ellipse:
                s += "<ellipse cx=\"" + n6(c.center.x()) + "\" cy=\"" + n6(-c.center.y()) + "\" rx=\"" + n6(c.rx) + "\" ry=\"" + n6(c.ry) +
                     "\" transform=\"rotate(" + n6(-c.angle * 180 / PI) + " " + n6(c.center.x()) + " " + n6(-c.center.y()) + ")\"/>\n";
                break;
            case VectorKind::Arc:
            case VectorKind::EllipseArc: {
                VectorCurve e = c;
                if (c.kind == VectorKind::Arc) e.rx = e.ry = c.r, e.angle = 0;
                const double sweep = vec::norm2pi(c.a1 - c.a0);
                const Point2 a = onEllipse(e, c.a0), b = onEllipse(e, c.a1);
                s += "<path d=\"M " + P(a) + " A " + n6(e.rx) + " " + n6(e.ry) + " " + n6(-e.angle * 180 / PI) + " " +
                     (sweep > PI ? "1" : "0") + " 0 " + P(b) + "\"/>\n";
                break;
            }
            case VectorKind::Bezier:
                if (c.weights.empty() && (c.points.size() == 3 || c.points.size() == 4)) {
                    s += "<path d=\"M " + P(c.points[0]) + (c.points.size() == 3 ? " Q " : " C ");
                    for (size_t i = 1; i < c.points.size(); ++i) s += P(c.points[i]) + (i + 1 < c.points.size() ? " " : "");
                    s += "\"/>\n";
                    break;
                }
                [[fallthrough]];
            case VectorKind::BSpline:
            case VectorKind::FitSpline: {
                VectorCurve b = c;
                if (c.kind != VectorKind::BSpline) {
                    b.degree = int(c.points.size()) - 1;
                    b.knots = {0, 1};
                    b.mults = {int(c.points.size()), int(c.points.size())};
                    b.periodic = false;
                }
                const auto pts = sampled(b);
                s += "<path d=\"M " + P(pts[0]);
                for (size_t i = 1; i < pts.size(); ++i) s += " L " + P(pts[i]);
                s += "\"/>\n";
                break;
            }
            case VectorKind::Text: {
                const Point2 a = c.points[0];
                s += "<text x=\"" + n6(a.x()) + "\" y=\"" + n6(-a.y()) + "\" font-size=\"" + n6(c.height) + "\" fill=\"black\" stroke=\"none\"";
                if (c.angle != 0) s += " transform=\"rotate(" + n6(-c.angle * 180 / PI) + " " + n6(a.x()) + " " + n6(-a.y()) + ")\"";
                std::string t = c.text;
                std::replace(t.begin(), t.end(), '\n', ' ');
                s += ">" + xml::escape(t) + "</text>\n";
                break;
            }
        }
    }
    s += "</g>\n</svg>\n";
    return s;
}

Status writeVectorFile(const std::string& path, const std::vector<VectorCurve>& curves) {
    const std::string e = ext(path);
    if (e == "dxf") return writeFileAtomic(path, vectorDxf(curves));
    if (e == "svg") return writeFileAtomic(path, vectorSvg(curves));
    return Error("IO_FORMAT").with("file", path);
}

Result<VectorDrawing> readVectorFile(const std::string& path) {
    const std::string e = ext(path);
    if (e == "dwg") return Error("IO_DWG");
    if (e != "dxf" && e != "svg" && e != "svgz") return Error("IO_FORMAT").with("file", path);
    const auto bytes = readFileBytes(u8path(path));
    if (!bytes) return Error("IO_READ").with("file", path).with("detail", std::string("open"));
    return e == "dxf" ? readDxf(*bytes) : readSvg(*bytes);
}

}
