// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"

#include "drive/belt.h"
#include "drive/path.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "regen/regen.h"
#include "regen/tables.h"

#include <algorithm>
#include <cmath>

namespace construe::regen {

using namespace detail;

namespace {

struct WheelGeo {
    std::string path;
    Point3 p = Point3::Zero();
    Vec3 w = Vec3::UnitZ();
    double r = 0;
    int teeth = 0;
    double pitch = 0;
    double rowWidth = 0;
    double plate = 0, roller = 0;
    std::string section;
    std::string kind;
};

const AssemblyPart* partOf(const PartState& v, const std::string& path) {
    for (const auto& p : v.assemblyParts)
        if (p.path == path) return &p;
    return nullptr;
}

double densityOf(const std::string& material) {
    if (material.empty()) return 0;
    for (const auto& m : materialLibrary()["materials"])
        if (m.value("id", std::string()) == material || m.value("name", std::string()) == material) return m.value("density", 0.0);
    return 0;
}

}

EvalPtr RegenEngine::evalDrive(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st) {
    const doc::Feature& f = c.f;
    const Json& d = f.pattern()->def();
    const std::string kind = d["kind"].get<std::string>();
    const bool chain = kind == "chain";
    const bool rope = kind == "rope";
    std::vector<WheelGeo> geo;
    const Json& wheels = d["wheels"];
    for (size_t i = 0; i < wheels.size(); ++i) {
        const Json& wj = wheels[i];
        const std::string sub = "/wheels/" + std::to_string(i);
        const std::string ref = wj["ref"].get<std::string>();
        WheelGeo g;
        const size_t slash = ref.rfind('/');
        const AssemblyPart* part = slash == std::string::npos ? nullptr : partOf(*input, ref.substr(0, slash));
        const std::string name = slash == std::string::npos ? ref : ref.substr(slash + 1);
        if (part) {
            g.path = part->path;
            const PartState& ps = *part->local;
            for (const auto& s : ps.sprockets)
                if (s.feature == name) {
                    g.kind = "sprocket", g.p = s.origin, g.w = s.dir, g.r = s.dd / 2, g.teeth = s.teeth, g.pitch = s.pitch;
                    g.rowWidth = (s.rows - 1) * s.rowPitch + DRIVE_CHAIN_BAND * s.innerWidth, g.plate = s.plate, g.roller = s.roller;
                    if (s.kind == "toothed") g.rowWidth = s.crownWidth, g.plate = (s.dd - s.Di) / 2;
                }
            for (const auto& s : ps.pulleys)
                if (s.feature == name && !s.steps.empty()) {
                    const size_t k = std::min<size_t>(size_t(std::max(0, wj.value("step", 0))), s.steps.size() - 1);
                    g.kind = "pulley", g.p = s.origin + s.steps[k].offset * s.dir, g.w = s.dir, g.r = s.steps[k].dp / 2, g.teeth = s.teeth;
                    g.section = s.section;
                }
            for (const auto& s : ps.gears)
                if (s.feature == name) g.kind = "gear", g.p = s.origin + s.width / 2 * s.dir, g.w = s.dir, g.r = s.d / 2, g.teeth = s.teeth;
            if (auto it = ps.axes.find(name); g.kind.empty() && it != ps.axes.end()) g.kind = "axis", g.p = it->second.point, g.w = it->second.dir.normalized();
            if (!g.kind.empty()) g.p = part->world.apply(g.p), g.w = part->world.applyDir(g.w).normalized();
        }
        if (g.kind.empty()) {
            std::vector<Message> keep = c.messages;
            const auto cf = cylinderFaceRef(c, *input, ref, sub + "/ref");
            if (!cf) {
                c.messages = keep;
                c.error(Error("DRIVE_WHEEL_REF").with("ref", ref), sub + "/ref");
                return finish(c, input);
            }
            g.kind = "face", g.p = cf->surface.point, g.w = cf->axis, g.r = cf->surface.radius;
            if (slash != std::string::npos) g.path = ref.substr(0, slash);
        }
        if (wj.contains("radius")) {
            const auto v = c.field(wj["radius"].get<std::string>(), expr::LENGTH, sub + "/radius");
            if (!v) return finish(c, input);
            if (!(*v > 0)) {
                c.badValue("radius", *v, sub + "/radius");
                return finish(c, input);
            }
            g.r = *v;
        }
        if (wj.contains("teeth")) {
            const auto v = c.field(wj["teeth"].get<std::string>(), expr::DIMLESS, sub + "/teeth");
            if (!v) return finish(c, input);
            if (std::abs(*v - std::round(*v)) > DRIVE_TEETH_INT_TOL || *v < 1) {
                c.badValue("teeth", *v, sub + "/teeth");
                return finish(c, input);
            }
            g.teeth = int(std::lround(*v));
        }
        const bool end = rope && (i == 0 || i + 1 == wheels.size());
        if (!end && !(g.r > 0)) {
            c.error(Error("DRIVE_WHEEL_REF").with("ref", ref), sub + "/radius");
            return finish(c, input);
        }
        geo.push_back(g);
    }
    DriveEntry de;
    de.kind = kind;
    const Vec3 N = geo[0].w;
    Plane pl;
    pl.origin = geo[0].p;
    pl.normal = N;
    pl.x = N.unitOrthogonal();
    pl.y = N.cross(pl.x);
    de.plane = pl;
    double span = 0;
    for (size_t i = 1; i < geo.size(); ++i) span = std::max(span, (geo[i].p - geo[0].p).norm());
    for (size_t i = 1; i < geo.size(); ++i) {
        if (geo[i].w.cross(N).norm() > DRIVE_AXIS_PARALLEL_TOL) {
            c.error(Error("DRIVE_AXES_NOT_PARALLEL").with("index", double(i)), "/wheels/" + std::to_string(i) + "/ref");
            return finish(c, input);
        }
        const double off = std::abs((geo[i].p - pl.origin).dot(N));
        if (off > DRIVE_PLANE_OFFSET * span + DRIVE_PLANE_TOL)
            c.warning(Error("DRIVE_WHEEL_OFF_PLANE").with("index", double(i)).with("actual", off).with("expected", DRIVE_PLANE_OFFSET * span));
    }
    if (rope) {
        if (geo.size() < 3) {
            c.error(Error("DRIVE_WHEELS").with("actual", double(geo.size() < 2 ? 0 : geo.size() - 2)), "/wheels");
            return finish(c, input);
        }
        std::vector<drive::Wheel> blocks;
        std::vector<bool> moving;
        for (size_t i = 1; i + 1 < geo.size(); ++i) {
            drive::Wheel w;
            w.c = pl.toLocal(geo[i].p);
            w.r = geo[i].r;
            w.side = wheels[i].value("side", std::string("outer")) == "inner" ? drive::Side::Inner : drive::Side::Outer;
            blocks.push_back(w);
            moving.push_back(wheels[i].value("role", std::string()) == "load");
        }
        auto rp = drive::ropePath(pl.toLocal(geo.front().p), blocks, pl.toLocal(geo.back().p));
        if (!rp) {
            Error e = rp.error();
            const auto ix = e.numberParam("index");
            const std::string at = ix && *ix >= 0 ? "/wheels/" + std::to_string(int(*ix) + 1) : "/wheels";
            c.error(e, at);
            return finish(c, input);
        }
        de.path = rp->segments();
        de.pathLength = de.length = rp->length;
        de.standard = d.value("standard", std::string());
        de.multiplicity = drive::ropeMultiplicity(moving, wheels[0].value("role", std::string()) == "load",
                                                  wheels[wheels.size() - 1].value("role", std::string()) == "load");
        Json ws = Json::array();
        for (size_t i = 0; i < geo.size(); ++i) {
            DriveWheel w;
            w.ref = wheels[i]["ref"].get<std::string>();
            w.path = geo[i].path;
            w.side = wheels[i].value("side", std::string("outer"));
            w.role = wheels[i].value("role", std::string(i == 0 || i + 1 == geo.size() ? "end" : "guide"));
            const Point2 c2 = pl.toLocal(geo[i].p);
            w.center = Point3(c2.x(), c2.y(), 0);
            w.axis = geo[i].w;
            const bool block = i > 0 && i + 1 < geo.size();
            w.radius = block ? geo[i].r : 0;
            w.wrap = block ? rp->wrap[i - 1] : 0;
            ws.push_back({{"ref", w.ref}, {"radius", w.radius}, {"wrap", w.wrap * 180 / PI}, {"role", w.role}});
            de.wheels.push_back(w);
        }
        de.report = {{"kind", kind}, {"pathLength", de.pathLength}, {"length", de.length}, {"multiplicity", de.multiplicity}, {"wheels", ws}};
        if (!de.standard.empty()) de.report["standard"] = de.standard;
        st->drives[f.id()] = std::move(de);
        return finish(c, st);
    }
    std::vector<drive::Wheel> dw;
    for (size_t i = 0; i < geo.size(); ++i) {
        drive::Wheel w;
        w.c = pl.toLocal(geo[i].p);
        w.r = geo[i].r;
        w.side = wheels[i].value("side", std::string("outer")) == "inner" ? drive::Side::Inner : drive::Side::Outer;
        dw.push_back(w);
    }
    auto path = drive::drivePath(dw);
    if (!path) {
        Error e = path.error();
        const std::string at = e.numberParam("index") ? "/wheels/" + std::to_string(int(*e.numberParam("index"))) : "/wheels";
        c.error(e, at);
        return finish(c, input);
    }
    de.path = path->loop();
    de.pathLength = path->length;
    double t = 0;
    if (d.contains("pitch")) {
        const auto v = c.field(d["pitch"].get<std::string>(), expr::LENGTH, "/pitch");
        if (!v) return finish(c, input);
        t = *v;
    }
    for (size_t i = 0; i < geo.size(); ++i)
        if (geo[i].pitch > 0) {
            if (t > 0 && std::abs(geo[i].pitch - t) > DRIVE_PITCH_TOL) {
                c.error(Error("DRIVE_PITCH_MISMATCH").with("index", double(i)).with("actual", geo[i].pitch).with("expected", t),
                        "/wheels/" + std::to_string(i) + "/ref");
                return finish(c, input);
            }
            t = geo[i].pitch;
        }
    if (chain && !(t > 0)) {
        c.badValue("pitch", t, "/pitch");
        return finish(c, input);
    }
    de.pitch = t;
    std::string section = d.value("section", std::string());
    for (const auto& g : geo)
        if (section.empty() && !g.section.empty()) section = g.section;
    de.section = section;
    de.standard = d.value("standard", std::string());
    const bool fixed = d.contains("length") && d["length"].value("mode", std::string("auto")) == "fixed";
    double fixedValue = 0;
    if (fixed && d["length"].contains("value")) {
        const auto v = c.field(d["length"]["value"].get<std::string>(), expr::DIMLESS, "/length/value");
        if (!v) return finish(c, input);
        fixedValue = *v;
    }
    const bool even = !d.value("oddLinks", false);
    if (chain) {
        if (fixed) {
            if (std::abs(fixedValue - std::round(fixedValue)) > DRIVE_TEETH_INT_TOL || fixedValue < 3) {
                c.badValue("length.value", fixedValue, "/length/value");
                return finish(c, input);
            }
            de.links = int(std::lround(fixedValue));
        } else {
            de.links = drive::linksFor(path->length, t, even);
        }
        de.length = de.links * t;
    } else if (fixed) {
        de.length = fixedValue;
    } else if (!section.empty() && drive::vBeltSection(section)) {
        auto lp = drive::nearestBeltLength(section, path->length);
        de.length = lp ? *lp : path->length;
    } else {
        de.length = path->length;
    }
    if (de.length < path->length - DRIVE_LENGTH_FIT_TOL) {
        c.error(Error("DRIVE_LENGTH_SHORT").with("actual", de.length).with("expected", path->length), fixed ? "/length/value" : "/wheels");
        return finish(c, input);
    }
    if (de.length > path->length + DRIVE_LENGTH_FIT_TOL && !path->tangents.empty()) {
        size_t k = 0;
        double best = 0;
        for (size_t i = 0; i < path->tangents.size(); ++i) {
            const double l = (path->tangents[i].b - path->tangents[i].a).norm();
            if (l > best) best = l, k = i;
        }
        (void)k;
        de.sag = drive::catenarySag(best, best + de.length - path->length).f;
    }
    for (size_t i = 0; i < geo.size(); ++i) {
        DriveWheel w;
        w.ref = wheels[i]["ref"].get<std::string>();
        w.path = geo[i].path;
        w.side = wheels[i].value("side", std::string("outer"));
        w.role = wheels[i].value("role", std::string(i == 0 ? "driver" : "driven"));
        w.center = Point3(dw[i].c.x(), dw[i].c.y(), 0);
        w.axis = geo[i].w;
        w.radius = geo[i].r;
        w.teeth = geo[i].teeth;
        w.wrap = path->wrap[i];
        const double q = (geo[0].teeth > 0 && geo[i].teeth > 0) ? double(geo[0].teeth) / geo[i].teeth : geo[0].r / geo[i].r;
        w.ratio = (dw[i].side == dw[0].side ? 1.0 : -1.0) * q;
        de.wheels.push_back(w);
    }
    if (chain)
        for (const auto& p : drive::rollersAlong(*path, t, de.links)) de.rollers.push_back(Point3(p.x(), p.y(), 0));
    const std::string body = d.value("body", std::string("simplified"));
    double bandW = 0, bandTop = 0, bandBottom = 0, bandWBottom = 0;
    double massPerM = 0;
    if (chain) {
        double w = 0, h = 0;
        for (const auto& g : geo)
            if (g.kind == "sprocket") w = std::max(w, g.rowWidth), h = std::max(h, g.plate > 0 ? g.plate : g.roller);
        bandW = bandWBottom = w, bandTop = bandBottom = h / 2;
    } else if (const auto* vs = section.empty() ? nullptr : drive::vBeltSection(section)) {
        const double tg = std::tan(DRIVE_VBELT_ANGLE / 2);
        bandW = vs->W, bandTop = (vs->W - vs->Wp) / (2 * tg), bandBottom = vs->T - bandTop, bandWBottom = vs->W - 2 * vs->T * tg;
        massPerM = vs->mass;
    } else if (d.contains("beltWidth") && d.contains("beltThickness")) {
        const auto bw = c.field(d["beltWidth"].get<std::string>(), expr::LENGTH, "/beltWidth");
        if (!bw) return finish(c, input);
        const auto bt = c.field(d["beltThickness"].get<std::string>(), expr::LENGTH, "/beltThickness");
        if (!bt) return finish(c, input);
        bandW = bandWBottom = *bw, bandTop = 0, bandBottom = *bt;
    }
    if (body == "links" && chain) {
        if (!d.contains("links")) {
            c.badValue("links", 0, "/links");
            return finish(c, input);
        }
        const Json& lj = d["links"];
        for (int n = 0; n < de.links && de.rollers.size() >= 2; ++n) {
            const Point3 a = de.rollers[size_t(n) % de.rollers.size()], b = de.rollers[size_t(n + 1) % de.rollers.size()];
            const Vec3 x = pl.x * (b - a).x() + pl.y * (b - a).y();
            DriveEntry::Link l;
            l.id = "L" + std::to_string(n + 1);
            const bool cranked = !even && n + 1 == de.links && lj.contains("offset");
            const Json& r = cranked ? lj["offset"] : (n % 2 == 0 ? lj["inner"] : lj["outer"]);
            l.outer = n % 2 == 1;
            l.element = r.value("element", std::string());
            l.file = r.contains("library") ? "library:" + r["library"].get<std::string>() : r.value("file", std::string());
            l.world.R.col(0) = x.normalized();
            l.world.R.col(2) = N;
            l.world.R.col(1) = N.cross(x.normalized());
            l.world.t = pl.toWorld(Point2(a.x(), a.y()));
            de.linkPlaces.push_back(l);
        }
    } else if (body == "simplified" && bandW > 0 && bandTop + bandBottom > 0) {
        const drive::Seg& s0 = de.path.front();
        const Point2 a2 = s0.a;
        Vec3 T;
        if (s0.kind == drive::Seg::Kind::Arc) {
            const Point2 rr = (a2 - s0.center) / s0.radius;
            const Point2 tt = s0.ccw ? Point2(-rr.y(), rr.x()) : Point2(rr.y(), -rr.x());
            T = tt.x() * pl.x + tt.y() * pl.y;
        } else {
            const Point2 tt = (s0.b - s0.a).normalized();
            T = tt.x() * pl.x + tt.y() * pl.y;
        }
        const Vec3 R = T.cross(N);
        kernel::Profile sp;
        sp.plane.origin = pl.toWorld(a2);
        sp.plane.normal = T;
        sp.plane.x = N;
        sp.plane.y = R;
        auto seg = [&](const std::string& id, Point2 p, Point2 q) {
            kernel::Segment3 s;
            s.id = id, s.kind = kernel::Segment3::Kind::Line, s.p1 = sp.plane.toWorld(p), s.p2 = sp.plane.toWorld(q);
            sp.outer.segments.push_back(s);
        };
        const Point2 q[4] = {{-bandWBottom / 2, -bandBottom}, {bandWBottom / 2, -bandBottom}, {bandW / 2, bandTop}, {-bandW / 2, bandTop}};
        for (int k = 0; k < 4; ++k) seg("s" + std::to_string(k + 1), q[k], q[(k + 1) % 4]);
        std::vector<kernel::PathSegment> ps;
        int n = 0;
        for (const auto& s : de.path) {
            kernel::PathSegment p;
            p.id = "p" + std::to_string(++n);
            p.a = pl.toWorld(s.a), p.b = pl.toWorld(s.b);
            if (s.kind == drive::Seg::Kind::Arc) {
                p.arc = true, p.center = pl.toWorld(s.center), p.axis = s.ccw ? N : Vec3(-N);
            }
            if ((p.b - p.a).norm() < DRIVE_PLANE_TOL && !p.arc) continue;
            ps.push_back(p);
        }
        auto r = kernel::build(k_).pipeSweep(sp, ps, c.cancel);
        if (!r) {
            c.kernelError(r.error());
            return finish(c, input);
        }
        auto bs = std::make_shared<PartState>();
        const ToolBuild tb = generatedTool(c, *r);
        bs->bodies.push_back({f.id() + "/body", tb.shape, tb.bases});
        rename(k_, *bs);
        de.volume = kernel::mass(k_).volume(tb.shape);
        de.body = bs;
    }
    const double rho = densityOf(d.value("material", std::string(chain ? DRIVE_CHAIN_MATERIAL : "")));
    if (rho > 0) de.mass = de.volume * 1e-9 * rho;
    else if (massPerM > 0) de.mass = massPerM * de.length / 1000;
    Json rep = {{"kind", kind}, {"pathLength", de.pathLength}, {"length", de.length}, {"sag", de.sag}};
    if (chain) rep["links"] = de.links, rep["pitch"] = t;
    if (!section.empty()) rep["section"] = section;
    if (!de.standard.empty()) rep["standard"] = de.standard;
    Json ws = Json::array();
    for (const auto& w : de.wheels)
        ws.push_back({{"ref", w.ref}, {"radius", w.radius}, {"teeth", w.teeth}, {"wrap", w.wrap * 180 / PI}, {"ratio", w.ratio}, {"role", w.role}});
    rep["wheels"] = ws;
    if (de.mass > 0) rep["mass"] = de.mass;
    de.report = rep;
    st->drives[f.id()] = std::move(de);
    return finish(c, st);
}

}
