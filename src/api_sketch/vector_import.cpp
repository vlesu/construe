// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sketch/sketch.h"

#include "api/errors.h"
#include "api/theme_host.h"
#include "api_sketch/host.h"
#include "base_geom/constants.h"
#include "base_geom/spline.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "font/font.h"
#include "io_sheet/vector_file.h"
#include "kernel/tolerances.h"
#include "sketch/import.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <set>

namespace construe::api_sketch {

namespace {

using exchange::VectorCurve;
using exchange::VectorDrawing;
using exchange::VectorKind;

constexpr int IMPORT_BEZIER_MAX_POLES = 26;
constexpr int IMPORT_BOX_SAMPLES = 64;

Point2 rot(const Point2& p, double a) { return Point2(std::cos(a) * p.x() - std::sin(a) * p.y(), std::sin(a) * p.x() + std::cos(a) * p.y()); }

Point2 ellipseAt(const VectorCurve& c, double t) { return c.center + rot(Point2(c.rx * std::cos(t), c.ry * std::sin(t)), c.angle); }

double sweepOf(double a0, double a1) {
    double s = std::fmod(a1 - a0, TWO_PI);
    return s <= 0 ? s + TWO_PI : s;
}

void boxPoints(const VectorCurve& c, const std::function<void(const Point2&)>& add) {
    for (const auto& p : c.points) add(p);
    const bool arc = c.kind == VectorKind::Arc || c.kind == VectorKind::EllipseArc;
    if (c.kind == VectorKind::Circle || c.kind == VectorKind::Arc || c.kind == VectorKind::Ellipse || c.kind == VectorKind::EllipseArc) {
        VectorCurve e = c;
        if (c.kind == VectorKind::Circle || c.kind == VectorKind::Arc) e.rx = e.ry = c.r, e.angle = 0;
        const double a0 = arc ? c.a0 : 0, span = arc ? sweepOf(c.a0, c.a1) : TWO_PI;
        for (int k = 0; k <= IMPORT_BOX_SAMPLES; ++k) add(ellipseAt(e, a0 + span * k / IMPORT_BOX_SAMPLES));
    }
}

void place(VectorCurve& c, double s, double rotation, const Point2& offset) {
    auto map = [&](const Point2& p) { return Point2(rot(p * s, rotation) + offset); };
    for (auto& p : c.points) p = map(p);
    c.center = map(c.center);
    c.r *= s, c.rx *= s, c.ry *= s, c.height *= s;
    if (c.kind == VectorKind::Arc) c.a0 += rotation, c.a1 += rotation;
    if (c.kind == VectorKind::Ellipse || c.kind == VectorKind::EllipseArc || c.kind == VectorKind::Text) c.angle += rotation;
}

Result<std::vector<VectorCurve>> placed(const VectorDrawing& d, const VectorImportOptions& o, std::vector<size_t>* indices) {
    if (!(o.scale > 0) || !std::isfinite(o.scale)) return Error("API_INVALID_ARGUMENT").with("name", std::string("scale"));
    if (o.unitMm && !(*o.unitMm > 0)) return Error("API_INVALID_ARGUMENT").with("name", std::string("unitMm"));
    if (!(o.tolerance > 0)) return Error("API_INVALID_ARGUMENT").with("name", std::string("tolerance"));
    if (o.anchor != "origin" && o.anchor != "center" && o.anchor != "lowerLeft")
        return Error("API_INVALID_ARGUMENT").with("name", std::string("anchor"));
    std::set<std::string> chosen;
    if (o.layers) {
        chosen.insert(o.layers->begin(), o.layers->end());
    } else {
        chosen.insert(std::string());
        for (const auto& l : d.layers)
            if (l.visible) chosen.insert(l.name);
        for (const auto& c : d.curves) {
            bool listed = false;
            for (const auto& l : d.layers) listed = listed || l.name == c.layer;
            if (!listed) chosen.insert(c.layer);
        }
    }
    const double s = (o.unitMm ? *o.unitMm : d.unitMm) * o.scale;
    std::vector<VectorCurve> out;
    for (size_t i = 0; i < d.curves.size(); ++i) {
        if (!chosen.count(d.curves[i].layer)) continue;
        VectorCurve c = d.curves[i];
        place(c, s, o.rotation, Point2::Zero());
        out.push_back(std::move(c));
        if (indices) indices->push_back(i);
    }
    Point2 lo = Point2::Constant(std::numeric_limits<double>::infinity()), hi = -lo;
    for (const auto& c : out) boxPoints(c, [&](const Point2& p) { lo = lo.cwiseMin(p), hi = hi.cwiseMax(p); });
    Point2 shift = Point2::Zero();
    if (!out.empty() && o.anchor == "center") shift = -(lo + hi) / 2;
    if (!out.empty() && o.anchor == "lowerLeft") shift = -lo;
    for (auto& c : out) place(c, 1, 0, shift);
    double far = 0;
    for (const auto& c : out)
        boxPoints(c, [&](const Point2& p) { far = std::max({far, std::abs(p.x()), std::abs(p.y())}); });
    if (far > kernel::KERNEL_MAX_COORD) return Error("API_IMPORT_RANGE").with("value", far).with("limit", kernel::KERNEL_MAX_COORD);
    return out;
}

struct Built {
    std::vector<sketch::Entity> entities;
    std::vector<std::string> curveOf;
    std::map<std::string, int> skipped;
};

Built build(const std::vector<VectorCurve>& curves, bool construction) {
    Built b;
    int next = 1;
    auto id = [&] { return "t" + std::to_string(next++); };
    auto point = [&](const Point2& p) {
        sketch::Entity e;
        e.id = id();
        e.type = sketch::EntityType::Point;
        e.x = p.x(), e.y = p.y();
        e.construction = construction;
        b.entities.push_back(e);
        return e.id;
    };
    auto curve = [&](sketch::Entity e) {
        e.id = id();
        e.construction = construction;
        b.entities.push_back(e);
        return e.id;
    };
    const std::string fontName = font::defaultFont();
    for (const auto& c : curves) {
        sketch::Entity e;
        std::string made;
        switch (c.kind) {
            case VectorKind::Point: made = point(c.points.at(0)); break;
            case VectorKind::Line:
                e.type = sketch::EntityType::Line;
                e.p1 = point(c.points.at(0)), e.p2 = point(c.points.at(1));
                made = curve(e);
                break;
            case VectorKind::Circle:
                e.type = sketch::EntityType::Circle;
                e.center = point(c.center), e.r = c.r;
                made = curve(e);
                break;
            case VectorKind::Arc:
                e.type = sketch::EntityType::Arc;
                e.center = point(c.center);
                e.start = point(c.center + c.r * Point2(std::cos(c.a0), std::sin(c.a0)));
                e.end = point(c.center + c.r * Point2(std::cos(c.a1), std::sin(c.a1)));
                made = curve(e);
                break;
            case VectorKind::Ellipse:
            case VectorKind::EllipseArc:
                e.type = c.kind == VectorKind::Ellipse ? sketch::EntityType::Ellipse : sketch::EntityType::EllipseArc;
                e.center = point(c.center);
                e.rx = c.rx, e.ry = c.ry, e.angle = c.angle;
                if (c.kind == VectorKind::EllipseArc) e.start = point(ellipseAt(c, c.a0)), e.end = point(ellipseAt(c, c.a1));
                made = curve(e);
                break;
            case VectorKind::Bezier:
                if (c.points.size() < 2 || int(c.points.size()) > IMPORT_BEZIER_MAX_POLES) {
                    ++b.skipped["bezier:poles"];
                    break;
                }
                e.type = sketch::EntityType::Bezier;
                for (const auto& p : c.points) e.poles.push_back(point(p));
                e.weights = c.weights;
                made = curve(e);
                break;
            case VectorKind::BSpline:
            case VectorKind::FitSpline: {
                spline::Curve s;
                if (c.kind == VectorKind::FitSpline) {
                    s = c.periodic ? spline::interpolateClosed(c.points) : spline::interpolate(c.points);
                    if (s.poles.empty()) {
                        ++b.skipped["spline:fit"];
                        break;
                    }
                } else {
                    if (c.degree < 1 || c.degree > spline::SPLINE_MAX_DEGREE) {
                        ++b.skipped["spline:degree"];
                        break;
                    }
                    s.degree = c.degree, s.poles = c.points, s.weights = c.weights, s.knots = c.knots, s.mults = c.mults, s.periodic = c.periodic;
                }
                e.type = sketch::EntityType::BSpline;
                for (const auto& p : s.poles) e.poles.push_back(point(p));
                e.weights = s.weights, e.degree = s.degree, e.knots = s.knots, e.mults = s.mults, e.periodic = s.periodic;
                made = curve(e);
                break;
            }
            case VectorKind::Text:
                e.type = sketch::EntityType::Text;
                e.center = point(c.points.at(0));
                e.text = c.text, e.height = c.height, e.angle = c.angle, e.font = fontName;
                made = curve(e);
                break;
        }
        b.curveOf.push_back(made);
    }
    return b;
}

Json items(const sketch::ImportGlue& g, bool fix) {
    Json out = Json::array();
    for (const auto& e : g.entities) out.push_back(doc::entityToJsonValue(e));
    for (const auto& [a, b] : g.coincident) out.push_back(Json{{"type", "coincident"}, {"refs", {a, b}}});
    for (const auto& [a, b] : g.tangent) out.push_back(Json{{"type", "tangent"}, {"refs", {a, b}}});
    if (fix) {
        std::set<std::string> moved;
        for (const auto& [a, b] : g.coincident) moved.insert(b);
        for (const auto& e : g.entities)
            if (e.type == sketch::EntityType::Point && !moved.count(e.id))
                out.push_back(Json{{"type", "fix"}, {"refs", {e.id}}, {"target", {e.x, e.y}}});
    }
    return out;
}

std::vector<Point2> polyline(const VectorCurve& c) {
    std::vector<Point2> out;
    switch (c.kind) {
        case VectorKind::Line: return c.points;
        case VectorKind::Point:
        case VectorKind::Text: return {c.points.at(0)};
        case VectorKind::Bezier:
        case VectorKind::BSpline:
        case VectorKind::FitSpline: {
            spline::Curve s;
            if (c.kind == VectorKind::FitSpline) {
                s = c.periodic ? spline::interpolateClosed(c.points) : spline::interpolate(c.points);
            } else if (c.kind == VectorKind::Bezier) {
                s.degree = int(c.points.size()) - 1, s.poles = c.points, s.weights = c.weights;
                s.knots = {0, 1}, s.mults = {int(c.points.size()), int(c.points.size())};
            } else {
                s.degree = c.degree, s.poles = c.points, s.weights = c.weights, s.knots = c.knots, s.mults = c.mults, s.periodic = c.periodic;
            }
            if (s.poles.empty() || s.degree < 1 || s.degree > spline::SPLINE_MAX_DEGREE) return c.points;
            const spline::Flat f = spline::expand(s);
            for (int k = 0; k <= IMPORT_BOX_SAMPLES; ++k) out.push_back(spline::eval(f, f.a + (f.b - f.a) * k / IMPORT_BOX_SAMPLES));
            return out;
        }
        default: break;
    }
    boxPoints(c, [&](const Point2& p) { out.push_back(p); });
    return out;
}

std::optional<VectorCurve> curveOf(const sketch::SketchData& d, const sketch::Entity& e) {
    auto P = [&](const std::string& id) {
        const auto* p = d.findEntity(id);
        return p ? Point2(p->x, p->y) : Point2::Zero();
    };
    auto angle = [](const Point2& v) {
        const double a = std::atan2(v.y(), v.x());
        return a < 0 ? a + TWO_PI : a;
    };
    VectorCurve c;
    switch (e.type) {
        case sketch::EntityType::Line: c.kind = VectorKind::Line, c.points = {P(e.p1), P(e.p2)}; return c;
        case sketch::EntityType::Circle: c.kind = VectorKind::Circle, c.center = P(e.center), c.r = e.r; return c;
        case sketch::EntityType::Arc:
            c.kind = VectorKind::Arc, c.center = P(e.center), c.r = (P(e.start) - c.center).norm();
            c.a0 = angle(P(e.start) - c.center), c.a1 = angle(P(e.end) - c.center);
            return c;
        case sketch::EntityType::Ellipse:
        case sketch::EntityType::EllipseArc: {
            c.kind = e.type == sketch::EntityType::Ellipse ? VectorKind::Ellipse : VectorKind::EllipseArc;
            c.center = P(e.center), c.rx = e.rx, c.ry = e.ry, c.angle = e.angle;
            auto param = [&](const Point2& p) {
                const Point2 l = rot(p - c.center, -e.angle);
                return angle(Point2(l.x() / e.rx, l.y() / e.ry));
            };
            if (c.kind == VectorKind::EllipseArc) c.a0 = param(P(e.start)), c.a1 = param(P(e.end));
            return c;
        }
        case sketch::EntityType::Bezier:
            c.kind = VectorKind::Bezier;
            for (const auto& p : e.poles) c.points.push_back(P(p));
            c.weights = e.weights;
            return c;
        case sketch::EntityType::BSpline:
            c.kind = VectorKind::BSpline;
            for (const auto& p : e.poles) c.points.push_back(P(p));
            c.weights = e.weights, c.degree = e.degree, c.knots = e.knots, c.mults = e.mults, c.periodic = e.periodic;
            return c;
        case sketch::EntityType::Text:
            c.kind = VectorKind::Text, c.points = {P(e.center)}, c.text = e.text, c.height = e.height, c.angle = e.angle;
            return c;
        default: return std::nullopt;
    }
}

}

Result<VectorFileInfo> Sketch::vectorFileInfo(const std::string& path) const {
    auto d = exchange::readVectorFile(path);
    if (!d) return d.error();
    VectorFileInfo info;
    info.unitMm = d->unitMm;
    info.unitsFromFile = d->unitsFromFile;
    info.skipped = d->skipped;
    info.curves = int(d->curves.size());
    std::map<std::string, int> counts;
    for (const auto& c : d->curves) ++counts[c.layer];
    for (const auto& l : d->layers) info.layers.push_back({l.name, l.visible, counts[l.name]});
    for (const auto& [name, n] : counts) {
        bool listed = false;
        for (const auto& l : info.layers) listed = listed || l.name == name;
        if (!listed) info.layers.push_back({name, true, n});
    }
    Point2 lo = Point2::Constant(std::numeric_limits<double>::infinity()), hi = -lo;
    for (const auto& c : d->curves) boxPoints(c, [&](const Point2& p) { lo = lo.cwiseMin(p), hi = hi.cwiseMax(p); });
    if (!d->curves.empty()) info.box = {lo.x(), lo.y(), hi.x(), hi.y()};
    return info;
}

Result<std::vector<std::vector<Point2>>> Sketch::vectorImportPreview(const std::string& path, const VectorImportOptions& options) const {
    auto d = exchange::readVectorFile(path);
    if (!d) return d.error();
    auto cs = placed(*d, options, nullptr);
    if (!cs) return cs.error();
    std::vector<std::vector<Point2>> out;
    for (const auto& c : *cs) out.push_back(polyline(c));
    return out;
}

Result<VectorImportResult> Sketch::importVectorFile(const std::string& path, const VectorImportOptions& options,
                                                    const std::optional<Json>& plane) {
    SketchHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s.error();
    const doc::Element& active = h.doc().active();
    if (active.kind() != "part") return Error("API_NOT_PART").with("id", active.id());
    if (!h.ctx_ && !plane) return Error("API_NO_SKETCH_CONTEXT");
    auto d = exchange::readVectorFile(path);
    if (!d) return d.error();
    std::vector<size_t> indices;
    auto cs = placed(*d, options, &indices);
    if (!cs) return cs.error();
    Built b = build(*cs, options.construction);
    std::map<size_t, size_t> fileToPlaced;
    for (size_t k = 0; k < indices.size(); ++k) fileToPlaced[indices[k]] = k;
    std::vector<std::pair<std::string, std::string>> tangents;
    if (options.tangents)
        for (const auto& [a, b2] : d->tangents) {
            const auto ia = fileToPlaced.find(a), ib = fileToPlaced.find(b2);
            if (ia == fileToPlaced.end() || ib == fileToPlaced.end()) continue;
            const std::string ea = b.curveOf[ia->second], eb = b.curveOf[ib->second];
            if (!ea.empty() && !eb.empty()) tangents.emplace_back(ea, eb);
        }
    const sketch::ImportGlue g = sketch::glueImport(b.entities, tangents, options.tolerance);
    const Json add = items(g, options.fix);
    VectorImportResult result;
    result.duplicates = g.duplicates;
    result.coincident = int(g.coincident.size());
    result.tangent = int(g.tangent.size());
    result.skipped = d->skipped;
    for (const auto& [k, n] : b.skipped) result.skipped[k] += n;
    std::set<std::string> curves;
    for (const auto& e : g.entities)
        if (e.type != sketch::EntityType::Point) curves.insert(e.id);
    auto done = h.inGroup<VectorImportResult>("undo.importVectors", [&]() -> Result<VectorImportResult> {
        std::string sketchId;
        if (h.ctx_) {
            sketchId = *h.ctx_;
        } else {
            auto made = h.createSketch(*plane);
            if (!made) return made.error();
            sketchId = *made;
        }
        VectorImportResult r = result;
        r.sketch = sketchId;
        if (add.empty()) return r;
        auto ids = SketchHost(*s_).sketchAdd(add);
        if (!ids) return ids.error();
        for (const auto& [tmp, perm] : *ids)
            if (curves.count(tmp)) r.entities.push_back(perm);
        std::sort(r.entities.begin(), r.entities.end());
        return r;
    });
    return done;
}

Status Sketch::exportSketchVectors(const std::string& sketchId, const std::string& path) const {
    const SketchHost h(*s_);
    const doc::FeaturePtr f = h.doc().active().find(sketchId);
    if (!f) return notFound(sketchId);
    if (!f->sketchData()) return Error("API_NOT_SKETCH").with("id", sketchId);
    const sketch::SketchData& d = *f->sketchData();
    std::vector<VectorCurve> curves;
    for (const auto& e : d.entities) {
        if (e.construction) continue;
        if (auto c = curveOf(d, e)) curves.push_back(std::move(*c));
    }
    return exchange::writeVectorFile(path, curves);
}

}
