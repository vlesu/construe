// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_geometry/geometry.h"

#include "api/errors.h"
#include "api/theme_host.h"
#include "api_geometry/commands.h"
#include "base_geom/approx.h"
#include "base_util/files.h"
#include "doc/model.h"
#include "gear/involute.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/tolerances.h"
#include "regen/names.h"
#include "regen/part_model.h"
#include "regen/part_queries.h"
#include "regen/refs.h"
#include "regen/sheet_part.h"
#include "sheet/model.h"
#include "sketch/sketch.h"

#include <Eigen/Eigenvalues>

#include <algorithm>
#include <utility>

namespace construe::api_geometry {

namespace {

Error unavailable(const std::string& detail) {
    return Error("API_STATE_UNAVAILABLE").with("detail", detail);
}

const regen::PartState& entityState(const regen::PartState& st, const std::string& name) {
    return naming::hasPath(name) && st.context ? *st.context : st;
}

std::vector<double> spans(const std::vector<double>& U, int n, int maxCount) {
    std::vector<double> ks;
    for (double u : U)
        if (ks.empty() || u > ks.back()) ks.push_back(u);
    int per = n;
    if (ks.size() > 1 && int(ks.size() - 1) * per > maxCount) per = std::max(1, maxCount / int(ks.size() - 1));
    std::vector<double> out;
    for (size_t i = 0; i + 1 < ks.size(); ++i)
        for (int k = 0; k < per; ++k) out.push_back(ks[i] + (ks[i + 1] - ks[i]) * k / per);
    out.push_back(ks.back());
    return out;
}

exchange::BodyMesh surfaceMesh(const std::string& id, const approx::Surface3& sf) {
    const auto us = spans(sf.Uu, Geometry::PARAM_VIEW_SURF_SAMPLES, Geometry::PARAM_VIEW_SURF_MAX);
    const auto vs = spans(sf.Uv, Geometry::PARAM_VIEW_SURF_SAMPLES, Geometry::PARAM_VIEW_SURF_MAX);
    const size_t nu = us.size(), nv = vs.size();
    std::vector<Point3> P(nu * nv);
    for (size_t i = 0; i < nu; ++i)
        for (size_t j = 0; j < nv; ++j) P[i * nv + j] = approx::eval(sf, us[i], vs[j]);
    exchange::BodyMesh m;
    m.bodyId = id;
    for (size_t i = 0; i < nu; ++i)
        for (size_t j = 0; j < nv; ++j) {
            const Vec3 du = P[std::min(i + 1, nu - 1) * nv + j] - P[(i > 0 ? i - 1 : 0) * nv + j];
            const Vec3 dv = P[i * nv + std::min(j + 1, nv - 1)] - P[i * nv + (j > 0 ? j - 1 : 0)];
            Vec3 n = du.cross(dv);
            n = n.norm() > 1e-300 ? Vec3(n.normalized()) : Vec3(Vec3::UnitZ());
            for (int k = 0; k < 3; ++k) m.positions.push_back(float(P[i * nv + j][k])), m.normals.push_back(float(n[k]));
        }
    for (size_t i = 0; i + 1 < nu; ++i)
        for (size_t j = 0; j + 1 < nv; ++j) {
            const uint32_t a = uint32_t(i * nv + j), b = uint32_t((i + 1) * nv + j), c = uint32_t((i + 1) * nv + j + 1),
                           d = uint32_t(i * nv + j + 1);
            m.triangles.insert(m.triangles.end(), {a, b, c, a, c, d});
        }
    exchange::FaceRange fr;
    fr.name = id + ".surface";
    fr.firstTriangle = 0;
    fr.count = uint32_t(m.triangles.size() / 3);
    m.faceRanges.push_back(fr);
    return m;
}

}

Geometry::Geometry(Session& s) : s_(&s) {}

Geometry of(Session& s) {
    return Geometry(s);
}

const Geometry of(const Session& s) {
    return Geometry(const_cast<Session&>(s));
}

int Geometry::tessellationCount() const {
    return ThemeHost(*s_).tessellationCount();
}

Result<std::vector<BodyInfo>> Geometry::bodies(const StateRef& ref) const {
    const ThemeHost host(*s_);
    auto st = host.state(ref);
    if (!st) return st.error();
    const kernel::Kernel& k = host.kernel();
    std::vector<BodyInfo> out;
    for (const auto& b : (*st)->bodies) {
        BodyInfo bi;
        bi.bodyId = b.id;
        bi.bbox = kernel::measure(k).bbox(b.shape);
        const auto mp = kernel::mass(k).massProperties(b.shape);
        bi.volume = mp.volume;
        bi.area = mp.area;
        const auto ct = kernel::canonicalTopology(k, b.shape);
        bi.faces = ct.counts.faces;
        bi.edges = ct.counts.edges;
        bi.vertices = ct.counts.vertices;
        out.push_back(bi);
    }
    return out;
}

Result<sheet::FlatPattern> Geometry::flatPattern() const {
    const ThemeHost host(*s_);
    auto st = host.state(StateRef::final());
    if (!st) return st.error();
    if (!regen::hasFlatPattern(**st)) return unavailable("no flat pattern");
    auto fp = regen::flatPatternOf(host.kernel(), *st);
    if (!fp) return fp.error();
    return **fp;
}

Result<std::vector<exchange::BodyMesh>> Geometry::sheetOverlaps(bool flat, const kernel::TessParams& params) const {
    const ThemeHost host(*s_);
    if (!(params.chordTol >= kernel::KERNEL_MIN_CHORD && params.chordTol <= kernel::KERNEL_MAX_CHORD))
        return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("chordTol")).with("actual", params.chordTol);
    auto st = host.state(StateRef::final());
    if (!st) return st.error();
    const auto shapes = regen::overlapShapes(host.kernel(), *st, flat);
    regen::PartState tmp;
    for (size_t i = 0; i < shapes->size(); ++i) tmp.bodies.push_back({"overlap:" + std::to_string(i + 1), (*shapes)[i], {}});
    std::vector<exchange::BodyMesh> out;
    for (size_t i = 0; i < tmp.bodies.size(); ++i) {
        auto m = host.bodyMesh(tmp, int(i), params);
        if (!m) return m.error();
        out.push_back(std::move(*m));
    }
    return out;
}

