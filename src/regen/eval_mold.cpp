// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"
#include "regen/regen.h"
#include "regen/naming.h"
#include "regen/resolve_axis.h"

#include "kernel/algorithms.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_forming.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_sheet.h"
#include "kernel/kernel_tessellation.h"
#include "kernel/kernel_topology.h"
#include "kernel/tessellation.h"
#include "mold/mold.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace construe::regen::detail {

namespace {

struct Frame {
    Vec3 x = Vec3::UnitX(), y = Vec3::UnitY(), z = Vec3::UnitZ();
    Point3 local(const Point3& p) const { return Point3(p.dot(x), p.dot(y), p.dot(z)); }
    Point3 world(const Point3& q) const { return q.x() * x + q.y() * y + q.z() * z; }
};

Frame frameOf(const Vec3& dir) {
    Frame f;
    f.z = dir.normalized();
    Vec3 x = Vec3::UnitX() - f.z * f.z.x();
    if (x.norm() < 1e-9) x = -Vec3::UnitZ() - f.z * (-f.z.z());
    f.x = x.normalized();
    f.y = f.z.cross(f.x);
    return f;
}

Json point(const Point3& p) { return Json::array({p.x(), p.y(), p.z()}); }
Point3 point(const Json& j) { return Point3(j[0].get<double>(), j[1].get<double>(), j[2].get<double>()); }

std::optional<Vec3> drawDirection(Ctx& c, const PartState& in, const Json& d) {
    const auto a = resolveAxis(c, in, d["direction"], "/direction", AxisField{AXIS_ANY | AXIS_NORMAL, "direction", {}});
    if (!a) return std::nullopt;
    Vec3 dir = a->dir.normalized();
    if (d.value("reverse", false)) dir = -dir;
    return dir;
}

const Body* oneBody(Ctx& c, const PartState& in) {
    if (in.bodies.size() != 1) {
        c.error(Error("REGEN_MOLD_ONE_BODY").with("count", double(in.bodies.size())));
        return nullptr;
    }
    return &in.bodies.front();
}

double minAngleOf(Ctx& c, const Json& d) {
    if (!d.contains("minAngle")) return mold::MOLD_DRAFT_MIN_DEFAULT;
    const auto a = c.field(d["minAngle"].get<std::string>(), expr::ANGLE, "/minAngle");
    return a ? *a : mold::MOLD_DRAFT_MIN_DEFAULT;
}

Json chainsJson(Ctx& c, const std::vector<mold::Chain>& chains) {
    Json out = Json::array();
    for (const auto& ch : chains) {
        Json pts = Json::array();
        for (const auto& p : ch.points) pts.push_back(point(p));
        out.push_back({{"points", pts}, {"closed", ch.closed}});
        if (!ch.closed && !ch.points.empty()) c.warning(Error("REGEN_MOLD_CHAIN_OPEN").with("at", pointText(ch.points.back())));
    }
    return out;
}

std::vector<std::string> faceNames(const PartState& in, int body, const std::vector<int>& faces) {
    std::vector<std::string> out;
    for (int f : faces)
        for (const auto& fe : in.names.faces)
            if (fe.body == body && fe.face == f) {
                out.push_back(fe.full);
                break;
            }
    return out;
}

struct Parting {
    mold::DraftAnalysis analysis;
    std::vector<mold::Chain> chains;
};

std::optional<Parting> parting(Ctx& c, const kernel::Shape& body, const Vec3& dir, double minAngle) {
    Parting p;
    auto a = mold::analyzeDraft(c.k, body, {dir, minAngle});
    if (!a) {
        c.kernelError(a.error());
        return std::nullopt;
    }
    p.analysis = std::move(*a);
    auto pls = mold::partingPolylines(c.k, body, p.analysis, dir);
    if (!pls) {
        c.kernelError(pls.error());
        return std::nullopt;
    }
    p.chains = mold::chainPolylines(*pls);
    return p;
}

std::optional<kernel::OpResult> frameBox(Ctx& c, const Frame& fr, const Point3& lo, const Point3& hi, double radius, int base) {
    kernel::Profile p;
    p.plane.origin = fr.world(Point3(0, 0, lo.z()));
    p.plane.x = fr.x, p.plane.y = fr.y, p.plane.normal = fr.z;
    const double r = std::clamp(radius, 0.0, 0.499 * std::min(hi.x() - lo.x(), hi.y() - lo.y()));
    auto at = [&](double u, double v) { return fr.world(Point3(u, v, lo.z())); };
    int n = 0;
    auto line = [&](double u1, double v1, double u2, double v2) {
        kernel::Segment3 s;
        s.id = "e" + std::to_string(base + ++n);
        s.p1 = at(u1, v1), s.p2 = at(u2, v2);
        p.outer.segments.push_back(s);
    };
    auto arc = [&](double cu, double cv, double su, double sv, double eu, double ev) {
        kernel::Segment3 s;
        s.id = "e" + std::to_string(base + ++n);
        s.kind = kernel::Segment3::Kind::Arc;
        s.center = at(cu, cv), s.radius = r, s.start = at(su, sv), s.end = at(eu, ev);
        p.outer.segments.push_back(s);
    };
    const double x0 = lo.x(), y0 = lo.y(), x1 = hi.x(), y1 = hi.y();
    line(x0 + r, y0, x1 - r, y0);
    if (r > 0) arc(x1 - r, y0 + r, x1 - r, y0, x1, y0 + r);
    line(x1, y0 + r, x1, y1 - r);
    if (r > 0) arc(x1 - r, y1 - r, x1, y1 - r, x1 - r, y1);
    line(x1 - r, y1, x0 + r, y1);
    if (r > 0) arc(x0 + r, y1 - r, x0 + r, y1, x0, y1 - r);
    line(x0, y1 - r, x0, y0 + r);
    if (r > 0) arc(x0 + r, y0 + r, x0, y0 + r, x0 + r, y0);
    kernel::Extent e;
    e.kind = kernel::Extent::Kind::Blind;
    e.depth = hi.z() - lo.z();
    auto res = kernel::build(c.k).extrude(p, e, false, c.cancel);
    if (!res) {
        c.kernelError(res.error());
        return std::nullopt;
    }
    return std::move(*res);
}

void extendBox(const kernel::Kernel& k, const kernel::Shape& s, const Frame& fr, Point3& lo, Point3& hi) {
    auto t = kernel::tessellation(k).tessellate(s, kernel::TessParams(mold::MOLD_SAMPLE_DEFLECTION, 0.5));
    if (!t) return;
    for (const auto& m : t->faces)
        for (size_t v = 0; v + 2 < m.positions.size(); v += 3) {
            const Point3 q = fr.local(Point3(m.positions[v], m.positions[v + 1], m.positions[v + 2]));
            lo = lo.cwiseMin(q), hi = hi.cwiseMax(q);
        }
}

std::optional<std::pair<kernel::Shape, std::vector<std::string>>> boolOp(Ctx& c, kernel::BoolKind kind, const kernel::Shape& a,
                                                                         const std::vector<std::string>& ab, const kernel::Shape& b,
                                                                         const std::vector<std::string>& bb) {
    auto r = kernel::booleans(c.k).boolean(kind, a, b, c.cancel);
    if (!r) {
        c.kernelError(r.error());
        return std::nullopt;
    }
    c.kernelWarnings(r->warnings);
    std::vector<Error> nw;
    auto bases = naming::assignBases(naming::OpKind::Boolean, c.f.id(), *r, {inputOf(ab), inputOf(bb)}, &nw);
    for (auto& w : nw) c.warning(w);
    return std::pair{r->shape, std::move(bases)};
}

std::vector<std::string> carriedBases(const kernel::OpResult& r, const std::vector<std::string>& src) {
    std::vector<std::string> out(r.history.faceOrigins.size());
    for (size_t i = 0; i < out.size(); ++i)
        for (const auto& o : r.history.faceOrigins[i])
            if (o.kind == kernel::Origin::Kind::FromFace && o.input.face >= 0 && size_t(o.input.face) < src.size()) out[i] = src[size_t(o.input.face)];
    return out;
}

const Json* moldReport(const PartState& in, const std::string& id) {
    auto it = in.molds.find(id);
    return it == in.molds.end() ? nullptr : &it->second;
}

int bodyIndex(const PartState& st, const std::string& id) {
    for (size_t i = 0; i < st.bodies.size(); ++i)
        if (st.bodies[i].id == id) return int(i);
    return -1;
}

const Json* needMold(Ctx& c, const PartState& in, const Json& d) {
    const std::string id = d.value("mold", std::string());
    const Json* r = moldReport(in, id);
    if (!r || r->value("kind", std::string()) != "mold") {
        c.error(Error("REGEN_INPUT_ERROR").with("id", id), "/mold");
        return nullptr;
    }
    return r;
}

Frame frameFrom(const Json& r) {
    Frame f;
    f.x = Vec3(r["frame"]["x"][0], r["frame"]["x"][1], r["frame"]["x"][2]);
    f.y = Vec3(r["frame"]["y"][0], r["frame"]["y"][1], r["frame"]["y"][2]);
    f.z = Vec3(r["frame"]["z"][0], r["frame"]["z"][1], r["frame"]["z"][2]);
    return f;
}

bool extractBody(Ctx& c, PartState& st, const std::vector<std::string>& ids, const kernel::Shape& tool, const std::vector<std::string>& toolBases,
                 const std::string& newId, std::vector<std::string>& touched) {
    kernel::Shape piece;
    std::vector<std::string> pieceBases;
    for (const auto& id : ids) {
        const int bi = bodyIndex(st, id);
        if (bi < 0) continue;
        Body& b = st.bodies[size_t(bi)];
        auto common = boolOp(c, kernel::BoolKind::Intersect, b.shape, b.bases, tool, toolBases);
        if (!common) return false;
        if (kernel::mass(c.k).volume(common->first) < 1e-9) continue;
        auto rest = boolOp(c, kernel::BoolKind::Subtract, b.shape, b.bases, tool, toolBases);
        if (!rest) return false;
        b.shape = rest->first, b.bases = rest->second;
        touched.push_back(id);
        if (piece.null()) {
            piece = common->first, pieceBases = common->second;
        } else {
            auto u = boolOp(c, kernel::BoolKind::Union, piece, pieceBases, common->first, common->second);
            if (!u) return false;
            piece = u->first, pieceBases = u->second;
        }
    }
    if (piece.null()) {
        c.error(refGeometry("faces", "region outside the mould"));
        return false;
    }
    Body nb;
    nb.id = newId;
    nb.shape = piece;
    nb.bases = pieceBases;
    st.bodies.push_back(nb);
    return true;
}

double wallThickness(const kernel::Kernel& k, const kernel::Shape& body, const Point3& p) {
    double best = std::numeric_limits<double>::infinity();
    int face = -1;
    Point3 q = p;
    for (int f = 0; f < kernel::topology(k).counts(body).faces; ++f) {
        const Point3 x = kernel::geometry(k).closestPointOnFace(body, f, p);
        if ((x - p).norm() < best) best = (x - p).norm(), face = f, q = x;
    }
    if (face < 0) return 0;
    const Vec3 n = kernel::geometry(k).faceNormalAt(body, face, q).normalized();
    double prev = 0;
    for (double t = 0.1; t <= 50; t += 0.05) {
        const double d = kernel::measure(k).distanceToShape(body, q - t * n);
        if (t > 0.2 && d < 0.03 && d <= prev) return t;
        prev = d;
    }
    return 0;
}

}

