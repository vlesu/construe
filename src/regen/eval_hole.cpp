// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"
#include "sketch/hole_points.h"
#include "regen/hole_tables.h"
#include "regen/thread_tolerance.h"

#include "base_util/number_format.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "regen/regen.h"

#include <cctype>

#include <cmath>

namespace construe::regen {

using namespace detail;

namespace {
std::optional<double> threadRunout(detail::Ctx& c, const Json& d, double L) {
    if (!d.contains("runout")) return 0.0;
    const auto v = c.field(d["runout"].get<std::string>(), expr::LENGTH, "/runout");
    if (!v) return std::nullopt;
    if (*v <= 0 || *v > L + THREAD_LENGTH_TOL) {
        c.badValue("runout", *v, "/runout");
        return std::nullopt;
    }
    return *v;
}
}

EvalPtr RegenEngine::evalThread(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& ) {
    [[maybe_unused]] const doc::Feature& f = c.f;
    const Json& d = f.pattern()->def();
    if (d.value("taper", false)) {
        if (d.contains("tolerance")) {
            c.error(Error("REGEN_THREAD_TOLERANCE").with("name", d["tolerance"].is_string() ? d["tolerance"].get<std::string>() : std::string())
                        .with("detail", std::string("not metric")),
                    "/tolerance");
            return finish(c, input);
        }
        return evalTaperThread(c, input, st);
    }
    const auto cf = cylinderFaceRef(c, *input, d["face"].get<std::string>(), "/face");
    if (!cf) return finish(c, input);
    const auto& fe = *cf->face;
    const kernel::Shape& sh = *cf->shape;
    const kernel::SurfaceInfo& si = cf->surface;
    double nd = 0, P = 0;
    std::optional<double> D1;
    bool taper = false;
    std::string designation;
    if (d.contains("diameter")) {
        const auto dv = c.field(d["diameter"].get<std::string>(), expr::LENGTH, "/diameter");
        if (!dv) return finish(c, input);
        if (*dv <= 0) {
            c.badValue("diameter", *dv, "/diameter");
            return finish(c, input);
        }
        nd = *dv;
        if (d.contains("system")) {
            const auto row = threadSystemRow(d["system"].get<std::string>(), nd);
            if (!row) {
                c.error(Error("REGEN_THREAD_DESIGNATION"), "/diameter");
                return finish(c, input);
            }
            nd = (*row)["d"].get<double>();
            P = (*row)["pitch"].get<double>();
            D1 = threadRowD1(*row);
            designation = (*row)["designation"].get<std::string>();
        } else if (d.contains("pitch")) {
            const auto pv = c.field(d["pitch"].get<std::string>(), expr::LENGTH, "/pitch");
            if (!pv) return finish(c, input);
            if (*pv <= 0) {
                c.badValue("pitch", *pv, "/pitch");
                return finish(c, input);
            }
            P = *pv;
        } else {
            const auto coarse = threadCoarsePitch(nd);
            if (!coarse) {
                c.error(Error("REGEN_THREAD_DESIGNATION"), "/diameter");
                return finish(c, input);
            }
            P = *coarse;
        }
        const bool inchDocument = c.units.length == expr::LengthUnit::in || c.units.length == expr::LengthUnit::ft;
        if (!d.contains("system")) designation = threadDesignation(nd, P, inchDocument);
    } else {
        const auto spec = threadSpec(d["designation"].get<std::string>());
        if (!spec) {
            c.error(Error("REGEN_THREAD_DESIGNATION"), "/designation");
            return finish(c, input);
        }
        nd = (*spec)["d"].get<double>();
        P = (*spec)["pitch"].get<double>();
        D1 = threadRowD1(*spec);
        taper = threadRowTaper(*spec);
        designation = d["designation"];
    }
    const std::string sizePath = d.contains("diameter") ? "/diameter" : "/designation";
    double height = 0;
    if (d.contains("height")) {
        const auto hv = c.field(d["height"].get<std::string>(), expr::LENGTH, "/height");
        if (!hv) return finish(c, input);
        if (*hv <= 0 || *hv > P) {
            c.badValue("height", *hv, "/height");
            return finish(c, input);
        }
        height = *hv;
    }
    const Vec3 a = cf->axis;
    const double r = si.radius;
    const bool internal = cf->internal;
    const double D = 2 * r;
    if (internal && threadExternalOnly(designation)) {
        c.error(Error("REGEN_THREAD_EXTERNAL_ONLY").with("designation", designation), sizePath);
        return finish(c, input);
    }
    if (threadDiameterFit(nd, P, D, internal, D1, taper) == ThreadDiameterFit::None) {
        c.error(Error("REGEN_THREAD_DIAMETER").with("actual", D).with("expected", nd), sizePath);
        return finish(c, input);
    }
    const auto range = kernel::axialRange(k_, sh, fe.face, si.point, a);
    if (!range) {
        c.error(refGeometry("face", "face not cylindrical"), "/face");
        return finish(c, input);
    }
    const double t0 = range->first, t1 = range->second;
    double L = t1 - t0;
    if (d.contains("length")) {
        const auto v = c.field(d["length"].get<std::string>(), expr::LENGTH, "/length");
        if (!v) return finish(c, input);
        if (*v <= 0 || *v > L + THREAD_LENGTH_TOL) {
            c.badValue("length", *v, "/length");
            return finish(c, input);
        }
        L = *v;
    }
    if (d.contains("tolerance")) {
        const std::string tol = d["tolerance"].is_string() ? d["tolerance"].get<std::string>() : std::string();
        const bool metric = (d.contains("diameter") && !d.contains("system")) || (designation.size() > 1 && designation[0] == 'M' && std::isdigit(static_cast<unsigned char>(designation[1])));
        if (const auto problem = threadToleranceProblem(designation, metric, tol, internal)) {
            c.error(Error("REGEN_THREAD_TOLERANCE").with("name", tol).with("detail", *problem), "/tolerance");
            return finish(c, input);
        }
        designation += "-" + tol;
    }
    const bool rev = d.contains("reverse") && d["reverse"].get<bool>();
    const Point3 origin = si.point + (rev ? t0 : t1) * a;
    if (!threadRunout(c, d, L)) return finish(c, input);
    st->threads.push_back({f.id(), designation, internal, origin, rev ? a : Vec3(-a), r, nd, P, L, height});
    st->threads.back().left = d.value("hand", std::string()) == "left";
    return finish(c, st);
}

EvalPtr RegenEngine::evalTaperThread(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st) {
    const doc::Feature& f = c.f;
    const Json& d = f.pattern()->def();
    const auto fr = resolveOne(c, *input, d["face"].get<std::string>(), naming::EntityKind::Face, "/face");
    if (!fr) return finish(c, input);
    const auto& fe = input->names.faces.at(fr->index);
    const kernel::Shape& sh = input->bodies.at(fe.body).shape;
    const kernel::SurfaceInfo si = kernel::geometry(c.k).faceSurface(sh, fe.face);
    if (si.kind != kernel::SurfaceInfo::Kind::Cone) {
        c.error(refGeometry("face", "face not conical"), "/face");
        return finish(c, input);
    }
    const auto spec = threadSpec(d["designation"].get<std::string>());
    if (!spec || !threadRowTaper(*spec)) {
        c.error(Error("REGEN_THREAD_DESIGNATION"), "/designation");
        return finish(c, input);
    }
    const double nd = (*spec)["d"].get<double>(), P = (*spec)["pitch"].get<double>();
    const double tanA = std::tan(si.halfAngle);
    if (std::abs(2 * tanA - threadRowTaperValue(*spec)) > THREAD_TAPER_TOL) {
        c.error(refGeometry("face", "cone taper does not match thread"), "/face");
        return finish(c, input);
    }
    const Vec3 a = si.dir.normalized();
    const bool internal = !si.convex;
    const auto range = kernel::axialRange(c.k, sh, fe.face, si.point, a);
    if (!range || !(range->first > 0)) {
        c.error(refGeometry("face", "face not conical"), "/face");
        return finish(c, input);
    }
    const double t0 = range->first, t1 = range->second;
    const double Dmin = 2 * t0 * tanA, Dmax = 2 * t1 * tanA;
    const ThreadDiameterFit fit = threadTaperFit(nd, P, Dmin, Dmax, internal, threadRowD1(*spec));
    if (fit == ThreadDiameterFit::None) {
        c.error(Error("REGEN_THREAD_DIAMETER").with("actual", Dmax).with("expected", nd), "/designation");
        return finish(c, input);
    }
    if (const auto tol = threadRowGaugeTol(*spec), l2 = threadRowGaugeLength(*spec), l1 = threadRowWorkLength(*spec);
        tol && l2 && l1 && t1 - t0 >= *l1 - THREAD_LENGTH_TOL) {
        const auto D1 = threadRowD1(*spec);
        const double dPlane = fit == ThreadDiameterFit::TapDrill && D1 ? *D1 : nd;
        const double tb = dPlane / (2 * tanA), tNom = internal ? t1 : t0 + *l2;
        if (const double off = std::abs(tb - tNom); off > *tol + THREAD_LENGTH_TOL)
            c.warning(Error("REGEN_THREAD_GAUGE_PLANE").with("actual", off).with("expected", *tol), "/face");
    }
    double L = t1 - t0;
    if (d.contains("length")) {
        const auto v = c.field(d["length"].get<std::string>(), expr::LENGTH, "/length");
        if (!v) return finish(c, input);
        if (*v <= 0 || *v > L + THREAD_LENGTH_TOL) {
            c.badValue("length", *v, "/length");
            return finish(c, input);
        }
        L = *v;
    }
    const bool rev = d.contains("reverse") && d["reverse"].get<bool>();
    const double ts = rev ? t0 : t1;
    ThreadEntry te{f.id(), d["designation"].get<std::string>(), internal, si.point + ts * a, rev ? a : Vec3(-a), ts * tanA, nd, P, L, 0};
    te.taper = rev ? 2 * tanA : -2 * tanA;
    te.left = d.value("hand", std::string()) == "left";
    if (!threadRunout(c, d, L)) return finish(c, input);
    st->threads.push_back(std::move(te));
    return finish(c, st);
}

EvalPtr RegenEngine::evalHole(detail::Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    [[maybe_unused]] const doc::Feature& f = c.f;
    [[maybe_unused]] const Cancel* cancel = c.cancel;
    const Json& d = f.pattern()->def();
    const std::string skId = d["sketch"];
    const SketchEntry* se = detail::sketchOf(c, *input, skId);
    const auto skf = c.d.active().find(skId);
    if (!se || !skf || !skf->sketchData()) return finish(c, input);
    std::vector<std::pair<std::string, Point3>> points;
    {
        std::vector<Point2> taken;
        const auto* proj = d.value("projections", false) ? &se->projections : nullptr;
        for (const auto& [id, at] : sketch::holePointPositions(*skf->sketchData(), se->result.state.points, proj)) {
            bool dup = false;
            for (const auto& q : taken) dup = dup || (q - at).norm() < HOLE_POINT_MERGE_TOL;
            if (dup) continue;
            taken.push_back(at);
            points.push_back({id, se->frame.toWorld(at)});
        }
    }
    if (points.empty()) {
        c.error(Error("REGEN_HOLE_NO_POINTS").with("id", skId), "/sketch");
        return finish(c, input);
    }
    const bool rev = d.contains("reverse") && d["reverse"].get<bool>();
    const Vec3 dir = se->frame.normal.normalized() * (rev ? 1.0 : -1.0);
    const auto row = holeSize(d["size"].get<std::string>());
    if (!row) {
        std::vector<std::string> sizes;
        for (const auto& r : holeTables()["sizes"]) sizes.push_back(r["size"].get<std::string>());
        c.error(Error("REGEN_HOLE_SIZE").with("name", std::string("size")).with("allowed", sizes), "/size");
        return finish(c, input);
    }
    const std::string kind = d["kind"];
    std::string tolSuffix;
    if (d.contains("tolerance")) {
        const std::string tol = d["tolerance"].is_string() ? d["tolerance"].get<std::string>() : std::string();
        const auto problem = kind != "tapped" ? std::optional<std::string>("not tapped")
                                              : threadToleranceProblem(d["size"].get<std::string>(), true, tol, true);
        if (problem) {
            c.error(Error("REGEN_THREAD_TOLERANCE").with("name", tol).with("detail", *problem), "/tolerance");
            return finish(c, input);
        }
        tolSuffix = "-" + tol;
    }
    double dh = 0;
    if (kind == "tapped") {
        const Json& pitches = (*row)["pitches"];
        const Json* hit = nullptr;
        if (!d.contains("pitch")) hit = &pitches[0];
        else
            for (const auto& p : pitches)
                if (std::abs(p["pitch"].get<double>() - d["pitch"].get<double>()) < HOLE_PITCH_MATCH_TOL) hit = &p;
        if (!hit) {
            std::vector<std::string> allowed;
            for (const auto& p : pitches) allowed.push_back(canonicalNumber(p["pitch"].get<double>()));
            c.error(Error("REGEN_HOLE_SIZE").with("name", std::string("pitch")).with("allowed", allowed), "/pitch");
            return finish(c, input);
        }
        dh = (*hit)["drill"];
    } else {
        dh = (*row)["clearance"][d.value("fit", std::string("normal"))];
    }
    const double rh = dh / 2;
    double Rtop = rh, shoulder = 0;
    if (kind == "counterbore") Rtop = (*row)["counterbore"]["d"].get<double>() / 2, shoulder = (*row)["counterbore"]["t"];
    if (kind == "countersink") Rtop = (*row)["countersink"]["d"].get<double>() / 2, shoulder = Rtop - rh;
    if (input->sheet && !input->sheet->body.empty()) {
        SheetHoleForm form{kind, Rtop, shoulder, {}, 0, 0};
        if (kind == "tapped") {
            const Json& pitches = (*row)["pitches"];
            const double pitch = d.contains("pitch") ? d["pitch"].get<double>() : pitches[0]["pitch"].get<double>();
            const bool coarse = std::abs(pitch - pitches[0]["pitch"].get<double>()) < HOLE_PITCH_MATCH_TOL;
            form.designation = d["size"].get<std::string>() + (coarse ? std::string() : "x" + canonicalNumber(pitch));
            const auto spec = threadSpec(form.designation);
            form.d = spec ? (*spec)["d"].get<double>() : dh;
            form.pitch = spec ? (*spec)["pitch"].get<double>() : pitch;
            form.designation += tolSuffix;
        }
        return evalSheetHole(c, input, st, cancelledOut, points, dir, dh, form);
    }
    const std::string endType = d["end"]["type"];
    const bool through = endType == "throughAll";
    const bool upTo = endType == "upTo" || endType == "upToNext";
    ExtentOptions opt;
    opt.minDepth = std::max(0.0, shoulder);
    if (!through && shoulder > 0 && d["end"].contains("depth")) {
        const auto q = expr::evaluateField(d["end"]["depth"].get<std::string>(), expr::LENGTH, c.vars.env(), c.units);
        if (q && q->value > 0 && q->value <= shoulder) {
            c.error(Error("REGEN_HOLE_TOO_SHALLOW").with("actual", q->value).with("min", shoulder), "/end/depth");
            return finish(c, input);
        }
    }
    std::vector<double> depths;
    if (upTo) {
        std::vector<Point3> at;
        for (const auto& pp : points) at.push_back(pp.second);
        const auto ds = holeUpToDepths(c, *input, *st, d["end"], at, dir, se->frame.normal.normalized());
        if (!ds) return finish(c, input);
        for (const double D : *ds)
            if (shoulder > 0 && D <= shoulder) {
                c.error(Error("REGEN_HOLE_TOO_SHALLOW").with("actual", D).with("min", shoulder), "/end");
                return finish(c, input);
            }
        depths = *ds;
    } else {
        const auto ext = resolveExtent(c, *st, endType, d["end"].value("depth", std::string()), opt);
        if (!ext) return finish(c, input);
        double depth = ext->depth;
        if (through)
            for (const auto& [id, P] : points) depth = std::max(depth, kernel::throughAllDepth(k_, ext->bounds, P, dir));
        depths.assign(points.size(), depth);
    }
    ToolBuild total;
    std::vector<std::vector<std::pair<double, double>>> rz;
    std::vector<ConnectionFrame> frames;
    const double tipH = rh / std::tan(59.0 * PI / 180);
    for (size_t pi = 0; pi < points.size(); ++pi) {
        const auto& [pid, P] = points[pi];
        const double depth = depths[pi];
        if (cancelled(c.cancel)) return cancelledResult(cancelledOut);
        Plane pl;
        pl.origin = P;
        pl.x = dir.unitOrthogonal();
        pl.y = dir;
        pl.normal = pl.x.cross(pl.y);
        std::vector<std::pair<Point2, std::string>> poly;
        poly.push_back({Point2(0, 0), "s6"});
        if (kind == "counterbore") {
            poly.push_back({Point2(Rtop, 0), "s3"});
            poly.push_back({Point2(Rtop, shoulder), "s4"});
            poly.push_back({Point2(rh, shoulder), "s1"});
        } else if (kind == "countersink") {
            poly.push_back({Point2(Rtop, 0), "s5"});
            poly.push_back({Point2(rh, shoulder), "s1"});
        } else {
            poly.push_back({Point2(rh, 0), "s1"});
        }
        poly.push_back({Point2(rh, depth), "s2"});
        poly.push_back({Point2(0, depth + (through || upTo ? 0.0 : tipH)), "s7"});
        rz.emplace_back();
        for (const auto& v : poly) rz.back().emplace_back(v.first.x(), v.first.y());
        frames.push_back({P, pl.x, dir.cross(pl.x), dir});
        kernel::Profile prof;
        prof.plane = pl;
        for (size_t i = 0; i < poly.size(); ++i) {
            kernel::Segment3 s;
            s.id = poly[i].second;
            s.kind = kernel::Segment3::Kind::Line;
            s.p1 = pl.toWorld(poly[i].first);
            s.p2 = pl.toWorld(poly[(i + 1) % poly.size()].first);
            prof.outer.segments.push_back(s);
        }
        auto r = kernel::build(k_).revolve(prof, kernel::Axis{P, dir}, kernel::RevolveExtent{kernel::RevolveExtent::Kind::Full, 0}, c.cancel);
        if (!r) {
            c.kernelError(r.error());
            return fail(c, input, cancelledOut);
        }
        ToolBuild piece = generatedTool(c, *r);
        suffixSides(piece.bases, f.id(), pid);
        if (!uniteInto(c, total, piece)) return fail(c, input, cancelledOut);
    }
    const bool partsMode = !st->assemblyParts.empty() && d.contains("cut") && d["cut"] == "parts";
    std::vector<std::string> sources, changedAll;
    auto apply = [&] { return partsMode ? applyPartsHoleOperation(c, *st, total, sources, changedAll) : applyOperation(c, *st, "cut", total); };
    auto onCommitted = [&] {
        if (partsMode) {
            auto movedFrame = [](const Motion3& W, const ConnectionFrame& f) {
                const Motion3 inv = inverse(W);
                ConnectionFrame r;
                r.O = inv.apply(f.O);
                r.X = inv.applyDir(f.X), r.Y = inv.applyDir(f.Y), r.Z = inv.applyDir(f.Z);
                return r;
            };
            Json cuts = Json::array();
            for (size_t k = 0; k < points.size(); ++k) {
                Json poly = Json::array();
                for (const auto& [r, z] : rz[k]) poly.push_back(Json::array({r, z}));
                Json cut = {{"output", points[k].first}, {"title", std::string("Отверстие")}, {"parts", sources}, {"changed", changedAll},
                                 {"diameter", dh}};
                if (kind == "tapped") {
                    const Json& pitches = (*row)["pitches"];
                    const double pitch = d.contains("pitch") ? d["pitch"].get<double>() : pitches[0]["pitch"].get<double>();
                    const auto spec = threadSpec(d["size"].get<std::string>());
                    cut["thread"] = {{"d", spec ? (*spec)["d"].get<double>() : dh}, {"pitch", pitch}, {"length", depths[k]}};
                }
                Json owned = Json::array();
                for (const auto& src : sources)
                    for (const auto& ap : input->assemblyParts)
                        if (ap.path == src && !doc::isLibraryRef(ap.file))
                            owned.push_back({{"source", src}, {"element", ap.element}, {"file", ap.file},
                                             {"frame", frameJson(movedFrame(ap.world, frames[k]))}});
                cut["owned"] = owned;
                cut["tool"] = {{"revolve", poly}};
                cuts.push_back(cut);
            }
            st->connections[f.id()] = {{"cuts", cuts}, {"parts", Json::array()}, {"cut", "parts"}};
        }
        if (kind == "tapped") {
            const Json& pitches = (*row)["pitches"];
            const double pitch = d.contains("pitch") ? d["pitch"].get<double>() : pitches[0]["pitch"].get<double>();
            const bool coarse = std::abs(pitch - pitches[0]["pitch"].get<double>()) < HOLE_PITCH_MATCH_TOL;
            const std::string des = d["size"].get<std::string>() + (coarse ? std::string() : "x" + canonicalNumber(pitch));
            const auto spec = threadSpec(des);
            const double td = spec ? (*spec)["d"].get<double>() : dh, tp = spec ? (*spec)["pitch"].get<double>() : pitch;
            const bool left = d.value("hand", std::string()) == "left";
            if (!st->assemblyParts.empty()) {
                for (auto& part : st->assemblyParts) {
                    Motion3 toLocal = inverse(part.world);
                    if (partsMode && std::find(sources.begin(), sources.end(), part.path) == sources.end())
                        for (const auto& src : st->assemblyParts)
                            if (src.element == part.element && src.file == part.file &&
                                std::find(sources.begin(), sources.end(), src.path) != sources.end()) {
                                toLocal = inverse(src.world);
                                break;
                            }
                    const Vec3 dl = toLocal.applyDir(dir);
                    std::vector<ThreadEntry> add;
                    for (const auto& [pid, P] : points) {
                        const Point3 pl = toLocal.apply(P);
                        double t0 = 1e300, t1 = -1e300;
                        const std::string wall = f.id() + ".side(s1/" + pid + ")";
                        for (const auto& fe : part.local->names.faces)
                            if (fe.full.rfind(wall, 0) == 0)
                                if (auto rg = kernel::axialRange(k_, part.local->bodies.at(fe.body).shape, fe.face, pl, dl))
                                    t0 = std::min(t0, rg->first), t1 = std::max(t1, rg->second);
                        if (!(t1 > t0)) continue;
                        add.push_back({.feature = f.id(), .designation = des + tolSuffix, .internal = true, .origin = pl + t0 * dl, .dir = dl,
                                       .radius = rh, .d = td, .pitch = tp, .length = t1 - t0, .left = left});
                    }
                    if (add.empty()) continue;
                    auto local = std::make_shared<PartState>(*part.local);
                    for (auto& t : add) local->threads.push_back(std::move(t));
                    part.local = local;
                }
                return;
            }
            rename(k_, *st);
            for (const auto& [pid, P] : points) {
                double t0 = 1e300, t1 = -1e300;
                const std::string wall = f.id() + ".side(s1/" + pid + ")";
                for (const auto& fe : st->names.faces)
                    if (fe.full.rfind(wall, 0) == 0)
                        if (auto rg = kernel::axialRange(k_, st->bodies.at(fe.body).shape, fe.face, P, dir))
                            t0 = std::min(t0, rg->first), t1 = std::max(t1, rg->second);
                if (!(t1 > t0)) continue;
                st->threads.push_back({.feature = f.id(), .designation = des + tolSuffix, .internal = true, .origin = P + t0 * dir, .dir = dir,
                                       .radius = rh, .d = td, .pitch = tp, .length = t1 - t0, .left = left});
            }
        }
    };
    return commitTool(c, input, st, "cut", total, cancelledOut, {apply, onCommitted});
}

}
