// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sheet/sheet.h"

#include <algorithm>
#include <cmath>

namespace construe::sheet {

namespace {

Seg line(const Point2& a, const Point2& b, const std::string& lab) {
    Seg s;
    s.kind = Seg::Kind::Line;
    s.a = a, s.b = b, s.label = lab;
    return s;
}

std::string ordinalOf(const Model& m, int bend) {
    int n = 0;
    for (int i = 0; i <= bend; ++i)
        if (m.pieces[size_t(i)].kind == Piece::Kind::Bend && m.pieces[size_t(i)].feature == m.pieces[size_t(bend)].feature) ++n;
    return std::to_string(n);
}

std::array<Point2, 4> corners(const ZoneFrame& f) {
    const Piece& b = *f.b;
    return {f.at(b.w0, 0), f.at(b.w1, 0), f.at(b.w1, b.ba), f.at(b.w0, b.ba)};
}

void sidePoints(const ZoneFrame& f, double w, double sa, double sb, std::vector<Point2>& out) {
    out.push_back(f.at(w, sa));
    if (f.cone && sa < f.b->ba && sb > 0)
        for (int k = 0; k <= SHEET_CONE_CUT_STEPS; ++k) {
            const double s = std::max(sa, 0.0) + (std::min(sb, f.b->ba) - std::max(sa, 0.0)) * k / SHEET_CONE_CUT_STEPS;
            out.push_back(f.at(w, s));
        }
    out.push_back(f.at(w, sb));
}

double beyond(const Piece& z, const Point2& p) { return (p - z.origin).dot(z.out); }

double overlapArea(std::vector<Point2> a, const std::array<Point2, 4>& b) {
    double orient = 0;
    for (size_t i = 0; i < 4; ++i) {
        const Point2 &p = b[i], &q = b[(i + 1) % 4];
        orient += p.x() * q.y() - q.x() * p.y();
    }
    const double sg = orient >= 0 ? 1 : -1;
    for (size_t i = 0; i < 4 && !a.empty(); ++i) {
        const Point2 &e0 = b[i], &e1 = b[(i + 1) % 4];
        auto side = [&](const Point2& p) {
            const Vec2 d = e1 - e0, v = p - e0;
            return sg * (d.x() * v.y() - d.y() * v.x());
        };
        std::vector<Point2> out;
        for (size_t j = 0; j < a.size(); ++j) {
            const Point2 &p = a[j], &q = a[(j + 1) % a.size()];
            const double sp = side(p), sq = side(q);
            if (sp >= 0) out.push_back(p);
            if ((sp >= 0) != (sq >= 0)) out.push_back(Point2(p + (sp / (sp - sq)) * (q - p)));
        }
        a = std::move(out);
    }
    double area = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        const Point2 &p = a[i], &q = a[(i + 1) % a.size()];
        area += p.x() * q.y() - q.x() * p.y();
    }
    return std::abs(area) / 2;
}

std::vector<Point2> clipBeyond(const std::vector<Point2>& a, const Piece& n, double c) {
    std::vector<Point2> out;
    for (size_t j = 0; j < a.size(); ++j) {
        const Point2 &p = a[j], &q = a[(j + 1) % a.size()];
        const double sp = beyond(n, p) - c, sq = beyond(n, q) - c;
        if (sp >= 0) out.push_back(p);
        if ((sp >= 0) != (sq >= 0)) out.push_back(Point2(p + (sp / (sp - sq)) * (q - p)));
    }
    std::vector<Point2> clean;
    for (const auto& p : out)
        if (clean.empty() || (p - clean.back()).norm() > SHEET_MATCH_TOL) clean.push_back(p);
    while (clean.size() > 1 && (clean.front() - clean.back()).norm() <= SHEET_MATCH_TOL) clean.pop_back();
    return clean;
}

bool isAncestor(const Model& m, int anc, int piece) {
    for (int p = m.pieces[size_t(piece)].parent; p >= 0; p = m.pieces[size_t(p)].parent)
        if (p == anc) return true;
    return false;
}

std::vector<int> subtree(const Model& m, int root) {
    std::vector<int> out = {root};
    for (size_t i = 0; i < m.pieces.size(); ++i)
        if (isAncestor(m, root, int(i))) out.push_back(int(i));
    return out;
}

}