EvalPtr evalPartingLine(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st) {
    const Json& d = c.f.pattern()->def();
    const Body* b = oneBody(c, *input);
    const auto dir = drawDirection(c, *input, d);
    const double minAngle = minAngleOf(c, d);
    if (!b || !dir || c.hasError()) return finish(c, input);
    auto p = parting(c, b->shape, *dir, minAngle);
    if (!p) return finish(c, input);
    if (p->chains.empty()) {
        c.error(Error("REGEN_MOLD_NO_PARTING"));
        return finish(c, input);
    }
    Json r = {{"kind", "partingLine"}, {"direction", point(Point3(*dir))}, {"chains", chainsJson(c, p->chains)},
              {"undercuts", faceNames(*input, 0, p->analysis.undercuts)}};
    st->molds[c.f.id()] = r;
    return finish(c, st);
}

EvalPtr evalMold(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const Json& d = c.f.pattern()->def();
    const Body* body = oneBody(c, *input);
    const auto dir = drawDirection(c, *input, d);
    const double minAngle = minAngleOf(c, d);
    if (!body || !dir || c.hasError()) return finish(c, input);
    const Frame fr = frameOf(*dir);
    Vec3 s = Vec3::Zero();
    std::string center = "mass";
    if (d.contains("shrinkage")) {
        const Json& sh = d["shrinkage"];
        center = sh.value("center", std::string("mass"));
        if (sh.value("mode", std::string()) == "uniform") {
            const auto v = sh.contains("value") ? c.field(sh["value"].get<std::string>(), expr::DIMLESS, "/shrinkage/value") : std::optional<double>(0.0);
            if (v) s = Vec3::Constant(*v);
        } else {
            int i = 0;
            for (const char* k : {"sx", "sy", "sz"}) {
                const auto v = sh.contains(k) ? c.field(sh[k].get<std::string>(), expr::DIMLESS, std::string("/shrinkage/") + k) : std::optional<double>(0.0);
                if (v) s[i] = *v;
                ++i;
            }
        }
    } else if (const auto& m = c.d.active().material(); m && m->contains("shrinkage")) {
        s = Vec3::Constant(0.5 * ((*m)["shrinkage"].value("min", 0.0) + (*m)["shrinkage"].value("max", 0.0)));
    } else {
        c.warning(Error("REGEN_MOLD_NO_SHRINKAGE"));
    }
    for (int i = 0; i < 3; ++i)
        if (!(s[i] > -50 && s[i] < 50)) c.badValue("shrinkage", s[i], "/shrinkage");
    if (c.hasError()) return finish(c, input);
    const Point3 sc = center == "origin" ? Point3::Zero() : kernel::mass(c.k).massProperties(body->shape).centroid;
    kernel::Shape part = body->shape;
    std::vector<std::string> partBases = body->bases;
    const Vec3 factors = Vec3::Ones() + s / 100;
    if (s.norm() > 0) {
        const kernel::KernelForming* fm = kernel::forming(c.k);
        if (!fm) {
            c.error(Error("KERNEL_NOT_SUPPORTED").with("name", std::string("scale")));
            return finish(c, input);
        }
        auto r = fm->scale(part, sc, factors, c.cancel);
        if (!r) {
            c.kernelError(r.error());
            return fail(c, input, cancelledOut);
        }
        partBases = carriedBases(*r, partBases);
        part = r->shape;
    }
    std::vector<mold::Chain> chains;
    std::vector<int> undercuts;
    {
        auto p = parting(c, part, *dir, minAngle);
        if (!p) return fail(c, input, cancelledOut);
        undercuts = p->analysis.undercuts;
        chains = p->chains;
    }
    if (d.contains("partingLine")) {
        const Json* pl = moldReport(*input, d["partingLine"].get<std::string>());
        if (!pl || pl->value("kind", std::string()) != "partingLine") {
            c.error(Error("REGEN_INPUT_ERROR").with("id", d["partingLine"].get<std::string>()), "/partingLine");
            return finish(c, input);
        }
        chains.clear();
        for (const auto& ch : (*pl)["chains"]) {
            mold::Chain x;
            x.closed = ch.value("closed", false);
            for (const auto& q : ch["points"]) {
                const Point3 pt = point(q);
                x.points.push_back(sc + Vec3(factors.x() * (pt - sc).x(), factors.y() * (pt - sc).y(), factors.z() * (pt - sc).z()));
            }
            chains.push_back(std::move(x));
        }
    }
    if (chains.empty()) {
        c.error(Error("REGEN_MOLD_NO_PARTING"));
        return finish(c, input);
    }
    for (const auto& ch : chains)
        if (!ch.closed && !ch.points.empty()) c.warning(Error("REGEN_MOLD_CHAIN_OPEN").with("at", pointText(ch.points.back())));
    if (!undercuts.empty()) c.warning(Error("REGEN_MOLD_UNDERCUT").with("faces", faceNames(*input, 0, undercuts)));
    int nx = 1, ny = 1;
    double stepX = 0, stepY = 0;
    if (d.contains("cavities")) {
        const Json& cv = d["cavities"];
        const auto cx = c.field(cv["countX"].get<std::string>(), expr::DIMLESS, "/cavities/countX");
        const auto cy = c.field(cv["countY"].get<std::string>(), expr::DIMLESS, "/cavities/countY");
        const auto sx = c.field(cv["stepX"].get<std::string>(), expr::LENGTH, "/cavities/stepX");
        const auto sy = c.field(cv["stepY"].get<std::string>(), expr::LENGTH, "/cavities/stepY");
        if (cx) nx = int(std::lround(*cx));
        if (cy) ny = int(std::lround(*cy));
        if (nx < 1 || nx > 16) c.badValue("countX", double(nx), "/cavities/countX");
        if (ny < 1 || ny > 16) c.badValue("countY", double(ny), "/cavities/countY");
        if (sx) stepX = *sx;
        if (sy) stepY = *sy;
        if (c.hasError()) return finish(c, input);
    }
    kernel::Shape parts = part;
    std::vector<std::string> partsBases = partBases;
    std::vector<mold::Chain> allChains;
    for (int iy = 0; iy < ny; ++iy)
        for (int ix = 0; ix < nx; ++ix) {
            const Vec3 off = ix * stepX * fr.x + iy * stepY * fr.y;
            for (auto ch : chains) {
                for (auto& q : ch.points) q += off;
                allChains.push_back(std::move(ch));
            }
            if (ix == 0 && iy == 0) continue;
            kernel::Motion m;
            m.t = off;
            auto t = kernel::build(c.k).transform(part, m, c.cancel);
            if (!t) {
                c.kernelError(t.error());
                return fail(c, input, cancelledOut);
            }
            auto u = boolOp(c, kernel::BoolKind::Union, parts, partsBases, t->shape, carriedBases(*t, partBases));
            if (!u) return fail(c, input, cancelledOut);
            parts = u->first, partsBases = u->second;
        }
    Point3 lo = Point3::Constant(std::numeric_limits<double>::infinity()), hi = -lo;
    extendBox(c.k, parts, fr, lo, hi);
    if (!lo.allFinite()) {
        c.error(Error("REGEN_MOLD_ONE_BODY").with("count", 0.0));
        return finish(c, input);
    }
    const Json& bl = d["block"];
    double radius = 0;
    if (bl.contains("radius")) {
        const auto r = c.field(bl["radius"].get<std::string>(), expr::LENGTH, "/block/radius");
        if (r && *r < 0) c.badValue("radius", *r, "/block/radius");
        if (r) radius = *r;
    }
    if (bl.value("mode", std::string("margin")) == "size") {
        const Point3 mid = 0.5 * (lo + hi);
        Vec3 size = Vec3::Zero();
        int i = 0;
        for (const char* k : {"sizeX", "sizeY", "sizeZ"}) {
            const auto v = bl.contains(k) ? c.field(bl[k].get<std::string>(), expr::LENGTH, std::string("/block/") + k) : std::optional<double>();
            if (!v) c.badValue(k, std::string("/block/") + k);
            else size[i] = *v;
            ++i;
        }
        if (c.hasError()) return finish(c, input);
        for (int a = 0; a < 3; ++a)
            if (size[a] <= hi[a] - lo[a]) c.error(Error("REGEN_MOLD_BLOCK_SMALL").with("name", std::string(a == 0 ? "sizeX" : a == 1 ? "sizeY" : "sizeZ")).with("actual", size[a]).with("expected", hi[a] - lo[a]), "/block");
        if (c.hasError()) return finish(c, input);
        lo = mid - size / 2, hi = mid + size / 2;
    } else {
        const auto m = bl.contains("margin") ? c.field(bl["margin"].get<std::string>(), expr::LENGTH, "/block/margin") : std::optional<double>();
        if (!m || *m <= 0) {
            c.badValue("margin", m ? *m : 0.0, "/block/margin");
            return finish(c, input);
        }
        lo -= Vec3::Constant(*m), hi += Vec3::Constant(*m);
    }
    double zMin = std::numeric_limits<double>::infinity(), zMax = -zMin;
    for (const auto& ch : allChains)
        for (const auto& q : ch.points) zMin = std::min(zMin, q.dot(fr.z)), zMax = std::max(zMax, q.dot(fr.z));
    const bool planar = zMax - zMin <= 1e-6 * std::max(1.0, hi.z() - lo.z());
    std::string surface = d.value("surface", std::string("auto"));
    if (d.contains("partingSurface")) surface = "own";
    if (surface == "flat" && !planar) {
        c.error(Error("REGEN_MOLD_PARTING_NOT_FLAT").with("actual", zMax - zMin), "/surface");
        return finish(c, input);
    }
    const bool flat = surface == "flat" || (surface == "auto" && planar);
    kernel::Shape core, cavity;
    std::vector<std::string> coreBases, cavityBases;
    std::vector<int> windows = mold::windowChains(allChains, *dir);
    if (flat) {
        const double zp = 0.5 * (zMin + zMax);
        auto lower = frameBox(c, fr, lo, Point3(hi.x(), hi.y(), zp), radius, 100);
        auto upper = frameBox(c, fr, Point3(lo.x(), lo.y(), zp), hi, radius, 200);
        if (!lower || !upper) return fail(c, input, cancelledOut);
        std::vector<Error> nw;
        const auto lb = naming::assignBases(naming::OpKind::Generate, c.f.id(), *lower, {}, &nw);
        const auto ub = naming::assignBases(naming::OpKind::Generate, c.f.id(), *upper, {}, &nw);
        auto cr = boolOp(c, kernel::BoolKind::Subtract, lower->shape, lb, parts, partsBases);
        auto cv = boolOp(c, kernel::BoolKind::Subtract, upper->shape, ub, parts, partsBases);
        if (!cr || !cv) return fail(c, input, cancelledOut);
        core = cr->first, coreBases = cr->second, cavity = cv->first, cavityBases = cv->second;
    } else {
        auto blk = frameBox(c, fr, lo, hi, radius, 300);
        if (!blk) return fail(c, input, cancelledOut);
        std::vector<Error> nw;
        const auto bb = naming::assignBases(naming::OpKind::Generate, c.f.id(), *blk, {}, &nw);
        auto rest = boolOp(c, kernel::BoolKind::Subtract, blk->shape, bb, parts, partsBases);
        if (!rest) return fail(c, input, cancelledOut);
        kernel::SheetSpec sheet;
        if (surface == "own") {
            const std::string id = d["partingSurface"].get<std::string>();
            auto it = input->surfaces.find(id);
            if (it == input->surfaces.end()) {
                c.error(Error("REGEN_INPUT_ERROR").with("id", id), "/partingSurface");
                return finish(c, input);
            }
            const approx::Surface3& g = it->second;
            sheet.surface = kernel::BSplineSurfaceSpec{g.pu, g.pv, g.nu, g.nv, g.Uu, g.Uv, g.P};
        } else {
            int outer = -1;
            for (size_t i = 0; i < allChains.size(); ++i)
                if (allChains[i].closed && std::find(windows.begin(), windows.end(), int(i)) == windows.end() && outer < 0) outer = int(i);
            if (outer < 0) {
                c.error(Error("REGEN_MOLD_NO_PARTING"));
                return finish(c, input);
            }
            const auto& pts = allChains[size_t(outer)].points;
            const Point3 mid = fr.world(0.5 * (lo + hi));
            const double reach = (hi - lo).norm();
            kernel::BSplineSurfaceSpec bs;
            bs.pu = 1, bs.pv = 1;
            bs.nu = int(pts.size()) + 1, bs.nv = 2;
            bs.Uu.push_back(0);
            for (int i = 0; i < bs.nu; ++i) bs.Uu.push_back(double(i));
            bs.Uu.push_back(double(bs.nu - 1));
            bs.Uv = {0, 0, 1, 1};
            for (int i = 0; i <= int(pts.size()); ++i) {
                const Point3 q = pts[size_t(i) % pts.size()];
                Vec3 out = (q - mid) - fr.z * (q - mid).dot(fr.z);
                if (out.norm() < 1e-9) out = fr.x;
                bs.P.push_back(q);
                bs.P.push_back(q + out.normalized() * reach);
            }
            sheet.surface = bs;
            for (int w : windows)
                if (std::find(d.value("patches", Json::object()).value("exclude", Json::array()).begin(),
                              d.value("patches", Json::object()).value("exclude", Json::array()).end(), w) ==
                    d.value("patches", Json::object()).value("exclude", Json::array()).end())
                    c.warning(Error("REGEN_MOLD_WINDOW").with("at", pointText(allChains[size_t(w)].points.front())));
        }
        auto a = kernel::trimBySheet(c.k, rest->first, sheet, false, c.cancel);
        auto b = kernel::trimBySheet(c.k, rest->first, sheet, true, c.cancel);
        if (!a || !b) {
            const Error& e = !a ? a.error() : b.error();
            c.error(Error("REGEN_MOLD_PARTING_SURFACE").with("detail", kernelFailureDetail(e)), surface == "own" ? "/partingSurface" : "/surface");
            return finish(c, input);
        }
        const bool aLow = kernel::mass(c.k).massProperties(a->shape).centroid.dot(fr.z) < kernel::mass(c.k).massProperties(b->shape).centroid.dot(fr.z);
        std::vector<Error> nw2;
        naming::InputNames sheetNames;
        sheetNames.bases = {c.f.id() + ".surface"};
        auto ab = naming::assignBases(naming::OpKind::Boolean, c.f.id(), *a, {inputOf(rest->second), sheetNames}, &nw2);
        auto bbs = naming::assignBases(naming::OpKind::Boolean, c.f.id(), *b, {inputOf(rest->second), sheetNames}, &nw2);
        core = aLow ? a->shape : b->shape, coreBases = aLow ? ab : bbs;
        cavity = aLow ? b->shape : a->shape, cavityBases = aLow ? bbs : ab;
    }
    Body cb, vb;
    cb.id = "body:" + c.f.id() + ".1", cb.shape = core, cb.bases = coreBases;
    vb.id = "body:" + c.f.id() + ".2", vb.shape = cavity, vb.bases = cavityBases;
    st->bodies.push_back(cb);
    st->bodies.push_back(vb);
    Json win = Json::array();
    for (int w : windows) win.push_back(w);
    Json rep = {{"kind", "mold"},
                {"frame", {{"x", point(Point3(fr.x))}, {"y", point(Point3(fr.y))}, {"z", point(Point3(fr.z))}}},
                {"direction", point(Point3(*dir))},
                {"shrinkage", point(Point3(s))},
                {"center", point(sc)},
                {"blockMin", point(lo)},
                {"blockMax", point(hi)},
                {"radius", radius},
                {"flat", flat},
                {"parting", 0.5 * (zMin + zMax)},
                {"chains", chainsJson(c, allChains)},
                {"windows", win},
                {"undercuts", faceNames(*input, 0, undercuts)},
                {"cavities", nx * ny},
                {"partVolume", kernel::mass(c.k).volume(parts)},
                {"part", body->id},
                {"core", cb.id},
                {"cavity", vb.id}};
    st->molds[c.f.id()] = rep;
    rename(c.k, *st);
    nameTableMessages(c, *input, *st);
    return finish(c, st);
}

