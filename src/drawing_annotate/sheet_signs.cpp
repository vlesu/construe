// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/sheet_signs.h"

#include "base_geom/constants.h"
#include "drawing_annotate/dimensions.h"
#include "drawing_annotate/dimension_parts.h"
#include "drawing_views/primitive_builders.h"
#include "drawing_annotate/sheet_marks.h"
#include "drawing_annotate/sheet_room.h"
#include "drawing_views/standard.h"
#include "drawing_annotate/view_pmi.h"
#include "regen/assembly_model.h"
#include "regen/rebuild.h"
#include "regen/part_queries.h"
#include "regen/connections.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "regen/names.h"

#include <algorithm>
#include <cmath>

namespace construe::drawing {

namespace {

Primitive thin(const Point2& a, const Point2& b, const std::string& role) { return makeLine(a, b, LineType::Solid, Weight::Thin, role); }

Primitive arrowHead(const Point2& tip, const Point2& dir, const std::string& role) {
    const double h = DIM_ARROW_LEN * std::tan(DIM_ARROW_ANGLE_DEG / 2 * PI / 180);
    const Point2 back = tip - DIM_ARROW_LEN * dir, nu(-dir.y(), dir.x());
    Primitive p;
    p.kind = PrimitiveKind::Polyline;
    p.closed = true;
    p.filled = true;
    p.weight = Weight::Thin;
    p.role = role;
    p.points = {tip, Point2(back + h * nu), Point2(back - h * nu)};
    return p;
}

void shelfWithText(const Point2& S, const Point2& E, const std::string& text, const std::string& role, std::vector<Primitive>& out) {
    const double L = textWidthOrEstimate(text, DIM_TEXT_HEIGHT) + 2 * SIGN_TEXT_GAP_MM;
    const double sigma = E.x() >= S.x() ? 1.0 : -1.0;
    out.push_back(thin(E, E + Point2(sigma * L, 0), role));
    out.push_back(makeText(E + Point2(sigma * L / 2, SIGN_TEXT_GAP_MM), text, DIM_TEXT_HEIGHT, "center bottom", role));
}

double shelfLength(const std::string& text) { return textWidthOrEstimate(text, DIM_TEXT_HEIGHT) + 2 * SIGN_TEXT_GAP_MM; }

std::string instanceOfFace(const naming::NameTable& t, int fi) {
    for (const auto& [path, sub] : t.subs)
        if (sub.table && fi >= sub.face0 && fi < sub.face0 + int(sub.table->faces.size())) {
            const std::string inner = instanceOfFace(*sub.table, fi - sub.face0);
            return inner.empty() ? path : path + "/" + inner;
        }
    return {};
}

}

std::optional<Point3> massCenter(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                                 const std::vector<std::optional<double>>& densities) {
    const bool weighted = densities.size() == bodies.size() &&
                          std::all_of(densities.begin(), densities.end(), [](const auto& r) { return r.has_value() && *r > 0; });
    double total = 0;
    Point3 sum = Point3::Zero();
    for (size_t i = 0; i < bodies.size(); ++i) {
        const auto mp = kernel::mass(k).massProperties(bodies[i].shape);
        const double w = mp.volume * (weighted ? *densities[i] : 1.0);
        if (!(w > 0)) continue;
        total += w;
        sum += w * regen::applyMotion(bodies[i].motion, mp.centroid);
    }
    if (!(total > 0)) return std::nullopt;
    return Point3(sum / total);
}

std::string calloutText(const HoleCalloutData& h, bool gost) {
    const std::string dia = "\xC3\x98", deep = "\xE2\x86\xA7";
    auto L = [](double v) { return formatDimensionLength(v); };
    auto depth = [&](const std::optional<double>& v) { return v ? " " + deep + L(*v) : std::string(); };
    std::string s;
    if (gost) {
        if (h.count >= 2) s = std::to_string(h.count) + " \xD0\xBE\xD1\x82\xD0\xB2. ";
        if (!h.thread.empty()) {
            s += h.thread + depth(h.threadDepth);
            if (h.depth) s += ", " + dia + L(h.diameter) + depth(h.depth);
        } else {
            s += dia + L(h.diameter) + depth(h.depth);
        }
        if (h.counterbore) s += ", \xD1\x86\xD0\xB5\xD0\xBA\xD0\xBE\xD0\xB2\xD0\xBA\xD0\xB0 " + dia + L(h.counterbore->first) + depth(h.counterbore->second);
        if (h.countersink)
            s += ", \xD0\xB7\xD0\xB5\xD0\xBD\xD0\xBA\xD0\xBE\xD0\xB2\xD0\xBA\xD0\xB0 " + dia + L(h.countersink->first) + "\xC3\x97" +
                 contract::formatDimensionAngle(h.countersink->second);
        return s;
    }
    if (h.count >= 2) s = std::to_string(h.count) + "X ";
    s += dia + L(h.diameter) + depth(h.depth);
    if (!h.thread.empty()) s += " " + h.thread + depth(h.threadDepth);
    if (h.counterbore) s += " \xE2\x8C\xB4" + dia + L(h.counterbore->first) + depth(h.counterbore->second);
    if (h.countersink) s += " \xE2\x8C\xB5" + dia + L(h.countersink->first) + " X " + contract::formatDimensionAngle(h.countersink->second);
    return s;
}

void appendViewSigns(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                     SheetGraphics& out) {
    std::optional<SheetRoom> room;
    std::vector<SheetBox> placed;
    auto shelfEnd = [&](const doc::SheetMark& m, const Point2& S, double L, double h) {
        auto box = [&](const Point2& e) {
            const double sg = e.x() >= S.x() ? 1.0 : -1.0;
            SheetBox b;
            addTo(b, e);
            addTo(b, Point2(e + Point2(sg * L, h)));
            return b;
        };
        Point2 E;
        if (m.position) {
            E = Point2((*m.position)[0], (*m.position)[1]);
        } else {
            if (!room) room = sheetRoomDuringBuild(drawing, sheet, out, &models, &d);
            E = freeLeaderEnd(*room, m.view, S, SIGN_LEADER_MM, box, placed);
        }
        placed.push_back(box(E));
        return E;
    };
    struct FacePoint {
        Point2 at{0, 0};
        Vec3 normal = Vec3::UnitZ();
    };
    auto facePoint = [&](const doc::SheetMark& m, const ViewTriad& t, const ViewPlacement& pl) -> std::optional<FacePoint> {
        auto st = viewModelState(sheet, m.view, models);
        if (!st || !*st) return std::nullopt;
        const auto af = detail::resolveAnnotationFace(models.kernel(), **st, m.source);
        if (!af) return std::nullopt;
        return FacePoint{pl.toSheet(Point2(af->anchor.dot(t.r), af->anchor.dot(t.u))), af->normal};
    };
    auto modelReady = [&](const doc::SheetMark& m) {
        auto st = viewModelState(sheet, m.view, models);
        return st && *st;
    };
    forEachViewMark(sheet, "edgeMark", out, [&](const doc::SheetMark& m, const ViewTriad& t, const ViewPlacement* pl) {
        if (!pl || !modelReady(m)) return;
        const auto fp = facePoint(m, t, *pl);
        if (!fp) return markLost(out, m, m.source);
        const Point2 S = m.target ? pl->toSheet(Point2((*m.target)[0], (*m.target)[1])) : fp->at;
        const double L = std::max(m.text.empty() ? 0.0 : shelfLength(m.text), EDGE_SIGN_MIN_SHELF_MM);
        Point2 E = shelfEnd(m, S, L, EDGE_SIGN_BAR_MM);
        if ((E - S).norm() < MARK_MIN_LEADER_MM) E = S + MARK_MIN_LEADER_MM * Point2(std::cos(PI / 4), std::sin(PI / 4));
        const std::string role = "view:" + m.view + ":sign:" + m.id;
        const double left = E.x() >= S.x() ? E.x() : E.x() - L;
        out.primitives.push_back(thin(S, E, role));
        out.primitives.push_back(arrowHead(S, Point2((S - E).normalized()), role));
        out.primitives.push_back(thin(Point2(left, E.y()), Point2(left + L, E.y()), role));
        out.primitives.push_back(thin(Point2(left, E.y()), Point2(left, E.y() + EDGE_SIGN_BAR_MM), role));
        if (!m.text.empty())
            out.primitives.push_back(
                makeText(Point2(left + SIGN_TEXT_GAP_MM, E.y() + SIGN_TEXT_GAP_MM), m.text, DIM_TEXT_HEIGHT, "left bottom", role));
        out.marks.push_back({m.id, E, {role}, S});
    });
    forEachViewMark(sheet, "centerHole", out, [&](const doc::SheetMark& m, const ViewTriad& t, const ViewPlacement* pl) {
        if (!pl || !modelReady(m)) return;
        const auto fp = facePoint(m, t, *pl);
        if (!fp) return markLost(out, m, m.source);
        const Point2 n2(fp->normal.dot(t.r), fp->normal.dot(t.u));
        if (n2.norm() < CENTER_HOLE_EDGE_ON) {
            out.warnings.push_back({m.id, Error("DRAWING_CENTER_HOLE_VIEW").with("id", m.id)});
            return;
        }
        const Point2 dir = n2.normalized(), across(-dir.y(), dir.x());
        const std::string role = "view:" + m.view + ":sign:" + m.id;
        const double c = std::cos(PI / 6), s = std::sin(PI / 6), len = CENTER_HOLE_SIGN_MM;
        const Point2 V = m.forbidden ? Point2(fp->at + CENTER_HOLE_GAP_MM * dir) : fp->at;
        out.primitives.push_back(thin(V, V + len * (c * dir + s * across), role));
        out.primitives.push_back(thin(V, V + len * (c * dir - s * across), role));
        if (m.forbidden) {
            out.primitives.push_back(thin(V - len * s * across, V + len * s * across, role));
            out.marks.push_back({m.id, V, {role}, std::nullopt});
            return;
        }
        const Point2 S = V + len * c * dir;
        const Point2 E = shelfEnd(m, S, shelfLength(m.text), DIM_TEXT_HEIGHT + SIGN_TEXT_GAP_MM);
        out.primitives.push_back(thin(S, E, role));
        shelfWithText(S, E, m.text, role, out.primitives);
        out.marks.push_back({m.id, E, {role}, S});
    });
    forEachViewMark(sheet, "holeCallout", out, [&](const doc::SheetMark& m, const ViewTriad&, const ViewPlacement* pl) {
        if (!pl || !modelReady(m)) return;
        auto h = dimdetail::holeCalloutAt(d, drawing, sheet, m.view, m.source, models, &out);
        if (!h) {
            if (h.error().code == "DRAWING_MARK_SOURCE_LOST") return markLost(out, m, m.source);
            out.errors.push_back({m.id, h.error()});
            return;
        }
        const Point2 S = h->at;
        Point2 E = shelfEnd(m, S, shelfLength(h->text), DIM_TEXT_HEIGHT + SIGN_TEXT_GAP_MM);
        if ((E - S).norm() < MARK_MIN_LEADER_MM) E = S + MARK_MIN_LEADER_MM * Point2(std::cos(PI / 4), std::sin(PI / 4));
        const std::string role = "view:" + m.view + ":sign:" + m.id;
        out.primitives.push_back(thin(S, E, role));
        out.primitives.push_back(arrowHead(S, Point2((S - E).normalized()), role));
        shelfWithText(S, E, h->text, role, out.primitives);
        out.marks.push_back({m.id, E, {role}, S});
    });
    auto densities = [&](const doc::DrawingView& base, size_t count) {
        const std::string element = regen::viewModelKeyElement(base);
        const auto keys = models.modelPartKeys(base.refFile(), element);
        const auto hosts = models.modelWeldHosts(base.refFile(), element);
        auto densityOfElement = [&](const std::string& id) -> std::optional<double> {
            const int ei = d.elementIndex(id);
            if (ei < 0) return std::nullopt;
            const auto& el = d.elements()[size_t(ei)];
            if (!el.material() || !el.material()->contains("density") || !(*el.material())["density"].is_number()) return std::nullopt;
            return (*el.material())["density"].get<double>();
        };
        std::vector<std::optional<double>> rho(count);
        if (base.refFile().empty() && keys.size() == count)
            for (size_t i = 0; i < keys.size(); ++i) {
                std::string key = keys[i];
                if (key.rfind("weld:", 0) == 0) key = i < hosts.size() ? hosts[i] : std::string();
                if (key.rfind("body:", 0) == 0) rho[i] = densityOfElement(base.refElement());
                else if (key.rfind('#', 0) == 0) rho[i] = densityOfElement(key.substr(1));
            }
        return rho;
    };
    const bool gost = drawingStandard(drawing) == font::DrawingStandard::Gost;
    forEachViewMark(sheet, "massCenter", out, [&](const doc::SheetMark& m, const ViewTriad& t, const ViewPlacement* pl) {
        if (!pl) return;
        const doc::DrawingView& base = *t.base;
        auto bodies = viewModelBodies(models, base, std::nullopt);
        if (!bodies) return;
        const auto c = massCenter(models.kernel(), *bodies, densities(base, bodies->size()));
        if (!c) return;
        const Point2 S = pl->toSheet(Point2(c->dot(t.r), c->dot(t.u)));
        const std::string role = "view:" + m.view + ":sign:" + m.id;
        const double h = MASS_CENTER_CROSS_MM / 2;
        out.primitives.push_back(thin(S - Point2(h, 0), S + Point2(h, 0), role));
        out.primitives.push_back(thin(S - Point2(0, h), S + Point2(0, h), role));
        const std::string text = gost ? "\xD0\xA6. \xD0\x9C." : "CG";
        const Point2 E = shelfEnd(m, S, shelfLength(text), DIM_TEXT_HEIGHT + SIGN_TEXT_GAP_MM);
        out.primitives.push_back(thin(S, E, role));
        shelfWithText(S, E, text, role, out.primitives);
        out.marks.push_back({m.id, E, {role}, S});
    });
    forEachViewMark(sheet, "massCenterLine", out, [&](const doc::SheetMark& m, const ViewTriad& t, const ViewPlacement* pl) {
        if (!pl) return;
        const doc::DrawingView& base = *t.base;
        auto st = viewModel(models, base);
        if (!st || !*st) return;
        auto bodies = viewModelBodies(models, base, std::nullopt);
        if (!bodies || bodies->size() != (*st)->bodies.size()) return;
        const auto line = massCenterLineGeometry(models.kernel(), **st, *bodies, densities(base, bodies->size()), m.source,
                                                 m.direction == "vertical", [&](const Point3& P) { return pl->toSheet(Point2(P.dot(t.r), P.dot(t.u))); });
        if (!line) return markLost(out, m, m.source);
        if (!line->built) return;
        const std::string role = "view:" + m.view + ":sign:" + m.id;
        out.primitives.push_back(makeLine(line->a, line->b, LineType::DashDot, Weight::Thin, role));
        const std::string text = gost ? "\xD0\x9B\xD0\xB8\xD0\xBD\xD0\xB8\xD1\x8F \xD0\xA6. \xD0\x9C." : "CG LINE";
        const Point2 E = shelfEnd(m, line->center, shelfLength(text), DIM_TEXT_HEIGHT + SIGN_TEXT_GAP_MM);
        out.primitives.push_back(thin(line->center, E, role));
        shelfWithText(line->center, E, text, role, out.primitives);
        out.marks.push_back({m.id, E, {role}, line->center});
    });
}

std::optional<MassCenterLine> massCenterLineGeometry(const kernel::Kernel& k, const regen::PartState& s,
                                                     const std::vector<kernel::PlacedShape>& bodies,
                                                     const std::vector<std::optional<double>>& densities, const std::string& instance,
                                                     bool vertical, const std::function<Point2(const Point3&)>& toSheet) {
    std::vector<bool> own(bodies.size(), false);
    for (size_t fi = 0; fi < s.names.faces.size(); ++fi) {
        const int b = s.names.faces[fi].body;
        if (b < 0 || size_t(b) >= own.size() || own[size_t(b)]) continue;
        const std::string path = instanceOfFace(s.names, int(fi));
        if (path == instance || path.rfind(instance + "/", 0) == 0) own[size_t(b)] = true;
    }
    std::vector<kernel::PlacedShape> mine;
    std::vector<std::optional<double>> rho;
    for (size_t i = 0; i < bodies.size(); ++i)
        if (own[i]) {
            mine.push_back(bodies[i]);
            rho.push_back(i < densities.size() ? densities[i] : std::nullopt);
        }
    if (mine.empty() || instance.empty()) return std::nullopt;
    MassCenterLine out;
    const auto c = massCenter(k, mine, rho);
    if (!c) return out;
    out.built = true;
    out.center = toSheet(*c);
    const Point2 dir = vertical ? Point2(0, 1) : Point2(1, 0);
    double lo = 1e300, hi = -1e300;
    for (const auto& b : mine) {
        const BBox3 box = kernel::measure(k).bbox(b.shape);
        if (box.isEmpty()) continue;
        for (int corner = 0; corner < 8; ++corner) {
            const Point3 P = regen::applyMotion(b.motion, Point3(box.corner(static_cast<BBox3::CornerType>(corner))));
            const double x = toSheet(P).dot(dir);
            lo = std::min(lo, x);
            hi = std::max(hi, x);
        }
    }
    const double at = out.center.dot(dir);
    if (!(lo <= hi)) lo = hi = at;
    out.a = out.center + (lo - at - CENTERLINE_OVERSHOOT_MM) * dir;
    out.b = out.center + (hi - at + CENTERLINE_OVERSHOOT_MM) * dir;
    return out;
}

}
