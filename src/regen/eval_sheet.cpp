// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/sheet_blank.h"
#include "sketch/hole_points.h"
#include "regen/eval_common.h"
#include "base_geom/tolerance.h"
#include "regen/flat_pattern.h"
#include "regen/hole_tables.h"

#include "regen/sheet_stock.h"
#include "sheet/bodies.h"
#include "sheet/features.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "sheet/sheet_fwd.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_exchange.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"
#include "regen/regen.h"

#include <algorithm>
#include <future>
#include <optional>

namespace construe::regen {

using namespace detail;

namespace {

constexpr expr::Dim NUMBER{0, 0};
constexpr double SHEET_ANGLE_ROUND_TOL = 1e-12;
constexpr double SHEET_AREA_REL_TOL = 1e-6;
constexpr double SHEET_SIDE_SIGN_TOL = 1e-9;

std::optional<double> optField(Ctx& c, const Json& obj, const char* key, expr::Expected dim, const std::string& sub, double fallback) {
    if (!obj.contains(key)) return fallback;
    return c.field(obj[key].get<std::string>(), dim, sub);
}

bool perforationOf(Ctx& c, const Json& pf, const sheet::Perforation& base, sheet::Perforation& out,
                   const std::string& at = "/perforation") {
    out = base;
    out.on = pf.value("enabled", true);
    const auto slot = optField(c, pf, "slot", expr::LENGTH, at + "/slot", base.slot);
    const auto bridge = optField(c, pf, "bridge", expr::LENGTH, at + "/bridge", base.bridge);
    if (!slot || !bridge) return false;
    if (pf.contains("slot") && *slot <= 0) c.badValue("perforation.slot", *slot, at + "/slot");
    if (pf.contains("bridge") && *bridge <= 0) c.badValue("perforation.bridge", *bridge, at + "/bridge");
    out.slot = *slot, out.bridge = *bridge;
    return !c.hasError();
}

bool bendSettingsOf(Ctx& c, const Json& d, sheet::Model& m, size_t from, const std::string& feature,
                    const sheet::Perforation& base) {
    if (!d.contains("bends") || !d["bends"].is_array()) return true;
    std::vector<size_t> zones;
    for (size_t i = from; i < m.pieces.size(); ++i)
        if (m.pieces[i].kind == sheet::Piece::Kind::Bend && m.pieces[i].feature == feature) zones.push_back(i);
    std::vector<bool> seen(zones.size(), false);
    const Json& rows = d["bends"];
    for (size_t k = 0; k < rows.size(); ++k) {
        const std::string at = "/bends/" + std::to_string(k);
        const Json& row = rows[k];
        const double v = row.contains("bend") && row["bend"].is_number() ? row["bend"].get<double>() : 0;
        const long long n = std::abs(v - std::round(v)) < 1e-9 ? (long long)std::llround(v) : 0;
        if (n < 1 || size_t(n) > zones.size() || seen[size_t(n - 1)]) {
            c.badValue("bends.bend", double(n), at + "/bend");
            return false;
        }
        seen[size_t(n - 1)] = true;
        if (!row.contains("perforation")) continue;
        sheet::Perforation own;
        if (!perforationOf(c, row["perforation"], base, own, at + "/perforation")) return false;
        m.pieces[zones[size_t(n - 1)]].perf = own;
    }
    return true;
}

bool blockLength(Ctx& c, const Json& j, const char* block, const char* key, double& v, bool zeroOk) {
    if (!j.contains(key)) return true;
    const std::string sub = std::string("/") + block + "/" + key;
    const auto x = c.field(j[key].get<std::string>(), expr::LENGTH, sub);
    if (!x) return false;
    if (zeroOk ? *x < 0 : *x <= 0) c.badValue(std::string(block) + "." + key, *x, sub);
    v = *x;
    return true;
}

bool bendReliefOf(Ctx& c, const Json& j, const sheet::BendRelief& base, sheet::BendRelief& out) {
    out = base;
    out.on = j.value("enabled", true);
    out.straight = j.value("straight", base.straight);
    out.bottom = j.value("bottom", base.bottom);
    out.edge = j.value("edge", base.edge);
    return blockLength(c, j, "relief", "width", out.width, false) && blockLength(c, j, "relief", "depth", out.depth, true) &&
           blockLength(c, j, "relief", "bottomRadius", out.bottomRadius, false) &&
           blockLength(c, j, "relief", "edgeRadius", out.edgeRadius, false) && !c.hasError();
}

bool edgeReliefOf(Ctx& c, const Json& j, const sheet::EdgeRelief& base, sheet::EdgeRelief& out) {
    out = base;
    out.on = j.value("enabled", true);
    out.overrun = j.value("overrun", base.overrun);
    out.inner = j.value("inner", base.inner);
    out.edge = j.value("edge", base.edge);
    return blockLength(c, j, "edgeRelief", "width", out.width, false) && blockLength(c, j, "edgeRelief", "gap", out.gap, true) &&
           blockLength(c, j, "edgeRelief", "innerRadius", out.innerRadius, false) &&
           blockLength(c, j, "edgeRelief", "edgeRadius", out.edgeRadius, false) && !c.hasError();
}

bool trimOf(Ctx& c, const Json& j, const sheet::NeighbourTrim& base, sheet::NeighbourTrim& out) {
    out = base;
    out.on = j.value("enabled", true);
    return blockLength(c, j, "neighbourTrim", "gap", out.gap, true) && !c.hasError();
}

sheet::Region circleRegion(const Point2& c, double r, const std::string& label) {
    sheet::Region rg;
    sheet::Seg s;
    s.kind = sheet::Seg::Kind::Circle;
    s.c = c;
    s.r = r;
    s.label = label;
    rg.outer.push_back(s);
    return rg;
}

Result<std::vector<sheet::SectionCut>> regionSection(const kernel::Kernel& k, const sheet::Model& m, const kernel::Shape& tool,
                                                     const kernel::Profile& prof, const Plane& frame,
                                                     const std::function<std::string(const std::string&)>& label,
                                                     const Cancel* cancel, const std::optional<Vec3>& dir) {
    Transform3 toSketch = Transform3::Identity();
    toSketch.linear().row(0) = frame.x.transpose();
    toSketch.linear().row(1) = frame.y.transpose();
    toSketch.linear().row(2) = frame.normal.transpose();
    toSketch.translation() = -(toSketch.linear() * frame.origin);
    const auto sk = sheet::regionFromProfile(prof, toSketch, label);
    if (!sk) return Error("SHEET_PROFILE_INVALID").with("detail", std::string("ellipse"));
    return sheet::sectionCuts(
        k, m, tool,
        [&](const Point3& P) {
            const Vec3 q = toSketch * P;
            return sheet::nearestLabel(*sk, Point2(q.x(), q.y()));
        },
        cancel, dir);
}

double approxArea(const sheet::Region& r) {
    constexpr int N = 64;
    auto loopArea = [&](const sheet::Loop& l) {
        std::vector<Point2> pts;
        for (const auto& sg : l) {
            std::vector<Point2> q;
            switch (sg.kind) {
                case sheet::Seg::Kind::Line: q = {sg.a, sg.b}; break;
                case sheet::Seg::Kind::Circle:
                    for (int i = 0; i <= N; ++i) q.push_back(sg.c + sg.r * Vec2(std::cos(2 * PI * i / N), std::sin(2 * PI * i / N)));
                    break;
                case sheet::Seg::Kind::Arc: {
                    const double a0 = std::atan2(sg.a.y() - sg.c.y(), sg.a.x() - sg.c.x());
                    double a1 = std::atan2(sg.b.y() - sg.c.y(), sg.b.x() - sg.c.x());
                    while (a1 <= a0) a1 += 2 * PI;
                    for (int i = 0; i <= N; ++i) {
                        const double t = a0 + (a1 - a0) * i / N;
                        q.push_back(sg.c + sg.r * Vec2(std::cos(t), std::sin(t)));
                    }
                    break;
                }
                case sheet::Seg::Kind::Spline: {
                    const spline::Flat f = spline::expand(sg.curve);
                    const double t0 = sg.curve.knots.front(), t1 = sg.curve.knots.back();
                    for (int i = 0; i <= N; ++i) q.push_back(spline::eval(f, t0 + (t1 - t0) * i / N));
                    break;
                }
            }
            if (sg.rev) std::reverse(q.begin(), q.end());
            pts.insert(pts.end(), q.begin(), q.end());
        }
        double a = 0;
        for (size_t i = 0; i < pts.size(); ++i) {
            const Point2& p = pts[i];
            const Point2& n = pts[(i + 1) % pts.size()];
            a += p.x() * n.y() - n.x() * p.y();
        }
        return std::abs(a) / 2;
    };
    double a = loopArea(r.outer);
    for (const auto& h : r.holes) a -= loopArea(h);
    return a;
}

}

StatePtr sheetFlatState(const kernel::Kernel& k, const PartState& s) {
    if (!s.sheet || s.sheet->body.empty() || s.sheet->flat.null()) return nullptr;
    auto out = std::make_shared<PartState>();
    out->bodies.push_back({s.sheet->body, s.sheet->flat, s.sheet->flatBases});
    std::vector<naming::NamedBody> nb = {{s.sheet->body, s.sheet->flat, s.sheet->flatBases}};
    out->names = naming::computeNames(k, nb);
    return out;
}

sheet::BooleanBases sheetBooleanBases(const std::string& F, std::vector<Error>& sink) {
    return [F, &sink](const kernel::OpResult& r, const std::vector<std::vector<std::string>>& in) {
        std::vector<naming::InputNames> names;
        for (const auto& b : in) names.push_back(inputOf(b));
        return naming::assignBases(naming::OpKind::Boolean, F, r, names, &sink);
    };
}

EvalPtr RegenEngine::sheetRebuild(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut,
                                  sheet::Model model, const SheetCheck& check) {
    const doc::Feature& f = c.f;
    std::vector<Error> nw;
    const sheet::BooleanBases boolBases = [&](const kernel::OpResult& r, const std::vector<std::vector<std::string>>& in) {
        std::vector<naming::InputNames> names;
        for (const auto& b : in) names.push_back(inputOf(b));
        return naming::assignBases(naming::OpKind::Boolean, f.id(), r, names, &nw);
    };
    std::vector<int> missed;
    std::vector<sheet::Built> foldedPieces;
    std::vector<Error> nwFlat;
    const sheet::BooleanBases flatBases = [&](const kernel::OpResult& r, const std::vector<std::vector<std::string>>& in) {
        std::vector<naming::InputNames> names;
        for (const auto& b : in) names.push_back(inputOf(b));
        return naming::assignBases(naming::OpKind::Boolean, f.id(), r, names, &nwFlat);
    };
    auto flatBuilt = std::async(std::launch::async, [&] { return sheet::buildPieces(k_, model, true, flatBases, c.cancel, nullptr); });
    std::optional<Result<std::vector<sheet::Built>>> flatPieces;
    auto unite = [&](bool flat, ToolBuild& tb, double& sumVolume) {
        if (flat) {
            flatPieces = flatBuilt.get();
            nw.insert(nw.end(), nwFlat.begin(), nwFlat.end());
        }
        auto pieces = flat ? std::move(*flatPieces) : sheet::buildPieces(k_, model, false, boolBases, c.cancel, &missed);
        if (!pieces) {
            c.kernelError(pieces.error());
            return false;
        }
        if (!flat) foldedPieces = *pieces;
        std::vector<kernel::Shape> shapes;
        std::vector<std::vector<std::string>> bases;
        sumVolume = 0;
        for (auto& p : *pieces) {
            shapes.push_back(p.shape);
            bases.push_back(p.bases);
            sumVolume += p.volume;
        }
        if (shapes.empty() || !uniteTool(c, shapes, bases, tb)) return false;
        return !tb.shape.null();
    };
    ToolBuild folded, flat;
    double vFolded = 0, vFlat = 0;
    const bool foldedOk = unite(false, folded, vFolded);
    if (!foldedOk) flatBuilt.wait();
    if (!foldedOk || !unite(true, flat, vFlat)) {
        return fail(c, input, cancelledOut);
    }
    for (auto& w : nw) c.warning(w);
    for (int ci : missed)
        if (model.corners[size_t(ci)].feature == f.id()) {
            c.error(Error("SHEET_EDGE_NOT_THROUGH").with("name", model.corners[size_t(ci)].edge).with("ids", std::vector<std::string>{model.corners[size_t(ci)].edge}), "/edges");
            return finish(c, input);
        }
    const double T = model.params.thickness;
    std::optional<Error> flangeCollision;
    if (f.type() == doc::FeatureType::SheetFlange) {
        const bool hem = f.pattern()->def().contains("hem");
        const size_t oldPieces = input->sheet && input->sheet->model ? input->sheet->model->pieces.size() : 0;
        const sheet::FlangeRec* rec = nullptr;
        for (const auto& r : model.flanges)
            if (r.feature == f.id()) rec = &r;
        if (const auto clash = sheet::pieceClash(k_, model, foldedPieces, oldPieces, f.id(), sheet::SHEET_OVERLAP_TOL * T, c.cancel)) {
            const int zone = clash->zone;
            std::string name = rec && zone >= 1 && size_t(zone) <= rec->edges.size() ? rec->edges[size_t(zone - 1)].name : std::string();
            if (name.empty() && !hem && rec && !rec->edges.empty()) name = rec->edges.front().name;
            Error e(hem ? "SHEET_HEM_COLLISION" : "SHEET_FLANGE_COLLISION");
            e.with("id", model.pieces[size_t(clash->other)].feature);
            if (!name.empty()) e.with("name", name).with("ids", std::vector<std::string>{name});
            if (hem) {
                c.error(std::move(e), "/edges");
                return finish(c, input);
            }
            flangeCollision = std::move(e);
        }
    }
    const bool several = model.pieces.size() > 1;
    const double overlap = several ? std::max(0.0, vFlat - kernel::mass(k_).volume(flat.shape)) : 0.0;
    const double foldOverlap = several ? std::max(0.0, vFolded - kernel::mass(k_).volume(folded.shape)) : 0.0;
    for (const auto& tc : model.toolCuts) {
        auto res = kernel::booleans(k_).boolean(kernel::BoolKind::Subtract, folded.shape, tc.shape, c.cancel);
        if (!res) {
            c.kernelError(res.error());
            return fail(c, input, cancelledOut);
        }
        folded.bases = boolBases(*res, {folded.bases, tc.bases});
        folded.shape = res->shape;
    }
    for (auto& w : nw) c.warning(w);
    nw.clear();
    std::vector<Error> trialWarnings;
    const sheet::BooleanBases trialBases = sheetBooleanBases(f.id(), trialWarnings);
    const double foldBefore = input->sheet && !check.source ? input->sheet->foldOverlap : 0;
    std::string trimOther;
    if (!check.source) {
        const auto now = sheet::neighbourTrims(model);
        std::vector<int> was;
        if (input->sheet && input->sheet->model) was = sheet::neighbourTrims(*input->sheet->model).needed;
        for (size_t q = 0; q < now.needed.size() && trimOther.empty(); ++q)
            if (std::find(was.begin(), was.end(), now.needed[q]) == was.end())
                trimOther = model.pieces[size_t(now.neededOther[q])].feature;
    }
    std::optional<std::string> foldRelief;
    if (flangeCollision && !check.source && trimOther.empty()) {
        foldRelief = sheet::helpfulRelief(k_, model, false, foldBefore, trialBases, c.cancel);
        if (foldRelief->empty()) {
            c.error(std::move(*flangeCollision), "/edges");
            return finish(c, input);
        }
    }
    const double before = input->sheet && !check.source ? input->sheet->overlap : 0;
    if (check.source) {
        ToolBuild plain;
        const kernel::Shape* rebuilt = &folded.shape;
        const auto layout = sheet::perforate(model);
        if (std::any_of(layout.cuts.begin(), layout.cuts.end(), [](const sheet::PerfCut& pc) { return pc.slot; })) {
            auto pieces = sheet::buildPieces(k_, model, false, boolBases, c.cancel, nullptr, false);
            if (!pieces) {
                c.kernelError(pieces.error());
                return fail(c, input, cancelledOut);
            }
            std::vector<kernel::Shape> shapes;
            std::vector<std::vector<std::string>> bases;
            for (auto& p : *pieces) shapes.push_back(p.shape), bases.push_back(p.bases);
            if (shapes.empty() || !uniteTool(c, shapes, bases, plain) || plain.shape.null()) {
                return fail(c, input, cancelledOut);
            }
            rebuilt = &plain.shape;
        }
        const kernel::Shape& rebuiltShape = *rebuilt;
        const auto a = kernel::mass(k_).massProperties(check.source->shape), b = kernel::mass(k_).massProperties(rebuiltShape);
        auto off = [](double x, double y) { return std::abs(x - y) > sheet::SHEET_REC_MATCH * std::max(std::abs(x), 1.0); };
        if (off(a.volume, b.volume) || off(a.area, b.area)) {
            const kernel::Shape& src = check.source->shape;
            const int nf = kernel::topology(k_).counts(src).faces, ng = kernel::topology(k_).counts(rebuiltShape).faces;
            Error e("SHEET_RECOGNIZE");
            e.with("detail", std::string("shape"));
            for (int fi = 0; fi < nf; ++fi) {
                const Point3 p = kernel::geometry(k_).closestPointOnFace(src, fi, kernel::measure(k_).faceCentroid(src, fi));
                bool on = false;
                for (int g = 0; g < ng && !on; ++g) on = kernel::geometry(k_).distanceToFace(rebuiltShape, g, p) <= sheet::SHEET_REC_TOL;
                if (on) continue;
                if (kernel::geometry(k_).faceSurface(src, fi).kind == kernel::SurfaceInfo::Kind::Plane) e.with("detail", std::string("thickness"));
                naming::setFacePlace(e, input->names, 0, fi);
                break;
            }
            c.error(std::move(e));
            return finish(c, input);
        }
        if (overlap > sheet::SHEET_OVERLAP_TOL * T) {
            c.error(Error("SHEET_RECOGNIZE").with("detail", std::string("overlap")));
            return finish(c, input);
        }
    } else if (check.tabsFrom >= 0 && overlap > before + sheet::SHEET_OVERLAP_TOL * T) {
        Error e("SHEET_TAB_OVERLAP");
        e.with("actual", (overlap - before) / T);
        size_t best = model.pieces.size();
        for (size_t ti = size_t(check.tabsFrom); ti < model.pieces.size(); ++ti) {
            const auto& o = model.pieces[ti].region.outer;
            if (o.size() != 4) continue;
            const Point2 p00 = o[0].a, p10 = o[0].b, p01 = o[3].a;
            const int N = sheet::SHEET_TAB_PROBE;
            for (int i = 0; i < N; ++i)
                for (int j = 0; j < N; ++j) {
                    const Point2 p = p00 + (i + 0.5) / N * (p10 - p00) + (j + 0.5) / N * (p01 - p00);
                    for (size_t k = 0; k < best; ++k)
                        if (k != ti && sheet::insidePiece(model.pieces[k], p, -sheet::SHEET_MATCH_TOL)) {
                            best = k;
                            break;
                        }
                }
        }
        if (best < model.pieces.size()) e.with("id", model.pieces[best].feature);
        c.error(std::move(e));
        return finish(c, input);
    } else if (overlap > sheet::SHEET_OVERLAP_TOL * T && overlap > before + sheet::SHEET_OVERLAP_TOL * T) {
        Error w("SHEET_FLAT_OVERLAP");
        w.with("id", f.id());
        if (const auto r = sheet::helpfulRelief(k_, model, true, before, trialBases, c.cancel); !r.empty()) w.with("detail", r);
        c.warning(std::move(w));
    }
    const bool foldWarn = !check.source && foldOverlap > sheet::SHEET_OVERLAP_TOL * T && foldOverlap > foldBefore + sheet::SHEET_OVERLAP_TOL * T;
    if (foldWarn) {
        const auto places = sheet::overlapPlaces(k_, foldedPieces, sheet::SHEET_OVERLAP_TOL * T, c.cancel);
        std::string other = f.id();
        for (const auto& p : places) {
            const std::string& fa = model.pieces[size_t(p.a)].feature;
            const std::string& fb = model.pieces[size_t(p.b)].feature;
            if (fa != f.id() && fb != f.id()) continue;
            other = fa == f.id() ? fb : fa;
            break;
        }
        Error w("SHEET_FOLD_OVERLAP");
        w.with("id", other);
        if (!trimOther.empty()) w.with("detail", std::string("trim"));
        else if (const auto r = foldRelief ? *foldRelief : sheet::helpfulRelief(k_, model, false, foldBefore, trialBases, c.cancel); !r.empty())
            w.with("detail", r);
        c.warning(std::move(w));
    } else if (!trimOther.empty()) {
        c.warning(Error("SHEET_FOLD_OVERLAP").with("id", trimOther).with("detail", std::string("trim")));
    }
    const size_t oldPieces = input->sheet && input->sheet->model ? input->sheet->model->pieces.size() : 0;
    for (size_t i = 0; i < model.pieces.size(); ++i) {
        const auto& p = model.pieces[i];
        if (p.kind == sheet::Piece::Kind::Bend && p.feature == f.id() && (i >= oldPieces || f.type() == doc::FeatureType::SheetWall) &&
            p.ba < sheet::SHEET_MIN_BA) {
            c.warning(Error("SHEET_BEND_DEGENERATE").with("id", f.id()));
            break;
        }
    }
    {
        const auto now = sheet::perforate(model).shorts;
        const auto was = input->sheet && input->sheet->model && !check.source ? sheet::perforate(*input->sheet->model).shorts
                                                                              : std::vector<sheet::PerfShort>{};
        for (const auto& sh : now) {
            bool old = false;
            for (const auto& o : was)
                old = old || (o.bend == sh.bend && std::abs(o.a - sh.a) <= sheet::SHEET_MATCH_TOL && std::abs(o.c - sh.c) <= sheet::SHEET_MATCH_TOL);
            if (old) continue;
            c.warning(Error("SHEET_PERF_SHORT")
                          .with("id", model.pieces[size_t(sh.bend)].feature)
                          .with("actual", sh.c - sh.a)
                          .with("expected", sh.minLength));
            break;
        }
    }
    SheetEntry e;
    e.body = check.source ? check.source->id : input->sheet ? input->sheet->body : std::string();
    if (e.body.empty()) {
        e.body = "body:" + f.id();
        st->bodies.push_back({e.body, folded.shape, folded.bases});
    } else {
        for (auto& b : st->bodies)
            if (b.id == e.body) b.shape = folded.shape, b.bases = folded.bases;
    }
    e.model = std::make_shared<const sheet::Model>(std::move(model));
    e.folded = folded.shape;
    e.flat = flat.shape;
    e.flatBases = flat.bases;
    e.overlap = overlap;
    e.foldOverlap = foldOverlap;
    st->sheet = std::move(e);
    rename(k_, *st);
    nameTableMessages(c, *input, *st);
    return finish(c, st);
}

EvalPtr RegenEngine::evalSheet(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const doc::Feature& f = c.f;
    const Json& d = f.pattern()->def();
    if (f.type() == doc::FeatureType::SheetMetal) {
        const bool recognize = d.value("recognize", false);
        if (input->sheet && !recognize) {
            c.error(Error("SHEET_PARAMS_DUPLICATE"));
            return finish(c, input);
        }
        sheet::Params p;
        const auto T = optField(c, d, "thickness", expr::LENGTH, "/thickness", 0);
        const auto R = optField(c, d, "radius", expr::LENGTH, "/radius", 0);
        const auto K = optField(c, d, "kFactor", NUMBER, "/kFactor", sheet::SHEET_DEFAULT_K);
        if (!T || !R || !K) return finish(c, input);
        if (d.contains("thickness") && *T < sheet::SHEET_MIN_THICKNESS) c.badValue("thickness", *T, "/thickness");
        if (*R < 0) c.badValue("radius", *R, "/radius");
        if (*K < 0 || *K > 1) c.badValue("kFactor", *K, "/kFactor");
        p.thickness = *T, p.radius = *R, p.kFactor = *K;
        if (d.contains("relief") && !bendReliefOf(c, d["relief"], sheet::BendRelief{}, p.relief)) return finish(c, input);
        if (d.contains("edgeRelief") && !edgeReliefOf(c, d["edgeRelief"], sheet::EdgeRelief{}, p.edge)) return finish(c, input);
        if (d.contains("neighbourTrim") && !trimOf(c, d["neighbourTrim"], sheet::NeighbourTrim{}, p.trim)) return finish(c, input);
        if (d.contains("perforation") && !c.hasError() && !perforationOf(c, d["perforation"], sheet::Perforation{}, p.perf))
            return finish(c, input);
        if (c.hasError()) return finish(c, input);
        if (recognize) {
            if (input->bodies.size() != 1) {
                c.error(Error("SHEET_RECOGNIZE").with("detail", std::string("bodies")));
                return finish(c, input);
            }
            const Body& b = input->bodies.front();
            auto m = sheet::recognize(k_, b.shape, b.bases, p, d.contains("thickness") ? T : std::nullopt,
                                      d.contains("radius") ? R : std::nullopt, f.id());
            if (!m) {
                Error e = m.error();
                naming::faceIndexToPlace(e, input->names);
                c.error(std::move(e));
                return finish(c, input);
            }
            if (!bendSettingsOf(c, d, *m, 0, f.id(), p.perf)) return finish(c, input);
            SheetCheck check;
            check.source = &b;
            return sheetRebuild(c, input, st, cancelledOut, std::move(*m), check);
        }
        if (d.contains("blank")) {
            auto bm = blankFromJson(d["blank"]);
            if (!bm) {
                c.error(bm.error(), "/blank");
                return finish(c, input);
            }
            if (std::abs(bm->params.thickness - p.thickness) > sheet::SHEET_REC_TOL) {
                c.error(Error("SHEET_BLANK_INVALID").with("detail", std::string("thickness")), "/thickness");
                return finish(c, input);
            }
            sheet::Model m = std::move(*bm);
            m.params = p;
            sheet::relabelModel(m, [&](const std::string& t) { return f.id() + ".sheet(" + t + ")"; });
            for (auto& pc : m.pieces) pc.feature = f.id();
            if (!bendSettingsOf(c, d, m, 0, f.id(), p.perf)) return finish(c, input);
            return sheetRebuild(c, input, st, cancelledOut, std::move(m), SheetCheck{});
        }
        auto m = std::make_shared<sheet::Model>();
        m->params = p;
        if (!bendSettingsOf(c, d, *m, 0, f.id(), p.perf)) return finish(c, input);
        SheetEntry e;
        e.model = m;
        st->sheet = std::move(e);
        return finish(c, st);
    }
    if (!input->sheet) {
        c.error(Error("SHEET_NO_PARAMS"));
        return finish(c, input);
    }
    const SheetEntry& in = *input->sheet;
    sheet::Model m = *in.model;
    const double T = m.params.thickness;
    if (f.type() == doc::FeatureType::SheetWall) {
        if (!in.body.empty()) {
            c.error(Error("SHEET_WALL_EXISTS"));
            return finish(c, input);
        }
    } else {
        if (in.body.empty()) {
            c.error(Error("SHEET_NO_WALL"));
            return finish(c, input);
        }
        if (!sheetIntact(*input)) {
            c.error(Error("SHEET_BODY_MODIFIED"));
            return finish(c, input);
        }
    }
    Status ok = okStatus();
    std::string errPath;
    if (f.type() == doc::FeatureType::SheetWall && d.contains("loft")) {
        std::vector<sheet::LoftSection> secs;
        for (const char* key : {"sketch", "loft"}) {
            const std::string skId = d[key];
            const SketchEntry* se = sketchOf(c, *input, skId);
            if (!se) return finish(c, input);
            const auto skf = c.d.active().find(skId);
            const auto& P = se->result.state.points;
            std::vector<sheet::LoftSection> found;
            if (skf && skf->sketchData())
                for (const auto& e : skf->sketchData()->entities) {
                    if (e.construction || e.type == sketch::EntityType::Point) continue;
                    sheet::LoftSection s;
                    s.normal = se->frame.normal;
                    if (e.type == sketch::EntityType::Circle && P.count(e.center)) {
                        s.center = se->frame.toWorld(P.at(e.center));
                        s.radius = e.r;
                        s.xRef = se->frame.x;
                    } else if (e.type == sketch::EntityType::Arc && P.count(e.center) && P.count(e.start) && P.count(e.end)) {
                        const Point2 cc = P.at(e.center), a0 = P.at(e.start), a1 = P.at(e.end);
                        s.center = se->frame.toWorld(cc);
                        s.radius = (a0 - cc).norm();
                        s.xRef = (se->frame.toWorld(a0) - s.center).normalized();
                        double ang = std::atan2((a1 - cc).y(), (a1 - cc).x()) - std::atan2((a0 - cc).y(), (a0 - cc).x());
                        if (ang <= 0) ang += 2 * PI;
                        s.angle = ang;
                    } else {
                        s.radius = -1;
                    }
                    found.push_back(s);
                }
            if (found.size() > 1 || (found.size() == 1 && found[0].radius <= 0)) {
                const auto& regs = se->result.profiles.regions;
                sheet::LoftSection s;
                s.normal = se->frame.normal, s.xRef = se->frame.x, s.center = se->frame.toWorld(Point2::Zero());
                bool ok = regs.size() == 1 && regs[0].holes.empty() && regs[0].outer.segments.size() > 1;
                if (ok)
                    for (const auto& g : regs[0].outer.segments) {
                        sheet::LoftEdge e;
                        if (g.kind == sketch::Segment::Kind::Line) {
                            e.a = se->frame.toWorld(g.reversed ? g.p2 : g.p1), e.b = se->frame.toWorld(g.reversed ? g.p1 : g.p2);
                        } else if (g.kind == sketch::Segment::Kind::Arc) {
                            e.arc = true, e.c = se->frame.toWorld(g.center), e.ccw = !g.reversed;
                            e.a = se->frame.toWorld(g.reversed ? g.end : g.start), e.b = se->frame.toWorld(g.reversed ? g.start : g.end);
                        } else {
                            ok = false;
                            break;
                        }
                        s.edges.push_back(e);
                    }
                if (ok) {
                    s.center = s.edges.front().a;
                    secs.push_back(s);
                    continue;
                }
                if (regs.empty() && skf && skf->sketchData()) {
                    struct Piece2 {
                        bool arc;
                        Point2 a, b, c;
                    };
                    std::vector<Piece2> ps;
                    bool chain = true;
                    for (const auto& e : skf->sketchData()->entities) {
                        if (e.construction || e.type == sketch::EntityType::Point) continue;
                        if (e.type == sketch::EntityType::Line && P.count(e.p1) && P.count(e.p2)) ps.push_back({false, P.at(e.p1), P.at(e.p2), {}});
                        else if (e.type == sketch::EntityType::Arc && P.count(e.center) && P.count(e.start) && P.count(e.end))
                            ps.push_back({true, P.at(e.start), P.at(e.end), P.at(e.center)});
                        else chain = false;
                    }
                    auto near = [](const Point2& x, const Point2& y) { return (x - y).norm() <= sheet::SHEET_REC_TOL; };
                    auto degree = [&](const Point2& x) {
                        int d = 0;
                        for (const auto& q : ps) d += near(q.a, x) + near(q.b, x);
                        return d;
                    };
                    int start = -1;
                    bool startAtA = true;
                    for (size_t i = 0; chain && i < ps.size(); ++i)
                        for (bool atA : {true, false}) {
                            const int d = degree(atA ? ps[i].a : ps[i].b);
                            if (d > 2) chain = false;
                            if (d == 1 && start < 0) start = int(i), startAtA = atA;
                        }
                    chain = chain && start >= 0 && !ps.empty();
                    std::vector<bool> used(ps.size(), false);
                    sheet::LoftSection os;
                    os.normal = se->frame.normal, os.xRef = se->frame.x, os.open = true;
                    for (int cur = start; chain && cur >= 0;) {
                        used[size_t(cur)] = true;
                        const Piece2& q = ps[size_t(cur)];
                        sheet::LoftEdge le;
                        le.arc = q.arc, le.c = se->frame.toWorld(q.c), le.ccw = startAtA;
                        le.a = se->frame.toWorld(startAtA ? q.a : q.b), le.b = se->frame.toWorld(startAtA ? q.b : q.a);
                        os.edges.push_back(le);
                        const Point2 end = startAtA ? q.b : q.a;
                        cur = -1;
                        for (size_t i = 0; i < ps.size(); ++i)
                            if (!used[i] && (near(ps[i].a, end) || near(ps[i].b, end))) {
                                cur = int(i), startAtA = near(ps[i].a, end);
                                break;
                            }
                    }
                    chain = chain && std::all_of(used.begin(), used.end(), [](bool x) { return x; });
                    if (chain && (os.edges.size() > 1 || !os.edges.front().arc)) {
                        os.center = os.edges.front().a;
                        secs.push_back(os);
                        continue;
                    }
                }
            }
            if (found.size() != 1 || found[0].radius <= 0) {
                c.error(Error("SHEET_LOFT").with("detail", std::string("profile")), std::string("/") + key);
                return finish(c, input);
            }
            for (const auto& e : skf->sketchData()->entities)
                if (e.type == sketch::EntityType::Circle && !e.construction)
                    if (auto it = se->result.state.radii.find(e.id); it != se->result.state.radii.end()) found[0].radius = it->second;
            secs.push_back(found[0]);
        }
        auto lm = sheet::loftModel(k_, secs[0], secs[1], m.params);
        if (!lm) {
            if (lm.error().code == "SHEET_LOFT") c.error(lm.error(), "/loft");
            else c.kernelError(lm.error());
            return finish(c, input);
        }
        sheet::Model lmm = std::move(*lm);
        sheet::relabelModel(lmm, [&](const std::string& t) { return f.id() + ".sheet(" + t + ")"; });
        for (auto& pc : lmm.pieces) pc.feature = f.id();
        if (!bendSettingsOf(c, d, lmm, 0, f.id(), lmm.params.perf)) return finish(c, input);
        return sheetRebuild(c, input, st, cancelledOut, std::move(lmm), SheetCheck{});
    }
    if (f.type() == doc::FeatureType::SheetWall) {
        const std::string skId = d["sketch"];
        const SketchEntry* se = sketchOf(c, *input, skId);
        if (!se) return finish(c, input);
        const bool reverse = d.value("reverse", false);
        if (!se->result.profiles.regions.empty()) {
            const auto regions = selectRegions(c, *se, profilesFromJson(d), skId);
            if (regions.empty()) return finish(c, input);
            if (regions.size() != 1) {
                c.error(Error("SHEET_PROFILE_INVALID").with("detail", std::string("regions")), "/profiles");
                return finish(c, input);
            }
            ok = sheet::addPlate(m, toKernelProfile(*regions[0], se->frame), se->frame, reverse, f.id());
            errPath = "/sketch";
        } else {
            const auto skf = c.d.active().find(skId);
            std::vector<sheet::ChainCurve> curves;
            const auto& P = se->result.state.points;
            if (skf && skf->sketchData())
                for (const auto& e : skf->sketchData()->entities) {
                    if (e.construction) continue;
                    if (sketch::isEllipseType(e.type)) {
                        c.error(Error("SHEET_PROFILE_INVALID").with("detail", std::string("ellipse")), "/sketch");
                        return finish(c, input);
                    }
                    if (e.type == sketch::EntityType::Line && P.count(e.p1) && P.count(e.p2))
                        curves.push_back({e.id, false, P.at(e.p1), P.at(e.p2), Point2::Zero(), 0});
                    else if (e.type == sketch::EntityType::Arc && P.count(e.start) && P.count(e.end) && P.count(e.center))
                        curves.push_back({e.id, true, P.at(e.start), P.at(e.end), P.at(e.center), (P.at(e.start) - P.at(e.center)).norm()});
                }
            auto chain = sheet::orderChain(curves);
            if (!chain) {
                c.error(chain.error(), "/sketch");
                return finish(c, input);
            }
            if (!d.contains("width")) {
                c.error(Error("SHEET_PROFILE_INVALID").with("detail", std::string("width")), "/width");
                return finish(c, input);
            }
            const auto width = c.field(d["width"].get<std::string>(), expr::LENGTH, "/width");
            if (!width) return finish(c, input);
            if (*width <= 0) {
                c.badValue("width", *width, "/width");
                return finish(c, input);
            }
            const std::string side = d.value("side", std::string("inside"));
            ok = sheet::addOpenWall(m, *chain, se->frame, side == "outside" ? sheet::Side::Outside : side == "mid" ? sheet::Side::Mid : sheet::Side::Inside,
                                    *width, reverse, f.id());
            errPath = "/sketch";
        }
    } else if (f.type() == doc::FeatureType::SheetFlange) {
        sheet::FlangeSpec fs;
        const auto L = c.field(d["length"].get<std::string>(), expr::LENGTH, "/length");
        const auto A = c.field(d["angle"].get<std::string>(), expr::ANGLE, "/angle");
        const auto R = optField(c, d, "radius", expr::LENGTH, "/radius", m.params.radius);
        const auto gap = optField(c, d, "gap", expr::LENGTH, "/gap", sheet::SHEET_DEFAULT_GAP);
        std::optional<double> o1 = 0.0, o2 = 0.0;
        if (d.contains("offsets")) {
            o1 = c.field(d["offsets"]["start"].get<std::string>(), expr::LENGTH, "/offsets/start");
            o2 = c.field(d["offsets"]["end"].get<std::string>(), expr::LENGTH, "/offsets/end");
        }
        if (!L || !A || !R || !gap || !o1 || !o2) return finish(c, input);
        sheet::Hem hem = sheet::Hem::None;
        double hemAngle = *A, hemRadius = *R, hemLength = *L;
        if (d.contains("hem")) {
            const std::string ht = d["hem"].value("type", std::string("closed"));
            hem = ht == "open" ? sheet::Hem::Open : ht == "teardrop" ? sheet::Hem::Teardrop : ht == "rolled" ? sheet::Hem::Rolled : sheet::Hem::Closed;
            if (hem == sheet::Hem::Closed || hem == sheet::Hem::Open) {
                hemAngle = PI, hemRadius = 0;
                if (hem == sheet::Hem::Open) {
                    const auto g = optField(c, d["hem"], "gap", expr::LENGTH, "/hem/gap", m.params.thickness);
                    if (!g) return finish(c, input);
                    if (*g <= 0) c.badValue("hem.gap", *g, "/hem/gap");
                    hemRadius = *g / 2;
                }
            } else {
                const double lo = hem == sheet::Hem::Teardrop ? PI : sheet::SHEET_ANGLE_TOL;
                if (*A <= lo || *A >= 2 * PI - sheet::SHEET_ANGLE_TOL) c.badValue("angle", *A, "/angle");
                if (*R < 0) c.badValue("radius", *R, "/radius");
                if (hem == sheet::Hem::Rolled) hemLength = 0;
            }
            if (hem != sheet::Hem::Rolled && *L < sheet::SHEET_MIN_LENGTH) c.badValue("length", *L, "/length");
        } else {
            if (*L < sheet::SHEET_MIN_LENGTH) c.badValue("length", *L, "/length");
            if (*A <= sheet::SHEET_ANGLE_TOL || *A > PI + SHEET_ANGLE_ROUND_TOL) c.badValue("angle", *A, "/angle");
            if (*R < 0) c.badValue("radius", *R, "/radius");
            hemAngle = std::min(*A, PI);
        }
        if (*gap < 0) c.badValue("gap", *gap, "/gap");
        std::optional<double> R2;
        if (d.contains("radius2")) {
            R2 = c.field(d["radius2"].get<std::string>(), expr::LENGTH, "/radius2");
            if (!R2) return finish(c, input);
            if (*R2 < 0 || hem != sheet::Hem::None) c.badValue("radius2", *R2, "/radius2");
        }
        if (*o1 < 0) c.badValue("offsets.start", *o1, "/offsets/start");
        if (*o2 < 0) c.badValue("offsets.end", *o2, "/offsets/end");
        if (c.hasError()) return finish(c, input);
        fs.length = hemLength, fs.angle = hemAngle, fs.radius = hemRadius, fs.gap = *gap, fs.offsetStart = *o1, fs.offsetEnd = *o2;
        fs.hem = hem;
        if (R2) fs.radius2 = *R2;
        const std::string pos = d.value("position", std::string("inside"));
        fs.position = pos == "outside" ? sheet::Position::Outside : pos == "edge" ? sheet::Position::Edge : sheet::Position::Inside;
        fs.reverse = d.value("reverse", false);
        fs.relief = m.params.relief;
        if (d.contains("relief") && !bendReliefOf(c, d["relief"], m.params.relief, fs.relief)) return finish(c, input);
        std::vector<std::optional<naming::EntityRef>> refs;
        for (size_t i = 0; i < d["edges"].size(); ++i)
            refs.push_back(resolveOne(c, *input, d["edges"][i].get<std::string>(), naming::EntityKind::Edge, "/edges/" + std::to_string(i)));
        if (c.hasError()) return finish(c, input);
        std::vector<sheet::EdgeOnWall> edges;
        for (size_t i = 0; i < d["edges"].size(); ++i) {
            const std::string name = d["edges"][i];
            const std::string sub = "/edges/" + std::to_string(i);
            const auto& er = refs[i];
            const auto& ee = input->names.edges.at(size_t(er->index));
            const kernel::Shape& sh = input->bodies.at(size_t(ee.body)).shape;
            const auto& fa = input->names.faces.at(size_t(ee.f1));
            const auto& fb = input->names.faces.at(size_t(ee.f2));
            const auto ci = kernel::geometry(k_).edgeCurve(sh, ee.logical);
            std::optional<sheet::EdgeOnWall> ew;
            if (ci.kind == kernel::CurveInfo::Kind::Line) {
                const Point3 mid = (ci.p1 + ci.p2) / 2;
                ew = sheet::edgeOnWall(m, fa.base, fb.base, ci.p1, ci.p2, kernel::geometry(k_).faceNormalAt(sh, fa.face, mid), kernel::geometry(k_).faceNormalAt(sh, fb.face, mid));
            }
            if (!ew) {
                c.error(Error("SHEET_EDGE_INVALID").with("name", name).with("ids", std::vector<std::string>{name}), sub);
                return finish(c, input);
            }
            ew->name = name;
            edges.push_back(*ew);
        }
        ok = sheet::addFlanges(m, edges, fs, f.id());
        errPath = "/edges";
    } else if (f.type() == doc::FeatureType::SheetBend) {
        const std::string skId = d["sketch"];
        const SketchEntry* se = sketchOf(c, *input, skId);
        const auto skf = c.d.active().find(skId);
        if (!se || !skf || !skf->sketchData()) return finish(c, input);
        const sketch::Entity* ln = nullptr;
        if (d.contains("line")) {
            ln = skf->sketchData()->findEntity(d["line"].get<std::string>());
            if (ln && ln->type != sketch::EntityType::Line) ln = nullptr;
        } else {
            int count = 0;
            for (const auto& e : skf->sketchData()->entities)
                if (e.type == sketch::EntityType::Line && !e.construction) ln = &e, ++count;
            if (count != 1) ln = nullptr;
        }
        const auto& P = se->result.state.points;
        if (!ln || !P.count(ln->p1) || !P.count(ln->p2)) {
            c.error(Error("SHEET_BEND_LINE").with("id", skId), "/sketch");
            return finish(c, input);
        }
        const auto A = c.field(d["angle"].get<std::string>(), expr::ANGLE, "/angle");
        const auto R = optField(c, d, "radius", expr::LENGTH, "/radius", m.params.radius);
        if (!A || !R) return finish(c, input);
        const bool jog = d.contains("jog");
        std::optional<double> H;
        if (jog) {
            H = c.field(d["jog"]["height"].get<std::string>(), expr::LENGTH, "/jog/height");
            if (!H) return finish(c, input);
            if (*H <= 0) c.badValue("jog.height", *H, "/jog/height");
            if (*A <= sheet::SHEET_ANGLE_TOL || *A >= PI - sheet::SHEET_ANGLE_TOL) c.badValue("angle", *A, "/angle");
        } else if (*A <= sheet::SHEET_ANGLE_TOL || *A > PI + SHEET_ANGLE_ROUND_TOL) c.badValue("angle", *A, "/angle");
        if (*R < 0) c.badValue("radius", *R, "/radius");
        std::optional<double> R2;
        if (d.contains("radius2")) {
            R2 = c.field(d["radius2"].get<std::string>(), expr::LENGTH, "/radius2");
            if (!R2) return finish(c, input);
            if (*R2 < 0 || jog) c.badValue("radius2", *R2, "/radius2");
        }
        if (c.hasError()) return finish(c, input);
        const Point3 a = se->frame.toWorld(P.at(ln->p1)), b = se->frame.toWorld(P.at(ln->p2));
        const auto wall = sheet::wallOnPlane(m, se->frame, (a + b) / 2);
        if (!wall) {
            c.error(Error("SHEET_BEND_NO_WALL"), "/sketch");
            return finish(c, input);
        }
        const Transform3 inv = sheet::fold(m, *wall).inverse();
        const Vec3 qa = inv * a, qb = inv * b;
        const Vec2 dir = Vec2(qb.x() - qa.x(), qb.y() - qa.y()).normalized();
        const bool normalUp = (inv.linear() * se->frame.normal).z() > 0;
        const bool fixedLeftSketch = d.value("fixed", std::string("left")) == "left";
        const bool up = normalUp != d.value("reverse", false);
        if (jog) {
            const std::string pos = d["jog"].value("position", std::string("mid"));
            const std::optional<sheet::Position> jp = pos == "inside"    ? std::optional(sheet::Position::Inside)
                                                      : pos == "outside" ? std::optional(sheet::Position::Outside)
                                                                         : std::nullopt;
            ok = sheet::addJog(k_, m, *wall, Point2(qa.x(), qa.y()), Point2(qb.x(), qb.y()), fixedLeftSketch == normalUp, up, *A, *R, *H, jp, f.id());
            if (!ok && ok.error().code == "SHEET_JOG_LINE") ok = Error(ok.error()).with("id", skId);
        } else
            ok = sheet::addLineBend(k_, m, *wall, Point2(qa.x(), qa.y()), dir, fixedLeftSketch == normalUp, up, std::min(*A, PI), *R, f.id(), 1,
                                    R2 ? *R2 : -1.0);
        errPath = "/sketch";
    } else if (f.type() == doc::FeatureType::SheetCorner) {
        sheet::CornerSpec cs;
        const auto gap = optField(c, d, "gap", expr::LENGTH, "/gap", sheet::SHEET_DEFAULT_GAP);
        const auto share = optField(c, d, "overlap", NUMBER, "/overlap", 1.0);
        std::optional<double> size = 0.0;
        if (d.contains("relief")) {
            const std::string rt = d["relief"].value("type", std::string("none"));
            cs.relief = rt == "round"          ? sheet::CornerRelief::Round
                        : rt == "square"       ? sheet::CornerRelief::Square
                        : rt == "intersection" ? sheet::CornerRelief::Intersection
                                               : sheet::CornerRelief::None;
            size = optField(c, d["relief"], "size", expr::LENGTH, "/relief/size", 0);
        }
        if (!gap || !size || !share) return finish(c, input);
        if (*gap < 0) c.badValue("gap", *gap, "/gap");
        if (*share < 0 || *share > 1) c.badValue("overlap", *share, "/overlap");
        if (d.contains("relief") && d["relief"].contains("size") && *size <= 0) c.badValue("relief.size", *size, "/relief/size");
        if (c.hasError()) return finish(c, input);
        cs.gap = *gap, cs.size = *size, cs.overlap = *share;
        const std::string kind = d.value("kind", std::string("overlap"));
        cs.kind = kind == "butt" ? sheet::CornerKind::Butt : kind == "miter" ? sheet::CornerKind::Miter : sheet::CornerKind::Overlap;
        cs.over = d.value("over", 0) == 1 ? 1 : 0;
        std::vector<int> walls;
        std::vector<std::string> names;
        std::vector<std::optional<naming::EntityRef>> refs;
        for (size_t i = 0; i < d["faces"].size() && i < 2; ++i)
            refs.push_back(resolveOne(c, *input, d["faces"][i].get<std::string>(), naming::EntityKind::Face, "/faces/" + std::to_string(i)));
        if (c.hasError()) return finish(c, input);
        for (size_t i = 0; i < refs.size(); ++i) {
            const std::string name = d["faces"][i];
            const auto& fr = refs[i];
            const auto w = sheet::flangeWallOfBase(m, input->names.faces.at(size_t(fr->index)).base);
            names.push_back(name);
            walls.push_back(w ? *w : -1);
        }
        ok = sheet::closeCorner(m, walls.at(0), walls.at(1), cs, f.id(), names);
        errPath = "/faces";
    } else if (f.type() == doc::FeatureType::SheetForm) {
        const std::string skId = d["sketch"];
        const SketchEntry* se = sketchOf(c, *input, skId);
        const auto skf = c.d.active().find(skId);
        if (!se || !skf || !skf->sketchData()) return finish(c, input);
        std::vector<std::pair<std::string, Point2>> points;
        const auto* proj = d.value("projections", false) ? &se->projections : nullptr;
        for (const auto& [id, at] : sketch::holePointPositions(*skf->sketchData(), se->result.state.points, proj)) {
            bool dup = false;
            for (const auto& q : points) dup = dup || (q.second - at).norm() < HOLE_POINT_MERGE_TOL;
            if (!dup) points.push_back({id, at});
        }
        if (points.empty()) {
            c.error(Error("REGEN_HOLE_NO_POINTS").with("id", skId), "/sketch");
            return finish(c, input);
        }
        const Json& tj = d["tool"];
        sheet::FormTool tool;
        const std::string kind = tj.value("kind", std::string("dimple"));
        tool.kind = kind == "flangedHole" ? sheet::FormTool::Kind::FlangedHole
                    : kind == "bead"      ? sheet::FormTool::Kind::Bead
                    : kind == "louver"    ? sheet::FormTool::Kind::Louver
                    : kind == "custom"    ? sheet::FormTool::Kind::Custom
                                          : sheet::FormTool::Kind::Dimple;
        auto need = [&](const char* key, double& out) {
            const std::string path = std::string("/tool/") + key;
            if (!tj.contains(key)) {
                c.error(Error("REGEN_BAD_VALUE").with("name", std::string("tool.") + key), path);
                return false;
            }
            const auto v = c.field(tj[key].get<std::string>(), expr::LENGTH, path);
            if (!v) return false;
            if (*v <= 0) c.badValue(std::string("tool.") + key, *v, path);
            out = *v;
            return true;
        };
        const auto angle = optField(c, d, "angle", expr::ANGLE, "/angle", 0);
        if (!angle) return finish(c, input);
        bool okFields = true;
        switch (tool.kind) {
            case sheet::FormTool::Kind::Dimple:
                okFields = need("diameter", tool.diameter) && need("height", tool.height);
                if (okFields && tj.contains("topDiameter")) {
                    const auto td = c.field(tj["topDiameter"].get<std::string>(), expr::LENGTH, "/tool/topDiameter");
                    if (!td) return finish(c, input);
                    if (*td < 0 || *td >= tool.diameter) c.badValue("tool.topDiameter", *td, "/tool/topDiameter");
                    tool.topDiameter = *td;
                }
                break;
            case sheet::FormTool::Kind::FlangedHole:
                okFields = need("diameter", tool.diameter) && need("height", tool.height);
                break;
            case sheet::FormTool::Kind::Bead:
            case sheet::FormTool::Kind::Louver:
                okFields = need("length", tool.length) && need("width", tool.width) && need("height", tool.height);
                if (okFields && tool.kind == sheet::FormTool::Kind::Bead && tool.height + T >= tool.width / 2)
                    c.badValue("tool.height", tool.height, "/tool/height");
                break;
            case sheet::FormTool::Kind::Custom: {
                tool.brep = tj.value("brep", std::string());
                tool.base = tj.value("base", 0);
                if (tj.contains("open"))
                    for (const auto& o : tj["open"]) tool.open.push_back(o.get<int>());
                auto sh = kernel::exchange(k_).shapeFromBrep(tool.brep);
                if (!sh) {
                    c.error(sh.error(), "/tool/brep");
                    return finish(c, input);
                }
                const int nf = kernel::topology(k_).counts(*sh).faces;
                if (tool.base < 1 || tool.base > nf) c.badValue("tool.base", tool.base, "/tool/base");
                for (int o : tool.open)
                    if (o < 1 || o > nf) c.badValue("tool.open", o, "/tool/open");
                break;
            }
        }
        if (!okFields || c.hasError()) return finish(c, input);
        const bool rev = d.value("reverse", false);
        std::vector<Error> warnings;
        for (const auto& [pid, local] : points) {
            const Point3 P = se->frame.toWorld(local);
            const auto wall = sheet::wallUnder(m, se->frame.normal, P);
            if (!wall) {
                c.error(Error("SHEET_FORM_NO_WALL").with("name", pid), "/sketch");
                return finish(c, input);
            }
            const Transform3 inv = sheet::fold(m, *wall).inverse();
            const Vec3 q = inv * P;
            const Vec3 uw = std::cos(*angle) * se->frame.x + std::sin(*angle) * se->frame.y;
            const Vec3 uf = inv.linear() * uw;
            sheet::Form fm;
            fm.wall = *wall;
            fm.at = Point2(q.x(), q.y());
            fm.angle = std::atan2(uf.y(), uf.x());
            fm.up = ((inv.linear() * se->frame.normal).z() > 0) != rev;
            fm.tool = tool;
            fm.feature = f.id();
            fm.label = f.id() + ".sheet(f_" + pid + ")";
            ok = sheet::addForm(k_, m, fm, pid, f.id() + ".side(s1/" + pid + ")", warnings);
            if (!ok) break;
        }
        for (auto& w : warnings) c.warning(w);
        errPath = "/sketch";
    } else if (f.type() == doc::FeatureType::SheetCut) {
        const std::string skId = d["sketch"];
        const SketchEntry* se = sketchOf(c, *input, skId);
        if (!se) return finish(c, input);
        const auto regions = selectRegions(c, *se, profilesFromJson(d), skId);
        if (regions.empty()) return finish(c, input);
        const bool byTool = d.value("walls", std::string("normal")) == "tool";
        const auto skf = c.d.active().find(skId);
        const bool onFlat = skf && skf->sketchData() && skf->sketchData()->plane.sheetFlat;
        double slope = 0;
        for (const sketch::Region* r : regions) {
            const kernel::Profile prof = toKernelProfile(*r, se->frame);
            if (onFlat) {
                auto rg = sheet::regionFromProfile(prof, m.root.inverse(), [&](const std::string& id) { return f.id() + ".side(" + id + ")"; });
                if (!rg) {
                    c.error(Error("SHEET_PROFILE_INVALID").with("detail", std::string("ellipse")), "/sketch");
                    return finish(c, input);
                }
                sheet::addCut(m, std::move(*rg), f.id(), -1);
                continue;
            }
            const Point3 probe = se->frame.toWorld(r->interiorPoint);
            const auto wall = sheet::wallUnder(m, se->frame.normal, probe);
            const auto label = [&](const std::string& id) { return f.id() + ".side(" + id + ")"; };
            if (!wall) {
                kernel::Extent ext;
                ext.kind = kernel::Extent::Kind::ThroughAllBoth;
                ext.bounds = in.folded;
                auto tool = in.folded.null() ? Result<kernel::OpResult>(Error("SHEET_CUT_NO_WALL")) : kernel::build(k_).extrude(prof, ext, false);
                if (!tool) {
                    if (tool.error().code == "SHEET_CUT_NO_WALL") c.error(tool.error(), "/sketch");
                    else c.kernelError(tool.error());
                    return fail(c, input, cancelledOut);
                }
                auto parts = regionSection(k_, m, tool->shape, prof, se->frame, label, c.cancel,
                                           byTool ? std::optional<Vec3>(se->frame.normal) : std::nullopt);
                if (!parts && parts.error().code == "SHEET_PROFILE_INVALID") {
                    c.error(parts.error(), "/sketch");
                    return finish(c, input);
                }
                if (!parts) {
                    c.kernelError(parts.error());
                    return fail(c, input, cancelledOut);
                }
                if (parts->empty()) {
                    c.error(Error("SHEET_CUT_NO_WALL"), "/sketch");
                    return finish(c, input);
                }
                for (auto& part : *parts) {
                    slope = std::max(slope, part.slope);
                    sheet::addCut(m, std::move(part.region), f.id(), part.wall);
                    m.cuts.back().byTool = byTool;
                }
                if (byTool) {
                    const ToolBuild tb = generatedTool(c, *tool);
                    m.toolCuts.push_back({tool->shape, tb.bases, f.id()});
                }
                continue;
            }
            auto rg = sheet::regionFromProfile(prof, sheet::fold(m, *wall).inverse(), label);
            if (!rg) {
                c.error(Error("SHEET_PROFILE_INVALID").with("detail", std::string("ellipse")), "/sketch");
                return finish(c, input);
            }
            sheet::addCut(m, std::move(*rg), f.id(), *wall);
        }
        if (slope > sheet::SHEET_MATCH_TOL) c.warning(Error("SHEET_CUT_SLOPE").with("id", f.id()).with("actual", slope));
    }
    if (ok && (f.type() == doc::FeatureType::SheetFlange || f.type() == doc::FeatureType::SheetBend) && d.contains("perforation")) {
        sheet::Perforation own;
        if (!perforationOf(c, d["perforation"], m.params.perf, own)) return finish(c, input);
        for (size_t i = in.model->pieces.size(); i < m.pieces.size(); ++i)
            if (m.pieces[i].kind == sheet::Piece::Kind::Bend && m.pieces[i].feature == f.id()) m.pieces[i].perf = own;
    } else if (ok && f.type() == doc::FeatureType::SheetFlange && d.contains("hem")) {
        for (size_t i = in.model->pieces.size(); i < m.pieces.size(); ++i)
            if (m.pieces[i].kind == sheet::Piece::Kind::Bend && m.pieces[i].feature == f.id()) m.pieces[i].perf = sheet::Perforation{};
    }
    if (ok && d.contains("bends")) {
        sheet::Perforation base = m.params.perf;
        if ((f.type() == doc::FeatureType::SheetFlange || f.type() == doc::FeatureType::SheetBend) && d.contains("perforation") &&
            !perforationOf(c, d["perforation"], m.params.perf, base))
            return finish(c, input);
        if (!bendSettingsOf(c, d, m, in.model->pieces.size(), f.id(), base)) return finish(c, input);
    }
    if (ok && (f.type() == doc::FeatureType::SheetFlange || f.type() == doc::FeatureType::SheetBend)) {
        std::optional<sheet::EdgeRelief> edge;
        std::optional<sheet::NeighbourTrim> trim;
        if (d.contains("edgeRelief")) {
            sheet::EdgeRelief own;
            if (!edgeReliefOf(c, d["edgeRelief"], m.params.edge, own)) return finish(c, input);
            edge = own;
        } else if (f.type() == doc::FeatureType::SheetFlange && d.contains("hem")) {
            edge = sheet::EdgeRelief{};
        }
        if (d.contains("neighbourTrim")) {
            sheet::NeighbourTrim own;
            if (!trimOf(c, d["neighbourTrim"], m.params.trim, own)) return finish(c, input);
            trim = own;
        }
        for (size_t i = in.model->pieces.size(); i < m.pieces.size(); ++i)
            if (m.pieces[i].kind == sheet::Piece::Kind::Bend && m.pieces[i].feature == f.id()) {
                if (edge) m.pieces[i].edge = edge;
                if (trim) m.pieces[i].trim = trim;
            }
    }
    if (ok && (f.type() == doc::FeatureType::SheetFlange || f.type() == doc::FeatureType::SheetBend || f.type() == doc::FeatureType::SheetWall) &&
        d.contains("stepped")) {
        const Json& sd = d["stepped"];
        const auto count = optField(c, sd, "count", NUMBER, "/stepped/count", 1);
        const auto pitch = optField(c, sd, "pitch", expr::LENGTH, "/stepped/pitch", 0);
        if (!count || !pitch) return finish(c, input);
        if (sd.contains("count") && (*count < 1 || std::abs(*count - std::round(*count)) > SHEET_STEP_INT_TOL))
            c.badValue("stepped.count", *count, "/stepped/count");
        if (sd.contains("pitch") && *pitch <= 0) c.badValue("stepped.pitch", *pitch, "/stepped/pitch");
        if (c.hasError()) return finish(c, input);
        for (size_t i = in.model->pieces.size(); i < m.pieces.size(); ++i) {
            sheet::Piece& p = m.pieces[i];
            if (p.kind != sheet::Piece::Kind::Bend || p.feature != f.id()) continue;
            p.steps = sd.contains("pitch") ? std::max(1, int(std::ceil(p.ba / *pitch - SHEET_STEP_INT_TOL))) : int(std::round(*count));
        }
    }
    if (!ok) {
        if (ok.error().code == "KERNEL_CANCELLED" || ok.error().code.rfind("KERNEL_", 0) == 0) c.kernelError(ok.error());
        else c.error(ok.error(), errPath);
        return fail(c, input, cancelledOut);
    }
    (void)T;
    return sheetRebuild(c, input, st, cancelledOut, std::move(m));
}

EvalPtr RegenEngine::evalSheetExtrude(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut,
                                      const doc::ExtrudeData* x, const SketchEntry& se,
                                      const std::vector<const sketch::Region*>& regions, bool& handled) {
    handled = false;
    const doc::Feature& f = c.f;
    const SheetEntry& in = *input->sheet;
    if (!sheetIntact(*input)) return nullptr;
    sheet::Model m = *in.model;
    const double T = m.params.thickness;
    const double inf = 1e300;
    ExtentOptions opt;
    opt.bounds = false;
    opt.quiet = true;
    const auto ext = resolveExtent(c, *input, x->endType(), x->depth(), opt);
    if (!ext) return nullptr;
    const double D = ext->depth;
    const double sgn = x->reverse() ? -1 : 1;
    const Vec3 n = se.frame.normal.normalized();
    if (x->operation() == "cut") {
        const auto [lo, hi] = extentInterval(*ext, x->reverse());
        const auto label = [&](const std::string& id) { return f.id() + ".side(" + id + ")"; };
        const bool section = x->sheetCut() == "section" && x->end2Type().empty();
        std::vector<std::pair<const sketch::Region*, std::vector<int>>> hits;
        std::vector<sheet::SectionCut> sections;
        for (const sketch::Region* r : regions) {
            const Point3 probe = se.frame.toWorld(r->interiorPoint);
            const auto walls = sheet::wallsAlong(m, n, probe, lo + T / 2, hi - T / 2);
            if (!walls.empty()) {
                hits.push_back({r, walls});
                continue;
            }
            if (!section || in.folded.null() || sheet::wallUnder(m, n, probe)) return nullptr;
            const kernel::Profile prof = toKernelProfile(*r, se.frame);
            auto prismOf = [&](double a, double b) -> Result<kernel::OpResult> {
                kernel::Extent e;
                if (std::isinf(a) || std::isinf(b)) {
                    e.kind = std::isinf(a) && std::isinf(b) ? kernel::Extent::Kind::ThroughAllBoth : kernel::Extent::Kind::ThroughAll;
                    e.bounds = in.folded;
                    if (e.kind == kernel::Extent::Kind::ThroughAllBoth) return kernel::build(k_).extrude(prof, e, false);
                    return kernel::build(k_).extrude(translatedProfile(prof, (std::isinf(b) ? a : b) * n), e, std::isinf(a));
                }
                e.kind = kernel::Extent::Kind::Blind;
                e.depth = b - a;
                return kernel::build(k_).extrude(translatedProfile(prof, a * n), e, false);
            };
            auto tool = prismOf(lo, hi);
            if (!tool) return nullptr;
            auto parts = regionSection(k_, m, tool->shape, prof, se.frame, label, c.cancel, std::nullopt);
            if (!parts || parts->empty()) return nullptr;
            if (!std::isinf(lo) || !std::isinf(hi)) {
                const double lo2 = std::isinf(lo) ? lo : lo + T / 2, hi2 = std::isinf(hi) ? hi : hi - T / 2;
                if (hi2 - lo2 <= 0) return nullptr;
                auto inner = prismOf(lo2, hi2);
                if (!inner) return nullptr;
                auto innerParts = regionSection(k_, m, inner->shape, prof, se.frame, label, c.cancel, std::nullopt);
                if (!innerParts) return nullptr;
                double full = 0, kept = 0, length = 0;
                for (const auto& p : *parts) full += approxArea(p.region);
                for (const auto& p : *innerParts) kept += approxArea(p.region);
                for (const auto& sg : r->outer.segments) length += (sg.p2 - sg.p1).norm() + 2 * PI * sg.radius;
                if (std::abs(full - kept) > sheet::SHEET_MATCH_TOL * std::max(length, 1.0) + SHEET_AREA_REL_TOL * full) return nullptr;
            }
            for (auto& p : *parts) sections.push_back(std::move(p));
        }
        for (const auto& [r, walls] : hits)
            for (int w : walls) {
                auto rg = sheet::regionFromProfile(toKernelProfile(*r, se.frame), sheet::fold(m, w).inverse(), label);
                if (!rg) return nullptr;
                sheet::addCut(m, std::move(*rg), f.id(), w);
            }
        for (auto& p : sections) sheet::addCut(m, std::move(p.region), f.id(), p.wall);
        handled = true;
        return sheetRebuild(c, input, st, cancelledOut, std::move(m));
    }
    if ((x->operation() != "add" && x->operation() != "new") || ext->kind != kernel::Extent::Kind::Blind) return nullptr;
    std::vector<std::pair<int, sheet::Region>> tabs;
    for (const sketch::Region* r : regions) {
        std::vector<Point2> pts;
        for (const auto& sg : r->outer.segments) {
            if (sg.kind == sketch::Segment::Kind::Line) pts.push_back(sg.p1), pts.push_back(sg.p2);
            else if (sg.kind == sketch::Segment::Kind::Spline) pts.push_back(sg.start), pts.push_back(sg.end);
            else
                for (const Vec2 v : {Vec2(1, 0), Vec2(-1, 0), Vec2(0, 1), Vec2(0, -1)}) pts.push_back(sg.center + sg.radius * v);
        }
        bool found = false;
        for (size_t i = 0; i < m.pieces.size() && !found; ++i) {
            const sheet::Piece& pc = m.pieces[i];
            if (pc.kind != sheet::Piece::Kind::Wall) continue;
            const Transform3 Fi = sheet::fold(m, int(i)).inverse();
            const Vec3 nf = Fi.linear() * n;
            if (std::abs(nf.z()) > SHEET_TAB_NORMAL_TOL) continue;
            const Vec2 nxy = Vec2(nf.x(), nf.y()).normalized(), d = sgn * nxy;
            Vec2 t(-nxy.y(), nxy.x());
            const Vec3 tw = sheet::fold(m, int(i)).linear() * Vec3(t.x(), t.y(), 0);
            const double tx = tw.dot(se.frame.x);
            if (std::abs(tx) > SHEET_SIDE_SIGN_TOL ? tx < 0 : tw.dot(se.frame.y) < 0) t = -t;
            const Vec3 o = Fi * se.frame.origin;
            double u0 = inf, u1 = -inf, z0 = inf, z1 = -inf;
            for (const auto& p : pts) {
                const Vec3 q = Fi * se.frame.toWorld(p);
                const double u = t.dot(Vec2(q.x() - o.x(), q.y() - o.y()));
                u0 = std::min(u0, u), u1 = std::max(u1, u), z0 = std::min(z0, q.z()), z1 = std::max(z1, q.z());
            }
            const double tol = sheet::SHEET_MATCH_TOL;
            if (std::abs(z0) > tol || std::abs(z1 - T) > tol || u1 - u0 < sheet::SHEET_MIN_LENGTH) continue;
            auto P = [&](double u, double s) { return Point2(Vec2(o.x(), o.y()) + u * t + s * d); };
            const double um = (u0 + u1) / 2, eps = std::min(T, 0.5);
            if (!sheet::insideRegion(pc.region, P(um, -eps), tol) || sheet::insideRegion(pc.region, P(um, eps), tol)) continue;
            sheet::Region rg;
            auto ln = [&](const Point2& a, const Point2& b, const char* lab) {
                sheet::Seg s;
                s.kind = sheet::Seg::Kind::Line;
                s.a = a, s.b = b;
                s.label = f.id() + ".sheet(" + lab + ")";
                return s;
            };
            rg.outer = {ln(P(u0, 0), P(u1, 0), "x1"), ln(P(u1, 0), P(u1, D), "x2"), ln(P(u1, D), P(u0, D), "x3"), ln(P(u0, D), P(u0, 0), "x4")};
            tabs.push_back({int(i), std::move(rg)});
            found = true;
        }
        if (!found) return nullptr;
    }
    handled = true;
    double a = 0, b = 0;
    if (!x->tabLeft().empty() || !x->tabRight().empty()) {
        const auto qa = x->tabLeft().empty() ? std::optional<double>(0) : c.field(x->tabLeft(), expr::LENGTH, "/tab/left");
        const auto qb = x->tabRight().empty() ? std::optional<double>(0) : c.field(x->tabRight(), expr::LENGTH, "/tab/right");
        if (!qa || !qb) return finish(c, input);
        if (*qa < 0) c.badValue("tab.left", *qa, "/tab/left");
        if (*qb < 0) c.badValue("tab.right", *qb, "/tab/right");
        if (c.hasError()) return finish(c, input);
        a = *qa, b = *qb;
    }
    SheetCheck check;
    if (a > 0 || b > 0) check.tabsFrom = int(m.pieces.size());
    for (size_t k = 0; k < tabs.size(); ++k) {
        auto& [w, rg] = tabs[k];
        if (a > 0 || b > 0) {
            const Point2 p0 = rg.outer[0].a, p1 = rg.outer[0].b, q1 = rg.outer[1].b, q0 = rg.outer[2].b;
            const Vec2 t = (p1 - p0).normalized();
            const Point2 A = p0 - a * t, B = p1 + b * t, C = q1 + b * t, E = q0 - a * t;
            rg.outer[0].a = A, rg.outer[0].b = B, rg.outer[1].a = B, rg.outer[1].b = C;
            rg.outer[2].a = C, rg.outer[2].b = E, rg.outer[3].a = E, rg.outer[3].b = A;
        }
        sheet::addTab(m, w, std::move(rg), f.id());
    }
    return sheetRebuild(c, input, st, cancelledOut, std::move(m), check);
}

bool RegenEngine::sheetIntact(const PartState& in) {
    if (!in.sheet || !in.sheet->model || in.sheet->body.empty()) return false;
    for (const auto& b : in.bodies)
        if (b.id == in.sheet->body && b.shape == in.sheet->folded) return true;
    return false;
}

EvalPtr RegenEngine::evalSheetEdge(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut,
                                   const std::vector<SheetEdgeRef>& edges, double size, double size2, double angle, bool flip) {
    const doc::Feature& f = c.f;
    const bool isFillet = f.type() == doc::FeatureType::Fillet;
    sheet::Model m = *input->sheet->model;
    std::map<int, kernel::CanonicalTopology> topo;
    for (const auto& e : edges) {
        const kernel::Shape& sh = input->bodies.at(size_t(e.body)).shape;
        const auto ci = kernel::geometry(k_).edgeCurve(sh, e.logical);
        std::optional<sheet::CornerAt> at;
        if (ci.kind == kernel::CurveInfo::Kind::Line) at = sheet::cornerOfEdge(m, ci.p1, ci.p2);
        if (!at) {
            c.error(Error("SHEET_EDGE_NOT_THROUGH").with("name", e.name).with("ids", std::vector<std::string>{e.name}), e.path);
            return finish(c, input);
        }
        if (!topo.count(e.body)) topo[e.body] = kernel::canonicalTopology(k_, sh);
        sheet::Corner cr;
        cr.piece = at->piece;
        cr.at = at->at;
        cr.kind = isFillet ? sheet::Corner::Kind::Fillet : sheet::Corner::Kind::Chamfer;
        cr.size = size, cr.size2 = size2, cr.angle = angle, cr.flip = flip;
        const auto& le = topo.at(e.body).logicalEdges.at(size_t(e.logical));
        const Vec3 n = sheet::fold(m, at->piece).inverse().linear() * kernel::geometry(k_).faceNormalAt(sh, le.faces.first, (ci.p1 + ci.p2) / 2);
        if (Vec2(n.x(), n.y()).norm() > DEGENERATE_EPS) cr.ref = Vec2(n.x(), n.y()).normalized();
        cr.label = f.id() + (isFillet ? ".fillet(" : ".chamfer(") + e.name + ")";
        cr.edge = e.name;
        cr.feature = f.id();
        m.corners.push_back(std::move(cr));
    }
    return sheetRebuild(c, input, st, cancelledOut, std::move(m));
}

EvalPtr RegenEngine::evalSheetPattern(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut) {
    const doc::Feature& f = c.f;
    const bool mirror = f.type() == doc::FeatureType::Mirror;
    const auto ids = patternSourceIds(c);
    const auto inst = patternInstances(c, *input);
    if (!inst) return finish(c, input);
    const sheet::Model& m0 = *input->sheet->model;
    sheet::Model m = m0;
    for (const auto& [id, i] : ids)
        for (const PatternInstance& x : *inst) {
            Transform3 X = Transform3::Identity();
            X.linear() = rotationOf(x.m);
            X.translation() = x.m.t;
            const std::string label = x.label;
            auto relabel = [&](const std::string& l) { return mirror ? naming::mirrorBase(f.id(), l) : naming::copyBase(f.id(), label, l); };
            if (auto ok = sheet::copyContribution(m, m0, id, X, relabel, f.id(), label); !ok) {
                c.error(ok.error(), "/features/" + std::to_string(i));
                return finish(c, input);
            }
            for (const auto& tc : m0.toolCuts) {
                if (tc.feature != id) continue;
                auto moved = kernel::build(k_).transform(tc.shape, x.m);
                if (!moved) {
                    c.kernelError(moved.error());
                    return fail(c, input, cancelledOut);
                }
                sheet::ToolCut copy{moved->shape, {}, f.id()};
                for (const auto& b : tc.bases) copy.bases.push_back(relabel(b));
                m.toolCuts.push_back(std::move(copy));
            }
        }
    if (!mirror) {
        auto& rec = st->patterns[f.id()];
        rec.clear();
        for (const PatternInstance& x : *inst) rec.push_back({x.label, x.m});
    }
    for (const auto& [id, i] : ids) copyFeatureState(c, *input, *st, id, f.id(), *inst, mirror);
    return sheetRebuild(c, input, st, cancelledOut, std::move(m));
}

EvalPtr RegenEngine::evalSheetHole(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, bool& cancelledOut,
                                   const std::vector<std::pair<std::string, Point3>>& points, const Vec3& dir, double diameter,
                                   const SheetHoleForm& form) {
    const doc::Feature& f = c.f;
    const SheetEntry& in = *input->sheet;
    if (!sheetIntact(*input)) {
        c.error(Error("SHEET_BODY_MODIFIED"));
        return finish(c, input);
    }
    sheet::Model m = *in.model;
    const double T = m.params.thickness;
    std::vector<ThreadEntry> threads;
    for (const auto& [pid, P] : points) {
        const auto wall = sheet::wallUnder(m, dir, P);
        if (!wall) {
            c.error(Error("SHEET_CUT_NO_WALL"), "/sketch");
            return finish(c, input);
        }
        const Transform3 Fw = sheet::fold(m, *wall);
        const Vec3 q = Fw.inverse() * P;
        const Point2 at(q.x(), q.y());
        const std::string sides = f.id() + ".side(";
        sheet::addCut(m, circleRegion(at, diameter / 2, sides + "s1/" + pid + ")"), f.id(), *wall);
        const bool fromB = (Fw.linear().transpose() * dir).z() < 0;
        if (form.kind == "counterbore" || form.kind == "countersink") {
            sheet::HoleForm h;
            h.wall = *wall, h.at = at, h.fromB = fromB;
            h.kind = form.kind == "counterbore" ? sheet::HoleForm::Kind::Counterbore : sheet::HoleForm::Kind::Countersink;
            h.rHole = diameter / 2, h.rTop = form.rTop, h.depth = form.depth, h.feature = f.id();
            h.side = sides + (form.kind == "counterbore" ? "s3/" : "s5/") + pid + ")";
            h.bottom = sides + "s4/" + pid + ")";
            h.inner = sides + "s1/" + pid + ")";
            m.holeForms.push_back(std::move(h));
        } else if (form.kind == "tapped") {
            const Vec3 axis = (Fw.linear() * Vec3::UnitZ() * (fromB ? -1.0 : 1.0)).normalized();
            threads.push_back({f.id(), form.designation, true, Fw * Vec3(at.x(), at.y(), fromB ? T : 0), axis, diameter / 2, form.d,
                               form.pitch, T});
            threads.back().left = f.pattern()->def().value("hand", std::string()) == "left";
        }
    }
    auto out = sheetRebuild(c, input, st, cancelledOut, std::move(m));
    if (!threads.empty() && !c.hasError()) st->threads.insert(st->threads.end(), threads.begin(), threads.end());
    return out;
}

std::optional<double> sheetThicknessOf(const PartState& state) {
    if (!state.sheet || !state.sheet->model) return std::nullopt;
    return state.sheet->model->params.thickness;
}

}
