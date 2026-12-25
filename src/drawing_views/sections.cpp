// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/view_parts.h"
#include "drawing_views/standard.h"
#include "pmi/pmi.h"
#include "base_geom/geom2.h"
#include "base_util/number_format.h"
#include "regen/assembly_model.h"
#include "regen/section_cuts.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_projection.h"
#include "kernel/kernel_topology.h"
#include "doc/model.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <tuple>

namespace construe::drawing {

namespace {
constexpr double MIN_PIECE = 1e-9;
}

std::string designationLetter(int i) {
    return designationLetter(i, pmi::designationLetters());
}

std::string designationLetter(int i, const std::vector<std::string>& letters) {
    const int n = int(letters.size());
    std::string s = letters[size_t(i % n)];
    if (i >= n) s += std::to_string(i / n);
    return s;
}

std::vector<std::string> datumLettersOfDrawing(const doc::Document& d, const doc::Element& drawing, const ModelProvider* models) {
    std::vector<std::string> out;
    auto add = [&](const std::string& l) {
        if (!l.empty() && std::find(out.begin(), out.end(), l) == out.end()) out.push_back(l);
    };
    std::vector<const doc::Element*> seen;
    for (const auto& sh : drawing.sheets())
        for (const auto& v : sh.views()) {
            if (v.refElement().empty()) continue;
            const doc::Element* el = viewModelElement(d, v, models);
            if (!el || std::find(seen.begin(), seen.end(), el) != seen.end()) continue;
            seen.push_back(el);
            for (const auto& a : el->annotations())
                if (a.value("type", std::string()) == "datum") add(a.value("letter", std::string()));
        }
    for (const auto& sh : drawing.sheets())
        for (const auto& m : sh.marks())
            if (m.local && m.def && m.def->value("type", std::string()) == "datum") add(m.def->value("letter", std::string()));
    return out;
}

std::map<std::string, std::string> viewLetters(const doc::Document& d, const doc::Element& drawing) { return viewLetters(d, drawing, nullptr); }

std::map<std::string, std::string> viewLetters(const doc::Document& d, const doc::Element& drawing, const ModelProvider* models) {
    const auto datums = datumLettersOfDrawing(d, drawing, models);
    const auto& series = letterSequence(drawingStandard(drawing));
    std::map<std::string, std::string> out;
    std::vector<std::string> manual;
    for (const auto& sh : drawing.sheets())
        for (const auto& v : sh.views())
            if (!v.letter().empty() && (v.kind() == "section" || v.kind() == "detail" || v.kind() == "auxiliary")) manual.push_back(v.letter());
            else if (!v.assignedLetter().empty() && (v.kind() == "base" || v.kind() == "projected" || v.kind() == "auxiliary"))
                manual.push_back(v.assignedLetter());
    auto taken = [&](const std::string& l) {
        return std::find(datums.begin(), datums.end(), l) != datums.end() || std::find(manual.begin(), manual.end(), l) != manual.end();
    };
    int i = 0;
    for (const auto& sh : drawing.sheets())
        for (const auto& v : sh.views())
            if ((v.kind() == "base" || v.kind() == "projected") &&
                ((models && detail::modelSectionMark(d, sh, v, *models)) || detail::relationTarget(drawing, sh, v))) {
                if (!v.assignedLetter().empty()) {
                    out[v.id()] = v.assignedLetter();
                    continue;
                }
                std::string l = designationLetter(i++, series);
                while (taken(l)) l = designationLetter(i++, series);
                out[v.id()] = l;
            } else if (v.kind() == "section" || v.kind() == "detail" || v.kind() == "auxiliary") {
                if (v.kind() == "section" && (v.noDesignation() || v.noLetters() || v.superimposed())) continue;
                if (v.kind() == "auxiliary" && !detail::auxiliaryDesignated(v)) continue;
                if (!v.letter().empty()) {
                    out[v.id()] = v.letter();
                    continue;
                }
                if (v.kind() == "auxiliary" && !v.assignedLetter().empty()) {
                    out[v.id()] = v.assignedLetter();
                    continue;
                }
                std::string l = designationLetter(i++, series);
                while (taken(l)) l = designationLetter(i++, series);
                out[v.id()] = l;
            }
    return out;
}

std::vector<std::string> contract::usedLetters(const doc::Document& d, const doc::Element& drawing, const ModelProvider* models) {
    auto out = datumLettersOfDrawing(d, drawing, models);
    const auto views = viewLetters(d, drawing, models);
    for (const auto& sh : drawing.sheets())
        for (const auto& v : sh.views())
            if (const auto it = views.find(v.id()); it != views.end() && std::find(out.begin(), out.end(), it->second) == out.end())
                out.push_back(it->second);
    return out;
}

std::string contract::detailScale(double parentScale) {
    std::string best, largest;
    double bestV = 0, largestV = 0;
    for (const auto& t : standardScales()) {
        const double v = doc::scaleValue(t).value_or(0);
        if (v > largestV) largestV = v, largest = t;
        if (v >= 2 * parentScale - 1e-12 && (best.empty() || v < bestV)) bestV = v, best = t;
    }
    return best.empty() ? largest : best;
}

Result<std::shared_ptr<const kernel::SectionCut>> ModelProvider::sectionCut(const std::vector<kernel::PlacedShape>& bodies,
                                                                            const kernel::ViewDirection& view, const Point3& origin,
                                                                            const kernel::HlrParams& params) const {
    auto r = kernel::projection(kernel()).sectionCut(bodies, view, origin, params);
    if (!r) return r.error();
    return std::make_shared<const kernel::SectionCut>(std::move(*r));
}

Result<kernel::SectionCut> contract::computeToolCut(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                                          const kernel::ViewDirection& view, const std::vector<CutGroup>& groups, const Cancel* cancel) {
    struct Built {
        kernel::Shape shape;
        bool cap = true;
    };
    std::vector<std::vector<Built>> prisms(groups.size());
    for (size_t gi = 0; gi < groups.size(); ++gi)
        for (const auto& t : groups[gi].tools) {
            if (t.polygon.size() < 3) continue;
            std::vector<Point2> poly = t.polygon;
            if (geom2::signedArea(poly) < 0) std::reverse(poly.begin(), poly.end());
            kernel::Profile p;
            p.plane = t.plane;
            for (size_t i = 0; i < poly.size(); ++i) {
                kernel::Segment3 sg;
                sg.id = "s" + std::to_string(i);
                sg.kind = kernel::Segment3::Kind::Line;
                sg.p1 = t.plane.toWorld(poly[i]);
                sg.p2 = t.plane.toWorld(poly[(i + 1) % poly.size()]);
                p.outer.segments.push_back(std::move(sg));
            }
            auto r = kernel::build(k).extrude(p, kernel::Extent{t.symmetric ? kernel::Extent::Kind::Symmetric : kernel::Extent::Kind::Blind, t.depth, {}}, false);
            if (!r) return Error("KERNEL_SECTION_FAILED").with("detail", r.error().code);
            prisms[gi].push_back({r->shape, t.cap});
        }
    const Vec3 n = view.toViewer, up = view.up, right = up.cross(n);
    kernel::SectionCut out;
    const kernel::Motion identity;
    for (size_t gi = 0; gi < groups.size(); ++gi) {
        const kernel::Motion& mo = groups[gi].motion;
        const bool moved = mo.r != identity.r || mo.t != identity.t;
        const Eigen::Matrix3d R = regen::rotationOf(mo);
        for (size_t i = 0; i < bodies.size(); ++i) {
            if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
            kernel::PlacedShape b = bodies[i];
            if (b.shape.null()) continue;
            if (b.motion.r != identity.r || b.motion.t != identity.t) {
                auto m = kernel::build(k).transform(b.shape, b.motion);
                if (!m) return Error("KERNEL_SECTION_FAILED").with("detail", m.error().code);
                b = {m->shape, identity};
            }
            kernel::Shape shape = b.shape;
            std::vector<int> flag(size_t(kernel::topology(k).counts(shape).faces), 0);
            for (const auto& pr : prisms[gi]) {
                const regen::TracedCut tc = regen::traceCutFaces(k, shape, {pr.shape});
                if (!tc.failed.empty()) continue;
                std::vector<int> next(tc.origin.size(), 0);
                for (size_t f = 0; f < next.size(); ++f)
                    next[f] = tc.origin[f] < 0 ? (pr.cap ? 1 : 2) : tc.origin[f] < int(flag.size()) ? flag[size_t(tc.origin[f])] : 0;
                shape = tc.shape;
                flag = std::move(next);
                if (kernel::topology(k).counts(shape).faces == 0) break;
            }
            if (kernel::topology(k).counts(shape).faces == 0) continue;
            std::vector<bool> cut(flag.size(), false);
            for (size_t f = 0; f < flag.size(); ++f) cut[f] = flag[f] == 1;
            std::vector<regen::DrawingCutFace> faces;
            regen::appendCutFaces(k, shape, cut, int(i), faces);
            if (moved) {
                auto m = kernel::build(k).transform(shape, mo);
                if (!m) return Error("KERNEL_SECTION_FAILED").with("detail", m.error().code);
                shape = m->shape;
                for (auto& cf : faces) {
                    cf.normal = R * cf.normal;
                    for (auto& l : cf.loops)
                        for (auto& P : l) P = regen::applyMotion(mo, P);
                }
            }
            for (const auto& cf : faces) {
                if (cf.normal.dot(n) <= CUT_FACE_MIN_COS) continue;
                kernel::SectionRegion rg;
                rg.item = int(i);
                for (const auto& l : cf.loops) {
                    std::vector<Point2> q;
                    for (const auto& P : l) q.emplace_back(P.dot(right), P.dot(up));
                    rg.loops.push_back(std::move(q));
                }
                out.regions.push_back(std::move(rg));
            }
            out.bodies.push_back({shape, identity});
        }
    }
    return out;
}

Result<std::shared_ptr<const kernel::SectionCut>> ModelProvider::toolCut(const std::vector<kernel::PlacedShape>& bodies,
                                                                         const kernel::ViewDirection& view, const std::vector<CutGroup>& groups,
                                                                         const kernel::HlrParams& ) const {
    auto r = computeToolCut(kernel(), bodies, view, groups);
    if (!r) return r.error();
    return std::make_shared<const kernel::SectionCut>(std::move(*r));
}

namespace detail {

bool auxiliaryDesignated(const doc::DrawingView& v) { return v.kind() == "auxiliary" && (v.freePlace() || v.rotated() || !v.letter().empty()); }

}

namespace detail {

void clipHatchByOcclusion(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                          const std::vector<kernel::SectionRegion>& regions, const std::vector<std::pair<Point3, Vec3>>& planes,
                          const Frame& f, double scale, const Point2& anchor, const Point2& pos, std::vector<Primitive>& prims,
                          size_t from) {
    constexpr double OCCLUSION_STEP_MM = 1.0;
    constexpr double OCCLUSION_LIFT = 1e-3;
    if (from >= prims.size() || bodies.empty() || regions.empty()) return;
    struct B {
        const kernel::Shape* shape;
        Eigen::Matrix3d Rt;
        Vec3 t;
        BBox3 box;
    };
    std::vector<B> bs;
    for (const auto& b : bodies) bs.push_back({&b.shape, regen::rotationOf(b.motion).transpose(), b.motion.t, kernel::measure(k).bbox(b.shape)});
    auto hidden = [&](const Point2& sheetP) {
        const Point2 q = anchor + (sheetP - pos) / scale;
        int ri = -1;
        for (size_t i = 0; i < regions.size() && ri < 0; ++i) {
            int crossings = 0;
            for (const auto& l : regions[i].loops) crossings += geom2::pointInPolygon(l, q) ? 1 : 0;
            if (crossings % 2 == 1) ri = int(i);
        }
        if (ri < 0) return false;
        const auto& [P0, N] = planes[size_t(ri)];
        const Point3 base = q.x() * f.r + q.y() * f.u;
        const double nn = f.n.dot(N);
        if (std::abs(nn) < 1e-12) return false;
        const Point3 X = base + ((P0 - base).dot(N) / nn) * f.n + OCCLUSION_LIFT * f.n;
        for (const auto& b : bs) {
            const Point3 L = b.Rt * (X - b.t);
            const Vec3 d = b.Rt * f.n;
            if (b.box.isEmpty()) continue;
            double s0 = 0, s1 = 1e300;
            bool miss = false;
            for (int a = 0; a < 3 && !miss; ++a) {
                if (std::abs(d[a]) < 1e-15) {
                    miss = L[a] < b.box.min()[a] || L[a] > b.box.max()[a];
                    continue;
                }
                double ta = (b.box.min()[a] - L[a]) / d[a], tb = (b.box.max()[a] - L[a]) / d[a];
                if (ta > tb) std::swap(ta, tb);
                s0 = std::max(s0, ta), s1 = std::min(s1, tb);
                miss = s0 > s1;
            }
            if (miss) continue;
            if (kernel::geometry(k).rayHitsShape(*b.shape, L, d, 0.0)) return true;
        }
        return false;
    };
    std::vector<Primitive> tail;
    for (size_t i = from; i < prims.size(); ++i) {
        Primitive& p = prims[i];
        if (p.kind != PrimitiveKind::Line || p.points.size() != 2) {
            tail.push_back(std::move(p));
            continue;
        }
        const Point2 a = p.points[0], b = p.points[1];
        const int n = std::max(1, int(std::ceil((b - a).norm() / OCCLUSION_STEP_MM)));
        int runStart = -1;
        auto flush = [&](int endPiece) {
            if (runStart < 0) return;
            Primitive q = p;
            q.points = {a + (double(runStart) / n) * (b - a), a + (double(endPiece) / n) * (b - a)};
            tail.push_back(std::move(q));
            runStart = -1;
        };
        for (int j = 0; j < n; ++j) {
            const bool vis = !hidden(a + ((double(j) + 0.5) / n) * (b - a));
            if (vis && runStart < 0) runStart = j;
            if (!vis) flush(j);
        }
        flush(n);
    }
    prims.resize(from);
    for (auto& q : tail) prims.push_back(std::move(q));
}

double regionArea(const std::vector<std::vector<Point2>>& loops) {
    double a = 0;
    for (size_t i = 0; i < loops.size(); ++i) a += (i == 0 ? 1 : -1) * std::abs(geom2::signedArea(loops[i]));
    return a;
}

HatchKind hatchKind(const std::string& s) {
    if (s == "nonmetal") return HatchKind::Nonmetal;
    if (s == "wood") return HatchKind::Wood;
    if (s == "stone") return HatchKind::Stone;
    if (s == "glass") return HatchKind::Glass;
    if (s == "liquid") return HatchKind::Liquid;
    if (s == "ceramic") return HatchKind::Ceramic;
    if (s == "concrete") return HatchKind::Concrete;
    if (s == "ground") return HatchKind::Ground;
    if (s == "mesh") return HatchKind::Mesh;
    if (s == "backfill") return HatchKind::Backfill;
    return HatchKind::Metal;
}

namespace {

using Loops = std::vector<std::vector<Point2>>;

constexpr double NARROW_SECTION_MM = 2;
constexpr double HATCH_PAIR_GAP = 0.35;
constexpr double HATCH_DOT_MM = 0.15;
constexpr double HATCH_STRIP_STEPS = 2;
constexpr double HATCH_STRIP_SAMPLE_MM = 0.25;
constexpr double NARROW_FILL_STEP_MM = 0.15;
constexpr double HATCH_PARALLEL_MIN_SHARE = 0.25;
constexpr double HATCH_PARALLEL_TOL = PI / 180;
constexpr double HATCH_ALT_ANGLE = PI / 3;
constexpr double GLASS_ANGLE = 17.5 * PI / 180;

constexpr double SHARED_TOL_MM = 0.01;
constexpr double HATCH_EDGE_MAX_MM = 4;
constexpr double HATCH_EDGE_RATIO = 4;
constexpr double HATCH_EDGE_ANGLE = 17.5 * PI / 180;
constexpr double HATCH_EDGE_END_MM = 5;
constexpr double HATCH_EDGE_PERIOD_MM = 20;
constexpr double HATCH_EDGE_PATCH_MM = 4;
constexpr double NARROW_GAP_MM = 0.8;

std::vector<std::pair<Point2, Point2>> sharedBoundary(const Loops& a, const Loops& b) {
    std::vector<std::pair<Point2, Point2>> out;
    Eigen::AlignedBox2d ba, bb;
    for (const auto& l : a)
        for (const auto& p : l) ba.extend(p);
    for (const auto& l : b)
        for (const auto& p : l) bb.extend(p);
    if (ba.isEmpty() || bb.isEmpty()) return out;
    ba.extend(ba.min() - Point2(SHARED_TOL_MM, SHARED_TOL_MM)).extend(ba.max() + Point2(SHARED_TOL_MM, SHARED_TOL_MM));
    if (!ba.intersects(bb)) return out;
    for (const auto& la : a)
        for (size_t i = 0; i < la.size(); ++i) {
            const Point2 p = la[i], q = la[(i + 1) % la.size()];
            const double len = (q - p).norm();
            if (len <= SHARED_TOL_MM) continue;
            const Point2 e = (q - p) / len, m(-e.y(), e.x());
            Eigen::AlignedBox2d be(p);
            be.extend(q);
            be.extend(be.min() - Point2(SHARED_TOL_MM, SHARED_TOL_MM)).extend(be.max() + Point2(SHARED_TOL_MM, SHARED_TOL_MM));
            if (!be.intersects(bb)) continue;
            for (const auto& lb : b)
                for (size_t k = 0; k < lb.size(); ++k) {
                    const Point2 r = lb[k], s = lb[(k + 1) % lb.size()];
                    if (std::abs((r - p).dot(m)) > SHARED_TOL_MM || std::abs((s - p).dot(m)) > SHARED_TOL_MM) continue;
                    const double t0 = std::max(0.0, std::min((r - p).dot(e), (s - p).dot(e)));
                    const double t1 = std::min(len, std::max((r - p).dot(e), (s - p).dot(e)));
                    if (t1 - t0 > SHARED_TOL_MM) out.push_back({p + t0 * e, p + t1 * e});
                }
        }
    return out;
}

std::vector<std::pair<double, double>> withoutBand(const std::vector<std::pair<double, double>>& pieces, const Point2& base, const Point2& dir,
                                                   const Point2& q0, const Point2& q1, double g) {
    const double len = (q1 - q0).norm();
    if (len <= 0) return pieces;
    const Point2 e = (q1 - q0) / len, m(-e.y(), e.x());
    double lo = -1e300, hi = 1e300;
    auto clip = [&](double v0, double k, double a, double b) {
        if (std::abs(k) < 1e-12) {
            if (v0 <= a || v0 >= b) lo = 1, hi = 0;
            return;
        }
        double t0 = (a - v0) / k, t1 = (b - v0) / k;
        if (t0 > t1) std::swap(t0, t1);
        lo = std::max(lo, t0), hi = std::min(hi, t1);
    };
    clip((base - q0).dot(m), dir.dot(m), -g, g);
    clip((base - q0).dot(e), dir.dot(e), 0, len);
    if (!(hi > lo)) return pieces;
    std::vector<std::pair<double, double>> out;
    for (const auto& [a, b] : pieces) {
        if (b <= lo || a >= hi) {
            out.push_back({a, b});
            continue;
        }
        if (lo - a >= MIN_PIECE) out.push_back({a, lo});
        if (b - hi >= MIN_PIECE) out.push_back({hi, b});
    }
    return out;
}

double mainAxisAngle(const Loops& loops) {
    double A = 0, cx = 0, cy = 0, ixx = 0, iyy = 0, ixy = 0;
    for (const auto& l : loops)
        for (size_t i = 0; i < l.size(); ++i) {
            const Point2& a = l[i];
            const Point2& b = l[(i + 1) % l.size()];
            const double c = a.x() * b.y() - b.x() * a.y();
            A += c / 2;
            cx += (a.x() + b.x()) * c / 6;
            cy += (a.y() + b.y()) * c / 6;
            ixx += (a.y() * a.y() + a.y() * b.y() + b.y() * b.y()) * c / 12;
            iyy += (a.x() * a.x() + a.x() * b.x() + b.x() * b.x()) * c / 12;
            ixy += (a.x() * b.y() + 2 * a.x() * a.y() + 2 * b.x() * b.y() + b.x() * a.y()) * c / 24;
        }
    if (std::abs(A) < 1e-12) return 0;
    cx /= A, cy /= A;
    const double sxx = iyy / A - cx * cx, syy = ixx / A - cy * cy, sxy = ixy / A - cx * cy;
    if (std::abs(sxx - syy) < 1e-9 * (sxx + syy) && std::abs(sxy) < 1e-9 * (sxx + syy)) return 0;
    double phi = 0.5 * std::atan2(2 * sxy, sxx - syy);
    if (phi < 0) phi += PI;
    return phi;
}

std::optional<std::pair<Point2, Point2>> clipToBox(const Point2& a, const Point2& b, const Eigen::AlignedBox2d& box) {
    double t0 = 0, t1 = 1;
    const Point2 dd = b - a;
    for (int c = 0; c < 2; ++c) {
        for (const auto& [p, q] : {std::pair{-dd[c], a[c] - box.min()[c]}, std::pair{dd[c], box.max()[c] - a[c]}}) {
            if (p == 0) {
                if (q < 0) return std::nullopt;
                continue;
            }
            const double r = q / p;
            if (p < 0) t0 = std::max(t0, r);
            else t1 = std::min(t1, r);
        }
    }
    if (t0 > t1) return std::nullopt;
    return std::pair<Point2, Point2>{a + t0 * dd, a + t1 * dd};
}

double hatchAngleFor(const Loops& loops, double th, const std::vector<std::pair<Point2, Point2>>& axes) {
    Eigen::AlignedBox2d box;
    for (const auto& l : loops)
        for (const auto& p : l) box.extend(p);
    if (box.isEmpty()) return th;
    const double minLen = HATCH_PARALLEL_MIN_SHARE * box.diagonal().norm();
    auto parallel = [&](const Point2& e) {
        if (e.norm() < minLen) return false;
        double d = std::fmod(std::atan2(e.y(), e.x()) - th, PI);
        if (d < 0) d += PI;
        return std::min(d, PI - d) <= HATCH_PARALLEL_TOL;
    };
    bool hit = false;
    for (const auto& l : loops)
        for (size_t i = 0; i < l.size() && !hit; ++i) hit = parallel(l[(i + 1) % l.size()] - l[i]);
    for (const auto& [a, b] : axes) {
        if (hit) break;
        if (const auto in = clipToBox(a, b, box)) hit = parallel(in->second - in->first);
    }
    if (!hit) return th;
    const double t = std::fmod(th, PI);
    return t > 0 && t < PI / 2 ? HATCH_ALT_ANGLE : PI - HATCH_ALT_ANGLE;
}

std::vector<std::pair<double, double>> linePieces(const Loops& loops, const Point2& pos, const Point2& dir, const Point2& nu, double c) {
    std::vector<double> ts;
    for (const auto& l : loops)
        for (size_t i = 0; i < l.size(); ++i) {
            const Point2& a = l[i];
            const Point2& b = l[(i + 1) % l.size()];
            const double ca = (a - pos).dot(nu), cb = (b - pos).dot(nu);
            if (ca == cb) continue;
            const double mn = std::min(ca, cb), mx = std::max(ca, cb);
            if (c < mn || c >= mx) continue;
            const double t = (c - ca) / (cb - ca);
            ts.push_back((a + t * (b - a) - pos).dot(dir));
        }
    std::sort(ts.begin(), ts.end());
    std::vector<std::pair<double, double>> out;
    for (size_t i = 0; i + 1 < ts.size(); i += 2)
        if (ts[i + 1] - ts[i] >= MIN_PIECE) out.push_back({ts[i], ts[i + 1]});
    return out;
}

void dashPieces(double t0, double t1, double period, double shift, double dash, std::vector<std::pair<double, double>>& out) {
    for (double q = std::floor((t0 - shift - dash) / period); q * period + shift <= t1; q += 1) {
        const double a = std::max(t0, q * period + shift), b = std::min(t1, q * period + shift + dash);
        if (b - a >= MIN_PIECE) out.push_back({a, b});
    }
}

bool isOdd(long long v) { return (v % 2 + 2) % 2 == 1; }

bool insideGroup(const Loops& loops, const Point2& p) {
    bool in = false;
    for (const auto& l : loops)
        for (size_t i = 0; i < l.size(); ++i) {
            const Point2& a = l[i];
            const Point2& b = l[(i + 1) % l.size()];
            if ((a.y() > p.y()) != (b.y() > p.y()) && p.x() < a.x() + (p.y() - a.y()) / (b.y() - a.y()) * (b.x() - a.x())) in = !in;
        }
    return in;
}

void clipChord(const Loops& loops, const Point2& a, const Point2& b, const std::string& role, std::vector<Primitive>& out) {
    const Point2 d = b - a;
    std::vector<double> ss = {0.0, 1.0};
    for (const auto& l : loops)
        for (size_t i = 0; i < l.size(); ++i) {
            const Point2& p = l[i];
            const Point2 e = l[(i + 1) % l.size()] - p;
            const double den = d.x() * e.y() - d.y() * e.x();
            if (den == 0) continue;
            const Point2 w = p - a;
            const double s = (w.x() * e.y() - w.y() * e.x()) / den, u = (w.x() * d.y() - w.y() * d.x()) / den;
            if (s > 0 && s < 1 && u >= 0 && u < 1) ss.push_back(s);
        }
    std::sort(ss.begin(), ss.end());
    for (size_t i = 0; i + 1 < ss.size(); ++i) {
        const Point2 p = a + ss[i] * d, q = a + ss[i + 1] * d;
        if ((q - p).norm() < MIN_PIECE || !insideGroup(loops, (p + q) / 2)) continue;
        out.push_back(makeLine(p, q, LineType::Solid, Weight::Thin, role));
    }
}

template <class Filter>
void lineFamily(const Loops& loops, const Point2& pos, double th, double h, const std::string& role, std::vector<Primitive>& out, Filter filter) {
    const Point2 dir(std::cos(th), std::sin(th)), nu(-std::sin(th), std::cos(th));
    double lo = 1e300, hi = -1e300;
    for (const auto& l : loops)
        for (const auto& p : l) {
            const double c = (p - pos).dot(nu);
            lo = std::min(lo, c);
            hi = std::max(hi, c);
        }
    for (long long j = (long long)std::ceil(lo / h); j * h <= hi; ++j) {
        const double c = j * h;
        const Point2 base = pos + c * nu;
        for (const auto& [t0, t1] : filter(j, linePieces(loops, pos, dir, nu, c)))
            out.push_back(makeLine(base + t0 * dir, base + t1 * dir, LineType::Solid, Weight::Thin, role));
    }
}

}

HatchStyle hatchStyle(int rank, double size, double scale) {
    const double c = std::max(0.0, size) / std::sqrt(3.0) * scale;
    double h = std::clamp(std::round(2 * c / HATCH_DIVISOR) / 2, HATCH_MIN_MM, HATCH_MAX_MM);
    const int r = std::max(0, rank);
    h = std::clamp(h * (1 + 0.5 * ((r / 2) % 3)), HATCH_MIN_MM, HATCH_MAX_MM);
    return {r % 2 == 0 ? PI / 4 : 3 * PI / 4, h};
}

std::vector<HatchStyle> partHatchStyles(const kernel::Kernel& k, std::vector<std::string> drawnKeys,
                                        const std::vector<kernel::PlacedShape>& drawn, std::vector<std::string> modelKeys,
                                        const std::vector<kernel::PlacedShape>& modelBodies, double scale) {
    if (drawnKeys.size() != drawn.size()) {
        drawnKeys.clear();
        for (size_t i = 0; i < drawn.size(); ++i) drawnKeys.push_back("#" + std::to_string(i));
    }
    const std::vector<kernel::PlacedShape>* sized = &modelBodies;
    if (modelKeys.size() != modelBodies.size() || modelKeys.empty()) modelKeys = drawnKeys, sized = &drawn;
    std::vector<std::string> order;
    std::map<std::string, BBox3> boxes;
    auto add = [&](const std::string& key, const kernel::PlacedShape& b) {
        if (std::find(order.begin(), order.end(), key) == order.end()) order.push_back(key);
        auto [it, fresh] = boxes.try_emplace(key);
        if (fresh) it->second.setEmpty();
        it->second.extend(kernel::measure(k).bbox(b.shape));
    };
    for (size_t i = 0; i < modelKeys.size(); ++i) add(modelKeys[i], (*sized)[i]);
    for (size_t i = 0; i < drawnKeys.size(); ++i)
        if (!boxes.count(drawnKeys[i])) add(drawnKeys[i], drawn[i]);
    std::vector<HatchStyle> out;
    for (const auto& key : drawnKeys) {
        const int rank = int(std::find(order.begin(), order.end(), key) - order.begin());
        const BBox3& b = boxes.at(key);
        out.push_back(hatchStyle(rank, b.isEmpty() ? 0.0 : b.diagonal().norm(), scale));
    }
    return out;
}

void appendHatch(const std::vector<kernel::SectionRegion>& regions, const ToSheet& toSheet, const Point2& pos, const std::string& role,
                 std::vector<Primitive>& out, const std::vector<HatchKind>& kinds, const std::vector<HatchStyle>& styles,
                 const std::vector<std::pair<Point2, Point2>>& axes, bool blackenNarrow, bool edgesLong) {
    std::map<int, Loops> groups;
    std::map<int, double> areas;
    for (const auto& r : regions) {
        Loops loops;
        for (const auto& l : r.loops) {
            std::vector<Point2> q;
            for (const auto& p : l) q.push_back(toSheet(p));
            loops.push_back(std::move(q));
        }
        areas[r.item] += regionArea(loops);
        auto& g = groups[r.item];
        for (auto& l : loops) g.push_back(std::move(l));
    }
    using Pieces = std::vector<std::pair<double, double>>;
    struct Group {
        int item = 0;
        const Loops* loops = nullptr;
        bool narrow = false;
        bool edges = false;
        HatchKind kind = HatchKind::Metal;
        double h = 0, th = 0, off = 0;
    };
    std::vector<Group> gs;
    for (const auto& [item, loops] : groups) {
        const double A = areas[item];
        if (!(A > 0)) continue;
        Group g;
        g.item = item;
        g.loops = &loops;
        double perimeter = 0;
        for (const auto& l : loops)
            for (size_t i = 0; i < l.size(); ++i) perimeter += (l[(i + 1) % l.size()] - l[i]).norm();
        g.narrow = blackenNarrow && perimeter > 0 && 2 * A / perimeter < NARROW_SECTION_MM;
        if (const double w = perimeter > 0 ? 2 * A / perimeter : 0; edgesLong && !g.narrow && w >= NARROW_SECTION_MM && w < HATCH_EDGE_MAX_MM)
            g.edges = perimeter / 2 >= HATCH_EDGE_RATIO * w;
        if (item >= 0 && size_t(item) < styles.size()) {
            g.h = styles[size_t(item)].step, g.th = styles[size_t(item)].angle;
        } else {
            g.h = std::clamp(std::round(2 * std::sqrt(A) / HATCH_DIVISOR) / 2, HATCH_MIN_MM, HATCH_MAX_MM);
            g.h = std::clamp(g.h * (1 + 0.5 * ((item / 2) % 3)), HATCH_MIN_MM, HATCH_MAX_MM);
            g.th = item % 2 == 0 ? PI / 4 : 3 * PI / 4;
        }
        g.kind = item >= 0 && size_t(item) < kinds.size() ? kinds[size_t(item)] : HatchKind::Metal;
        g.th = hatchAngleFor(loops, g.th, axes);
        gs.push_back(g);
    }
    std::vector<std::vector<std::vector<std::pair<Point2, Point2>>>> shared(gs.size(), std::vector<std::vector<std::pair<Point2, Point2>>>(gs.size()));
    for (size_t a = 0; a < gs.size(); ++a)
        for (size_t b = a + 1; b < gs.size(); ++b) shared[a][b] = shared[b][a] = sharedBoundary(*gs[a].loops, *gs[b].loops);
    auto family = [](const Group& g) { return g.kind == HatchKind::Metal || g.kind == HatchKind::Nonmetal || g.kind == HatchKind::Stone; };
    auto sameLines = [](const Group& x, const Group& y) {
        const double period = x.kind == HatchKind::Nonmetal && y.kind == HatchKind::Nonmetal ? PI / 2 : PI;
        double d = std::fmod(std::abs(x.th - y.th), period);
        d = std::min(d, period - d);
        if (d > 1e-9 || std::abs(x.h - y.h) > 1e-9) return false;
        double o = std::fmod(std::abs(x.off - y.off), x.h);
        return std::min(o, x.h - o) < 1e-9;
    };
    for (size_t b = 0; b < gs.size(); ++b) {
        if (gs[b].narrow || !family(gs[b])) continue;
        auto clash = [&](const Group& g) {
            for (size_t a = 0; a < b; ++a)
                if (!gs[a].narrow && family(gs[a]) && !shared[a][b].empty() && sameLines(gs[a], g)) return true;
            return false;
        };
        if (!clash(gs[b])) continue;
        const Group g0 = gs[b];
        const double h15 = std::clamp(1.5 * g0.h, HATCH_MIN_MM, HATCH_MAX_MM);
        for (const auto& [flip, off, step] : std::vector<std::tuple<bool, double, double>>{
                 {true, 0, g0.h}, {false, 0.5, g0.h}, {true, 0.5, g0.h}, {false, 0, h15}, {true, 0, h15}, {false, 0.5, h15}, {true, 0.5, h15}}) {
            Group g = g0;
            g.th = flip ? PI - g0.th : g0.th;
            g.h = step;
            g.off = off * step;
            if (!clash(g)) {
                gs[b] = g;
                break;
            }
        }
    }
    for (size_t gi = 0; gi < gs.size(); ++gi) {
        const Loops& loops = *gs[gi].loops;
        if (gs[gi].narrow) {
            std::vector<std::pair<Point2, Point2>> gaps;
            for (size_t a = 0; a < gi; ++a)
                if (gs[a].narrow) gaps.insert(gaps.end(), shared[a][gi].begin(), shared[a][gi].end());
            const double th = PI / 4;
            const Point2 dir(std::cos(th), std::sin(th)), nu(-std::sin(th), std::cos(th));
            lineFamily(loops, pos, th, NARROW_FILL_STEP_MM, role, out, [&](long long j, Pieces p) {
                if (gaps.empty()) return p;
                const Point2 base = pos + double(j) * NARROW_FILL_STEP_MM * nu;
                for (const auto& [q0, q1] : gaps) p = withoutBand(p, base, dir, q0, q1, NARROW_GAP_MM);
                return p;
            });
            continue;
        }
        if (gs[gi].edges) {
            const double phi = mainAxisAngle(loops), th = phi + HATCH_EDGE_ANGLE;
            const Point2 a(std::cos(phi), std::sin(phi)), dir(std::cos(th), std::sin(th)), nu(-std::sin(th), std::cos(th));
            double s0 = 1e300, s1 = -1e300;
            for (const auto& l : loops)
                for (const auto& q : l) s0 = std::min(s0, q.dot(a)), s1 = std::max(s1, q.dot(a));
            const double h = gs[gi].h;
            lineFamily(loops, pos, th, h, role, out, [&](long long j, Pieces p) {
                const Point2 base = pos + double(j) * h * nu;
                Pieces kept;
                for (const auto& [t0, t1] : p) {
                    const double s = (base + (t0 + t1) / 2 * dir).dot(a);
                    const double m = std::fmod(s - s0, HATCH_EDGE_PERIOD_MM);
                    if (s - s0 <= HATCH_EDGE_END_MM || s1 - s <= HATCH_EDGE_END_MM || std::abs(m - HATCH_EDGE_PERIOD_MM / 2) <= HATCH_EDGE_PATCH_MM / 2)
                        kept.emplace_back(t0, t1);
                }
                return kept;
            });
            continue;
        }
        const double h = gs[gi].h, th = gs[gi].th;
        const HatchKind kind = gs[gi].kind;
        const Point2 origin = pos + gs[gi].off * Point2(-std::sin(th), std::cos(th));
        const auto solid = [](long long, Pieces p) { return p; };
        switch (kind) {
        case HatchKind::Metal:
            lineFamily(loops, origin, th, h, role, out, solid);
            break;
        case HatchKind::Nonmetal:
            lineFamily(loops, origin, th, h, role, out, solid);
            lineFamily(loops, origin, th + PI / 2, h, role, out, solid);
            break;
        case HatchKind::Stone:
            lineFamily(loops, origin, th, h, role, out, [h](long long j, Pieces p) {
                if (!isOdd(j)) return p;
                Pieces d;
                for (const auto& [a, b] : p) dashPieces(a, b, 1.5 * h, 0, h, d);
                return d;
            });
            break;
        case HatchKind::Glass:
            lineFamily(loops, origin, mainAxisAngle(loops) + GLASS_ANGLE, h, role, out, [h](long long j, Pieces p) {
                const long long g = (long long)std::floor(double(j) / 3);
                Pieces d;
                if (isOdd(g)) return d;
                const double shift = isOdd((long long)std::floor(double(g) / 2)) ? 3 * h : 0;
                for (const auto& [a, b] : p) dashPieces(a, b, 6 * h, shift, 2 * h, d);
                return d;
            });
            break;
        case HatchKind::Liquid:
            lineFamily(loops, origin, 0, h, role, out, [h](long long j, Pieces p) {
                if (!isOdd(j)) return p;
                Pieces d;
                for (const auto& [a, b] : p) dashPieces(a, b, 3 * h, 0, 2 * h, d);
                return d;
            });
            break;
        case HatchKind::Ceramic: {
            const Point2 nu(-std::sin(th), std::cos(th));
            lineFamily(loops, origin, th, 2 * h, role, out, solid);
            lineFamily(loops, origin + HATCH_PAIR_GAP * h * nu, th, 2 * h, role, out, solid);
            break;
        }
        case HatchKind::Concrete:
            lineFamily(loops, origin, th, h, role, out, [h](long long j, Pieces p) {
                if (!isOdd(j)) return p;
                Pieces d;
                for (const auto& [a, b] : p) {
                    dashPieces(a, b, 1.5 * h, 0, 0.9 * h, d);
                    dashPieces(a, b, 1.5 * h, 1.15 * h, HATCH_DOT_MM, d);
                }
                std::sort(d.begin(), d.end());
                return d;
            });
            break;
        case HatchKind::Ground: {
            const Point2 dir(std::cos(th), std::sin(th)), nu(-std::sin(th), std::cos(th));
            const double w = HATCH_STRIP_STEPS * h;
            lineFamily(loops, origin, th, h, role, out, [&, h, w](long long j, Pieces p) {
                const Point2 base = origin + double(j) * h * nu;
                auto nearContour = [&](double t) {
                    const Point2 X = base + t * dir;
                    for (const auto& l : loops)
                        for (size_t i = 0; i < l.size(); ++i)
                            if (geom2::distToSegment(X, l[i], l[(i + 1) % l.size()]) <= w) return true;
                    return false;
                };
                Pieces d;
                for (const auto& [a, b] : p) {
                    const int n = std::max(1, int(std::ceil((b - a) / HATCH_STRIP_SAMPLE_MM)));
                    double start = -1;
                    for (int k = 0; k <= n; ++k) {
                        const double t = a + (b - a) * k / n;
                        const bool in = nearContour(t);
                        if (in && start < 0) start = t;
                        if ((!in || k == n) && start >= 0) {
                            const double e = in ? t : a + (b - a) * (k - 1) / n;
                            if (e - start >= MIN_PIECE) d.push_back({start, e});
                            start = -1;
                        }
                    }
                }
                return d;
            });
            break;
        }
        case HatchKind::Mesh:
            lineFamily(loops, origin, mainAxisAngle(loops) + PI / 2, h, role, out, solid);
            break;
        case HatchKind::Backfill:
            lineFamily(loops, origin, 0, h, role, out, [h](long long j, Pieces p) {
                Pieces d;
                for (const auto& [a, b] : p) dashPieces(a, b, h, isOdd(j) ? h / 2 : 0, HATCH_DOT_MM, d);
                return d;
            });
            lineFamily(loops, origin, th, h / 3, role, out, [h](long long j, Pieces p) {
                const long long g = (long long)std::floor(double(j) / 3);
                Pieces d;
                if (((g % 4) + 4) % 4 != 0) return d;
                const double shift = isOdd((long long)std::floor(double(g) / 4)) ? 4 * h : 0;
                for (const auto& [a, b] : p) dashPieces(a, b, 8 * h, shift, h, d);
                return d;
            });
            break;
        case HatchKind::Wood: {
            Eigen::AlignedBox2d box;
            for (const auto& l : loops)
                for (const auto& p : l) box.extend(p);
            const Point2 Z = box.center();
            double R = 0;
            for (const auto& l : loops)
                for (const auto& p : l) R = std::max(R, (p - Z).norm());
            const long long K = (long long)std::ceil(R / h);
            for (long long k = 1; k <= K; ++k) {
                const double r = double(k) * h;
                const int n = std::max(16, int(std::ceil(2 * PI * r / (h / 2))));
                auto vertex = [&](int m) { return Point2(Z + r * Point2(std::cos(2 * PI * m / n), std::sin(2 * PI * m / n))); };
                for (int m = 0; m < n; ++m) clipChord(loops, vertex(m), vertex(m + 1), role, out);
            }
            break;
        }
        }
    }
}

namespace {

bool insideArc(const Point2& q, double rho, const Point2& c, double R, bool& full, double& from, double& span) {
    const double D = (c - q).norm();
    full = false;
    if (D + rho <= R) {
        full = true;
        return true;
    }
    if (D >= R + rho || rho >= D + R || D == 0) return false;
    const double cb = std::clamp((D * D + rho * rho - R * R) / (2 * D * rho), -1.0, 1.0);
    const double beta = std::acos(cb);
    const double phi = std::atan2(c.y() - q.y(), c.x() - q.x());
    from = phi - beta;
    span = 2 * beta;
    return span > 0;
}

void emitArc(const Primitive& src, double a, double b, std::vector<Primitive>& out) {
    if (b - a < 1e-12) return;
    Primitive p = src;
    p.kind = PrimitiveKind::Arc;
    p.points.clear();
    p.start = a;
    p.end = b;
    out.push_back(std::move(p));
}

void intersectAngular(double x, double w, double span, std::vector<std::pair<double, double>>& parts) {
    for (double shift : {0.0, -2 * PI}) {
        const double lo = std::max(0.0, x + shift), hi = std::min(span, x + shift + w);
        if (hi > lo) parts.push_back({lo, hi});
    }
}

bool clipSegment(const Point2& a, const Point2& b, const Point2& c, double R, double& t0, double& t1) {
    const Point2 d = b - a, f = a - c;
    const double A = d.squaredNorm(), B = 2 * f.dot(d), C = f.squaredNorm() - R * R;
    if (A == 0) {
        if (C > 0) return false;
        t0 = 0, t1 = 1;
        return true;
    }
    const double disc = B * B - 4 * A * C;
    if (disc < 0) return false;
    const double sq = std::sqrt(disc);
    t0 = std::max(0.0, (-B - sq) / (2 * A));
    t1 = std::min(1.0, (-B + sq) / (2 * A));
    return t1 > t0;
}

}

void clipToCircle(const Primitive& p, const Point2& c, double R, std::vector<Primitive>& out) {
    switch (p.kind) {
        case PrimitiveKind::Line: {
            double t0, t1;
            if (p.points.size() != 2 || !clipSegment(p.points[0], p.points[1], c, R, t0, t1)) return;
            const Point2 a = p.points[0] + t0 * (p.points[1] - p.points[0]), b = p.points[0] + t1 * (p.points[1] - p.points[0]);
            if ((b - a).norm() < MIN_PIECE) return;
            Primitive q = p;
            q.points = {a, b};
            out.push_back(std::move(q));
            return;
        }
        case PrimitiveKind::Polyline: {
            const size_t n = p.points.size();
            if (n < 2) return;
            bool allInside = true;
            for (const auto& q : p.points) allInside = allInside && (q - c).norm() <= R;
            if (allInside) {
                out.push_back(p);
                return;
            }
            const size_t segs = p.closed ? n : n - 1;
            Primitive run = p;
            run.closed = false;
            run.points.clear();
            auto flush = [&] {
                if (run.points.size() >= 2) out.push_back(run);
                run.points.clear();
            };
            for (size_t i = 0; i < segs; ++i) {
                const Point2& a = p.points[i];
                const Point2& b = p.points[(i + 1) % n];
                double t0, t1;
                if (!clipSegment(a, b, c, R, t0, t1)) {
                    flush();
                    continue;
                }
                const Point2 s = a + t0 * (b - a), e = a + t1 * (b - a);
                if (run.points.empty() || t0 > 0) {
                    flush();
                    run.points.push_back(s);
                }
                run.points.push_back(e);
                if (t1 < 1) flush();
            }
            flush();
            return;
        }
        case PrimitiveKind::Circle: {
            bool full;
            double from, span;
            if (!insideArc(p.center, p.radius, c, R, full, from, span)) return;
            if (full) {
                out.push_back(p);
                return;
            }
            emitArc(p, from, from + span, out);
            return;
        }
        case PrimitiveKind::Arc: {
            bool full;
            double from, span;
            if (!insideArc(p.center, p.radius, c, R, full, from, span)) return;
            if (full) {
                out.push_back(p);
                return;
            }
            double arcSpan = p.end - p.start;
            while (arcSpan <= 0) arcSpan += 2 * PI;
            const double x = geom2::ccwSweep(p.start, from);
            std::vector<std::pair<double, double>> parts;
            intersectAngular(x, span, arcSpan, parts);
            std::sort(parts.begin(), parts.end());
            for (const auto& [lo, hi] : parts) emitArc(p, p.start + lo, p.start + hi, out);
            return;
        }
        case PrimitiveKind::Text:
            if ((p.position - c).norm() <= R) out.push_back(p);
            return;
        case PrimitiveKind::Image:
            if (p.points.size() == 2 &&
                Eigen::AlignedBox2d(p.points[0], p.points[1]).squaredExteriorDistance(c) <= R * R)
                out.push_back(p);
            return;
    }
}

Eigen::AlignedBox2d primitivesBox(const std::vector<Primitive>& prims) {
    Eigen::AlignedBox2d b;
    for (const auto& p : prims) {
        for (const auto& q : p.points) b.extend(q);
        if (p.kind == PrimitiveKind::Circle || p.kind == PrimitiveKind::Arc) {
            b.extend(p.center + Point2(p.radius, p.radius));
            b.extend(p.center - Point2(p.radius, p.radius));
        }
        if (p.kind == PrimitiveKind::Text) b.extend(p.position);
    }
    return b;
}

}

}
