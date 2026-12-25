// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/section_ribs.h"
#include "doc/model.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"
#include "regen/assembly_model.h"

#include <algorithm>
#include <cctype>
#include <cmath>

#include <Eigen/Geometry>
#include <set>
#include <string>

namespace construe::drawing::detail {

namespace {

bool madeBy(const std::string& base, const std::string& id) {
    for (size_t at = base.find(id + "."); at != std::string::npos; at = base.find(id + ".", at + 1)) {
        const bool start = at == 0 || !std::isalnum(static_cast<unsigned char>(base[at - 1]));
        if (start) return true;
    }
    return false;
}

std::vector<Point3> faceOutline(const kernel::Kernel& k, const kernel::Shape& s, int face) {
    std::vector<std::vector<Point3>> parts;
    for (const int e : kernel::topology(k).faceEdges(s, face)) {
        kernel::CurveSet q;
        q.edge = e;
        auto r = kernel::geometry(k).curvePoints(s, q, RIB_OUTLINE_CHORD);
        if (!r) return {};
        for (auto& pl : *r)
            if (pl.size() >= 2) parts.push_back(std::move(pl));
    }
    if (parts.empty()) return {};
    std::vector<Point3> loop = parts.front();
    std::vector<bool> used(parts.size(), false);
    used[0] = true;
    for (bool grew = true; grew;) {
        grew = false;
        for (size_t i = 0; i < parts.size(); ++i) {
            if (used[i]) continue;
            const auto& p = parts[i];
            if ((p.front() - loop.back()).norm() <= RIB_CHAIN_TOL) {
                loop.insert(loop.end(), p.begin() + 1, p.end());
            } else if ((p.back() - loop.back()).norm() <= RIB_CHAIN_TOL) {
                loop.insert(loop.end(), p.rbegin() + 1, p.rend());
            } else {
                continue;
            }
            used[i] = grew = true;
        }
    }
    if ((loop.front() - loop.back()).norm() > RIB_CHAIN_TOL) return {};
    loop.pop_back();
    return loop.size() >= 3 ? loop : std::vector<Point3>{};
}

double signedArea(const std::vector<Point2>& l) {
    double a = 0;
    for (size_t i = 0; i < l.size(); ++i) a += l[i].x() * l[(i + 1) % l.size()].y() - l[(i + 1) % l.size()].x() * l[i].y();
    return a / 2;
}

bool inside(const std::vector<std::vector<Point2>>& loops, const Point2& q) {
    bool in = false;
    for (const auto& l : loops)
        for (size_t j = 0, i = l.size() - 1; j < l.size(); i = j++)
            if ((l[j].y() > q.y()) != (l[i].y() > q.y()) && q.x() < (l[i].x() - l[j].x()) * (q.y() - l[j].y()) / (l[i].y() - l[j].y()) + l[j].x())
                in = !in;
    return in;
}

}

std::vector<CutPlane> sectionPlanes(const Cut& c, const Point3& C) {
    if (c.broken && c.path.size() == 3) {
        const auto& pf = c.parent;
        auto world = [&](const Point2& q) { return Point3(q.x() * pf.r + q.y() * pf.u + C.dot(pf.n) * pf.n); };
        auto dir = [&](const Point2& q) { return Vec3((q.x() * pf.r + q.y() * pf.u).normalized()); };
        const Point3 W = world(c.path[1]);
        const Vec3 D = dir(c.d), D1 = dir(c.d1);
        CutPlane first{W, dir(c.s), D, -1e300, W.dot(D), std::nullopt};
        CutPlane second{W, dir(c.s1), D1, W.dot(D1), 1e300, std::nullopt};
        const double phi = std::atan2(c.d1.x() * c.d.y() - c.d1.y() * c.d.x(), c.d1.dot(c.d));
        const Eigen::Matrix3d R = Eigen::AngleAxisd(phi, pf.n).toRotationMatrix();
        kernel::Motion m;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) m.r[size_t(3 * i + j)] = R(i, j);
        m.t = W - R * W;
        second.turn = m;
        return {first, second};
    }
    if (c.broken) return {};
    if (c.path.size() < 3) return {CutPlane{c.origin, c.normal.normalized(), Vec3::Zero(), -1e300, 1e300, std::nullopt}};
    const auto& pf = c.parent;
    auto world = [&](const Point2& q) { return Point3(q.x() * pf.r + q.y() * pf.u + C.dot(pf.n) * pf.n); };
    const Vec3 N = (c.s.x() * pf.r + c.s.y() * pf.u).normalized(), D = (c.d.x() * pf.r + c.d.y() * pf.u).normalized();
    std::vector<CutPlane> out;
    for (size_t i = 0; i + 1 < c.path.size(); ++i) {
        const Point2 e = c.path[i + 1] - c.path[i];
        if (e.norm() <= 0 || std::abs(e.normalized().dot(c.d)) <= SECTION_STEP_TOL) continue;
        const double a = c.path[i].dot(c.d), b = c.path[i + 1].dot(c.d);
        out.push_back(CutPlane{world(c.path[i]), N, D, std::min(a, b), std::max(a, b), std::nullopt});
    }
    if (!out.empty()) out.front().lo = -1e300, out.back().hi = 1e300;
    return out;
}

