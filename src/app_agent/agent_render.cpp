// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_agent/agent_render.h"
#include "app_agent/agent_sheet.h"

#include "api/core.h"
#include "api_features/features.h"
#include "api_sketch/sketch.h"
#include "api_net/queries.h"
#include "app_widgets/theme.h"
#include "app_sketch/curves.h"
#include "app_view/camera.h"
#include "app_view/scene.h"
#include "app_widgets/text_box_api.h"
#include "doc/model.h"
#include "sketch/data.h"
#include "sketch/sketch3d.h"

#include <QBuffer>
#include <QImage>
#include <QPainter>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <vector>

namespace construe::app {

namespace {

constexpr int CURVE_SEGMENTS = 96;

std::vector<std::vector<Point2>> sketchEntityPolylines(const sketch::Entity& e, const sketch::SolvedState& st, const sketch::SketchData* s = nullptr) {
    std::vector<std::vector<Point2>> out;
    auto P = [&](const std::string& pid) {
        auto it = st.points.find(pid);
        return it != st.points.end() ? it->second : Point2::Zero();
    };
    auto add = [&](std::vector<Point2> pl) {
        if (pl.size() >= 2) out.push_back(std::move(pl));
    };
    if (e.type == sketch::EntityType::Line) add({P(e.p1), P(e.p2)});
    if (e.type == sketch::EntityType::Text)
        for (const auto& pl : s ? sketchTextPolylines(*s, e, st) : textPolylines(e, P(e.center))) add(pl);
    if (sketch::isEllipseType(e.type)) {
        auto it = st.ellipses.find(e.id);
        const auto sh = it != st.ellipses.end() ? it->second : sketch::SolvedState::EllipseShape{e.rx, e.ry, e.angle};
        add(e.type == sketch::EntityType::EllipseArc ? ellipseArcPolyline(P(e.center), sh, P(e.start), P(e.end), CURVE_SEGMENTS)
                                                     : ellipsePolyline(P(e.center), sh, CURVE_SEGMENTS));
    }
    if (e.type == sketch::EntityType::Bezier || e.type == sketch::EntityType::BSpline) add(splinePolyline(e, P));
    if (e.type == sketch::EntityType::Circle || e.type == sketch::EntityType::Arc) {
        const Point2 c = P(e.center);
        double r = e.r, a0 = 0, a1 = 2 * std::numbers::pi;
        if (auto it = st.radii.find(e.id); it != st.radii.end()) r = it->second;
        if (e.type == sketch::EntityType::Arc) {
            const Point2 s0 = P(e.start) - c, s1 = P(e.end) - c;
            r = s0.norm();
            a0 = std::atan2(s0.y(), s0.x());
            a1 = std::atan2(s1.y(), s1.x());
            if (a1 <= a0) a1 += 2 * std::numbers::pi;
        }
        std::vector<Point2> pl;
        for (int i = 0; i <= CURVE_SEGMENTS; ++i) {
            const double a = a0 + (a1 - a0) * i / CURVE_SEGMENTS;
            pl.push_back(c + Point2(r * std::cos(a), r * std::sin(a)));
        }
        add(pl);
    }
    return out;
}

using Json = construe::Json;

Error invalid(const std::string& detail, const std::string& path) {
    Error e("API_INVALID_PARAMS");
    e.with("detail", detail);
    e.path = path;
    return e;
}

std::optional<QVector3D> vec3(const Json& j) {
    if (!j.is_array() || j.size() != 3 || !j[0].is_number() || !j[1].is_number() || !j[2].is_number()) return std::nullopt;
    return QVector3D(float(j[0].get<double>()), float(j[1].get<double>()), float(j[2].get<double>()));
}

Json vecJson(const QVector3D& v) { return Json::array({v.x(), v.y(), v.z()}); }

constexpr int SKETCH3D_CURVE_SAMPLES = 32;

std::string png(const QImage& img) {
    QByteArray bytes;
    QBuffer buf(&bytes);
    if (!buf.open(QIODevice::WriteOnly)) return {};
    img.save(&buf, "PNG");
    return bytes.toBase64().toStdString();
}

Result<Camera> cameraOf(const Json& view) {
    Camera c;
    c.setStandard(StandardView::Iso);
    if (view.is_null()) return c;
    if (view.is_string()) {
        static const std::map<std::string, StandardView> names = {{"front", StandardView::Front}, {"back", StandardView::Back},
                                                                 {"left", StandardView::Left},   {"right", StandardView::Right},
                                                                 {"top", StandardView::Top},     {"bottom", StandardView::Bottom},
                                                                 {"iso", StandardView::Iso}};
        const auto it = names.find(view.get<std::string>());
        if (it == names.end()) return invalid("view is front, back, top, bottom, left, right, iso or {direction, up, orbit}", "/view");
        c.setStandard(it->second);
        return c;
    }
    if (!view.is_object()) return invalid("view is a name or an object", "/view");
    QVector3D dir = c.direction;
    if (view.contains("orbit")) {
        const Json& o = view["orbit"];
        if (!o.is_array() || o.size() != 2 || !o[0].is_number() || !o[1].is_number()) return invalid("orbit is [azimuth, elevation] degrees", "/view/orbit");
        const double az = o[0].get<double>() * std::numbers::pi / 180, el = o[1].get<double>() * std::numbers::pi / 180;
        dir = -QVector3D(float(std::cos(el) * std::sin(az)), float(std::sin(el)), float(std::cos(el) * std::cos(az)));
    } else if (view.contains("direction")) {
        const auto d = vec3(view["direction"]);
        if (!d || d->length() == 0) return invalid("direction is [x, y, z]", "/view/direction");
        dir = d->normalized();
    }
    QVector3D up(0, 1, 0);
    if (view.contains("up")) {
        const auto u = vec3(view["up"]);
        if (!u || u->length() == 0) return invalid("up is [x, y, z]", "/view/up");
        up = u->normalized();
    }
    if (QVector3D::crossProduct(dir, up).length() < 1e-6) up = std::abs(dir.z()) < 0.9f ? QVector3D(0, 0, 1) : QVector3D(1, 0, 0);
    up = (up - dir * QVector3D::dotProduct(up, dir)).normalized();
    c.direction = dir.normalized();
    c.up = up;
    return c;
}

Result<Json> renderSheet(api::Session& s, const std::string& sheet, int w, int h) {
    auto img = sheetImage(s, sheet, w, h);
    if (!img) return img.error();
    return Json{{"png", png(*img)}, {"width", w}, {"height", h}, {"view", {{"sheet", sheet}}}};
}

enum class Style { ShadedEdges, Shaded, Textured, HiddenRemoved, HiddenDashed, Wireframe };

Result<Style> styleOf(const Json& j) {
    if (j.is_null()) return Style::ShadedEdges;
    static const std::map<std::string, Style> names = {{"shadedEdges", Style::ShadedEdges},     {"shaded", Style::Shaded},
                                                       {"textured", Style::Textured},           {"hiddenRemoved", Style::HiddenRemoved},
                                                       {"hiddenDashed", Style::HiddenDashed}, {"wireframe", Style::Wireframe}};
    const auto it = j.is_string() ? names.find(j.get<std::string>()) : names.end();
    if (it == names.end()) {
        std::vector<std::string> allowed;
        for (const auto& [n, st] : names) allowed.push_back(n);
        return invalid("style is a style of the window", "/style").with("allowed", allowed);
    }
    return it->second;
}

Result<std::vector<std::string>> namesOf(const Json& params, const char* key) {
    std::vector<std::string> out;
    if (!params.contains(key)) return out;
    const Json& j = params[key];
    if (!j.is_array()) return invalid(std::string(key) + " is a list of names", std::string("/") + key);
    for (const auto& x : j) {
        if (!x.is_string()) return invalid(std::string(key) + " is a list of names", std::string("/") + key);
        out.push_back(x.get<std::string>());
    }
    return out;
}

struct Line {
    std::vector<QVector3D> points;
    QColor color;
};

struct Part {
    bool whole = false;
    std::set<std::string> faces, edges;
};

Part partOf(const DrawBody& b, const std::vector<std::string>& names) {
    Part p;
    const std::string& body = b.mesh.bodyId;
    const size_t slash = body.rfind('/');
    const std::string path = slash == std::string::npos ? std::string() : body.substr(0, slash);
    for (const auto& n : names) {
        if (n == body || (!n.empty() && body.rfind(n + "/", 0) == 0)) {
            p.whole = true;
            continue;
        }
        std::string local = n;
        if (!path.empty()) {
            if (n.rfind(path + "/", 0) != 0) continue;
            local = n.substr(path.size() + 1);
        }
        for (const auto& fr : b.mesh.faceRanges)
            if (fr.name == local) p.faces.insert(local);
        for (const auto& e : b.mesh.edges)
            if (e.name == local) p.edges.insert(local);
    }
    return p;
}

QColor blend(const QColor& under, const QColor& over, double alpha) {
    return QColor::fromRgbF(float(under.redF() * (1 - alpha) + over.redF() * alpha), float(under.greenF() * (1 - alpha) + over.greenF() * alpha),
                            float(under.blueF() * (1 - alpha) + over.blueF() * alpha));
}

}

}

