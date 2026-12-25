// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "sheet/sheet.h"

#include "base_geom/constants.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_exchange.h"
#include "kernel/kernel_measure.h"
#include "kernel/profile_build.h"
#include "kernel/kernel_fwd.h"

#include <algorithm>
#include <cmath>

namespace construe::sheet {

namespace {

Transform3 placement(const Form& f, double T) {
    const double c = std::cos(f.angle), s = std::sin(f.angle);
    Eigen::Matrix3d R;
    const Vec3 u(c, s, 0), v(-s, c, 0);
    R.col(0) = u;
    R.col(1) = f.up ? v : Vec3(-v);
    R.col(2) = f.up ? Vec3::UnitZ() : Vec3(-Vec3::UnitZ());
    Transform3 P = Transform3::Identity();
    P.linear() = R;
    P.translation() = Vec3(f.at.x(), f.at.y(), f.up ? 0 : T);
    return P;
}

double topDiameterOf(const FormTool& t, double T) {
    (void)T;
    return t.topDiameter >= 0 ? t.topDiameter : std::max(0.0, t.diameter - 2 * t.height);
}

kernel::Profile polygonProfile(const Transform3& W, const Vec3& origin, const Vec3& a, const Vec3& b, const std::vector<Point2>& pts) {
    Plane pl;
    pl.origin = W * origin;
    pl.x = W.linear() * a;
    pl.y = W.linear() * b;
    pl.normal = pl.x.cross(pl.y);
    std::vector<Point3> world;
    world.reserve(pts.size());
    for (const Point2& q : pts) world.push_back(W * (origin + q.x() * a + q.y() * b));
    return kernel::polygonProfile(pl, world, 1, true);
}

std::vector<int> facesOf(const kernel::OpResult& r, const std::vector<std::string>& segments) {
    std::vector<int> out;
    for (size_t i = 0; i < r.history.faceOrigins.size(); ++i)
        for (const auto& o : r.history.faceOrigins[i])
            if (o.kind == kernel::Origin::Kind::Profile && o.role == kernel::ProfileRole::Side &&
                std::find(segments.begin(), segments.end(), o.segment) != segments.end())
                out.push_back(int(i));
    return out;
}

kernel::Curve2 lineCurve(const Point2& a, const Point2& b) {
    kernel::Curve2 c;
    c.kind = kernel::Curve2::Kind::Line;
    c.p1 = a, c.p2 = b;
    return c;
}

}

const char* formKindName(FormTool::Kind k) {
    switch (k) {
        case FormTool::Kind::Dimple: return "dimple";
        case FormTool::Kind::FlangedHole: return "flangedHole";
        case FormTool::Kind::Bead: return "bead";
        case FormTool::Kind::Louver: return "louver";
        case FormTool::Kind::Custom: return "custom";
    }
    return "custom";
}

Result<FormBody> formBody(const kernel::Kernel& k, const Form& f, double T, const Transform3& F) {
    const Transform3 W = F * placement(f, T);
    const FormTool& t = f.tool;
    const double H = t.height + T;
    const Vec3 U = Vec3::UnitX(), V = Vec3::UnitY(), N = Vec3::UnitZ();
    FormBody out;
    auto revolve = [&](const std::vector<Point2>& halfProfile) -> Result<kernel::OpResult> {
        const kernel::Profile p = polygonProfile(W, Vec3::Zero(), U, N, halfProfile);
        return kernel::build(k).revolve(p, kernel::Axis{W * Vec3::Zero(), W.linear() * N}, kernel::RevolveExtent{kernel::RevolveExtent::Kind::Full, 0});
    };
    auto extrudeAlongU = [&](const std::vector<Point2>& section) -> Result<kernel::OpResult> {
        const kernel::Profile p = polygonProfile(W, Vec3(-t.length / 2, 0, 0), V, N, section);
        kernel::Extent e;
        e.kind = kernel::Extent::Kind::Blind;
        e.depth = t.length;
        return kernel::build(k).extrude(p, e, false);
    };
    switch (t.kind) {
        case FormTool::Kind::Dimple: {
            const double R0 = t.diameter / 2, R1 = topDiameterOf(t, T) / 2;
            std::vector<Point2> poly = {{0, 0}, {R0, 0}, {R1, H}};
            if (R1 > 1e-9) poly.push_back({0, H});
            auto r = revolve(poly);
            if (!r) return r.error();
            out.body = r->shape;
            out.remove = facesOf(*r, {"s1"});
            break;
        }
        case FormTool::Kind::FlangedHole: {
            const double a = t.diameter / 2;
            auto r = revolve({{a, 0}, {a + T, 0}, {a + T, H}, {a, H}});
            if (!r) return r.error();
            out.body = r->shape;
            out.shell = false;
            break;
        }
        case FormTool::Kind::Bead: {
            const double w = t.width / 2;
            auto r = extrudeAlongU({{-w, 0}, {w, 0}, {w - H, H}, {-w + H, H}});
            if (!r) return r.error();
            out.body = r->shape;
            out.remove = facesOf(*r, {"s1"});
            break;
        }
        case FormTool::Kind::Louver: {
            const double w = t.width / 2;
            auto r = extrudeAlongU({{-w, 0}, {w, 0}, {w, H}});
            if (!r) return r.error();
            out.body = r->shape;
            out.remove = facesOf(*r, {"s1", "s2"});
            break;
        }
        case FormTool::Kind::Custom: {
            auto s = kernel::exchange(k).shapeFromBrep(t.brep);
            if (!s) return s.error();
            kernel::Motion mo;
            for (int r = 0; r < 3; ++r)
                for (int q = 0; q < 3; ++q) mo.r[size_t(r * 3 + q)] = W.linear()(r, q);
            mo.t = W.translation();
            auto moved = kernel::build(k).transform(*s, mo);
            if (!moved) return moved.error();
            out.body = moved->shape;
            out.remove.push_back(t.base - 1);
            for (int o : t.open) out.remove.push_back(o - 1);
            break;
        }
    }
    return out;
}

Result<std::vector<kernel::Curve2>> formFootprint(const kernel::Kernel& k, const Form& f, double T) {
    const FormTool& t = f.tool;
    const Transform3 P = placement(f, T);
    auto at = [&](double u, double v) {
        const Vec3 q = P * Vec3(u, v, 0);
        return Point2(q.x(), q.y());
    };
    std::vector<kernel::Curve2> out;
    auto rect = [&](double u0, double u1, double v0, double v1) {
        const Point2 a = at(u0, v0), b = at(u1, v0), c = at(u1, v1), d = at(u0, v1);
        out = {lineCurve(a, b), lineCurve(b, c), lineCurve(c, d), lineCurve(d, a)};
    };
    switch (t.kind) {
        case FormTool::Kind::Dimple:
        case FormTool::Kind::FlangedHole: {
            kernel::Curve2 c;
            c.kind = kernel::Curve2::Kind::Circle;
            c.center = f.at;
            c.radius = t.kind == FormTool::Kind::Dimple ? t.diameter / 2 : t.diameter / 2 + T;
            out.push_back(c);
            break;
        }
        case FormTool::Kind::Bead:
        case FormTool::Kind::Louver:
            rect(-t.length / 2, t.length / 2, -t.width / 2, t.width / 2);
            break;
        case FormTool::Kind::Custom: {
            auto s = kernel::exchange(k).shapeFromBrep(t.brep);
            if (!s) return s.error();
            const BBox3 b = kernel::measure(k).bbox(*s);
            rect(b.min().x(), b.max().x(), b.min().y(), b.max().y());
            break;
        }
    }
    return out;
}

Status addForm(const kernel::Kernel& k, Model& m, const Form& f, const std::string& pointId, const std::string& holeLabel,
               std::vector<Error>& warnings) {
    const double T = m.params.thickness;
    auto fp = formFootprint(k, f, T);
    if (!fp) return fp.error();
    std::vector<Point2> samples;
    double rho = 0;
    for (const auto& c : *fp) {
        if (c.kind == kernel::Curve2::Kind::Circle) {
            for (int i = 0; i < 16; ++i) {
                const double a = 2 * PI * i / 16;
                samples.push_back(c.center + c.radius * Vec2(std::cos(a), std::sin(a)));
            }
            rho = std::max(rho, c.radius);
        } else {
            samples.push_back(c.p1);
        }
    }
    for (const auto& q : samples) rho = std::max(rho, (q - f.at).norm());
    const Piece& wall = m.pieces.at(size_t(f.wall));
    for (const auto& q : samples)
        if (!insidePiece(wall, q, SHEET_MATCH_TOL)) return Error("SHEET_FORM_EDGE").with("name", pointId);
    for (const auto& z : m.pieces) {
        if (z.kind != Piece::Kind::Bend) continue;
        const Vec2 d = f.at - z.origin;
        const double w = d.dot(z.axis), s = d.dot(z.out);
        const double dw = std::max({z.w0 - w, 0.0, w - z.w1}), ds = std::max({0.0 - s, 0.0, s - z.ba});
        if (std::hypot(dw, ds) < rho + T) {
            warnings.push_back(Error("SHEET_FORM_NEAR_BEND").with("name", pointId).with("id", z.feature));
            break;
        }
    }
    if (f.tool.kind == FormTool::Kind::FlangedHole) {
        Region r;
        Seg s;
        s.kind = Seg::Kind::Circle;
        s.c = f.at;
        s.r = f.tool.diameter / 2;
        s.label = holeLabel;
        r.outer.push_back(s);
        addCut(m, std::move(r), f.feature, f.wall);
    }
    m.forms.push_back(f);
    return okStatus();
}

}
