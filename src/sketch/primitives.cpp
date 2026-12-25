// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sketch/primitives.h"

#include "base_geom/constants.h"

#include <cmath>

namespace construe::sketch {

namespace {

struct Gen {
    std::vector<GroupItem> out;
    void point(const std::string& role, double x, double y) {
        Entity e;
        e.id = "@" + role;
        e.type = EntityType::Point;
        e.x = x, e.y = y;
        out.push_back({role, e, std::nullopt});
    }
    void line(const std::string& role, const std::string& a, const std::string& b) {
        Entity e;
        e.id = "@" + role;
        e.type = EntityType::Line;
        e.p1 = "@" + a, e.p2 = "@" + b;
        out.push_back({role, e, std::nullopt});
    }
    void circle(const std::string& role, const std::string& center, double r) {
        Entity e;
        e.id = "@" + role;
        e.type = EntityType::Circle;
        e.center = "@" + center, e.r = r, e.construction = true;
        out.push_back({role, e, std::nullopt});
    }
    void line(const std::string& role, const std::string& a, const std::string& b, bool construction) {
        line(role, a, b);
        out.back().entity->construction = construction;
    }
    void arc(const std::string& role, const std::string& c, const std::string& s, const std::string& e, bool construction = false) {
        Entity a;
        a.id = "@" + role;
        a.type = EntityType::Arc;
        a.center = "@" + c, a.start = "@" + s, a.end = "@" + e, a.construction = construction;
        out.push_back({role, a, std::nullopt});
    }
    Constraint& con(const std::string& role, const std::string& type, std::vector<std::string> refs) {
        Constraint c;
        c.id = "@" + role;
        c.type = type;
        for (auto& r : refs) r = "@" + r;
        c.refs = std::move(refs);
        out.push_back({role, std::nullopt, c});
        return *out.back().constraint;
    }
};

const Entity* memberEntity(const SketchData& s, const Group& g, const std::string& role) {
    const GroupMember* m = g.member(role);
    return m ? s.findEntity(m->id) : nullptr;
}

}

std::optional<PrimitivePlacement> polygonPlacement(const SketchData& s, const Group& old) {
    const Entity* c = memberEntity(s, old, "center");
    const Entity* circle = memberEntity(s, old, "circle");
    const Entity* side = memberEntity(s, old, "side0");
    if (!c || !circle || !side) return std::nullopt;
    const Entity* a = s.findEntity(side->p1);
    const Entity* b = s.findEntity(side->p2);
    if (!a || !b) return std::nullopt;
    const bool inscribed = !old.member("outer");
    const double tx = inscribed ? a->x : (a->x + b->x) / 2, ty = inscribed ? a->y : (a->y + b->y) / 2;
    return PrimitivePlacement{c->x, c->y, circle->r, std::atan2(ty - c->y, tx - c->x)};
}

std::optional<PrimitivePlacement> starPlacement(const SketchData& s, const Group& old) {
    const Entity* c = memberEntity(s, old, "center");
    const Entity* edge = memberEntity(s, old, "edge0");
    if (!c || !edge) return std::nullopt;
    const Entity* a = s.findEntity(edge->p1);
    if (!a) return std::nullopt;
    return PrimitivePlacement{c->x, c->y, 0, std::atan2(a->y - c->y, a->x - c->x)};
}

std::vector<GroupItem> polygonItems(const SketchData& s, const Group* old, const PolygonParams& p) {
    PrimitivePlacement at = p.start;
    if (old)
        if (auto cur = polygonPlacement(s, *old)) at = *cur;
    const int n = p.sides;
    const double R = p.inscribed ? at.size : at.size / std::cos(PI / n);
    const double start = p.inscribed ? at.angle : at.angle - PI / n;
    auto vx = [&](int i) { return at.x + R * std::cos(start + 2 * PI * (i % n) / n); };
    auto vy = [&](int i) { return at.y + R * std::sin(start + 2 * PI * (i % n) / n); };
    Gen g;
    g.point("center", at.x, at.y);
    for (int i = 0; i < n; ++i) {
        const std::string k = "side" + std::to_string(i);
        g.point(k + "/p1", vx(i), vy(i));
        g.point(k + "/p2", vx(i + 1), vy(i + 1));
    }
    for (int i = 0; i < n; ++i) {
        const std::string k = "side" + std::to_string(i);
        g.line(k, k + "/p1", k + "/p2");
    }
    const std::string vertexCircle = p.inscribed ? "circle" : "outer";
    g.circle(vertexCircle, "center", R);
    if (!p.inscribed) {
        g.point("circleCenter", at.x, at.y);
        g.circle("circle", "circleCenter", at.size);
        g.con("circleCenterJoin", "coincident", {"circleCenter", "center"});
    }
    for (int i = 0; i < n; ++i)
        g.con("join" + std::to_string(i), "coincident", {"side" + std::to_string(i) + "/p2", "side" + std::to_string((i + 1) % n) + "/p1"});
    for (int i = 0; i < n; ++i) g.con("onCircle" + std::to_string(i), "pointOnObject", {"side" + std::to_string(i) + "/p1", vertexCircle});
    for (int i = 1; i < n; ++i) g.con("equal" + std::to_string(i), "equal", {"side0", "side" + std::to_string(i)});
    if (!p.inscribed) {
        Constraint& t = g.con("tangent", "tangent", {"side0", "circle"});
        Branch b;
        b.kind = Branch::Kind::Side;
        b.side = 1;
        t.branch = b;
    }
    return g.out;
}

std::vector<GroupItem> starItems(const SketchData& s, const Group* old, const StarParams& p) {
    PrimitivePlacement at = p.start;
    if (old)
        if (auto cur = starPlacement(s, *old)) at = *cur;
    const int m = 2 * p.rays;
    auto rad = [&](int j) { return (j % 2 == 0 ? p.d1 : p.d2) / 2; };
    auto vx = [&](int j) { return at.x + rad(j % m) * std::cos(at.angle + PI * (j % m) / p.rays); };
    auto vy = [&](int j) { return at.y + rad(j % m) * std::sin(at.angle + PI * (j % m) / p.rays); };
    Gen g;
    g.point("center", at.x, at.y);
    for (int j = 0; j < m; ++j) {
        const std::string k = "edge" + std::to_string(j);
        g.point(k + "/p1", vx(j), vy(j));
        g.point(k + "/p2", vx(j + 1), vy(j + 1));
    }
    for (int j = 0; j < m; ++j) {
        const std::string k = "edge" + std::to_string(j);
        g.line(k, k + "/p1", k + "/p2");
    }
    g.circle("outer", "center", p.d1 / 2);
    g.point("innerCenter", at.x, at.y);
    g.circle("inner", "innerCenter", p.d2 / 2);
    g.con("innerCenterJoin", "coincident", {"innerCenter", "center"});
    for (int j = 0; j < m; ++j)
        g.con("join" + std::to_string(j), "coincident", {"edge" + std::to_string(j) + "/p2", "edge" + std::to_string((j + 1) % m) + "/p1"});
    for (int j = 0; j < m; ++j)
        g.con("onCircle" + std::to_string(j), "pointOnObject", {"edge" + std::to_string(j) + "/p1", j % 2 == 0 ? "outer" : "inner"});
    for (int j = 1; j < m; ++j) g.con("equal" + std::to_string(j), "equal", {"edge0", "edge" + std::to_string(j)});
    Constraint& d1 = g.con("d1", "diameter", {"outer"});
    d1.value = p.d1Text, d1.driving = true;
    Constraint& d2 = g.con("d2", "diameter", {"inner"});
    d2.value = p.d2Text, d2.driving = true;
    return g.out;
}

std::optional<PrimitivePlacement> slotPlacement(const SketchData& s, const Group& old, bool arc) {
    const Entity* c = memberEntity(s, old, "center");
    const Entity* axis = memberEntity(s, old, "axis");
    if (!c || !axis || (axis->type == EntityType::Arc) != arc) return std::nullopt;
    if (arc) {
        const Entity* a = s.findEntity(axis->start);
        if (!a) return std::nullopt;
        const double dx = a->x - c->x, dy = a->y - c->y;
        return PrimitivePlacement{c->x, c->y, std::hypot(dx, dy), std::atan2(dy, dx)};
    }
    const Entity* a = s.findEntity(axis->p1);
    const Entity* b = s.findEntity(axis->p2);
    if (!a || !b) return std::nullopt;
    return PrimitivePlacement{c->x, c->y, 0, std::atan2(b->y - a->y, b->x - a->x)};
}

std::string slotFits(bool arc, double width, double length, double radius) {
    if (!arc) return {};
    if (!(radius > width / 2)) return "width";
    const double phi = length / radius;
    if (!(phi < 2 * PI) || (phi > PI && !(2 * radius * std::sin(phi / 2) > width))) return "length";
    return {};
}

std::vector<GroupItem> slotItems(const SketchData& s, const Group* old, const SlotParams& p) {
    PrimitivePlacement at = p.start;
    at.size = p.radius;
    if (old)
        if (auto cur = slotPlacement(s, *old, p.arc)) at = *cur;
    const double r = p.width / 2;
    Gen g;
    auto dims = [&](const char* lengthType) {
        Constraint& w = g.con("width", "diameter", {"cap1"});
        w.value = p.widthText, w.driving = true;
        Constraint& l = g.con("length", lengthType, {"axis"});
        l.value = p.lengthText, l.driving = true;
    };
    auto side = [](Constraint& c, int sd) {
        Branch b;
        b.kind = Branch::Kind::Side;
        b.side = sd;
        c.branch = b;
    };
    auto contact = [](Constraint& c, const char* kind) {
        Branch b;
        b.kind = Branch::Kind::Contact;
        b.contact = kind;
        c.branch = b;
    };
    if (!p.arc) {
        const double ux = std::cos(at.angle), uy = std::sin(at.angle), nx = -uy, ny = ux, h = p.length / 2;
        const double c1x = at.x - h * ux, c1y = at.y - h * uy, c2x = at.x + h * ux, c2y = at.y + h * uy;
        g.point("axis/p1", c1x, c1y);
        g.point("axis/p2", c2x, c2y);
        g.line("axis", "axis/p1", "axis/p2", true);
        g.point("center", at.x, at.y);
        g.point("cap1/c", c1x, c1y);
        g.point("cap1/s", c1x + r * nx, c1y + r * ny);
        g.point("cap1/e", c1x - r * nx, c1y - r * ny);
        g.arc("cap1", "cap1/c", "cap1/s", "cap1/e");
        g.point("cap2/c", c2x, c2y);
        g.point("cap2/s", c2x - r * nx, c2y - r * ny);
        g.point("cap2/e", c2x + r * nx, c2y + r * ny);
        g.arc("cap2", "cap2/c", "cap2/s", "cap2/e");
        g.point("side1/p1", c1x - r * nx, c1y - r * ny);
        g.point("side1/p2", c2x - r * nx, c2y - r * ny);
        g.line("side1", "side1/p1", "side1/p2");
        g.point("side2/p1", c2x + r * nx, c2y + r * ny);
        g.point("side2/p2", c1x + r * nx, c1y + r * ny);
        g.line("side2", "side2/p1", "side2/p2");
        g.con("mid", "midpoint", {"center", "axis"});
        g.con("cap1Center", "coincident", {"cap1/c", "axis/p1"});
        g.con("cap2Center", "coincident", {"cap2/c", "axis/p2"});
        g.con("join1", "coincident", {"cap1/e", "side1/p1"});
        g.con("join2", "coincident", {"side1/p2", "cap2/s"});
        g.con("join3", "coincident", {"cap2/e", "side2/p1"});
        g.con("join4", "coincident", {"side2/p2", "cap1/s"});
        side(g.con("tan1", "tangent", {"side1", "cap1"}), 1);
        side(g.con("tan2", "tangent", {"side1", "cap2"}), 1);
        side(g.con("tan3", "tangent", {"side2", "cap2"}), 1);
        side(g.con("tan4", "tangent", {"side2", "cap1"}), 1);
        g.con("equal", "equal", {"cap1", "cap2"});
        dims("length");
        return g.out;
    }
    const double R = at.size, phi = p.length / R, a0 = at.angle, a1 = a0 + phi;
    auto px = [&](double rad, double ang) { return at.x + rad * std::cos(ang); };
    auto py = [&](double rad, double ang) { return at.y + rad * std::sin(ang); };
    g.point("center", at.x, at.y);
    g.point("axis/s", px(R, a0), py(R, a0));
    g.point("axis/e", px(R, a1), py(R, a1));
    g.arc("axis", "center", "axis/s", "axis/e", true);
    g.point("outer/c", at.x, at.y);
    g.point("outer/s", px(R + r, a0), py(R + r, a0));
    g.point("outer/e", px(R + r, a1), py(R + r, a1));
    g.arc("outer", "outer/c", "outer/s", "outer/e");
    g.point("inner/c", at.x, at.y);
    g.point("inner/s", px(R - r, a0), py(R - r, a0));
    g.point("inner/e", px(R - r, a1), py(R - r, a1));
    g.arc("inner", "inner/c", "inner/s", "inner/e");
    g.point("cap1/c", px(R, a0), py(R, a0));
    g.point("cap1/s", px(R - r, a0), py(R - r, a0));
    g.point("cap1/e", px(R + r, a0), py(R + r, a0));
    g.arc("cap1", "cap1/c", "cap1/s", "cap1/e");
    g.point("cap2/c", px(R, a1), py(R, a1));
    g.point("cap2/s", px(R + r, a1), py(R + r, a1));
    g.point("cap2/e", px(R - r, a1), py(R - r, a1));
    g.arc("cap2", "cap2/c", "cap2/s", "cap2/e");
    g.point("rib1/p1", px(R - r, a0), py(R - r, a0));
    g.point("rib1/p2", px(R + r, a0), py(R + r, a0));
    g.line("rib1", "rib1/p1", "rib1/p2", true);
    g.point("rib2/p1", px(R + r, a1), py(R + r, a1));
    g.point("rib2/p2", px(R - r, a1), py(R - r, a1));
    g.line("rib2", "rib2/p1", "rib2/p2", true);
    g.con("outerCenter", "coincident", {"outer/c", "center"});
    g.con("cap1Center", "coincident", {"cap1/c", "axis/s"});
    g.con("cap2Center", "coincident", {"cap2/c", "axis/e"});
    g.con("join1", "coincident", {"cap1/s", "inner/s"});
    g.con("join2", "coincident", {"cap1/e", "outer/s"});
    g.con("join3", "coincident", {"cap2/s", "outer/e"});
    g.con("join4", "coincident", {"cap2/e", "inner/e"});
    g.con("rib1a", "coincident", {"rib1/p1", "cap1/s"});
    g.con("rib1b", "coincident", {"rib1/p2", "cap1/e"});
    g.con("rib2a", "coincident", {"rib2/p1", "cap2/s"});
    g.con("rib2b", "coincident", {"rib2/p2", "cap2/e"});
    g.con("half1", "pointOnObject", {"cap1/c", "rib1"});
    g.con("half2", "pointOnObject", {"cap2/c", "rib2"});
    contact(g.con("tan1", "tangent", {"outer", "cap1"}), "Internal1");
    contact(g.con("tan2", "tangent", {"outer", "cap2"}), "Internal1");
    contact(g.con("tan3", "tangent", {"inner", "cap1"}), "External");
    dims("arcLength");
    return g.out;
}

}
