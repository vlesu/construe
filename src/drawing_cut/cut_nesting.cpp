// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_cut/cut_nesting.h"

#include "base_geom/constants.h"
#include "base_geom/geom2.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <numeric>

namespace construe::drawing {

bool contract::nestFits(const NestItem& it, double W, double H, double margin) {
    return it.w <= W - 2 * margin + CUT_NEST_TOL && it.h <= H - 2 * margin + CUT_NEST_TOL;
}

NestLayout contract::nestShelves(const std::vector<NestItem>& items, double W, double H, double gap, double margin) {
    std::vector<size_t> order(items.size());
    std::iota(order.begin(), order.end(), size_t(0));
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        const NestItem &x = items[a], &y = items[b];
        if (x.h != y.h) return x.h > y.h;
        if (x.w != y.w) return x.w > y.w;
        if (x.part != y.part) return x.part < y.part;
        return x.copy < y.copy;
    });
    struct Shelf {
        size_t sheet;
        double y, h, x;
    };
    std::vector<Shelf> shelves;
    std::vector<double> top;
    std::vector<bool> used;
    NestLayout out;
    const double right = W - margin + CUT_NEST_TOL, upper = H - margin + CUT_NEST_TOL;
    for (const size_t i : order) {
        const NestItem& it = items[i];
        if (!nestFits(it, W, H, margin)) continue;
        Shelf* into = nullptr;
        for (size_t s = 0; s < out.sheets && !into; ++s)
            for (auto& sh : shelves)
                if (sh.sheet == s && it.h <= sh.h + CUT_NEST_TOL && sh.x + it.w <= right) {
                    into = &sh;
                    break;
                }
        if (!into) {
            size_t s = 0;
            double y = margin;
            for (; s < out.sheets; ++s) {
                y = used[s] ? top[s] + gap : margin;
                if (y + it.h <= upper) break;
            }
            if (s == out.sheets) {
                ++out.sheets;
                top.push_back(0);
                used.push_back(false);
                y = margin;
            }
            top[s] = y + it.h;
            used[s] = true;
            shelves.push_back({s, y, it.h, margin});
            into = &shelves.back();
        }
        out.places.push_back({i, into->sheet, Point2(into->x, into->y)});
        into->x += it.w + gap;
    }
    return out;
}

