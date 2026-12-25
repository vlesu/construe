// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_cut/cut_list.h"

#include "regen/frame_profile.h"

#include <algorithm>
#include <cmath>

namespace construe::drawing {

namespace {

bool sameVec(const Vec3& a, const Vec3& b) { return (a - b).cwiseAbs().maxCoeff() <= CUT_NORMAL_TOL; }

Vec3 apply(const std::array<double, 4>& Q, const Vec3& n, double zSign) {
    return {Q[0] * n.x() + Q[1] * n.y(), Q[2] * n.x() + Q[3] * n.y(), zSign * n.z()};
}

}

bool sameBlank(const CutPiece& a, const CutPiece& b) {
    if (a.profile != b.profile || a.material != b.material || a.extra != b.extra || a.plate != b.plate) return false;
    if (a.plate)
        return std::abs(a.thickness - b.thickness) <= CUT_LENGTH_TOL && std::abs(a.size[0] - b.size[0]) <= CUT_LENGTH_TOL &&
               std::abs(a.size[1] - b.size[1]) <= CUT_LENGTH_TOL && std::abs(a.area - b.area) <= CUT_AREA_TOL;
    if (std::abs(a.length - b.length) > CUT_LENGTH_TOL) return false;
    std::vector<std::string> group{"id"};
    for (const auto& s : a.symmetry) group.push_back(s);
    const double parity = a.mirrored == b.mirrored ? 1 : -1;
    for (const auto& code : group) {
        const auto Q = regen::frame::symmetryMatrix(code);
        const double det = Q[0] * Q[3] - Q[1] * Q[2] > 0 ? 1 : -1;
        if (det == parity) {
            if (sameVec(b.sectionEnds[0], apply(Q, a.sectionEnds[0], 1)) && sameVec(b.sectionEnds[1], apply(Q, a.sectionEnds[1], 1))) return true;
        } else {
            if (sameVec(b.sectionEnds[0], apply(Q, a.sectionEnds[1], -1)) && sameVec(b.sectionEnds[1], apply(Q, a.sectionEnds[0], -1))) return true;
        }
    }
    return false;
}

CutList contract::cutList(const std::vector<CutPiece>& pieces) {
    CutList out;
    for (const auto& p : pieces) {
        CutRow* row = nullptr;
        for (auto& r : out.rows)
            if (sameBlank(r.piece, p)) {
                row = &r;
                break;
            }
        if (!row) {
            CutRow r;
            r.position = int(out.rows.size()) + 1;
            r.piece = p;
            out.rows.push_back(std::move(r));
            row = &out.rows.back();
        }
        row->members.push_back(p.member);
        ++row->quantity;
    }
    for (auto& r : out.rows) {
        r.massOne = r.piece.mass;
        if (r.massOne) r.massAll = *r.massOne * r.quantity;
        CutTotal* t = nullptr;
        for (auto& x : out.totals)
            if (x.profile == r.piece.profile && x.material == r.piece.material) t = &x;
        if (!t) {
            out.totals.push_back({r.piece.profile, r.piece.designation, r.piece.material, 0, 0, 0.0});
            t = &out.totals.back();
        }
        t->length += r.piece.length * r.quantity;
        if (r.piece.plate) t->area += r.piece.area * r.quantity;
        if (t->mass && r.massAll) *t->mass += *r.massAll;
        else t->mass.reset();
    }
    return out;
}

std::vector<NestPlan> contract::nestBars(const CutList& list, double stock, double kerf) {
    std::vector<NestPlan> out;
    for (const auto& r : list.rows) {
        if (r.piece.plate) continue;
        NestPlan* plan = nullptr;
        for (auto& p : out)
            if (p.profile == r.piece.profile && p.material == r.piece.material) plan = &p;
        if (!plan) {
            out.push_back({r.piece.profile, r.piece.designation, r.piece.material, stock, kerf, {}, {}, 0, 0});
            plan = &out.back();
        }
        for (const auto& m : r.members) plan->bars.push_back({{{m, r.piece.length}}, 0, 0});
    }
    for (auto& p : out) {
        std::vector<std::pair<std::string, double>> blanks;
        for (const auto& b : p.bars) blanks.push_back(b.blanks.front());
        p.bars.clear();
        std::stable_sort(blanks.begin(), blanks.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        double need = 0;
        for (const auto& [m, l] : blanks) {
            if (l > stock + 1e-9) {
                p.tooLong.push_back(m);
                continue;
            }
            need += l + kerf;
            NestBar* bar = nullptr;
            for (auto& b : p.bars)
                if (b.used + kerf + l <= stock + 1e-9) {
                    bar = &b;
                    break;
                }
            if (bar) bar->used += kerf + l;
            else p.bars.push_back({{}, l, 0}), bar = &p.bars.back();
            bar->blanks.emplace_back(m, l);
        }
        for (auto& b : p.bars) b.waste = stock - b.used, p.waste += b.waste;
        p.lowerBound = need > 0 ? int(std::ceil(need / (stock + kerf) - 1e-9)) : 0;
    }
    return out;
}

}