EndReliefs neighbourTrims(const Model& m) {
    EndReliefs out;
    const double T = m.params.thickness;
    std::vector<int> zones;
    for (size_t i = 0; i < m.pieces.size(); ++i)
        if (m.pieces[i].kind == Piece::Kind::Bend && m.pieces[i].ba >= SHEET_MIN_BA && m.pieces[i].w1 - m.pieces[i].w0 > SHEET_MIN_LENGTH &&
            (pieceMap(m.pieces[i]) != PieceMap::Cone || zoneFrame(m, int(i)).cone))
            zones.push_back(int(i));
    for (size_t x = 0; x < zones.size(); ++x)
        for (size_t y = 0; y < zones.size(); ++y) {
            if (x == y) continue;
            const int zi = zones[x], zj = zones[y];
            const Piece &Z = m.pieces[size_t(zi)], &N = m.pieces[size_t(zj)];
            if (std::abs(Z.axis.x() * N.axis.y() - Z.axis.y() * N.axis.x()) < 1e-6) continue;
            if (isAncestor(m, zi, zj) || isAncestor(m, zj, zi)) continue;
            const ZoneFrame fz = zoneFrame(m, zi);
            const auto cz = corners(fz), cn = corners(zoneFrame(m, zj));
            const double area = overlapArea({cz.begin(), cz.end()}, cn);
            if (area <= SHEET_OVERLAP_TOL * T) continue;
            const double b0 = beyond(N, cz[0]), b1 = beyond(N, cz[1]);
            const int end = b1 > b0 ? 1 : 0;
            const NeighbourTrim& tz = Z.trim ? *Z.trim : m.params.trim;
            const double gap = trimGap(tz), c = -gap;
            const double mid = beyond(N, Point2(Z.origin + 0.5 * (Z.w0 + Z.w1) * Z.axis));
            if (mid >= c) continue;
            const double m0 = SHEET_TOOL_MARGIN;
            double ext = Z.ba + 1;
            for (const auto& p : m.pieces)
                for (const auto& seg : p.region.outer)
                    ext = std::max({ext, (seg.a - Z.origin).norm(), (seg.b - Z.origin).norm(), (seg.c - Z.origin).norm() + seg.r});
            const double sFar = 2 * ext + 1;
            std::vector<Point2> strip;
            sidePoints(fz, Z.w1 + m0, -m0, sFar, strip);
            std::vector<Point2> back;
            sidePoints(fz, Z.w0 - m0, -m0, sFar, back);
            strip.insert(strip.end(), back.rbegin(), back.rend());
            std::vector<Point2> poly = clipBeyond(strip, N, c);
            const double wL0 = (c - beyond(N, Z.origin)) / Z.axis.dot(N.out);
            if (poly.size() < 3 || !(wL0 > Z.w0 + SHEET_MIN_LENGTH && wL0 < Z.w1 - SHEET_MIN_LENGTH)) continue;
            out.nearNeighbour[zi][size_t(end)] = true;
            if (!tz.on) {
                out.needed.push_back(zi);
                out.neededOther.push_back(zj);
                continue;
            }
            const std::string lab = Z.feature + ".sheet(pt" + ordinalOf(m, zi) + ")";
            EndCut cut;
            cut.bend = zi;
            for (size_t k = 0; k < poly.size(); ++k) cut.region.outer.push_back(line(poly[k], poly[(k + 1) % poly.size()], lab));
            cut.pieces = subtree(m, zi);
            out.cuts.push_back(std::move(cut));
        }
    return out;
}

std::vector<EndCut> endReliefs(const Model& m) { return neighbourTrims(m).cuts; }

bool freeEnd(const Model& m, int bend, int end, const EndReliefs& trims) {
    const Piece& Z = m.pieces[size_t(bend)];
    if (Z.parent < 0) return false;
    if (auto it = trims.nearNeighbour.find(bend); it != trims.nearNeighbour.end() && it->second[size_t(end)]) return false;
    const double wb = resolveBendRelief(m.params.relief, m.params.thickness).width, e = 10 * SHEET_MATCH_TOL;
    const double we = end == 1 ? Z.w1 : Z.w0, dir = end == 1 ? 1.0 : -1.0;
    return !insidePiece(m.pieces[size_t(Z.parent)], Point2(Z.origin + (we + dir * (wb + e)) * Z.axis - e * Z.out), -1);
}

}