EvalPtr evalMoldSide(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const Json& d = c.f.pattern()->def();
    const Json* m = needMold(c, *input, d);
    if (!m) return finish(c, input);
    const Frame fr = frameFrom(*m);
    const auto resolved = resolveMany(c, *input, d["faces"].get<std::vector<std::string>>(), naming::EntityKind::Face, "/faces");
    if (c.hasError()) return finish(c, input);
    const int body = bodyIndex(*input, (*m).value("part", std::string()));
    std::vector<int> faces;
    for (const auto& ref : resolved.refs)
        for (const auto& e : ref.entities) {
            const auto& fe = input->names.faces.at(e.index);
            if (fe.body != body) continue;
            if (std::find(faces.begin(), faces.end(), fe.face) == faces.end()) faces.push_back(fe.face);
        }
    if (body < 0 || faces.empty()) {
        c.error(refGeometry("faces", "not faces of the part"), "/faces");
        return finish(c, input);
    }
    std::optional<Vec3> retract;
    if (d.contains("retract")) {
        const auto a = resolveAxis(c, *input, d["retract"], "/retract", AxisField{AXIS_ANY | AXIS_NORMAL, "retract", {}});
        if (!a) return finish(c, input);
        retract = a->dir;
    }
    double margin = mold::MOLD_SIDE_MARGIN;
    if (d.contains("margin")) {
        const auto v = c.field(d["margin"].get<std::string>(), expr::LENGTH, "/margin");
        if (v && *v < 0) c.badValue("margin", *v, "/margin");
        if (v) margin = *v;
    }
    if (c.hasError()) return finish(c, input);
    auto sc = mold::sideCore(c.k, input->bodies.at(size_t(body)).shape, faces, fr.z, retract);
    if (!sc) {
        c.error(Error(sc.error().code == "MOLD_NO_FACES" ? "REGEN_REF_GEOMETRY" : "REGEN_MOLD_RETRACT").with("name", std::string("faces")), "/faces");
        return finish(c, input);
    }
    const Point3 lo = point((*m)["blockMin"]), hi = point((*m)["blockMax"]);
    const Vec3 x = sc->retract, y = fr.z.cross(x);
    Frame rf;
    rf.x = x, rf.y = y, rf.z = fr.z;
    double reach = 0;
    for (int ix = 0; ix < 2; ++ix)
        for (int iy = 0; iy < 2; ++iy)
            for (int iz = 0; iz < 2; ++iz) {
                const Point3 corner = fr.world(Point3(ix ? hi.x() : lo.x(), iy ? hi.y() : lo.y(), iz ? hi.z() : lo.z()));
                reach = std::max(reach, corner.dot(x));
            }
    const double extra = margin - mold::MOLD_SIDE_MARGIN;
    const Point3 rlo(sc->boxMin.x(), sc->boxMin.y() - extra, sc->boxMin.z());
    const Point3 rhi(reach + 1, sc->boxMax.y() + extra, sc->boxMax.z());
    auto box = frameBox(c, rf, rlo, rhi, 0, 400);
    if (!box) return fail(c, input, cancelledOut);
    std::vector<Error> nw;
    const auto boxBases = naming::assignBases(naming::OpKind::Generate, c.f.id(), *box, {}, &nw);
    std::vector<std::string> touched;
    if (!extractBody(c, *st, {(*m)["core"].get<std::string>(), (*m)["cavity"].get<std::string>()}, box->shape, boxBases, "body:" + c.f.id(), touched))
        return finish(c, input);
    const std::string kind = d.value("kind", std::string("slider"));
    Json rep = {{"kind", "moldSide"}, {"type", kind}, {"retract", point(Point3(x))}, {"depth", sc->depth}, {"stroke", sc->stroke},
                {"width", rhi.y() - rlo.y()}, {"body", "body:" + c.f.id()}, {"from", touched}};
    if (kind == "lifter") {
        const auto es = d.contains("ejectStroke") ? c.field(d["ejectStroke"].get<std::string>(), expr::LENGTH, "/ejectStroke") : std::optional<double>();
        if (!es) {
            c.badValue("ejectStroke", "/ejectStroke");
            return finish(c, input);
        }
        auto beta = mold::inclinedAngle(sc->depth, *es);
        if (!beta) {
            c.badValue("ejectStroke", *es, "/ejectStroke");
            return finish(c, input);
        }
        rep["angle"] = *beta;
        rep["ejectStroke"] = *es;
    }
    st->molds[c.f.id()] = rep;
    rename(c.k, *st);
    nameTableMessages(c, *input, *st);
    return finish(c, st);
}

