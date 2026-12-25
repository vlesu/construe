// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sketch/transfer.h"

#include <algorithm>

namespace construe::sketch {

namespace {

bool hasRef(const Constraint& c, const std::string& id) { return std::find(c.refs.begin(), c.refs.end(), id) != c.refs.end(); }

}

bool isExtentConstraint(const Constraint& c, const std::string& curve, const ExtentChange& change) {
    if (!hasRef(c, curve)) return false;
    const std::string& t = c.type;
    if (t == "length" || t == "arcLength" || t == "arcAngle" || t == "pathLength" || t == "midpoint") return true;
    if (t == "equal") return change.type == EntityType::Line;
    if (t == "fix")
        return change.closedToArc || change.type == EntityType::Arc || change.type == EntityType::EllipseArc || change.type == EntityType::Line;
    if (t == "tangent" || t == "curvature") return isSplineType(change.type);
    if (t == "offsetCurve") return true;
    return false;
}

std::vector<std::string> transferConstraints(SketchData& s, const ConstraintTransfer& t, const std::set<std::string>* scope) {
    std::vector<std::string> removed;
    std::vector<Constraint> keep;
    keep.reserve(s.constraints.size());
    for (auto& c : s.constraints) {
        if (scope && !scope->count(c.id)) {
            keep.push_back(std::move(c));
            continue;
        }
        bool drop = false;
        for (auto& r : c.refs)
            if (const auto it = t.points.find(r); it != t.points.end()) {
                if (it->second.empty()) drop = true;
                else r = it->second;
            }
        for (const auto& [curve, change] : t.curves) {
            if (drop || !isExtentConstraint(c, curve, change)) continue;
            if (!change.standIn) {
                drop = true;
                break;
            }
            const ExtentStandIn& in = *change.standIn;
            if (c.type == "length" && c.refs.size() == 1) {
                c.type = "distance";
                c.refs = {in.from, in.to};
                c.branch.reset();
            } else {
                for (auto& r : c.refs)
                    if (r == curve) r = in.line;
            }
        }
        if (drop) removed.push_back(c.id);
        else keep.push_back(std::move(c));
    }
    s.constraints = std::move(keep);
    return removed;
}

std::vector<std::string> removeEntitiesWithConstraints(SketchData& s, const std::set<std::string>& gone) {
    std::erase_if(s.entities, [&](const Entity& e) { return gone.count(e.id) > 0; });
    std::vector<std::string> removed;
    std::erase_if(s.constraints, [&](const Constraint& c) {
        const bool refs = std::any_of(c.refs.begin(), c.refs.end(), [&](const std::string& r) { return gone.count(r) > 0; });
        if (refs) removed.push_back(c.id);
        return refs;
    });
    return removed;
}

}
