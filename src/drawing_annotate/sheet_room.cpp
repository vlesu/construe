// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/sheet_room.h"

#include "drawing_views/standard.h"

#include "base_geom/constants.h"
#include "doc/model.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace construe::drawing {

void addTo(SheetBox& box, const Point2& p) {
    box.x0 = std::min(box.x0, p.x()), box.y0 = std::min(box.y0, p.y()), box.x1 = std::max(box.x1, p.x()), box.y1 = std::max(box.y1, p.y());
}

void addTo(SheetBox& box, const SheetBox& b) {
    if (b.empty()) return;
    addTo(box, Point2(b.x0, b.y0));
    addTo(box, Point2(b.x1, b.y1));
}

bool boxInside(const SheetBox& box, const SheetBox& o) {
    return box.x0 >= o.x0 - SHEET_ROOM_EPS && box.x1 <= o.x1 + SHEET_ROOM_EPS && box.y0 >= o.y0 - SHEET_ROOM_EPS &&
           box.y1 <= o.y1 + SHEET_ROOM_EPS;
}

bool boxesMeet(const SheetBox& box, const SheetBox& o) {
    return !box.empty() && !o.empty() && box.x0 < o.x1 - SHEET_ROOM_OVERLAP_TOL && o.x0 < box.x1 - SHEET_ROOM_OVERLAP_TOL &&
           box.y0 < o.y1 - SHEET_ROOM_OVERLAP_TOL && o.y0 < box.y1 - SHEET_ROOM_OVERLAP_TOL;
}

int roomInterference(const SheetRoom& room, const SheetBox& b, const std::string& view, bool ownViewDimensions,
                     const std::vector<SheetBox>& extra) {
    if (b.empty()) return 0;
    int n = 0;
    if (!room.field.empty() && !boxInside(b, room.field)) ++n;
    for (const auto& t : room.taken) {
        if (t.owner == SheetRoom::Owner::View && t.view == view) continue;
        if (!ownViewDimensions && t.owner == SheetRoom::Owner::Dimension && t.view == view) continue;
        if (boxesMeet(b, t.box)) ++n;
    }
    for (const auto& e : extra)
        if (boxesMeet(b, e)) ++n;
    return n;
}

bool segmentsCross(const Point2& a, const Point2& b, const Point2& c, const Point2& d) {
    const Point2 r = b - a, s = d - c;
    const double den = r.x() * s.y() - r.y() * s.x();
    const double lr = r.norm(), ls = s.norm();
    if (lr < 1e-12 || ls < 1e-12 || std::abs(den) < 1e-12 * lr * ls) return false;
    const Point2 q = c - a;
    const double t = (q.x() * s.y() - q.y() * s.x()) / den, u = (q.x() * r.y() - q.y() * r.x()) / den;
    const double et = 1e-6 / lr, eu = 1e-6 / ls;
    return t > et && t < 1 - et && u > eu && u < 1 - eu;
}

Point2 freeLeaderEnd(const SheetRoom& room, const std::string& view, const Point2& S, double L,
                     const std::function<SheetBox(const Point2&)>& boxOf, const std::vector<SheetBox>& extra,
                     const std::vector<LeaderSegment>& leaders) {
    const double degs[4] = {45, 135, 315, 225};
    Point2 best = S + L * Point2(std::cos(PI / 4), std::sin(PI / 4));
    int bestN = -1;
    for (double len : {L, 2 * L})
        for (double a : degs) {
            const double r = a * PI / 180;
            const Point2 E = S + len * Point2(std::cos(r), std::sin(r));
            int n = roomInterference(room, boxOf(E), view, true, extra);
            for (const auto& [a, b] : leaders)
                if (segmentsCross(S, E, a, b)) ++n;
            if (n == 0) return E;
            if (bestN < 0 || n < bestN) best = E, bestN = n;
        }
    return best;
}

namespace {

bool viewRole(const std::string& role, std::string& view, std::string& cls) {
    if (role.rfind("view:", 0) != 0) return false;
    const size_t a = role.find(':', 5);
    if (a == std::string::npos) return false;
    view = role.substr(5, a - 5);
    const size_t b = role.find(':', a + 1);
    cls = role.substr(a + 1, b == std::string::npos ? std::string::npos : b - a - 1);
    return true;
}

}

SheetRoom contract::sheetRoomOf(const doc::Element& drawing, const doc::Sheet& sheet, const SheetGraphics& g) {
    SheetRoom r;
    const SheetField f = sheetField(drawing, sheet, 0.0);
    if (f.frame.max.x() > f.frame.min.x() && f.frame.max.y() > f.frame.min.y()) {
        addTo(r.field, f.frame.min);
        addTo(r.field, f.frame.max);
    }
    for (const auto& b : f.blocked) {
        SheetBox x;
        addTo(x, b.min);
        addTo(x, b.max);
        r.taken.push_back({SheetRoom::Owner::Fixed, std::string(), x});
    }
    std::vector<std::string> order;
    std::map<std::string, std::vector<Primitive>> byRole;
    for (const auto& p : g.primitives) {
        auto [it, fresh] = byRole.try_emplace(p.role);
        if (fresh) order.push_back(p.role);
        it->second.push_back(p);
    }
    std::set<std::string> markRoles;
    for (const auto& m : g.marks) markRoles.insert(m.roles.begin(), m.roles.end());
    std::map<std::string, std::string> dimView;
    for (const auto& dm : sheet.dimensions()) dimView["dim:" + dm.id] = dm.view;
    std::map<std::string, SheetBox> views;
    std::vector<std::string> viewOrder;
    for (const auto& role : order) {
        if (role == "trim" || role.rfind("frame", 0) == 0 || role.rfind("titleBlock", 0) == 0) continue;
        const SheetBox box = primitivesExtent(byRole[role]);
        if (box.empty()) continue;
        std::string view, cls;
        if (role.rfind("dim:", 0) == 0) {
            const size_t e = role.find(':', 4);
            const auto it = dimView.find(e == std::string::npos ? role : role.substr(0, e));
            r.taken.push_back({SheetRoom::Owner::Dimension, it == dimView.end() ? std::string() : it->second, box});
        } else if (viewRole(role, view, cls)) {
            if (markRoles.count(role) && cls != "weld") {
                r.taken.push_back({SheetRoom::Owner::Mark, view, box});
            } else if (cls == "balloon" || cls == "pmi" || cls == "weldmark" || cls == "sign") {
                r.taken.push_back({SheetRoom::Owner::Mark, view, box});
            } else {
                if (!views.count(view)) viewOrder.push_back(view);
                addTo(views[view], box);
            }
        } else {
            r.taken.push_back({SheetRoom::Owner::Other, std::string(), box});
        }
    }
    for (const auto& v : viewOrder) r.taken.push_back({SheetRoom::Owner::View, v, views[v]});
    return r;
}

SheetRoom sheetRoomDuringBuild(const doc::Element& drawing, const doc::Sheet& sheet, const SheetGraphics& g, const ModelProvider* models,
                                const doc::Document* d) {
    SheetGraphics probe;
    probe.width = g.width, probe.height = g.height;
    probe.primitives = g.primitives;
    probe.marks = g.marks;
    appendTexts(sheet, probe);
    if (models) appendTables(drawing, sheet, *models, probe, d);
    else appendTables(drawing, sheet, probe);
    return sheetRoomOf(drawing, sheet, probe);
}

}