namespace {

using Segment = std::array<Point2, 2>;

struct Snap {
    std::vector<Point2> ends;
    Point2 operator()(const Point2& p) {
        for (const auto& q : ends)
            if ((q - p).norm() <= 2 * CUT_JOIN_TOL) return q;
        ends.push_back(p);
        return p;
    }
};

int arcChords(double r, double th) {
    if (!(r > CUT_NEST_ARC_TOL)) return 1;
    const double step = 2 * std::acos(1 - CUT_NEST_ARC_TOL / r);
    return std::max(1, int(std::ceil(th / step - 1e-9)));
}

void addCurve(const CutCurve& c, std::vector<Segment>& out, Snap& snap) {
    auto chain = [&](const std::vector<Point2>& pts, bool closed) {
        if (pts.size() < 2) return;
        for (size_t i = 0; i + 1 < pts.size(); ++i) out.push_back({pts[i], pts[i + 1]});
        if (closed && (pts.front() - pts.back()).norm() > 0) out.push_back({pts.back(), pts.front()});
    };
    switch (c.kind) {
        case CutCurve::Kind::Line:
        case CutCurve::Kind::Polyline: {
            if (c.points.size() < 2) return;
            std::vector<Point2> pts = c.points;
            if (!c.closed) {
                pts.front() = snap(pts.front());
                pts.back() = snap(pts.back());
            }
            chain(pts, c.closed);
            return;
        }
        case CutCurve::Kind::Arc:
        case CutCurve::Kind::Circle: {
            const bool full = c.kind == CutCurve::Kind::Circle;
            const double a0 = full ? 0.0 : c.start, th = full ? TWO_PI : geom2::ccwSweepPositive(c.start, c.end);
            const int n = arcChords(c.radius, th);
            std::vector<Point2> pts;
            for (int i = 0; i <= n; ++i) {
                const double a = a0 + th * i / n;
                pts.push_back(c.center + c.radius * Point2(std::cos(a), std::sin(a)));
            }
            if (full) {
                pts.pop_back();
                chain(pts, true);
                return;
            }
            pts.front() = snap(pts.front());
            pts.back() = snap(pts.back());
            chain(pts, false);
            return;
        }
    }
}

Point2 turn(const Point2& p, int k) {
    switch (k & 3) {
        case 1: return Point2(-p.y(), p.x());
        case 2: return Point2(-p.x(), -p.y());
        case 3: return Point2(p.y(), -p.x());
        default: return p;
    }
}

struct Mask {
    Point2 origin{0, 0};
    Point2 size{0, 0};
    int v0 = 0;
    std::vector<std::vector<std::pair<int, int>>> rows;
};

Mask buildMask(const NestShape& s, int k, double cell, double r) {
    const Point2 c = (s.min + s.max) / 2;
    Mask m;
    const Point2 a = turn(s.lo - c, k), b = turn(s.hi - c, k);
    m.origin = a.cwiseMin(b);
    m.size = a.cwiseMax(b) - m.origin;
    std::vector<Segment> loops, all;
    for (const auto& g : s.loops) loops.push_back({turn(g[0] - c, k) - m.origin, turn(g[1] - c, k) - m.origin});
    all = loops;
    for (const auto& g : s.lines) all.push_back({turn(g[0] - c, k) - m.origin, turn(g[1] - c, k) - m.origin});
    const int grow = int(std::ceil(r / cell)) + 1;
    const int nu = int(std::ceil(m.size.x() / cell)) + 2 * grow, nv = int(std::ceil(m.size.y() / cell)) + 2 * grow;
    m.v0 = -grow;
    const int u0 = -grow;
    std::vector<std::vector<char>> dense(size_t(nv), std::vector<char>(size_t(nu), 0));
    auto centerOf = [&](int u, int v) { return Point2((u + 0.5) * cell, (v + 0.5) * cell); };
    std::vector<double> xs;
    for (int v = 0; v < nv; ++v) {
        const double y = (v + m.v0 + 0.5) * cell;
        xs.clear();
        for (const auto& g : loops)
            if ((g[0].y() > y) != (g[1].y() > y)) xs.push_back(g[0].x() + (y - g[0].y()) * (g[1].x() - g[0].x()) / (g[1].y() - g[0].y()));
        std::sort(xs.begin(), xs.end());
        for (size_t i = 0; i + 1 < xs.size(); i += 2) {
            const int from = std::max(0, int(std::ceil(xs[i] / cell - 0.5)) - u0);
            const int to = std::min(nu - 1, int(std::floor(xs[i + 1] / cell - 0.5)) - u0);
            for (int u = from; u <= to; ++u) dense[size_t(v)][size_t(u)] = 1;
        }
    }
    for (const auto& g : all) {
        const Point2 lo = g[0].cwiseMin(g[1]), hi = g[0].cwiseMax(g[1]);
        const int ua = std::max(0, int(std::floor((lo.x() - r) / cell)) - u0), ub = std::min(nu - 1, int(std::ceil((hi.x() + r) / cell)) - u0);
        const int va = std::max(0, int(std::floor((lo.y() - r) / cell)) - m.v0), vb = std::min(nv - 1, int(std::ceil((hi.y() + r) / cell)) - m.v0);
        for (int v = va; v <= vb; ++v)
            for (int u = ua; u <= ub; ++u)
                if (!dense[size_t(v)][size_t(u)] && geom2::distToSegment(centerOf(u + u0, v + m.v0), g[0], g[1]) <= r)
                    dense[size_t(v)][size_t(u)] = 1;
    }
    m.rows.resize(size_t(nv));
    for (int v = 0; v < nv; ++v)
        for (int u = 0; u < nu;) {
            if (!dense[size_t(v)][size_t(u)]) {
                ++u;
                continue;
            }
            int e = u;
            while (e < nu && dense[size_t(v)][size_t(e)]) ++e;
            m.rows[size_t(v)].push_back({u + u0, e + u0});
            u = e;
        }
    return m;
}

struct Grid {
    int nx = 0, ny = 0, words = 0;
    std::vector<uint64_t> bits;
    int firstSet(int j, int a, int b) const {
        const uint64_t* row = bits.data() + size_t(j) * size_t(words);
        for (int w = a / 64; w * 64 < b; ++w) {
            uint64_t x = row[w];
            if (w == a / 64) x &= ~uint64_t(0) << (a % 64);
            if ((w + 1) * 64 > b) x &= (b % 64) ? (uint64_t(1) << (b % 64)) - 1 : ~uint64_t(0);
            if (x) return w * 64 + std::countr_zero(x);
        }
        return -1;
    }
    void set(int j, int a, int b) {
        uint64_t* row = bits.data() + size_t(j) * size_t(words);
        for (int i = a; i < b; ++i) row[i / 64] |= uint64_t(1) << (i % 64);
    }
};

std::optional<int> collides(const Grid& g, const Mask& m, int i, int j) {
    for (size_t v = 0; v < m.rows.size(); ++v) {
        const int jj = j + m.v0 + int(v);
        if (jj < 0 || jj >= g.ny) continue;
        for (const auto& [u0, u1] : m.rows[v]) {
            const int a = std::max(0, i + u0), b = std::min(g.nx, i + u1);
            if (a >= b) continue;
            if (const int p = g.firstSet(jj, a, b); p >= 0) return p - u0 + 1;
        }
    }
    return std::nullopt;
}

}