EvalPtr evalMoldInsert(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const Json& d = c.f.pattern()->def();
    const Json* m = needMold(c, *input, d);
    if (!m) return finish(c, input);
    const std::string skId = d["sketch"].get<std::string>();
    const auto it = input->sketches.find(skId);
    if (it == input->sketches.end()) {
        c.error(Error("REGEN_INPUT_ERROR").with("id", skId), "/sketch");
        return finish(c, input);
    }
    const auto depth = c.field(d["depth"].get<std::string>(), expr::LENGTH, "/depth");
    double radius = 0;
    if (d.contains("radius")) {
        const auto r = c.field(d["radius"].get<std::string>(), expr::LENGTH, "/radius");
        if (r) radius = *r;
    }
    if (depth && *depth <= 0) c.badValue("depth", *depth, "/depth");
    if (radius < 0) c.badValue("radius", radius, "/radius");
    if (c.hasError() || !depth) return finish(c, input);
    const SketchEntry& se = it->second;
    const auto& regions = se.result.profiles.regions;
    if (regions.empty()) {
        c.error(Error("REGEN_NO_PROFILE").with("id", skId), "/sketch");
        return finish(c, input);
    }
    const Frame fr = frameFrom(*m);
    const bool core = d.value("half", std::string("core")) == "core";
    ToolBuild tool = buildTool(c, {&regions.front()}, [&](const sketch::Region& rg) -> Result<kernel::OpResult> {
        const kernel::Profile p = toKernelProfile(rg, se.frame);
        kernel::Extent e;
        e.kind = kernel::Extent::Kind::Blind;
        e.depth = *depth;
        const bool along = p.plane.normal.dot(fr.z) > 0;
        return kernel::build(c.k).extrude(p, e, core ? along : !along, c.cancel);
    });
    if (!tool.ok) return fail(c, input, cancelledOut);
    if (radius > 0) {
        std::vector<kernel::EdgeRef> edges;
        const auto topo = kernel::canonicalTopology(c.k, tool.shape);
        for (size_t i = 0; i < topo.logicalEdges.size(); ++i) {
            const auto cv = kernel::geometry(c.k).edgeCurve(tool.shape, int(i));
            if (cv.kind == kernel::CurveInfo::Kind::Line && std::abs(std::abs((cv.p2 - cv.p1).normalized().dot(fr.z)) - 1) < 1e-9)
                edges.push_back({int(i), "e" + std::to_string(i), 0});
        }
        if (!edges.empty()) {
            auto f = kernel::booleans(c.k).fillet(tool.shape, edges, radius, c.cancel);
            if (!f) {
                c.kernelError(f.error());
                return fail(c, input, cancelledOut);
            }
            std::vector<Error> nw;
            tool.bases = naming::assignBases(naming::OpKind::Fillet, c.f.id(), *f, {inputOf(tool.bases)}, &nw);
            tool.shape = f->shape;
        }
    }
    std::vector<std::string> touched;
    if (!extractBody(c, *st, {(*m)[core ? "core" : "cavity"].get<std::string>()}, tool.shape, tool.bases, "body:" + c.f.id(), touched))
        return finish(c, input);
    st->molds[c.f.id()] = {{"kind", "moldInsert"}, {"body", "body:" + c.f.id()}, {"owner", touched.empty() ? std::string() : touched.front()},
                         {"radius", radius}, {"depth", *depth}};
    rename(c.k, *st);
    nameTableMessages(c, *input, *st);
    return finish(c, st);
}