Result<ReferenceGeometry> Geometry::referenceGeometry(const StateRef& ref) const {
    auto st = ThemeHost(*s_).state(ref);
    if (!st) return st.error();
    ReferenceGeometry g{(*st)->planes, (*st)->axes, (*st)->csys, {}, {}, {}, {}, (*st)->points};
    for (const auto& [id, c] : (*st)->curves) {
        ReferenceGeometry::CurveView v;
        v.closed = c.closed;
        for (double t : spans(c.U, PARAM_VIEW_CURVE_SAMPLES, 1 << 20)) v.points.push_back(approx::eval(c, t));
        if (c.closed && !v.points.empty()) v.points.back() = v.points.front();
        g.curves[id] = std::move(v);
    }
    for (const auto& [id, sf] : (*st)->surfaces) {
        g.surfaces[id] = surfaceMesh(id, sf);
        g.surfacesClosed[id] = {sf.closedU, sf.closedV};
        if (regen::surfaceClosesVolume(sf)) g.surfacesSolid.insert(id);
    }
    return g;
}

Result<PointTableFile> Geometry::readPointTable(const std::string& path, bool grid, double unitMm) {
    const auto bytes = readFileBytes(u8path(path));
    if (!bytes) return Error("IO_READ").with("file", path).with("detail", std::string("cannot open"));
    auto t = approx::parsePointTable(*bytes, grid);
    if (!t) return t.error();
    PointTableFile out;
    out.columns = t->columns;
    for (const auto& p : t->points) out.points.push_back(p * unitMm);
    out.params = t->params;
    for (const auto& r : t->rows) {
        out.rows.emplace_back();
        for (const auto& p : r) out.rows.back().push_back(p * unitMm);
    }
    return out;
}

std::vector<regen::AssemblyDatum> Geometry::nestedReferenceGeometry() const {
    const ThemeHost host(*s_);
    const auto d = host.document();
    const PartResultPtr r = host.result();
    if (!r || !r->assembly || !d->active().isAssembly()) return {};
    auto out = regen::nestedDatumsWorld(*r->assembly);
    std::erase_if(out, [&](const regen::AssemblyDatum& a) {
        if (a.kind == regen::AssemblyDatum::Kind::Plane) return false;
        const regen::InstanceEntry* e = r->assembly->find(a.node);
        const doc::Element* el = e ? regen::entryPart(*d, &host.links(), *e, nullptr) : nullptr;
        if (!el) return false;
        const auto it = el->visibility().find(a.id);
        return it != el->visibility().end() && !it->second;
    });
    return out;
}

