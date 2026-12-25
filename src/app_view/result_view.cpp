// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_view/result_view.h"
#include "app_view/view.h"

#include "api_analysis/analysis.h"
#include "app_widgets/theme.h"

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <utility>

namespace construe::app {

namespace {

struct Vx {
    QVector3D p, n;
    double v;
};

Vx lerp(const Vx& a, const Vx& b, double t) {
    return {a.p + (b.p - a.p) * float(t), a.n + (b.n - a.n) * float(t), a.v + (b.v - a.v) * t};
}

std::vector<Vx> clip(const std::vector<Vx>& poly, double level, bool keepAbove) {
    std::vector<Vx> out;
    const size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        const Vx& a = poly[i];
        const Vx& b = poly[(i + 1) % n];
        const bool ina = keepAbove ? a.v >= level : a.v <= level;
        const bool inb = keepAbove ? b.v >= level : b.v <= level;
        if (ina) out.push_back(a);
        if (ina != inb) out.push_back(lerp(a, b, (level - a.v) / (b.v - a.v)));
    }
    return out;
}

using Bands = std::map<int, std::vector<Vx>>;

void splitTriangle(const Vx& a, const Vx& b, const Vx& c, double lo, double hi, int count, Bands& out) {
    const double step = (hi - lo) / count;
    auto band = [&](double v) {
        if (!(step > 0)) return 0;
        return std::clamp(int(std::floor((v - lo) / step)), 0, count - 1);
    };
    const int b0 = band(std::min({a.v, b.v, c.v})), b1 = band(std::max({a.v, b.v, c.v}));
    if (b0 == b1) {
        auto& t = out[b0];
        t.push_back(a), t.push_back(b), t.push_back(c);
        return;
    }
    for (int k = b0; k <= b1; ++k) {
        std::vector<Vx> poly{a, b, c};
        if (k > b0) poly = clip(poly, lo + k * step, true);
        if (k < b1 && poly.size() >= 3) poly = clip(poly, lo + (k + 1) * step, false);
        if (poly.size() < 3) continue;
        auto& t = out[k];
        for (size_t i = 1; i + 1 < poly.size(); ++i) t.push_back(poly[0]), t.push_back(poly[i]), t.push_back(poly[i + 1]);
    }
}

QString bandName(int k) { return QString("band%1").arg(k); }

DrawBody bandBody(const std::string& key, const std::string& id, const Bands& bands, int count, bool reversed) {
    DrawBody b;
    b.key = key;
    b.mesh.bodyId = id;
    b.color = COLOR_BODY.color;
    b.pickable = false;
    for (const auto& [k, verts] : bands) {
        exchange::FaceRange fr;
        fr.name = bandName(k).toStdString();
        fr.firstTriangle = uint32_t(b.mesh.triangles.size() / 3);
        fr.count = uint32_t(verts.size() / 3);
        for (const auto& v : verts) {
            const auto idx = uint32_t(b.mesh.positions.size() / 3);
            b.mesh.positions.insert(b.mesh.positions.end(), {v.p.x(), v.p.y(), v.p.z()});
            const QVector3D n = v.n.normalized();
            b.mesh.normals.insert(b.mesh.normals.end(), {n.x(), n.y(), n.z()});
            b.mesh.triangles.push_back(idx);
        }
        b.mesh.faceRanges.push_back(fr);
        b.faceColors[fr.name] = k < 0 ? QColor(160, 160, 160) : resultColor(count > 1 ? (k + 0.5) / count : 0.5, reversed);
    }
    return b;
}

double num(const Json& j, double dflt = std::numeric_limits<double>::quiet_NaN()) {
    return j.is_number() ? j.get<double>() : dflt;
}

QVector3D vec(const Json& a, size_t i) { return {float(a[3 * i].get<double>()), float(a[3 * i + 1].get<double>()), float(a[3 * i + 2].get<double>())}; }

uint64_t fnv(uint64_t h, const std::string& s) {
    for (unsigned char c : s) h = (h ^ c) * 1099511628211ull;
    return h;
}

}

