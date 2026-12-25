// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/standard.h"
#include "drawing_views/primitive_builders.h"
#include "drawing_views/view_parts.h"
#include "base_util/strings.h"
#include "gear/involute.h"
#include "pmi/pmi.h"
#include "base_geom/geom2.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_measure.h"
#include "doc/model.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <set>

namespace construe::drawing {

namespace detail {

namespace {

constexpr double ON_AXIS = 1e-6;

Point2 project(const Frame& f, const Point3& p) { return {p.dot(f.r), p.dot(f.u)}; }

struct FillCache {
    std::mutex mu;
    std::map<std::pair<const void*, const void*>, std::pair<std::pair<kernel::Shape, kernel::Shape>, kernel::Shape>> entries;
};
FillCache& fillCache() {
    static FillCache c;
    return c;
}

bool overlaps(const BBox3& a, const BBox3& b) { return !a.isEmpty() && !b.isEmpty() && a.intersects(b); }

double gearAngle(const regen::GearEntry& g, const Vec3& w) {
    const Vec3 y = g.dir.cross(g.ref);
    return std::atan2(w.dot(y), w.dot(g.ref));
}
bool inSector(const regen::GearEntry& g, double a) {
    if (!g.sector) return true;
    return geom2::ccwSweep(g.start, a) <= g.angle + 1e-9;
}

constexpr double SPLINE_LEADER_MM = 10, SPLINE_TEXT = 3.5, SPLINE_SHELF_GAP = 1, SPLINE_SHELF_PAD = 1;
constexpr double SPLINE_ARROW_LEN = 3, SPLINE_ARROW_HALF_DEG = 10;
constexpr int SPLINE_PROFILE_STEPS = 16;

gear::Params splineParams(const regen::GearEntry& g) {
    gear::Params p(g.module, g.teeth, g.shift, g.internal);
    p.rack = gear::splineRack(g.internal, {g.centering == "diameter", g.roundRoot, g.centering == "inner"});
    return p;
}

void appendSplineProfile(const regen::GearEntry& g, const Frame& f, const ToSheet& toSheet, const std::string& role,
                         std::vector<Primitive>& out) {
    if (g.teeth < 1) return;
    const double tau = 2 * PI / g.teeth;
    const Vec3 a = g.dir.normalized(), y = a.cross(g.ref);
    const double up = std::atan2(f.u.dot(y), f.u.dot(g.ref));
    const double first = g.sector ? g.start + tau / 2 : g.start;
    const int n = g.sector ? g.formed : g.teeth;
    double centre = first, best = 1e300;
    for (int k = 0; k < n; ++k) {
        const double c = first + k * tau, dist = std::abs(std::remainder(c - up, 2 * PI));
        if (dist < best - 1e-12) best = dist, centre = c;
    }
    const auto loop = gear::outline(splineParams(g), centre);
    if (!loop) return;
    auto sheetPoint = [&](const Point2& q) { return toSheet(project(f, g.origin + q.x() * g.ref + q.y() * y)); };
    std::vector<Point2> run;
    auto flush = [&] {
        if (run.size() >= 2) {
            Primitive pl;
            pl.kind = PrimitiveKind::Polyline;
            pl.points = run;
            pl.lineType = LineType::Solid;
            pl.weight = Weight::Thick;
            pl.role = role;
            out.push_back(std::move(pl));
        }
        run.clear();
    };
    for (const auto& seg : *loop) {
        for (int i = 0; i <= SPLINE_PROFILE_STEPS; ++i) {
            const Point2 q = gear::segPoint(seg, double(i) / SPLINE_PROFILE_STEPS);
            if (std::abs(std::remainder(std::atan2(q.y(), q.x()) - centre, 2 * PI)) > tau + 1e-9) {
                flush();
                continue;
            }
            const Point2 s = sheetPoint(q);
            if (run.empty() || (run.back() - s).norm() > 1e-9) run.push_back(s);
        }
    }
    flush();
}

void appendSplineShelf(const std::string& text, const Point2& S, const Point2& outward, const std::string& role,
                       std::vector<Primitive>& out) {
    const double dx = outward.x() >= 0 ? 1 : -1, dy = outward.y() >= 0 ? 1 : -1;
    const Point2 d = Point2(dx, dy) / std::sqrt(2.0);
    const Point2 E = S + SPLINE_LEADER_MM * d;
    out.push_back(makeLine(S, E, LineType::Solid, Weight::Thin, role));
    const Point2 nrm(-d.y(), d.x());
    const double half = SPLINE_ARROW_LEN * std::tan(SPLINE_ARROW_HALF_DEG * PI / 180);
    Primitive arrow;
    arrow.kind = PrimitiveKind::Polyline;
    arrow.points = {S, S + SPLINE_ARROW_LEN * d + half * nrm, S + SPLINE_ARROW_LEN * d - half * nrm, S};
    arrow.filled = true;
    arrow.lineType = LineType::Solid;
    arrow.weight = Weight::Thin;
    arrow.role = role;
    out.push_back(std::move(arrow));
    const double len = textWidthOrEstimate(text, SPLINE_TEXT) + 2 * SPLINE_SHELF_PAD;
    const Point2 F = E + Point2(dx * len, 0);
    out.push_back(makeLine(E, F, LineType::Solid, Weight::Thin, role));
    out.push_back(makeText(Point2(std::min(E.x(), F.x()) + SPLINE_SHELF_PAD, E.y() + SPLINE_SHELF_GAP), text, SPLINE_TEXT,
                           "left bottom", role));
}

}

std::vector<regen::GearEntry> sprocketRims(const std::vector<regen::SprocketEntry>& sprockets) {
    std::vector<regen::GearEntry> out;
    for (const auto& s : sprockets) {
        regen::GearEntry g;
        g.feature = s.feature;
        g.teeth = g.formed = s.teeth;
        g.origin = s.origin - s.crownWidth / 2 * s.dir;
        g.dir = s.dir, g.ref = s.ref;
        g.width = s.crownWidth;
        g.start = s.phase;
        g.d = s.dd, g.da = s.De, g.df = s.Di;
        g.fill = s.fill;
        out.push_back(std::move(g));
    }
    return out;
}

std::vector<regen::GearEntry> conventionalRims(const regen::PartState& st) {
    std::vector<regen::GearEntry> out = st.gears;
    for (auto& g : sprocketRims(st.sprockets)) out.push_back(std::move(g));
    return out;
}

std::vector<regen::GearEntry> dimensionRims(const regen::PartState& st) {
    std::vector<regen::GearEntry> out = conventionalRims(st);
    for (const auto& p : st.pulleys) {
        if (p.steps.empty()) continue;
        const auto& s = p.steps.front();
        regen::GearEntry g;
        g.feature = p.feature;
        g.origin = p.origin;
        g.dir = p.dir;
        g.width = s.width;
        g.d = s.dp, g.da = s.de, g.df = s.dp;
        out.push_back(std::move(g));
    }
    return out;
}

std::vector<kernel::PlacedShape> gearConventionalBodies(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                                                        const std::vector<regen::GearEntry>& gears) {
    std::vector<kernel::PlacedShape> out = bodies;
    for (const auto& g : gears) {
        if (g.fill.null()) continue;
        const BBox3 fb = kernel::measure(k).bbox(g.fill);
        for (auto& b : out) {
            if (!overlaps(kernel::measure(k).bbox(b.shape), fb)) continue;
            FillCache& c = fillCache();
            const auto key = std::make_pair(static_cast<const void*>(b.shape.data()), static_cast<const void*>(g.fill.data()));
            {
                std::lock_guard<std::mutex> lock(c.mu);
                if (auto it = c.entries.find(key); it != c.entries.end()) {
                    b.shape = it->second.second;
                    continue;
                }
            }
            auto u = kernel::booleans(k).boolean(kernel::BoolKind::Union, b.shape, g.fill);
            if (!u) continue;
            std::lock_guard<std::mutex> lock(c.mu);
            if (c.entries.size() >= GEAR_FILL_CACHE) c.entries.clear();
            c.entries[key] = {{b.shape, g.fill}, u->shape};
            b.shape = u->shape;
        }
    }
    return out;
}

void appendGears(const std::vector<regen::GearEntry>& gears, const Frame& f, const ToSheet& toSheet, double scale,
                 const std::optional<Cut>& cut, bool iso, const std::string& role, std::vector<Primitive>& out) {
    for (size_t gi = 0; gi < gears.size(); ++gi) {
        const auto& g = gears[gi];
        const Vec3 a = g.dir.normalized();
        const Point3& A = g.origin;
        if (!g.form.empty()) {
            if (std::abs(a.dot(f.n)) > AXIS_PARALLEL_TOL) continue;
            const Point2 p0 = project(f, A), p1 = project(f, A + g.length * a);
            const Point2 ad = (p1 - p0).normalized(), over = CENTERLINE_OVERSHOOT_MM / scale * ad;
            out.push_back(makeLine(toSheet(p0 - over), toSheet(p1 + over), LineType::DashDot, Weight::Thin, role));
            continue;
        }
        if (cut) {
            const double g0 = (A - cut->origin).dot(cut->normal), g1 = (A + g.width * a - cut->origin).dot(cut->normal);
            if (std::abs(a.dot(cut->normal)) <= AXIS_PARALLEL_TOL ? g0 > g.da / 2 : (g0 > 0 && g1 > 0)) continue;
        }
        const double an = std::abs(a.dot(f.n));
        if (1 - an <= AXIS_PARALLEL_TOL) {
            Primitive p;
            p.center = toSheet(project(f, A));
            p.radius = scale * g.d / 2;
            p.lineType = LineType::DashDot;
            p.weight = Weight::Thin;
            p.role = role;
            if (!g.sector) {
                p.kind = PrimitiveKind::Circle;
            } else {
                const Vec3 y = a.cross(g.ref);
                auto viewAngle = [&](double t) {
                    const Vec3 w = std::cos(t) * g.ref + std::sin(t) * y;
                    return std::atan2(w.dot(f.u), w.dot(f.r));
                };
                double s = viewAngle(g.start), e = viewAngle(g.start + g.angle);
                if (a.dot(f.n) < 0) std::swap(s, e);
                while (e <= s) e += 2 * PI;
                p.kind = PrimitiveKind::Arc;
                p.start = s, p.end = e;
            }
            if (g.spline) {
                Primitive root = p;
                root.radius = scale * g.df / 2;
                root.lineType = LineType::Solid;
                out.push_back(std::move(root));
                appendSplineProfile(g, f, toSheet, role, out);
            }
            out.push_back(std::move(p));
        } else if (an <= AXIS_PARALLEL_TOL) {
            const bool axial = cut && std::abs(a.dot(cut->normal)) <= AXIS_PARALLEL_TOL && std::abs((A - cut->origin).dot(cut->normal)) <= ON_AXIS;
            if (g.internal && !axial) continue;
            const Point2 p0 = project(f, A), p1 = project(f, A + g.width * a);
            const Point2 ad = (p1 - p0).normalized();
            const Point2 perp(-ad.y(), ad.x());
            const double over = CENTERLINE_OVERSHOOT_MM / scale;
            bool lettered = gears.size() < 2;
            bool shelved = !g.spline || g.designation.empty();
            for (double sgn : {1.0, -1.0}) {
                const Vec3 w = sgn * (perp.x() * f.r + perp.y() * f.u);
                if (!inSector(g, gearAngle(g, w))) continue;
                if (!lettered) {
                    lettered = true;
                    const double r = std::max(g.da, g.df) / 2;
                    const Point2 at = toSheet((p0 + p1) / 2 + sgn * r * perp) + sgn * (GEAR_LETTER_GAP + GEAR_LETTER_TEXT / 2) * perp;
                    out.push_back(makeText(at, gearRimLetter(int(gi), iso), GEAR_LETTER_TEXT, "center middle", role + ":letter"));
                }
                out.push_back(makeLine(toSheet(p0 - over * ad + sgn * g.d / 2 * perp), toSheet(p1 + over * ad + sgn * g.d / 2 * perp),
                                       LineType::DashDot, Weight::Thin, role));
                if (axial || g.spline)
                    out.push_back(makeLine(toSheet(p0 + sgn * g.df / 2 * perp), toSheet(p1 + sgn * g.df / 2 * perp), LineType::Solid,
                                           axial ? Weight::Thick : Weight::Thin, role));
                if (g.spline) {
                    for (const Point2& q : {p0, p1})
                        out.push_back(makeLine(toSheet(q + sgn * g.df / 2 * perp), toSheet(q + sgn * g.da / 2 * perp), LineType::Solid,
                                               Weight::Thin, role));
                }
                if (g.beta > 0 && !axial && !g.internal && sgn > 0) {
                    const double sigma = g.left ? -1.0 : 1.0;
                    const Vec3 e = f.n;
                    const Vec3 t = std::cos(g.beta) * a + sigma * std::sin(g.beta) * a.cross(e);
                    Point2 td = project(f, Point3(Point3::Zero() + t));
                    if (td.norm() > 1e-12) {
                        td.normalize();
                        const Point2 mid = (p0 + p1) / 2;
                        const double half = 0.5 * g.d / 2, step = 0.25 * (p1 - p0).norm();
                        const double tp = std::abs(td.dot(perp));
                        if (tp > 1e-12)
                            for (int kk = -1; kk <= 1; ++kk) {
                                const Point2 c = mid + double(kk) * step * ad;
                                const double l = half / tp;
                                out.push_back(makeLine(toSheet(c - l * td), toSheet(c + l * td), LineType::Solid, Weight::Thin, role + ":helix"));
                            }
                    }
                }
                if (!shelved) {
                    shelved = true;
                    const Point2 at = p0 + 0.25 * (p1 - p0) + sgn * std::max(g.da, g.df) / 2 * perp;
                    appendSplineShelf(g.designation, toSheet(at), toSheet(at) - toSheet(p0 + 0.25 * (p1 - p0)), role + ":designation", out);
                }
            }
        }
    }
}

namespace {

bool axialSection(const regen::GearEntry& g, const std::optional<Cut>& cut) {
    const Vec3 a = g.dir.normalized();
    return cut && std::abs(a.dot(cut->normal)) <= AXIS_PARALLEL_TOL && std::abs((g.origin - cut->origin).dot(cut->normal)) <= ON_AXIS;
}

std::optional<std::pair<double, double>> insideInterval(const Point2& a, const Point2& b, const std::vector<Point2>& z) {
    const double orient = geom2::signedArea(z) >= 0 ? 1.0 : -1.0;
    double t0 = 0, t1 = 1;
    const Point2 d = b - a;
    for (size_t i = 0; i < z.size(); ++i) {
        const Point2& p = z[i];
        const Point2 e = z[(i + 1) % z.size()] - p;
        const Point2 n(-e.y() * orient, e.x() * orient);
        const double num = n.dot(a - p), den = n.dot(d);
        if (std::abs(den) < 1e-15) {
            if (num < 0) return std::nullopt;
            continue;
        }
        const double t = -num / den;
        if (den > 0) t0 = std::max(t0, t);
        else t1 = std::min(t1, t);
        if (t0 >= t1) return std::nullopt;
    }
    return std::make_pair(t0, t1);
}

}

std::vector<std::vector<Point2>> gearToothZones(const std::vector<regen::GearEntry>& gears, const Frame& f, const ToSheet& toSheet,
                                                const std::optional<Cut>& cut) {
    std::vector<std::vector<Point2>> out;
    for (const auto& g : gears) {
        if (!g.form.empty()) continue;
        const Vec3 a = g.dir.normalized();
        if (std::abs(a.dot(f.n)) > AXIS_PARALLEL_TOL || !axialSection(g, cut)) continue;
        const Point2 p0 = project(f, g.origin), p1 = project(f, g.origin + g.width * a);
        const Point2 ad = (p1 - p0).normalized();
        const Point2 perp(-ad.y(), ad.x());
        for (double sgn : {1.0, -1.0}) {
            const Vec3 w = sgn * (perp.x() * f.r + perp.y() * f.u);
            if (!inSector(g, gearAngle(g, w))) continue;
            const double r1 = g.df / 2, r2 = g.da / 2;
            out.push_back({toSheet(p0 + sgn * r1 * perp), toSheet(p1 + sgn * r1 * perp), toSheet(p1 + sgn * r2 * perp),
                           toSheet(p0 + sgn * r2 * perp)});
        }
    }
    return out;
}

void clipHatchByZones(std::vector<Primitive>& prims, size_t from, const std::vector<std::vector<Point2>>& zones) {
    if (zones.empty() || from >= prims.size()) return;
    std::vector<Primitive> tail;
    for (size_t i = from; i < prims.size(); ++i) {
        Primitive& p = prims[i];
        if (p.kind != PrimitiveKind::Line || p.points.size() != 2) {
            tail.push_back(std::move(p));
            continue;
        }
        const Point2 a = p.points[0], b = p.points[1];
        std::vector<std::pair<double, double>> cuts;
        for (const auto& z : zones)
            if (auto iv = insideInterval(a, b, z)) cuts.push_back(*iv);
        std::sort(cuts.begin(), cuts.end());
        double t = 0;
        auto piece = [&](double s, double e) {
            if (e - s <= 1e-9) return;
            Primitive q = p;
            q.points = {a + s * (b - a), a + e * (b - a)};
            tail.push_back(std::move(q));
        };
        for (const auto& [s, e] : cuts) {
            piece(t, s);
            t = std::max(t, e);
        }
        piece(t, 1);
    }
    prims.resize(from);
    for (auto& q : tail) prims.push_back(std::move(q));
}

}

std::string gearRimLetter(int i, bool latin) {
    if (!latin) return designationLetter(i);
    std::string s(1, char('A' + i % 26));
    if (i >= 26) s += std::to_string(i / 26);
    return s;
}

BaseTangent gearBaseTangent(double m, int z, double x, double alpha, double da) {
    BaseTangent out;
    if (!(m > 0) || z < 2) return out;
    auto inv = [](double t) { return std::tan(t) - t; };
    const double cx = double(z) * std::cos(alpha) / (double(z) + 2 * x);
    if (!(cx > 0 && cx <= 1)) return out;
    const double ax = std::acos(cx);
    const double zw1 = double(z) / PI * (std::tan(ax) - 2 * x * std::tan(alpha) / double(z) - inv(alpha)) + 0.5;
    int zw = std::clamp(int(std::lround(zw1)), 1, z - 1);
    auto w = [&](int n) { return (PI * (double(n) - 0.5) + 2 * x * std::tan(alpha) + double(z) * inv(alpha)) * m * std::cos(alpha); };
    const double db = m * double(z) * std::cos(alpha);
    const double rhoA = da > db ? 0.5 * std::sqrt(da * da - db * db) : 0;
    while (zw > 1 && w(zw) / 2 > rhoA) --zw;
    out.zw = zw;
    out.w = w(zw);
    return out;
}

namespace {

struct PinPoint {
    double aD = 0, dD = 0, rhoM = 0;
};
PinPoint pinPoint(double m, int z, double x, double alpha, bool internal, double D) {
    PinPoint p;
    if (!(m > 0) || z < 2 || !(D > 0)) return p;
    const double db = m * double(z) * std::cos(alpha), zz = double(z);
    const double tail = 2 * x * std::tan(alpha) / zz;
    const double inv = internal ? gear::involute(alpha) - D / db + PI / (2 * zz) + tail : gear::involute(alpha) + D / db - PI / (2 * zz) + tail;
    if (!(inv > 0)) return p;
    p.aD = gear::arcInvolute(inv);
    p.dD = db / std::cos(p.aD);
    p.rhoM = 0.5 * (db * std::tan(p.aD) + (internal ? D : -D));
    return p;
}

}

PinSize gearPinDimension(double m, int z, double x, double alpha, bool internal, double D) {
    PinSize out;
    const PinPoint p = pinPoint(m, z, x, alpha, internal, D);
    if (!(p.aD > 0)) return out;
    const double over = z % 2 == 0 ? p.dD : p.dD * std::cos(PI / (2 * double(z)));
    out.d = D;
    out.m = internal ? over - D : over + D;
    return out;
}

PinSize gearPinSize(double m, int z, double x, double alpha, bool internal, double da, double df, double k) {
    if (!(m > 0) || z < 2) return {};
    const double aim = k * m, db = m * double(z) * std::cos(alpha);
    const double rhoA = da > db ? 0.5 * std::sqrt(da * da - db * db) : 0;
    std::vector<double> order(std::begin(GEAR_PIN_DIAMETERS), std::end(GEAR_PIN_DIAMETERS));
    std::stable_sort(order.begin(), order.end(), [&](double a, double b) { return std::abs(a - aim) < std::abs(b - aim); });
    for (const double D : order) {
        const PinPoint p = pinPoint(m, z, x, alpha, internal, D);
        if (!(p.aD > 0)) continue;
        const bool ok = internal ? p.rhoM > rhoA && p.dD - D < da && p.dD + D < df
                                 : p.rhoM > 0 && p.rhoM < rhoA && p.dD + D > da && p.dD - D > df;
        if (ok) return gearPinDimension(m, z, x, alpha, internal, D);
    }
    return {};
}

namespace {

std::string num(double v) { return pmi::formatNumber(v, GEAR_TABLE_DECIMALS); }

double fitHeight(const std::string& text, double w) {
    const double chars = double(codePointCount(text));
    if (chars == 0) return GEAR_TABLE_TEXT;
    return std::min(GEAR_TABLE_TEXT, (w - 2 * GEAR_TABLE_PAD) / (NO_FONT_CHAR_WIDTH * chars));
}

struct GearTable {
    std::string model;
    std::string view;
    std::vector<regen::GearEntry> rims;
    std::vector<std::string> letters;
    std::vector<regen::SprocketEntry> sprockets;
};

std::vector<GearTable> sheetGearTables(const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models) {
    std::vector<GearTable> out;
    std::set<std::string> seen;
    const bool latin = drawingStandard(drawing) != font::DrawingStandard::Gost;
    for (const auto& sh : drawing.sheets())
        for (const auto& v : sh.views()) {
            if (v.kind() != "base") continue;
            const std::string key = v.refFile() + "#" + v.refElement();
            if (!seen.insert(key).second || &sh != &sheet) continue;
            auto st = models.model(v.refFile(), v.refElement());
            if (!st || !*st) continue;
            const auto& gears = (*st)->gears;
            const size_t first = out.size();
            for (size_t i = 0; i < gears.size(); ++i) {
                auto it = std::find_if(out.begin() + std::ptrdiff_t(first), out.end(),
                                       [&](const GearTable& t) { return t.rims.front().spline == gears[i].spline && t.rims.front().form == gears[i].form; });
                if (it == out.end()) {
                    out.push_back({v.refElement(), v.id(), {}, {}, {}});
                    it = out.end() - 1;
                }
                it->rims.push_back(gears[i]);
                if (gears.size() >= 2) it->letters.push_back(gearRimLetter(int(i), latin));
            }
            const auto& sp = (*st)->sprockets;
            if (!sp.empty()) {
                GearTable t{v.refElement(), v.id(), {}, {}, sp};
                if (sp.size() >= 2)
                    for (size_t i = 0; i < sp.size(); ++i) t.letters.push_back(gearRimLetter(int(i), latin));
                out.push_back(std::move(t));
            }
        }
    return out;
}

double tableWidth(const GearTable& t) {
    const size_t columns = t.sprockets.empty() ? t.rims.size() : t.sprockets.size();
    return GEAR_TABLE_NAME_W + GEAR_TABLE_SYMBOL_W + double(columns) * (GEAR_TABLE_W - GEAR_TABLE_NAME_W - GEAR_TABLE_SYMBOL_W);
}

}

double gearTablesWidth(const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models) {
    double w = 0;
    for (const auto& t : sheetGearTables(drawing, sheet, models)) w = std::max(w, tableWidth(t));
    return w;
}

void appendGearTables(const doc::Document&, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                      SheetGraphics& out) {
    const auto tables = sheetGearTables(drawing, sheet, models);
    if (tables.empty()) return;
    const bool iso = drawingStandard(drawing) == font::DrawingStandard::Iso;
    const FrameMargins fm = frameMargins(drawing, sheet, out.width, out.height);
    const double xr = out.width - fm.right;
    const double colW = GEAR_TABLE_W - GEAR_TABLE_NAME_W - GEAR_TABLE_SYMBOL_W;
    const std::string none = "—";
    double top = out.height - fm.top;
    for (const auto& t : tables) {
        struct Row {
            std::string name, symbol;
            std::vector<std::string> values;
            bool separator = false;
        };
        auto each = [&](auto f) {
            std::vector<std::string> v;
            for (const auto& g : t.rims) v.push_back(f(g));
            return v;
        };
        auto any = [&](auto f) { return std::any_of(t.rims.begin(), t.rims.end(), f); };
        auto alphaOf = [](const regen::GearEntry& g) { return g.alpha > 0 ? g.alpha : gear::basicRack().alpha; };
        auto symmetric = [](const regen::GearEntry& g) { return !(g.alphaN > 0) || g.alphaN == g.alpha; };
        auto tangent = [&](const regen::GearEntry& g) {
            if (g.internal || g.spline || !g.form.empty() || !symmetric(g)) return BaseTangent{};
            return gearBaseTangent(g.module, g.teeth, g.shift, alphaOf(g), g.da);
        };
        auto rack = [&](const regen::GearEntry& g) {
            if (!iso) return g.rack.empty() ? std::string(gear::basicRack().designation) : g.rack;
            std::string r = g.rack.empty() ? std::string("ГОСТ 13755-2015") : g.rack;
            if (const auto i = r.find("ГОСТ"); i != std::string::npos) r.replace(i, std::string("ГОСТ").size(), "GOST");
            return r;
        };
        auto cap = [&](const char* ru, const char* en) { return std::string(iso ? en : ru); };
        std::vector<Row> rows;
        if (!t.sprockets.empty()) {
            auto sp = [&](auto f) {
                std::vector<std::string> v;
                for (const auto& s : t.sprockets) v.push_back(f(s));
                return v;
            };
            auto gost = [&](std::string s) {
                if (const auto i = s.find("ГОСТ"); iso && i != std::string::npos) s.replace(i, std::string("ГОСТ").size(), "GOST");
                return s;
            };
            auto anyS = [&](auto f) { return std::any_of(t.sprockets.begin(), t.sprockets.end(), f); };
            if (!t.letters.empty()) rows.push_back({cap("Зубчатый венец", "Sprocket rim"), "", t.letters});
            rows.push_back({cap("Число зубьев", "Number of teeth"), "z", sp([](const auto& s) { return std::to_string(s.teeth); })});
            rows.push_back({cap("Шаг сопрягаемой цепи", "Pitch of the mating chain"), "t", sp([](const auto& s) { return num(s.pitch); })});
            const std::string& kind = t.sprockets.front().kind;
            const std::string form = kind == "toothed" ? "ГОСТ 13576-81" : kind == "plate" ? "ГОСТ 592-81" : "ГОСТ 591-69";
            if (anyS([](const auto& s) { return s.roller > 0; }))
                rows.push_back({kind == "plate" ? cap("Диаметр элемента зацепления цепи", "Engaging element diameter of the chain")
                                                : cap("Диаметр ролика сопрягаемой цепи", "Roller diameter of the mating chain"),
                                kind == "plate" ? "Dц" : "d3", sp([&](const auto& s) { return s.roller > 0 ? num(s.roller) : none; })});
            rows.push_back({gost(cap("Профиль зуба по ", "Tooth form by ") + form), "", sp([&](const auto& s) {
                                if (s.kind != "roller") return none;
                                return s.plain ? cap("Без смещения", "Without shift") : cap("Со смещением", "With shift");
                            })});
            rows.push_back({gost(cap("Группа точности по ", "Accuracy group by ") + form), "", sp([&](const auto&) { return none; })});
            if (anyS([](const auto& s) { return s.teeth % 2 == 0; }))
                rows.push_back({cap("Диаметр окружности впадин", "Root diameter"), "Di", sp([&](const auto& s) { return s.teeth % 2 == 0 ? num(s.Di) : none; }), true});
            if (anyS([](const auto& s) { return s.teeth % 2 != 0; }))
                rows.push_back({cap("Наибольшая хорда", "Greatest chord"), "Lx", sp([&](const auto& s) { return s.teeth % 2 != 0 ? num(s.Lx) : none; }),
                                !anyS([](const auto& s) { return s.teeth % 2 == 0; })});
            rows.push_back({cap("Диаметр делительной окружности", "Pitch diameter"), iso ? "dp" : "dд", sp([](const auto& s) { return num(s.dd); }), true});
            if (anyS([](const auto& s) { return s.plate > 0; }))
                rows.push_back({cap("Ширина внутренней пластины цепи", "Inner plate height of the chain"), "h",
                                sp([&](const auto& s) { return s.plate > 0 ? num(s.plate) : none; })});
            if (anyS([](const auto& s) { return s.innerWidth > 0; }))
                rows.push_back({cap("Расстояние между внутренними пластинами цепи", "Width between the inner plates"), "b3",
                                sp([&](const auto& s) { return s.innerWidth > 0 ? num(s.innerWidth) : none; })});
            if (anyS([](const auto& s) { return s.rows > 1; })) {
                rows.push_back({cap("Расстояние между рядами цепи", "Transverse pitch of the chain"), "A",
                                sp([&](const auto& s) { return s.rows > 1 ? num(s.rowPitch) : none; })});
                rows.push_back({cap("Число рядов цепи", "Number of strands"), "", sp([](const auto& s) { return std::to_string(s.rows); })});
            }
        }
        if (t.sprockets.empty() && !t.letters.empty()) rows.push_back({cap("Зубчатый венец", "Gear rim"), "", t.letters});
        if (t.sprockets.empty()) {
            rows.push_back({cap("Модуль", "Module"), "m", each([](const auto& g) { return num(g.module); })});
            rows.push_back({cap("Число зубьев", "Number of teeth"), "z", each([](const auto& g) { return std::to_string(g.teeth); })});
            if (any([](const auto& g) { return g.beta > 0; })) {
                rows.push_back({cap("Угол наклона", "Helix angle"), "β", each([&](const auto& g) {
                                    return g.beta > 0 ? num(g.beta * 180 / PI) + "°" : none;
                                })});
                rows.push_back({cap("Направление линии зуба", "Hand of helix"), "", each([&](const auto& g) {
                                    return g.beta > 0 ? (g.left ? cap("Левое", "Left") : cap("Правое", "Right")) : none;
                                })});
            }
            rows.push_back({cap("Нормальный исходный контур", "Basic rack"), "", each(rack)});
            rows.push_back({cap("Коэффициент смещения", "Profile shift coefficient"), "x",
                            each([&](const auto& g) { return g.form.empty() ? num(g.shift) : none; })});
            rows.push_back({cap("Степень точности по ГОСТ 1643-81", "Accuracy grade by GOST 1643-81"), "",
                            each([&](const auto& g) { return g.accuracy.empty() ? none : g.accuracy; })});
            if (any([](const auto& g) { return g.accuracy.empty(); })) out.warnings.push_back({t.view, Error("DRAWING_GEAR_ACCURACY_MISSING")});
            if (any([&](const auto& g) { return tangent(g).zw > 0; }))
                rows.push_back({cap("Длина общей нормали", "Base tangent length"), "W", each([&](const auto& g) {
                                    const BaseTangent b = tangent(g);
                                    return b.zw > 0 ? num(b.w) : none;
                                }), true});
            auto pins = [&](const regen::GearEntry& g) {
                if (!symmetric(g) || !g.form.empty()) return PinSize{};
                const double alpha = g.spline ? gear::splineRack(g.internal, {}).alpha : alphaOf(g);
                return gearPinSize(g.module, g.teeth, g.shift, alpha, g.internal, g.da, g.df,
                                   g.spline ? GEAR_PIN_FACTOR_SPLINE : GEAR_PIN_FACTOR_INTERNAL);
            };
            if (any([&](const auto& g) { return tangent(g).zw == 0; })) {
                const bool first = !any([&](const auto& g) { return tangent(g).zw > 0; });
                std::vector<PinSize> ps;
                for (const auto& g : t.rims) ps.push_back(tangent(g).zw > 0 ? PinSize{} : pins(g));
                std::vector<std::string> mv, dv;
                for (const auto& p : ps) mv.push_back(p.d > 0 ? num(p.m) : none), dv.push_back(p.d > 0 ? num(p.d) : none);
                rows.push_back({cap("Размер по роликам", "Dimension over pins"), "M", mv, first});
                rows.push_back({cap("Диаметр ролика", "Pin diameter"), "D", dv});
            }
            if (any([](const auto& g) { return g.form.empty(); }))
                rows.push_back({cap("Делительный диаметр", "Reference diameter"), "d", each([&](const auto& g) { return g.form.empty() ? num(g.d) : none; }), true});
            else
                rows.push_back({cap("Длина нарезанной части", "Length of the toothed part"), "L", each([](const auto& g) { return num(g.length); }), true});
            if (any([](const auto& g) { return g.sector; }))
                rows.push_back({cap("Число зубьев сектора", "Number of teeth of the sector"), "",
                                each([&](const auto& g) { return g.sector ? std::to_string(g.formed) : none; })});
        }
        const double x0 = xr - tableWidth(t), xName = x0 + GEAR_TABLE_NAME_W, xSym = xName + GEAR_TABLE_SYMBOL_W;
        const std::string role = "gear:table:" + t.model + ":" + (t.sprockets.empty() ? t.rims.front().feature : t.sprockets.front().feature);
        const double h = GEAR_TABLE_ROW, bottom = top - h * double(rows.size());
        out.primitives.push_back(makeLine({x0, top}, {xr, top}, LineType::Solid, Weight::Thick, role));
        out.primitives.push_back(makeLine({x0, bottom}, {xr, bottom}, LineType::Solid, Weight::Thick, role));
        out.primitives.push_back(makeLine({x0, bottom}, {x0, top}, LineType::Solid, Weight::Thick, role));
        out.primitives.push_back(makeLine({xr, bottom}, {xr, top}, LineType::Solid, Weight::Thick, role));
        out.primitives.push_back(makeLine({xName, bottom}, {xName, top}, LineType::Solid, Weight::Thin, role));
        for (size_t c = 0; c < (t.sprockets.empty() ? t.rims.size() : t.sprockets.size()); ++c) {
            const double xc = xSym + double(c) * colW;
            out.primitives.push_back(makeLine({xc, bottom}, {xc, top}, LineType::Solid, Weight::Thin, role));
        }
        for (size_t i = 0; i < rows.size(); ++i) {
            const double y = top - h * double(i);
            if (i > 0) out.primitives.push_back(makeLine({x0, y}, {xr, y}, LineType::Solid, rows[i].separator ? Weight::Thick : Weight::Thin, role));
            const double ym = y - h / 2;
            out.primitives.push_back(makeText({x0 + GEAR_TABLE_PAD, ym}, rows[i].name, fitHeight(rows[i].name, GEAR_TABLE_NAME_W),
                                              "left middle", role));
            const std::string& sym = rows[i].symbol.empty() ? none : rows[i].symbol;
            out.primitives.push_back(makeText({(xName + xSym) / 2, ym}, sym, fitHeight(sym, GEAR_TABLE_SYMBOL_W), "center middle", role));
            for (size_t c = 0; c < rows[i].values.size(); ++c) {
                const std::string& v = rows[i].values[c];
                if (v.empty()) continue;
                const double xc = xSym + (double(c) + 0.5) * colW;
                out.primitives.push_back(makeText({xc, ym}, v, fitHeight(v, colW), "center middle", role));
            }
        }
        top = bottom;
    }
}

}