EvalPtr evalMoldFeed(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const Json& d = c.f.pattern()->def();
    const Json* m = needMold(c, *input, d);
    if (!m) return finish(c, input);
    const Frame fr = frameFrom(*m);
    const double zp = (*m)["parting"].get<double>();
    const std::string coreId = (*m)["core"], cavityId = (*m)["cavity"];
    const int partIdx = 0;
    const kernel::Shape& part = input->bodies.at(size_t(partIdx)).shape;
    Json report = {{"kind", "moldFeed"}, {"runners", Json::array()}, {"gates", Json::array()}};
    std::vector<std::pair<kernel::Shape, std::vector<std::string>>> tools;
    auto fieldOr = [&](const Json& o, const char* k, expr::Expected e, const std::string& sub, double def) {
        if (!o.contains(k)) return def;
        const auto v = c.field(o[k].get<std::string>(), e, sub + "/" + k);
        return v ? *v : def;
    };
    auto sketchPoint = [&](const Json& at, const std::string& sub) -> std::optional<Point3> {
        const auto it = input->sketches.find(at.value("sketch", std::string()));
        if (it == input->sketches.end()) {
            c.error(Error("REGEN_INPUT_ERROR").with("id", at.value("sketch", std::string())), sub + "/sketch");
            return std::nullopt;
        }
        const auto p = it->second.points.find(at.value("entity", std::string()));
        if (p == it->second.points.end()) {
            c.error(Error("REGEN_INPUT_ERROR").with("id", at.value("entity", std::string())), sub + "/entity");
            return std::nullopt;
        }
        return p->second;
    };
    auto onParting = [&](const Point3& p) { return p + fr.z * (zp - p.dot(fr.z)); };
    double s = 2;
    if (d.contains("gates") && !d["gates"].empty())
        if (const auto p = sketchPoint(d["gates"][0]["at"], "/gates/0/at")) {
            const double t = wallThickness(c.k, part, *p);
            if (t > 0) s = t;
        }
    if (c.hasError()) return finish(c, input);
    const mold::FeedDefaults def = mold::feedDefaults(s);
    report["wall"] = s;
    std::vector<Point3> runnerEnds;
    if (d.contains("runners"))
        for (size_t i = 0; i < d["runners"].size(); ++i) {
            const Json& r = d["runners"][i];
            const std::string sub = "/runners/" + std::to_string(i);
            const auto it = input->sketches.find(r["sketch"].get<std::string>());
            if (it == input->sketches.end()) {
                c.error(Error("REGEN_INPUT_ERROR").with("id", r["sketch"].get<std::string>()), sub + "/sketch");
                return finish(c, input);
            }
            auto [path, why] = chainCurves(it->second.curves, [&](const Point3& p) { return p.dot(fr.x) + 1e-3 * p.dot(fr.y); });
            if (path.empty()) {
                c.error(refGeometry("sketch", why.empty() ? "empty" : why), sub + "/sketch");
                return finish(c, input);
            }
            for (auto& seg : path) seg.a = onParting(seg.a), seg.b = onParting(seg.b), seg.center = onParting(seg.center);
            runnerEnds.push_back(path.front().a), runnerEnds.push_back(path.back().b);
            mold::Channel ch;
            const std::string kind = r["kind"].get<std::string>();
            ch.kind = kind == "round" ? mold::ChannelKind::Round : kind == "halfRound" ? mold::ChannelKind::HalfRound : mold::ChannelKind::Trapezoid;
            ch.D = fieldOr(r, "D", expr::LENGTH, sub, def.D);
            ch.width = fieldOr(r, "width", expr::LENGTH, sub, def.D);
            ch.depth = fieldOr(r, "depth", expr::LENGTH, sub, 0.7 * def.D);
            ch.wallAngle = fieldOr(r, "wallAngle", expr::ANGLE, sub, 10 * std::numbers::pi / 180);
            ch.half = r.value("half", std::string("cavity")) == "core" ? mold::Half::Core : mold::Half::Cavity;
            const double sign = ch.half == mold::Half::Cavity ? 1 : -1;
            const Vec3 t = path.front().arc ? path.front().axis.cross(path.front().a - path.front().center).normalized() : (path.front().b - path.front().a).normalized();
            kernel::Profile p;
            p.plane.origin = path.front().a;
            p.plane.normal = t;
            p.plane.y = fr.z;
            p.plane.x = p.plane.y.cross(p.plane.normal);
            auto at2 = [&](double u, double v) { return p.plane.origin + u * p.plane.x + v * p.plane.y; };
            kernel::Segment3 seg;
            if (ch.kind == mold::ChannelKind::Round) {
                seg.id = "e701", seg.kind = kernel::Segment3::Kind::Circle, seg.center = p.plane.origin, seg.radius = ch.D / 2;
                p.outer.segments.push_back(seg);
            } else if (ch.kind == mold::ChannelKind::HalfRound) {
                kernel::Segment3 a;
                a.id = "e701", a.kind = kernel::Segment3::Kind::Arc, a.center = p.plane.origin, a.radius = ch.D / 2;
                a.start = sign > 0 ? at2(ch.D / 2, 0) : at2(-ch.D / 2, 0), a.end = sign > 0 ? at2(-ch.D / 2, 0) : at2(ch.D / 2, 0);
                p.outer.segments.push_back(a);
                kernel::Segment3 l;
                l.id = "e702", l.p1 = a.end, l.p2 = a.start;
                p.outer.segments.push_back(l);
            } else {
                const double w = ch.width / 2, b = w - ch.depth * std::tan(ch.wallAngle);
                const std::vector<Point3> q = {at2(-w, 0), at2(w, 0), at2(b, sign * ch.depth), at2(-b, sign * ch.depth)};
                for (size_t k = 0; k < 4; ++k) {
                    kernel::Segment3 l;
                    l.id = "e" + std::to_string(701 + k), l.p1 = q[sign > 0 ? k : 3 - k], l.p2 = q[sign > 0 ? (k + 1) % 4 : (6 - k) % 4];
                    p.outer.segments.push_back(l);
                }
            }
            auto sw = kernel::build(c.k).pipeSweep(p, path, c.cancel);
            if (!sw) {
                c.kernelError(sw.error());
                return fail(c, input, cancelledOut);
            }
            std::vector<Error> nw;
            tools.push_back({sw->shape, naming::assignBases(naming::OpKind::Generate, c.f.id(), *sw, {}, &nw)});
            report["runners"].push_back({{"kind", kind}, {"area", mold::channelArea(ch)}, {"volume", kernel::mass(c.k).volume(sw->shape)}});
        }
    auto cone = [&](const Point3& apex, const Vec3& axis, double r1, double r2, double len) -> std::optional<kernel::OpResult> {
        kernel::Profile p;
        p.plane.origin = apex;
        p.plane.x = axis.normalized();
        p.plane.y = axis.unitOrthogonal();
        p.plane.normal = p.plane.x.cross(p.plane.y);
        auto q = [&](double u, double v) { return apex + u * p.plane.x + v * p.plane.y; };
        const std::vector<Point3> pts = {q(0, 0), q(0, r1), q(len, r2), q(len, 0)};
        for (size_t k = 0; k < 4; ++k) {
            kernel::Segment3 l;
            l.id = "e" + std::to_string(600 + k + 1), l.p1 = pts[k], l.p2 = pts[(k + 1) % 4];
            p.outer.segments.push_back(l);
        }
        auto r = kernel::build(c.k).revolve(p, kernel::Axis{apex, p.plane.x}, kernel::RevolveExtent{}, c.cancel);
        if (!r) {
            c.kernelError(r.error());
            return std::nullopt;
        }
        return std::move(*r);
    };
    if (d.contains("gates"))
        for (size_t i = 0; i < d["gates"].size(); ++i) {
            const Json& g = d["gates"][i];
            const std::string sub = "/gates/" + std::to_string(i);
            const auto at = sketchPoint(g["at"], sub + "/at");
            if (!at) return finish(c, input);
            mold::Gate gate;
            const std::string kind = g["kind"].get<std::string>();
            gate.kind = kind == "side" ? mold::GateKind::Side : kind == "tunnel" ? mold::GateKind::Tunnel : mold::GateKind::Pin;
            gate.h = fieldOr(g, "h", expr::LENGTH, sub, def.h);
            gate.b = fieldOr(g, "b", expr::LENGTH, sub, def.b);
            gate.l = fieldOr(g, "l", expr::LENGTH, sub, def.l);
            gate.d = fieldOr(g, "d", expr::LENGTH, sub, def.d);
            gate.cone = fieldOr(g, "cone", expr::ANGLE, sub, 30 * std::numbers::pi / 180);
            gate.tilt = fieldOr(g, "tilt", expr::ANGLE, sub, 45 * std::numbers::pi / 180);
            gate.half = g.value("half", std::string(kind == "tunnel" ? "core" : "cavity")) == "core" ? mold::Half::Core : mold::Half::Cavity;
            const Point3 p0 = onParting(*at);
            Vec3 toward = fr.x;
            double best = std::numeric_limits<double>::infinity();
            for (const auto& e : runnerEnds)
                if ((e - p0).norm() < best && (e - p0).norm() > 1e-9) best = (e - p0).norm(), toward = (p0 - e).normalized();
            const double sign = gate.half == mold::Half::Cavity ? 1 : -1;
            std::optional<kernel::OpResult> tool;
            if (gate.kind == mold::GateKind::Side) {
                Frame gf;
                gf.x = toward, gf.z = fr.z, gf.y = fr.z.cross(toward);
                const Point3 q = gf.local(p0);
                tool = frameBox(c, gf, Point3(q.x() - gate.l, q.y() - gate.b / 2, sign > 0 ? q.z() : q.z() - gate.h),
                                Point3(q.x(), q.y() + gate.b / 2, sign > 0 ? q.z() + gate.h : q.z()), 0, 500 + 10 * int(i));
            } else if (gate.kind == mold::GateKind::Tunnel) {
                const Vec3 axis = (-toward * std::cos(gate.tilt) + sign * fr.z * std::sin(gate.tilt)).normalized();
                tool = cone(p0, axis, gate.d / 2, gate.d / 2 + gate.l * std::tan(gate.cone / 2), gate.l);
            } else {
                tool = cone(*at, fr.z, gate.d / 2, gate.d / 2 + gate.l * std::tan(gate.cone / 2), gate.l);
            }
            if (!tool) return fail(c, input, cancelledOut);
            std::vector<Error> nw;
            tools.push_back({tool->shape, naming::assignBases(naming::OpKind::Generate, c.f.id(), *tool, {}, &nw)});
            report["gates"].push_back({{"kind", kind}, {"b", gate.b}, {"h", gate.h}, {"l", gate.l}, {"d", gate.d}, {"volume", mold::gateVolume(gate)}});
        }
    if (d.contains("coldSlug")) {
        const Json& cs = d["coldSlug"];
        const auto at = sketchPoint(cs["at"], "/coldSlug/at");
        if (!at) return finish(c, input);
        const double D = fieldOr(cs, "D", expr::LENGTH, "/coldSlug", def.D);
        const double depth = fieldOr(cs, "depth", expr::LENGTH, "/coldSlug", 1.5 * D);
        const Point3 p0 = onParting(*at);
        auto t = cone(p0, -fr.z, D / 2, D / 2, depth);
        if (!t) return fail(c, input, cancelledOut);
        std::vector<Error> nw;
        kernel::Shape shape = t->shape;
        std::vector<std::string> bases = naming::assignBases(naming::OpKind::Generate, c.f.id(), *t, {}, &nw);
        double volume = std::numbers::pi * D * D / 4 * depth;
        if (cs.value("grab", false)) {
            auto g = cone(p0 - fr.z * depth, fr.z, 0.6 * D, 0.6 * D, 0.3 * D);
            if (!g) return fail(c, input, cancelledOut);
            auto u = boolOp(c, kernel::BoolKind::Union, shape, bases, g->shape, naming::assignBases(naming::OpKind::Generate, c.f.id(), *g, {}, &nw));
            if (!u) return fail(c, input, cancelledOut);
            shape = u->first, bases = u->second;
            volume += std::numbers::pi * (0.36 - 0.25) * D * D * 0.3 * D;
        }
        tools.push_back({shape, bases});
        report["coldSlug"] = {{"D", D}, {"depth", depth}, {"volume", volume}};
    }
    if (tools.empty()) {
        c.error(Error("REGEN_NO_EFFECT"));
        return finish(c, input);
    }
    for (const char* id : {"core", "cavity"}) {
        const int bi = bodyIndex(*st, (*m)[id].get<std::string>());
        if (bi < 0) continue;
        Body& b = st->bodies[size_t(bi)];
        for (const auto& [tool, bases] : tools) {
            auto r = boolOp(c, kernel::BoolKind::Subtract, b.shape, b.bases, tool, bases);
            if (!r) return fail(c, input, cancelledOut);
            b.shape = r->first, b.bases = r->second;
        }
    }
    (void)coreId, (void)cavityId;
    st->molds[c.f.id()] = report;
    rename(c.k, *st);
    nameTableMessages(c, *input, *st);
    return finish(c, st);
}

