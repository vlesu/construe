// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/view_parts.h"
#include "doc/model.h"
#include "drive/curve.h"
#include "base_geom/constants.h"

#include <cmath>
#include <set>
#include <sstream>

namespace construe::drawing::detail {

namespace {

Point2 project(const Frame& f, const Point3& p) { return {p.dot(f.r), p.dot(f.u)}; }

Primitive polyline(std::vector<Point2> pts, LineType lt, Weight w, const std::string& role, bool closed = false) {
    Primitive p;
    p.kind = PrimitiveKind::Polyline;
    p.points = std::move(pts);
    p.closed = closed;
    p.lineType = lt;
    p.weight = w;
    p.role = role;
    return p;
}

enum class DriveMark { None, VBelt, Flat, Teeth, Plate };

DriveMark driveMark(const regen::DriveEntry& de) {
    auto starts = [&](const char* p) { return de.standard.rfind(p, 0) == 0; };
    if (de.kind == "chain") return starts("ПЗ") ? DriveMark::Teeth : starts("М") || starts("G") ? DriveMark::Plate : DriveMark::None;
    if (de.kind != "belt") return DriveMark::None;
    if (!de.section.empty()) return DriveMark::VBelt;
    return de.pitch > 0 ? DriveMark::Teeth : DriveMark::Flat;
}

void appendMark(DriveMark mark, const Point2& m, const Point2& d, const Point2& nrm, const std::string& r, std::vector<Primitive>& out) {
    const double h = KINEMATIC_MARK_MM;
    const Point2 base = m + 0.5 * h * nrm;
    switch (mark) {
    case DriveMark::VBelt:
        out.push_back(polyline({base, base + h * nrm + 0.5 * h * d, base + h * nrm - 0.5 * h * d}, LineType::Solid, Weight::Thin, r, true));
        break;
    case DriveMark::Flat:
        out.push_back(makeLine(base - 0.5 * h * d, base + 0.5 * h * d, LineType::Solid, Weight::Thin, r));
        break;
    case DriveMark::Teeth: {
        std::vector<Point2> zig;
        for (int i = 0; i <= 6; ++i) zig.push_back(base + (i - 3) * (h / 4) * d + (i % 2 ? h : 0) * nrm);
        out.push_back(polyline(std::move(zig), LineType::Solid, Weight::Thin, r));
        break;
    }
    case DriveMark::Plate:
        for (const double t : {-0.25, 0.25}) {
            out.push_back(makeLine(base + t * h * d, base + t * h * d + h * nrm, LineType::Solid, Weight::Thin, r));
            out.push_back(makeLine(base + (0.5 + t) * h * nrm - 0.5 * h * d, base + (0.5 + t) * h * nrm + 0.5 * h * d, LineType::Solid, Weight::Thin, r));
        }
        break;
    case DriveMark::None:
        break;
    }
}

const doc::LibraryPart* libraryCopy(const doc::Document& d, const std::string& file) {
    return doc::isLibraryRef(file) ? d.libraryPart(doc::libraryRefId(file)) : nullptr;
}

std::string numberText(double v) {
    std::ostringstream o;
    o << std::round(v * 10) / 10;
    return o.str();
}

}

void appendDrives(const std::map<std::string, regen::DriveEntry>& drives, const Frame& f, const ToSheet& toSheet, double scale,
                  bool scheme, const std::string& role, std::vector<Primitive>& out) {
    for (const auto& [id, de] : drives) {
        const Plane& pl = de.plane;
        auto sheet = [&](const Point2& q) { return toSheet(project(f, pl.toWorld(q))); };
        const bool chain = de.kind == "chain", rope = de.kind == "rope";
        const std::string r = role + ":" + id;
        if (!scheme) {
            std::vector<Point2> pts;
            for (const auto& s : de.path) {
                const int n = s.kind == drive::Seg::Kind::Arc ? DRIVE_ARC_STEPS : 1;
                for (int i = 0; i < n; ++i) pts.push_back(sheet(drive::segPoint(s, double(i) / n)));
            }
            if (rope && !de.path.empty()) pts.push_back(sheet(drive::segPoint(de.path.back(), 1)));
            if (pts.size() >= 2)
                out.push_back(polyline(std::move(pts), chain || rope ? LineType::DashDot : LineType::Solid, Weight::Thin, r, !rope));
            continue;
        }
        const double side = std::abs(pl.normal.normalized().dot(f.n));
        const bool faceOn = 1 - side <= AXIS_PARALLEL_TOL, edgeOn = side <= AXIS_PARALLEL_TOL;
        for (const auto& w : de.wheels) {
            if (!(w.radius > 0)) continue;
            const Point2 c(w.center.x(), w.center.y());
            if (faceOn) {
                std::vector<Point2> circle;
                for (int i = 0; i < DRIVE_ARC_STEPS; ++i) {
                    const double a = 2 * PI * i / DRIVE_ARC_STEPS;
                    circle.push_back(sheet(c + w.radius * Point2(std::cos(a), std::sin(a))));
                }
                out.push_back(polyline(std::move(circle), chain ? LineType::DashDot : LineType::Solid, chain ? Weight::Thin : Weight::Thick, r, true));
                const double e = w.radius + CENTERLINE_OVERSHOOT_MM / scale;
                out.push_back(makeLine(sheet(c - Point2(e, 0)), sheet(c + Point2(e, 0)), LineType::Solid, Weight::Thin, r));
                out.push_back(makeLine(sheet(c - Point2(0, e)), sheet(c + Point2(0, e)), LineType::Solid, Weight::Thin, r));
                continue;
            }
            if (!edgeOn) continue;
            const Point2 o = toSheet(project(f, pl.toWorld(c)));
            Vec3 ax = pl.normal.normalized();
            const Point2 a2 = project(f, pl.toWorld(c) + ax) - project(f, pl.toWorld(c));
            const Point2 along = a2.norm() > 0 ? Point2(a2 / a2.norm()) : Point2(1, 0);
            const Point2 across(-along.y(), along.x());
            const double R = w.radius * scale, hw = KINEMATIC_WHEEL_HALF;
            out.push_back(makeLine(o - (hw + KINEMATIC_SHAFT_MM) * along, o + (hw + KINEMATIC_SHAFT_MM) * along, LineType::Solid, Weight::Thick, r));
            if (chain)
                out.push_back(polyline({o + R * across, o + hw * along, o - R * across, o - hw * along}, LineType::Solid, Weight::Thick, r, true));
            else
                out.push_back(polyline({o + R * across - hw * along, o + R * across + hw * along, o - R * across + hw * along, o - R * across - hw * along},
                                       LineType::Solid, Weight::Thick, r, true));
        }
        if (!faceOn) continue;
        const DriveMark mark = driveMark(de);
        bool marked = false;
        for (const auto& s : de.path) {
            if (s.kind != drive::Seg::Kind::Line) continue;
            const Point2 a = sheet(s.a), b = sheet(s.b);
            out.push_back(makeLine(a, b, chain ? LineType::Dashed : LineType::Solid, Weight::Thick, r));
            if (mark != DriveMark::None && !marked && (b - a).norm() > 0) {
                marked = true;
                const Point2 m = (a + b) / 2, d = (b - a) / (b - a).norm();
                Point2 nrm(-d.y(), d.x());
                if (nrm.y() < 0) nrm = -nrm;
                appendMark(mark, m, d, nrm, r, out);
            }
        }
    }
}

void appendSchemeParts(const doc::Document& d, const regen::PartState& st, const Frame& f, const ToSheet& toSheet, double scale,
                       const std::string& role, std::vector<Primitive>& out) {
    std::map<std::string, Point2> anchors;
    auto top = [](const std::string& path) { return path.substr(0, path.find('/')); };
    auto anchor = [&](const std::string& path, const Point2& at) { anchors.emplace(top(path), at); };
    auto label = [&](const Point2& at, const std::string& text, const std::string& r) {
        out.push_back(makeText(at, text, KINEMATIC_TEXT_MM, "left bottom", r));
    };
    auto facing = [&](const Vec3& a) { return std::abs(a.normalized().dot(f.n)); };
    auto along = [&](const Point3& o, const Vec3& a) {
        const Point2 o2 = toSheet(project(f, o)), a2 = toSheet(project(f, o + a.normalized())) - o2;
        return a2.norm() > 0 ? Point2(a2 / a2.norm()) : Point2(1, 0);
    };
    for (const auto& [id, de] : st.drives) {
        const std::string r = role + ":" + id;
        for (const auto& w : de.wheels) {
            if (!(w.radius > 0)) continue;
            const Point3 c = de.plane.toWorld(Point2(w.center.x(), w.center.y()));
            const double side = facing(w.axis);
            const std::string text = w.teeth > 0 ? "z = " + std::to_string(w.teeth) : "Ø" + numberText(2 * w.radius);
            Point2 at;
            if (1 - side <= AXIS_PARALLEL_TOL) {
                at = toSheet(project(f, c)) + Point2(w.radius * scale + KINEMATIC_TEXT_GAP, KINEMATIC_TEXT_GAP);
            } else if (side <= AXIS_PARALLEL_TOL) {
                const Point2 u = along(c, w.axis), across(-u.y(), u.x());
                at = toSheet(project(f, c)) + (w.radius * scale + KINEMATIC_TEXT_GAP) * (across.y() < 0 ? -across : across) +
                     KINEMATIC_TEXT_GAP * u;
            } else {
                continue;
            }
            label(at, text, r);
            anchor(w.path, at + Point2(0, KINEMATIC_TEXT_MM + KINEMATIC_TEXT_GAP));
        }
    }
    for (const auto& p : st.assemblyParts) {
        if (!p.local) continue;
        const std::string r = role + ":" + p.path;
        for (const auto& g : p.local->gears) {
            if (g.form == "rack" || !(g.d > 0)) continue;
            const Vec3 a = p.world.applyDir(g.dir).normalized();
            const Point3 c = p.world.apply(g.origin + 0.5 * g.width * g.dir);
            const double side = facing(a), R = 0.5 * g.d * scale, hw = KINEMATIC_WHEEL_HALF;
            const Point2 o = toSheet(project(f, c));
            Point2 at;
            if (1 - side <= AXIS_PARALLEL_TOL) {
                std::vector<Point2> circle;
                for (int i = 0; i < DRIVE_ARC_STEPS; ++i) {
                    const double t = 2 * PI * i / DRIVE_ARC_STEPS;
                    circle.push_back(o + R * Point2(std::cos(t), std::sin(t)));
                }
                out.push_back(polyline(std::move(circle), LineType::DashDot, Weight::Thin, r, true));
                const double e = R + CENTERLINE_OVERSHOOT_MM;
                out.push_back(makeLine(o - Point2(e, 0), o + Point2(e, 0), LineType::Solid, Weight::Thin, r));
                out.push_back(makeLine(o - Point2(0, e), o + Point2(0, e), LineType::Solid, Weight::Thin, r));
                at = o + Point2(R + KINEMATIC_TEXT_GAP, KINEMATIC_TEXT_GAP);
            } else if (side <= AXIS_PARALLEL_TOL) {
                const Point2 u = along(c, a), across(-u.y(), u.x());
                out.push_back(makeLine(o - (hw + KINEMATIC_SHAFT_MM) * u, o + (hw + KINEMATIC_SHAFT_MM) * u, LineType::Solid, Weight::Thick, r));
                out.push_back(polyline({o + R * across - hw * u, o + R * across + hw * u, o - R * across + hw * u, o - R * across - hw * u},
                                       LineType::Solid, Weight::Thick, r, true));
                at = o + (R + KINEMATIC_TEXT_GAP) * (across.y() < 0 ? -across : across) + (hw + KINEMATIC_TEXT_GAP) * u;
            } else {
                continue;
            }
            if (g.teeth > 0) label(at, "z = " + std::to_string(g.teeth), r);
            anchor(p.path, at + Point2(0, KINEMATIC_TEXT_MM + KINEMATIC_TEXT_GAP));
        }
        const doc::LibraryPart* lp = libraryCopy(d, p.file);
        if (!lp) continue;
        const bool bearing = lp->package.size() > 8 && lp->package.compare(lp->package.size() - 8, 8, ".bearing") == 0;
        const bool coupling = !bearing && lp->title.rfind("Муфта", 0) == 0;
        if (!bearing && !coupling) continue;
        if (coupling && anchors.count(top(p.path))) continue;
        const Vec3 a = p.world.applyDir(Vec3::UnitY()).normalized();
        if (facing(a) > AXIS_PARALLEL_TOL) continue;
        const Point2 o = toSheet(project(f, p.world.t)), u = along(p.world.t, a), across(-u.y(), u.x());
        const double hw = KINEMATIC_WHEEL_HALF;
        if (bearing) {
            for (const double sgn : {-1.0, 1.0})
                out.push_back(makeLine(o + sgn * KINEMATIC_BEARING_GAP * across - hw * u, o + sgn * KINEMATIC_BEARING_GAP * across + hw * u,
                                       LineType::Solid, Weight::Thick, r));
        } else {
            for (const double sgn : {-1.0, 1.0}) {
                const Point2 c = o + sgn * 0.5 * KINEMATIC_COUPLING_GAP * u;
                out.push_back(makeLine(c - hw * across, c + hw * across, LineType::Solid, Weight::Thick, r));
                out.push_back(makeLine(c, c + sgn * KINEMATIC_SHAFT_MM * u, LineType::Solid, Weight::Thick, r));
            }
        }
        anchor(p.path, o + (hw + KINEMATIC_TEXT_GAP) * (across.y() < 0 ? -across : across));
    }
    std::vector<std::string> order;
    for (const auto& p : st.assemblyParts)
        if (std::find(order.begin(), order.end(), top(p.path)) == order.end()) order.push_back(top(p.path));
    for (const auto& [id, de] : st.drives)
        for (const auto& w : de.wheels)
            if (std::find(order.begin(), order.end(), top(w.path)) == order.end()) order.push_back(top(w.path));
    for (size_t i = 0; i < order.size(); ++i) {
        const auto it = anchors.find(order[i]);
        if (it != anchors.end()) label(it->second, std::to_string(i + 1), role + ":link:" + order[i]);
    }
}

}