std::vector<kernel::SectionRegion> ribFigures(const kernel::Kernel& k, const doc::Element& el, const regen::PartState& st,
                                              const std::vector<kernel::PlacedShape>& bodies, const std::vector<CutPlane>& planes,
                                              const Frame& f) {
    std::vector<kernel::SectionRegion> out;
    std::vector<std::string> ribs;
    for (const auto& fe : el.features())
        if (fe && fe->type() == doc::FeatureType::Rib && !fe->suppressed()) ribs.push_back(fe->id());
    if (ribs.empty() || planes.empty() || bodies.size() != st.bodies.size()) return out;
    for (size_t i = 0; i < bodies.size(); ++i)
        if (!(bodies[i].shape == st.bodies[i].shape)) return out;
    struct Side {
        int body, face;
        Vec3 n;
        Point3 p;
    };
    for (const auto& rib : ribs) {
        std::vector<Side> sides;
        for (const auto& fe : st.names.faces) {
            if (fe.body < 0 || size_t(fe.body) >= bodies.size() || !madeBy(fe.base, rib)) continue;
            const auto& b = bodies[size_t(fe.body)];
            const kernel::SurfaceInfo si = kernel::geometry(k).faceSurface(b.shape, fe.face);
            if (si.kind != kernel::SurfaceInfo::Kind::Plane) continue;
            const Eigen::Matrix3d R = regen::rotationOf(b.motion);
            sides.push_back({fe.body, fe.face, (R * si.dir).normalized(), Point3(R * si.point + b.motion.t)});
        }
        for (const auto& pl : planes) {
            bool below = false, above = false;
            for (const auto& s : sides) {
                if (1 - std::abs(s.n.dot(pl.normal)) > RIB_PARALLEL_TOL) continue;
                const double o = (s.p - pl.origin).dot(pl.normal);
                below = below || o < 0, above = above || o > 0;
            }
            if (!below || !above) continue;
            for (const auto& s : sides) {
                if (1 - std::abs(s.n.dot(pl.normal)) > RIB_PARALLEL_TOL || !((s.p - pl.origin).dot(pl.normal) > 0)) continue;
                const auto& b = bodies[size_t(s.body)];
                const Eigen::Matrix3d R = regen::rotationOf(b.motion);
                if (pl.along.norm() > 0) {
                    const Point3 c = R * kernel::measure(k).faceCentroid(b.shape, s.face) + b.motion.t;
                    const double at = c.dot(pl.along);
                    if (at < pl.lo || at > pl.hi) continue;
                }
                std::vector<Point2> loop;
                for (const auto& q : faceOutline(k, b.shape, s.face)) {
                    Point3 w = R * q + b.motion.t;
                    if (pl.turn) w = regen::rotationOf(*pl.turn) * w + pl.turn->t;
                    loop.emplace_back(w.dot(f.r), w.dot(f.u));
                }
                if (loop.size() < 3) continue;
                if (signedArea(loop) < 0) std::reverse(loop.begin(), loop.end());
                kernel::SectionRegion r;
                r.item = s.body;
                r.loops.push_back(std::move(loop));
                out.push_back(std::move(r));
            }
        }
    }
    return out;
}

void excludeFromHatch(std::vector<kernel::SectionRegion>& regions, const std::vector<kernel::SectionRegion>& figures) {
    for (const auto& fig : figures) {
        if (fig.loops.empty() || fig.loops[0].size() < 3) continue;
        Point2 c(0, 0);
        for (const auto& q : fig.loops[0]) c += q;
        c /= double(fig.loops[0].size());
        for (auto& r : regions) {
            if (r.item != fig.item || !inside(r.loops, c)) continue;
            std::vector<Point2> hole = fig.loops[0];
            if (signedArea(hole) > 0) std::reverse(hole.begin(), hole.end());
            r.loops.push_back(std::move(hole));
            break;
        }
    }
}

}