QColor resultColor(double t, bool reversed) {
    t = std::clamp(std::isfinite(t) ? t : 0.0, 0.0, 1.0);
    if (reversed) t = 1 - t;
    return QColor::fromHsvF(float((1 - t) * 240.0 / 360.0), 0.85f, 0.95f);
}

Result<ResultScene> buildResultScene(api::Session& s, const std::string& study, const ResultViewOptions& o) {
    auto an = api_analysis::of(s);
    auto field = an.studyField(study, o.quantity);
    if (!field) return field.error();
    ResultScene sc;
    sc.field = *field;
    sc.unit = sc.field.value("unit", std::string());
    const double fmin = sc.field["min"].is_object() ? num(sc.field["min"]["value"], 0) : 0;
    const double fmax = sc.field["max"].is_object() ? num(sc.field["max"]["value"], 0) : 0;
    sc.min = o.min.value_or(fmin);
    sc.max = o.max.value_or(fmax);
    sc.deform = o.deform.value_or(num(sc.field["deformScale"], 0));
    const int count = o.bands ? RESULT_DIVISIONS : RESULT_SMOOTH_BANDS;
    const uint64_t key = fnv(fnv(1469598103934665603ull, sc.field.dump()),
                             std::to_string(sc.min) + "|" + std::to_string(sc.max) + "|" + std::to_string(sc.deform) + "|" +
                                 std::to_string(count) + (o.mesh ? "m" : "") + (o.reversed ? "r" : "") + (o.section ? o.section->dump() : ""));
    const std::string prefix = "study/" + study + "/" + std::to_string(key) + "/";
    if (o.section) {
        auto sec = an.studySection(study, *o.section, o.quantity);
        if (!sec) return sec.error();
        std::map<std::string, Bands> byPart;
        const QVector3D nrm(float(num((*o.section)["normal"][0], 0)), float(num((*o.section)["normal"][1], 0)), float(num((*o.section)["normal"][2], 1)));
        for (const auto& t : sec->value("triangles", Json::array())) {
            std::array<Vx, 3> v;
            bool known = true;
            for (size_t i = 0; i < 3; ++i) {
                v[i] = {QVector3D(float(t["p"][i][0].get<double>()), float(t["p"][i][1].get<double>()), float(t["p"][i][2].get<double>())), nrm,
                        num(t["values"][i])};
                known = known && std::isfinite(v[i].v);
            }
            auto& bands = byPart[t.value("part", std::string())];
            if (!known) {
                for (auto& x : v) bands[-1].push_back(x);
                continue;
            }
            splitTriangle(v[0], v[1], v[2], sc.min, sc.max, count, bands);
        }
        for (const auto& [part, bands] : byPart)
            sc.bodies.push_back(bandBody(prefix + "section/" + part, "studySection:" + part, bands, count, o.reversed));
    }
    for (const auto& part : sc.field["parts"]) {
        const auto& pos = part["positions"];
        const auto& disp = part["displacements"];
        const auto& tri = part["triangles"];
        const auto& val = part["values"];
        const size_t nv = pos.size() / 3;
        const std::string name = part.value("name", std::string());
        std::vector<QVector3D> p(nv), p0(nv);
        for (size_t i = 0; i < nv; ++i) p0[i] = vec(pos, i), p[i] = p0[i] + vec(disp, i) * float(sc.deform);
        std::vector<QVector3D> n(nv, QVector3D());
        for (size_t t = 0; t + 2 < tri.size(); t += 3) {
            const auto a = tri[t].get<size_t>(), b = tri[t + 1].get<size_t>(), c = tri[t + 2].get<size_t>();
            const QVector3D fn = QVector3D::crossProduct(p[b] - p[a], p[c] - p[a]);
            n[a] += fn, n[b] += fn, n[c] += fn;
        }
        if (!o.section) {
            Bands bands;
            for (size_t t = 0; t + 2 < tri.size(); t += 3) {
                std::array<Vx, 3> v;
                bool known = true;
                for (size_t i = 0; i < 3; ++i) {
                    const auto k = tri[t + i].get<size_t>();
                    v[i] = {p[k], n[k], num(val[k])};
                    known = known && std::isfinite(v[i].v);
                }
                if (!known) {
                    for (auto& x : v) bands[-1].push_back(x);
                    continue;
                }
                splitTriangle(v[0], v[1], v[2], sc.min, sc.max, count, bands);
            }
            DrawBody b = bandBody(prefix + name, "study:" + name, bands, count, o.reversed);
            if (o.mesh) {
                exchange::EdgePolylines e;
                e.name = "mesh";
                std::set<std::pair<size_t, size_t>> seen;
                for (size_t t = 0; t + 11 < tri.size(); t += 12) {
                    const size_t c0 = tri[t].get<size_t>(), m01 = tri[t + 1].get<size_t>(), m20 = tri[t + 2].get<size_t>();
                    const size_t c1 = tri[t + 4].get<size_t>(), m12 = tri[t + 5].get<size_t>(), c2 = tri[t + 8].get<size_t>();
                    for (const auto& [a, m, c] : {std::array<size_t, 3>{c0, m01, c1}, {c1, m12, c2}, {c2, m20, c0}}) {
                        if (!seen.insert({std::min(a, c), std::max(a, c)}).second) continue;
                        std::vector<float> line;
                        for (size_t k : {a, m, c}) line.insert(line.end(), {p[k].x(), p[k].y(), p[k].z()});
                        e.polylines.push_back(std::move(line));
                    }
                }
                b.mesh.edges.push_back(std::move(e));
                b.edgeColor = QColor(40, 40, 40);
            }
            sc.bodies.push_back(std::move(b));
        }
        if (o.outline && (o.section || sc.deform != 0)) {
            DrawBody ob;
            ob.key = prefix + "outline/" + name;
            ob.mesh.bodyId = "studyOutline:" + name;
            ob.color = COLOR_BODY.color;
            ob.alpha = RESULT_OUTLINE_ALPHA;
            ob.pickable = false;
            std::vector<QVector3D> n0(nv, QVector3D());
            for (size_t t = 0; t + 2 < tri.size(); t += 3) {
                const auto a = tri[t].get<size_t>(), b = tri[t + 1].get<size_t>(), c = tri[t + 2].get<size_t>();
                const QVector3D fn = QVector3D::crossProduct(p0[b] - p0[a], p0[c] - p0[a]);
                n0[a] += fn, n0[b] += fn, n0[c] += fn;
            }
            for (size_t i = 0; i < nv; ++i) {
                ob.mesh.positions.insert(ob.mesh.positions.end(), {p0[i].x(), p0[i].y(), p0[i].z()});
                const QVector3D nn = n0[i].normalized();
                ob.mesh.normals.insert(ob.mesh.normals.end(), {nn.x(), nn.y(), nn.z()});
            }
            for (const auto& t : tri) ob.mesh.triangles.push_back(t.get<uint32_t>());
            ob.mesh.faceRanges.push_back({"outline", 0, uint32_t(tri.size() / 3)});
            sc.bodies.push_back(std::move(ob));
        }
    }
    return sc;
}

