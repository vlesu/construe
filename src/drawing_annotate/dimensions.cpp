// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/dimension_parts.h"

#include "drawing_views/render.h"
#include "drawing_views/standard.h"
#include "drawing_views/view_parts.h"
#include "drawing_annotate/view_pmi.h"
#include "pmi/pmi.h"
#include "base_util/number_format.h"
#include "expr/variables.h"
#include "regen/names.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"
#include "kernel/surface_axis.h"
#include "regen/tables.h"
#include "regen/rebuild.h"
#include "regen/part_queries.h"
#include "regen/connections.h"

#include <algorithm>
#include <cstdint>
#include <cctype>
#include <charconv>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <utility>

namespace construe::drawing {

namespace dimdetail {

bool sameRefs(const doc::SheetDimension& a, const doc::SheetDimension& b) {
    if (a.kind != b.kind || a.refs.size() != b.refs.size()) return false;
    auto key = [](const doc::SheetDimension& x) {
        std::vector<std::string> k;
        for (const auto& r : x.refs) k.push_back(r.kind + ":" + r.name + ":" + std::to_string(r.side) + ":" + r.arc);
        std::sort(k.begin(), k.end());
        return k;
    };
    return key(a) == key(b);
}

}

namespace {

using namespace dimdetail;

double readable(double t) {
    while (t > PI / 2) t -= PI;
    while (t <= -PI / 2) t += PI;
    return t;
}

thread_local bool t_ansiDimensions = false;
struct AnsiDimensions {
    bool prev;
    explicit AnsiDimensions(const doc::Element* drawing) : prev(t_ansiDimensions) {
        t_ansiDimensions = drawing && drawingKind(*drawing) == DrawingKind::Ansi;
    }
    ~AnsiDimensions() { t_ansiDimensions = prev; }
    AnsiDimensions(const AnsiDimensions&) = delete;
    AnsiDimensions& operator=(const AnsiDimensions&) = delete;
};

}

namespace dimdetail {

const SketchFits* ctxSketchFits(const Ctx& c) {
    if (!c.annotated || !c.md || !c.fits) return nullptr;
    const bool any = std::any_of(c.annotated->annotations().begin(), c.annotated->annotations().end(), [](const Json& a) {
        return a.value("type", std::string()) == "fit" && a.contains("dimension");
    });
    if (!any) return nullptr;
    const std::string key = std::to_string(reinterpret_cast<std::uintptr_t>(c.md)) + "#" + c.annotated->id();
    auto it = c.fits->find(key);
    if (it == c.fits->end()) it = c.fits->emplace(key, std::make_shared<const SketchFits>(dimdetail::sketchFits(*c.md, *c.annotated, c.st, c.k))).first;
    return it->second.get();
}

}

namespace {

void sectorArc(const Point2& t1, const Point2& t2, const std::array<int, 2>& s, double& a0, double& phi) {
    const Point2 r1 = double(s[0]) * t1, r2 = double(s[1]) * t2;
    double b0 = geom2::angleOf(r1), b1 = geom2::angleOf(r2);
    if (geom2::cross2(r1, r2) <= 0) std::swap(b0, b1);
    a0 = b0;
    phi = geom2::ccwSweepPositive(b0, b1);
}

}

AngleSector contract::angleSector(const Point2& t1, const Point2& t2, double angle, const std::optional<std::array<int, 2>>& fixed) {
    AngleSector r;
    const double cr = geom2::cross2(t1, t2);
    const Point2 u = dirOf(angle);
    const double l1 = geom2::cross2(u, t2) / cr, l2 = geom2::cross2(t1, u) / cr;
    const std::array<int, 2> at{l1 >= 0 ? 1 : -1, l2 >= 0 ? 1 : -1};
    r.sector = fixed ? *fixed : at;
    r.angle = angle;
    const std::array<int, 2> opp{-r.sector[0], -r.sector[1]};
    if (at == r.sector || at == opp) {
        r.drawn = at;
        sectorArc(t1, t2, r.drawn, r.a0, r.phi);
        return r;
    }
    double best = std::numeric_limits<double>::infinity();
    for (const auto& s : {r.sector, opp}) {
        double a0 = 0, phi = 0;
        sectorArc(t1, t2, s, a0, phi);
        const double delta = std::min(DIM_ANGLE_CLAMP_DEG * PI / 180, phi / 2);
        const double rays[2] = {a0, a0 + phi}, inside[2] = {a0 + delta, a0 + phi - delta};
        for (int i = 0; i < 2; ++i) {
            const double dist = std::abs(geom2::normalizeAngleSym(angle - rays[i]));
            if (dist < best) {
                best = dist;
                r.drawn = s;
                r.a0 = a0;
                r.phi = phi;
                r.angle = geom2::normalizeAngleSym(inside[i]);
            }
        }
    }
    return r;
}

AngleSector contract::supplementarySector(const Point2& t1, const Point2& t2, double angle, const std::optional<std::array<int, 2>>& fixed) {
    const AngleSector cur = angleSector(t1, t2, angle, fixed);
    const double d0 = std::abs(geom2::normalizeAngleSym(cur.angle - cur.a0));
    const double d1 = std::abs(geom2::normalizeAngleSym(cur.angle - (cur.a0 + cur.phi)));
    const bool a0First = std::abs(geom2::normalizeAngleSym(cur.a0 - geom2::angleOf(Point2(double(cur.drawn[0]) * t1)))) < 1e-9;
    const double ray = std::abs(d0 - d1) <= 1e-12 ? (a0First ? cur.a0 : cur.a0 + cur.phi) : d0 < d1 ? cur.a0 : cur.a0 + cur.phi;
    const std::array<int, 2> next{cur.sector[0], -cur.sector[1]};
    return angleSector(t1, t2, geom2::normalizeAngleSym(2 * ray - cur.angle), next);
}

namespace {

struct DeviationStack {
    size_t from = 0, to = 0;
    std::string upper, lower;
};
std::optional<DeviationStack> deviationStack(const std::string& t) {
    static const std::string MINUS = "\xE2\x88\x92";
    if (t.find(")/") != std::string::npos) return std::nullopt;
    auto signAt = [&](size_t i) -> size_t {
        if (i < t.size() && t[i] == '+') return 1;
        if (t.compare(i, MINUS.size(), MINUS) == 0) return MINUS.size();
        return 0;
    };
    auto bodyEnd = [&](size_t i) {
        while (i < t.size()) {
            const unsigned char ch = (unsigned char)t[i];
            if ((ch >= '0' && ch <= '9') || ch == ',' || ch == '.') ++i;
            else if (t.compare(i, 2, "\xC2\xB0") == 0) i += 2;
            else if (t.compare(i, 3, "\xE2\x80\xB2") == 0 || t.compare(i, 3, "\xE2\x80\xB3") == 0) i += 3;
            else break;
        }
        return i;
    };
    std::optional<DeviationStack> best;
    for (size_t i = 1; i < t.size(); ++i) {
        if (t[i - 1] != ' ' && t[i - 1] != '(') continue;
        const size_t s1 = signAt(i);
        if (!s1) continue;
        const size_t e1 = bodyEnd(i + s1);
        if (e1 == i + s1) continue;
        size_t end = e1;
        std::string second;
        if (e1 < t.size() && t[e1] == '/') {
            const size_t s2 = signAt(e1 + 1);
            const size_t e2 = s2 ? bodyEnd(e1 + 1 + s2) : e1 + 1;
            if (!s2 || e2 == e1 + 1 + s2) continue;
            second = t.substr(e1 + 1, e2 - e1 - 1);
            end = e2;
        }
        if (end != t.size() && t[end] != ')') continue;
        DeviationStack d;
        d.from = i, d.to = end;
        const std::string first = t.substr(i, e1 - i);
        if (!second.empty()) d.upper = first, d.lower = second;
        else if (s1 == 1) d.upper = first;
        else d.lower = first;
        best = d;
    }
    return best;
}
double widthOf(const std::string& t);

struct Out {
    std::string role;
    std::vector<Primitive> prims;
    double arrowAngleDeg = DIM_ARROW_ANGLE_DEG;
    bool frame = false;
    bool arcSign = false;
    bool underline = false;
    std::optional<std::pair<int, double>> halfAxis;
    double halfKeep = 0;
    std::vector<std::vector<Point2>> halfSections;
    std::vector<std::array<Point2, 2>> visibleSegments;
    std::string sign;
    double slant = 0;
    std::string terminator;
    void line(const Point2& a, const Point2& b) {
        Primitive p;
        p.kind = PrimitiveKind::Line;
        p.points = {a, b};
        p.role = role;
        prims.push_back(std::move(p));
    }
    void circle(const Point2& c, double r) {
        Primitive p;
        p.kind = PrimitiveKind::Circle;
        p.center = c;
        p.radius = r;
        p.role = role;
        prims.push_back(std::move(p));
    }
    void arc(const Point2& c, double r, double a0, double a1) {
        Primitive p;
        p.kind = PrimitiveKind::Arc;
        p.center = c;
        p.radius = r;
        p.start = a0;
        p.end = a1;
        p.role = role;
        prims.push_back(std::move(p));
    }
    void arrow(const Point2& tip, const Point2& b) {
        if (terminator == "tick") {
            const Point2 t = (b + geom2::perp(b)).normalized();
            line(tip - DIM_TICK_MM / 2 * t, tip + DIM_TICK_MM / 2 * t);
            return;
        }
        if (terminator == "dot") {
            Primitive p;
            p.kind = PrimitiveKind::Polyline;
            for (int i = 0; i < DIM_DOT_SIDES; ++i) p.points.push_back(tip + DIM_DOT_MM / 2 * dirOf(2 * PI * i / DIM_DOT_SIDES));
            p.closed = true;
            p.filled = true;
            p.role = role;
            prims.push_back(std::move(p));
            return;
        }
        const double h = DIM_ARROW_LEN * std::tan(arrowAngleDeg * PI / 180 / 2);
        Primitive p;
        p.kind = PrimitiveKind::Polyline;
        p.points = {tip, tip + DIM_ARROW_LEN * b + h * geom2::perp(b), tip + DIM_ARROW_LEN * b - h * geom2::perp(b)};
        p.closed = true;
        p.filled = true;
        p.role = role;
        prims.push_back(std::move(p));
    }
    void text(const std::string& t, const Point2& at, double angle, const char* align = "center bottom") {
        Primitive p;
        p.kind = PrimitiveKind::Text;
        p.position = at;
        p.height = DIM_TEXT_HEIGHT;
        p.angle = angle;
        p.text = t;
        p.align = align;
        p.role = role;
        p.slant = slant;
        if (const auto st = deviationStack(t)) {
            p.stackFrom = int(st->from), p.stackTo = int(st->to);
            p.stackUpper = st->upper, p.stackLower = st->lower;
        }
        if (underline) {
            int n = 0;
            for (unsigned char ch : t) n += (ch & 0xC0) != 0x80;
            p.styles = {font::StyleSpan{0, n, false, false, true}};
        }
        prims.push_back(std::move(p));
        if (frame) textFrame(t, at, angle, align);
        if (arcSign) textArcSign(t, at, angle, align);
        if (!sign.empty()) textSign(t, at, angle, align);
    }
    void textSign(const std::string& t, const Point2& at, double angle, const std::string& align) {
        const double w = widthOf(t), h = DIM_TEXT_HEIGHT;
        const double x0 = align.rfind("left", 0) == 0 ? 0 : align.rfind("right", 0) == 0 ? -w : -w / 2;
        const double y0 = align.find("bottom") != std::string::npos ? 0 : align.find("top") != std::string::npos ? -h : -h / 2;
        const Point2 u(std::cos(angle), std::sin(angle)), v(-std::sin(angle), std::cos(angle));
        auto P = [&](double x, double y) { return Point2(at + x * u + y * v); };
        const double s = DIM_SIGN_SIZE * h, r = x0 - DIM_SIGN_GAP, l = r - s, b = y0, tp = y0 + s;
        Primitive p;
        p.kind = PrimitiveKind::Polyline;
        p.closed = true;
        p.role = role;
        if (sign == "square") p.points = {P(l, b), P(r, b), P(r, tp), P(l, tp)};
        else if (sign == "taper") p.points = {P(l, b), P(r, (b + tp) / 2), P(l, tp)};
        else p.points = {P(l, b), P(r, b), P(l, tp)};
        prims.push_back(std::move(p));
    }
    void textArcSign(const std::string& t, const Point2& at, double angle, const std::string& align) {
        const double w = widthOf(t), h = DIM_TEXT_HEIGHT;
        if (!(w > 0)) return;
        const double x0 = align.rfind("left", 0) == 0 ? 0 : align.rfind("right", 0) == 0 ? -w : -w / 2;
        const double y0 = align.find("bottom") != std::string::npos ? 0 : align.find("top") != std::string::npos ? -h : -h / 2;
        const double c = w / 2, s = DIM_ARC_SIGN_RISE, R = (c * c + s * s) / (2 * s), beta = std::asin(std::min(1.0, c / R));
        const Point2 u(std::cos(angle), std::sin(angle)), v(-std::sin(angle), std::cos(angle));
        const Point2 center = at + (x0 + c) * u + (y0 + h + DIM_ARC_SIGN_GAP + s - R) * v;
        arc(center, R, angle + PI / 2 - beta, angle + PI / 2 + beta);
    }
    void textFrame(const std::string& t, const Point2& at, double angle, const std::string& align) {
        const double w = widthOf(t), h = DIM_TEXT_HEIGHT;
        const double x0 = align.rfind("left", 0) == 0 ? 0 : align.rfind("right", 0) == 0 ? -w : -w / 2;
        const double y0 = align.find("bottom") != std::string::npos ? 0 : align.find("top") != std::string::npos ? -h : -h / 2;
        const Point2 u(std::cos(angle), std::sin(angle)), v(-std::sin(angle), std::cos(angle));
        auto P = [&](double x, double y) { return Point2(at + x * u + y * v); };
        const double l = x0 - DIM_EXACT_PAD, r = x0 + w + DIM_EXACT_PAD, b = y0 - DIM_EXACT_PAD, tp = y0 + h + DIM_EXACT_PAD;
        Primitive p;
        p.kind = PrimitiveKind::Polyline;
        p.points = {P(l, b), P(r, b), P(r, tp), P(l, tp)};
        p.closed = true;
        p.role = role;
        prims.push_back(std::move(p));
    }
    void shelf(const Point2& from, const Point2& dir, double len, const std::string& t, double tw, bool withArrow) {
        if (withArrow) arrow(from, dir);
        const Point2 E = from + len * dir;
        line(from, E);
        const double sg = dir.x() >= 0 ? 1.0 : -1.0;
        const double W = tw + 2 * DIM_SHELF_PAD;
        line(E, E + Point2(sg * W, 0));
        const double x0 = sg > 0 ? E.x() : E.x() - W;
        text(t, Point2(x0 + DIM_SHELF_PAD, E.y() + DIM_TEXT_GAP), 0, "left bottom");
    }
};

int autoBreakAnchor(const Out& out, const Point2& a0, const Point2& a1) {
    const Point2 a[2] = {a0, a1};
    if (out.halfAxis) {
        const auto [ax, at] = *out.halfAxis;
        const double s0 = ((ax == 0 ? a0.x() : a0.y()) - at) * out.halfKeep, s1 = ((ax == 0 ? a1.x() : a1.y()) - at) * out.halfKeep;
        if (s0 > DIM_EPS && s1 < -DIM_EPS) return 0;
        if (s1 > DIM_EPS && s0 < -DIM_EPS) return 1;
        return -1;
    }
    if (out.halfSections.empty()) return -1;
    auto inside = [&](const Point2& q) {
        return std::any_of(out.halfSections.begin(), out.halfSections.end(), [&](const std::vector<Point2>& c) { return geom2::pointInPolygon(c, q); });
    };
    auto onVisible = [&](const Point2& q) {
        return std::any_of(out.visibleSegments.begin(), out.visibleSegments.end(),
                           [&](const std::array<Point2, 2>& sg) { return geom2::distToSegment(q, sg[0], sg[1]) <= DIM_EPS; });
    };
    for (int k = 0; k < 2; ++k)
        if (inside(a[k]) && !inside(a[1 - k]) && !onVisible(a[1 - k])) return k;
    return -1;
}

void setHalfImage(Out& out, const doc::Sheet& sheet, const std::string& viewId, const SheetGraphics* built) {
    const int vi = sheet.viewIndex(viewId);
    if (vi < 0 || !built) return;
    const doc::DrawingView& v = sheet.views()[size_t(vi)];
    const auto pl = std::find_if(built->placements.begin(), built->placements.end(), [&](const ViewPlacement& p) { return p.view == viewId; });
    const std::string visible = "view:" + viewId + ":visible";
    double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
    for (const auto& p : built->primitives) {
        if (p.role != visible) continue;
        for (const auto& q : p.points) x0 = std::min(x0, q.x()), x1 = std::max(x1, q.x()), y0 = std::min(y0, q.y()), y1 = std::max(y1, q.y());
        if (p.kind == PrimitiveKind::Line && p.points.size() == 2) out.visibleSegments.push_back({p.points[0], p.points[1]});
        if (p.kind == PrimitiveKind::Polyline)
            for (size_t i = 0; i + 1 < p.points.size(); ++i) out.visibleSegments.push_back({p.points[i], p.points[i + 1]});
    }
    if (!v.half().empty() && x0 <= x1) {
        const std::string& h = v.half();
        const double extra = v.halfExtra();
        if (h == "left") out.halfAxis = {{0, x1 - extra}}, out.halfKeep = -1;
        else if (h == "right") out.halfAxis = {{0, x0 + extra}}, out.halfKeep = 1;
        else if (h == "bottom") out.halfAxis = {{1, y1 - extra}}, out.halfKeep = -1;
        else if (h == "top") out.halfAxis = {{1, y0 + extra}}, out.halfKeep = 1;
        return;
    }
    if (pl == built->placements.end()) return;
    for (const auto& ls : v.localSections()) {
        if (ls.style() != "axis" || ls.contour().size() < 3) continue;
        std::vector<Point2> c;
        for (const auto& q : ls.contour()) c.push_back(pl->toSheet(Point2(q[0], q[1])));
        out.halfSections.push_back(std::move(c));
    }
}

Point2 textNormal(double readableAngle) { return Point2(-std::sin(readableAngle), std::cos(readableAngle)); }

double widthOf(const std::string& t) {
    const auto tw = textWidth(t, DIM_TEXT_HEIGHT);
    return tw ? *tw : 0;
}

constexpr double DIM_ZONE_EPS = 1e-6;

struct ModelText {
    std::optional<std::string> prefix, text, suffix;
    bool leader = false;
    int gaps = 0;
};

std::string threadText(std::string t) {
    for (size_t pos; (pos = t.find('x')) != std::string::npos;) t.replace(pos, 1, "\xC3\x97");
    return t;
}

const regen::ThreadEntry* threadEntryAt(const Ctx& c, const Point3& P, const Vec3& w, double r) {
    for (const auto& t : c.st.threads) {
        const Vec3 a = t.dir.normalized();
        const double rt = t.radius + t.taper * (P - t.origin).dot(a) / 2;
        if (std::abs(rt - r) > MODEL_DIM_MATCH_TOL || 1 - std::abs(a.dot(w.normalized())) > DIM_PARALLEL_TOL) continue;
        if ((P - t.origin).cross(a).norm() > MODEL_DIM_MATCH_TOL) continue;
        return &t;
    }
    return nullptr;
}

bool leaderThread(const regen::ThreadEntry& t) {
    if (t.taper != 0) return true;
    const std::string& d = t.designation;
    if (d.empty() || (d[0] != 'G' && d[0] != 'R' && d[0] != 'K')) return false;
    size_t i = 1;
    if (d[0] == 'R' && i < d.size() && (d[i] == 'c' || d[i] == 'p')) ++i;
    return i < d.size() && (d[i] == ' ' || std::isdigit(static_cast<unsigned char>(d[i])));
}

std::optional<std::string> threadAt(const Ctx& c, const Point3& P, const Vec3& w, double r) {
    if (const auto* t = threadEntryAt(c, P, w, r)) return threadText(regen::threadLabel(t->designation, t->left));
    return std::nullopt;
}

const regen::ThreadEntry* internalThreadOf(const Ctx& c, int edgeEntry, int faceEntry) {
    const regen::ThreadEntry* t = nullptr;
    if (edgeEntry >= 0) {
        const auto& e = c.st.names.edges.at(size_t(edgeEntry));
        const kernel::CurveInfo ci = kernel::geometry(c.k).edgeCurve(c.st.bodies.at(size_t(e.body)).shape, e.logical);
        if (ci.kind == kernel::CurveInfo::Kind::Circle && ci.closed) t = threadEntryAt(c, ci.center, ci.axis, ci.radius);
    } else if (faceEntry >= 0) {
        const auto& f = c.st.names.faces.at(size_t(faceEntry));
        const kernel::SurfaceInfo si = kernel::geometry(c.k).faceSurface(c.st.bodies.at(size_t(f.body)).shape, f.face);
        if (si.kind == kernel::SurfaceInfo::Kind::Cylinder) t = threadEntryAt(c, si.point, si.dir, si.radius);
    }
    return t && t->internal && t->taper == 0 ? t : nullptr;
}

struct SameHoles {
    Vec3 axis = Vec3::Zero();
    std::vector<Point3> points;
};
SameHoles sameHoles(const Ctx& c, int edgeEntry, int faceEntry) {
    if (faceEntry < 0 && edgeEntry >= 0) {
        const auto& e = c.st.names.edges.at(size_t(edgeEntry));
        const kernel::CurveInfo ci = kernel::geometry(c.k).edgeCurve(c.st.bodies.at(size_t(e.body)).shape, e.logical);
        if (ci.kind != kernel::CurveInfo::Kind::Circle || !ci.closed) return {};
        for (const int fi : {e.f1, e.f2}) {
            if (fi < 0 || size_t(fi) >= c.st.names.faces.size()) continue;
            const auto& f = c.st.names.faces[size_t(fi)];
            const kernel::SurfaceInfo si = kernel::geometry(c.k).faceSurface(c.st.bodies.at(size_t(f.body)).shape, f.face);
            if (si.kind == kernel::SurfaceInfo::Kind::Cylinder && !si.convex && std::abs(si.radius - ci.radius) <= MODEL_DIM_MATCH_TOL) faceEntry = fi;
        }
    }
    if (faceEntry < 0 || size_t(faceEntry) >= c.st.names.faces.size()) return {};
    const auto& f0 = c.st.names.faces[size_t(faceEntry)];
    const kernel::Shape& shape = c.st.bodies.at(size_t(f0.body)).shape;
    const kernel::SurfaceInfo s0 = kernel::geometry(c.k).faceSurface(shape, f0.face);
    if (s0.kind != kernel::SurfaceInfo::Kind::Cylinder || s0.convex) return {};
    const Vec3 a0 = s0.dir.normalized();
    const double area0 = f0.measure;
    std::vector<Point3> axes;
    std::set<int> seen;
    for (const auto& f : c.st.names.faces) {
        if (f.body != f0.body || !seen.insert(f.face).second) continue;
        if (std::abs(f.measure - area0) > 1e-6 * std::max(1.0, area0)) continue;
        const kernel::SurfaceInfo si = kernel::geometry(c.k).faceSurface(shape, f.face);
        if (si.kind != kernel::SurfaceInfo::Kind::Cylinder || si.convex || std::abs(si.radius - s0.radius) > MODEL_DIM_MATCH_TOL) continue;
        if (1 - std::abs(si.dir.normalized().dot(a0)) > DIM_PARALLEL_TOL) continue;
        if (std::none_of(axes.begin(), axes.end(), [&](const Point3& P) { return (si.point - P).cross(a0).norm() <= MODEL_DIM_MATCH_TOL; }))
            axes.push_back(si.point);
    }
    return {a0, std::move(axes)};
}
int sameHolesCount(const Ctx& c, int edgeEntry, int faceEntry) { return int(sameHoles(c, edgeEntry, faceEntry).points.size()); }

void holeSign(Out& out, const std::string& kind, const Point2& q) {
    const double h = DIM_HOLE_SIGN_MM / 2;
    if (kind == "cross") {
        out.line(q + Point2(-h, -h), q + Point2(h, h));
        out.line(q + Point2(-h, h), q + Point2(h, -h));
        return;
    }
    Primitive p;
    p.kind = PrimitiveKind::Polyline;
    if (kind == "triangle") p.points = {q + h * dirOf(PI / 2), q + h * dirOf(PI / 2 + 2 * PI / 3), q + h * dirOf(PI / 2 + 4 * PI / 3)};
    else p.points = {q + Point2(-h, -h), q + Point2(h, -h), q + Point2(h, h), q + Point2(-h, h)};
    p.closed = true;
    p.role = out.role;
    out.prims.push_back(std::move(p));
}

std::vector<Point2> holeCentres(const Ctx& c, int edgeEntry) {
    const SameHoles h = sameHoles(c, edgeEntry, -1);
    std::vector<Point2> out;
    if (h.points.size() < 2 || 1 - std::abs(h.axis.dot(c.vp.n.normalized())) > DIM_PARALLEL_TOL) return out;
    for (const auto& P : h.points) out.push_back(c.T(c.vp.toView(P)));
    return out;
}

std::optional<std::string> sameHolesPrefix(const Ctx& c, int edgeEntry, int faceEntry) {
    if (!c.holeCount && !t_ansiDimensions) return std::nullopt;
    const int n = sameHolesCount(c, edgeEntry, faceEntry);
    if (n < 2) return std::nullopt;
    return sameHolesText(n, t_ansiDimensions);
}

std::optional<std::string> ansiHolePrefix(const Ctx& c, int edgeEntry) {
    if (!t_ansiDimensions || edgeEntry < 0 || size_t(edgeEntry) >= c.st.names.edges.size()) return std::nullopt;
    const auto& e = c.st.names.edges[size_t(edgeEntry)];
    for (const int fi : {e.f1, e.f2}) {
        if (fi < 0 || size_t(fi) >= c.st.names.faces.size()) continue;
        if (auto sym = holeWallSymbol(c.st.names.faces[size_t(fi)].full)) return sym;
    }
    return std::nullopt;
}

ModelText threadModelText(const Ctx& c, int edgeEntry, int faceEntry) {
    ModelText m;
    const regen::ThreadEntry* t = nullptr;
    if (edgeEntry >= 0) {
        const auto& e = c.st.names.edges.at(size_t(edgeEntry));
        const kernel::CurveInfo ci = kernel::geometry(c.k).edgeCurve(c.st.bodies.at(size_t(e.body)).shape, e.logical);
        if (ci.kind == kernel::CurveInfo::Kind::Circle && ci.closed) t = threadEntryAt(c, ci.center, ci.axis, ci.radius);
    } else if (faceEntry >= 0) {
        const auto& f = c.st.names.faces.at(size_t(faceEntry));
        const kernel::SurfaceInfo si = kernel::geometry(c.k).faceSurface(c.st.bodies.at(size_t(f.body)).shape, f.face);
        if (si.kind == kernel::SurfaceInfo::Kind::Cylinder) t = threadEntryAt(c, si.point, si.dir, si.radius);
    }
    if (t) {
        m.prefix = std::string(), m.text = threadText(regen::threadLabel(t->designation, t->left));
        m.leader = c.threadLeader && leaderThread(*t);
    }
    return m;
}

ModelText sourceModelText(const Ctx& c, const doc::SheetDimension& a) {
    ModelText m;
    if (!c.modelElement || !c.md || !a.source || !a.source->is_object() || !a.source->contains("feature") || !a.source->contains("param")) return m;
    const auto f = c.modelElement->find((*a.source)["feature"].get<std::string>());
    if (!f || f->suppressed()) return m;
    const std::string param = (*a.source)["param"].get<std::string>();
    auto value = [&](const std::string& text, expr::Expected ex) -> std::optional<double> {
        auto q = expr::evaluateField(text, ex, regen::documentVariables(*c.md).env(), regen::documentUnits(*c.md));
        if (!q) return std::nullopt;
        return q->value;
    };
    if (f->type() == doc::FeatureType::Pattern && param.rfind("directions.", 0) == 0 && param.size() > 19 &&
        param.compare(param.size() - 8, 8, ".spacing") == 0) {
        const Json& def = f->pattern()->def();
        const size_t j = size_t(std::atoi(param.substr(11).c_str()));
        if (!def.contains("directions") || !def["directions"].is_array() || j >= def["directions"].size()) return m;
        const Json& dir = def["directions"][j];
        std::optional<double> n;
        if (dir.contains("count") && dir["count"].is_number()) n = dir["count"].get<double>();
        else if (dir.contains("count") && dir["count"].is_string()) n = value(dir["count"].get<std::string>(), expr::Expected(expr::DIMLESS));
        if (n && *n >= 3 && !a.plainSteps)
            m.prefix = patternStepsPrefix(int(std::llround(*n) - 1), t_ansiDimensions), m.gaps = int(std::llround(*n) - 1);
        else m.prefix = std::string();
        return m;
    }
    if (t_ansiDimensions && f->type() == doc::FeatureType::Hole && param == "end.depth") {
        m.prefix = std::string(ANSI_DEPTH_SYMBOL);
        return m;
    }
    if (f->type() == doc::FeatureType::Pattern && param == "angle" && f->pattern()->def().value("mode", std::string()) == "circular") {
        const Json& def = f->pattern()->def();
        std::optional<double> n;
        if (def.contains("count") && def["count"].is_number()) n = def["count"].get<double>();
        else if (def.contains("count") && def["count"].is_string()) n = value(def["count"].get<std::string>(), expr::Expected(expr::DIMLESS));
        if (n && *n >= 3 && !a.plainSteps) m.prefix = std::to_string(std::llround(*n) - 1) + "\xC3\x97";
        else m.prefix = std::string();
        return m;
    }
    if (f->type() == doc::FeatureType::Chamfer && param == "distance") {
        const doc::EdgeFeatureData* ef = f->edgeFeature();
        bool at45 = ef->mode().empty();
        if (ef->mode() == "distanceAngle")
            if (const auto ang = value(ef->size2(), expr::Expected(expr::ANGLE))) at45 = std::abs(*ang - PI / 4) <= 1e-9;
        if (at45 && c.chamferC) m.prefix = std::string("C");
        else if (at45) m.suffix = "\xC3\x97" "45\xC2\xB0";
        if (const auto dist = value(ef->size(), expr::Expected(expr::LENGTH)); c.threadLeader && dist && *dist <= DIM_SMALL_CHAMFER_MM + 1e-9)
            m.leader = true;
        return m;
    }
    return m;
}

bool sourceSteps(const Ctx& c, const doc::SheetDimension& a) {
    doc::SheetDimension b = a;
    b.plainSteps = false;
    return sourceModelText(c, b).gaps >= 2;
}

std::string composeText(const Ctx& c, const doc::SheetDimension& a, const std::string& value, const std::string& modelSuffix = {},
                        bool diameterLike = false, const ModelText& mt = {}) {
    if (a.reference) {
        doc::SheetDimension b = a;
        b.reference = false;
        const std::string t = composeText(c, b, value, a.referenceTolerance ? modelSuffix : std::string(), diameterLike, mt);
        return c.referenceStar ? (c.allReference ? t : t + "*") : "(" + t + ")";
    }
    const std::string prefix = a.prefix                              ? *a.prefix
                               : mt.prefix                            ? *mt.prefix
                               : a.kind == "diameter" || diameterLike ? "\xC3\x98"
                               : a.kind == "radius"                   ? "R"
                               : a.kind == "arcLength" && !c.arcSignAbove ? "\xE2\x8C\x92"
                                                                      : "";
    const std::string limit = a.limit ? " " + *a.limit : std::string();
    return prefix + (a.text ? *a.text : mt.text ? *mt.text : value) + (a.suffix ? *a.suffix : mt.suffix ? *mt.suffix : modelSuffix) + limit;
}

struct ModelTol {
    std::string text;
    bool found = false;
};
ModelTol modelTolerance(const Ctx& c, const doc::SheetDimension& a, const std::vector<int>& faces, double radius, double value,
                        std::optional<double> angleSide = std::nullopt) {
    const bool angular = a.kind == "angle";
    if (a.exact) return {};
    if (a.fit && pmi::angleClassFit(*a.fit)) {
        if (!angular || !angleSide) return {};
        const auto dv = pmi::angleClassDeviations((*a.fit)["angleClass"].get<int>(), a.fit->value("angleLayout", std::string("symmetric")), *angleSide);
        if (!dv) return {};
        return {detail::toleranceText(Json{{"upper", dv->upper}, {"lower", dv->lower}}, value, a.tolerance, true), true};
    }
    if (a.fit) return {detail::toleranceText(*a.fit, value, a.tolerance, angular), true};
    if (!c.annotated) return {};
    if (a.source && a.source->is_object() && a.source->contains("feature") && a.source->contains("param"))
        if (const auto f = c.annotated->find((*a.source)["feature"].get<std::string>()); f && !f->suppressed())
            if (const Json* t = doc::featureTolerance(*f, (*a.source)["param"].get<std::string>())) {
                if (!pmi::angleClassFit(*t)) return {detail::toleranceText(*t, value, a.tolerance, angular), true};
                if (!angular) return {};
                const std::string m = a.tolerance.value_or("fieldDeviations");
                if (m == "hide") return {std::string(), true};
                const auto dv = pmi::featureAngleDeviations(*t, angleSide);
                if (!dv || m == "field") return {pmi::toleranceSuffix(*t, std::nullopt, true), true};
                if (m == "deviations") return {" " + pmi::angleDeviationsText(*dv), true};
                return {pmi::toleranceSuffix(*t, *dv, true), true};
            }
    if (!faces.empty())
        if (auto mf = detail::faceFit(*c.annotated, c.k, c.st, faces, radius)) {
            if (mf->mate) return {detail::fitPairText(*mf->fit, *mf->mate, mf->nominal, a.tolerance), true};
            return {detail::toleranceText(*mf->fit, mf->nominal, a.tolerance), true};
        }
    if (const SketchFits* sf = ctxSketchFits(c))
        for (const auto& f : *sf)
            for (const auto& form : f.forms)
                if (sameRefs(form, a)) return {detail::toleranceText(f.tolerance(), value, a.tolerance, angular), true};
    return {};
}

bool sameSurface(const Ctx& c, int f1, int f2) {
    if (f1 == f2) return true;
    if (f1 < 0 || f2 < 0) return false;
    const auto& fe = c.st.names.faces.at(size_t(f1));
    if (kernel::geometry(c.k).faceSurface(c.st.bodies.at(size_t(fe.body)).shape, fe.face).kind != kernel::SurfaceInfo::Kind::Cylinder) return false;
    const auto s1 = axisSurface(c, f1), s2 = axisSurface(c, f2);
    return s1 && s2 && s1->first == s2->first;
}

std::vector<int> edgeFaces(const Ctx& c, int edgeEntry) {
    if (edgeEntry < 0) return {};
    const auto& e = c.st.names.edges.at(size_t(edgeEntry));
    return {e.f1, e.f2};
}

constexpr double FACE_PLANE_MIN = 0.2;
std::optional<Point2> facePlaneDirOf(const Ctx& c, const Point3& P1, const Point3& P2, const std::vector<int>& faces) {
    const Vec3 dir3 = (P2 - P1).normalized();
    const Point2 dd = (c.vp.toView(P2) - c.vp.toView(P1)).normalized();
    double best = -1;
    Point2 out(0, 0);
    for (int fi : faces) {
        if (fi < 0) continue;
        const auto& fe = c.st.names.faces.at(size_t(fi));
        const kernel::Shape& shape = c.st.bodies.at(size_t(fe.body)).shape;
        const kernel::SurfaceInfo si = kernel::geometry(c.k).faceSurface(shape, fe.face);
        if (si.kind != kernel::SurfaceInfo::Kind::Plane) continue;
        const Vec3 N = si.dir.normalized();
        if (std::abs(N.dot(dir3)) > 1e-7) continue;
        Vec3 E = N.cross(dir3);
        if (E.norm() < 1e-9) continue;
        E.normalize();
        if ((((P1 + P2) / 2) - kernel::measure(c.k).faceCentroid(shape, fe.face)).dot(E) < 0) E = -E;
        const Point2 e2(E.dot(c.vp.r), E.dot(c.vp.u));
        if (e2.norm() < FACE_PLANE_MIN || std::abs(cross2(dd, e2.normalized())) < FACE_PLANE_MIN) continue;
        const double score = std::abs(N.dot(c.vp.n));
        if (score > best) {
            best = score;
            out = e2.normalized();
        }
    }
    if (best < 0) return std::nullopt;
    return out;
}

std::optional<Point2> facePlaneDir(const Ctx& c, const RefGeom& g) {
    const auto& e = c.st.names.edges.at(size_t(g.edgeEntry));
    return facePlaneDirOf(c, g.p1, g.p2, {e.f1, e.f2});
}

void fillLayout(DimensionPreview& res, const Out& out, const Point2& d, const Point2& m, double hmax, double hmin) {
    auto& L = res.layout;
    L.valid = true;
    L.d = d;
    L.m = m;
    L.hmax = hmax;
    L.hmin = hmin;
    L.lo = 1e300;
    L.hi = -1e300;
    auto take = [&](const Point2& p) {
        L.lo = std::min(L.lo, p.dot(d));
        L.hi = std::max(L.hi, p.dot(d));
    };
    for (const auto& p : out.prims) {
        for (const auto& q : p.points) take(q);
        if (p.kind == PrimitiveKind::Text) {
            const double w = widthOf(p.text);
            const Point2 x = dirOf(p.angle);
            const Point2 c0 = std::string(p.align).rfind("left", 0) == 0 ? p.position : p.position - w / 2 * x;
            take(c0);
            take(c0 + w * x);
        }
    }
}

Status linear(const Ctx& c, doc::SheetDimension& a, const std::vector<RefGeom>& g, const std::optional<Point2>& cursor, Out& out,
              DimensionPreview& res) {
    const bool one = g.size() == 1;
    if (one && g[0].kind != RefGeom::Kind::Segment && g[0].kind != RefGeom::Kind::Curve) return badRefs("refs");
    const bool oneCurve = one && g[0].kind == RefGeom::Kind::Curve;
    bool anyCurve = false;
    for (const auto& r : g) {
        if (!r.arc.empty() && r.kind != RefGeom::Kind::Circle && r.kind != RefGeom::Kind::Arc && r.kind != RefGeom::Kind::Curve) return badRefs("refs");
        anyCurve = anyCurve || r.kind == RefGeom::Kind::Curve;
    }
    const RefGeom* line = nullptr;
    for (const auto& r : g)
        if (r.kind == RefGeom::Kind::Segment) {
            line = &r;
            break;
        }
    if (cursor && a.orientation.empty()) {
        const Point2 dl = line ? Point2(line->b - line->a) : Point2(0, 0);
        if (line && !one) {
            a.orientation = std::abs(dl.y()) <= DIM_EPS ? "vertical" : std::abs(dl.x()) <= DIM_EPS ? "horizontal" : "aligned";
        } else if (line && std::abs(dl.y()) <= DIM_EPS) {
            a.orientation = "horizontal";
        } else if (line && std::abs(dl.x()) <= DIM_EPS) {
            a.orientation = "vertical";
        } else if (!one && g[0].pointLike() && g[1].pointLike() && (g[0].point() - g[1].point()).norm() <= DIM_EPS &&
                   (!g[0].arc.empty() || !g[1].arc.empty())) {
            const Point2 cs = c.T(g[0].point());
            a.orientation = std::abs(cursor->y() - cs.y()) >= std::abs(cursor->x() - cs.x()) ? "horizontal" : "vertical";
        } else {
            Eigen::AlignedBox2d box;
            for (const auto& r : g) {
                if (r.kind == RefGeom::Kind::Curve) {
                    auto poly = curvePolylines(c, r);
                    if (!poly) return poly.error();
                    for (const auto& pl : *poly)
                        for (const auto& P : pl) box.extend(c.T(c.vp.toView(P)));
                } else if (r.pointLike()) {
                    box.extend(c.T(r.point()));
                } else {
                    box.extend(c.T(r.a)), box.extend(c.T(r.b));
                }
            }
            const bool inX = cursor->x() >= box.min().x() && cursor->x() <= box.max().x();
            const bool inY = cursor->y() >= box.min().y() && cursor->y() <= box.max().y();
            a.orientation = inX && !inY ? "horizontal" : inY && !inX ? "vertical" : "aligned";
            if (anyCurve && !line && a.orientation == "aligned") a.orientation = inY ? "vertical" : "horizontal";
        }
    }
    std::optional<Point2> skew;
    const bool facePlaneKind = a.orientation == "aligned" || a.orientation == "horizontal" || a.orientation == "vertical";
    if (c.facePlane && one && facePlaneKind && !g[0].edgeOn && g[0].edgeEntry >= 0) skew = facePlaneDir(c, g[0]);
    double skewLen = skew ? (g[0].p2 - g[0].p1).norm() : 0;
    if (c.facePlane && !one && facePlaneKind && g[0].vertexEntry >= 0 && g[1].vertexEntry >= 0 &&
        (g[1].p1 - g[0].p1).norm() > DIM_EPS) {
        std::vector<int> common;
        const auto& f0 = c.st.names.vertices.at(size_t(g[0].vertexEntry)).faces;
        for (int f : c.st.names.vertices.at(size_t(g[1].vertexEntry)).faces)
            if (std::find(f0.begin(), f0.end(), f) != f0.end()) common.push_back(f);
        if ((skew = facePlaneDirOf(c, g[0].p1, g[1].p1, common))) skewLen = (g[1].p1 - g[0].p1).norm();
    }
    struct CurvePts {
        Point2 plus{0, 0}, minus{0, 0}, mid{0, 0};
    };
    std::vector<CurvePts> cp(g.size());
    auto curvePts = [&](const Point2& dv) -> Status {
        const Vec3 D = dv.x() * c.vp.r + dv.y() * c.vp.u;
        for (size_t i = 0; i < g.size(); ++i) {
            if (g[i].kind != RefGeom::Kind::Curve) continue;
            auto xp = curveExtreme(c, g[i], D), xm = curveExtreme(c, g[i], -D);
            if (!xp) return xp.error();
            if (!xm) return xm.error();
            cp[i].plus = c.vp.toView(*xp);
            cp[i].minus = c.vp.toView(*xm);
            cp[i].mid = (cp[i].plus + cp[i].minus) / 2;
        }
        return okStatus();
    };
    Point2 d(1, 0);
    if (skew && a.orientation != "aligned") {
        d = one ? Point2((g[0].b - g[0].a).normalized()) : Point2((g[1].point() - g[0].point()).normalized());
    } else if (a.orientation == "vertical") {
        d = Point2(0, 1);
    } else if ((a.orientation == "aligned" || a.orientation.empty()) && anyCurve) {
        if (one || !line || g[0].kind == g[1].kind) return badRefs("refs");
        const size_t ci = g[0].kind == RefGeom::Kind::Curve ? 0 : 1;
        d = geom2::perp((line->b - line->a).normalized());
        if (auto st = curvePts(d); !st) return st.error();
        const double s = (cp[ci].mid - line->a).dot(d);
        if (std::abs(s) <= DIM_EPS) return badRefs("zero");
        if (s < 0) d = -d;
    } else if (a.orientation == "aligned" || a.orientation.empty()) {
        if (one) {
            d = (g[0].b - g[0].a).normalized();
        } else if (g[0].pointLike() && g[1].pointLike()) {
            const Point2 v = g[1].point() - g[0].point();
            if (v.norm() <= DIM_EPS) return badRefs("zero");
            d = v.normalized();
        } else if (g[0].pointLike() != g[1].pointLike()) {
            const RefGeom& L = g[0].pointLike() ? g[1] : g[0];
            const Point2 Q = g[0].pointLike() ? g[0].point() : g[1].point();
            d = geom2::perp((L.b - L.a).normalized());
            const double s = (Q - L.a).dot(d);
            if (std::abs(s) <= DIM_EPS) return badRefs("zero");
            if (s < 0) d = -d;
        } else {
            const Point2 t1 = (g[0].b - g[0].a).normalized(), t2 = (g[1].b - g[1].a).normalized();
            if (std::abs(cross2(t1, t2)) > DIM_PARALLEL_TOL) return badRefs("notParallel");
            d = geom2::perp(t1);
            const double s = (g[1].a - g[0].a).dot(d);
            if (std::abs(s) <= DIM_EPS) return badRefs("zero");
            if (s < 0) d = -d;
        }
    }
    if (anyCurve)
        if (auto st = curvePts(d); !st) return st.error();
    auto refPoint = [&](size_t i) -> Point2 {
        const RefGeom& o = g[i];
        return o.kind == RefGeom::Kind::Curve ? cp[i].mid : o.pointLike() ? o.point() : Point2((o.a + o.b) / 2);
    };
    Point2 pt[2] = {Point2(0, 0), Point2(0, 0)};
    for (size_t i = 0; i < g.size() && !oneCurve; ++i) {
        if (g[i].kind == RefGeom::Kind::Curve) {
            double sg = (refPoint(1 - i) - cp[i].mid).dot(d) >= 0 ? 1.0 : -1.0;
            if (g[i].arc != "near") sg = -sg;
            pt[i] = sg > 0 ? cp[i].plus : cp[i].minus;
            continue;
        }
        if (!g[i].pointLike()) continue;
        pt[i] = g[i].point();
        if (g[i].arc.empty() || one) continue;
        double sg = (refPoint(1 - i) - g[i].center).dot(d) >= 0 ? 1.0 : -1.0;
        if (g[i].arc == "far") sg = -sg;
        pt[i] = g[i].center + sg * g[i].radius * d;
    }
    const Point2 m = skew ? *skew : geom2::perp(d);
    const double den = cross2(d, m);
    auto beta = [&](const Point2& p) { return cross2(d, p) / den; };
    std::vector<Point2> cand;
    for (size_t i = 0; i < g.size(); ++i) {
        if (oneCurve) cand.push_back(c.T(cp[0].minus)), cand.push_back(c.T(cp[0].plus));
        else if (g[i].kind != RefGeom::Kind::Segment) cand.push_back(c.T(pt[i]));
        else cand.push_back(c.T(g[i].a)), cand.push_back(c.T(g[i].b));
    }
    double hmax = -1e300, hmin = 1e300;
    for (const auto& q : cand) hmax = std::max(hmax, beta(q)), hmin = std::min(hmin, beta(q));
    if (cursor) {
        const double pm = beta(*cursor);
        a.offset = pm >= (hmax + hmin) / 2 ? std::max(pm - hmax, DIM_MIN_OFFSET) : std::min(pm - hmin, -DIM_MIN_OFFSET);
    }
    const double h = a.offset >= 0 ? hmax + a.offset : hmin + a.offset;
    Point2 q[2];
    if (oneCurve) {
        q[0] = cp[0].minus;
        q[1] = cp[0].plus;
    } else if (one) {
        q[0] = g[0].a;
        q[1] = g[0].b;
    } else {
        for (int i = 0; i < 2; ++i) {
            if (g[i].kind != RefGeom::Kind::Segment) {
                q[i] = pt[i];
            } else {
                const double da = std::abs(beta(c.T(g[i].a)) - h), db = std::abs(beta(c.T(g[i].b)) - h);
                q[i] = da <= db ? g[i].a : g[i].b;
            }
        }
    }
    res.value = skew ? skewLen : std::abs((q[1] - q[0]).dot(d));
    if (res.value <= DIM_EPS) return badRefs("zero");
    bool diaLike = false;
    std::vector<int> tolFaces;
    double tolRadius = 0;
    if (one && g[0].edgeOn && std::abs(std::abs((g[0].b - g[0].a).normalized().dot(d)) - 1) <= DIM_PARALLEL_TOL) {
        diaLike = true;
        tolFaces = edgeFaces(c, g[0].edgeEntry);
        tolRadius = g[0].edgeOnRadius;
    } else if (!one && g[0].faceEntry >= 0 && sameSurface(c, g[0].faceEntry, g[1].faceEntry) && g[0].side == -g[1].side && g[0].side != 0 &&
               g[0].cylRadius > 0 && std::abs(g[0].halfWidth - g[0].cylRadius) <= DIM_EPS &&
               std::abs((g[0].b - g[0].a).normalized().dot(d)) <= DIM_PARALLEL_TOL) {
        diaLike = true;
        tolFaces = {g[0].faceEntry};
        if (g[1].faceEntry != g[0].faceEntry) tolFaces.push_back(g[1].faceEntry);
        tolRadius = g[0].cylRadius;
    } else if (!one && !g[0].gear.empty() && g[0].gear == g[1].gear && g[0].side == -g[1].side &&
               std::abs((g[0].b - g[0].a).normalized().dot(d)) <= DIM_PARALLEL_TOL) {
        diaLike = true;
        tolRadius = g[0].cylRadius;
    } else if (!one && g[0].kind == RefGeom::Kind::Curve && g[1].kind == RefGeom::Kind::Curve && g[0].faceEntry >= 0 &&
               g[0].faceEntry == g[1].faceEntry && g[0].side == -g[1].side && g[0].side != 0 && g[0].arc != "near" &&
               g[1].arc != "near") {
        const Point2 ax(g[0].axis3.dot(c.vp.r), g[0].axis3.dot(c.vp.u));
        if (ax.norm() > 0 && std::abs(ax.normalized().dot(d)) <= DIM_PARALLEL_TOL) {
            diaLike = true;
            tolFaces = {g[0].faceEntry};
            tolRadius = res.value / 2;
        }
    }
    if (diaLike && (one || g[0].kind == RefGeom::Kind::Segment))
        if (const auto* th = one ? internalThreadOf(c, g[0].edgeEntry, -1) : internalThreadOf(c, -1, g[0].faceEntry); th && th->radius > 0) {
            const double k = detail::threadThinRadius(*th, c.vp.scale, 0) / th->radius;
            const Point2 mid = (q[0] + q[1]) / 2;
            for (auto& x : q) x = mid + k * (x - mid);
        }
    const ModelTol tol = modelTolerance(c, a, tolFaces, tolRadius, res.value);
    res.modelTolerance = tol.found;
    ModelText mt = sourceModelText(c, a);
    res.steps = c.patternTotal && (mt.gaps >= 2 || (a.plainSteps && sourceSteps(c, a)));
    if (mt.gaps >= 2 && c.patternTotal && !mt.suffix && !a.suffix && !a.text)
        mt.suffix = "=" + formatDimensionLength(double(mt.gaps) * res.value);
    if (diaLike && !mt.prefix && !mt.text) {
        const ModelText th = one ? threadModelText(c, g[0].edgeEntry, -1) : g[0].kind == RefGeom::Kind::Segment ? threadModelText(c, -1, g[0].faceEntry) : ModelText{};
        if (th.text) mt.prefix = th.prefix, mt.text = th.text, mt.leader = th.leader;
        else if (auto hp = sameHolesPrefix(c, one ? g[0].edgeEntry : -1, one ? -1 : g[0].kind == RefGeom::Kind::Segment ? g[0].faceEntry : -1)) mt.prefix = hp;
    }
    res.text = composeText(c, a, formatDimensionLength(res.value), tol.text, diaLike, mt);
    Point2 av[2], e[2];
    for (int i = 0; i < 2; ++i) {
        av[i] = c.T(q[i]);
        e[i] = av[i] + (h - beta(av[i])) * m;
    }
    int keep = a.brk ? 0 : -1;
    if (keep < 0 && !a.arrows && !a.place && !a.textShift && !mt.leader) keep = autoBreakAnchor(out, av[0], av[1]);
    for (int i = 0; i < (mt.leader && !a.text && !a.prefix ? 0 : 2); ++i) {
        if (keep >= 0 && i != keep) continue;
        const double gap = h - beta(av[i]);
        if (std::abs(gap) <= DIM_EPS) continue;
        const double sg = gap > 0 ? 1.0 : -1.0;
        const double start = c.iso ? DIM_ISO_EXT_GAP : 0.0;
        if (std::abs(gap) <= start) continue;
        out.line(av[i] + start * sg * m, e[i] + DIM_EXT_OVERSHOOT * sg * m);
    }
    const double L = (e[1] - e[0]).norm();
    res.span = L;
    const Point2 w = L > 0 ? Point2((e[1] - e[0]) / L) : d;
    const bool uni = t_ansiDimensions;
    const double ta = uni ? 0.0 : readable(angleOf(w));
    const Point2 tn = textNormal(ta), wr = dirOf(ta);
    if (skew) {
        const Point2 ms = m.dot(tn) >= 0 ? m : Point2(-m);
        if (ms.dot(tn) >= FACE_PLANE_MIN) out.slant = ms.dot(wr) / ms.dot(tn);
    }
    const double tw = widthOf(res.text);
    const double along = uni ? std::abs(w.x()) * tw + std::abs(w.y()) * DIM_TEXT_HEIGHT : tw;
    res.lineMid = (e[0] + e[1]) / 2, res.lineDir = w;
    if (mt.leader && !a.text && !a.prefix) {
        const double gap = h - beta(av[0]);
        const Point2 side = (gap >= 0 ? 1.0 : -1.0) * m, away = L > 0 ? Point2(-w) : Point2(-d);
        const Point2 dir = Point2(side + away).normalized();
        out.shelf(av[0], dir, std::max(std::abs(gap) * std::sqrt(2.0), DIM_SHELF_LEADER_MM), res.text, tw, true);
        fillLayout(res, out, d, m, hmax, hmin);
        return okStatus();
    }
    if (keep >= 0) {
        const Point2 wk = keep == 0 ? w : Point2(-w);
        const Point2 end = (e[0] + e[1]) / 2 + DIM_BREAK_OVERRUN * wk;
        out.line(e[size_t(keep)], end);
        out.arrow(e[size_t(keep)], wk);
        out.text(res.text, (e[size_t(keep)] + end) / 2 + DIM_TEXT_GAP * tn, ta);
        fillLayout(res, out, d, m, hmax, hmin);
        return okStatus();
    }
    const bool inside = a.arrows ? *a.arrows == "inside" : L >= 2 * DIM_ARROW_LEN + DIM_ARROW_GAP;
    const double room = inside ? L - 2 * DIM_ARROW_LEN : L;
    const bool fits = along + 2 * DIM_TEXT_PAD <= room;
    const Point2 mid0 = (e[0] + e[1]) / 2;
    const double phi0 = std::fmod(angleOf(w) + 2 * PI, PI);
    const bool gapText = uni && inside && fits && !a.textShift && !a.place &&
                         !(c.zoneShelf && phi0 > PI / 2 + DIM_ZONE_EPS && phi0 < PI / 2 + PI / 6 - DIM_ZONE_EPS);
    if (inside && gapText) {
        const double half = along / 2 + DIM_TEXT_PAD;
        out.line(e[0], mid0 - half * w);
        out.line(mid0 + half * w, e[1]);
        out.arrow(e[0], w);
        out.arrow(e[1], -w);
    } else if (inside) {
        out.line(e[0], e[1]);
        out.arrow(e[0], w);
        out.arrow(e[1], -w);
    } else {
        const double ext = DIM_ARROW_LEN + DIM_EXT_OVERSHOOT;
        out.line(e[0] - ext * w, e[1] + ext * w);
        out.arrow(e[0], -w);
        out.arrow(e[1], w);
    }
    const double phi = std::fmod(angleOf(w) + 2 * PI, PI);
    const bool zone = c.zoneShelf && phi > PI / 2 + DIM_ZONE_EPS && phi < PI / 2 + PI / 6 - DIM_ZONE_EPS;
    const Point2 mid = (e[0] + e[1]) / 2;
    if (a.textShift || a.place) {
        const double sh = a.textShift.value_or(0.0);
        const Point2 at = mid + sh * w;
        const bool shelf = a.place ? *a.place == "shelf" : zone || (!fits && !inside && !a.textShift);
        if (shelf) {
            out.shelf(at, Point2((wr + tn).normalized()), DIM_SHELF_LEADER_MM, res.text, tw, false);
        } else {
            const double reach = std::abs(sh) + tw / 2 + DIM_TEXT_SHIFT_GAP;
            if (reach > L / 2) out.line(mid, mid + (sh >= 0 ? 1.0 : -1.0) * reach * w);
            out.text(res.text, at + DIM_TEXT_GAP * tn, ta);
        }
    } else if (zone) {
        out.shelf((e[0] + e[1]) / 2, Point2((wr + tn).normalized()), DIM_SHELF_LEADER_MM, res.text, tw, false);
    } else if (gapText) {
        out.text(res.text, mid0, 0.0, "center middle");
    } else if (fits) {
        out.text(res.text, (e[0] + e[1]) / 2 + DIM_TEXT_GAP * tn, ta);
    } else if (inside) {
        const bool forward = wr.dot(w) >= 0;
        const Point2 eEnd = forward ? e[1] : e[0], dirOut = forward ? w : Point2(-w);
        out.line(eEnd, eEnd + (2 * DIM_TEXT_SHIFT_GAP + tw) * dirOut);
        out.text(res.text, eEnd + (DIM_TEXT_SHIFT_GAP + tw / 2) * dirOut + DIM_TEXT_GAP * tn, ta);
    } else {
        out.shelf((e[0] + e[1]) / 2, Point2((wr + tn).normalized()), DIM_SHELF_LEADER_MM, res.text, tw, false);
    }
    fillLayout(res, out, d, m, hmax, hmin);
    return okStatus();
}

Status group(const Ctx& c, doc::SheetDimension& a, const std::vector<RefGeom>& g, const std::optional<Point2>& cursor, Out& out,
             DimensionPreview& res) {
    if (g.size() < 2) return badRefs("refs");
    if (a.orientation != "horizontal" && a.orientation != "vertical") return badRefs("orientation");
    const Point2 d = a.orientation == "vertical" ? Point2(0, 1) : Point2(1, 0);
    const Point2 m = geom2::perp(d);
    auto beta = [&](const Point2& p) { return cross2(d, p) / cross2(d, m); };
    double hmax = -1e300, hmin = 1e300;
    for (const auto& r : g) {
        std::vector<Point2> pts;
        if (r.kind == RefGeom::Kind::Segment) pts = {c.T(r.a), c.T(r.b)};
        else if (r.pointLike()) pts = {c.T(r.point())};
        else return badRefs("refs");
        for (const auto& q : pts) hmax = std::max(hmax, beta(q)), hmin = std::min(hmin, beta(q));
    }
    if (cursor) {
        const double pm = beta(*cursor);
        a.offset = pm >= (hmax + hmin) / 2 ? std::max(pm - hmax, DIM_MIN_OFFSET) : std::min(pm - hmin, -DIM_MIN_OFFSET);
    }
    const double sg = a.offset >= 0 ? 1.0 : -1.0;
    const double H = a.offset >= 0 ? hmax + a.offset : hmin + a.offset;
    if (a.kind == "ordinate") {
        auto at = [&](const RefGeom& r) {
            if (r.pointLike()) return r.point();
            return std::abs(beta(c.T(r.a)) - H) <= std::abs(beta(c.T(r.b)) - H) ? r.a : r.b;
        };
        const Point2 P0 = at(g[0]);
        const double ang = angleOf(Point2(sg * m)), ta = readable(ang);
        const char* align = std::abs(ta - ang) <= 1e-9 ? "left middle" : "right middle";
        std::vector<Point2> ends, starts;
        std::vector<double> vals;
        for (size_t i = 0; i < g.size(); ++i) {
            const Point2 P = at(g[i]);
            const double v = std::abs((P - P0).dot(d));
            if (i > 0 && v <= DIM_EPS) return badRefs("zero");
            const Point2 S = c.T(P), E = S + (H - beta(S)) * m;
            starts.push_back(S);
            ends.push_back(E);
            vals.push_back(v);
        }
        const double step = DIM_TEXT_HEIGHT + DIM_TEXT_GAP;
        std::vector<size_t> order(ends.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::stable_sort(order.begin(), order.end(), [&](size_t x, size_t y) { return (ends[x] - ends[0]).dot(d) < (ends[y] - ends[0]).dot(d); });
        struct Block {
            double sum = 0;
            size_t n = 0;
        };
        std::vector<Block> blocks;
        for (size_t k = 0; k < order.size(); ++k) {
            blocks.push_back({(ends[order[k]] - ends[0]).dot(d) - double(k) * step, 1});
            while (blocks.size() >= 2 && blocks[blocks.size() - 2].sum / double(blocks[blocks.size() - 2].n) > blocks.back().sum / double(blocks.back().n)) {
                blocks[blocks.size() - 2].sum += blocks.back().sum;
                blocks[blocks.size() - 2].n += blocks.back().n;
                blocks.pop_back();
            }
        }
        std::vector<double> shift(ends.size(), 0.0);
        bool spread = false;
        {
            size_t k = 0;
            for (const auto& b : blocks)
                for (size_t q = 0; q < b.n; ++q, ++k) {
                    const size_t i = order[k];
                    shift[i] = b.sum / double(b.n) + double(k) * step - (ends[i] - ends[0]).dot(d);
                    spread = spread || std::abs(shift[i]) > DIM_EPS;
                }
        }
        for (size_t i = 0; i < ends.size(); ++i) {
            if (std::abs(H - beta(starts[i])) > DIM_EPS) out.line(starts[i], ends[i]);
            const std::string t = i == 0 ? std::string("0") : composeText(c, a, formatDimensionLength(vals[i]));
            Point2 at0 = ends[i];
            if (spread) {
                at0 = ends[i] + sg * DIM_ORDINATE_JOG_MM * m + shift[i] * d;
                out.line(ends[i], at0);
            }
            out.text(t, at0 + sg * DIM_TEXT_GAP * m, ta, align);
            if (i == 0 || vals[i] >= res.value) res.value = vals[i], res.text = t;
        }
        if (c.ordinateLine) {
            double lo = 0, hi = 0;
            for (const auto& E : ends) lo = std::min(lo, (E - ends[0]).dot(d)), hi = std::max(hi, (E - ends[0]).dot(d));
            if (lo < -DIM_EPS) out.line(ends[0] - DIM_ORDINATE_ORIGIN_R * d, ends[0] + lo * d);
            if (hi > DIM_EPS) out.line(ends[0] + DIM_ORDINATE_ORIGIN_R * d, ends[0] + hi * d);
            out.circle(ends[0], DIM_ORDINATE_ORIGIN_R);
            for (size_t i = 1; i < ends.size(); ++i) {
                const double s = (ends[i] - ends[0]).dot(d);
                out.arrow(ends[i], Point2((s > 0 ? -1.0 : 1.0) * d));
            }
        }
        fillLayout(res, out, d, m, hmax, hmin);
        return okStatus();
    }
    struct Member {
        doc::SheetDimension dim;
        std::vector<RefGeom> geom;
        double value = 0;
        std::string text;
    };
    std::vector<Member> ms;
    auto sameRef = [](const doc::DimensionRef& x, const doc::DimensionRef& y) { return x.kind == y.kind && x.name == y.name && x.side == y.side; };
    bool closed = false;
    if (a.kind == "chain" && c.sheet)
        for (const auto& o : c.sheet->dimensions())
            if (o.kind == "linear" && o.view == a.view && o.orientation == a.orientation && o.refs.size() == 2 &&
                ((sameRef(o.refs[0], a.refs.front()) && sameRef(o.refs[1], a.refs.back())) ||
                 (sameRef(o.refs[1], a.refs.front()) && sameRef(o.refs[0], a.refs.back()))))
                closed = true;
    if (closed && !a.reference) res.references = 1;
    for (size_t i = 1; i < g.size(); ++i) {
        const size_t from = a.kind == "chain" ? i - 1 : 0;
        Member mb;
        mb.dim.id = a.id;
        mb.dim.kind = "linear";
        mb.dim.orientation = a.orientation;
        mb.dim.view = a.view;
        mb.dim.refs = {a.refs[from], a.refs[i]};
        mb.dim.tolerance = a.tolerance;
        mb.dim.offset = sg * DIM_MIN_OFFSET;
        mb.dim.reference = a.reference || (closed && i + 1 == g.size());
        mb.geom = {g[from], g[i]};
        Out dry{out.role, {}};
        DimensionPreview pr;
        if (auto st = linear(c, mb.dim, mb.geom, std::nullopt, dry, pr); !st) return st.error();
        mb.value = pr.value;
        mb.text = pr.text;
        ms.push_back(std::move(mb));
    }
    if (a.kind == "baseline")
        std::stable_sort(ms.begin(), ms.end(), [](const Member& x, const Member& y) { return x.value < y.value; });
    for (size_t k = 0; k < ms.size(); ++k) {
        Member& mb = ms[k];
        const double Hk = H + (a.kind == "baseline" ? sg * double(k) * DIM_GROUP_STEP : 0.0);
        double mmax = -1e300, mmin = 1e300;
        for (const auto& r : mb.geom) {
            std::vector<Point2> pts = r.kind == RefGeom::Kind::Segment ? std::vector<Point2>{c.T(r.a), c.T(r.b)} : std::vector<Point2>{c.T(r.point())};
            for (const auto& q : pts) mmax = std::max(mmax, beta(q)), mmin = std::min(mmin, beta(q));
        }
        mb.dim.offset = sg > 0 ? Hk - mmax : Hk - mmin;
        if (a.kind == "baseline" && a.stagger)
            mb.dim.textShift = (k % 2 == 0 ? -1.0 : 1.0) * (widthOf(mb.text) / 2 + DIM_TEXT_SHIFT_GAP);
        DimensionPreview pr;
        if (auto st = linear(c, mb.dim, mb.geom, std::nullopt, out, pr); !st) return st.error();
        res.value = std::max(res.value, pr.value);
        if (res.text.empty()) res.text = pr.text;
        res.modelTolerance = res.modelTolerance || pr.modelTolerance;
    }
    fillLayout(res, out, d, m, hmax, hmin);
    return okStatus();
}

void commonShelfLeaders(const Ctx& c, const doc::SheetDimension& a, const RefGeom& g, const Point2& C, const Point2& P, Out& out,
                        DimensionPreview& res) {
    std::vector<Point2> centres{C};
    for (size_t i = 0; i < c.st.names.edges.size(); ++i) {
        if (int(i) == g.edgeEntry) continue;
        auto e = edgeGeom(c, int(i));
        if (!e || e->kind != RefGeom::Kind::Arc || std::abs(e->radius - g.radius) > DIM_EPS) continue;
        const Point2 Ci = c.T(e->center);
        if (std::any_of(centres.begin(), centres.end(), [&](const Point2& q) { return (q - Ci).norm() <= DIM_EPS; })) continue;
        centres.push_back(Ci);
        ++res.commonShelf;
        if (!a.commonShelf) continue;
        double t = angleOf(P - Ci);
        if (!arcContains(e->start, e->end, t))
            t = std::abs(geom2::ccwSweep(t, e->start)) <= std::abs(geom2::ccwSweep(e->end, t)) ? e->start : e->end;
        const Point2 v = dirOf(t), Q = Ci + c.vp.scale * e->radius * v;
        out.line(Q, P);
        out.arrow(Q, -v);
    }
}

Status circular(const Ctx& c, doc::SheetDimension& a, const RefGeom& g, const std::optional<Point2>& cursor, Out& out, DimensionPreview& res) {
    if (g.kind != RefGeom::Kind::Circle && g.kind != RefGeom::Kind::Arc) return badRefs("refs");
    if (!g.arc.empty()) return badRefs("refs");
    const Point2 C = c.T(g.center);
    double R = c.vp.scale * g.radius;
    if (const auto* th = a.kind == "diameter" ? internalThreadOf(c, g.edgeEntry, -1) : nullptr; th && g.kind == RefGeom::Kind::Circle)
        R = c.vp.scale * detail::threadThinRadius(*th, c.vp.scale, 0);
    if (cursor && (*cursor - C).norm() > 0) {
        a.angle = angleOf(*cursor - C);
        a.offset = (*cursor - C).norm();
    }
    const bool dia = a.kind == "diameter";
    res.value = dia ? 2 * g.radius : g.radius;
    const ModelTol tol = modelTolerance(c, a, dia ? edgeFaces(c, g.edgeEntry) : std::vector<int>{}, g.radius, res.value);
    res.modelTolerance = tol.found;
    ModelText mtc = dia ? threadModelText(c, g.edgeEntry, -1) : ModelText{};
    if (dia && !mtc.text) mtc.prefix = sameHolesPrefix(c, g.edgeEntry, -1);
    if (dia && !mtc.text)
        if (const auto hp = ansiHolePrefix(c, g.edgeEntry))
            mtc.prefix = mtc.prefix ? mtc.prefix->substr(0, mtc.prefix->size() - 2) + *hp : *hp;
    res.sameHoles = dia && !mtc.text && mtc.prefix && !a.prefix && !a.text;
    res.text = composeText(c, a, formatDimensionLength(res.value), tol.text, false, mtc);
    const std::vector<Point2> signs = res.sameHoles ? holeCentres(c, g.edgeEntry) : std::vector<Point2>{};
    res.holeSigns = int(signs.size());
    const bool signed_ = a.holeSign && !signs.empty();
    if (signed_)
        for (const auto& q : signs) holeSign(out, *a.holeSign, q);
    if (mtc.leader && !a.text && !a.prefix) {
        const double wt0 = widthOf(res.text);
        const Point2 u0 = dirOf(a.angle);
        const Point2 P = C + std::max(R + DIM_SHELF_LEADER_MM, a.offset) * u0;
        out.arrow(C + R * u0, u0);
        out.line(C + R * u0, P);
        const double sg = u0.x() >= 0 ? 1.0 : -1.0, W = wt0 + 2 * DIM_SHELF_PAD;
        out.line(P, P + Point2(sg * W, 0));
        out.text(res.text, Point2((sg > 0 ? P.x() : P.x() - W) + DIM_SHELF_PAD, P.y() + DIM_TEXT_GAP), 0, "left bottom");
        return okStatus();
    }
    const double wt = widthOf(res.text);
    const Point2 u = dirOf(a.angle);
    const double s = a.offset;
    const bool brk = dia && a.brk;
    if (a.shelf || signed_) {
        const Point2 P = C + std::max(R + DIM_SHELF_LEADER_MM, s) * u;
        out.line(C + (brk ? -DIM_BREAK_OVERRUN : dia ? -R : 0.0) * u, P);
        out.arrow(C + R * u, -u);
        if (dia && !brk) out.arrow(C - R * u, u);
        const double sw = signed_ ? DIM_HOLE_SIGN_MM + DIM_SHELF_PAD : 0.0;
        const double sg = u.x() >= 0 ? 1.0 : -1.0, W = wt + sw + 2 * DIM_SHELF_PAD;
        out.line(P, P + Point2(sg * W, 0));
        const double x0 = (sg > 0 ? P.x() : P.x() - W) + DIM_SHELF_PAD;
        if (signed_) holeSign(out, *a.holeSign, Point2(x0 + DIM_HOLE_SIGN_MM / 2, P.y() + DIM_TEXT_GAP + DIM_TEXT_HEIGHT / 2));
        out.text(res.text, Point2(x0 + sw, P.y() + DIM_TEXT_GAP), 0, "left bottom");
        if (!dia) commonShelfLeaders(c, a, g, C, P, out, res);
        return okStatus();
    }
    if (a.jog && !dia) {
        const double lead = std::max(DIM_JOG_LEAD_MM, wt + 2 * DIM_ARROW_LEN);
        const Point2 P1 = C + std::max(0.0, R - lead) * u, n(-u.y(), u.x());
        const Point2 P2 = P1 + DIM_JOG_MM * n;
        out.line(C + R * u, P1);
        out.line(P1, P2);
        out.line(P2, P2 - DIM_JOG_TAIL_MM * u);
        out.arrow(C + R * u, -u);
        const double ta = readable(a.angle);
        out.text(res.text, C + (R - lead / 2) * u + DIM_TEXT_GAP * textNormal(ta), ta);
        return okStatus();
    }
    out.line(C + std::min(brk ? -DIM_BREAK_OVERRUN : dia ? -R : 0.0, s - wt / 2) * u, C + std::max(R, s + wt / 2) * u);
    out.arrow(C + R * u, -u);
    if (dia && !brk) out.arrow(C - R * u, u);
    const double ta = readable(a.angle);
    out.text(res.text, C + s * u + DIM_TEXT_GAP * textNormal(ta), ta);
    return okStatus();
}

struct ArcNumber {
    std::vector<std::pair<double, double>> arcs;
    Point2 at{0, 0};
    double angle = 0;
    const char* align = "center bottom";
};
ArcNumber arcNumber(const Point2& Os, double rho, double a0, double phi, const std::string& text, bool horizontal) {
    const double a1 = a0 + phi, am = a0 + phi / 2;
    ArcNumber n;
    if (!horizontal) {
        n.arcs = {{a0, a1}};
        n.angle = readable(am - PI / 2);
        n.at = Os + rho * dirOf(am) + DIM_TEXT_GAP * textNormal(n.angle);
        return n;
    }
    const Point2 u = dirOf(am);
    const double w = widthOf(text), h = DIM_TEXT_HEIGHT;
    n.align = "center middle";
    const double half = (std::abs(u.y()) * w + std::abs(u.x()) * h) / 2 + DIM_TEXT_GAP;
    const double gap = half / std::max(rho, DIM_EPS);
    if (rho * phi >= 2 * rho * gap + 2 * DIM_ARROW_LEN + DIM_ARROW_GAP) {
        n.arcs = {{a0, am - gap}, {am + gap, a1}};
        n.at = Os + rho * u;
        return n;
    }
    n.arcs = {{a0, a1}};
    const double outward = (std::abs(u.x()) * w + std::abs(u.y()) * h) / 2 + DIM_TEXT_GAP;
    n.at = Os + (rho + outward) * u;
    return n;
}

bool arrowsInward(const doc::SheetDimension& a, double len) {
    return a.arrows ? *a.arrows == "inside" : len >= 2 * DIM_ARROW_LEN + DIM_ARROW_GAP;
}

void arcDimension(Out& out, const doc::SheetDimension& a, const Point2& Os, double R, double a0, double phi, double rho, const std::string& text,
                  bool horizontal = false) {
    const double a1 = a0 + phi;
    for (double ai : {a0, a1}) {
        if (rho > R + DIM_EPS) out.line(Os + R * dirOf(ai), Os + (rho + DIM_EXT_OVERSHOOT) * dirOf(ai));
        else if (rho < R - DIM_EPS) out.line(Os + R * dirOf(ai), Os + (rho - DIM_EXT_OVERSHOOT) * dirOf(ai));
    }
    const ArcNumber n = arcNumber(Os, rho, a0, phi, text, horizontal);
    for (const auto& [s0, s1] : n.arcs) out.arc(Os, rho, s0, s1);
    const double inward = arrowsInward(a, rho * phi) ? 1.0 : -1.0;
    out.arrow(Os + rho * dirOf(a0), inward * Point2(-std::sin(a0), std::cos(a0)));
    out.arrow(Os + rho * dirOf(a1), inward * Point2(std::sin(a1), -std::cos(a1)));
    const double tw = widthOf(text);
    const bool shelf = a.place ? *a.place == "shelf" : !horizontal && tw > 0 && rho * phi < tw + 2 * DIM_ARROW_LEN + DIM_ARROW_GAP;
    if (shelf) {
        const double am = a0 + phi / 2;
        out.shelf(Os + rho * dirOf(am), dirOf(am), DIM_SHELF_LEADER_MM, text, tw, false);
        return;
    }
    out.text(text, n.at, n.angle, n.align);
}

Status arcLength(const Ctx& c, doc::SheetDimension& a, const std::vector<RefGeom>& g, const std::optional<Point2>& cursor, Out& out,
                 DimensionPreview& res) {
    if (g.size() != 1 || g[0].kind != RefGeom::Kind::Arc || !g[0].arc.empty()) return badRefs("refs");
    const Point2 Os = c.T(g[0].center);
    const double R = c.vp.scale * g[0].radius;
    if (cursor) a.offset = (*cursor - Os).norm() - R;
    const double phi = geom2::ccwSweepPositive(g[0].start, g[0].end);
    res.value = g[0].radius * phi;
    const ModelTol tol = modelTolerance(c, a, {}, 0, res.value);
    res.modelTolerance = tol.found;
    res.text = composeText(c, a, formatDimensionLength(res.value), tol.text);
    const double rho = std::max(R + a.offset, DIM_MIN_OFFSET);
    if (a.bisector && phi < PI - DIM_EPS && rho > R + DIM_EPS) {
        const Point2 b = dirOf(g[0].start + phi / 2);
        Point2 q[2];
        int i = 0;
        for (double ai : {g[0].start, g[0].start + phi}) {
            const Point2 p = R * dirOf(ai);
            const double pb = p.dot(b);
            const double t = -pb + std::sqrt(std::max(0.0, pb * pb - R * R + rho * rho));
            q[i++] = p + t * b;
            out.line(Os + p, Os + q[i - 1] + DIM_EXT_OVERSHOOT * b);
        }
        const double a0 = angleOf(q[0]);
        const double phi2 = 2 * std::asin(std::clamp((q[1] - q[0]).norm() / (2 * rho), 0.0, 1.0));
        res.span = rho * phi2;
        arcDimension(out, a, Os, rho, a0, phi2, rho, res.text);
        return okStatus();
    }
    res.span = rho * phi;
    arcDimension(out, a, Os, R, g[0].start, phi, rho, res.text);
    return okStatus();
}

Status angular(const Ctx& c, doc::SheetDimension& a, const std::vector<RefGeom>& gIn, const std::optional<Point2>& cursor, Out& out,
               DimensionPreview& res) {
    for (const auto& r : gIn)
        if (!r.arc.empty()) return badRefs("refs");
    std::vector<RefGeom> g = gIn;
    if (g.size() == 3) {
        for (const auto& r : g)
            if (!r.pointLike()) return badRefs("refs");
        const Point2 O = g[0].point();
        std::vector<RefGeom> seg;
        for (int i = 1; i <= 2; ++i) {
            const Point2 P = g[size_t(i)].point();
            if ((P - O).norm() <= DIM_EPS) return badRefs("zero");
            RefGeom s;
            s.kind = RefGeom::Kind::Segment;
            s.a = O, s.b = P;
            s.p1 = Point3(O.x() * c.vp.r + O.y() * c.vp.u), s.p2 = Point3(P.x() * c.vp.r + P.y() * c.vp.u);
            s.dir3 = (s.p2 - s.p1).normalized();
            s.depth = s.depthMin = std::max(g[0].depth, g[size_t(i)].depth);
            seg.push_back(s);
        }
        g = std::move(seg);
    }
    if (g.size() == 1) {
        if (g[0].kind != RefGeom::Kind::Arc) return badRefs("refs");
        const Point2 Os = c.T(g[0].center);
        if (cursor && (*cursor - Os).norm() > 0) {
            a.angle = angleOf(*cursor - Os);
            a.offset = std::max((*cursor - Os).norm(), DIM_MIN_OFFSET);
        }
        const double phi = geom2::ccwSweepPositive(g[0].start, g[0].end);
        res.value = phi * 180 / PI;
        const ModelTol tol = modelTolerance(c, a, {}, 0, res.value, g[0].radius);
        res.modelTolerance = tol.found;
        res.text = composeText(c, a, formatDimensionAngle(res.value), tol.text);
        res.span = a.offset * phi;
        arcDimension(out, a, Os, c.vp.scale * g[0].radius, g[0].start, phi, a.offset, res.text, c.horizontalAngles);
        return okStatus();
    }
    if (g.size() != 2 || g[0].kind != RefGeom::Kind::Segment || g[1].kind != RefGeom::Kind::Segment) return badRefs("refs");
    const Point2 t1 = (g[0].b - g[0].a).normalized(), t2 = (g[1].b - g[1].a).normalized();
    const auto cornerPoint = geom2::lineLine(g[0].a, t1, g[1].a, t2, DIM_PARALLEL_TOL);
    if (!cornerPoint) return badRefs("parallel");
    const Point2 O = *cornerPoint;
    const Point2 Os = c.T(O);
    const bool fixed = a.sector.has_value();
    if (cursor && (*cursor - Os).norm() > 0) {
        a.angle = angleOf(*cursor - Os);
        a.offset = std::max((*cursor - Os).norm(), DIM_MIN_OFFSET);
    }
    const AngleSector sec = angleSector(t1, t2, a.angle, a.sector);
    if (cursor) {
        if (fixed) a.angle = sec.angle;
        else a.sector = sec.sector;
    }
    res.sector = sec.sector;
    const double s1g = sec.drawn[0], s2g = sec.drawn[1];
    const Point2 s1 = s1g * t1, s2 = s2g * t2;
    const double dot3 = std::clamp((s1g * g[0].dir3).dot(s2g * g[1].dir3), -1.0, 1.0);
    res.value = std::acos(dot3) * 180 / PI;
    const double side = std::min((g[0].p2 - g[0].p1).norm(), (g[1].p2 - g[1].p1).norm());
    const ModelTol tol = modelTolerance(c, a, {}, 0, res.value, side > 0 ? std::optional<double>(side) : std::nullopt);
    res.modelTolerance = tol.found;
    res.text = composeText(c, a, formatDimensionAngle(res.value), tol.text, false, sourceModelText(c, a));
    const double a0 = sec.a0, phi = sec.phi, a1 = a0 + phi;
    const double rho = a.offset;
    res.span = rho * phi;
    for (int i = 0; i < 2; ++i) {
        const Point2 si = i == 0 ? s1 : s2;
        const double ta = (c.T(g[i].a) - Os).dot(si), tb = (c.T(g[i].b) - Os).dot(si);
        const double tmin = std::min(ta, tb), tmax = std::max(ta, tb);
        if (rho > tmax + DIM_EPS) out.line(Os + tmax * si, Os + (rho + DIM_EXT_OVERSHOOT) * si);
        else if (rho < tmin - DIM_EPS) out.line(Os + tmin * si, Os + (rho - DIM_EXT_OVERSHOOT) * si);
    }
    const ArcNumber n = arcNumber(Os, rho, a0, phi, res.text, c.horizontalAngles);
    for (const auto& [s0, s1] : n.arcs) out.arc(Os, rho, s0, s1);
    const double inward = arrowsInward(a, rho * phi) ? 1.0 : -1.0;
    out.arrow(Os + rho * dirOf(a0), inward * Point2(-std::sin(a0), std::cos(a0)));
    out.arrow(Os + rho * dirOf(a1), inward * Point2(std::sin(a1), -std::cos(a1)));
    const double am = std::fmod(a0 + phi / 2 + 4 * PI, 2 * PI);
    const bool zone = a.place ? *a.place == "shelf"
                              : c.zoneShelf && !c.horizontalAngles &&
                                    ((am > DIM_ZONE_EPS && am < PI / 6 - DIM_ZONE_EPS) || (am > PI + DIM_ZONE_EPS && am < PI + PI / 6 - DIM_ZONE_EPS));
    if (zone) {
        out.shelf(Os + rho * dirOf(am), dirOf(am), DIM_SHELF_LEADER_MM, res.text, widthOf(res.text), false);
        return okStatus();
    }
    out.text(res.text, n.at, n.angle, n.align);
    return okStatus();
}

Status pathLength(const Ctx& c, doc::SheetDimension& a, const std::optional<Point2>& cursor, Out& out, DimensionPreview& res) {
    double total = 0;
    int first = -1;
    for (const auto& r : a.refs) {
        if (r.kind != "edge" || !r.arc.empty()) return badRefs("refs");
        const auto rr = naming::resolve(r.name, naming::EntityKind::Edge, c.st.names);
        if (const auto fate = naming::refFate(rr, false); fate != naming::RefFate::Resolved)
            return Error(fate == naming::RefFate::Lost ? "DRAWING_DIM_REF_LOST" : "DRAWING_DIM_REF_AMBIGUOUS").with("name", r.name);
        const int idx = rr.entities.front().index;
        if (first < 0) first = idx;
        total += c.st.names.edges.at(size_t(idx)).measure;
    }
    if (first < 0) return badRefs("refs");
    auto g = edgeGeom(c, first);
    if (!g) return g.error();
    Point2 S;
    switch (g->kind) {
        case RefGeom::Kind::Segment: S = c.T((g->a + g->b) / 2); break;
        case RefGeom::Kind::Arc: S = c.T(g->center) + c.vp.scale * g->radius * dirOf(g->start + geom2::ccwSweepPositive(g->start, g->end) / 2); break;
        case RefGeom::Kind::Circle: S = c.T(g->center) + c.vp.scale * g->radius * dirOf(MODEL_DIM_CIRCLE_ANGLE); break;
        case RefGeom::Kind::Curve: {
            auto poly = curvePolylines(c, *g);
            if (!poly) return poly.error();
            const auto& pl = poly->front();
            S = c.T(c.vp.toView(pl[pl.size() / 2]));
            break;
        }
        case RefGeom::Kind::Point: return badRefs("refs");
    }
    if (cursor && (*cursor - S).norm() > 0) {
        a.angle = angleOf(*cursor - S);
        a.offset = (*cursor - S).norm();
    }
    res.value = total;
    const ModelTol tol = modelTolerance(c, a, {}, 0, res.value);
    res.modelTolerance = tol.found;
    res.text = composeText(c, a, formatDimensionLength(res.value), tol.text);
    out.shelf(S, dirOf(a.angle), std::max(a.offset, DIM_MIN_OFFSET), res.text, widthOf(res.text), true);
    return okStatus();
}

void clipToCircle(std::vector<Primitive>& prims, const Point2& K, double R) {
    std::vector<Primitive> kept;
    for (auto& p : prims) {
        if (p.kind == PrimitiveKind::Line && p.points.size() == 2) {
            const Point2 A = p.points[0], v = p.points[1] - p.points[0];
            const double qa = v.squaredNorm(), qb = 2 * v.dot(A - K), qc = (A - K).squaredNorm() - R * R;
            if (qa <= 0) {
                if (qc <= 0) kept.push_back(std::move(p));
                continue;
            }
            const double disc = qb * qb - 4 * qa * qc;
            if (disc < 0) continue;
            const double t0 = std::max(0.0, (-qb - std::sqrt(disc)) / (2 * qa)), t1 = std::min(1.0, (-qb + std::sqrt(disc)) / (2 * qa));
            if (t1 - t0 <= 1e-12) continue;
            p.points = {A + t0 * v, A + t1 * v};
            kept.push_back(std::move(p));
        } else if (p.kind == PrimitiveKind::Polyline && p.filled && !p.points.empty()) {
            if ((p.points[0] - K).norm() <= R + DIM_EPS) kept.push_back(std::move(p));
        } else {
            kept.push_back(std::move(p));
        }
    }
    prims = std::move(kept);
}

}

namespace dimdetail {

std::string sameHolesText(int n, bool ansi) {
    if (ansi) return std::to_string(n) + "X \xC3\x98";
    return std::to_string(n) + " \xD0\xBE\xD1\x82\xD0\xB2. \xC3\x98";
}

std::string patternStepsPrefix(int gaps, bool ansi) { return std::to_string(gaps) + (ansi ? "X " : "\xC3\x97"); }

std::optional<std::string> holeWallSymbol(const std::string& faceName) {
    if (faceName.find(".side(s3/") != std::string::npos) return std::string("\xE2\x8C\xB4\xC3\x98");
    if (faceName.find(".side(s5/") != std::string::npos) return std::string("\xE2\x8C\xB5\xC3\x98");
    return std::nullopt;
}

Ctx makeCtx(const doc::Document& d, const doc::Element* drawing, const doc::Sheet& sheet, const std::string& viewId, const Setup& su,
            const ModelProvider& models, FitCache* fits) {
    const doc::Document* md = su.vp.base ? viewModelDocument(d, *su.vp.base, &models) : &d;
    Ctx c{su.vp, stateOrEmpty(su.state), models.kernel(), su.vp.base ? detail::annotatedModel(d, *su.vp.base, &models) : nullptr,
          md ? md : &d, fits};
    c.sheet = &sheet;
    c.constructionRef = &constructionRefGeom;
    c.viewId = viewId;
    c.bends = &su.bends;
    if (su.vp.base) c.modelElement = viewModelElement(d, *su.vp.base, &models);
    const DrawingKind kind = drawing ? drawingKind(*drawing) : DrawingKind::Gost;
    c.iso = kind == DrawingKind::Iso || kind == DrawingKind::Ansi;
    c.horizontalAngles = kind == DrawingKind::Gb || kind == DrawingKind::Ansi;
    c.chamferC = kind == DrawingKind::Gb;
    c.referenceStar = kind == DrawingKind::Gost;
    c.arcSignAbove = kind == DrawingKind::Gost;
    c.holeCount = kind == DrawingKind::Gost;
    c.zoneShelf = kind == DrawingKind::Gost;
    c.patternTotal = kind == DrawingKind::Gost;
    c.threadLeader = kind == DrawingKind::Gost;
    c.ordinateLine = kind == DrawingKind::Gost;
    c.allReference = !sheet.dimensions().empty() &&
                     std::all_of(sheet.dimensions().begin(), sheet.dimensions().end(), [](const doc::SheetDimension& x) { return x.reference; });
    c.facePlane = su.vp.base->orientation() == "iso";
    if (const int vi = sheet.viewIndex(viewId); vi >= 0) {
        const auto& v = sheet.views()[size_t(vi)];
        if (v.kind() == "detail") c.clip = std::pair{Point2(v.position()[0], v.position()[1]), v.radius() * su.vp.scale};
    }
    return c;
}

namespace {
struct ShareHit {
    size_t line = 0, seg = 0;
    double w = 0;
};
template <class P, class ToView>
std::optional<ShareHit> atShare(const std::vector<std::vector<P>>& polys, double at, ToView view) {
    double total = 0;
    for (const auto& pl : polys)
        for (size_t i = 1; i < pl.size(); ++i) total += (view(pl[i]) - view(pl[i - 1])).norm();
    if (!(total > 0)) return std::nullopt;
    double rest = std::clamp(at, 0.0, 1.0) * total;
    std::optional<ShareHit> last;
    for (size_t k = 0; k < polys.size(); ++k)
        for (size_t i = 1; i < polys[k].size(); ++i) {
            const double l = (view(polys[k][i]) - view(polys[k][i - 1])).norm();
            if (l <= 0) continue;
            last = ShareHit{k, i, 1.0};
            if (rest <= l) return ShareHit{k, i, rest / l};
            rest -= l;
        }
    return last;
}
}

Result<CurveLocal> curveLocal(const Ctx& c, const RefGeom& g, double at, bool needCurvature) {
    if (g.kind != RefGeom::Kind::Curve || g.edgeEntry < 0 || g.set.face >= 0) return badRefs("curveType");
    auto poly = curvePolylines(c, g);
    if (!poly) return poly.error();
    const auto hit = atShare(*poly, at, [&](const Point3& q) { return c.vp.toView(q); });
    if (!hit) return badRefs("edgeOnView");
    const auto& pl = (*poly)[hit->line];
    const Point3 Q = pl[hit->seg - 1] + hit->w * (pl[hit->seg] - pl[hit->seg - 1]);
    const auto& e = c.st.names.edges.at(size_t(g.edgeEntry));
    auto ev = kernel::geometry(c.k).edgeEvaluator(c.st.bodies.at(size_t(e.body)).shape, e.logical);
    if (!ev || !*ev) return badRefs("curveType");
    const kernel::GeometryEvaluator& E = **ev;
    double t = 0;
    if (!E.nearest(Q, &t)) return badRefs("curveType");
    auto evalAt = [&](double s, Point3& p, Vec3& d1, Vec3& d2) {
        std::array<Vec3, 2> D1{};
        std::array<Vec3, 3> D2{};
        if (!E.eval(&s, p, D1, D2)) return false;
        d1 = D1[0], d2 = D2[0];
        return true;
    };
    Point3 P;
    Vec3 d1, d2;
    if (!evalAt(t, P, d1, d2)) return badRefs("curveType");
    auto onView = [&](const Vec3& v) { return Point2(v.dot(c.vp.r), v.dot(c.vp.u)); };
    const Point2 v = onView(d1), w = onView(d2);
    if (!(v.norm() > DIM_EPS * std::max(1.0, d1.norm()))) return badRefs("edgeOnView");
    const double h = 1e-6 * std::max(E.hi[0] - E.lo[0], 1e-9);
    Point3 Pa, Pb;
    Vec3 a1, a2, b1, b2;
    if (evalAt(std::max(E.lo[0], t - h), Pa, a1, a2) && evalAt(std::min(E.hi[0], t + h), Pb, b1, b2)) {
        const Point2 ta = onView(a1), tb = onView(b1);
        if (ta.norm() > 0 && tb.norm() > 0 &&
            std::acos(std::clamp(ta.normalized().dot(tb.normalized()), -1.0, 1.0)) > DIM_CURVE_KINK_TOL)
            return badRefs("kink");
    }
    CurveLocal out;
    out.P = P;
    out.p = c.vp.toView(P);
    out.t = v.normalized();
    out.tangent3 = d1.normalized();
    out.kappa = (v.x() * w.y() - v.y() * w.x()) / std::pow(v.norm(), 3);
    if (needCurvature && !(std::abs(out.kappa) > DIM_CURVATURE_MIN)) return badRefs("curvature");
    return out;
}

std::optional<HoleCalloutData> holeCalloutData(const Ctx& c, int faceEntry) {
    if (faceEntry < 0 || size_t(faceEntry) >= c.st.names.faces.size() || !c.modelElement) return std::nullopt;
    const auto& f0 = c.st.names.faces[size_t(faceEntry)];
    const doc::Feature* hole = nullptr;
    for (const auto& fp : c.modelElement->features())
        if (fp && fp->type() == doc::FeatureType::Hole && !fp->suppressed() && fp->pattern() && f0.base.find(fp->id() + ".side(s") != std::string::npos) hole = fp.get();
    if (!hole) return std::nullopt;
    const kernel::Shape& shape = c.st.bodies.at(size_t(f0.body)).shape;
    const kernel::SurfaceInfo s0 = kernel::geometry(c.k).faceSurface(shape, f0.face);
    const auto ax = kernel::revolutionAxis(s0);
    if (!ax) return std::nullopt;
    const Vec3 a = ax->dir.normalized();
    struct Part {
        int entry = -1;
        kernel::SurfaceInfo si;
        double lo = 1e300, hi = -1e300, rmax = 0;
    };
    auto partOf = [&](const char* step) -> std::optional<Part> {
        const std::string key = hole->id() + ".side(" + step + "/";
        for (size_t i = 0; i < c.st.names.faces.size(); ++i) {
            const auto& f = c.st.names.faces[i];
            if (f.body != f0.body || f.base.find(key) == std::string::npos) continue;
            const kernel::SurfaceInfo si = kernel::geometry(c.k).faceSurface(shape, f.face);
            const auto fa = kernel::revolutionAxis(si);
            if (!fa || 1 - std::abs(fa->dir.normalized().dot(a)) > DIM_PARALLEL_TOL || (fa->point - ax->point).cross(a).norm() > MODEL_DIM_MATCH_TOL)
                continue;
            Part p;
            p.entry = int(i);
            p.si = si;
            for (const auto& e : c.st.names.edges) {
                if (e.body != f0.body || (e.f1 != int(i) && e.f2 != int(i))) continue;
                const kernel::CurveInfo ci = kernel::geometry(c.k).edgeCurve(shape, e.logical);
                if (ci.kind != kernel::CurveInfo::Kind::Circle) continue;
                const double s = (ci.center - ax->point).dot(a);
                p.lo = std::min(p.lo, s), p.hi = std::max(p.hi, s), p.rmax = std::max(p.rmax, ci.radius);
            }
            return p;
        }
        return std::nullopt;
    };
    const auto wall = partOf("s1");
    if (!wall || wall->si.kind != kernel::SurfaceInfo::Kind::Cylinder) return std::nullopt;
    HoleCalloutData h;
    h.diameter = 2 * wall->si.radius;
    h.count = std::max(1, sameHolesCount(c, -1, wall->entry));
    const Json& def = hole->pattern()->def();
    const std::string kind = def.value("kind", std::string("simple"));
    if (def.contains("end") && def["end"].is_object() && def["end"].value("type", std::string()) == "blind" && def["end"].contains("depth") && c.md) {
        const Json& dj = def["end"]["depth"];
        if (auto q = expr::evaluateField(dj.is_string() ? dj.get<std::string>() : dj.dump(), expr::Expected(expr::LENGTH),
                                         regen::documentVariables(*c.md).env(), regen::documentUnits(*c.md)))
            h.depth = q->value;
    }
    if (kind == "tapped")
        if (const auto* t = threadEntryAt(c, wall->si.point, wall->si.dir, wall->si.radius)) {
            h.thread = threadText(regen::threadLabel(t->designation, t->left));
            h.threadDepth = t->length;
        }
    if (kind == "counterbore")
        if (const auto cb = partOf("s3"); cb && cb->si.kind == kernel::SurfaceInfo::Kind::Cylinder && cb->hi > cb->lo)
            h.counterbore = std::pair{2 * cb->si.radius, cb->hi - cb->lo};
    if (kind == "countersink")
        if (const auto cs = partOf("s5"); cs && cs->si.kind == kernel::SurfaceInfo::Kind::Cone && cs->rmax > 0)
            h.countersink = std::pair{2 * cs->rmax, 2 * cs->si.halfAngle * 180 / PI};
    return h;
}

Result<HoleCallout> holeCalloutAt(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const std::string& viewId,
                                  const std::string& face, const ModelProvider& models, const SheetGraphics* built) {
    bool viewError = false;
    auto su = setup(sheet, viewId, models, viewError, built);
    if (!su) return su.error();
    const Ctx c = makeCtx(d, &drawing, sheet, viewId, *su, models, nullptr);
    const auto af = detail::resolveAnnotationFace(c.k, c.st, face);
    if (!af) return Error("DRAWING_MARK_SOURCE_LOST").with("source", face);
    const auto h = holeCalloutData(c, af->entry);
    if (!h) return Error("DRAWING_HOLE_CALLOUT_NOT_HOLE").with("source", face);
    HoleCallout out;
    out.data = *h;
    out.text = calloutText(*h, drawingKind(drawing) == DrawingKind::Gost);
    out.at = c.T(c.vp.toView(af->anchor));
    if (const auto ax = kernel::revolutionAxis(af->surface); ax && 1 - std::abs(ax->dir.normalized().dot(c.vp.n)) <= DIM_PARALLEL_TOL) {
        const Point2 C = c.T(c.vp.toView(ax->point));
        out.at = C + c.vp.scale * h->diameter / 2 * Point2(std::cos(PI / 4), std::sin(PI / 4));
    }
    return out;
}

}

Result<std::string> contract::holeCalloutText(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const std::string& viewId,
                                              const std::string& face, const ModelProvider& models) {
    const ScopedDecimalSeparator sep(drawingDecimalSeparator(drawing));
    const ScopedInchDimensions inch(drawingInchDimensions(d, drawing));
    auto r = dimdetail::holeCalloutAt(d, drawing, sheet, viewId, face, models, nullptr);
    if (!r) return r.error();
    return r->text;
}

double contract::curveShareAt(const std::vector<std::vector<Point2>>& polylines, const Point2& q) {
    double total = 0, best = 1e300, bestAt = 0, run = 0;
    for (const auto& pl : polylines)
        for (size_t i = 1; i < pl.size(); ++i) total += (pl[i] - pl[i - 1]).norm();
    if (!(total > 0)) return 0;
    for (const auto& pl : polylines)
        for (size_t i = 1; i < pl.size(); ++i) {
            const Point2 ab = pl[i] - pl[i - 1];
            const double l = ab.norm();
            if (l <= 0) continue;
            const double t = std::clamp((q - pl[i - 1]).dot(ab) / (l * l), 0.0, 1.0);
            const double dist = (pl[i - 1] + t * ab - q).norm();
            if (dist < best) best = dist, bestAt = run + t * l;
            run += l;
        }
    return std::clamp(bestAt / total, 0.0, 1.0);
}

namespace dimdetail {

Result<Setup> setup(const doc::Sheet& sheet, const std::string& viewId, const ModelProvider& models, bool& viewError, const SheetGraphics* built) {
    viewError = false;
    if (sheet.viewIndex(viewId) < 0) return Error("DRAWING_DIM_VIEW_NOT_FOUND").with("view", viewId);
    auto vp = viewMapping(sheet, viewId, models);
    if (!vp) {
        viewError = true;
        return vp.error();
    }
    if (built)
        for (const auto& pl : built->placements)
            if (pl.view == viewId) vp->offset = pl.offset, vp->scale = pl.scale, vp->breaks = pl.breaks;
    auto st = viewModelState(sheet, viewId, models);
    if (!st) {
        viewError = true;
        return st.error();
    }
    Setup su{*vp, *st, {}};
    if (vp->base && vp->base->flat()) su.bends = flatBends(models, *vp->base);
    return su;
}

const regen::PartState& stateOrEmpty(const regen::StatePtr& s) {
    static const regen::PartState empty;
    return s ? *s : empty;
}

Result<DimensionPreview> build(const doc::Document& d, const doc::Element* drawing, const doc::Sheet& sheet, const doc::SheetDimension& a0,
                               const std::optional<Point2>& cursor, const ModelProvider& models, bool& viewError, const SheetGraphics* built,
                               FitCache* fits) {
    auto su = setup(sheet, a0.view, models, viewError, built);
    if (!su) return su.error();
    std::optional<ScopedDecimalSeparator> sep;
    std::optional<ScopedInchDimensions> inch;
    if (drawing) sep.emplace(drawingDecimalSeparator(*drawing)), inch.emplace(drawingInchDimensions(d, *drawing));
    FitCache local;
    const AnsiDimensions ansiScope(drawing);
    const Ctx c = makeCtx(d, drawing, sheet, a0.view, *su, models, fits ? fits : &local);
    DimensionPreview res;
    res.dimension = a0;
    doc::SheetDimension& a = res.dimension;
    Out out{"dim:" + a.id, {}};
    out.frame = a.exact;
    if (a.kind == "linear" && a.terminator) out.terminator = *a.terminator;
    out.arcSign = a.kind == "arcLength" && c.arcSignAbove && !a.prefix;
    out.underline = a.notToScale;
    setHalfImage(out, sheet, a.view, built);
    out.sign = a.sign.value_or(std::string());
    if (c.iso) out.arrowAngleDeg = DIM_ISO_ARROW_ANGLE_DEG;
    Status s = okStatus();
    if (a.kind == "pathLength") {
        s = pathLength(c, a, cursor, out, res);
    } else {
        std::vector<RefGeom> g;
        for (const auto& r : a.refs) {
            auto rg = refGeom(c, r);
            if (!rg) return rg.error();
            g.push_back(*rg);
        }
        if (a.kind == "linear")
            for (auto& x : g)
                if (x.meridian) x.kind = RefGeom::Kind::Curve;
        std::optional<Point2> curvatureAt;
        if (a.kind == "angle" || a.kind == "diameter" || a.kind == "radius")
            for (size_t i = 0; i < g.size() && i < a.refs.size(); ++i) {
                if (g[i].kind != RefGeom::Kind::Curve || !a.refs[i].at) continue;
                const bool round = a.kind != "angle";
                auto L = curveLocal(c, g[i], *a.refs[i].at, round);
                if (!L) return L.error();
                RefGeom x;
                x.depth = g[i].depth, x.depthMin = g[i].depthMin;
                if (!round) {
                    x.kind = RefGeom::Kind::Segment;
                    x.a = L->p - DIM_CURVE_TANGENT_HALF * L->t, x.b = L->p + DIM_CURVE_TANGENT_HALF * L->t;
                    x.p1 = x.p2 = L->P;
                    x.dir3 = L->tangent3;
                } else {
                    x.kind = RefGeom::Kind::Arc;
                    x.radius = 1 / std::abs(L->kappa);
                    x.center = L->p + (1 / L->kappa) * Point2(-L->t.y(), L->t.x());
                    const double a0 = angleOf(L->p - x.center);
                    x.start = a0 - DIM_CURVE_TANGENT_HALF / x.radius, x.end = a0 + DIM_CURVE_TANGENT_HALF / x.radius;
                    curvatureAt = L->p;
                }
                g[i] = x;
            }
        if (a.kind == "linear") s = g.empty() || g.size() > 2 ? Status(badRefs("refs")) : linear(c, a, g, cursor, out, res);
        else if (a.kind == "diameter" || a.kind == "radius") {
            if (curvatureAt && g.size() == 1) {
                const Point2 C = c.T(g[0].center);
                a.angle = angleOf(c.T(*curvatureAt) - C);
                if (cursor) a.offset = (*cursor - C).norm();
                s = circular(c, a, g[0], std::nullopt, out, res);
            } else {
                s = g.size() != 1 ? Status(badRefs("refs")) : circular(c, a, g[0], cursor, out, res);
            }
        }
        else if (a.kind == "angle") s = angular(c, a, g, cursor, out, res);
        else if (a.kind == "arcLength") s = arcLength(c, a, g, cursor, out, res);
        else if (a.kind == "baseline" || a.kind == "chain" || a.kind == "ordinate") s = group(c, a, g, cursor, out, res);
        else s = badRefs("refs");
    }
    if (!s) return s.error();
    if (a.reference)
        res.references = a.kind == "baseline" || a.kind == "chain" || a.kind == "ordinate" ? int(a.refs.size()) - 1 : 1;
    if (c.clip) clipToCircle(out.prims, c.clip->first, c.clip->second);
    if (a.fit)
        for (auto& p : out.prims) p.local = true;
    res.primitives = std::move(out.prims);
    return res;
}

}

namespace {
thread_local bool inchScope = false;
}

ScopedInchDimensions::ScopedInchDimensions(bool on) : prev_(inchScope) { inchScope = on; }
ScopedInchDimensions::~ScopedInchDimensions() { inchScope = prev_; }
bool inchDimensions() { return inchScope; }

bool drawingInchDimensions(const doc::Document& d, const doc::Element& drawing) {
    return drawingKind(drawing) == DrawingKind::Ansi && d.lengthUnit() == "in";
}

std::string formatInch(double inches, int maxDecimals, int minDecimals) {
    std::string s = fixedTrimmed(inches, maxDecimals);
    if (s == "0" || s == "-0") return "0";
    const bool neg = !s.empty() && s[0] == '-';
    if (neg) s.erase(0, 1);
    size_t dot = s.find('.');
    if (dot == std::string::npos && minDecimals > 0) {
        s += '.';
        dot = s.size() - 1;
    }
    if (dot != std::string::npos)
        while (int(s.size() - dot - 1) < minDecimals) s += '0';
    if (s.rfind("0.", 0) == 0) s.erase(0, 1);
    return localizeNumber((neg ? "-" : "") + s);
}

std::string formatDimensionLength(double mm) {
    if (inchScope) return formatInch(mm / MM_PER_INCH, DIM_INCH_DECIMALS, DIM_INCH_MIN_DECIMALS);
    return localizeNumber(fixedTrimmed(mm, DIM_DECIMALS));
}

std::string contract::formatDimensionAngle(double deg) {
    const long long m = std::llround(std::nearbyint(deg * 60));
    const long long D = m / 60, M = m % 60;
    std::string s = std::to_string(D) + "\xC2\xB0";
    if (M != 0) s += std::to_string(M) + "\xE2\x80\xB2";
    return s;
}

void appendDimensions(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models, SheetGraphics& out) {
    FitCache fits;
    for (const auto& a : sheet.dimensions()) {
        if (std::find(out.pending.begin(), out.pending.end(), a.view) != out.pending.end()) {
            out.pending.push_back(a.id);
            continue;
        }
        if (std::any_of(out.errors.begin(), out.errors.end(), [&](const ViewError& e) { return e.view == a.view; })) continue;
        bool viewError = false;
        auto r = build(d, &drawing, sheet, a, std::nullopt, models, viewError, &out, &fits);
        if (!r) {
            if (r.error().code == VIEW_PENDING) out.pending.push_back(a.id);
            else if (!viewError) {
                const std::string* detail = r.error().stringParam("detail");
                if (r.error().code == "DRAWING_DIM_BAD_REFS" && detail && *detail == "cut")
                    out.warnings.push_back({a.id, Error("DRAWING_DIM_CUT_OFF").with("id", a.id)});
                out.errors.push_back({a.id, r.error()});
            }
            continue;
        }
        for (auto& p : r->primitives) out.primitives.push_back(std::move(p));
        out.referenceDimensions += r->references;
    }
}

Result<DimensionPreview> contract::previewDimension(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const doc::SheetDimension& a,
                                          const std::optional<Point2>& cursor, const ModelProvider& models) {
    bool viewError = false;
    return build(d, &drawing, sheet, a, cursor, models, viewError);
}

std::vector<Error> contract::dimensionRefErrors(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const doc::SheetDimension& a,
                                      const ModelProvider& models) {
    std::vector<Error> out;
    bool viewError = false;
    auto su = setup(sheet, a.view, models, viewError);
    if (!su) return out;
    const AnsiDimensions ansiScope(&drawing);
    const Ctx c = makeCtx(d, &drawing, sheet, a.view, *su, models, nullptr);
    for (size_t i = 0; i < a.refs.size(); ++i) {
        auto g = refGeom(c, a.refs[i]);
        if (!g && g.error().code != VIEW_PENDING) out.push_back(Error(g.error()).with("ref", double(i)));
    }
    return out;
}

Result<doc::SheetDimension> contract::supplementaryDimension(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                                   const doc::SheetDimension& a, const ModelProvider& models) {
    if (a.kind != "angle" || a.refs.size() != 2) return badRefs("refs");
    bool viewError = false;
    auto built = build(d, &drawing, sheet, a, std::nullopt, models, viewError);
    if (!built) return built.error();
    auto su = setup(sheet, a.view, models, viewError);
    if (!su) return su.error();
    const AnsiDimensions ansiScope(&drawing);
    const Ctx c = makeCtx(d, &drawing, sheet, a.view, *su, models, nullptr);
    Point2 t[2];
    for (int i = 0; i < 2; ++i) {
        auto g = refGeom(c, a.refs[size_t(i)]);
        if (!g) return g.error();
        if (g->kind != RefGeom::Kind::Segment) return badRefs("refs");
        t[i] = (g->b - g->a).normalized();
    }
    const AngleSector sec = supplementarySector(t[0], t[1], a.angle, built->sector);
    doc::SheetDimension r = a;
    r.sector = sec.sector;
    r.angle = sec.angle;
    return r;
}

namespace {

std::string edgeLineFace(const Ctx& c, const naming::EdgeEntry& e) {
    const auto& faces = c.st.names.faces;
    std::string first;
    for (const int fi : {e.f1, e.f2}) {
        if (fi < 0 || size_t(fi) >= faces.size()) continue;
        const auto& fe = faces[size_t(fi)];
        if (first.empty()) first = fe.full;
        const kernel::SurfaceInfo si = kernel::geometry(c.k).faceSurface(c.st.bodies.at(size_t(fe.body)).shape, fe.face);
        if (si.kind == kernel::SurfaceInfo::Kind::Plane && std::abs(si.dir.normalized().dot(c.vp.n)) <= DIM_PARALLEL_TOL) return fe.full;
    }
    return first;
}

}

namespace {

class DrawnLines {
public:
    explicit DrawnLines(const std::vector<Primitive>& prims) {
        for (const auto& p : prims) {
            switch (p.kind) {
                case PrimitiveKind::Line:
                    if (p.points.size() == 2) add(p.points[0], p.points[1]);
                    break;
                case PrimitiveKind::Polyline:
                    for (size_t i = 0; i + 1 < p.points.size(); ++i) add(p.points[i], p.points[i + 1]);
                    if (p.closed && p.points.size() > 2) add(p.points.back(), p.points.front());
                    break;
                case PrimitiveKind::Circle:
                case PrimitiveKind::Arc: {
                    const double sweep = p.kind == PrimitiveKind::Circle ? 2 * PI : geom2::ccwSweepPositive(p.start, p.end);
                    const double a0 = p.kind == PrimitiveKind::Circle ? 0.0 : p.start;
                    const int n = std::clamp(int(std::ceil(sweep * p.radius / VIEW_DRAWN_STEP_MM)), 8, 2048);
                    for (int i = 0; i < n; ++i)
                        add(p.center + p.radius * dirOf(a0 + sweep * i / n), p.center + p.radius * dirOf(a0 + sweep * (i + 1) / n));
                    break;
                }
                default: break;
            }
        }
    }
    bool near(const Point2& q) const {
        const auto [cx, cy] = cell(q);
        for (int i = cx - 1; i <= cx + 1; ++i)
            for (int j = cy - 1; j <= cy + 1; ++j) {
                const auto it = grid_.find({i, j});
                if (it == grid_.end()) continue;
                for (const int k : it->second) {
                    const auto& [a, b] = segs_[size_t(k)];
                    const Point2 ab = b - a;
                    const double t = ab.squaredNorm() > 0 ? std::clamp((q - a).dot(ab) / ab.squaredNorm(), 0.0, 1.0) : 0.0;
                    if ((a + t * ab - q).norm() <= VIEW_DRAWN_TOL_MM) return true;
                }
            }
        return false;
    }

private:
    static constexpr double CELL = 2.0;
    std::pair<int, int> cell(const Point2& q) const { return {int(std::floor(q.x() / CELL)), int(std::floor(q.y() / CELL))}; }
    void add(const Point2& a, const Point2& b) {
        const int k = int(segs_.size());
        segs_.push_back({a, b});
        const auto [x0, y0] = cell(Point2(std::min(a.x(), b.x()), std::min(a.y(), b.y())));
        const auto [x1, y1] = cell(Point2(std::max(a.x(), b.x()), std::max(a.y(), b.y())));
        for (int i = x0; i <= x1 && i - x0 < 4096; ++i)
            for (int j = y0; j <= y1 && j - y0 < 4096; ++j) grid_[{i, j}].push_back(k);
    }
    std::vector<std::pair<Point2, Point2>> segs_;
    std::map<std::pair<int, int>, std::vector<int>> grid_;
};

std::vector<std::vector<Point2>> entitySamples(const ViewEntity& e) {
    std::vector<std::vector<Point2>> out;
    auto segment = [&](std::vector<Point2>& v, const Point2& a, const Point2& b, bool first) {
        const int n = std::clamp(int(std::ceil((b - a).norm() / VIEW_DRAWN_STEP_MM)), 1, 4096);
        for (int i = first ? 0 : 1; i <= n; ++i) v.push_back(a + (b - a) * (double(i) / n));
    };
    switch (e.kind) {
        case ViewEntity::Kind::Point: out.push_back({e.a}); break;
        case ViewEntity::Kind::Line: segment(out.emplace_back(), e.a, e.b, true); break;
        case ViewEntity::Kind::Circle:
        case ViewEntity::Kind::Arc: {
            const double sweep = e.kind == ViewEntity::Kind::Circle ? 2 * PI : geom2::ccwSweepPositive(e.start, e.end);
            const double a0 = e.kind == ViewEntity::Kind::Circle ? 0.0 : e.start;
            const int n = std::clamp(int(std::ceil(sweep * e.radius / VIEW_DRAWN_STEP_MM)), 4, 4096);
            auto& v = out.emplace_back();
            for (int i = 0; i <= n; ++i) v.push_back(e.center + e.radius * dirOf(a0 + sweep * i / n));
            break;
        }
        case ViewEntity::Kind::Curve:
            for (const auto& pl : e.polylines) {
                auto& v = out.emplace_back();
                for (size_t i = 0; i + 1 < pl.size(); ++i) segment(v, pl[i], pl[i + 1], i == 0);
                if (pl.size() == 1) v.push_back(pl[0]);
            }
            break;
    }
    return out;
}

bool entityDrawn(const ViewEntity& e, const DrawnLines& lines) {
    for (const auto& v : entitySamples(e)) {
        if (v.size() <= 2) {
            for (const auto& q : v)
                if (lines.near(q)) return true;
            continue;
        }
        bool prev = false;
        for (const auto& q : v) {
            const bool on = lines.near(q);
            if (on && prev) return true;
            prev = on;
        }
    }
    return false;
}

}

Result<std::vector<ViewEntity>> contract::viewEntities(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const std::string& viewId,
                                             const ModelProvider& models) {
    bool viewError = false;
    auto su = setup(sheet, viewId, models, viewError);
    if (!su) return su.error();
    const AnsiDimensions ansiScope(&drawing);
    const Ctx c = makeCtx(d, &drawing, sheet, viewId, *su, models, nullptr);
    bool drawnKnown = false;
    ComposeMemoStore* memo = memoStore(models.memo());
    std::string viewTail, instanceTail;
    if (memo && su->state) {
        Json dj = doc::elementToJsonValue(drawing);
        dj.erase("sheets");
        dj.erase("name");
        viewTail = dj.dump() + '\x1F' +
                   memoNumbers({su->vp.n.x(), su->vp.n.y(), su->vp.n.z(), su->vp.u.x(), su->vp.u.y(), su->vp.u.z(), su->vp.r.x(), su->vp.r.y(),
                                su->vp.r.z(), su->vp.offset.x(), su->vp.offset.y(), su->vp.scale});
        if (su->vp.cutOrigin) viewTail += memoNumbers({su->vp.cutOrigin->x(), su->vp.cutOrigin->y(), su->vp.cutOrigin->z()});
        for (const auto& b : su->vp.breaks) viewTail += memoNumbers({double(b.axis), b.from, b.to, b.shift, b.zigzag ? 1.0 : 0.0});
        viewTail += '\x1F' + memoViewChain(sheet, viewId);
        instanceTail = dj.dump() + '\x1F' +
                       memoNumbers({su->vp.n.x(), su->vp.n.y(), su->vp.n.z(), su->vp.u.x(), su->vp.u.y(), su->vp.u.z(), su->vp.r.x(),
                                    su->vp.r.y(), su->vp.r.z(), su->vp.scale});
        if (su->vp.cutOrigin) instanceTail += memoNumbers({su->vp.cutOrigin->x(), su->vp.cutOrigin->y(), su->vp.cutOrigin->z()});
        instanceTail += '\x1F' + memoViewChain(sheet, viewId);
    }
    auto modelEntities = [&]() {
        std::vector<ViewEntity> out;
        const auto& names = c.st.names;
        const bool plainMap = c.vp.breaks.empty();
        Point2 off = c.vp.offset;
        auto T = [&](const Point2& q) { return plainMap ? Point2(off + c.vp.scale * q) : c.T(q); };
        auto placed = [&](std::vector<ViewEntity> v) {
            for (auto& e : v) {
                switch (e.kind) {
                    case ViewEntity::Kind::Point: e.a = c.vp.offset + e.a; break;
                    case ViewEntity::Kind::Line: e.a = c.vp.offset + e.a, e.b = c.vp.offset + e.b; break;
                    case ViewEntity::Kind::Circle:
                    case ViewEntity::Kind::Arc: e.center = c.vp.offset + e.center; break;
                    case ViewEntity::Kind::Curve:
                        for (auto& pl : e.polylines)
                            for (auto& q : pl) q = c.vp.offset + q;
                        break;
                }
            }
            return v;
        };
        const double cutDepth = c.vp.cutOrigin ? c.vp.cutOrigin->dot(c.vp.n) : 1e300;
        auto outside = [&](const ViewEntity& e) {
            if (!c.clip) return false;
            const Point2 K = c.clip->first;
            const double R = c.clip->second;
            switch (e.kind) {
                case ViewEntity::Kind::Point: return (e.a - K).norm() > R + DIM_EPS;
                case ViewEntity::Kind::Line: {
                    const Point2 ab = e.b - e.a;
                    const double t = ab.squaredNorm() > 0 ? std::clamp((K - e.a).dot(ab) / ab.squaredNorm(), 0.0, 1.0) : 0.0;
                    return (e.a + t * ab - K).norm() > R + DIM_EPS;
                }
                case ViewEntity::Kind::Circle:
                case ViewEntity::Kind::Arc: {
                    const double dc = (e.center - K).norm();
                    return dc > R + e.radius + DIM_EPS || dc + R < e.radius - DIM_EPS;
                }
                case ViewEntity::Kind::Curve:
                    for (const auto& pl : e.polylines)
                        for (const auto& q : pl)
                            if ((q - K).norm() <= R + DIM_EPS) return false;
                    return true;
            }
            return false;
        };
        auto push = [&](std::vector<ViewEntity>& to, ViewEntity e, const RefGeom& g) {
            e.depth = g.depth;
            switch (g.kind) {
                case RefGeom::Kind::Curve: {
                    auto poly = curvePolylines(c, g);
                    if (!poly) return;
                    e.kind = ViewEntity::Kind::Curve;
                    double dmax = -1e300, dmin = 1e300;
                    for (const auto& pl : *poly) {
                        auto& out2 = e.polylines.emplace_back();
                        for (const auto& P : pl) {
                            out2.push_back(T(c.vp.toView(P)));
                            dmax = std::max(dmax, P.dot(c.vp.n));
                            dmin = std::min(dmin, P.dot(c.vp.n));
                        }
                    }
                    if (dmin > cutDepth + DIM_EPS) return;
                    e.depth = g.set.face >= 0 ? g.depth : dmax;
                    break;
                }
                case RefGeom::Kind::Segment:
                    e.kind = ViewEntity::Kind::Line;
                    e.a = T(g.a);
                    e.b = T(g.b);
                    break;
                case RefGeom::Kind::Circle:
                case RefGeom::Kind::Arc:
                    e.kind = g.kind == RefGeom::Kind::Circle ? ViewEntity::Kind::Circle : ViewEntity::Kind::Arc;
                    e.center = T(g.center);
                    e.radius = c.vp.scale * g.radius;
                    e.start = g.start;
                    e.end = g.end;
                    break;
                case RefGeom::Kind::Point: break;
            }
            if (!outside(e)) to.push_back(std::move(e));
        };
        auto edgeAt = [&](size_t i, std::vector<ViewEntity>& to) {
            auto g = edgeGeom(c, int(i));
            if (!g || g->depthMin > cutDepth + DIM_EPS) return;
            ViewEntity e;
            e.ref = "edge";
            e.name = names.edges[i].full;
            e.face = edgeLineFace(c, names.edges[i]);
            push(to, std::move(e), *g);
        };
        auto faceAt = [&](size_t i, std::vector<ViewEntity>& to) {
            for (const bool cut : {true, false}) {
                if (cut && !c.vp.cutOrigin) continue;
                for (const int side : {1, -1, 0}) {
                    auto g = faceLineGeom(c, int(i), cut, side);
                    if (!g || g->depthMin > cutDepth + DIM_EPS) continue;
                    ViewEntity e;
                    e.ref = cut ? "cut" : "silhouette";
                    e.name = e.face = names.faces[i].full;
                    e.side = side;
                    push(to, std::move(e), *g);
                }
            }
        };
        auto axisAt = [&](size_t i, std::vector<ViewEntity>& to) {
            const auto s = axisSurface(c, int(i));
            if (!s || s->first != int(i) || s->phi < CENTERLINE_MIN_TURN) return;
            for (const bool center : {false, true}) {
                auto g = axisGeom(c, int(i), center);
                if (!g || g->depthMin > cutDepth + DIM_EPS) continue;
                ViewEntity e;
                e.ref = center ? "center" : "axis";
                e.name = e.face = names.faces[i].full;
                if (center) {
                    e.kind = ViewEntity::Kind::Point;
                    e.a = T(g->a);
                    e.depth = g->depth;
                    if (!outside(e)) to.push_back(std::move(e));
                } else {
                    push(to, std::move(e), *g);
                }
            }
        };
        auto vertexAt = [&](size_t i, std::vector<ViewEntity>& to) {
            const auto& v = names.vertices[i];
            const Point3 P = kernel::measure(c.k).vertexPoint(c.st.bodies.at(size_t(v.body)).shape, v.vertex);
            ViewEntity e;
            e.ref = "vertex";
            e.name = v.full;
            e.kind = ViewEntity::Kind::Point;
            e.a = T(c.vp.toView(P));
            e.depth = P.dot(c.vp.n);
            if (e.depth > cutDepth + DIM_EPS || outside(e)) return;
            to.push_back(std::move(e));
        };
        struct Chunk {
            std::vector<ViewEntity> edges, faces, axes, vertices;
        };
        struct Range {
            size_t e0, nE, f0, nF, v0, nV;
            std::shared_ptr<const Chunk> chunk;
        };
        std::map<size_t, const Range*> byEdge, byFace, byVertex;
        std::vector<Range> ranges;
        if (memo && su->state && !c.st.assemblyParts.empty() && plainMap && !c.clip) {
            ranges.reserve(c.st.assemblyParts.size());
            for (const auto& p : c.st.assemblyParts) {
                const auto sub = names.subs.find(p.path);
                if (!p.local || sub == names.subs.end()) continue;
                const auto& t = p.local->names;
                Range r{size_t(sub->second.edge0), t.edges.size(), size_t(sub->second.face0), t.faces.size(), size_t(sub->second.vertex0), t.vertices.size(), {}};
                if (r.e0 + r.nE > names.edges.size() || r.f0 + r.nF > names.faces.size() || r.v0 + r.nV > names.vertices.size()) continue;
                std::string placedKeys;
                for (size_t i = r.f0; i < r.f0 + r.nF; ++i) placedKeys += memoNumbers({names.faces[i].key.x(), names.faces[i].key.y(), names.faces[i].key.z()});
                const std::string ikey = "instanceEntities\x1F" + memoAddress(p.local.get()) + '\x1F' + p.path + '\x1F' + placedKeys + '\x1F' + instanceTail;
                if (auto hit = memo->get(ikey)) {
                    r.chunk = std::static_pointer_cast<const Chunk>(hit);
                } else {
                    auto ch = std::make_shared<Chunk>();
                    off = Point2(0, 0);
                    for (size_t i = r.e0; i < r.e0 + r.nE; ++i) edgeAt(i, ch->edges);
                    for (size_t i = r.f0; i < r.f0 + r.nF; ++i) faceAt(i, ch->faces);
                    for (size_t i = r.f0; i < r.f0 + r.nF; ++i) axisAt(i, ch->axes);
                    for (size_t i = r.v0; i < r.v0 + r.nV; ++i) vertexAt(i, ch->vertices);
                    off = c.vp.offset;
                    memo->put(ikey, ch, {p.local});
                    r.chunk = ch;
                }
                ranges.push_back(std::move(r));
            }
            for (const auto& r : ranges) {
                if (r.nE) byEdge[r.e0] = &r;
                if (r.nF) byFace[r.f0] = &r;
                if (r.nV) byVertex[r.v0] = &r;
            }
        }
        auto each = [&](size_t n, const std::map<size_t, const Range*>& starts, size_t Range::*count,
                        const std::vector<ViewEntity> Chunk::*part, const std::function<void(size_t, std::vector<ViewEntity>&)>& one) {
            for (size_t i = 0; i < n;) {
                if (const auto it = starts.find(i); it != starts.end()) {
                    const auto v = placed((*it->second->chunk).*part);
                    out.insert(out.end(), v.begin(), v.end());
                    i += (*it->second).*count;
                } else {
                    one(i++, out);
                }
            }
        };
        each(names.edges.size(), byEdge, &Range::nE, &Chunk::edges, edgeAt);
        each(names.faces.size(), byFace, &Range::nF, &Chunk::faces, faceAt);
        each(names.faces.size(), byFace, &Range::nF, &Chunk::axes, axisAt);
        each(names.vertices.size(), byVertex, &Range::nV, &Chunk::vertices, vertexAt);
        if (const auto drawn = viewDrawnLines(d, drawing, sheet, viewId, models)) {
            drawnKnown = true;
            const DrawnLines lines(*drawn);
            std::erase_if(out, [&](const ViewEntity& e) { return e.ref != "axis" && e.ref != "center" && !entityDrawn(e, lines); });
        }
        if (c.clip)
            for (auto& e : out) e.clip = c.clip;
        return out;
    };
    std::vector<ViewEntity> out;
    std::string key;
    if (memo && su->state) {
        key = "entities\x1F" + memoAddress(su->state.get()) + '\x1F' + viewTail;
        if (auto hit = memo->get(key)) out = *std::static_pointer_cast<const std::vector<ViewEntity>>(hit);
        else {
            out = modelEntities();
            if (drawnKnown) memo->put(key, std::make_shared<const std::vector<ViewEntity>>(out), {su->state});
        }
    } else {
        out = modelEntities();
    }
    if (facesFlat(su->bends, c.vp.n) && !c.vp.cutOrigin)
        for (const auto& b : su->bends) {
            ViewEntity e;
            e.ref = "bend";
            e.name = b.name;
            e.kind = ViewEntity::Kind::Line;
            e.a = c.T(c.vp.toView(b.a)), e.b = c.T(c.vp.toView(b.b));
            e.depth = std::max(b.a.dot(c.vp.n), b.b.dot(c.vp.n));
            e.clip = c.clip;
            out.push_back(std::move(e));
        }
    for (const auto& cs : sheet.constructions()) {
        if (cs.view != viewId) continue;
        auto sh = constructionShape(c, cs);
        if (!sh) continue;
        const RefGeom& g = sh->geom;
        ViewEntity e;
        e.ref = "construction";
        e.name = cs.id;
        e.kind = g.kind == RefGeom::Kind::Segment ? ViewEntity::Kind::Line : g.kind == RefGeom::Kind::Arc ? ViewEntity::Kind::Arc : ViewEntity::Kind::Circle;
        e.a = c.T(g.a), e.b = c.T(g.b);
        e.center = c.T(g.center);
        e.radius = g.radius * c.vp.scale;
        e.start = g.start, e.end = g.end;
        e.depth = 0;
        out.push_back(std::move(e));
    }
    return out;
}

Result<std::vector<ViewMeasureItem>> contract::measureViewLines(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                                      const std::string& viewId, const std::vector<doc::DimensionRef>& refs,
                                                      const ModelProvider& models) {
    using K = ViewEntity::Kind;
    if (refs.empty() || refs.size() > 2) return dimdetail::badRefs("refs");
    auto ents = viewEntities(d, drawing, sheet, viewId, models);
    if (!ents) return ents.error();
    std::vector<ViewEntity> es;
    for (const auto& rf : refs) {
        const auto it = std::find_if(ents->begin(), ents->end(),
                                     [&](const ViewEntity& e) { return e.ref == rf.kind && e.name == rf.name && e.side == rf.side; });
        if (it == ents->end()) return Error("DRAWING_DIM_REF_LOST").with("name", rf.name);
        es.push_back(*it);
    }
    std::vector<ViewMeasureItem> out;
    std::optional<Error> fail;
    auto value = [&](const std::string& kind, const std::string& orientation, const std::string& out_kind) {
        doc::SheetDimension a;
        a.kind = kind;
        a.orientation = orientation;
        a.view = viewId;
        for (const auto& rf : refs) a.refs.push_back({rf.kind, rf.name, rf.side, ""});
        auto r = previewDimension(d, drawing, sheet, a, std::nullopt, models);
        if (r) {
            out.push_back({out_kind, r->value});
            return;
        }
        if (r.error().code != "DRAWING_DIM_BAD_REFS") {
            fail = r.error();
            return;
        }
        if (const auto* det = r.error().stringParam("detail"); det && *det == "zero") out.push_back({out_kind, 0.0});
    };
    if (es.size() == 1) {
        const auto& e = es.front();
        if (e.kind == K::Line) value("linear", "aligned", "length");
        else if (e.kind == K::Circle) value("diameter", "", "diameter");
        else if (e.kind == K::Arc) {
            value("radius", "", "radius");
            if (!fail) value("arcLength", "", "length");
        }
    } else if (es[0].kind == K::Line && es[1].kind == K::Line &&
               std::abs((es[0].b - es[0].a).normalized().x() * (es[1].b - es[1].a).normalized().y() -
                        (es[0].b - es[0].a).normalized().y() * (es[1].b - es[1].a).normalized().x()) > DIM_PARALLEL_TOL) {
        const Point2 t1 = (es[0].b - es[0].a).normalized(), t2 = (es[1].b - es[1].a).normalized();
        out.push_back({"angle", std::acos(std::clamp(std::abs(t1.dot(t2)), 0.0, 1.0))});
    } else {
        value("linear", "aligned", "distance");
    }
    if (fail) return *fail;
    return out;
}

}