Result<exchange::BodyMesh> Geometry::tessellation(const std::string& bodyId, const StateRef& ref,
                                                  const kernel::TessParams& params, double acceptChordTol) {
    return ThemeHost(*s_).tessellation(bodyId, ref, params, acceptChordTol);
}

Result<TopologyInfo> Geometry::topologyInfo(const std::string& name, const StateRef& ref) const {
    const ThemeHost host(*s_);
    auto st = host.state(ref);
    if (!st) return st.error();
    const kernel::Kernel& k = host.kernel();
    const regen::PartState& s = entityState(**st, name);
    const auto one = regen::resolveOneEntity(k, s, name);
    if (!one) return one.error();
    TopologyInfo ti;
    ti.kind = one->kind;
    switch (one->kind) {
        case naming::EntityKind::Face: {
            const auto& fe = s.names.faces.at(one->index);
            ti.bodyId = s.bodies.at(fe.body).id;
            ti.surface = kernel::geometry(k).faceSurface(s.bodies.at(fe.body).shape, fe.face);
            break;
        }
        case naming::EntityKind::Edge: {
            const auto& ee = s.names.edges.at(one->index);
            ti.bodyId = s.bodies.at(ee.body).id;
            ti.curve = kernel::geometry(k).edgeCurve(s.bodies.at(ee.body).shape, ee.logical);
            break;
        }
        case naming::EntityKind::Vertex: {
            const auto& ve = s.names.vertices.at(one->index);
            ti.bodyId = s.bodies.at(ve.body).id;
            ti.position = kernel::measure(k).vertexPoint(s.bodies.at(ve.body).shape, ve.vertex);
            break;
        }
    }
    return ti;
}

Result<TangentChain> Geometry::tangentChain(const std::string& edge, const StateRef& ref) const {
    return api_geometry::tangentChain(ThemeHost(*s_), edge, ref);
}

Result<EdgeBlendFrame> Geometry::edgeBlendFrame(const std::string& edge, const StateRef& ref) const {
    const ThemeHost host(*s_);
    auto st = host.state(ref);
    if (!st) return st.error();
    const kernel::Kernel& k = host.kernel();
    const regen::PartState& s = entityState(**st, edge);
    const auto one = regen::resolveOneEntity(k, s, edge);
    if (!one) return one.error();
    if (one->kind != naming::EntityKind::Edge) return badArg("edge").with("reason", "notEdge");
    const auto& ee = s.names.edges.at(one->index);
    if (ee.kernelEdges.empty() || ee.f1 == ee.f2) return badArg("edge").with("reason", "degenerate");
    const kernel::Shape& shape = s.bodies.at(ee.body).shape;
    const Point3 mid = kernel::measure(k).edgeMidpoint(shape, ee.kernelEdges[ee.kernelEdges.size() / 2]);
    const int f1 = s.names.faces.at(size_t(ee.f1)).face, f2 = s.names.faces.at(size_t(ee.f2)).face;
    const Vec3 n1 = kernel::geometry(k).faceNormalAt(shape, f1, mid), n2 = kernel::geometry(k).faceNormalAt(shape, f2, mid);
    const Vec3 b = n1 + n2;
    if (!(n1.cross(n2).norm() > EDGE_BLEND_MIN_SIN)) return badArg("edge").with("reason", "degenerate");
    const Vec3 t = n1.cross(n2).normalized();
    const Vec3 a = n2.cross(t);
    const double eps = std::max(EDGE_BLEND_PROBE_MIN,
                                EDGE_BLEND_PROBE_REL * kernel::measure(k).edgeLength(shape, ee.kernelEdges[ee.kernelEdges.size() / 2]));
    const Vec3 u2 = kernel::geometry(k).distanceToFace(shape, f2, mid + a * eps) <= kernel::geometry(k).distanceToFace(shape, f2, mid - a * eps)
                        ? a
                        : Vec3(-a);
    EdgeBlendFrame f;
    f.point = mid;
    f.convex = u2.dot(n1) < 0;
    f.toCenter = (f.convex ? -b : b).normalized();
    return f;
}

Result<std::vector<MeasureItem>> Geometry::measure(const std::vector<std::string>& refs, const StateRef& ref) const {
    return api_geometry::measure(ThemeHost(*s_), refs, ref);
}