NestShape contract::nestShape(const CutPart& part, double labelWidth) {
    NestShape s;
    Snap snap;
    for (const auto& c : part.contour) addCurve(c, s.loops, snap);
    for (const auto& c : part.engraving) addCurve(c, s.lines, snap);
    s.min = part.min;
    s.max = part.max;
    const double cx = (part.min.x() + part.max.x()) / 2, top = part.min.y() - CUT_LABEL_GAP_MM, bottom = top - CUT_LABEL_MM;
    const double lw = std::max(0.0, labelWidth);
    if (lw > 0) {
        const Point2 p0(cx - lw / 2, bottom), p1(cx + lw / 2, bottom), p2(cx + lw / 2, top), p3(cx - lw / 2, top);
        s.loops.push_back({p0, p1});
        s.loops.push_back({p1, p2});
        s.loops.push_back({p2, p3});
        s.loops.push_back({p3, p0});
    }
    s.lo = Point2(std::min(part.min.x(), cx - lw / 2), bottom);
    s.hi = Point2(std::max(part.max.x(), cx + lw / 2), part.max.y());
    return s;
}

bool contract::nestFitsTurned(const NestItem& it, double W, double H, double margin) {
    return nestFits(it, W, H, margin) || nestFits({it.h, it.w, it.part, it.copy}, W, H, margin);
}