std::optional<Point3> resultPointAt(const ResultScene& scene, const Camera& camera, const QPointF& s) {
    QVector3D o, d;
    camera.ray(s, o, d);
    double best = std::numeric_limits<double>::infinity();
    std::optional<Point3> hit;
    for (const auto& part : scene.field["parts"]) {
        const auto& pos = part["positions"];
        const auto& disp = part["displacements"];
        const auto& tri = part["triangles"];
        auto moved = [&](size_t i) { return vec(pos, i) + vec(disp, i) * float(scene.deform); };
        for (size_t t = 0; t + 2 < tri.size(); t += 3) {
            const size_t ia = tri[t].get<size_t>(), ib = tri[t + 1].get<size_t>(), ic = tri[t + 2].get<size_t>();
            const QVector3D a = moved(ia), b = moved(ib), c = moved(ic);
            const QVector3D e1 = b - a, e2 = c - a, pv = QVector3D::crossProduct(d, e2);
            const double det = QVector3D::dotProduct(e1, pv);
            if (std::abs(det) < 1e-12) continue;
            const QVector3D tv = o - a;
            const double u = QVector3D::dotProduct(tv, pv) / det;
            if (u < 0 || u > 1) continue;
            const QVector3D qv = QVector3D::crossProduct(tv, e1);
            const double v = QVector3D::dotProduct(d, qv) / det;
            if (v < 0 || u + v > 1) continue;
            const double dist = QVector3D::dotProduct(e2, qv) / det;
            if ((camera.perspective && dist <= 0) || dist >= best) continue;
            best = dist;
            const QVector3D x = vec(pos, ia) * float(1 - u - v) + vec(pos, ib) * float(u) + vec(pos, ic) * float(v);
            hit = Point3(x.x(), x.y(), x.z());
        }
    }
    return hit;
}

