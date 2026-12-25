// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sheet/sheet.h"

#include "base_geom/geom2.h"
#include "base_geom/spline.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

namespace construe::sheet {

namespace {

using Interval = std::pair<double, double>;

}

std::pair<std::string, std::string> perfLabels(const Model& m, int bend) {
    const Piece& b = m.pieces[size_t(bend)];
    int ordinal = 0;
    for (int i = 0; i <= bend; ++i)
        if (m.pieces[size_t(i)].kind == Piece::Kind::Bend && m.pieces[size_t(i)].feature == b.feature) ++ordinal;
    const std::string n = std::to_string(ordinal);
    return {b.perfSlot.empty() ? b.feature + ".sheet(ps" + n + ")" : b.perfSlot,
            b.perfEdge.empty() ? b.feature + ".sheet(pe" + n + ")" : b.perfEdge};
}

namespace {

std::vector<Point2> segmentPoints(const Seg& s, const Vec2& dir, std::vector<Point2>& extremes) {
    std::vector<Point2> out;
    switch (s.kind) {
        case Seg::Kind::Line:
            out = {s.a, s.b};
            break;
        case Seg::Kind::Arc:
        case Seg::Kind::Circle: {
            const bool full = s.kind == Seg::Kind::Circle;
            const double a0 = full ? 0 : geom2::angleOf(s.a - s.c);
            const double sweep = full ? 2 * PI : geom2::ccwSweepPositive(a0, geom2::angleOf(s.b - s.c));
            const double step = s.r > SHEET_SPLINE_FLAT_TOL ? 2 * std::acos(1 - SHEET_SPLINE_FLAT_TOL / s.r) : PI / 2;
            const int n = std::clamp(int(std::ceil(sweep / std::max(step, 1e-3))), 4, 4096);
            for (int i = 0; i <= n; ++i) {
                const double t = a0 + sweep * i / n;
                out.push_back(s.c + s.r * Vec2(std::cos(t), std::sin(t)));
            }
            for (const double sg : {1.0, -1.0}) {
                const Vec2 d = sg * dir;
                const double t = std::atan2(d.y(), d.x());
                if (full || geom2::ccwSweep(a0, t) <= sweep) extremes.push_back(s.c + s.r * d);
            }
            break;
        }
        case Seg::Kind::Spline: {
            const spline::Flat f = spline::expand(s.curve);
            for (double t : spline::flattenParams(f, SHEET_SPLINE_FLAT_TOL)) out.push_back(spline::eval(f, t));
            break;
        }
    }
    return out;
}

std::vector<Interval> merged(std::vector<Interval> v, double tol) {
    std::sort(v.begin(), v.end());
    std::vector<Interval> out;
    for (const auto& x : v) {
        if (!out.empty() && x.first <= out.back().second + tol) out.back().second = std::max(out.back().second, x.second);
        else out.push_back(x);
    }
    return out;
}

Seg line(const Point2& a, const Point2& b, const std::string& lab) {
    Seg s;
    s.a = a, s.b = b, s.label = lab;
    return s;
}

Seg arcThroughPoint(const Point2& c, double r, const Point2& x, const Point2& y, const Point2& m, const std::string& lab) {
    Seg s;
    s.kind = Seg::Kind::Arc;
    s.c = c;
    s.r = r;
    s.label = lab;
    if (geom2::cross2(m - x, y - x) > 0) s.a = x, s.b = y, s.rev = false;
    else s.a = y, s.b = x, s.rev = true;
    return s;
}

}

PerfResolved resolvePerforation(const Perforation& p, double T) {
    PerfResolved r;
    r.on = p.on;
    r.slot = p.slot > 0 ? p.slot : SHEET_PERF_SLOT_FACTOR * T;
    r.bridge = p.bridge > 0 ? p.bridge : SHEET_PERF_BRIDGE_FACTOR * T;
    return r;
}

PerfRow perforationRow(double a, double c, const PerfResolved& p, double reliefA, double reliefC) {
    PerfRow row;
    const double ea = reliefA + p.bridge, ec = reliefC + p.bridge;
    const double A = (c - a) - ea - ec;
    row.minLength = ea + ec + p.slot;
    if (!(p.slot > 0) || A < p.slot - 1e-9) {
        row.tooShort = true;
        return row;
    }
    auto len = [&](int n) { return (A - (n - 1) * p.bridge) / n; };
    const double nStar = (A + p.bridge) / (p.slot + p.bridge);
    int n = std::max(1, int(std::floor(nStar)));
    const int n2 = std::max(1, int(std::ceil(nStar)));
    if (n2 != n && len(n2) > 0 && std::abs(len(n2) - p.slot) < std::abs(len(n) - p.slot) - 1e-12) n = n2;
    const double l = len(n);
    for (int j = 0; j < n; ++j) {
        const double w = a + ea + j * (l + p.bridge);
        row.slotSpans.push_back({w, w + l});
    }
    return row;
}

namespace {

Vec2 rotated(const Vec2& v, double a) { return Vec2(std::cos(a) * v.x() - std::sin(a) * v.y(), std::sin(a) * v.x() + std::cos(a) * v.y()); }

}

ZoneFrame zoneFrame(const Model& m, int bend) {
    ZoneFrame f;
    f.b = &m.pieces[size_t(bend)];
    if (pieceMap(*f.b) == PieceMap::Cone)
        if (auto z = coneZone(*f.b, m.params.thickness, m.params.kFactor)) f.cone = *z;
    return f;
}

double ZoneFrame::ell(double w) const { return cone ? (Point2(b->origin + w * b->axis) - cone->apex).dot(cone->e0) : 0; }

Point2 ZoneFrame::at(double w, double s) const {
    if (!cone || s <= 0) return b->origin + w * b->axis + s * b->out;
    const double a = std::min(s, b->ba) / b->ba * cone->phi;
    const Vec2 e = rotated(cone->e0, cone->sgn * a);
    Point2 p = cone->apex + ell(w) * e;
    if (s > b->ba) p += (s - b->ba) * rotated(e, cone->sgn * PI / 2);
    return p;
}

std::pair<double, double> ZoneFrame::local(const Point2& p) const {
    if (cone) {
        const Vec2 d = p - cone->apex;
        const double a = cone->sgn * std::atan2(geom2::cross2(cone->e0, d), cone->e0.dot(d));
        const double k = b->axis.dot(cone->e0);
        const double l00 = (Point2(b->origin) - cone->apex).dot(cone->e0);
        if (a > 0 && a <= cone->phi) return {(d.norm() - l00) / k, a / cone->phi * b->ba};
        if (a > cone->phi) {
            const Vec2 e = rotated(cone->e0, cone->sgn * cone->phi);
            return {(d.dot(e) - l00) / k, b->ba + d.dot(rotated(e, cone->sgn * PI / 2))};
        }
    }
    return {(p - b->origin).dot(b->axis), (p - b->origin).dot(b->out)};
}

void appendLocalSide(const ZoneFrame& f, double wa, double sa, double wb, double sb, const std::string& label, Loop& out) {
    auto put = [&](const Point2& x, const Point2& y) {
        if ((y - x).norm() <= SHEET_MATCH_TOL) return;
        Seg s;
        s.a = x, s.b = y, s.label = label;
        out.push_back(s);
    };
    const double ba = f.b->ba;
    if (!f.cone || std::abs(wa - wb) > 1e-12 || std::max(sa, sb) <= 0 || std::min(sa, sb) >= ba) {
        put(f.at(wa, sa), f.at(wb, sb));
        return;
    }
    const double dir = sb >= sa ? 1 : -1;
    const double x0 = std::clamp(sa, 0.0, ba), x1 = std::clamp(sb, 0.0, ba);
    put(f.at(wa, sa), f.at(wa, x0));
    const double r = std::abs(f.ell(wa));
    if (r > SHEET_MATCH_TOL && std::abs(x1 - x0) > 1e-12) {
        Seg s;
        s.kind = Seg::Kind::Arc;
        s.c = f.cone->apex;
        s.r = r;
        s.label = label;
        const Point2 x = f.at(wa, x0), y = f.at(wa, x1), mid = f.at(wa, (x0 + x1) / 2);
        if (geom2::cross2(mid - x, y - x) > 0) s.a = x, s.b = y, s.rev = false;
        else s.a = y, s.b = x, s.rev = true;
        out.push_back(s);
    } else {
        put(f.at(wa, x0), f.at(wa, x1));
    }
    put(f.at(wa, x1), f.at(wb, sb));
    (void)dir;
}

std::vector<std::pair<double, double>> bendSegments(const Model& m, int bend) {
    const Piece& b = m.pieces[size_t(bend)];
    const double tau = SHEET_MATCH_TOL;
    const double s0 = tau, s1 = b.ba - tau;
    std::vector<Interval> blocked;
    const ZoneFrame fr = zoneFrame(m, bend);
    auto wOf = [&](const Point2& p) { return fr.local(p).first; };
    auto sOf = [&](const Point2& p) { return fr.local(p).second; };
    for (const auto& cut : m.cuts) {
        std::vector<const Loop*> loops = {&cut.region.outer};
        for (const auto& h : cut.region.holes) loops.push_back(&h);
        for (const Loop* l : loops)
            for (const auto& seg : *l) {
                std::vector<Point2> extremes;
                auto pts = segmentPoints(seg, b.axis, extremes);
                if (fr.cone) {
                    std::vector<Point2> dense;
                    for (size_t i = 0; i + 1 < pts.size(); ++i)
                        for (int k = 0; k < SHEET_CONE_CUT_STEPS; ++k) dense.push_back(pts[i] + (double(k) / SHEET_CONE_CUT_STEPS) * (pts[i + 1] - pts[i]));
                    if (!pts.empty()) dense.push_back(pts.back());
                    pts = std::move(dense);
                }
                for (size_t i = 0; i + 1 < pts.size() || (i == 0 && pts.size() == 1); ++i) {
                    const Point2 p = pts[i], q = pts.size() == 1 ? pts[i] : pts[i + 1];
                    const double sp = sOf(p), sq = sOf(q);
                    double t0 = 0, t1 = 1;
                    if (std::abs(sq - sp) < 1e-15) {
                        if (sp < s0 || sp > s1) continue;
                    } else {
                        double ta = (s0 - sp) / (sq - sp), tb = (s1 - sp) / (sq - sp);
                        if (ta > tb) std::swap(ta, tb);
                        t0 = std::max(t0, ta), t1 = std::min(t1, tb);
                        if (t0 > t1) continue;
                    }
                    const double wa = wOf(p + t0 * (q - p)), wb = wOf(p + t1 * (q - p));
                    blocked.push_back({std::min(wa, wb), std::max(wa, wb)});
                }
                for (const auto& p : extremes)
                    if (sOf(p) >= s0 && sOf(p) <= s1) blocked.push_back({wOf(p), wOf(p)});
            }
        for (const double s : {s0, s1}) {
            if (fr.cone) {
                const Vec2 e = rotated(fr.cone->e0, fr.cone->sgn * s / b.ba * fr.cone->phi);
                const auto t = lineCrossings(cut.region, fr.cone->apex, e);
                for (size_t j = 0; j + 1 < t.size(); j += 2) {
                    const double wa = fr.local(fr.cone->apex + t[j] * e).first, wb = fr.local(fr.cone->apex + t[j + 1] * e).first;
                    blocked.push_back({std::min(wa, wb), std::max(wa, wb)});
                }
                continue;
            }
            const auto w = lineCrossings(cut.region, b.origin + s * b.out, b.axis);
            for (size_t j = 0; j + 1 < w.size(); j += 2) blocked.push_back({w[j], w[j + 1]});
        }
    }
    std::vector<Interval> inside;
    for (const auto& [wa, wb] : merged(blocked, SHEET_MATCH_TOL)) {
        const double x = std::max(wa, b.w0), y = std::min(wb, b.w1);
        if (y >= x) inside.push_back({x, y});
    }
    std::vector<Interval> out;
    double from = b.w0;
    for (const auto& [x, y] : inside) {
        if (x - from >= SHEET_MIN_LENGTH) out.push_back({from, x});
        from = std::max(from, y);
    }
    if (b.w1 - from >= SHEET_MIN_LENGTH) out.push_back({from, b.w1});
    return out;
}

namespace {

bool convexOverlap(const std::vector<Point2>& a, const std::vector<Point2>& b, double tol) {
    for (const auto* poly : {&a, &b})
        for (size_t i = 0; i < poly->size(); ++i) {
            const Vec2 e = (*poly)[(i + 1) % poly->size()] - (*poly)[i];
            if (e.norm() < 1e-12) continue;
            const Vec2 n = Vec2(-e.y(), e.x()).normalized();
            double amin = 1e300, amax = -1e300, bmin = 1e300, bmax = -1e300;
            for (const auto& q : a) amin = std::min(amin, n.dot(q)), amax = std::max(amax, n.dot(q));
            for (const auto& q : b) bmin = std::min(bmin, n.dot(q)), bmax = std::max(bmax, n.dot(q));
            if (amax < bmin - tol || bmax < amin - tol) return false;
        }
    return true;
}

}

PerfLayout perforate(const Model& m) {
    PerfLayout out;
    struct Relief {
        int bend;
        int end;
        EdgeReliefResolved r;
        std::string label;
        size_t at;
        bool wall = true;
    };
    std::vector<Relief> reliefs;
    const double T = m.params.thickness, M = SHEET_TOOL_MARGIN;
    const EndReliefs trims = neighbourTrims(m);
    for (size_t i = 0; i < m.pieces.size(); ++i) {
        const Piece& b = m.pieces[i];
        if (b.kind != Piece::Kind::Bend || b.ba < SHEET_MIN_BA) continue;
        const ZoneFrame fr = zoneFrame(m, int(i));
        if (pieceMap(b) == PieceMap::Cone && !fr.cone) continue;
        const auto [slotLabel, edgeLabel] = perfLabels(m, int(i));
        const EdgeReliefResolved er = resolveEdgeRelief(b.edge ? *b.edge : m.params.edge, T);
        std::array<bool, 2> atEnd = {false, false};
        if (er.on && b.w1 - b.w0 > 2 * er.width)
            for (int end = 0; end < 2; ++end) atEnd[size_t(end)] = freeEnd(m, int(i), end, trims);
        auto addRelief = [&](int end) {
            reliefs.push_back({int(i), end, er, edgeLabel, out.cuts.size()});
            out.cuts.emplace_back();
        };
        const PerfResolved p = resolvePerforation(b.perf ? *b.perf : m.params.perf, T);
        bool done0 = false, done1 = false;
        if (p.on) {
            for (const auto& [a, c] : bendSegments(m, int(i))) {
                const bool fromW0 = atEnd[0] && std::abs(a - b.w0) <= SHEET_MATCH_TOL, toW1 = atEnd[1] && std::abs(c - b.w1) <= SHEET_MATCH_TOL;
                const PerfRow row = perforationRow(a, c, p, fromW0 ? er.width : 0.0, toW1 ? er.width : 0.0);
                if (row.tooShort) out.shorts.push_back({int(i), a, c, row.minLength});
                for (const auto& [wa, wb] : row.slotSpans) {
                    PerfCut pc;
                    pc.bend = int(i);
                    pc.slot = true;
                    if (fr.cone) {
                        auto& o = pc.region.outer;
                        appendLocalSide(fr, wa, -M, wb, -M, slotLabel, o);
                        appendLocalSide(fr, wb, -M, wb, b.ba + M, slotLabel, o);
                        appendLocalSide(fr, wb, b.ba + M, wa, b.ba + M, slotLabel, o);
                        appendLocalSide(fr, wa, b.ba + M, wa, -M, slotLabel, o);
                    } else {
                        pc.region = bendRect(b.origin, b.axis, b.out, wa, wb, -M, b.ba + M, slotLabel, slotLabel, slotLabel, slotLabel);
                    }
                    out.cuts.push_back(std::move(pc));
                }
                if (fromW0) addRelief(0), done0 = true;
                if (toW1) addRelief(1), done1 = true;
            }
        }
        if (atEnd[0] && !done0) addRelief(0);
        if (atEnd[1] && !done1) addRelief(1);
    }
    auto wOf = [&](const Relief& r, double u) {
        const Piece& b = m.pieces[size_t(r.bend)];
        return r.end == 0 ? b.w0 + u : b.w1 - u;
    };
    auto P = [&](const Relief& r, double u, double s) { return zoneFrame(m, r.bend).at(wOf(r, u), s); };
    auto gapOf = [&](const Relief& r) { return std::max(r.r.gap, M); };
    auto inWall = [&](const Relief& r) {
        const double depth = gapOf(r) + r.r.edgeRadius;
        return std::vector<Point2>{P(r, -M, -depth), P(r, r.r.width, -depth), P(r, r.r.width, 0), P(r, -M, 0)};
    };
    for (size_t x = 0; x < reliefs.size(); ++x)
        for (size_t y = x + 1; y < reliefs.size(); ++y) {
            Relief &rx = reliefs[x], &ry = reliefs[y];
            if (rx.bend == ry.bend || m.pieces[size_t(rx.bend)].parent != m.pieces[size_t(ry.bend)].parent) continue;
            if (convexOverlap(inWall(rx), inWall(ry), SHEET_MATCH_TOL)) rx.wall = ry.wall = false;
        }
    const double r2 = std::sqrt(0.5);
    for (const Relief& r : reliefs) {
        const Piece& b = m.pieces[size_t(r.bend)];
        const ZoneFrame fr = zoneFrame(m, r.bend);
        PerfCut& pc = out.cuts[r.at];
        pc.bend = r.bend;
        pc.wall = r.wall;
        pc.only = r.r.gap < M;
        const std::string& L = r.label;
        const double w = r.r.width, g = gapOf(r), top = b.ba + g;
        const double rv = std::min(r.r.innerRadius, (b.ba + 2 * g) / 2), rk = r.r.edgeRadius;
        const double rvLow = r.wall ? rv : 0.0, rkLow = r.wall ? rk : 0.0, sLow = r.wall ? -g : -M;
        auto& o = pc.region.outer;
        double cu = -M, cs = sLow - rkLow;
        auto to = [&](double u, double sv) {
            if (fr.cone) appendLocalSide(fr, wOf(r, cu), cs, wOf(r, u), sv, L, o);
            else if ((P(r, u, sv) - P(r, cu, cs)).norm() > SHEET_MATCH_TOL) o.push_back(line(P(r, cu, cs), P(r, u, sv), L));
            cu = u, cs = sv;
        };
        auto arc = [&](double ou, double os, double rad, double bu, double bs, double mu, double ms) {
            if (fr.cone && os + rad > 0 && os - rad < b.ba) {
                const double a0 = std::atan2(cs - os, cu - ou), am = std::atan2(ms, mu);
                double d = std::remainder(am - a0, 2 * PI);
                for (int k = 1; k <= SHEET_CONE_CUT_STEPS; ++k) {
                    const double t = a0 + 2 * d * k / SHEET_CONE_CUT_STEPS;
                    const double u = k == SHEET_CONE_CUT_STEPS ? bu : ou + rad * std::cos(t), sv = k == SHEET_CONE_CUT_STEPS ? bs : os + rad * std::sin(t);
                    const Point2 x = P(r, cu, cs), y = P(r, u, sv);
                    if ((y - x).norm() > SHEET_MATCH_TOL) o.push_back(line(x, y, L));
                    cu = u, cs = sv;
                }
                return;
            }
            o.push_back(arcThroughPoint(P(r, ou, os), rad, P(r, cu, cs), P(r, bu, bs), P(r, ou + rad * mu, os + rad * ms), L));
            cu = bu, cs = bs;
        };
        if (rkLow > 0) to(0, -g - rk), arc(rk, -g - rk, rk, rk, -g, -r2, r2);
        to(w - rvLow, sLow);
        if (rvLow > 0) arc(w - rv, -g + rv, rv, w, -g + rv, r2, -r2);
        to(w, top - rv);
        if (rv > 0) arc(w - rv, top - rv, rv, w - rv, top, r2, r2);
        to(rk, top);
        if (rk > 0) arc(rk, top + rk, rk, 0, top + rk, -r2, -r2);
        to(-M, top + rk);
        to(-M, sLow - rkLow);
    }
    return out;
}

void fillPerfLabels(Model& m) {
    for (size_t i = 0; i < m.pieces.size(); ++i) {
        if (m.pieces[i].kind != Piece::Kind::Bend) continue;
        const auto [s, e] = perfLabels(m, int(i));
        m.pieces[i].perfSlot = s, m.pieces[i].perfEdge = e;
    }
}

}