EvalPtr evalDerive(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st) {
    const Json& d = c.f.pattern()->def();
    if (c.d.active().features().empty() || c.d.active().features().front().get() != &c.f) {
        c.error(Error("REGEN_DERIVE_NOT_FIRST"));
        return finish(c, input);
    }
    if (bodyIndex(*input, d.value("body", std::string())) < 0) {
        c.error(Error("REGEN_REF_LOST").with("name", d.value("element", std::string()) + "/" + d.value("body", std::string())), "/body");
        return finish(c, input);
    }
    (void)st;
    return finish(c, input);
}

}

namespace construe::regen::detail {

namespace {

std::vector<kernel::Shape> partWorldBodies(Ctx& c, const PartState& st, const std::string& path) {
    std::vector<kernel::Shape> out;
    for (const auto& p : st.assemblyParts) {
        if (p.path != path || !p.local) continue;
        for (const auto& b : p.local->bodies)
            if (auto w = kernel::build(c.k).transform(b.shape, toKernel(p.world), c.cancel)) out.push_back(w->shape);
    }
    return out;
}

}

EvalPtr evalMoldPocket(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const Json& d = c.f.pattern()->def();
    const std::string plate = d.value("plate", std::string()), insert = d.value("insert", std::string());
    const auto ins = partWorldBodies(c, *input, insert);
    if (ins.empty()) {
        c.error(Error("REGEN_INPUT_ERROR").with("id", insert), "/insert");
        return finish(c, input);
    }
    if (partWorldBodies(c, *input, plate).empty()) {
        c.error(Error("REGEN_INPUT_ERROR").with("id", plate), "/plate");
        return finish(c, input);
    }
    ToolBuild tool;
    for (const auto& s : ins) {
        ToolBuild piece;
        piece.shape = s, piece.ok = true;
        kernel::OpResult copied;
        copied.shape = s;
        copied.history.faceOrigins.resize(size_t(kernel::topology(c.k).counts(s).faces));
        std::vector<Error> nw;
        piece.bases = naming::assignBases(naming::OpKind::Generate, c.f.id(), copied, {}, &nw);
        if (!uniteInto(c, tool, piece)) return fail(c, input, cancelledOut);
    }
    if (d.contains("depth")) {
        const auto dp = c.field(d["depth"].get<std::string>(), expr::LENGTH, "/depth");
        if (!dp || *dp <= 0) {
            c.badValue("depth", dp ? *dp : 0.0, "/depth");
            return finish(c, input);
        }
        BBox3 pb;
        pb.setEmpty();
        for (const auto& s : partWorldBodies(c, *input, plate)) pb.extend(kernel::measure(c.k).bbox(s));
        BBox3 tb = kernel::measure(c.k).bbox(tool.shape);
        Frame w;
        auto slab = frameBox(c, w, Point3(tb.min().x() - 1, tb.min().y() - 1, pb.max().z() - *dp), Point3(tb.max().x() + 1, tb.max().y() + 1, pb.max().z() + 1), 0, 800);
        if (!slab) return fail(c, input, cancelledOut);
        std::vector<Error> nw;
        auto cut = boolOp(c, kernel::BoolKind::Intersect, tool.shape, tool.bases, slab->shape,
                          naming::assignBases(naming::OpKind::Generate, c.f.id(), *slab, {}, &nw));
        if (!cut) return fail(c, input, cancelledOut);
        tool.shape = cut->first, tool.bases = cut->second;
    }
    if (d.contains("travel")) {
        kernel::Motion m;
        m.t = Vec3(d["travel"][0].get<double>(), d["travel"][1].get<double>(), d["travel"][2].get<double>());
        auto moved = kernel::build(c.k).transform(tool.shape, m, c.cancel);
        if (!moved) return fail(c, input, cancelledOut);
        ToolBuild end;
        end.shape = moved->shape, end.ok = true, end.bases = tool.bases;
        if (!uniteInto(c, tool, end)) return fail(c, input, cancelledOut);
    }
    std::vector<std::string> changed;
    if (!applyPartsOperation(c, *st, "cut", tool, [&](const std::string& p) { return p == plate; }, changed)) return fail(c, input, cancelledOut);
    if (changed.empty()) c.warning(Error("REGEN_NO_EFFECT").with("name", std::string("cut")));
    st->molds[c.f.id()] = {{"kind", "moldPocket"}, {"plate", plate}, {"insert", insert}, {"volume", kernel::mass(c.k).volume(tool.shape)}};
    return finish(c, st);
}

EvalPtr evalMoldCooling(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const Json& d = c.f.pattern()->def();
    const std::string skId = d.value("sketch", std::string());
    const auto it = input->sketches.find(skId);
    if (it == input->sketches.end()) {
        c.error(Error("REGEN_INPUT_ERROR").with("id", skId), "/sketch");
        return finish(c, input);
    }
    const auto dia = c.field(d["d"].get<std::string>(), expr::LENGTH, "/d");
    if (!dia) return finish(c, input);
    if (*dia <= 0) {
        c.badValue("d", *dia, "/d");
        return finish(c, input);
    }
    ToolBuild tool;
    Json channels = Json::array();
    for (const auto& cv : it->second.curves) {
        if (cv.kind != WorldCurve::Kind::Line || (cv.b - cv.a).norm() < 1e-6) continue;
        const Vec3 t = (cv.b - cv.a).normalized();
        kernel::Profile p;
        p.plane.origin = cv.a, p.plane.normal = t, p.plane.x = t.unitOrthogonal(), p.plane.y = t.cross(p.plane.x);
        kernel::Segment3 s;
        s.id = "e901", s.kind = kernel::Segment3::Kind::Circle, s.center = cv.a, s.radius = *dia / 2;
        p.outer.segments.push_back(s);
        kernel::Extent e;
        e.kind = kernel::Extent::Kind::Blind;
        e.depth = (cv.b - cv.a).norm();
        auto r = kernel::build(c.k).extrude(p, e, false, c.cancel);
        if (!r) {
            c.kernelError(r.error());
            return fail(c, input, cancelledOut);
        }
        if (!uniteInto(c, tool, generatedTool(c, *r))) return fail(c, input, cancelledOut);
        channels.push_back({{"a", point(cv.a)}, {"b", point(cv.b)}});
    }
    if (channels.empty()) {
        c.error(refGeometry("sketch", "no lines"), "/sketch");
        return finish(c, input);
    }
    std::vector<std::string> targets;
    for (const auto& t : d["targets"]) targets.push_back(t.get<std::string>());
    auto isTargetPath = [&](const std::string& p) {
        for (const auto& t : targets)
            if (p == t || (p.size() > t.size() && p.compare(0, t.size(), t) == 0 && p[t.size()] == '/')) return true;
        return false;
    };
    std::vector<std::string> changed;
    if (!applyPartsOperation(c, *st, "cut", tool, isTargetPath, changed)) return fail(c, input, cancelledOut);
    if (changed.empty()) c.warning(Error("REGEN_NO_EFFECT").with("name", std::string("cut")));
    st->molds[c.f.id()] = {{"kind", "moldCooling"}, {"d", *dia}, {"channels", channels}, {"changed", changed}, {"ends", d.value("ends", std::string("plug"))}};
    return finish(c, st);
}

}
