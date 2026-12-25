// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/explode_lines.h"

#include "doc/model.h"
#include "regen/part_model.h"
#include "kernel/kernel.h"
#include "kernel/kernel_measure.h"

#include <map>

namespace construe::regen {

namespace {

std::string head(const std::string& path, int n) {
    size_t from = 0;
    for (int i = 0; i < n; ++i) {
        const size_t at = path.find('/', from);
        if (at == std::string::npos) return path;
        if (i == n - 1) return path.substr(0, at);
        from = at + 1;
    }
    return path;
}

std::string recordOf(const InstanceEntry& e) {
    if (!e.pattern.empty() || !e.connection.empty()) return head(e.path, 2);
    return head(e.path, 1);
}

}

std::vector<ExplodeLine> explodeLines(const kernel::Kernel& k, const AssemblyState& st, const doc::Exploded& view) {
    std::vector<ExplodeLine> out;
    if (!st.exploded || !view.lines()) return out;
    std::vector<std::string> order;
    std::map<std::string, BBox3> boxes;
    std::map<std::string, Motion3> moves;
    for (const auto& e : st.instances) {
        const std::string r = recordOf(e);
        if (e.path == r && (e.suppressed || e.error)) {
            boxes.erase(r);
            continue;
        }
        if (!boxes.count(r)) {
            order.push_back(r);
            boxes[r].setEmpty();
        }
        if (const auto mv = st.explodedMove.find(e.path); mv != st.explodedMove.end() && !moves.count(r)) moves[r] = mv->second;
        if (!e.state || e.suppressed || e.error) continue;
        for (const auto& b : e.state->bodies) {
            const BBox3 lb = kernel::measure(k).bbox(b.shape);
            if (lb.isEmpty()) continue;
            for (int i = 0; i < 8; ++i) boxes[r].extend(e.world.apply(lb.corner(static_cast<BBox3::CornerType>(i))));
        }
    }
    for (const auto& r : order) {
        const auto b = boxes.find(r);
        const auto mv = moves.find(r);
        if (b == boxes.end() || b->second.isEmpty() || mv == moves.end()) continue;
        const Point3 c1 = b->second.center();
        const Point3 c0 = inverse(mv->second).apply(c1);
        if ((c1 - c0).norm() <= EXPLODE_LINE_MIN) continue;
        ExplodeLine line{r, {c0}};
        for (const auto& lp : view.linePoints())
            if (lp.instance == r)
                for (const auto& p : lp.points) line.points.push_back(Point3(p[0], p[1], p[2]));
        line.points.push_back(c1);
        out.push_back(std::move(line));
    }
    return out;
}

}
