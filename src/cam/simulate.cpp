// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "cam/simulate.h"
#include "cam/cam_internal.h"

#include "kernel/kernel_measure.h"
#include "toolpath/operations.h"

#include <algorithm>
#include <cmath>

namespace construe::cam {

Result<MachiningSimulation> simulateMachining(const kernel::Kernel& k, const Machining& m, const kernel::Shape& part, const StockShape& stock,
                                              const std::vector<std::vector<OperationPath>>& paths, const SimulationParams& p, const Cancel* cancel) {
    MachiningSimulation res;
    res.lathe = m.machine.lathe();
    const BBox3 pb = kernel::measure(k).bbox(part);
    for (const auto& ps : paths)
        for (const auto& op : ps) res.total += toolpath::expand(op.path, Point3::Zero(), p.chord).size();
    if (res.lathe) {
        if (m.setups.empty()) return res;
        const SetupFrame f = setupFrame(m.setups[0], stock.box, pb);
        auto ps = toSetup(k, part, f);
        if (!ps) return ps.error();
        auto prof = toolpath::turnProfile(k, *ps, Point3::Zero(), Vec3::UnitZ(), CAM_CHORD);
        if (!prof) return prof.error();
        cutsim::TurnStock rest = cutsim::TurnStock::bar(f.stock.min().z(), f.stock.max().z(), stock.ro, stock.ri, p.step / 4);
        const cutsim::TurnStock part2 = cutsim::TurnStock::fromProfile(prof->outer, prof->bore, f.stock.min().z(), f.stock.max().z(), p.step / 4);
        size_t done = 0;
        for (size_t s = 0; s < paths.size() && done < p.limit; ++s)
            for (const auto& op : paths[s]) {
                if (cancelled(cancel)) return Error("CAM_CANCELLED");
                const Operation* o = nullptr;
                for (const auto& x : m.setups[s].operations)
                    if (x.id == op.operation) o = &x;
                const Tool* t = o ? m.tool(o->tool) : nullptr;
                const double rn = t ? t->param("noseRadius", t->kind == "turnGroove" ? 0.2 : 0.4) : 0.4;
                const bool internal = o && o->params.value("internal", false);
                Point3 at(stock.ro + 10, 0, f.stock.max().z() + 10);
                for (const auto& mv : op.path.moves) {
                    if (done >= p.limit) break;
                    if (mv.kind == toolpath::MoveKind::Feed && t && t->kind == "turnGroove") {
                        rest.cutGroove(t->param("width", 3), rn, at, mv.to);
                        ++done;
                    } else if (mv.kind == toolpath::MoveKind::Feed) {
                        rest.cut(rn, at, mv.to, internal);
                        ++done;
                    } else if (mv.kind == toolpath::MoveKind::Cycle && t) {
                        rest.cut(t->diameter() / 2, Point3(0, 0, mv.cycle.retract), Point3(0, 0, mv.cycle.bottom + t->diameter() / 2), true);
                        ++done;
                    } else if (mv.kind == toolpath::MoveKind::Rapid) {
                        ++done;
                    }
                    if (mv.kind == toolpath::MoveKind::Feed || mv.kind == toolpath::MoveKind::Rapid) at = mv.to;
                }
                res.setup = s;
                res.operation = op.operation;
                res.tool = Point3(f.rotation.transpose() * (at + f.zero));
            }
        res.segments = done;
        res.comparison = cutsim::compareTurn(rest, part2, p.tolerance);
        res.surface = cutsim::turnSurface(rest, &part2, p.tolerance, 48);
        for (auto& v : res.surface.vertices) {
            const Point3 q = f.rotation.transpose() * (Point3(v[0], v[1], v[2]) + f.zero);
            v = {float(q.x()), float(q.y()), float(q.z())};
        }
        res.volume = rest.volume();
        res.partVolume = part2.volume();
        return res;
    }
    const BBox3 grid(stock.box.min() - Vec3::Constant(p.step), stock.box.max() + Vec3::Constant(p.step));
    cutsim::Stock rest;
    if (stock.kind == "body") {
        auto b = cutsim::Stock::fromBody(k, stock.body, grid, p.step, p.chord, cancel);
        if (!b) return b.error();
        rest = *b;
    } else {
        rest = cutsim::Stock::box(stock.box, p.step);
    }
    size_t done = 0;
    for (size_t s = 0; s < paths.size() && s < m.setups.size(); ++s) {
        if (done >= p.limit) break;
        const SetupFrame f = setupFrame(m.setups[s], stock.box, pb);
        cutsim::Stock local = rest.moved(f.rotation, -f.zero);
        for (const auto& op : paths[s]) {
            if (done >= p.limit) break;
            if (cancelled(cancel)) return Error("CAM_CANCELLED");
            const Operation* o = nullptr;
            for (const auto& x : m.setups[s].operations)
                if (x.id == op.operation) o = &x;
            const Tool* t = o ? m.tool(o->tool) : nullptr;
            if (!t || op.error) continue;
            cutsim::Simulation sim(local, op.path, t->shape(), Point3(0, 0, f.stock.max().z() + CAM_CLEARANCE), p.chord);
            const size_t want = std::min(sim.size(), p.limit - done);
            sim.advance(want);
            done += want;
            for (const auto& c : sim.collisions()) {
                cutsim::Collision cc = c;
                cc.at = Point3(f.rotation.transpose() * (c.at + f.zero));
                res.collisions.push_back({s, op.operation, cc});
            }
            local = sim.stock();
            res.setup = s;
            res.operation = op.operation;
            res.tool = Point3(f.rotation.transpose() * (sim.tool() + f.zero));
        }
        rest = local.moved(f.rotation.transpose(), f.rotation.transpose() * f.zero);
    }
    res.segments = done;
    auto partStock = cutsim::Stock::fromBody(k, part, rest.bounds(), p.step, p.chord, cancel);
    if (!partStock) return partStock.error();
    res.comparison = cutsim::compare(rest, *partStock, p.tolerance);
    res.surface = cutsim::surface(rest, &*partStock, p.tolerance);
    res.volume = rest.volume();
    res.partVolume = partStock->volume();
    return res;
}

}