std::vector<ResultMark> extremeMarks(const ResultScene& scene, const std::function<QString(double)>& text) {
    std::vector<ResultMark> out;
    auto movedAt = [&](const Json& at) {
        const QVector3D x(float(at[0].get<double>()), float(at[1].get<double>()), float(at[2].get<double>()));
        QVector3D best = x;
        double bd = std::numeric_limits<double>::infinity();
        for (const auto& part : scene.field["parts"]) {
            const auto& pos = part["positions"];
            for (size_t i = 0; i < pos.size() / 3; ++i)
                if (const double dd = (vec(pos, i) - x).lengthSquared(); dd < bd) bd = dd, best = x + vec(part["displacements"], i) * float(scene.deform);
        }
        return best;
    };
    for (const auto& [key, kind] : {std::pair<const char*, ResultMark::Kind>{"max", ResultMark::Kind::Max}, {"min", ResultMark::Kind::Min}}) {
        const auto& e = scene.field[key];
        if (!e.is_object() || !e["at"].is_array()) continue;
        out.push_back({kind, movedAt(e["at"]), {}, text(num(e["value"], 0))});
    }
    return out;
}

std::vector<ResultMark> studyMarks(const std::vector<DrawBody>& bodies, const Json& study) {
    auto anchor = [&](const Json& refs, QVector3D& at, QVector3D& normal) {
        double area = 0;
        QVector3D c, n;
        for (const auto& r : refs) {
            if (!r.is_string()) continue;
            const std::string name = r.get<std::string>();
            for (const auto& b : bodies) {
                const auto slash = b.mesh.bodyId.rfind('/');
                const std::string path = slash == std::string::npos ? std::string() : b.mesh.bodyId.substr(0, slash + 1);
                for (const auto& fr : b.mesh.faceRanges) {
                    if (fr.name != name && (path.empty() || path + fr.name != name)) continue;
                    const auto& m = b.mesh;
                    for (uint32_t t = fr.firstTriangle; t < fr.firstTriangle + fr.count && 3 * t + 2 < m.triangles.size(); ++t) {
                        QVector3D v[3];
                        for (int i = 0; i < 3; ++i) {
                            const uint32_t k = m.triangles[3 * t + i];
                            v[i] = {m.positions[3 * k], m.positions[3 * k + 1], m.positions[3 * k + 2]};
                        }
                        const QVector3D cr = QVector3D::crossProduct(v[1] - v[0], v[2] - v[0]);
                        const double a = cr.length() / 2;
                        area += a, c += (v[0] + v[1] + v[2]) * float(a / 3), n += cr;
                    }
                }
            }
        }
        if (!(area > 0)) return false;
        at = c / float(area), normal = n.normalized();
        return true;
    };
    std::vector<ResultMark> out;
    for (const auto& f : study.value("fixtures", Json::array())) {
        QVector3D at, n;
        if (anchor(f.value("refs", Json::array()), at, n)) out.push_back({ResultMark::Kind::Fixture, at, n, {}});
    }
    for (const auto& l : study.value("loads", Json::array())) {
        QVector3D at, n;
        if (!anchor(l.value("refs", Json::array()), at, n)) continue;
        const std::string kind = l.value("kind", std::string());
        QVector3D dir = -n;
        if (l.contains("dir") && l["dir"].value("kind", std::string()) == "vector" && l["dir"]["vector"].is_array()) {
            const auto& v = l["dir"]["vector"];
            QVector3D x;
            bool plain = true;
            for (int i = 0; i < 3; ++i) {
                double d = 0;
                if (v[i].is_number()) d = v[i].get<double>();
                else if (v[i].is_string()) {
                    const std::string t = v[i].get<std::string>();
                    char* end = nullptr;
                    d = std::strtod(t.c_str(), &end);
                    plain = plain && end != t.c_str();
                } else plain = false;
                x[i] = float(d);
            }
            if (plain && x.length() > 0) dir = x.normalized();
        }
        if (l.contains("dir") && l["dir"].contains("reverse")) dir = -dir;
        if (kind == "gravity") dir = {0, 0, -1};
        out.push_back({ResultMark::Kind::Load, at, dir, {}});
    }
    return out;
}