Result<SelectionResult> Geometry::selectionCandidates(const std::string& input, const std::vector<std::string>& picks,
                                                      const StateRef& ref, const SelectionFilter& filter) const {
    return api_geometry::selectionCandidates(ThemeHost(*s_), input, picks, ref, filter);
}

std::optional<Plane> Geometry::datumPlane(const std::string& datumId) {
    return sketch::datumPlane(datumId);
}

Result<MassInfo> Geometry::massProperties(const StateRef& ref) const {
    const ThemeHost host(*s_);
    auto st = host.state(ref);
    if (!st) return st.error();
    const kernel::Kernel& k = host.kernel();
    MassInfo out;
    std::vector<kernel::MassProperties> parts;
    for (const auto& b : (*st)->bodies) parts.push_back(kernel::mass(k).massProperties(b.shape));
    for (const auto& p : parts) out.volume += p.volume, out.area += p.area;
    if (out.volume > 0) {
        Point3 c = Point3::Zero();
        for (const auto& p : parts) c += p.volume * p.centroid;
        out.centroid = c / out.volume;
        Eigen::Matrix3d I = Eigen::Matrix3d::Zero();
        for (const auto& p : parts) {
            const Vec3 d = p.centroid - out.centroid;
            I += p.inertia + p.volume * (d.squaredNorm() * Eigen::Matrix3d::Identity() - d * d.transpose());
        }
        I *= 1e-9;
        Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> es(I);
        for (int i = 0; i < 3; ++i) {
            out.principalMoments[size_t(i)] = es.eigenvalues()(i);
            out.principalAxes[size_t(i)] = es.eigenvectors().col(i).normalized();
        }
    }
    const auto d = host.document();
    const auto& el = d->active();
    if (el.material()) {
        out.density = (*el.material())["density"].get<double>();
        out.mass = *out.density * out.volume * 1e-9;
    }
    return out;
}

Result<std::vector<regen::ThreadEntry>> Geometry::threads(const StateRef& ref) const {
    auto st = ThemeHost(*s_).state(ref);
    if (!st) return st.error();
    return (*st)->threads;
}

Result<std::vector<regen::GearEntry>> Geometry::gears(const StateRef& ref) const {
    auto st = ThemeHost(*s_).state(ref);
    if (!st) return st.error();
    return (*st)->gears;
}

Result<gear::Geometry> Geometry::gearGeometry(double module, int teeth, double shift, bool internal) {
    return gear::geometry({module, teeth, shift, internal});
}

Result<gear::Geometry> Geometry::gearGeometry(const gear::Params& p) {
    return gear::geometry(p);
}

Result<gear::BevelGeometry> Geometry::bevelGearGeometry(const gear::BevelParams& p) { return gear::bevelGeometry(p); }

Result<gear::WormGeometry> Geometry::wormGearGeometry(const gear::WormParams& p) { return gear::wormGeometry(p); }

Result<drive::SprocketGeometry> Geometry::sprocketGeometry(double t, double d1, double b3, double h, double A, int rows, int z, bool plain) {
    return drive::sprocketGeometry({t, d1, b3, h, A, rows}, z, plain ? drive::SprocketProfile::Plain : drive::SprocketProfile::Shifted);
}

Result<drive::Groove> Geometry::pulleyGrooveGeometry(const std::string& section, double dp) { return drive::vGroove(section, dp); }

Result<drive::DrivePath> Geometry::drivePath(const std::vector<drive::Wheel>& wheels) { return drive::drivePath(wheels); }

Result<DriveDesign> Geometry::driveDesign(const DriveDesignInput& in) {
    DriveDesign out;
    out.kind = in.kind;
    if (in.kind == "chain") {
        auto r = drive::chainDesign(in.chain, in.candidates);
        if (!r) return r.error();
        out.chain = *r;
    } else if (in.kind == "vBelt") {
        auto r = drive::vBeltDesign(in.vBelt);
        if (!r) return r.error();
        out.vBelt = *r;
    } else if (in.kind == "flat") {
        auto r = drive::flatDesign(in.flat);
        if (!r) return r.error();
        out.flat = *r;
    } else if (in.kind == "rope") {
        auto r = drive::ropeHoist(in.rope, in.ropes);
        if (!r) return r.error();
        out.rope = *r;
    } else if (in.kind == "traction") {
        auto r = drive::tractionChain(in.traction, in.candidates);
        if (!r) return r.error();
        out.traction = *r;
    } else {
        return Error("DRIVE_DESIGN_INPUT").with("name", std::string("kind"));
    }
    return out;
}

}
