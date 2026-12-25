// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/drive_geometry.h"
#include "regen/eval_common.h"

#include "drive/belt.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "regen/regen.h"

#include <algorithm>
#include <cmath>

namespace construe::regen {

using namespace detail;

namespace {

std::optional<std::pair<Point2, double>> circleThrough(const Point2& p, const Point2& q, const Point2& r) {
    const double d = 2 * (p.x() * (q.y() - r.y()) + q.x() * (r.y() - p.y()) + r.x() * (p.y() - q.y()));
    if (std::abs(d) < 1e-12) return std::nullopt;
    const double p2 = p.squaredNorm(), q2 = q.squaredNorm(), r2 = r.squaredNorm();
    const Point2 c((p2 * (q.y() - r.y()) + q2 * (r.y() - p.y()) + r2 * (p.y() - q.y())) / d,
                   (p2 * (r.x() - q.x()) + q2 * (p.x() - r.x()) + r2 * (q.x() - p.x())) / d);
    return std::make_pair(c, (p - c).norm());
}

drive::Loop timingOutline(int n, double R, double depth, double gap) {
    drive::Loop l;
    const double tau = 2 * PI / n, r0 = R - depth, half = std::asin(std::min(1.0, gap / 2 / R)), halfIn = std::asin(std::min(1.0, gap / 2 / r0));
    auto P = [](double r, double a) { return Point2(r * std::cos(a), r * std::sin(a)); };
    for (int k = 0; k < n; ++k) {
        const double c = k * tau;
        drive::Seg in, bottom, out, tip;
        in.kind = drive::Seg::Kind::Line, in.a = P(R, c - half), in.b = P(r0, c - halfIn);
        bottom.kind = drive::Seg::Kind::Arc, bottom.radius = r0, bottom.a = P(r0, c - halfIn), bottom.b = P(r0, c + halfIn);
        out.kind = drive::Seg::Kind::Line, out.a = P(r0, c + halfIn), out.b = P(R, c + half);
        tip.kind = drive::Seg::Kind::Arc, tip.radius = R, tip.a = P(R, c + half), tip.b = P(R, c + tau - half);
        l.push_back(in), l.push_back(bottom), l.push_back(out), l.push_back(tip);
    }
    return l;
}

}

EvalPtr RegenEngine::evalPulleyGroove(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const doc::Feature& f = c.f;
    const Json& d = f.pattern()->def();
    const auto cf = cylinderFaceRef(c, *input, d["face"].get<std::string>(), "/face");
    if (!cf) return finish(c, input);
    if (cf->internal) {
        c.error(refGeometry("face", "face concave"), "/face");
        return finish(c, input);
    }
    const auto& fe = *cf->face;
    const kernel::Shape& sh = *cf->shape;
    const kernel::SurfaceInfo& si = cf->surface;
    const Vec3 a = cf->axis;
    const double rFace = si.radius;
    const std::string kind = d["kind"].get<std::string>();
    auto len = [&](const Json& o, const char* key, const std::string& path) -> std::optional<double> {
        const auto v = c.field(o[key].get<std::string>(), expr::LENGTH, path);
        if (v && !(*v > 0) && std::string(key) != "crownHeight" && std::string(key) != "offset") {
            c.badValue(key, *v, path);
            return std::nullopt;
        }
        return v;
    };
    auto integer = [&](const Json& o, const char* key, const std::string& path) -> std::optional<int> {
        if (!o.contains(key)) return 1;
        const auto v = c.field(o[key].get<std::string>(), expr::DIMLESS, path);
        if (!v) return std::nullopt;
        if (std::abs(*v - std::round(*v)) > DRIVE_TEETH_INT_TOL || std::round(*v) < 1 || *v > 1e4) {
            c.badValue(key, *v, path);
            return std::nullopt;
        }
        return int(std::lround(*v));
    };
    const auto dp = len(d, "diameter", "/diameter");
    if (!dp) return finish(c, input);
    const auto n = integer(d, "grooves", "/grooves");
    if (!n) return finish(c, input);
    struct StepIn {
        double dp;
        int n;
    };
    std::vector<StepIn> steps{{*dp, *n}};
    if (d.contains("steps"))
        for (size_t k = 0; k < d["steps"].size(); ++k) {
            const Json& s = d["steps"][k];
            const std::string base = "/steps/" + std::to_string(k);
            const auto sd = len(s, "diameter", base + "/diameter");
            if (!sd) return finish(c, input);
            const auto sn = integer(s, "grooves", base + "/grooves");
            if (!sn) return finish(c, input);
            steps.push_back({*sd, *sn});
        }
    std::map<std::string, double> prof;
    if (d.contains("profile"))
        for (auto it = d["profile"].begin(); it != d["profile"].end(); ++it) {
            const std::string k = it.key();
            const auto dim = k == "angle" ? expr::ANGLE : k == "teeth" ? expr::DIMLESS : expr::LENGTH;
            const auto v = c.field(it.value().get<std::string>(), dim, "/profile/" + k);
            if (!v) return finish(c, input);
            if (!(*v > 0)) {
                c.badValue("profile." + k, *v, "/profile/" + k);
                return finish(c, input);
            }
            prof[k] = *v;
        }
    auto need = [&](const char* k) -> std::optional<double> {
        if (auto it = prof.find(k); it != prof.end()) return it->second;
        c.badValue(std::string("profile.") + k, 0, "/profile");
        return std::nullopt;
    };
    const auto range = kernel::axialRange(k_, sh, fe.face, si.point, a);
    if (!range) {
        c.error(refGeometry("face", "face not cylindrical"), "/face");
        return finish(c, input);
    }
    const double faceLen = range->second - range->first;
    const bool rev = d.contains("reverse") && d["reverse"].get<bool>();
    const Vec3 dir = rev ? Vec3(-a) : a;
    const Vec3 u = a.unitOrthogonal();
    Plane pl;
    pl.origin = si.point + (rev ? range->second : range->first) * a;
    pl.x = dir, pl.y = u, pl.normal = dir.cross(u);
    PulleyEntry rec;
    rec.feature = f.id(), rec.kind = kind, rec.section = d.value("section", std::string());
    rec.origin = pl.origin, rec.dir = dir;
    std::vector<drive::Loop> cuts;
    double offset = -1;
    if (d.contains("offset")) {
        const auto v = len(d, "offset", "/offset");
        if (!v) return finish(c, input);
        offset = *v;
    }
    const double margin = rFace * DRIVE_GROOVE_MARGIN + 1;
    double at = 0;
    double shift = 0;
    if (kind == "variable" && d.contains("shift")) {
        const auto v = len(d, "shift", "/shift");
        if (!v) return finish(c, input);
        if (*v < 0) {
            c.badValue("shift", *v, "/shift");
            return finish(c, input);
        }
        shift = *v;
    }
    if (kind == "vBelt" || kind == "variable" || kind == "polyV") {
        for (size_t k = 0; k < steps.size(); ++k) {
            drive::Groove g;
            if (kind == "polyV") {
                const auto e = need("pitch");
                if (!e) return finish(c, input);
                const auto h = need("depth");
                if (!h) return finish(c, input);
                g.angle = prof.count("angle") ? prof["angle"] : DRIVE_POLYV_ANGLE;
                g.e = *e, g.h = *h, g.b = 0, g.Wp = 2 * *h * std::tan(g.angle / 2), g.f = prof.count("edge") ? prof["edge"] : *e / 2;
                g.dp = steps[k].dp;
            } else if (!rec.section.empty()) {
                auto gr = drive::vGroove(rec.section, steps[k].dp);
                if (!gr) {
                    const std::string path = k == 0 ? "/diameter" : "/steps/" + std::to_string(k - 1) + "/diameter";
                    if (gr.error().code == "DRIVE_SECTION") c.badValue("section", 0, "/section");
                    else c.badValue("diameter", steps[k].dp, path);
                    return finish(c, input);
                }
                g = *gr;
            } else {
                for (const char* key : {"width", "depth", "pitch", "angle"})
                    if (!need(key)) return finish(c, input);
                g.Wp = prof["width"], g.h = prof["depth"], g.e = prof["pitch"], g.angle = prof["angle"], g.b = 0, g.dp = steps[k].dp;
                g.f = prof.count("edge") ? prof["edge"] : g.e / 2;
            }
            for (const auto& [key, out] : {std::pair<const char*, double*>{"width", &g.Wp}, {"depth", &g.h}, {"pitch", &g.e}, {"edge", &g.f},
                                           {"angle", &g.angle}, {"radius", &g.r}, {"height", &g.b}})
                if (auto it = prof.find(key); it != prof.end()) *out = it->second;
            if (k == 0 && offset >= 0) at = offset - g.f;
            const double de = drive::pulleyOuterDiameter(g), W = drive::pulleyWidth(g, steps[k].n) + steps[k].n * shift;
            if (de > 2 * rFace + DRIVE_DIAMETER_TOL) {
                c.error(Error("REGEN_GEAR_DIAMETER").with("actual", 2 * rFace).with("expected", de), "/face");
                return finish(c, input);
            }
            const double dpAt = drive::variatorDiameter(g, shift);
            if (dpAt / 2 <= g.dp / 2 - g.h + DRIVE_DIAMETER_TOL) {
                c.badValue("shift", shift, "/shift");
                return finish(c, input);
            }
            for (auto l : drive::variatorCutProfiles(g, steps[k].n, margin + rFace - de / 2, shift)) {
                for (auto& s : l) s.a.x() += at, s.b.x() += at;
                cuts.push_back(std::move(l));
            }
            if (2 * rFace > de + DRIVE_DIAMETER_TOL) cuts.push_back(polygon({{at, de / 2}, {at + W, de / 2}, {at + W, rFace + margin}, {at, rFace + margin}}));
            rec.steps.push_back({dpAt, de, steps[k].n, at + g.f, W});
            if (k == 0) rec.Wp = g.Wp, rec.b = g.b, rec.h = g.h, rec.e = g.e, rec.f = g.f, rec.r = g.r, rec.angle = g.angle;
            at += W;
        }
        if (at > faceLen + DRIVE_WIDTH_TOL) {
            c.badValue("grooves", double(*n), "/grooves");
            return finish(c, input);
        }
        if (kind == "variable") {
            rec.dpMin = rec.dpMax = *dp;
            for (const auto& [key, out] : {std::pair<const char*, double*>{"diameterMin", &rec.dpMin}, {"diameterMax", &rec.dpMax}}) {
                if (!d.contains(key)) continue;
                const auto v = len(d, key, std::string("/") + key);
                if (!v) return finish(c, input);
                *out = *v;
            }
            if (rec.dpMin > *dp + DRIVE_DIAMETER_TOL || rec.dpMax < *dp - DRIVE_DIAMETER_TOL) {
                c.badValue("diameter", *dp, "/diameter");
                return finish(c, input);
            }
            const double dpAt = rec.steps.empty() ? *dp : rec.steps[0].dp;
            if (shift > 0 && rec.dpMin > dpAt + DRIVE_DIAMETER_TOL) {
                c.badValue("shift", shift, "/shift");
                return finish(c, input);
            }
        }
    } else if (kind == "flat") {
        double W = faceLen;
        double bw = 0;
        if (d.contains("beltWidth")) {
            const auto v = len(d, "beltWidth", "/beltWidth");
            if (!v) return finish(c, input);
            bw = *v;
            W = drive::flatRim(bw, *dp).width;
        }
        if (W > faceLen + DRIVE_WIDTH_TOL) {
            c.badValue("beltWidth", bw, "/beltWidth");
            return finish(c, input);
        }
        double crown = drive::flatRim(bw > 0 ? bw : std::max(0.0, (W - 10) / 1.1), *dp).crown;
        if (d.contains("crownHeight")) {
            const auto v = len(d, "crownHeight", "/crownHeight");
            if (!v) return finish(c, input);
            if (*v < 0) {
                c.badValue("crownHeight", *v, "/crownHeight");
                return finish(c, input);
            }
            crown = *v;
        }
        if (offset >= 0) at = offset;
        const double R = *dp / 2;
        if (R > rFace + DRIVE_DIAMETER_TOL) {
            c.error(Error("REGEN_GEAR_DIAMETER").with("actual", 2 * rFace).with("expected", *dp), "/face");
            return finish(c, input);
        }
        const double top = rFace + margin;
        drive::Loop l;
        auto line = [&](Point2 p, Point2 q) {
            drive::Seg s;
            s.a = p, s.b = q;
            l.push_back(s);
        };
        const double apex = std::abs(R - rFace) <= DRIVE_DIAMETER_TOL ? rFace + DRIVE_CROWN_LIFT : R;
        const Point2 p0(at, R - crown), p1(at + W, R - crown), mid(at + W / 2, apex);
        line({at, top}, p0);
        if (crown > DRIVE_WIDTH_TOL) {
            const auto cc = circleThrough(p0, mid, p1);
            drive::Seg arc;
            arc.kind = drive::Seg::Kind::Arc, arc.a = p0, arc.b = p1, arc.center = cc->first, arc.radius = cc->second;
            arc.ccw = (p0 - cc->first).x() * (p1 - cc->first).y() - (p0 - cc->first).y() * (p1 - cc->first).x() > 0;
            l.push_back(arc);
        } else {
            line(p0, p1);
        }
        line(p1, {at + W, top});
        line({at + W, top}, {at, top});
        if (crown > DRIVE_WIDTH_TOL || R < rFace - DRIVE_DIAMETER_TOL) {
            cuts.push_back(std::move(l));
        }
        rec.steps.push_back({*dp, *dp, 1, at + W / 2, W});
        rec.crown = crown;
    } else {
        const auto teeth = need("teeth");
        if (!teeth) return finish(c, input);
        const auto gap = need("width");
        if (!gap) return finish(c, input);
        const auto depth = need("depth");
        if (!depth) return finish(c, input);
        if (std::abs(*teeth - std::round(*teeth)) > DRIVE_TEETH_INT_TOL || *teeth < 3) {
            c.badValue("profile.teeth", *teeth, "/profile/teeth");
            return finish(c, input);
        }
        const int N = int(std::lround(*teeth));
        const double R = *dp / 2;
        if (R > rFace + DRIVE_DIAMETER_TOL || *depth >= R || *gap >= 2 * PI * R / N) {
            c.badValue("profile", *depth, "/profile");
            return finish(c, input);
        }
        Plane wp;
        wp.origin = pl.origin - DRIVE_TIMING_PAST * dir, wp.normal = dir, wp.x = u, wp.y = dir.cross(u);
        kernel::Profile p;
        p.plane = wp;
        p.outer = circleLoop(wp, rFace + margin, "w1");
        p.holes.push_back(toKernelLoop(timingOutline(N, R, *depth, *gap), wp, "v"));
        kernel::Extent ext;
        ext.kind = kernel::Extent::Kind::Blind;
        ext.depth = faceLen + 2 * DRIVE_TIMING_PAST;
        auto r = kernel::build(k_).extrude(p, ext, false);
        if (!r) {
            c.kernelError(r.error());
            return fail(c, input, cancelledOut);
        }
        rec.steps.push_back({*dp, *dp, N, faceLen / 2, faceLen});
        rec.teeth = N, rec.h = *depth, rec.b = *gap;
        ToolBuild tb = generatedTool(c, *r);
        return commitTool(c, input, st, "cut", tb, cancelledOut, {{}, [&] { st->pulleys.push_back(rec); }});
    }
    if (cuts.empty()) {
        st->pulleys.push_back(rec);
        return finish(c, st);
    }
    ToolBuild total;
    kernel::Axis ax{pl.origin, dir};
    for (size_t k = 0; k < cuts.size(); ++k) {
        kernel::Profile p;
        p.plane = pl;
        std::string prefix = "g";
        if (k >= 26) prefix += char('a' + (k / 26 - 1) % 26);
        prefix += char('a' + k % 26);
        p.outer = toKernelLoop(cuts[k], pl, prefix);
        kernel::RevolveExtent re;
        re.kind = kernel::RevolveExtent::Kind::Full;
        auto r = kernel::build(k_).revolve(p, ax, re, c.cancel);
        if (!r) {
            c.kernelError(r.error());
            return fail(c, input, cancelledOut);
        }
        if (!uniteInto(c, total, generatedTool(c, *r))) return fail(c, input, cancelledOut);
    }
    return commitTool(c, input, st, "cut", total, cancelledOut, {{}, [&] { st->pulleys.push_back(rec); }});
}

}