void paintResultLegend(QPainter& p, const QRect& area, const QString& title, double min, double max, const ResultViewOptions& o,
                       const std::function<QString(double)>& text) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const QFontMetrics fm = p.fontMetrics();
    const bool single = !(std::abs(max - min) > 0);
    int labelW = fm.horizontalAdvance(title);
    for (int i = 0; i <= RESULT_DIVISIONS; ++i) labelW = std::max(labelW, fm.horizontalAdvance(text(min + (max - min) * i / RESULT_DIVISIONS)));
    const int w = RESULT_LEGEND_WIDTH_PX + 8 + labelW + 16;
    const int h = (single ? 0 : RESULT_LEGEND_HEIGHT_PX) + fm.height() * 3;
    const QRect box(area.right() - RESULT_LEGEND_MARGIN_PX - w, area.top() + RESULT_LEGEND_MARGIN_PX, w, h);
    p.setPen(QPen(COLOR_DIM_DRIVEN.color, 1));
    p.setBrush(COLOR_GLYPH_BG.color);
    p.drawRoundedRect(box, 4, 4);
    p.setPen(COLOR_GLYPH_FG.color);
    p.drawText(QRect(box.left() + 8, box.top() + 4, box.width() - 12, fm.height()), Qt::AlignLeft | Qt::AlignVCenter, title);
    const int top = box.top() + 4 + fm.height() + fm.height() / 2;
    const int x = box.left() + 8;
    if (single) {
        p.fillRect(QRect(x, top - fm.height() / 2, RESULT_LEGEND_WIDTH_PX, fm.height()), resultColor(0.5, o.reversed));
        p.drawText(QPoint(x + RESULT_LEGEND_WIDTH_PX + 8, top + fm.ascent() / 2), text(min));
        p.restore();
        return;
    }
    const int count = o.bands ? RESULT_DIVISIONS : RESULT_SMOOTH_BANDS;
    for (int k = 0; k < count; ++k) {
        const int y0 = top + RESULT_LEGEND_HEIGHT_PX * (count - 1 - k) / count;
        const int y1 = top + RESULT_LEGEND_HEIGHT_PX * (count - k) / count;
        p.fillRect(QRect(x, y0, RESULT_LEGEND_WIDTH_PX, y1 - y0), resultColor((k + 0.5) / count, o.reversed));
    }
    p.setPen(QPen(COLOR_DIM_DRIVEN.color, 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRect(x, top, RESULT_LEGEND_WIDTH_PX, RESULT_LEGEND_HEIGHT_PX));
    p.setPen(COLOR_GLYPH_FG.color);
    for (int i = 0; i <= RESULT_DIVISIONS; ++i) {
        const int y = top + RESULT_LEGEND_HEIGHT_PX * (RESULT_DIVISIONS - i) / RESULT_DIVISIONS;
        p.drawLine(x + RESULT_LEGEND_WIDTH_PX, y, x + RESULT_LEGEND_WIDTH_PX + 4, y);
        p.drawText(QPoint(x + RESULT_LEGEND_WIDTH_PX + 8, y + fm.ascent() / 2 - 1), text(min + (max - min) * i / RESULT_DIVISIONS));
    }
    p.restore();
}

