// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/kinematic_pairs.h"

#include "drawing_views/primitive_builders.h"
#include "base_geom/constants.h"
#include "regen/assembly_model.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

namespace construe::drawing {

namespace {

constexpr double IN_PLANE = 0.2;

Primitive circle(const Point2& c, double radius, Weight w, const std::string& role, bool filled = false) {
    Primitive p;
    p.kind = filled ? PrimitiveKind::Polyline : PrimitiveKind::Circle;
    p.center = c, p.radius = radius, p.weight = w, p.lineType = LineType::Solid, p.role = role;
    if (filled) {
        for (int i = 0; i < 24; ++i) p.points.push_back(c + radius * Point2(std::cos(2 * PI * i / 24), std::sin(2 * PI * i / 24)));
        p.closed = true, p.filled = true;
    }
    return p;
}

Primitive arc(const Point2& c, double radius, double a0, double a1, const std::string& role) {
    Primitive p;
    p.kind = PrimitiveKind::Arc;
    p.center = c, p.radius = radius, p.start = a0, p.end = a1, p.weight = Weight::Thin, p.lineType = LineType::Solid, p.role = role;
    return p;
}

Primitive polygon(const std::vector<Point2>& pts, Weight w, const std::string& role) {
    Primitive p;
    p.kind = PrimitiveKind::Polyline;
    p.points = pts, p.closed = true, p.weight = w, p.lineType = LineType::Solid, p.role = role;
    return p;
}

void arrowHead(const Point2& tip, const Point2& d, const std::string& role, std::vector<Primitive>& out) {
    const Point2 n(-d.y(), d.x());
    Primitive p = polygon({tip, tip - 2.5 * d + 0.8 * n, tip - 2.5 * d - 0.8 * n}, Weight::Thin, role);
    p.filled = true;
    out.push_back(p);
}

}

void appendKinematicPairs(const regen::AssemblyState& a, const std::vector<KinematicDrive>& drives, const Vec3& r, const Vec3& u,
                          const std::function<Point2(const Point2&)>& toSheet, const std::string& prefix, std::vector<Primitive>& out) {
    const std::string role = prefix + "scheme", textRole = prefix + "schemeText";
    const Vec3 n = r.cross(u);
    auto at = [&](const Point3& P) { return toSheet(Point2(P.dot(r), P.dot(u))); };
    auto sheetDir = [&](const Vec3& v) {
        const Point2 d = at(Point3(v)) - at(Point3::Zero());
        return d.norm() < 1e-9 ? Point2(0, 0) : Point2(d.normalized());
    };
    auto endOn = [&](const Vec3& v) { return std::abs(v.normalized().dot(n)) > 1 - IN_PLANE; };
    const double s = KINEMATIC_PAIR_MM;
    auto line = [&](const Point2& p, const Point2& q, Weight w = Weight::Thick) { out.push_back(makeLine(p, q, LineType::Solid, w, role)); };
    std::map<std::string, int> number;
    std::map<std::string, bool> fixed;
    int next = 1;
    for (const auto& e : a.instances)
        if (e.depth == 0 && !e.suppressed) {
            fixed[e.path] = e.fixed;
            if (!e.fixed) number[e.path] = next++;
        }
    auto isGround = [&](const std::string& link) { return link.empty() || fixed[link]; };
    std::map<std::string, std::vector<Point2>> joints;
    std::vector<std::string> linkOrder;
    for (const auto& kp : a.kinematicPairs) {
        const Point2 P = at(kp.point[0]);
        for (int i = 0; i < 2; ++i) {
            const std::string& l = kp.link[size_t(i)];
            if (isGround(l)) continue;
            if (!joints.count(l)) linkOrder.push_back(l);
            joints[l].push_back(at(kp.point[size_t(i)]));
        }
        if (isGround(kp.link[0]) || isGround(kp.link[1])) {
            const Point2 g = P - Point2(0, 2 * s);
            line(g - Point2(KINEMATIC_GROUND_MM / 2, 0), g + Point2(KINEMATIC_GROUND_MM / 2, 0));
            for (int h = 0; h < 4; ++h) {
                const Point2 q = g + Point2(-KINEMATIC_GROUND_MM / 2 + (h + 0.5) * KINEMATIC_GROUND_MM / 4, 0);
                line(q, q + Point2(-1.5, -1.5), Weight::Thin);
            }
            line(P, g, Weight::Thick);
        }
        const Point2 d0 = sheetDir(kp.dir[0]);
        const Point2 dn = d0.norm() > 0 ? d0 : Point2(1, 0), nn(-dn.y(), dn.x());
        const std::string k = kp.type == "joint" ? kp.kind : kp.type;
        if (k == "revolute") {
            if (endOn(kp.dir[0])) {
                out.push_back(circle(P, s / 2, Weight::Thick, role));
            } else {
                line(P - KINEMATIC_GUIDE_MM / 2 * dn, P + KINEMATIC_GUIDE_MM / 2 * dn);
                for (double t : {-1.0, 1.0}) line(P + t * s * dn - s * nn, P + t * s * dn + s * nn, Weight::Thin);
            }
        } else if (k == "slider" || k == "slot") {
            line(P - KINEMATIC_GUIDE_MM / 2 * dn, P + KINEMATIC_GUIDE_MM / 2 * dn);
            if (k == "slider")
                out.push_back(polygon({P - s * dn - s / 2 * nn, P + s * dn - s / 2 * nn, P + s * dn + s / 2 * nn, P - s * dn + s / 2 * nn}, Weight::Thick, role));
            else
                out.push_back(circle(P, s / 2, Weight::Thick, role));
        } else if (k == "cylindrical") {
            line(P - KINEMATIC_GUIDE_MM / 2 * dn, P + KINEMATIC_GUIDE_MM / 2 * dn);
            out.push_back(polygon({P - 1.5 * s * dn - s * nn, P + 1.5 * s * dn - s * nn, P + 1.5 * s * dn + s * nn, P - 1.5 * s * dn + s * nn}, Weight::Thick, role));
        } else if (k == "planar") {
            const Point2 t = endOn(kp.dir[0]) ? Point2(1, 0) : Point2(nn);
            const Point2 off = Point2(-t.y(), t.x()) * (s / 2);
            line(P + off - KINEMATIC_GROUND_MM / 2 * t, P + off + KINEMATIC_GROUND_MM / 2 * t);
            line(P - off - KINEMATIC_GROUND_MM / 2 * t, P - off + KINEMATIC_GROUND_MM / 2 * t);
        } else if (k == "ball") {
            out.push_back(circle(P, s, Weight::Thick, role));
            out.push_back(circle(P, s / 3, Weight::Thick, role, true));
        } else if (k == "universal") {
            out.push_back(circle(P, s, Weight::Thick, role));
            line(P - s * Point2(1, 0), P + s * Point2(1, 0), Weight::Thin);
            line(P - s * Point2(0, 1), P + s * Point2(0, 1), Weight::Thin);
        } else if (k == "gear") {
            for (int i = 0; i < 2; ++i) {
                const Point2 Pi = at(kp.point[size_t(i)]);
                const Point2 di = sheetDir(kp.dir[size_t(i)]);
                const double ri = std::max(s, (at(kp.point[size_t(i)] + kp.radius[size_t(i)] * (endOn(kp.dir[size_t(i)]) ? Vec3(r) : Vec3(n.cross(kp.dir[size_t(i)]).normalized()))) - Pi).norm());
                const std::string& form = kp.form[size_t(i)];
                if (form == "rack") {
                    const Point2 dd = di.norm() > 0 ? di : Point2(1, 0);
                    line(Pi - KINEMATIC_GUIDE_MM * dd, Pi + KINEMATIC_GUIDE_MM * dd);
                    for (int h = -2; h <= 2; ++h) line(Pi + h * s * dd, Pi + h * s * dd + s / 2 * Point2(-dd.y(), dd.x()), Weight::Thin);
                } else if (form == "worm" && !endOn(kp.dir[size_t(i)])) {
                    const Point2 dd = di.norm() > 0 ? di : Point2(1, 0), nd(-dd.y(), dd.x());
                    out.push_back(polygon({Pi - 2 * s * dd - ri * nd, Pi + 2 * s * dd - ri * nd, Pi + 2 * s * dd + ri * nd, Pi - 2 * s * dd + ri * nd}, Weight::Thick, role));
                    line(Pi - KINEMATIC_GUIDE_MM * dd, Pi + KINEMATIC_GUIDE_MM * dd);
                } else if (endOn(kp.dir[size_t(i)])) {
                    out.push_back(circle(Pi, ri, Weight::Thick, role));
                    out.push_back(circle(Pi, 0.5, Weight::Thick, role, true));
                } else {
                    const Point2 dd = di.norm() > 0 ? di : Point2(1, 0), nd(-dd.y(), dd.x());
                    line(Pi - ri * nd, Pi + ri * nd);
                    line(Pi - KINEMATIC_GUIDE_MM / 2 * dd, Pi + KINEMATIC_GUIDE_MM / 2 * dd, Weight::Thin);
                    if (form == "bevel") line(Pi + ri * nd, Pi + ri * nd + s * dd, Weight::Thick);
                }
                if (kp.teeth[size_t(i)] > 0)
                    out.push_back(makeText(Pi + Point2(ri + 1, ri + 1) / std::sqrt(2.0),
                                           (form == "worm" ? "z1=" : "z=") + std::to_string(kp.teeth[size_t(i)]), KINEMATIC_LABEL_MM, "left bottom", textRole));
            }
        } else if (k == "screw") {
            line(P - KINEMATIC_GUIDE_MM / 2 * dn, P + KINEMATIC_GUIDE_MM / 2 * dn);
            out.push_back(polygon({P - s * dn - s * nn, P + s * dn - s * nn, P + s * dn + s * nn, P - s * dn + s * nn}, Weight::Thick, role));
            line(P - s * dn - s * nn, P + s * dn + s * nn, Weight::Thin);
        } else if (k == "cam") {
            const Point2 Q = at(kp.point[1]);
            out.push_back(circle(P, std::max(s, (Q - P).norm() * 0.6), Weight::Thick, role));
            const Point2 dq = (Q - P).norm() > 0 ? Point2((Q - P).normalized()) : Point2(0, 1);
            line(Q, Q + KINEMATIC_GUIDE_MM / 2 * dq);
        }
        const auto dr = std::find_if(drives.begin(), drives.end(), [&](const KinematicDrive& x) { return x.mate == kp.mate; });
        if (dr != drives.end()) {
            if (dr->rotation) {
                const double R = 2 * s;
                out.push_back(arc(P, R, PI / 6, 3 * PI / 2, role));
                const Point2 tip = P + R * Point2(std::cos(3 * PI / 2), std::sin(3 * PI / 2));
                arrowHead(tip, Point2(1, 0), role, out);
            } else {
                const Point2 a0 = P + 2 * s * nn, a1 = a0 + KINEMATIC_ARROW_MM * dn;
                out.push_back(makeLine(a0, a1, LineType::Solid, Weight::Thin, role));
                arrowHead(a1, dn, role, out);
            }
        }
    }
    for (const auto& l : linkOrder) {
        const auto& pts = joints[l];
        for (size_t i = 1; i < pts.size(); ++i)
            if ((pts[i] - pts[i - 1]).norm() > 1e-6) line(pts[i - 1], pts[i]);
        const Point2 mid = pts.size() > 1 ? Point2((pts[0] + pts[1]) / 2) : pts[0];
        out.push_back(makeText(mid + Point2(1.5, 1.5), std::to_string(number[l]), KINEMATIC_LABEL_MM, "left bottom", textRole));
    }
}

}
