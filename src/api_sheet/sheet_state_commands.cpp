// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sheet/sheet.h"
#include "regen/part_model.h"
#include "sheet/features.h"
#include "sketch/data.h"
#include "sheet/model.h"

#include <optional>

namespace construe::api {

using namespace sheet_detail;

namespace {

Error stateError(const std::string& detail) { return Error("SHEET_CUT_STATE").with("detail", detail); }

std::array<double, 9> frameArray(const Point3& o, const Vec3& x, const Vec3& y) {
    return {o.x(), o.y(), o.z(), x.x(), x.y(), x.z(), y.x(), y.y(), y.z()};
}

template <class F>
Result<int> oneWall(const std::vector<sketch::Region>& regions, F wallOf) {
    if (regions.empty()) return stateError("empty");
    std::optional<int> wall;
    for (const auto& r : regions) {
        const auto w = wallOf(r);
        if (!w) return stateError("wall");
        if (wall && *wall != *w) return stateError("walls");
        wall = w;
    }
    return *wall;
}

}

Status SheetApi::setSketchSheetState(const std::string& sketchId, const std::string& state) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (const auto open = self().openSketch()) return Error("API_SKETCH_OPEN").with("id", *open);
    if (state != "flat" && state != "folded") return badArg("state");
    const doc::Document& d = self().doc();
    const int idx = d.active().indexOf(sketchId);
    if (idx < 0) return notFound(sketchId);
    const doc::Feature& f = *d.active().features()[size_t(idx)];
    const auto* sd = f.sketchData();
    if (!sd) return Error("API_NOT_SKETCH").with("id", sketchId);
    if (sd->plane.sheetFlat == (state == "flat")) return okStatus();
    for (const auto& e : sd->entities)
        if (e.type == sketch::EntityType::Projected && !sketch::isAxisProjectionSource(e.source)) return stateError("references");
    PartResultPtr pr = self().regenResult();
    regen::StatePtr before;
    if (pr && idx == 0) before = pr->initial;
    else if (pr && idx > 0)
        if (auto a = pr->after.find(d.active().features()[size_t(idx) - 1]->id()); a != pr->after.end()) before = a->second;
    if (!before || !before->sheet || !before->sheet->model || before->sheet->body.empty()) return Error("SHEET_NO_WALL");
    const sheet::Model& m = *before->sheet->model;
    const regen::SketchEntry* se = nullptr;
    if (auto a = pr->after.find(sketchId); a != pr->after.end() && a->second)
        if (auto it = a->second->sketches.find(sketchId); it != a->second->sketches.end()) se = &it->second;
    if (!se) return Error("API_STATE_UNAVAILABLE").with("detail", std::string("sketch not evaluated"));
    const Plane& W = se->frame;
    const double T = m.params.thickness;
    std::array<double, 9> frame{};
    if (state == "flat") {
        auto wall = oneWall(se->result.profiles.regions,
                            [&](const sketch::Region& r) { return sheet::wallUnder(m, W.normal, W.toWorld(r.interiorPoint)); });
        if (!wall) return wall.error();
        const Transform3 G = sheet::fold(m, *wall).inverse();
        Point3 o = G * W.origin;
        o.z() = T;
        Vec3 x = G.linear() * W.x, y = G.linear() * W.y;
        x.z() = 0, y.z() = 0;
        frame = frameArray(o, x.normalized(), y.normalized());
    } else {
        const Transform3 toFlat = m.root.inverse();
        auto wall = oneWall(se->result.profiles.regions, [&](const sketch::Region& r) -> std::optional<int> {
            const Vec3 q = toFlat * W.toWorld(r.interiorPoint);
            for (size_t i = 0; i < m.pieces.size(); ++i)
                if (m.pieces[i].kind == sheet::Piece::Kind::Wall && sheet::insidePiece(m.pieces[i], Point2(q.x(), q.y()), sheet::SHEET_MATCH_TOL))
                    return int(i);
            return std::nullopt;
        });
        if (!wall) return wall.error();
        const Transform3 F = sheet::fold(m, *wall);
        Point3 o = toFlat * W.origin;
        o.z() = T;
        const Vec3 lx = toFlat.linear() * W.x, ly = toFlat.linear() * W.y;
        frame = frameArray(F * o, (F.linear() * lx).normalized(), (F.linear() * ly).normalized());
    }
    doc::Document nd = d;
    auto nf = std::make_shared<doc::Feature>(f);
    auto* nsd = nf->sketchData();
    nsd->plane = sketch::Plane{};
    nsd->plane.frame = frame;
    nsd->plane.sheetFlat = state == "flat";
    nf->refHints().reset();
    nd.active().features()[size_t(idx)] = nf;
    return self().commit(std::move(nd), state == "flat" ? "undo.sketchToFlat" : "undo.sketchToFolded", {sketchId});
}

}
