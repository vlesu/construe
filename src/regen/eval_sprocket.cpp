// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/drive_geometry.h"
#include "regen/eval_common.h"

#include "drive/sprocket.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "regen/regen.h"
#include "sheet/features.h"
#include "sheet/layouts.h"
#include "sheet/model.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>

namespace construe::regen {

using namespace detail;

namespace {

kernel::Profile ringProfile(const Plane& pl, kernel::Loop3 outer, kernel::Loop3 hole) {
    kernel::Profile p;
    p.plane = pl;
    p.outer = std::move(outer);
    p.holes.push_back(std::move(hole));
    return p;
}

kernel::Profile loopProfile(const Plane& pl, const drive::Loop& l, const std::string& prefix) {
    kernel::Profile p;
    p.plane = pl;
    p.outer = toKernelLoop(l, pl, prefix);
    return p;
}

Plane shifted(const Plane& pl, double s) {
    Plane q = pl;
    q.origin = pl.origin + s * pl.normal;
    return q;
}

kernel::Profile shiftedProfile(const kernel::Profile& p, double s) {
    kernel::Profile q = p;
    const Vec3 v = s * p.plane.normal;
    q.plane = shifted(p.plane, s);
    auto move = [&](kernel::Loop3& l) {
        for (auto& g : l.segments) {
            g.p1 += v, g.p2 += v, g.center += v, g.start += v, g.end += v;
            for (auto& pole : g.poles) pole += v;
        }
    };
    move(q.outer);
    for (auto& h : q.holes) move(h);
    return q;
}

}

EvalPtr RegenEngine::evalSprocket(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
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
    const Vec3 u = a.unitOrthogonal();
    const double rFace = si.radius;
    auto len = [&](const char* key) -> std::optional<double> {
        return c.field(d[key].get<std::string>(), expr::LENGTH, std::string("/") + key);
    };
    auto integer = [&](const char* key, int def) -> std::optional<int> {
        if (!d.contains(key)) return def;
        const auto v = c.field(d[key].get<std::string>(), expr::DIMLESS, std::string("/") + key);
        if (!v) return std::nullopt;
        if (std::abs(*v - std::round(*v)) > DRIVE_TEETH_INT_TOL || std::abs(*v) > 1e6 || std::round(*v) < 1) {
            c.badValue(key, *v, std::string("/") + key);
            return std::nullopt;
        }
        return int(std::lround(*v));
    };
    const auto z = integer("teeth", 0);
    if (!z) return finish(c, input);
    const auto t = len("pitch");
    if (!t) return finish(c, input);
    const std::string kind = d.value("chainKind", std::string("roller"));
    const bool roller = kind == "roller";
    auto need = [&](const char* key) -> std::optional<double> {
        if (!d.contains(key)) {
            c.badValue(key, 0, "/face");
            return std::nullopt;
        }
        return len(key);
    };
    std::optional<double> d1 = 0.0, b3 = 0.0;
    if (kind != "toothed") {
        d1 = need("rollerDiameter");
        if (!d1) return finish(c, input);
        b3 = need("innerWidth");
        if (!b3) return finish(c, input);
    }
    for (const char* key : {"profile", "rows", "rowPitch", "crown", "jump"})
        if (!roller && d.contains(key)) {
            c.badValue(key, 0, std::string("/") + key);
            return finish(c, input);
        }
    const auto rows = integer("rows", 1);
    if (!rows) return finish(c, input);
    double h = 0, A = 0;
    if (d.contains("plateHeight")) {
        const auto v = len("plateHeight");
        if (!v) return finish(c, input);
        h = *v;
    }
    if (*rows > 1) {
        if (!d.contains("rowPitch")) {
            c.badValue("rowPitch", 0, "/rowPitch");
            return finish(c, input);
        }
        const auto v = len("rowPitch");
        if (!v) return finish(c, input);
        if (!(*v > 0)) {
            c.badValue("rowPitch", *v, "/rowPitch");
            return finish(c, input);
        }
        A = *v;
    }
    const drive::Chain chain{*t, *d1, *b3, h, A, *rows};
    const auto profile = d.value("profile", std::string("shifted")) == "plain" ? drive::SprocketProfile::Plain : drive::SprocketProfile::Shifted;
    struct Rim {
        double dd = 0, De = 0, Di = 0, Lx = 0, Dc = 0, r = 0, r1 = 0, r2 = 0, b = 0, r3 = 0, h3 = 0, groove = 0, grooveDepth = 0;
    } rim;
    std::function<Result<drive::Loop>(double)> outlineOf;
    auto driveError = [&](const Error& e, const std::map<std::string, std::string>& fields) {
        if (e.code == "DRIVE_TEETH") {
            c.badValue("teeth", double(*z), "/teeth");
            return;
        }
        const std::string* np = e.stringParam("name");
        const std::string n = np ? *np : std::string("t");
        const auto it = fields.find(n);
        const std::string key = it == fields.end() ? "pitch" : it->second;
        c.badValue(key, e.numberParam("actual").value_or(0), "/" + key);
    };
    if (kind == "toothed") {
        const auto u = need("linkFace");
        if (!u) return finish(c, input);
        const auto h1 = need("linkTooth");
        if (!h1) return finish(c, input);
        const auto bw = need("chainWidth");
        if (!bw) return finish(c, input);
        const auto sp = need("plateThickness");
        if (!sp) return finish(c, input);
        const drive::ToothedChain tc{*t, *u, *h1, *bw, *sp, d.value("engagement", std::string("one")) == "two" ? 2 : 1};
        auto tg = drive::toothedSprocketGeometry(tc, *z);
        if (!tg) {
            driveError(tg.error(), {{"u", "linkFace"}, {"h1", "linkTooth"}, {"b", "chainWidth"}, {"s", "plateThickness"}});
            return finish(c, input);
        }
        rim.dd = tg->dd, rim.De = tg->De, rim.Di = tg->Di, rim.Lx = tg->Di, rim.r1 = tg->r1;
        rim.b = tc.type == 1 ? tg->b3 : tg->b4;
        rim.Dc = tg->De;
        rim.groove = tg->s1, rim.grooveDepth = tg->h3;
        h = rim.Dc;
        outlineOf = [tc, n = *z](double ph) { return drive::toothedSprocketOutline(tc, n, ph); };
    } else if (kind == "plate") {
        const std::string use = d.value("use", std::string("traction"));
        const drive::PlateChain pc{*t, *d1, use == "load" ? drive::PlateChainUse::Load : use == "drive" ? drive::PlateChainUse::Drive : drive::PlateChainUse::Traction,
                                   *b3, h};
        double e = -1;
        if (d.contains("shift")) {
            const auto v = len("shift");
            if (!v) return finish(c, input);
            e = *v;
        }
        const bool twice = d.value("doublePitch", false);
        auto pg = drive::plateSprocketGeometry(pc, *z, e, twice);
        if (!pg) {
            if (pg.error().code == "DRIVE_LAMBDA") c.badValue("doublePitch", pg.error().numberParam("actual").value_or(0), "/doublePitch");
            else driveError(pg.error(), {{"d", "rollerDiameter"}, {"e", "shift"}});
            return finish(c, input);
        }
        rim.dd = pg->dd, rim.De = pg->De, rim.Di = pg->Di, rim.Lx = pg->Lx, rim.Dc = pg->Dc, rim.r = pg->r, rim.r1 = pg->r1, rim.b = pg->bf;
        outlineOf = [pc, n = *z, e, twice](double ph) { return drive::plateSprocketOutline(pc, n, e, twice, ph); };
    }
    auto geo = roller ? drive::sprocketGeometry(chain, *z, profile) : Result<drive::SprocketGeometry>(drive::SprocketGeometry{});
    if (!geo) {
        const Error& e = geo.error();
        if (e.code == "DRIVE_TEETH") c.badValue("teeth", double(*z), "/teeth");
        else if (e.code == "DRIVE_LAMBDA") c.badValue("rollerDiameter", *d1, "/rollerDiameter");
        else {
            const std::string* np = e.stringParam("name");
            const std::string n = np ? *np : std::string("t");
            const std::string key = n == "d" ? "rollerDiameter" : n == "b3" ? "innerWidth" : n == "rows" ? "rows" : "pitch";
            c.badValue(key, key == "rollerDiameter" ? *d1 : key == "innerWidth" ? *b3 : key == "rows" ? double(*rows) : *t, "/" + key);
        }
        return finish(c, input);
    }
    if (roller) {
        rim.dd = geo->dd, rim.De = geo->De, rim.Di = geo->Di, rim.Lx = geo->Lx, rim.Dc = geo->Dc, rim.r = geo->r, rim.r1 = geo->r1, rim.r2 = geo->r2;
        rim.b = geo->b, rim.r3 = geo->r3, rim.h3 = geo->h3;
        outlineOf = [chain, n = *z, profile](double ph) { return drive::sprocketOutline(chain, n, profile, ph); };
    }
    double b = rim.b, r3 = rim.r3, h3 = rim.h3;
    if (d.contains("crown")) {
        const Json& cr = d["crown"];
        for (const auto& [key, out] : {std::pair<const char*, double*>{"width", &b}, {"radius", &r3}, {"chamfer", &h3}}) {
            if (!cr.contains(key)) continue;
            const auto v = c.field(cr[key].get<std::string>(), expr::LENGTH, std::string("/crown/") + key);
            if (!v) return finish(c, input);
            if (!(*v > 0)) {
                c.badValue(std::string("crown.") + key, *v, std::string("/crown/") + key);
                return finish(c, input);
            }
            *out = *v;
        }
    }
    const double B = (*rows - 1) * A + b;
    const bool add = d.value("operation", std::string("cut")) == "add";
    const double D = 2 * rFace;
    if (add) {
        if (D > rim.Di + DRIVE_DIAMETER_TOL) {
            c.error(Error("REGEN_GEAR_ROOT_DIAMETER").with("actual", D).with("expected", rim.Di), "/face");
            return finish(c, input);
        }
    } else if (D < rim.De - DRIVE_DIAMETER_TOL) {
        c.error(Error("REGEN_GEAR_DIAMETER").with("actual", D).with("expected", rim.De), "/face");
        return finish(c, input);
    } else if (D > rim.De + DRIVE_DIAMETER_TOL) {
        c.warning(Error("REGEN_GEAR_DIAMETER_TRIMMED").with("actual", D).with("expected", rim.De));
    }
    const auto range = kernel::axialRange(k_, sh, fe.face, si.point, a);
    if (!range) {
        c.error(refGeometry("face", "face not cylindrical"), "/face");
        return finish(c, input);
    }
    const double faceLen = range->second - range->first;
    double W = faceLen;
    if (d.contains("width")) {
        const auto v = len("width");
        if (!v) return finish(c, input);
        if (*v <= 0 || *v > faceLen + DRIVE_WIDTH_TOL) {
            c.badValue("width", *v, "/width");
            return finish(c, input);
        }
        W = std::min(*v, faceLen);
    }
    const bool sheetPart = sheetIntact(*input) && input->bodies.at(fe.body).id == input->sheet->body;
    if (B > W + DRIVE_WIDTH_TOL && !sheetPart) {
        c.badValue("width", W, d.contains("width") ? "/width" : "/face");
        return finish(c, input);
    }
    const bool gaps = !sheetPart && (*rows > 1 || W - B > DRIVE_WIDTH_TOL);
    if (gaps && !add && !(h > 0)) {
        c.badValue("plateHeight", h, d.contains("plateHeight") ? "/plateHeight" : "/face");
        return finish(c, input);
    }
    const bool rev = d.contains("reverse") && d["reverse"].get<bool>();
    const Vec3 dir = rev ? Vec3(-a) : a;
    Plane pl;
    pl.origin = si.point + (rev ? range->second : range->first) * a;
    pl.normal = dir;
    pl.x = u;
    pl.y = dir.cross(u);
    double phase = 0;
    if (d.contains("phase")) {
        const auto v = c.field(d["phase"].get<std::string>(), expr::ANGLE, "/phase");
        if (!v) return finish(c, input);
        phase = *v;
    }
    bool sector = false;
    double s0 = 0, sa = 0;
    if (d.contains("sector")) {
        const auto v0 = c.field(d["sector"]["start"].get<std::string>(), expr::ANGLE, "/sector/start");
        if (!v0) return finish(c, input);
        const auto v1 = c.field(d["sector"]["angle"].get<std::string>(), expr::ANGLE, "/sector/angle");
        if (!v1) return finish(c, input);
        if (!(*v1 > 0) || *v1 >= 2 * PI - DRIVE_ANGLE_TOL) {
            c.badValue("sector", *v1, "/sector");
            return finish(c, input);
        }
        sector = true, s0 = *v0, sa = *v1;
    }
    auto outline = outlineOf(phase);
    if (!outline) {
        c.error(outline.error(), "/teeth");
        return finish(c, input);
    }
    const double crownStart = (W - B) / 2;
    const double aux = std::max(rim.De / 2, rFace) + *t;
    auto record = [&] {
        SprocketEntry g;
        g.feature = f.id();
        g.chain = d.value("chain", std::string());
        g.kind = kind;
        g.plain = roller && profile == drive::SprocketProfile::Plain;
        g.teeth = *z, g.rows = *rows;
        g.pitch = *t, g.roller = *d1, g.innerWidth = *b3, g.rowPitch = A, g.plate = h;
        g.dd = rim.dd, g.De = rim.De, g.Di = rim.Di, g.Lx = rim.Lx, g.Dc = h > 0 ? rim.Dc : 0;
        g.r = rim.r, g.r1 = rim.r1, g.r2 = rim.r2, g.toothWidth = b, g.crownWidth = B, g.r3 = r3, g.h3 = h3;
        g.origin = pl.origin + (crownStart + B / 2) * dir;
        g.dir = dir, g.ref = u, g.phase = phase;
        if (!sector && !sheetPart) {
            const kernel::Profile ring = ringProfile(pl, circleLoop(pl, rim.De / 2, "w1"), circleLoop(pl, rim.Di / 2 - DRIVE_FILL_DEPTH * *t, "w2"));
            for (int k = 0; k < *rows && rim.Di / 2 > DRIVE_FILL_DEPTH * *t; ++k) {
                kernel::Extent ext;
                ext.kind = kernel::Extent::Kind::Blind;
                ext.depth = b;
                auto r = kernel::build(k_).extrude(shiftedProfile(ring, crownStart + k * A), ext, false);
                if (!r) break;
                if (g.fill.null()) {
                    g.fill = r->shape;
                    continue;
                }
                auto u2 = kernel::booleans(k_).boolean(kernel::BoolKind::Union, g.fill, r->shape, c.cancel);
                if (u2) g.fill = u2->shape;
            }
        }
        st->sprockets.push_back(std::move(g));
    };
    if (sheetPart) {
        if (*rows > 1) {
            c.badValue("rows", double(*rows), "/rows");
            return finish(c, input);
        }
        sheet::Model sm = *input->sheet->model;
        const std::string owner = fe.base.substr(0, fe.base.find('.'));
        const auto wall = sheet::wallOfRim(sm, a, kernel::geometry(k_).closestPointOnFace(sh, fe.face, kernel::measure(k_).faceCentroid(sh, fe.face)));
        if (!wall) {
            c.error(Error("SHEET_GEAR_PLANE").with("id", owner).with("name", fe.full).with("ids", std::vector<std::string>{fe.full}), "/face");
            return finish(c, input);
        }
        const Transform3 toFlat = sheet::fold(sm, *wall).inverse();
        const auto label = [&](const std::string& id) { return f.id() + ".side(" + id + ")"; };
        const kernel::Profile toolP = ringProfile(pl, circleLoop(pl, aux, "w1"), toKernelLoop(*outline, pl, "v"));
        auto toolRegion = sheet::regionFromProfile(toolP, toFlat, label);
        if (!toolRegion) {
            c.error(Error("SHEET_PROFILE_INVALID").with("detail", std::string("ellipse")), "/face");
            return finish(c, input);
        }
        if (add) {
            const kernel::Profile ringP = ringProfile(pl, circleLoop(pl, rim.De / 2, "w1"), circleLoop(pl, rFace - DRIVE_ADD_OVERLAP * *t, "w2"));
            auto ringRegion = sheet::regionFromProfile(ringP, toFlat, label);
            if (!ringRegion) {
                c.error(Error("SHEET_PROFILE_INVALID").with("detail", std::string("ellipse")), "/face");
                return finish(c, input);
            }
            sm.pieces[size_t(*wall)].ops.push_back({sheet::PieceOp::Kind::Add, std::move(*ringRegion), {std::move(*toolRegion)}});
        } else {
            sheet::addCut(sm, std::move(*toolRegion), f.id(), *wall);
        }
        record();
        return sheetRebuild(c, input, st, cancelledOut, std::move(sm));
    }
    double lo = 1e300, hi = -1e300;
    {
        const BBox3 bb = kernel::measure(k_).bbox(sh);
        for (int i = 0; i < 8; ++i) {
            const double s = (bb.corner(static_cast<BBox3::CornerType>(i)) - si.point).dot(a);
            lo = std::min(lo, s), hi = std::max(hi, s);
        }
    }
    const double regionLo = rev ? range->second - W : range->first, regionHi = rev ? range->second : range->first + W;
    const bool freeStart = rev ? regionHi >= hi - DRIVE_WIDTH_TOL : regionLo <= lo + DRIVE_WIDTH_TOL;
    const bool freeEnd = rev ? regionLo <= lo + DRIVE_WIDTH_TOL : regionHi >= hi - DRIVE_WIDTH_TOL;
    const double ext0 = freeStart ? *t : 0.0, ext1 = freeEnd ? *t : 0.0;
    ToolBuild total;
    auto piece = [&](const kernel::Profile& p, double from, double depth) -> bool {
        if (!(depth > DRIVE_WIDTH_TOL)) return true;
        const kernel::Profile q = shiftedProfile(p, from);
        kernel::Extent ext;
        ext.kind = kernel::Extent::Kind::Blind;
        ext.depth = depth;
        auto r = kernel::build(k_).extrude(q, ext, false);
        if (!r) {
            c.kernelError(r.error());
            return false;
        }
        return uniteInto(c, total, generatedTool(c, *r));
    };
    const kernel::Profile valleys = ringProfile(pl, circleLoop(pl, aux, "w1"), toKernelLoop(*outline, pl, "v"));
    std::vector<std::pair<double, double>> crowns;
    for (int k = 0; k < *rows; ++k) crowns.push_back({crownStart + k * A, crownStart + k * A + b});
    if (add) {
        const kernel::Profile ringP = ringProfile(pl, circleLoop(pl, rim.De / 2, "w1"), circleLoop(pl, rFace - DRIVE_ADD_OVERLAP * *t, "w2"));
        ToolBuild teeth;
        for (const auto& [c0, c1] : crowns) {
            ToolBuild ring;
            total = ToolBuild{};
            if (!piece(ringP, c0, c1 - c0)) return fail(c, input, cancelledOut);
            ring = total;
            total = ToolBuild{};
            if (!piece(valleys, c0 - *t, c1 - c0 + 2 * *t)) return fail(c, input, cancelledOut);
            auto tr = kernel::booleans(k_).boolean(kernel::BoolKind::Subtract, ring.shape, total.shape, c.cancel);
            if (!tr) {
                c.kernelError(tr.error());
                return fail(c, input, cancelledOut);
            }
            c.kernelWarnings(tr->warnings);
            ToolBuild one;
            std::vector<Error> nw;
            one.bases = naming::assignBases(naming::OpKind::Boolean, f.id(), *tr, {inputOf(ring.bases), inputOf(total.bases)}, &nw);
            for (auto& w : nw) c.warning(w);
            one.shape = tr->shape;
            one.ok = true;
            if (!uniteInto(c, teeth, one)) return fail(c, input, cancelledOut);
        }
        total = teeth;
    } else {
        for (size_t k = 0; k < crowns.size(); ++k) {
            const double from = crowns[k].first - (k == 0 && crowns[k].first < DRIVE_WIDTH_TOL ? ext0 : 0.0);
            const double to = crowns[k].second + (k + 1 == crowns.size() && W - crowns[k].second < DRIVE_WIDTH_TOL ? ext1 : 0.0);
            if (!piece(valleys, from, to - from)) return fail(c, input, cancelledOut);
        }
        if (rim.groove > 0) {
            const kernel::Profile gr = ringProfile(pl, circleLoop(pl, aux, "w1"), circleLoop(pl, rim.De / 2 - rim.grooveDepth, "w2"));
            if (!piece(gr, crownStart + B / 2 - rim.groove / 2, rim.groove)) return fail(c, input, cancelledOut);
        }
        if (gaps) {
            const kernel::Profile beside = ringProfile(pl, circleLoop(pl, aux, "w1"), circleLoop(pl, rim.Dc / 2, "w2"));
            double at = -ext0;
            for (const auto& [c0, c1] : crowns) {
                if (!piece(beside, at, c0 - at)) return fail(c, input, cancelledOut);
                at = c1;
            }
            if (!piece(beside, at, W + ext1 - at)) return fail(c, input, cancelledOut);
        }
    }
    if (d.contains("jump") && !add) {
        const Json& j = d["jump"];
        std::set<int> teethSet;
        if (j.contains("teeth"))
            for (const auto& n : j["teeth"]) teethSet.insert(n.get<int>());
        if (j.contains("every")) {
            const auto ev = c.field(j["every"].get<std::string>(), expr::DIMLESS, "/jump/every");
            if (!ev) return finish(c, input);
            if (std::abs(*ev - std::round(*ev)) > DRIVE_TEETH_INT_TOL || std::round(*ev) < 1) {
                c.badValue("jump.every", *ev, "/jump/every");
                return finish(c, input);
            }
            for (int n = 1; n <= *z; n += int(std::lround(*ev))) teethSet.insert(n);
        }
        double lower = DRIVE_JUMP_LOWER * *t, bevel = DRIVE_JUMP_BEVEL * *t;
        for (const auto& [key, out] : {std::pair<const char*, double*>{"lower", &lower}, {"bevel", &bevel}}) {
            if (!j.contains(key)) continue;
            const auto v = c.field(j[key].get<std::string>(), expr::LENGTH, std::string("/jump/") + key);
            if (!v) return finish(c, input);
            if (*v < 0) {
                c.badValue(std::string("jump.") + key, *v, std::string("/jump/") + key);
                return finish(c, input);
            }
            *out = *v;
        }
        const bool stop = j.value("stop", false);
        const double tau = 2 * PI / *z;
        for (int n : teethSet) {
            if (n > *z) {
                c.badValue("jump.teeth", double(n), "/jump/teeth");
                return finish(c, input);
            }
            const double mid = phase + (n - 0.5) * tau;
            for (const auto& [c0, c1] : crowns) {
                if (lower > 0) {
                    const drive::Loop lw = annulusSector(rim.De / 2 - lower, aux, mid - tau / 2, mid + tau / 2);
                    const double to = stop ? (c0 + c1) / 2 : c1;
                    if (!piece(loopProfile(pl, lw, "j"), c0 - (c0 < DRIVE_WIDTH_TOL ? ext0 : 0.0), to - c0 + (c0 < DRIVE_WIDTH_TOL ? ext0 : 0.0)))
                        return fail(c, input, cancelledOut);
                }
                if (bevel > 0) {
                    const drive::Loop bv = annulusSector(rim.De / 2 - lower - bevel, aux, mid - tau / 2, mid + tau / 2);
                    if (!piece(loopProfile(pl, bv, "k"), c0 - (c0 < DRIVE_WIDTH_TOL ? ext0 : 0.0), bevel + (c0 < DRIVE_WIDTH_TOL ? ext0 : 0.0)))
                        return fail(c, input, cancelledOut);
                }
            }
        }
    }
    if (sector) {
        kernel::Extent ext;
        ext.kind = kernel::Extent::Kind::Blind;
        ext.depth = W + 2 * *t;
        auto wedge = kernel::build(k_).extrude(shiftedProfile(loopProfile(pl, annulusSector(rim.Di / 4, aux + *t, s0, s0 + sa), "s"), -*t), ext, false);
        if (!wedge) {
            c.kernelError(wedge.error());
            return fail(c, input, cancelledOut);
        }
        const ToolBuild wt = generatedTool(c, *wedge);
        auto ir = kernel::booleans(k_).boolean(kernel::BoolKind::Intersect, total.shape, wt.shape, c.cancel);
        if (!ir) {
            c.kernelError(ir.error());
            return fail(c, input, cancelledOut);
        }
        c.kernelWarnings(ir->warnings);
        std::vector<Error> nw;
        total.bases = naming::assignBases(naming::OpKind::Boolean, f.id(), *ir, {inputOf(total.bases), inputOf(wt.bases)}, &nw);
        for (auto& w : nw) c.warning(w);
        total.shape = ir->shape;
    }
    return commitTool(c, input, st, add ? "add" : "cut", total, cancelledOut, {{}, record});
}

}
