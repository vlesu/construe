// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_sketch/sketch_annotations.h"
#include "api_variables/variables.h"
#include "api_annotations/annotations.h"
#include "api/core.h"

#include "api_sketch/sketch_ops.h"

#include "app_widgets/icons.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "base_geom/geom2.h"
#include "drawing_annotate/dimensioning.h"
#include "pmi/pmi.h"
#include "doc/model.h"

#include <QFont>
#include <QFontMetricsF>
#include <QPolygonF>
#include <QRegularExpression>

#include <cmath>
#include <map>

namespace construe::app {

std::array<int, 2> sketchAngleSigns(const Point2& d1, const Point2& d2, const std::optional<sketch::Branch>& branch,
                                    std::optional<double> value) {
    if (branch && branch->kind == sketch::Branch::Kind::Angle) return {1, branch->supplementary ? -1 : 1};
    const double v = std::atan2(std::abs(geom2::cross2(d1, d2)), d1.dot(d2));
    const double target = value.value_or(std::min(v, PI - v));
    return {1, std::abs(v - target) <= std::abs(PI - v - target) ? 1 : -1};
}

double clampIntoArc(double theta, double a0, double sweep) {
    const double rel = geom2::ccwSweep(a0, theta);
    if (rel <= sweep) return theta;
    const double delta = std::min(drawing::DIM_ANGLE_CLAMP_DEG * PI / 180, sweep / 2);
    return rel - sweep <= 2 * PI - rel ? a0 + sweep - delta : a0 + delta;
}

std::optional<double> SketchAnnotations::dimValue(const sketch::Constraint& c) const {
    if (c.driving.value_or(true)) {
        auto q = api_variables::of(session_).checkExpression(c.value.value_or(""), sketch::isAngleDimension(c.type)    ? expr::ANGLE
                                                                : sketch::isNumberDimension(c.type) ? expr::DIMLESS
                                                                                                    : expr::LENGTH);
        if (!q) return std::nullopt;
        return q->value;
    }
    const auto& ref = g_.active().result.reference;
    auto it = ref.find(c.id);
    if (it == ref.end()) return std::nullopt;
    return it->second;
}

std::optional<Json> SketchAnnotations::dimTolerance(const sketch::Constraint& c) const {
    const auto d = api::core(session_).document().document;
    for (const auto& a : d->active().annotations())
        if (a.value("type", std::string()) == "fit" && a.contains("dimension") && a["dimension"]["constraint"] == c.id) {
            std::optional<Json> r;
            r.emplace(a);
            return r;
        }
    return std::nullopt;
}

QString SketchAnnotations::toleranceSuffix(const sketch::Constraint& c) const {
    const auto t = dimTolerance(c);
    if (!t) return {};
    std::optional<pmi::Deviations> dv;
    if (t->contains("field"))
        if (const auto v = dimValue(c))
            if (auto r = api_annotations::Annotations::fitDeviations((*t)["field"].get<std::string>(), std::abs(*v))) dv = *r;
    if (pmi::angleClassFit(*t) && g_.data())
        if (auto r = api_annotations::Annotations::sketchAngleDeviations(*t, *g_.data(), c.id)) dv = *r;
    return QString::fromStdString(api_annotations::Annotations::toleranceLabel(*t, dv, api_annotations::Annotations::angularDimension(c.type)));
}

QString SketchAnnotations::dimText(const sketch::Constraint& c) const {
    const QString base = dimBaseText(c);
    const QString suffix = toleranceSuffix(c);
    if (suffix.isEmpty()) return base;
    if (base.startsWith('(') && base.endsWith(')')) return base.chopped(1) + suffix + ")";
    return base + suffix;
}

QString SketchAnnotations::dimBaseText(const sketch::Constraint& c) const {
    const auto u = api_variables::of(session_).units();
    const auto val = dimValue(c);
    const bool ok = val.has_value();
    const double v = val.value_or(0);
    QString t;
    if (!ok) t = "?";
    else if (sketch::isAngleDimension(c.type)) t = formatNumber(v / expr::angleFactor(u.angle)) + (u.angle == expr::AngleUnit::deg ? "°" : " rad");
    else if (sketch::isNumberDimension(c.type)) t = "w " + formatNumber(v);
    else t = formatNumber(std::abs(v) / expr::lengthFactor(u.length));
    if (c.type == "radius") t = "R" + t;
    if (c.diametral) t = QString::fromUtf8("Ø") + t;
    if (c.type == "diameter") t = QString::fromUtf8("⌀") + t;
    if (c.type == "arcLength") t = QString::fromUtf8("⌒") + t;
    if (c.type == "arcAngle") t = QString::fromUtf8("∠") + t;
    if (c.type == "pathLength") t = QString::fromUtf8("Σ") + t;
    if (c.type == "semiMajor") t = "a " + t;
    if (c.type == "semiMinor") t = "b " + t;
    if (c.type == "ellipseAngle") t = QString::fromUtf8("∠") + t;
    if (c.bound && c.driving) t = QString::fromUtf8(*c.bound == "min" ? "≥" : "≤") + t;
    if (c.name && !c.name->empty()) t = QString::fromStdString(*c.name) + " = " + t;
    if (c.value && c.driving.value_or(true)) {
        static const QRegularExpression plain("^\\s*[+-]?[0-9.]+(e[+-]?[0-9]+)?\\s*(mm|cm|m|in|ft|deg|rad)?\\s*$");
        if (!plain.match(QString::fromStdString(*c.value)).hasMatch()) t = QString::fromUtf8("ƒ ") + t;
    }
    if (!c.driving.value_or(true) && !sketch::isWeakId(c.id)) t = "(" + t + ")";
    return t;
}

std::optional<Point2> SketchAnnotations::anchor(const sketch::Constraint& c) const {
    if (c.refs.empty()) return std::nullopt;
    const auto* d = g_.data();
    auto refAnchor = [&](const std::string& r) -> Point2 {
        if (const auto le = g_.lineEnds(r)) return (le->first + le->second) / 2;
        if (const auto ci = g_.circleOf(r)) return ci->first;
        if (const auto el = g_.ellipseOf(r)) return el->first;
        if (const auto* e = d ? d->findEntity(r) : nullptr) {
            if (e->type == sketch::EntityType::Text) return g_.pointPos(e->center);
            if (sketch::isSplineType(e->type) && !e->poles.empty()) {
                Point2 s = Point2::Zero();
                for (const auto& q : e->poles) s += g_.pointPos(q);
                return s / double(e->poles.size());
            }
        }
        return g_.pointPos(r);
    };
    if (c.type == "weight") return refAnchor(c.refs[0]);
    Point2 m = Point2::Zero();
    for (const auto& r : c.refs) m += refAnchor(r);
    return m / double(c.refs.size());
}

std::optional<SketchAnnotations::AngleFrame> SketchAnnotations::angleFrame(const sketch::Constraint& c) const {
    if (c.type != "angle" || c.refs.size() != 2) return std::nullopt;
    const auto l1 = g_.lineEnds(c.refs[0]), l2 = g_.lineEnds(c.refs[1]);
    if (!l1 || !l2) return std::nullopt;
    const Point2 a1 = l1->first, d1 = l1->second - l1->first;
    const Point2 a2 = l2->first, d2 = l2->second - l2->first;
    const double den = geom2::cross2(d1, d2);
    if (d1.squaredNorm() == 0 || d2.squaredNorm() == 0 || std::abs(den) < 1e-12 * std::max(1.0, d1.norm() * d2.norm()))
        return std::nullopt;
    const double tt = geom2::cross2(a2 - a1, d2) / den;
    const Point2 u1 = d1.normalized(), u2 = d2.normalized();
    return AngleFrame{a1 + d1 * tt, u1, u2, sketchAngleSigns(u1, u2, c.branch, dimValue(c))};
}

std::optional<std::pair<Point2, Point2>> SketchAnnotations::curveDistancePoints(const sketch::Constraint& c) const {
    if (c.type != "distance" || c.refs.size() != 2 || !c.arc || !g_.data()) return std::nullopt;
    auto polyOf = [&](const std::string& id) -> std::vector<Point2> {
        const auto* e = g_.data()->findEntity(id);
        if (!e) return {};
        if (sketch::isSplineType(e->type)) return g_.splineEntityPolyline(*e);
        if (!sketch::isEllipseType(e->type)) return {};
        const auto el = g_.ellipseOf(id);
        if (!el) return {};
        std::vector<Point2> out;
        const Point2 u(std::cos(el->second.angle), std::sin(el->second.angle)), v(-u.y(), u.x());
        for (int i = 0; i < 360; ++i) {
            const double t = 2 * PI * i / 360;
            out.push_back(el->first + el->second.rx * std::cos(t) * u + el->second.ry * std::sin(t) * v);
        }
        return out;
    };
    const auto curve = polyOf(c.refs[1]);
    if (curve.empty()) return std::nullopt;
    const bool far = *c.arc == "far" || *c.arc == "insideFar";
    const auto first = polyOf(c.refs[0]);
    std::optional<std::pair<Point2, Point2>> best;
    double bestV = 0;
    auto take = [&](const Point2& a, const Point2& b, double v) {
        if (!best || (far ? v > bestV : v < bestV)) best = std::pair{a, b}, bestV = v;
    };
    if (!first.empty()) {
        for (const auto& p : first)
            for (const auto& q : curve) take(p, q, (q - p).norm());
    } else if (const auto le = g_.lineEnds(c.refs[0])) {
        const Point2 d = le->second - le->first;
        const double len = d.norm();
        if (len <= 0) return std::nullopt;
        for (const auto& q : curve) {
            const double sd = (d.x() * (q - le->first).y() - d.y() * (q - le->first).x()) / len;
            const Point2 foot = q - sd / len * Point2(-d.y(), d.x());
            take(foot, q, std::abs(sd));
        }
    } else if (const auto cc = g_.circleOf(c.refs[0])) {
        for (const auto& q : curve) {
            const Point2 w = q - cc->first;
            if (w.norm() <= 0) continue;
            take(cc->first + w.normalized() * cc->second, q, w.norm());
        }
    } else {
        const Point2 p = g_.pointPos(c.refs[0]);
        for (const auto& q : curve) take(p, q, (q - p).norm());
    }
    return best;
}

std::optional<SketchAnnotations::ArcFrame> SketchAnnotations::arcFrame(const sketch::Constraint& c) const {
    if (c.refs.empty()) return std::nullopt;
    if (c.type == "arcAngle" || c.type == "arcLength") {
        const auto* e = g_.data() ? g_.data()->findEntity(c.refs[0]) : nullptr;
        if (e && e->type == sketch::EntityType::EllipseArc) {
            const auto el = g_.ellipseOf(c.refs[0]);
            if (!el) return std::nullopt;
            const Point2 o = el->first, s0 = g_.pointPos(e->start) - o, s1 = g_.pointPos(e->end) - o;
            if (s0.squaredNorm() == 0 || s1.squaredNorm() == 0) return std::nullopt;
            const double a0 = geom2::angleOf(s0);
            return ArcFrame{o, s0.norm(), a0, geom2::ccwSweepPositive(a0, geom2::angleOf(s1)), s0.norm(), s1.norm()};
        }
        const auto cc = g_.circleOf(c.refs[0]);
        if (!e || e->type != sketch::EntityType::Arc || !cc) return std::nullopt;
        const Point2 o = cc->first, s0 = g_.pointPos(e->start) - o, s1 = g_.pointPos(e->end) - o;
        if (s0.squaredNorm() == 0 || s1.squaredNorm() == 0) return std::nullopt;
        const double a0 = geom2::angleOf(s0);
        return ArcFrame{o, cc->second, a0, geom2::ccwSweepPositive(a0, geom2::angleOf(s1))};
    }
    if (c.type == "ellipseAngle") {
        const auto el = g_.ellipseOf(c.refs[0]);
        if (!el) return std::nullopt;
        double a = std::fmod(el->second.angle, PI);
        if (a < 0) a += PI;
        if (a < 1e-9) return std::nullopt;
        return ArcFrame{el->first, 0, 0, a};
    }
    return std::nullopt;
}

Point2 SketchAnnotations::clampLabel(const sketch::Constraint& c, const Point2& at) const {
    if (const auto f = angleFrame(c)) {
        const Point2 v = at - f->O;
        if (v.squaredNorm() == 0) return at;
        const auto sec = api::sketchops::angleSector(f->d1, f->d2, geom2::angleOf(v), f->signs);
        return f->O + v.norm() * Point2(std::cos(sec.angle), std::sin(sec.angle));
    }
    if (const auto f = arcFrame(c)) {
        const Point2 v = at - f->center;
        if (v.squaredNorm() == 0) return at;
        const double a = clampIntoArc(geom2::angleOf(v), f->a0, f->sweep);
        return f->center + v.norm() * Point2(std::cos(a), std::sin(a));
    }
    return at;
}

QPointF SketchAnnotations::clampScreen(const sketch::Constraint& c, const QPointF& s) const {
    if (!(c.type == "angle" || c.type == "arcAngle" || c.type == "arcLength" || c.type == "ellipseAngle")) return s;
    const auto l = g_.toLocal(s);
    return l ? g_.toScreen(clampLabel(c, *l)) : s;
}

std::optional<Point2> SketchAnnotations::supplementaryLabel(const sketch::Constraint& c) const {
    const auto f = angleFrame(c);
    if (!f) return std::nullopt;
    const auto l = g_.toLocal(labelPos(c));
    if (!l) return std::nullopt;
    const Point2 v = *l - f->O;
    const double r = v.norm();
    if (r == 0) return std::nullopt;
    const auto sec = api::sketchops::angleSector(f->d1, f->d2, geom2::angleOf(v), f->signs, true);
    return f->O + r * Point2(std::cos(sec.angle), std::sin(sec.angle));
}

QPointF SketchAnnotations::labelPos(const sketch::Constraint& c) const {
    if (labelOverride_ && labelOverride_->first == c.id) return clampScreen(c, g_.toScreen(labelOverride_->second));
    if (c.labelOffset)
        if (const auto a = anchor(c)) return clampScreen(c, g_.toScreen(*a + Point2((*c.labelOffset)[0], (*c.labelOffset)[1])));
    Point2 m = Point2::Zero();
    int n = 0;
    if (c.type == "weight" && !c.refs.empty()) return g_.toScreen(g_.pointPos(c.refs[0])) + QPointF(12, -12);
    for (const auto& r : c.refs) {
        if (const auto le = g_.lineEnds(r)) m += (le->first + le->second) / 2;
        else if (const auto ci = g_.circleOf(r)) m += ci->first;
        else if (const auto el = g_.ellipseOf(r)) m += el->first;
        else m += g_.pointPos(r);
        ++n;
    }
    if (n) m /= n;
    return clampScreen(c, g_.toScreen(m) + QPointF(12, -12));
}

namespace {
bool hiddenOffsetDimension(const sketch::SketchData& d, const std::string& id) { return api::sketchops::derivedOffsetDimension(d, id); }
}

std::optional<QRectF> SketchAnnotations::labelRect(const std::string& id) const {
    if (!g_.valid()) return std::nullopt;
    const auto* c = g_.data()->findConstraint(id);
    if (!c || !sketch::isDimensionType(c->type) || hiddenOffsetDimension(*g_.data(), id)) return std::nullopt;
    QFont f;
    f.setPixelSize(DIM_TEXT_PX);
    const QFontMetricsF fm(f);
    const QString t = dimText(*c);
    const QPointF p = labelPos(*c);
    const double w = fm.horizontalAdvance(t) + 6, h = fm.height() + 2;
    return QRectF(p.x() - w / 2, p.y() - h / 2, w, h);
}

std::optional<QRectF> SketchAnnotations::glyphRect(const std::string& constraintId) const {
    for (const auto& g : glyphs())
        if (g.constraint == constraintId) return g.rect;
    return std::nullopt;
}

Point2 SketchAnnotations::glyphOffsetOf(const sketch::Constraint& c) const {
    if (glyphDrag_ && glyphDrag_->first == c.id) return glyphDrag_->second;
    if (c.glyphOffset) return Point2((*c.glyphOffset)[0], (*c.glyphOffset)[1]);
    return Point2::Zero();
}

std::vector<Glyph> SketchAnnotations::glyphs() const {
    std::vector<Glyph> out;
    if (!g_.valid() || !glyphsShown_) return out;
    const auto* d = g_.data();
    auto S = [&](const Point2& q) { return g_.toScreen(q); };
    auto P = [&](const std::string& id) { return g_.pointPos(id); };
    struct Anchor {
        QPointF at, normal;
    };
    auto anchorOf = [&](const std::string& id) -> std::optional<Anchor> {
        if (id == "origin") return Anchor{S(Point2::Zero()), QPointF(0.7071, 0.7071)};
        const auto* e = d->findEntity(id);
        if (!e) return std::nullopt;
        switch (e->type) {
            case sketch::EntityType::Point: return Anchor{S(P(id)), QPointF(0.7071, 0.7071)};
            case sketch::EntityType::Line: {
                const QPointF a = S(P(e->p1)), b = S(P(e->p2)), v = b - a;
                const double l = std::hypot(v.x(), v.y());
                const QPointF n = l > 0 ? QPointF(-v.y() / l, v.x() / l) : QPointF(0, 1);
                return Anchor{(a + b) / 2, n.y() < 0 ? -n : n};
            }
            case sketch::EntityType::Ellipse:
            case sketch::EntityType::EllipseArc: {
                const auto el = g_.ellipseOf(id);
                if (!el) return std::nullopt;
                const Point2 mid = e->type == sketch::EntityType::EllipseArc ? g_.ellipseEntityPolyline(*e, 2)[1]
                                                                             : ellipsePoint(el->first, el->second, PI / 4);
                const QPointF at = S(mid), cs = S(el->first), v = at - cs;
                const double l = std::hypot(v.x(), v.y());
                return Anchor{at, l > 0 ? v / l : QPointF(0, 1)};
            }
            case sketch::EntityType::Circle:
            case sketch::EntityType::Arc: {
                const Point2 c = P(e->center);
                const double r = g_.radius(*e);
                double ang = PI / 4;
                if (e->type == sketch::EntityType::Arc) {
                    const Point2 s0 = P(e->start) - c, s1 = P(e->end) - c;
                    const double sw = geom2::ccwSweepPositive(std::atan2(s0.y(), s0.x()), std::atan2(s1.y(), s1.x()));
                    ang = std::atan2(s0.y(), s0.x()) + sw / 2;
                }
                const Point2 dir(std::cos(ang), std::sin(ang));
                const QPointF at = S(c + r * dir), cs = S(c), v = at - cs;
                const double l = std::hypot(v.x(), v.y());
                return Anchor{at, l > 0 ? v / l : QPointF(0, 1)};
            }
            case sketch::EntityType::Bezier:
            case sketch::EntityType::BSpline: {
                const auto pl = g_.splineEntityPolyline(*e);
                if (pl.size() < 2) return std::nullopt;
                const size_t i = pl.size() / 2;
                const QPointF at = S(pl[i]), v = S(pl[i]) - S(pl[i - 1]);
                const double l = std::hypot(v.x(), v.y());
                const QPointF n = l > 0 ? QPointF(-v.y() / l, v.x() / l) : QPointF(0, 1);
                return Anchor{at, n.y() < 0 ? -n : n};
            }
            default: return std::nullopt;
        }
    };
    auto tangentPoint = [&](const sketch::Constraint& c) -> std::optional<Anchor> {
        const auto* a = d->findEntity(c.refs[0]);
        const auto* b = d->findEntity(c.refs[1]);
        if (!a || !b) return std::nullopt;
        Point2 q;
        if (sketch::isSplineType(b->type)) {
            std::vector<std::string> ends = sketch::isSplineType(a->type) ? sketch::splineEnds(*a)
                                            : a->type == sketch::EntityType::Line ? std::vector<std::string>{a->p1, a->p2}
                                                                                  : std::vector<std::string>{a->start, a->end};
            double best = 1e300;
            for (const auto& se : sketch::splineEnds(*b))
                for (const auto& oe : ends)
                    if (const double dd = (P(se) - P(oe)).norm(); dd < best) best = dd, q = P(se);
            if (best == 1e300) return std::nullopt;
            return Anchor{S(q), QPointF(0.7071, 0.7071)};
        }
        if (a->type == sketch::EntityType::Line) {
            const Point2 p1 = P(a->p1), dv = P(a->p2) - p1, c0 = P(b->center);
            q = dv.squaredNorm() > 0 ? Point2(p1 + (c0 - p1).dot(dv) / dv.squaredNorm() * dv) : p1;
        } else {
            const Point2 c1 = P(a->center), c2 = P(b->center), v = c2 - c1;
            q = v.norm() > 0 ? Point2(c1 + g_.radius(*a) * v.normalized()) : c1;
        }
        return Anchor{S(q), QPointF(0.7071, 0.7071)};
    };
    auto involved = [&](const sketch::Constraint& c) {
        for (const auto& r : c.refs)
            if (isSelected_(r) || (hover_.kind == Hit::Kind::Point && hover_.id == r)) return true;
        return false;
    };
    std::map<std::string, int> perAnchor;
    auto place = [&](const std::string& key, const Anchor& an, const sketch::Constraint& c, const QString& sym) {
        const int k = perAnchor[key]++;
        const QPointF along(-an.normal.y(), an.normal.x());
        QPointF centre = an.at + an.normal * GLYPH_OFFSET_PX + along * (k * (GLYPH_PX + 2));
        if (const Point2 off = glyphOffsetOf(c); off.squaredNorm() > 0)
            if (const auto local = g_.toLocal(centre)) centre = S(*local + off);
        out.push_back({c.id, QRectF(centre.x() - GLYPH_PX / 2.0, centre.y() - GLYPH_PX / 2.0, GLYPH_PX, GLYPH_PX), sym});
    };
    auto at = [&](const std::string& ref, const sketch::Constraint& c, const QString& sym) {
        if (auto an = anchorOf(ref)) place(ref, *an, c, sym);
    };
    for (const auto& c : d->constraints) {
        const auto& t = c.type;
        if (d->groupOfMember(c.id)) continue;
        if (t == "horizontal" || t == "vertical") {
            const QString sym = constraintSymbol(QString::fromStdString(t));
            if (c.refs.size() == 1) at(c.refs[0], c, sym);
            else if (c.refs.size() == 2) {
                auto a = anchorOf(c.refs[0]), b = anchorOf(c.refs[1]);
                if (a && b) {
                    place(c.refs[0] + "|" + c.refs[1], Anchor{(a->at + b->at) / 2, QPointF(0.7071, 0.7071)}, c, sym);
                    const auto* le = d->findEntity(c.refs[1]);
                    if (le && le->type != sketch::EntityType::Point) {
                        out.back().leader = QLineF(a->at, b->at);
                        out.back().symbol = sym + QString::fromUtf8("½");
                    }
                }
            }
        } else if ((t == "parallel" || t == "perpendicular" || t == "equal" || t == "collinear") && c.refs.size() == 2) {
            const QString sym = constraintSymbol(QString::fromStdString(t));
            at(c.refs[0], c, sym);
            at(c.refs[1], c, sym);
        } else if ((t == "tangent" || t == "curvature") && (c.refs.size() == 2 || c.refs.size() == 3)) {
            std::optional<Anchor> an = c.refs.size() == 3 ? anchorOf(c.refs[2]) : tangentPoint(c);
            if (an)
                place("joint:" + std::to_string(std::lround(an->at.x())) + ":" + std::to_string(std::lround(an->at.y())), *an, c,
                      constraintSymbol(QString::fromStdString(t)));
        } else if (t == "concentric" && c.refs.size() == 2) {
            if (const auto* e = d->findEntity(c.refs[0]); e && !e->center.empty()) at(e->center, c, QString::fromUtf8("◎"));
        } else if (t == "midpoint" && !c.refs.empty()) {
            at(c.refs[0], c, QString::fromUtf8("◆"));
        } else if (t == "symmetric" && c.refs.size() == 3) {
            at(c.refs[2], c, QString::fromUtf8("⇋"));
        } else if ((t == "translate" || t == "rotate") && c.refs.size() >= 2) {
            at(c.refs[1], c, constraintSymbol(QString::fromStdString(t)));
        } else if (t == "fix" && !c.refs.empty()) {
            const auto* e = d->findEntity(c.refs[0]);
            at(e && e->type == sketch::EntityType::Circle ? e->center : c.refs[0], c, QString::fromUtf8("⚓"));
        } else if ((t == "coincident" || t == "carrierJoint" || t == "pointOnObject") && !c.refs.empty() && involved(c)) {
            at(c.refs[0], c, QString::fromUtf8(t == "pointOnObject" ? "⌒" : "●"));
        }
    }
    return out;
}

std::optional<DimPrims> SketchAnnotations::dimensionPrims(const sketch::Constraint& c, const QPointF& L) const {
    const auto Lp = g_.toLocal(L);
    if (!Lp) return std::nullopt;
    auto S = [&](const Point2& q) { return g_.toScreen(q); };
    auto P = [&](const std::string& id) { return g_.pointPos(id); };
    auto lenS = [](const QPointF& v) { return std::hypot(v.x(), v.y()); };
    auto unitS = [&](const QPointF& v) { const double l = lenS(v); return l > 0 ? v / l : QPointF(1, 0); };
    auto unit = [](const Point2& v) { return v.squaredNorm() > 0 ? Point2(v.normalized()) : Point2(1, 0); };
    auto foot = [](const Point2& q, const std::pair<Point2, Point2>& le) {
        const Point2 a = le.first, dv = le.second - le.first;
        return dv.squaredNorm() > 0 ? Point2(a + (q - a).dot(dv) / dv.squaredNorm() * dv) : a;
    };
    DimPrims out;
    auto addArrows = [&](const QPointF& a, const QPointF& b) {
        const double l = lenS(b - a);
        if (l <= 1) return;
        if (l >= DIM_ARROWS_INSIDE_MIN_PX) {
            out.arrows.push_back({a, a - b});
            out.arrows.push_back({b, b - a});
            return;
        }
        const QPointF u = unitS(b - a);
        out.arrows.push_back({a, b - a});
        out.arrows.push_back({b, a - b});
        out.dimension.push_back(QLineF(a, a - u * DIM_ARROW_STUB_PX));
        out.dimension.push_back(QLineF(b, b + u * DIM_ARROW_STUB_PX));
    };
    const auto& t = c.type;
    if (t == "weight") {
        if (c.refs.empty()) return std::nullopt;
        const QPointF A = S(P(c.refs[0]));
        if (lenS(L - A) > 1) out.extension.push_back(QLineF(A, L));
        return out;
    }
    if (t == "length" || t == "distance" || t == "distanceX" || t == "distanceY") {
        Point2 A, B;
        if (t == "length") {
            const auto* sp = c.refs.empty() ? nullptr : g_.data()->findEntity(c.refs[0]);
            if (sp && sketch::isSplineType(sp->type)) {
                const auto poly = g_.splineEntityPolyline(*sp);
                if (poly.empty()) return std::nullopt;
                const QPointF M = S(poly[poly.size() / 2]);
                if (lenS(L - M) > 1) out.extension.push_back(QLineF(M, L));
                return out;
            }
            const auto le = c.refs.empty() ? std::nullopt : g_.lineEnds(c.refs[0]);
            if (!le) return std::nullopt;
            A = le->first, B = le->second;
        } else if (c.refs.size() == 2 && c.arc && curveDistancePoints(c)) {
            const auto ab = *curveDistancePoints(c);
            A = ab.first, B = ab.second;
        } else if (c.refs.size() == 2 && c.arc) {
            const bool far = *c.arc == "far" || *c.arc == "insideFar";
            const bool inside = *c.arc == "inside" || *c.arc == "insideFar";
            const auto cc = g_.circleOf(c.refs[1]);
            if (!cc) return std::nullopt;
            const Point2 o = cc->first;
            const double r = cc->second;
            const auto c1 = g_.circleOf(c.refs[0]);
            if (inside && c1) {
                const bool secondOuter = !(c.branch && c.branch->kind == sketch::Branch::Kind::Side && c.branch->side < 0);
                const Point2 oo = secondOuter ? o : c1->first, oi = secondOuter ? c1->first : o;
                const double ro = secondOuter ? r : c1->second, ri = secondOuter ? c1->second : r;
                const Point2 w = oi - oo;
                Point2 u = w.norm() > 1e-9 ? Point2(w.normalized()) : unit(*Lp - oo);
                if (far) u = -u;
                const Point2 inner = oi + u * ri, outer = oo + u * ro;
                A = secondOuter ? inner : outer;
                B = secondOuter ? outer : inner;
            } else if (c1) {
                const Point2 o1 = c1->first, u12 = unit(o - o1);
                const double r1 = c1->second;
                A = far ? Point2(o1 - u12 * r1) : Point2(o1 + u12 * r1);
                B = far ? Point2(o + u12 * r) : Point2(o - u12 * r);
            } else if (const auto le = g_.lineEnds(c.refs[0])) {
                const Point2 f = foot(o, *le), u = unit(o - f);
                A = f;
                if (c.branch && c.branch->kind == sketch::Branch::Kind::Side) {
                    const Point2 dv = le->second - le->first;
                    const Point2 nl = dv.squaredNorm() > 0 ? Point2(Point2(-dv.y(), dv.x()).normalized()) : Point2(0, 1);
                    B = o + nl * ((far ? 1.0 : -1.0) * c.branch->side * r);
                } else {
                    B = far ? Point2(o + u * r) : Point2(o - u * r);
                }
            } else {
                const Point2 q = P(c.refs[0]), u = unit(q - o);
                A = q;
                B = far ? Point2(o - u * r) : Point2(o + u * r);
            }
        } else if (c.refs.size() == 2 && g_.lineEnds(c.refs[0]) && g_.lineEnds(c.refs[1])) {
            const auto l0 = *g_.lineEnds(c.refs[0]);
            const Point2 q = 0.5 * (l0.first + l0.second);
            A = q, B = foot(q, *g_.lineEnds(c.refs[1]));
        } else if (c.refs.size() == 2 && g_.lineEnds(c.refs[1])) {
            const Point2 q = P(c.refs[0]);
            A = q, B = foot(q, *g_.lineEnds(c.refs[1]));
            if (c.diametral) {
                sketch::SketchData sd = *g_.data();
                sd.projections = g_.active().projections;
                if (api::sketchops::diametralAxisAtPoint(sd, c, &g_.active().result.state)) A = 2 * A - B, std::swap(A, B);
                else B = 2 * B - A;
            }
        } else if (c.refs.size() == 2) {
            A = P(c.refs[0]), B = P(c.refs[1]);
            if (c.diametral) {
                sketch::SketchData sd = *g_.data();
                sd.projections = g_.active().projections;
                const int i = api::sketchops::diametralAxisRef(sd, g_.active().result.state, c).value_or(0);
                const Point2 axis = i == 0 ? A : B, other = i == 0 ? B : A;
                A = other, B = 2 * axis - other;
            }
        } else {
            return std::nullopt;
        }
        Point2 u = unit(B - A);
        if (t == "distanceX") u = Point2(1, 0);
        if (t == "distanceY") u = Point2(0, 1);
        const Point2 n(-u.y(), u.x());
        const Point2 A2 = A + n * (*Lp - A).dot(n), B2 = B + n * (*Lp - B).dot(n);
        for (const auto& [from, to] : {std::pair{A, A2}, std::pair{B, B2}}) {
            const QPointF f = S(from), e = S(to);
            if (lenS(e - f) > 1) out.extension.push_back(QLineF(f, e + unitS(e - f) * 3));
        }
        out.dimension.push_back(QLineF(S(A2), S(B2)));
        const Point2 ud = unit(B2 - A2);
        const double sl = (*Lp - A2).dot(ud), total = (B2 - A2).norm();
        if (sl < 0) out.dimension.push_back(QLineF(S(A2), S(A2 + ud * sl)));
        if (sl > total) out.dimension.push_back(QLineF(S(B2), S(A2 + ud * sl)));
        addArrows(S(A2), S(B2));
        return out;
    }
    if (t == "radius" || t == "diameter") {
        const auto cc = c.refs.empty() ? std::nullopt : g_.circleOf(c.refs[0]);
        if (!cc) return std::nullopt;
        const Point2 c0 = cc->first;
        const double r = cc->second;
        const Point2 v = unit(*Lp - c0);
        const QPointF C = S(c0), Q = S(c0 + v * r);
        if (t == "radius") {
            out.dimension.push_back(QLineF(C, L));
            out.arrows.push_back({Q, Q - C});
        } else {
            const QPointF Q2 = S(c0 - v * r);
            out.dimension.push_back(QLineF(Q2, (*Lp - c0).norm() > r ? L : Q));
            addArrows(Q2, Q);
        }
        return out;
    }
    if (t == "semiMajor" || t == "semiMinor" || t == "ellipseAngle") {
        const auto el = c.refs.empty() ? std::nullopt : g_.ellipseOf(c.refs[0]);
        if (!el) return std::nullopt;
        const Point2 c0 = el->first;
        const auto& sh = el->second;
        const Point2 u(std::cos(sh.angle), std::sin(sh.angle)), v(-u.y(), u.x());
        const QPointF C = S(c0);
        if (t != "ellipseAngle") {
            const QPointF E = S(t == "semiMajor" ? Point2(c0 + sh.rx * u) : Point2(c0 + sh.ry * v));
            out.dimension.push_back(QLineF(C, E));
            out.arrows.push_back({E, E - C});
            if (lenS(L - E) > 1) out.extension.push_back(QLineF(E, L));
            return out;
        }
        const double rs = (*Lp - c0).norm();
        if (lenS(L - C) < 2 || rs <= 0) return std::nullopt;
        double a = std::fmod(sh.angle, PI);
        if (a < 0) a += PI;
        auto ptAt = [&](double ang) { return S(c0 + rs * Point2(std::cos(ang), std::sin(ang))); };
        out.extension.push_back(QLineF(C, ptAt(0)));
        out.extension.push_back(QLineF(C, ptAt(a)));
        const int n = 32;
        for (int i = 0; i < n; ++i) out.dimension.push_back(QLineF(ptAt(a * i / n), ptAt(a * (i + 1) / n)));
        if (a > 1e-9) out.arrows.push_back({ptAt(a), ptAt(a) - ptAt(a * (n - 1) / n)});
        return out;
    }
    auto addArc = [&](const Point2& O, double R, double a0, double sweep) {
        auto ptAt = [&](double a) { return S(O + R * Point2(std::cos(a), std::sin(a))); };
        const int n = std::max(8, int(std::ceil(32 * sweep / PI)));
        for (int i = 0; i < n; ++i) out.dimension.push_back(QLineF(ptAt(a0 + sweep * i / n), ptAt(a0 + sweep * (i + 1) / n)));
        out.arrows.push_back({ptAt(a0), ptAt(a0) - ptAt(a0 + sweep / n)});
        out.arrows.push_back({ptAt(a0 + sweep), ptAt(a0 + sweep) - ptAt(a0 + sweep * (n - 1) / n)});
    };
    auto addExtension = [&](const Point2& from, const Point2& to) {
        const QPointF f = S(from), e = S(to);
        if (lenS(e - f) > 1) out.extension.push_back(QLineF(f, e + unitS(e - f) * 3));
    };
    if (t == "angle" && c.refs.size() == 2) {
        const auto f = angleFrame(c);
        if (!f) return std::nullopt;
        const Point2 O = f->O;
        const double R = (*Lp - O).norm();
        if (lenS(L - S(O)) < 2 || R <= 0) return std::nullopt;
        const auto sec = api::sketchops::angleSector(f->d1, f->d2, geom2::angleOf(Point2(*Lp - O)), f->signs);
        for (int i = 0; i < 2; ++i) {
            const auto le = g_.lineEnds(c.refs[size_t(i)]);
            const Point2 s = double(sec.drawn[size_t(i)]) * (i == 0 ? f->d1 : f->d2);
            const double ta = (le->first - O).dot(s), tb = (le->second - O).dot(s);
            const double tmin = std::min(ta, tb), tmax = std::max(ta, tb), eps = 1e-6 * std::max(1.0, R);
            if (R > tmax + eps) addExtension(O + tmax * s, O + R * s);
            else if (R < tmin - eps) addExtension(O + tmin * s, O + R * s);
        }
        addArc(O, R, sec.a0, sec.phi);
        return out;
    }
    if (t == "arcAngle" || t == "arcLength") {
        const auto f = arcFrame(c);
        if (!f) return std::nullopt;
        const double R = (*Lp - f->center).norm();
        if (lenS(L - S(f->center)) < 2 || R <= 0) return std::nullopt;
        const double eps = 1e-6 * std::max(1.0, f->radius);
        for (int end = 0; end < 2; ++end) {
            const double a = end == 0 ? f->a0 : f->a0 + f->sweep;
            const double r = f->r0 >= 0 ? (end == 0 ? f->r0 : f->r1) : f->radius;
            const Point2 e(std::cos(a), std::sin(a));
            if (std::abs(R - r) > eps) addExtension(f->center + r * e, f->center + R * e);
        }
        addArc(f->center, R, f->a0, f->sweep);
        return out;
    }
    return std::nullopt;
}

bool SketchAnnotations::drawDimensionGeometry(QPainter& p, const sketch::Constraint& c, const QPointF& L, const QColor& col) const {
    const auto prims = dimensionPrims(c, L);
    if (!prims) return false;
    p.setPen(QPen(col, 1));
    for (const auto& l : prims->extension) p.drawLine(l);
    for (const auto& l : prims->dimension) p.drawLine(l);
    for (const auto& [tip, dir] : prims->arrows) {
        const double l = std::hypot(dir.x(), dir.y());
        const QPointF u = l > 0 ? dir / l : QPointF(1, 0), n(-u.y(), u.x());
        const QPointF base = tip - u * DIM_ARROW_PX;
        p.setBrush(col);
        p.setPen(Qt::NoPen);
        p.drawPolygon(QPolygonF{tip, base + n * 3, base - n * 3});
        p.setBrush(Qt::NoBrush);
    }
    return true;
}

double SketchAnnotations::dimensionLineDistance(const sketch::Constraint& c, const QPointF& s) const {
    if (!g_.valid() || !sketch::isDimensionType(c.type) || hiddenOffsetDimension(*g_.data(), c.id)) return 1e18;
    const auto prims = dimensionPrims(c, labelPos(c));
    if (!prims) return 1e18;
    double best = 1e18;
    for (const auto& l : prims->dimension) best = std::min(best, segDist(s, l.p1(), l.p2()));
    return best;
}

SketchAnnotations::SketchAnnotations(SketchGeometry g, api::Session& session, std::function<bool(const std::string&)> isSelected,
                                     Hit hover, bool glyphsShown, std::optional<std::pair<std::string, Point2>> labelOverride)
    : g_(std::move(g)), session_(session), isSelected_(std::move(isSelected)), hover_(std::move(hover)), glyphsShown_(glyphsShown),
      labelOverride_(std::move(labelOverride)) {}
void SketchAnnotations::setGlyphDrag(const std::string& constraintId, const Point2& offset) {
    glyphDrag_ = std::pair{constraintId, offset};
}

}
