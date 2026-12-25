// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/view_conventions.h"
#include "drawing_views/sheet_views.h"
#include "drawing_views/view_refs.h"
#include "doc/model.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"
#include "kernel/queries.h"
#include "regen/assembly_model.h"

#include <algorithm>
#include <cmath>
#include "base_geom/constants.h"
#include <set>

namespace construe::drawing::detail {

namespace {

Point2 onView(const Frame& f, const Point3& P) { return Point2(P.dot(f.r), P.dot(f.u)); }

double segmentDistance(const Point2& p, const Point2& a, const Point2& b) {
    const Point2 ab = b - a;
    const double l2 = ab.squaredNorm();
    const double t = l2 > 0 ? std::clamp((p - a).dot(ab) / l2, 0.0, 1.0) : 0.0;
    return (p - (a + t * ab)).norm();
}

double polylineDistance(const Point2& p, const std::vector<Point2>& l) {
    if (l.empty()) return 1e300;
    if (l.size() == 1) return (p - l[0]).norm();
    double d = 1e300;
    for (size_t i = 0; i + 1 < l.size(); ++i) d = std::min(d, segmentDistance(p, l[i], l[i + 1]));
    return d;
}

std::vector<int> faceLogicalEdges(const kernel::CanonicalTopology& t, int face) {
    std::vector<int> out;
    for (size_t i = 0; i < t.logicalEdges.size(); ++i)
        if (t.logicalEdges[i].faces.first == face || t.logicalEdges[i].faces.second == face) out.push_back(int(i));
    return out;
}

std::vector<std::vector<Point3>> faceEdgePoints(const kernel::Kernel& k, const kernel::Shape& s, const kernel::CanonicalTopology& t, int face,
                                                double deflection) {
    std::vector<std::vector<Point3>> out;
    for (int e : faceLogicalEdges(t, face)) {
        kernel::CurveSet q;
        q.edge = e;
        if (auto pts = kernel::geometry(k).curvePoints(s, q, deflection))
            for (auto& l : *pts) out.push_back(std::move(l));
    }
    return out;
}

std::optional<std::pair<Point3, Vec3>> rotationAxis(const kernel::Motion& m) {
    const Eigen::Matrix3d R = regen::rotationOf(m);
    Vec3 a(R(2, 1) - R(1, 2), R(0, 2) - R(2, 0), R(1, 0) - R(0, 1));
    if (a.norm() < 1e-9) {
        if (R.trace() > 3 - 1e-9) return std::nullopt;
        const Eigen::Matrix3d S = R + Eigen::Matrix3d::Identity();
        int c = 0;
        for (int i = 1; i < 3; ++i)
            if (S.col(i).norm() > S.col(c).norm()) c = i;
        a = S.col(c);
    }
    a.normalize();
    const Eigen::Matrix3d M = Eigen::Matrix3d::Identity() - R + a * a.transpose();
    const Point3 A = M.colPivHouseholderQr().solve(m.t);
    return std::make_pair(A, a);
}

kernel::Motion rotationAbout(const Point3& A, const Vec3& a, double phi) {
    const Eigen::Matrix3d R = Eigen::AngleAxisd(phi, a).toRotationMatrix();
    kernel::Motion m;
    for (int i = 0; i < 9; ++i) m.r[size_t(i)] = R(i / 3, i % 3);
    m.t = A - R * A;
    return m;
}

double wrapAngle(double x) {
    while (x > PI) x -= 2 * PI;
    while (x <= -PI) x += 2 * PI;
    return x;
}

struct SimplePattern {
    std::string feature, source;
    const std::vector<std::pair<std::string, kernel::Motion>>* instances = nullptr;
};
std::vector<SimplePattern> simplePatterns(const doc::Element& model, const regen::PartState& st) {
    std::vector<SimplePattern> out;
    for (const auto& fp : model.features()) {
        if (!fp || fp->type() != doc::FeatureType::Pattern || fp->suppressed()) continue;
        const doc::PatternData* pd = fp->pattern();
        if (!pd || pd->def().value("body", false)) continue;
        if (!pd->def().contains("features") || !pd->def()["features"].is_array() || pd->def()["features"].size() != 1 || !pd->def()["features"][0].is_string())
            continue;
        const auto it = st.patterns.find(fp->id());
        if (it == st.patterns.end() || it->second.size() < 2) continue;
        out.push_back({fp->id(), pd->def()["features"][0].get<std::string>(), &it->second});
    }
    return out;
}

}

Eigen::AlignedBox2d curvesBox(const std::vector<kernel::ViewCurve>& curves) {
    Eigen::AlignedBox2d b;
    for (const auto& c : curves) switch (c.kind) {
        case kernel::ViewCurve::Kind::Line: b.extend(c.p1), b.extend(c.p2); break;
        case kernel::ViewCurve::Kind::Polyline:
            for (const auto& p : c.points) b.extend(p);
            break;
        case kernel::ViewCurve::Kind::Circle:
        case kernel::ViewCurve::Kind::Arc: {
            const bool arc = c.kind == kernel::ViewCurve::Kind::Arc;
            const double a0 = arc ? c.start : 0, a1 = arc ? c.end : 2 * PI;
            const int n = std::max(2, int(std::ceil((a1 - a0) / (PI / 12))));
            for (int i = 0; i <= n; ++i) {
                const double t = a0 + (a1 - a0) * i / n;
                b.extend(Point2(c.center + c.radius * Point2(std::cos(t), std::sin(t))));
            }
            break;
        }
        }
    return b;
}

std::vector<QuarterCut> quarterCuts(const std::map<std::string, double>& quarters, const Point2& axes, const Eigen::AlignedBox2d& box,
                                    double margin) {
    static const char* const ORDER[4] = {"topLeft", "topRight", "bottomRight", "bottomLeft"};
    const double x0 = box.min().x() - margin, x1 = box.max().x() + margin, y0 = box.min().y() - margin, y1 = box.max().y() + margin;
    const double xs = axes.x(), ys = axes.y();
    auto rect = [&](int q) {
        const bool left = q == 0 || q == 3, top = q == 0 || q == 1;
        return std::array<double, 4>{left ? x0 : xs, left ? xs : x1, top ? ys : y0, top ? y1 : ys};
    };
    std::array<bool, 4> taken{};
    std::vector<QuarterCut> out;
    for (int q = 0; q < 4; ++q) {
        const auto it = quarters.find(ORDER[q]);
        if (it == quarters.end() || taken[size_t(q)]) continue;
        taken[size_t(q)] = true;
        auto r = rect(q);
        for (int nb : {(q + 1) % 4, (q + 3) % 4}) {
            const auto jt = quarters.find(ORDER[nb]);
            if (jt == quarters.end() || taken[size_t(nb)] || jt->second != it->second) continue;
            const auto o = rect(nb);
            r = {std::min(r[0], o[0]), std::max(r[1], o[1]), std::min(r[2], o[2]), std::max(r[3], o[3])};
            taken[size_t(nb)] = true;
            break;
        }
        out.push_back({{Point2(r[0], r[2]), Point2(r[1], r[2]), Point2(r[1], r[3]), Point2(r[0], r[3])}, it->second});
    }
    return out;
}

int viewPatternShown(const doc::Sheet& sheet, const std::string& viewId) {
    const doc::DrawingView* v = nullptr;
    std::string id = viewId;
    for (size_t guard = 0; guard <= sheet.views().size(); ++guard) {
        const int i = sheet.viewIndex(id);
        if (i < 0) return 1;
        v = &sheet.views()[size_t(i)];
        if (v->kind() != "detail") break;
        id = v->parent();
    }
    if (!v || v->patternShow() == "all") return 0;
    return v->patternShow() == "two" ? 2 : 1;
}

std::vector<kernel::PlacedShape> skippedPatternTools(const doc::Element& model, const regen::PartState& st, int shown) {
    std::vector<kernel::PlacedShape> out;
    for (const auto& p : simplePatterns(model, st)) {
        const auto tool = st.tools.find(p.source);
        if (tool == st.tools.end() || tool->second.shape.null()) continue;
        for (size_t i = size_t(std::max(0, shown - 1)); i < p.instances->size(); ++i) out.push_back({tool->second.shape, (*p.instances)[i].second});
    }
    return out;
}

std::vector<size_t> skippedPatternBodies(const doc::Element& assembly, const std::vector<std::string>& bodyInstances, int shown) {
    std::set<std::string> ids;
    for (const auto& p : assembly.patterns()) ids.insert(p.id());
    std::map<std::string, std::vector<std::string>> children;
    std::vector<std::string> childOf(bodyInstances.size());
    for (size_t i = 0; i < bodyInstances.size(); ++i) {
        const std::string& path = bodyInstances[i];
        const size_t a = path.find('/');
        if (a == std::string::npos || !ids.count(path.substr(0, a))) continue;
        const std::string child = path.substr(0, path.find('/', a + 1));
        auto& list = children[path.substr(0, a)];
        if (std::find(list.begin(), list.end(), child) == list.end()) list.push_back(child);
        childOf[i] = child;
    }
    std::set<std::string> skipped;
    for (const auto& [p, list] : children)
        if (list.size() >= 2)
            for (size_t k = size_t(shown - 1); k < list.size(); ++k) skipped.insert(list[k]);
    std::vector<size_t> out;
    for (size_t i = 0; i < childOf.size(); ++i)
        if (!childOf[i].empty() && skipped.count(childOf[i])) out.push_back(i);
    return out;
}

bool planeCrossesBox(const kernel::Kernel& k, const kernel::PlacedShape& s, const Point3& origin, const Vec3& normal) {
    const BBox3 b = kernel::measure(k).bbox(s.shape);
    if (b.isEmpty()) return false;
    bool below = false, above = false;
    for (int c = 0; c < 8; ++c) {
        const double d = (regen::applyMotion(s.motion, b.corner(BBox3::CornerType(c))) - origin).dot(normal);
        below = below || d < 0;
        above = above || d > 0;
    }
    return below && above;
}

ContourFaces contourFaces(const kernel::Kernel& k, const regen::PartState& st, const std::vector<std::string>& names, const Frame& f,
                          double chordTol) {
    ContourFaces out;
    std::map<size_t, kernel::CanonicalTopology> topo;
    for (const auto& name : names) {
        const auto af = resolveAnnotationFace(k, st, name);
        if (!af) {
            out.lost.push_back(name);
            continue;
        }
        const auto& fe = st.names.faces.at(size_t(af->entry));
        const kernel::Shape& shape = st.bodies.at(size_t(fe.body)).shape;
        auto t = topo.find(size_t(fe.body));
        if (t == topo.end()) t = topo.emplace(size_t(fe.body), kernel::canonicalTopology(k, shape)).first;
        out.faces.emplace_back(shape, fe.face);
        double tMin = 1e300, tMax = -1e300;
        const kernel::SurfaceInfo& s = af->surface;
        const bool revolution = s.kind == kernel::SurfaceInfo::Kind::Cylinder || s.kind == kernel::SurfaceInfo::Kind::Cone;
        const Vec3 a = s.dir.normalized();
        for (const auto& l3 : faceEdgePoints(k, shape, t->second, fe.face, chordTol)) {
            std::vector<Point2> l;
            for (const auto& P : l3) {
                l.push_back(onView(f, P));
                if (revolution) tMin = std::min(tMin, (P - s.point).dot(a)), tMax = std::max(tMax, (P - s.point).dot(a));
            }
            out.lines.push_back(std::move(l));
        }
        if (!revolution) continue;
        const Point2 A2 = onView(f, s.point);
        Point2 a2 = onView(f, Point3(s.point + a)) - A2;
        if (a2.norm() < AXIS_PARALLEL_TOL) {
            out.axes.emplace_back(A2, Point2::Zero());
            continue;
        }
        out.axes.emplace_back(A2, a2.normalized());
        if (!(tMax > tMin)) continue;
        const bool cone = s.kind == kernel::SurfaceInfo::Kind::Cone;
        if (cone && std::abs(a.dot(f.n)) > AXIS_PARALLEL_TOL) continue;
        const Point2 d = a2.normalized(), nu(-d.y(), d.x());
        const double along = a2.norm();
        auto radius = [&](double tt) { return cone ? std::abs(tt) * std::tan(s.halfAngle) : s.radius; };
        for (const double sg : {1.0, -1.0}) {
            std::vector<Point2> l;
            for (const double tt : {tMin, tMax}) l.push_back(Point2(A2 + tt * along * d + sg * radius(tt) * nu));
            out.lines.push_back(std::move(l));
        }
    }
    return out;
}

std::vector<Point2> curveSamples(const kernel::ViewCurve& c) {
    switch (c.kind) {
    case kernel::ViewCurve::Kind::Line: return {c.p1, Point2((c.p1 + c.p2) / 2), c.p2};
    case kernel::ViewCurve::Kind::Polyline: return c.points;
    case kernel::ViewCurve::Kind::Arc: {
        std::vector<Point2> out;
        for (const double t : {c.start, (c.start + c.end) / 2, c.end}) out.push_back(Point2(c.center + c.radius * Point2(std::cos(t), std::sin(t))));
        return out;
    }
    case kernel::ViewCurve::Kind::Circle: {
        std::vector<Point2> out;
        for (int i = 0; i < 4; ++i) out.push_back(Point2(c.center + c.radius * Point2(std::cos(i * PI / 2), std::sin(i * PI / 2))));
        return out;
    }
    }
    return {};
}

bool pointsOnContour(const kernel::Kernel& k, const std::vector<Point2>& pts, const ContourFaces& cf, const Frame& f, double tol,
                     const std::optional<double>& planeDepth) {
    if (pts.empty()) return false;
    for (const auto& p : pts) {
        bool on = false;
        for (const auto& l : cf.lines)
            if (polylineDistance(p, l) <= tol) {
                on = true;
                break;
            }
        if (!on && planeDepth) {
            const Point3 X(p.x() * f.r + p.y() * f.u + *planeDepth * f.n);
            for (const auto& [shape, face] : cf.faces)
                if (kernel::geometry(k).distanceToFace(shape, face, X) <= tol) {
                    on = true;
                    break;
                }
        }
        if (!on) return false;
    }
    return true;
}

bool centerOnContourAxes(const Primitive& p, const ContourFaces& cf, const ToSheet& toSheet, double tol) {
    if (p.kind != PrimitiveKind::Line || p.points.size() != 2) return false;
    const Point2 a = p.points[0], b = p.points[1];
    for (const auto& [A, d] : cf.axes) {
        const Point2 S = toSheet(A);
        if (d.isZero()) {
            if (segmentDistance(S, a, b) <= tol) return true;
            continue;
        }
        const Point2 dir = (toSheet(Point2(A + d)) - S).normalized(), nu(-dir.y(), dir.x());
        if (std::abs((a - S).dot(nu)) <= tol && std::abs((b - S).dot(nu)) <= tol) return true;
    }
    return false;
}

void dropIndistinctSlopes(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies, const Frame& f, double scale, double chordTol,
                          kernel::HlrProjection& pr) {
    struct Strip {
        Point2 nu;
        double sMax = 0, w0 = 0, w1 = 0;
    };
    struct Ring {
        Point2 c;
        double r = 0;
    };
    std::vector<Strip> strips;
    std::vector<Ring> rings;
    for (const auto& b : bodies) {
        if (b.shape.null()) continue;
        const Eigen::Matrix3d R = regen::rotationOf(b.motion);
        const int faces = kernel::topology(k).counts(b.shape).faces;
        std::optional<kernel::CanonicalTopology> topo;
        for (int fi = 0; fi < faces; ++fi) {
            const kernel::SurfaceInfo s = kernel::geometry(k).faceSurface(b.shape, fi);
            if (s.kind == kernel::SurfaceInfo::Kind::Plane) {
                const Point3 Cl = kernel::measure(k).faceCentroid(b.shape, fi);
                const Vec3 N = R * kernel::geometry(k).faceNormalAt(b.shape, fi, Cl).normalized();
                const double c = std::abs(N.dot(f.n));
                if (!(c > 1e-9) || c > TAPER_MAX_SLOPE) continue;
                Point2 nu(N.dot(f.r), N.dot(f.u));
                if (nu.norm() < 1e-12) continue;
                nu.normalize();
                const Point2 t(-nu.y(), nu.x());
                if (!topo) topo = kernel::canonicalTopology(k, b.shape);
                double sMin = 1e300, sMax = -1e300, w0 = 1e300, w1 = -1e300;
                for (const auto& l : faceEdgePoints(k, b.shape, *topo, fi, chordTol))
                    for (const auto& P : l) {
                        const Point2 q = onView(f, regen::applyMotion(b.motion, P));
                        sMin = std::min(sMin, q.dot(nu)), sMax = std::max(sMax, q.dot(nu));
                        w0 = std::min(w0, q.dot(t)), w1 = std::max(w1, q.dot(t));
                    }
                const double width = scale * (sMax - sMin);
                if (sMax > sMin && width < TAPER_INDISTINCT_MM && width > 1e-9) strips.push_back({nu, sMax, w0, w1});
            } else if (s.kind == kernel::SurfaceInfo::Kind::Cone) {
                const Vec3 a = (R * s.dir).normalized();
                if (1 - std::abs(a.dot(f.n)) > AXIS_PARALLEL_TOL || std::tan(s.halfAngle) > TAPER_MAX_SLOPE) continue;
                const Point3 apex = regen::applyMotion(b.motion, s.point);
                double rMin = 1e300, rMax = -1e300;
                for (int e : kernel::topology(k).faceEdges(b.shape, fi)) {
                    const auto [v0, v1] = kernel::topology(k).edgeVertices(b.shape, e);
                    for (int v : {v0, v1}) {
                        if (v < 0) continue;
                        const Vec3 w = regen::applyMotion(b.motion, kernel::measure(k).vertexPoint(b.shape, v)) - apex;
                        const double r = (w - w.dot(a) * a).norm();
                        rMin = std::min(rMin, r), rMax = std::max(rMax, r);
                    }
                }
                const double width = scale * (rMax - rMin);
                if (rMax > rMin && width < TAPER_INDISTINCT_MM && width > 1e-9) rings.push_back({onView(f, apex), rMax});
            }
        }
    }
    if (strips.empty() && rings.empty()) return;
    auto onLarger = [&](const kernel::ViewCurve& c) {
        for (const auto& g : rings)
            if ((c.kind == kernel::ViewCurve::Kind::Circle || c.kind == kernel::ViewCurve::Kind::Arc) && (c.center - g.c).norm() <= SECTION_ON_LINE_TOL &&
                std::abs(c.radius - g.r) <= SECTION_ON_LINE_TOL)
                return true;
        const auto pts = curveSamples(c);
        for (const auto& g : strips) {
            const Point2 t(-g.nu.y(), g.nu.x());
            bool all = !pts.empty();
            for (const auto& p : pts) {
                const double w = p.dot(t);
                all = all && std::abs(p.dot(g.nu) - g.sMax) <= SECTION_ON_LINE_TOL && w >= g.w0 - SECTION_ON_LINE_TOL && w <= g.w1 + SECTION_ON_LINE_TOL;
            }
            if (all) return true;
        }
        return false;
    };
    for (auto* list : {&pr.visible, &pr.hidden, &pr.visibleSmooth, &pr.hiddenSmooth}) std::erase_if(*list, onLarger);
}

std::optional<kernel::Shape> turnedFlangeHole(const kernel::Kernel& k, const doc::Element& model, const regen::PartState& st, const Point3& origin,
                                             const Vec3& normal, std::vector<std::string>& offAxis) {
    for (const auto& p : simplePatterns(model, st)) {
        const auto tool = st.tools.find(p.source);
        if (tool == st.tools.end() || tool->second.shape.null() || tool->second.operation != "cut") continue;
        std::optional<std::pair<Point3, Vec3>> axis;
        bool circular = true;
        for (const auto& [label, m] : *p.instances) {
            const auto ax = rotationAxis(m);
            if (!ax) {
                circular = false;
                break;
            }
            if (!axis) {
                axis = ax;
                continue;
            }
            const Vec3 d = ax->second.dot(axis->second) < 0 ? Vec3(-ax->second) : ax->second;
            const Vec3 off = ax->first - axis->first;
            if ((d - axis->second).norm() > AXIS_PARALLEL_TOL || (off - off.dot(axis->second) * axis->second).norm() > 1e-6) {
                circular = false;
                break;
            }
        }
        if (!circular || !axis) continue;
        const auto [A, a] = *axis;
        if (std::abs(a.dot(normal)) > AXIS_PARALLEL_TOL || std::abs((A - origin).dot(normal)) > SECTION_ON_LINE_TOL) {
            offAxis.push_back(p.feature);
            continue;
        }
        const BBox3 bb = kernel::measure(k).bbox(tool->second.shape);
        if (bb.isEmpty()) continue;
        const Point3 Q = bb.center();
        const Vec3 e1 = a.cross(normal).normalized(), e2 = a.cross(e1);
        std::vector<double> angles;
        auto angleOf = [&](const Point3& P) {
            const Vec3 v = P - A;
            return std::atan2(v.dot(e2), v.dot(e1));
        };
        angles.push_back(angleOf(Q));
        for (const auto& [label, m] : *p.instances) angles.push_back(angleOf(regen::applyMotion(m, Q)));
        for (const double target : {0.0, PI}) {
            bool has = false;
            for (const double th : angles) has = has || std::abs(wrapAngle(th - target)) <= ROTATE_HOLES_ANGLE_TOL;
            if (has) continue;
            size_t best = 0;
            double turn = wrapAngle(target - angles[0]);
            for (size_t i = 1; i < angles.size(); ++i) {
                const double phi = wrapAngle(target - angles[i]);
                if (std::abs(phi) < std::abs(turn) - 1e-12) best = i, turn = phi;
            }
            kernel::Shape placed = tool->second.shape;
            if (best > 0) {
                auto moved = kernel::build(k).transform(placed, (*p.instances)[best - 1].second);
                if (!moved) return std::nullopt;
                placed = moved->shape;
            }
            auto turned = kernel::build(k).transform(placed, rotationAbout(A, a, turn));
            if (!turned) return std::nullopt;
            return turned->shape;
        }
    }
    return std::nullopt;
}

}
