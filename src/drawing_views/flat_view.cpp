// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/flat_view.h"

#include "base_util/number_format.h"
#include "drawing_views/primitive_builders.h"
#include "regen/sheet_part.h"
#include "regen/rebuild.h"
#include "regen/part_queries.h"
#include "regen/connections.h"
#include "sheet/model.h"
#include "sheet/features.h"
#include "sheet/bodies.h"
#include "sheet/layouts.h"
#include "base_geom/spline.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

namespace construe::drawing {

std::vector<FlatBend> flatBends(const ModelProvider& models, const doc::DrawingView& base) {
    std::vector<FlatBend> out;
    if (!base.flat()) return out;
    auto st = models.model(base.refFile(), regen::viewModelKeyElement(base));
    if (!st || !*st || !regen::hasFlatPattern(**st)) return out;
    const sheet::Model& m = *(*st)->sheet->model;
    if (m.pieces.empty()) return out;
    const Transform3 F0 = sheet::fold(m, 0);
    const double T = m.params.thickness;
    const Vec3 N = (F0.linear() * Vec3::UnitZ()).normalized();
    std::map<std::string, int> perFeature;
    std::map<int, std::string> lineName;
    std::map<int, int> parts;
    const auto lines = sheet::bendLines(m);
    const auto groups = sheet::bendLineGroups(m);
    for (size_t i = 0; i < lines.size(); ++i) {
        const auto& bl = lines[i];
        const int g = i < groups.size() ? groups[i].line : int(i);
        if (!lineName.count(g)) lineName[g] = bl.feature + "#" + std::to_string(++perFeature[bl.feature]);
        FlatBend b;
        b.name = i < groups.size() && !groups[i].main ? lineName[g] + "." + std::to_string(++parts[g] + 1) : lineName[g];
        b.a = F0 * Point3(bl.a.x(), bl.a.y(), T / 2);
        b.b = F0 * Point3(bl.b.x(), bl.b.y(), T / 2);
        b.normal = N;
        b.up = bl.up;
        b.angle = bl.angle;
        b.radius = bl.radius;
        if ((b.b - b.a).norm() > 1e-9) out.push_back(std::move(b));
    }
    return out;
}

bool isBendPart(const FlatBend& b) {
    const auto hash = b.name.rfind('#');
    return hash != std::string::npos && b.name.find('.', hash) != std::string::npos;
}

bool facesFlat(const std::vector<FlatBend>& bends, const Vec3& n) {
    return !bends.empty() && 1 - std::abs(bends.front().normal.dot(n.normalized())) <= FLAT_FACING_TOL;
}

std::pair<std::string, std::string> bendNoteText(const FlatBend& b, const Vec3& n, bool gost) {
    const bool up = b.normal.dot(n) >= 0 ? b.up : !b.up;
    const std::string deg = localizeNumber(fixedTrimmed(b.angle * 180 / std::numbers::pi, 2)) + "\xC2\xB0";
    const std::string r = "R" + localizeNumber(fixedTrimmed(b.radius, 2));
    if (gost) return {"\xD0\x9B\xD0\xB8\xD0\xBD\xD0\xB8\xD1\x8F \xD1\x81\xD0\xB3\xD0\xB8\xD0\xB1\xD0\xB0",
                      std::string(up ? "\xD0\xB2\xD0\xB2\xD0\xB5\xD1\x80\xD1\x85" : "\xD0\xB2\xD0\xBD\xD0\xB8\xD0\xB7") +
                          " " + deg + ", " + r};
    return {"BEND LINE", std::string(up ? "UP" : "DOWN") + " " + deg + " " + r};
}

namespace {

struct Box {
    Point2 lo, hi;
    bool overlaps(const Box& o) const { return lo.x() < o.hi.x() && o.lo.x() < hi.x() && lo.y() < o.hi.y() && o.lo.y() < hi.y(); }
};

}

void appendFlatBends(const std::vector<FlatBend>& bends, const Vec3& n, const std::function<Point2(const Point3&)>& toView,
                     const std::function<Point2(const Point2&)>& toSheet, bool gost, bool notes, const std::string& prefix,
                     std::vector<Primitive>& prims) {
    if (!facesFlat(bends, n)) return;
    struct Placed {
        const FlatBend* b;
        Point2 a, e;
    };
    std::vector<Placed> lines;
    for (const auto& b : bends) {
        Point2 p = toSheet(toView(b.a)), q = toSheet(toView(b.b));
        prims.push_back(makeLine(p, q, LineType::DashDotDot, Weight::Thin, prefix + "bend"));
        if (q.y() < p.y() - 1e-9 || (std::abs(q.y() - p.y()) <= 1e-9 && q.x() < p.x())) std::swap(p, q);
        lines.push_back({&b, p, q});
    }
    if (!notes) return;
    std::stable_sort(lines.begin(), lines.end(), [](const Placed& x, const Placed& y) { return x.e.x() < y.e.x(); });
    std::vector<Box> taken;
    for (const auto& l : lines) {
        if (isBendPart(*l.b)) continue;
        const auto [top, bottom] = bendNoteText(*l.b, n, gost);
        const double w = std::max(textWidthOrEstimate(top, BEND_NOTE_TEXT_MM), textWidthOrEstimate(bottom, BEND_NOTE_TEXT_MM)) +
                         2 * BEND_NOTE_GAP_MM;
        Point2 dir = l.e - l.a;
        dir = dir.norm() > 1e-12 ? Point2(dir.normalized()) : Point2(0, 1);
        if (dir.y() < 0.5) dir = Point2(std::sqrt(0.5), std::sqrt(0.5));
        const double h = BEND_NOTE_TEXT_MM + BEND_NOTE_GAP_MM;
        Point2 Q = l.e;
        Box box{};
        for (int i = 0; i < BEND_NOTE_TRIES; ++i) {
            Q = l.e + (BEND_NOTE_LEADER_MM + BEND_NOTE_STEP_MM * i) * dir;
            box = {Point2(Q.x(), Q.y() - h), Point2(Q.x() + w, Q.y() + h)};
            if (std::none_of(taken.begin(), taken.end(), [&](const Box& t) { return t.overlaps(box); })) break;
        }
        taken.push_back(box);
        prims.push_back(makeLine(l.e, Q, LineType::Solid, Weight::Thin, prefix + "bendNote"));
        prims.push_back(makeLine(Q, Point2(Q.x() + w, Q.y()), LineType::Solid, Weight::Thin, prefix + "bendNote"));
        prims.push_back(makeText(Point2(Q.x() + BEND_NOTE_GAP_MM, Q.y() + BEND_NOTE_GAP_MM), top, BEND_NOTE_TEXT_MM, "left bottom",
                                 prefix + "bendNote"));
        prims.push_back(makeText(Point2(Q.x() + BEND_NOTE_GAP_MM, Q.y() - BEND_NOTE_GAP_MM), bottom, BEND_NOTE_TEXT_MM, "left top",
                                 prefix + "bendNote"));
    }
}

namespace {

bool sameFace(const std::string& face, const std::string& ref, const std::string& refBase) {
    return !face.empty() && (face == ref || face == refBase);
}

std::vector<Point2> loopPolyline(const sheet::Loop& loop) {
    std::vector<Point2> pts;
    const double turn = 2 * std::numbers::pi;
    for (const auto& s : loop) {
        switch (s.kind) {
        case sheet::Seg::Kind::Line: pts.push_back(s.a); break;
        case sheet::Seg::Kind::Circle:
            for (int i = 0; i < FLAT_OVERLAY_SEGMENTS; ++i) {
                const double t = turn * i / FLAT_OVERLAY_SEGMENTS;
                pts.push_back(s.c + s.r * Point2(std::cos(t), std::sin(t)));
            }
            break;
        case sheet::Seg::Kind::Arc: {
            const double t0 = std::atan2(s.a.y() - s.c.y(), s.a.x() - s.c.x());
            double sweep = std::atan2(s.b.y() - s.c.y(), s.b.x() - s.c.x()) - t0;
            while (sweep <= 0) sweep += turn;
            const int k = std::max(1, int(std::ceil(FLAT_OVERLAY_SEGMENTS * sweep / turn)));
            for (int i = 0; i < k; ++i) {
                const double t = s.rev ? t0 + sweep * (k - i) / k : t0 + sweep * i / k;
                pts.push_back(s.c + s.r * Point2(std::cos(t), std::sin(t)));
            }
            break;
        }
        case sheet::Seg::Kind::Spline: {
            if (!spline::validate(s.curve).empty()) {
                pts.push_back(s.rev ? s.b : s.a);
                break;
            }
            const spline::Flat f = spline::expand(s.curve);
            for (int i = 0; i < FLAT_OVERLAY_SEGMENTS; ++i) {
                const double u = double(s.rev ? FLAT_OVERLAY_SEGMENTS - i : i) / FLAT_OVERLAY_SEGMENTS;
                pts.push_back(spline::eval(f, f.a + (f.b - f.a) * u));
            }
            break;
        }
        }
    }
    return pts;
}

}

FlatOverlay flatOverlay(const ModelProvider& models, const doc::DrawingView& base, const Vec3& n) {
    FlatOverlay out;
    if (base.flatOverlay().empty() || base.flat()) return out;
    out.status = FlatOverlay::Status::Lost;
    auto st = models.model(base.refFile(), regen::drawingModelElement(base.refElement(), base.exploded()));
    if (!st || !*st || !(*st)->sheet || !(*st)->sheet->model) return out;
    const sheet::Model& m = *(*st)->sheet->model;
    const std::string& ref = base.flatOverlay();
    const std::string refBase = ref.substr(0, std::min(ref.find('#'), ref.find('[')));
    int zone = -1;
    for (size_t i = 0; i < m.pieces.size() && zone < 0; ++i) {
        const auto& p = m.pieces[i];
        if (p.kind == sheet::Piece::Kind::Wall && (sameFace(p.faceA, ref, refBase) || sameFace(p.faceB, ref, refBase)))
            zone = p.parent;
        else if (p.kind == sheet::Piece::Kind::Bend && (sameFace(p.faceIn, ref, refBase) || sameFace(p.faceOut, ref, refBase) ||
                                                         sameFace(p.faceA, ref, refBase) || sameFace(p.faceB, ref, refBase)))
            zone = int(i);
    }
    if (zone < 0 || m.pieces[size_t(zone)].kind != sheet::Piece::Kind::Bend || m.pieces[size_t(zone)].parent < 0) return out;
    const int support = m.pieces[size_t(zone)].parent;
    const Transform3 F = sheet::fold(m, support);
    const Vec3 N = (F.linear() * Vec3::UnitZ()).normalized();
    if (1 - std::abs(N.dot(n.normalized())) > FLAT_FACING_TOL) {
        out.status = FlatOverlay::Status::View;
        return out;
    }
    std::vector<bool> inPart(m.pieces.size(), false);
    inPart[size_t(zone)] = true;
    for (bool grown = true; grown;) {
        grown = false;
        for (size_t i = 0; i < m.pieces.size(); ++i)
            if (!inPart[i] && m.pieces[i].parent >= 0 && size_t(m.pieces[i].parent) < m.pieces.size() &&
                inPart[size_t(m.pieces[i].parent)]) {
                inPart[i] = true;
                grown = true;
            }
    }
    auto add = [&](const sheet::Loop& loop) {
        std::vector<Point3> w;
        for (const auto& q : loopPolyline(loop)) w.push_back(F * Point3(q.x(), q.y(), 0));
        if (w.size() >= 2) out.loops.push_back(std::move(w));
    };
    for (size_t i = 0; i < m.pieces.size(); ++i) {
        if (!inPart[i]) continue;
        add(m.pieces[i].region.outer);
        for (const auto& h : m.pieces[i].region.holes) add(h);
    }
    out.status = FlatOverlay::Status::Ok;
    return out;
}

}