NestTurnLayout contract::nestContours(const std::vector<NestShape>& shapes, const std::vector<NestItem>& items, double W, double H,
                                      double gap, double margin) {
    const double cell = std::max(W, H) / CUT_NEST_CELLS;
    const double r = gap / 2 + cell * std::sqrt(0.5) + CUT_NEST_ARC_TOL;
    Grid proto;
    proto.nx = std::max(0, int(std::ceil((W - 2 * margin) / cell - 1e-9)));
    proto.ny = std::max(0, int(std::ceil((H - 2 * margin) / cell - 1e-9)));
    proto.words = (proto.nx + 63) / 64;
    proto.bits.assign(size_t(proto.ny) * size_t(proto.words), 0);
    std::vector<std::array<Mask, CUT_NEST_TURNS>> masks(shapes.size());
    std::vector<bool> built(shapes.size(), false);
    std::vector<size_t> order(items.size());
    std::iota(order.begin(), order.end(), size_t(0));
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        const NestItem &x = items[a], &y = items[b];
        if (x.w * x.h != y.w * y.h) return x.w * x.h > y.w * y.h;
        if (x.h != y.h) return x.h > y.h;
        if (x.part != y.part) return x.part < y.part;
        return x.copy < y.copy;
    });
    NestTurnLayout out;
    std::vector<Grid> grids;
    std::vector<double> tops;
    bool allUnturned = true;
    for (const size_t idx : order) {
        const NestItem& it = items[idx];
        if (!nestFits(it, W, H, margin)) allUnturned = false;
        if (!nestFitsTurned(it, W, H, margin) || it.part >= shapes.size()) continue;
        if (!built[it.part]) {
            for (int k = 0; k < CUT_NEST_TURNS; ++k) masks[it.part][size_t(k)] = buildMask(shapes[it.part], k, cell, r);
            built[it.part] = true;
        }
        struct Best {
            int i = 0, j = 0, k = 0;
            double top = 0;
        };
        auto search = [&](const Grid& g) -> std::optional<Best> {
            std::optional<Best> best;
            for (int k = 0; k < CUT_NEST_TURNS; ++k) {
                const Mask& m = masks[it.part][size_t(k)];
                const int imax = int(std::floor((W - 2 * margin - m.size.x() + CUT_NEST_TOL) / cell));
                const int jmax = int(std::floor((H - 2 * margin - m.size.y() + CUT_NEST_TOL) / cell));
                if (imax < 0 || jmax < 0) continue;
                for (int j = 0; j <= jmax; ++j) {
                    if (best && margin + j * cell + m.size.y() > best->top) break;
                    std::optional<int> at;
                    for (int i = 0; i <= imax;) {
                        const auto next = collides(g, m, i, j);
                        if (!next) {
                            at = i;
                            break;
                        }
                        i = std::max(i + 1, *next);
                    }
                    if (!at) continue;
                    const double top = margin + j * cell + m.size.y();
                    if (!best || top < best->top || (top == best->top && *at < best->i)) best = Best{*at, j, k, top};
                    break;
                }
            }
            return best;
        };
        std::optional<Best> best;
        size_t s = 0;
        for (; s < grids.size(); ++s)
            if ((best = search(grids[s]))) break;
        if (!best) {
            grids.push_back(proto);
            tops.push_back(0);
            s = grids.size() - 1;
            best = search(grids[s]);
            if (!best) continue;
        }
        const Mask& m = masks[it.part][size_t(best->k)];
        Grid& g = grids[s];
        for (size_t v = 0; v < m.rows.size(); ++v) {
            const int jj = best->j + m.v0 + int(v);
            if (jj < 0 || jj >= g.ny) continue;
            for (const auto& [u0, u1] : m.rows[v]) {
                const int a = std::max(0, best->i + u0), b = std::min(g.nx, best->i + u1);
                if (a < b) g.set(jj, a, b);
            }
        }
        tops[s] = std::max(tops[s], best->top);
        const Point2 corner(margin + best->i * cell, margin + best->j * cell);
        out.places.push_back({idx, s, corner - m.origin, best->k});
    }
    out.sheets = grids.size();
    if (allUnturned) {
        const NestLayout sh = nestShelves(items, W, H, gap, margin);
        double shTop = 0;
        for (const auto& p : sh.places)
            if (p.sheet + 1 == sh.sheets) shTop = std::max(shTop, p.at.y() + items[p.item].h);
        const double top = tops.empty() ? 0 : tops.back();
        if (sh.sheets < out.sheets || (sh.sheets == out.sheets && shTop < top - CUT_NEST_TOL)) {
            NestTurnLayout shelves;
            shelves.sheets = sh.sheets;
            shelves.shelves = true;
            for (const auto& p : sh.places) {
                const NestItem& it = items[p.item];
                const double bh = it.part < shapes.size() ? shapes[it.part].max.y() - shapes[it.part].min.y() : 0;
                shelves.places.push_back({p.item, p.sheet, Point2(p.at.x() + it.w / 2, p.at.y() + it.h - bh / 2), 0});
            }
            return shelves;
        }
    }
    return out;
}

}