void paintResultMarks(QPainter& p, const Camera& camera, const std::vector<ResultMark>& marks) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const double r = RESULT_MARK_PX;
    for (const auto& m : marks) {
        const QPointF s = camera.project(m.at);
        switch (m.kind) {
        case ResultMark::Kind::Max:
        case ResultMark::Kind::Min: {
            const bool up = m.kind == ResultMark::Kind::Max;
            QPainterPath tri;
            tri.moveTo(s);
            tri.lineTo(s + QPointF(-r, up ? -2 * r : 2 * r));
            tri.lineTo(s + QPointF(r, up ? -2 * r : 2 * r));
            tri.closeSubpath();
            p.setPen(QPen(Qt::black, 1));
            p.setBrush(up ? resultColor(1) : resultColor(0));
            p.drawPath(tri);
            break;
        }
        case ResultMark::Kind::Probe:
            p.setPen(QPen(Qt::black, 2));
            p.drawLine(s + QPointF(-r, -r), s + QPointF(r, r));
            p.drawLine(s + QPointF(-r, r), s + QPointF(r, -r));
            break;
        case ResultMark::Kind::Fixture: {
            const QPointF tip = camera.project(m.at + m.dir * float(RESULT_ARROW_PX / 3.0 * camera.scale / std::max(1, camera.viewport.height())));
            QPointF nn = tip - s;
            const double len = std::hypot(nn.x(), nn.y());
            const QPointF u = len > 1e-6 ? nn / len : QPointF(0, -1);
            const QPointF t(-u.y(), u.x());
            p.setPen(QPen(COLOR_INFO.color, 2));
            p.drawLine(s - t * 2 * r, s + t * 2 * r);
            for (int i = -1; i <= 1; ++i) p.drawLine(s + t * (i * r * 1.5), s + t * (i * r * 1.5 - r) + u * r);
            break;
        }
        case ResultMark::Kind::Load: {
            const QPointF from = camera.project(m.at - m.dir * float(RESULT_ARROW_PX * camera.scale / std::max(1, camera.viewport.height())));
            QPointF d = s - from;
            const double len = std::hypot(d.x(), d.y());
            if (len < 1e-6) break;
            const QPointF u = d / len, t(-u.y(), u.x());
            p.setPen(QPen(COLOR_ERROR.color, 2));
            p.drawLine(from, s);
            p.setBrush(COLOR_ERROR.color);
            QPainterPath head;
            head.moveTo(s);
            head.lineTo(s - u * 2 * r + t * r);
            head.lineTo(s - u * 2 * r - t * r);
            head.closeSubpath();
            p.drawPath(head);
            break;
        }
        }
        if (!m.text.isEmpty()) {
            const QRectF tr = QRectF(p.fontMetrics().boundingRect(m.text)).adjusted(-3, -1, 3, 1).translated(s + QPointF(r + 2, -r - 2));
            p.setPen(QPen(COLOR_DIM_DRIVEN.color, 1));
            p.setBrush(COLOR_GLYPH_BG.color);
            p.drawRect(tr);
            p.setPen(COLOR_GLYPH_FG.color);
            p.drawText(tr, Qt::AlignCenter, m.text);
        }
    }
    p.restore();
}

QImage resultImage(View& view, const QString& caption, const std::function<void(QPainter&)>& overlay) {
    QImage frame = view.grabFramebuffer();
    if (overlay) {
        QPainter fp(&frame);
        overlay(fp);
    }
    QImage out(frame.width(), frame.height() + RESULT_CAPTION_PX * int(frame.devicePixelRatio()), QImage::Format_ARGB32);
    out.setDevicePixelRatio(frame.devicePixelRatio());
    out.fill(COLOR_GLYPH_BG.color);
    QPainter p(&out);
    p.drawImage(0, 0, frame);
    p.setPen(COLOR_GLYPH_FG.color);
    const double dpr = frame.devicePixelRatio();
    p.drawText(QRectF(8, frame.height() / dpr, frame.width() / dpr - 16, RESULT_CAPTION_PX), Qt::AlignLeft | Qt::AlignVCenter, caption);
    return out;
}

}
