// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel/origins.h"

#include "base_ids/ids.h"

#include <algorithm>
#include <set>
#include <utility>

namespace construe::kernel {

namespace {
int originRank(const Origin& o) { return static_cast<int>(o.kind); }
}

void sortOrigins(std::vector<Origin>& v) {
    std::stable_sort(v.begin(), v.end(), [](const Origin& a, const Origin& b) {
        if (originRank(a) != originRank(b)) return originRank(a) < originRank(b);
        const int oa = a.kind == Origin::Kind::FromFace ? a.input.operand : a.operand;
        const int ob = b.kind == Origin::Kind::FromFace ? b.input.operand : b.operand;
        if (oa != ob) return oa < ob;
        if (a.kind == Origin::Kind::FromFace) return a.input.face < b.input.face;
        if (a.kind == Origin::Kind::FromEdge) return a.edges < b.edges;
        if (a.kind == Origin::Kind::FromVertex) return a.vertex < b.vertex;
        return compareIds(a.segment.empty() ? "e0" : a.segment, b.segment.empty() ? "e0" : b.segment) < 0;
    });
    std::vector<Origin> out;
    for (const auto& o : v) {
        bool dup = false;
        for (const auto& x : out)
            dup = dup || (x.kind == o.kind && x.role == o.role && x.segment == o.segment && x.input == o.input &&
                          x.modified == o.modified && x.operand == o.operand && x.edges == o.edges && x.vertex == o.vertex);
        if (!dup) out.push_back(o);
    }
    v = std::move(out);
}

History composeUnionFallbackHistory(const History& cut, const History& u, int targetFaces, int toolFaces) {
    History out;
    out.faceOrigins.resize(u.faceOrigins.size());
    std::set<std::pair<int, int>> used;
    for (size_t f = 0; f < u.faceOrigins.size(); ++f) {
        std::vector<Origin> list;
        for (const Origin& o : u.faceOrigins[f]) {
            if (o.kind != Origin::Kind::FromFace || o.input.operand == 0) {
                list.push_back(o);
                if (o.kind == Origin::Kind::FromFace) used.insert({0, o.input.face});
                continue;
            }
            for (Origin c : cut.faceOrigins.at(size_t(o.input.face))) {
                if (c.kind != Origin::Kind::FromFace) continue;
                c.input.operand = c.input.operand == 0 ? 1 : 0;
                c.modified = c.modified || o.modified;
                used.insert({c.input.operand, c.input.face});
                list.push_back(c);
            }
        }
        std::vector<Origin> merged;
        for (const Origin& o : list) {
            Origin* same = nullptr;
            if (o.kind == Origin::Kind::FromFace)
                for (Origin& m : merged)
                    if (m.kind == Origin::Kind::FromFace && m.input == o.input) same = &m;
            if (same) same->modified = same->modified || o.modified;
            else merged.push_back(o);
        }
        sortOrigins(merged);
        out.faceOrigins[f] = std::move(merged);
    }
    for (int operand = 0; operand < 2; ++operand)
        for (int f = 0; f < (operand == 0 ? targetFaces : toolFaces); ++f)
            if (!used.count({operand, f})) out.deletedFaces.push_back({operand, f});
    return out;
}

}