namespace construe::app_agent {

using namespace construe::app;

Result<Json> renderForAgent(api::Session& s, const Json& params) {
    int w = AGENT_IMAGE_WIDTH, h = AGENT_IMAGE_HEIGHT;
    if (params.contains("size")) {
        const Json& z = params["size"];
        if (!z.is_array() || z.size() != 2 || !z[0].is_number_integer() || !z[1].is_number_integer() || z[0].get<int>() < 16 || z[1].get<int>() < 16)
            return invalid("size is [width, height] pixels", "/size");
        w = z[0].get<int>(), h = z[1].get<int>();
        const double k = std::min(1.0, double(AGENT_IMAGE_MAX) / std::max(w, h));
        w = std::max(16, int(w * k)), h = std::max(16, int(h * k));
    }
    if (params.contains("sheet")) {
        if (!params["sheet"].is_string()) return invalid("sheet is a sheet ID", "/sheet");
        return renderSheet(s, params["sheet"].get<std::string>(), w, h);
    }
    auto cam = cameraOf(params.value("view", Json()));
    if (!cam) return cam.error();
    const auto style = styleOf(params.value("style", Json()));
    if (!style) return style.error();
    const auto highlight = namesOf(params, "highlight");
    if (!highlight) return highlight.error();
    const auto fitNames = namesOf(params, "fit");
    if (!fitNames) return fitNames.error();
    Camera c = *cam;
    c.viewport = QSize(w, h);
    std::optional<QVector3D> cutPoint, cutNormal;
    if (params.contains("section")) {
        const Json& sec = params["section"];
        if (sec.is_object()) {
            cutPoint = vec3(sec.value("point", Json()));
            cutNormal = vec3(sec.value("normal", Json()));
        }
        if (!cutPoint || !cutNormal || cutNormal->length() == 0) return invalid("section is {point, normal}", "/section");
        *cutNormal = cutNormal->normalized();
    }
    double modelDiag = 1;
    if (const Json box = api_net::metrics(s).value("bbox", Json()); box.is_array()) {
        const auto lo = vec3(box[0]), hi = vec3(box[1]);
        if (lo && hi) modelDiag = std::max(1.0, double((*hi - *lo).length()));
    }
    SceneRequest r;
    r.revision = api::core(s).revision();
    r.mmPerPx = modelDiag / std::max(1, std::min(w, h));
    const SceneContent scene = buildScene(s, r);
    std::vector<Line> lines;
    auto q3 = [](const Point3& p) { return QVector3D(float(p.x()), float(p.y()), float(p.z())); };
    const auto model = api::core(s).document().document;
    const auto result = api::core(s).regenResult();
    for (const auto& id : api_features::of(s).visibleSketches()) {
        const auto f = model ? model->active().find(id) : nullptr;
        if (!f) continue;
        if (f->type() == doc::FeatureType::Sketch3d) {
            if (!result || !result->final) continue;
            const auto it = result->final->sketches.find(id);
            if (it == result->final->sketches.end() || !it->second.space) continue;
            for (const auto& cv : it->second.space->curves) {
                if (cv.construction) continue;
                Line l{{}, COLOR_SK_UNDER.color};
                for (int k = 0; k <= SKETCH3D_CURVE_SAMPLES; ++k) l.points.push_back(q3(sketch3d::curvePoint(cv, double(k) / SKETCH3D_CURVE_SAMPLES)));
                lines.push_back(std::move(l));
            }
            continue;
        }
        auto st = api_sketch::of(s).sketchState(id);
        if (!st || !f->sketchData()) continue;
        for (const auto& e : f->sketchData()->entities) {
            if (e.construction || e.type == sketch::EntityType::Point || e.type == sketch::EntityType::Projected) continue;
            for (const auto& pl : sketchEntityPolylines(e, st->result.state, f->sketchData())) {
                Line l{{}, COLOR_SK_UNDER.color};
                for (const auto& pt : pl) l.points.push_back(q3(st->frame.toWorld(pt)));
                lines.push_back(std::move(l));
            }
        }
    }
    const float half = float(std::max(scene.planeHalf, 1.0));
    for (const auto& pl : scene.refPlanes) {
        const QVector3D cx = q3(pl.frame.toWorld(Point2(0, 0))), ux = q3(pl.frame.toWorld(Point2(1, 0))) - cx, uy = q3(pl.frame.toWorld(Point2(0, 1))) - cx;
        const QVector3D o = pl.center;
        lines.push_back({{o - ux * half - uy * half, o + ux * half - uy * half, o + ux * half + uy * half, o - ux * half + uy * half, o - ux * half - uy * half},
                         COLOR_PLANE_BORDER.color});
    }
    for (const auto& a : scene.refAxes) lines.push_back({{a.point - a.dir * half, a.point + a.dir * half}, COLOR_AXIS_REF.color});
    for (const auto& p : scene.refPoints) {
        const float k = half / 10;
        lines.push_back({{p.point - QVector3D(k, 0, 0), p.point + QVector3D(k, 0, 0)}, COLOR_AXIS_REF.color});
        lines.push_back({{p.point - QVector3D(0, k, 0), p.point + QVector3D(0, k, 0)}, COLOR_AXIS_REF.color});
        lines.push_back({{p.point - QVector3D(0, 0, k), p.point + QVector3D(0, 0, k)}, COLOR_AXIS_REF.color});
    }
    for (const auto& cs : scene.csys) {
        const float k = half / 3;
        lines.push_back({{cs.origin, cs.origin + cs.x * k}, COLOR_AXIS_X.color});
        lines.push_back({{cs.origin, cs.origin + cs.y * k}, COLOR_AXIS_Y.color});
        lines.push_back({{cs.origin, cs.origin + cs.z * k}, COLOR_AXIS_Z.color});
    }
    for (const auto& cv : scene.curves) lines.push_back({cv.points, COLOR_PARAM_CURVE.color});
    for (const auto& wl : scene.weldLines)
        for (const auto& pl : wl.polylines) lines.push_back({pl, COLOR_WELD_BODY.color});
    for (const auto& pl : scene.nested.sketchLines) lines.push_back({pl, COLOR_SK_UNDER.color});
    for (const auto& a : scene.nested.axes) lines.push_back({{a.point - a.dir * half, a.point + a.dir * half}, COLOR_AXIS_REF.color});
    QVector3D lo(std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max());
    QVector3D hi = -lo;
    auto extend = [&](const QVector3D& p) {
        lo = QVector3D(std::min(lo.x(), p.x()), std::min(lo.y(), p.y()), std::min(lo.z(), p.z()));
        hi = QVector3D(std::max(hi.x(), p.x()), std::max(hi.y(), p.y()), std::max(hi.z(), p.z()));
    };
    auto vertex = [](const exchange::BodyMesh& m, uint32_t i) { return QVector3D(m.positions[3 * i], m.positions[3 * i + 1], m.positions[3 * i + 2]); };
    std::vector<Part> lit(scene.bodies.size());
    for (size_t bi = 0; bi < scene.bodies.size(); ++bi) {
        const DrawBody& b = scene.bodies[bi];
        lit[bi] = partOf(b, *highlight);
        if (fitNames->empty()) {
            for (size_t i = 0; i + 2 < b.mesh.positions.size(); i += 3) extend(QVector3D(b.mesh.positions[i], b.mesh.positions[i + 1], b.mesh.positions[i + 2]));
            continue;
        }
        const Part f = partOf(b, *fitNames);
        for (const auto& fr : b.mesh.faceRanges)
            if (f.whole || f.faces.count(fr.name))
                for (uint32_t t = fr.firstTriangle; t < fr.firstTriangle + fr.count; ++t)
                    for (int k = 0; k < 3; ++k) extend(vertex(b.mesh, b.mesh.triangles[3 * t + uint32_t(k)]));
        for (const auto& e : b.mesh.edges)
            if (f.whole || f.edges.count(e.name))
                for (const auto& pl : e.polylines)
                    for (size_t i = 0; i + 2 < pl.size(); i += 3) extend(QVector3D(pl[i], pl[i + 1], pl[i + 2]));
    }
    if (fitNames->empty())
        for (const auto& l : lines)
            for (const auto& p : l.points) extend(p);
    const bool any = lo.x() <= hi.x();
    if (!fitNames->empty() && !any) return Error("API_NOT_FOUND").with("id", fitNames->front());
    if (any) c.fit(lo, hi);
    const double diag = any ? std::max(double((hi - lo).length()), 1e-3) : 1.0;
    double sceneDiag = diag;
    if (fitNames->empty()) sceneDiag = diag;
    else
        for (const auto& b : scene.bodies)
            for (size_t i = 0; i + 2 < b.mesh.positions.size(); i += 3)
                sceneDiag = std::max(sceneDiag, 2.0 * double((QVector3D(b.mesh.positions[i], b.mesh.positions[i + 1], b.mesh.positions[i + 2]) - c.center).length()));
    c.depthRange = std::max(sceneDiag, 1.0);
    QImage img(w, h, QImage::Format_ARGB32);
    QPainter bg(&img);
    QLinearGradient grad(0, 0, 0, h);
    grad.setColorAt(0, COLOR_BG_TOP.color);
    grad.setColorAt(1, COLOR_BG_BOTTOM.color);
    bg.fillRect(img.rect(), grad);
    bg.end();
    std::vector<float> zbuf(size_t(w) * size_t(h), std::numeric_limits<float>::max());
    auto beyond = [&](const QVector3D& p) { return cutPoint && QVector3D::dotProduct(p - *cutPoint, *cutNormal) > 0; };
    const bool fill = *style != Style::Wireframe;
    const bool lightless = *style == Style::HiddenRemoved || *style == Style::HiddenDashed;
    const QVector3D toViewer = -c.direction;
    const QVector3D light = (toViewer + c.up * float(AGENT_LIGHT_UP) + c.right() * float(AGENT_LIGHT_RIGHT)).normalized();
    for (int pass = 0; pass < 2 && fill; ++pass)
        for (size_t bi = 0; bi < scene.bodies.size(); ++bi) {
            const DrawBody& b = scene.bodies[bi];
            const bool transparent = b.alpha < 1.0f;
            if (transparent != (pass == 1)) continue;
            const auto& m = b.mesh;
            for (const auto& fr : m.faceRanges) {
                QColor base = lightless ? COLOR_HLR_FACE.color : b.color;
                if (!lightless)
                    if (auto fc = b.faceColors.find(fr.name); fc != b.faceColors.end()) base = fc->second;
                const bool selected = lit[bi].whole || lit[bi].faces.count(fr.name);
                for (uint32_t t = fr.firstTriangle; t < fr.firstTriangle + fr.count; ++t) {
                    const uint32_t i0 = m.triangles[3 * t], i1 = m.triangles[3 * t + 1], i2 = m.triangles[3 * t + 2];
                    const QVector3D a = vertex(m, i0), bb = vertex(m, i1), cc = vertex(m, i2);
                    if (beyond((a + bb + cc) / 3)) continue;
                    QVector3D flat = QVector3D::crossProduct(bb - a, cc - a);
                    if (flat.length() == 0) continue;
                    flat.normalize();
                    auto normal = [&](uint32_t i) {
                        if (m.normals.size() < 3 * size_t(i) + 3) return flat;
                        const QVector3D n(m.normals[3 * i], m.normals[3 * i + 1], m.normals[3 * i + 2]);
                        return n.length() > 0 ? n.normalized() : flat;
                    };
                    const QVector3D n0 = normal(i0), n1 = normal(i1), n2 = normal(i2);
                    double d0, d1, d2;
                    const QPointF p0 = c.project(a, &d0), p1 = c.project(bb, &d1), p2 = c.project(cc, &d2);
                    const double area = (p1.x() - p0.x()) * (p2.y() - p0.y()) - (p2.x() - p0.x()) * (p1.y() - p0.y());
                    if (std::abs(area) < 1e-12) continue;
                    const int x0 = std::max(0, int(std::floor(std::min({p0.x(), p1.x(), p2.x()})))), x1 = std::min(w - 1, int(std::ceil(std::max({p0.x(), p1.x(), p2.x()}))));
                    const int y0 = std::max(0, int(std::floor(std::min({p0.y(), p1.y(), p2.y()})))), y1 = std::min(h - 1, int(std::ceil(std::max({p0.y(), p1.y(), p2.y()}))));
                    for (int y = y0; y <= y1; ++y)
                        for (int x = x0; x <= x1; ++x) {
                            const double px = x + 0.5, py = y + 0.5;
                            const double w0 = ((p1.x() - px) * (p2.y() - py) - (p2.x() - px) * (p1.y() - py)) / area;
                            const double w1 = ((p2.x() - px) * (p0.y() - py) - (p0.x() - px) * (p2.y() - py)) / area;
                            const double w2 = 1 - w0 - w1;
                            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                            const float z = float(w0 * d0 + w1 * d1 + w2 * d2);
                            float& zb = zbuf[size_t(y) * size_t(w) + size_t(x)];
                            if (z >= zb) continue;
                            QColor col = base;
                            if (!lightless) {
                                QVector3D n = (n0 * float(w0) + n1 * float(w1) + n2 * float(w2)).normalized();
                                if (QVector3D::dotProduct(n, toViewer) < 0) n = -n;
                                const double lambert = std::max(0.0, double(QVector3D::dotProduct(n, light)));
                                const double k = AMBIENT + (1 - AMBIENT) * lambert;
                                col = QColor::fromRgbF(float(std::min(1.0, base.redF() * k)), float(std::min(1.0, base.greenF() * k)), float(std::min(1.0, base.blueF() * k)));
                            }
                            if (selected) col = blend(col, COLOR_SELECTED.color, FACE_SELECTED_ALPHA);
                            if (transparent) {
                                col = blend(QColor(img.pixel(x, y)), col, b.alpha);
                            } else {
                                zb = z;
                            }
                            img.setPixel(x, y, col.rgb());
                        }
                }
            }
        }
    const double depthTol = std::max(AGENT_EDGE_DEPTH_TOL * diag, AGENT_EDGE_DEPTH_PX * c.mmPerPx()) / (2 * c.depthRange);
    const bool edges = *style != Style::Shaded;
    auto drawLine = [&](const QVector3D& a, const QVector3D& bb, const QColor& visible, std::optional<QColor> hidden, int width, double& dashAt) {
        if (beyond((a + bb) / 2)) return;
        double da, db;
        const QPointF pa = c.project(a, &da), pb = c.project(bb, &db);
        const double len = std::hypot(pb.x() - pa.x(), pb.y() - pa.y());
        const int steps = std::max(1, int(std::ceil(std::max(std::abs(pb.x() - pa.x()), std::abs(pb.y() - pa.y())))));
        for (int k = 0; k <= steps; ++k) {
            const double t = double(k) / steps;
            const double along = dashAt + t * len;
            const int x = int(pa.x() + (pb.x() - pa.x()) * t), y = int(pa.y() + (pb.y() - pa.y()) * t);
            const float z = float(da + (db - da) * t);
            for (int ox = 0; ox < width; ++ox)
                for (int oy = 0; oy < width; ++oy) {
                    const int xx = x + ox, yy = y + oy;
                    if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
                    const bool seen = !fill || z <= zbuf[size_t(yy) * size_t(w) + size_t(xx)] + float(depthTol);
                    if (seen) img.setPixel(xx, yy, visible.rgb());
                    else if (hidden && std::fmod(along, double(HIDDEN_DASH_ON_PX + HIDDEN_DASH_OFF_PX)) < HIDDEN_DASH_ON_PX && ox == 0 && oy == 0)
                        img.setPixel(xx, yy, hidden->rgb());
                }
        }
        dashAt += len;
    };
    for (size_t bi = 0; bi < scene.bodies.size(); ++bi) {
        const DrawBody& b = scene.bodies[bi];
        for (const auto& ed : b.mesh.edges) {
            const bool selected = lit[bi].whole || lit[bi].edges.count(ed.name);
            if (!edges && !selected) continue;
            const QColor color = selected ? COLOR_SELECTED.color : b.edgeColor.value_or(COLOR_EDGE.color);
            std::optional<QColor> hidden;
            if (*style == Style::HiddenDashed) hidden = COLOR_EDGE_HIDDEN.color;
            for (const auto& pl : ed.polylines) {
                double dashAt = 0;
                for (size_t i = 3; i + 2 < pl.size(); i += 3)
                    drawLine({pl[i - 3], pl[i - 2], pl[i - 1]}, {pl[i], pl[i + 1], pl[i + 2]}, color, hidden, selected ? 2 : 1, dashAt);
            }
        }
    }
    for (const auto& l : lines) {
        double dashAt = 0;
        for (size_t i = 1; i < l.points.size(); ++i) drawLine(l.points[i - 1], l.points[i], l.color, std::nullopt, 1, dashAt);
    }
    static const std::map<Style, const char*> styleNames = {{Style::ShadedEdges, "shadedEdges"}, {Style::Shaded, "shaded"},
                                                            {Style::Textured, "textured"},       {Style::HiddenRemoved, "hiddenRemoved"},
                                                            {Style::HiddenDashed, "hiddenDashed"}, {Style::Wireframe, "wireframe"}};
    Json out = {{"png", png(img)},
                {"width", w},
                {"height", h},
                {"view", {{"direction", vecJson(c.direction)}, {"up", vecJson(c.up)}, {"center", vecJson(c.center)}, {"scale", c.scale}, {"style", styleNames.at(*style)}}}};
    if (!any) out["empty"] = true;
    return out;
}

}
