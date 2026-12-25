// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "cam/analysis.h"
#include "cam/cam_internal.h"
#include "cam/planning.h"

#include "base_geom/constants.h"
#include "base_geom/geom2.h"
#include "kernel/kernel_measure.h"
#include "toolpath/operations.h"

#include <algorithm>
#include <cmath>

namespace construe::cam {

namespace {

toolpath::Move mv(toolpath::MoveKind k) {
    toolpath::Move m;
    m.kind = k;
    return m;
}

std::vector<HoleInfo> holesOf(const kernel::Kernel& k, const kernel::Shape& s, const BodyInfo& info, const std::vector<int>& faces) {
    std::vector<HoleInfo> out;
    for (const auto& h : findHoles(k, s, info))
        if (std::find(faces.begin(), faces.end(), h.face) != faces.end() && h.axis.z() > CAM_PARALLEL_COS) out.push_back(h);
    return out;
}

}

Result<std::vector<OperationPath>> setupPaths(const kernel::Kernel& k, const Machining& m, size_t si, const kernel::Shape& part, const StockShape& stock,
                                              const CuttingTable& table, const std::function<std::optional<std::vector<int>>(const std::string&)>& refFaces,
                                              const Cancel* cancel) {
    std::vector<OperationPath> out;
    if (si >= m.setups.size()) return out;
    const Setup& setup = m.setups[si];
    const BBox3 pb = kernel::measure(k).bbox(part);
    const SetupFrame frame = setupFrame(setup, stock.box, pb);
    auto ps = toSetup(k, part, frame);
    if (!ps) return ps.error();
    const kernel::Shape body = *ps;
    std::optional<BodyInfo> info;
    auto bodyInfo = [&]() -> const BodyInfo& {
        if (!info) {
            auto r = analyzeBody(k, body, 3, cancel);
            info = r ? *r : BodyInfo{};
        }
        return *info;
    };
    const double top = frame.stock.max().z(), partTop = frame.part.max().z(), partBottom = frame.part.min().z();
    const std::string group = !m.materialGroup.empty() ? m.materialGroup : materialGroup(table, m.material).value_or("");
    toolpath::Motion motion;
    motion.rapid = m.machine.rapid;
    motion.feedMax = m.machine.feedMax;
    motion.toolChange = m.machine.changeTime;
    for (const Operation& op : setup.operations) {
        if (cancelled(cancel)) return Error("CAM_CANCELLED");
        if (op.suppressed) continue;
        OperationPath res;
        res.operation = op.id;
        const Tool* tool = m.tool(op.tool);
        if (!tool) {
            res.error = Error("CAM_TOOL_MISSING").with("ids", std::vector<std::string>{op.tool});
            out.push_back(std::move(res));
            continue;
        }
        std::vector<int> faces;
        bool lost = false;
        std::vector<std::string> lostIds;
        for (const auto& r : op.refs) {
            auto f = refFaces ? refFaces(r) : std::nullopt;
            if (!f) {
                lost = true;
                lostIds.push_back(r);
                continue;
            }
            faces.insert(faces.end(), f->begin(), f->end());
        }
        if (lost) {
            res.error = Error("CAM_REF_LOST").with("ids", lostIds);
            out.push_back(std::move(res));
            continue;
        }
        const CuttingResult cut = cuttingData(op, *tool, group, m.machine, table);
        res.warnings = cut.warnings;
        const toolpath::ToolShape shape = tool->shape();
        const double D = shape.diameter, R = D / 2;
        toolpath::Motion2 m2;
        m2.clearance = top + op.param("clearance", CAM_CLEARANCE);
        m2.retract = op.param("retract", CAM_RETRACT);
        m2.feed = cut.feed;
        m2.plunge = cut.plunge;
        const double stepdown = op.param("stepdown", std::min(D * CAM_STEPDOWN, shape.fluteLength));
        toolpath::Toolpath body3;
        Result<toolpath::Toolpath> pr = toolpath::Toolpath{};
        const bool lathe = m.machine.lathe();
        toolpath::TurnParams tp;
        tp.stockRadius = stock.ro > 0 ? stock.ro : std::max(frame.stock.max().x(), -frame.stock.min().x());
        tp.zFront = top;
        tp.depthOfCut = op.param("depthOfCut", 1.5);
        tp.stock = op.param("stock", 0);
        tp.noseRadius = tool->param("noseRadius", tool->kind == "turnGroove" ? 0.2 : 0.4);
        tp.feed = cut.feed;
        tp.clearance = op.param("clearance", CAM_RETRACT);
        std::optional<toolpath::TurnProfile> prof;
        auto profile = [&]() -> Result<toolpath::TurnProfile> {
            if (!prof) {
                auto p = toolpath::turnProfile(k, body, Point3::Zero(), Vec3::UnitZ(), CAM_CHORD);
                if (!p) return p.error();
                prof = *p;
            }
            return *prof;
        };
        const std::string t = op.type;
        if (t == "facing") {
            pr = toolpath::facing(BBox2(Point2(frame.stock.min().x(), frame.stock.min().y()), Point2(frame.stock.max().x(), frame.stock.max().y())), top,
                                  op.param("bottom", partTop), stepdown, D, op.param("stepover", CAM_FACE_STEPOVER) * D, m2);
        } else if (t == "contour") {
            auto sec = toolpath::sliceRegions(k, body, partBottom + op.param("above", 0.5), CAM_CHORD);
            if (!sec) {
                pr = sec.error();
            } else {
                toolpath::ContourParams c;
                c.outside = op.text("side", "outside") == "outside";
                c.machineCompensation = op.text("compensation", "program") == "control";
                c.offset = (c.machineCompensation ? 0 : R) + op.param("stock", 0);
                c.zTop = partTop;
                c.zBottom = op.param("bottom", partBottom);
                c.stepdown = stepdown;
                c.leadRadius = op.param("leadRadius", std::max(1.0, R / 2));
                c.finish = op.param("finish", 0);
                std::vector<toolpath::Loop> loops;
                for (const auto& l : *sec)
                    if (c.outside ? toolpath::regionArea({l}) > 0 : toolpath::regionArea({l}) < 0) loops.push_back(l);
                if (!c.outside)
                    for (auto& l : loops) std::reverse(l.begin(), l.end());
                pr = toolpath::contour(loops, c, m2);
            }
        } else if (t == "pocket") {
            double floorZ = 1e300;
            Point2 inside = Point2::Zero();
            const BodyInfo& bi = bodyInfo();
            for (int f : faces)
                if (f >= 0 && size_t(f) < bi.faces.size() && !bi.faces[size_t(f)].normals.empty() && bi.faces[size_t(f)].normals[0].z() > CAM_PARALLEL_COS &&
                    bi.faces[size_t(f)].centroid.z() < floorZ) {
                    floorZ = bi.faces[size_t(f)].centroid.z();
                    inside = Point2(bi.faces[size_t(f)].centroid.x(), bi.faces[size_t(f)].centroid.y());
                }
            if (floorZ > 1e299) {
                pr = Error("CAM_OPERATION").with("detail", std::string("no floor facing the tool among the references"));
            } else {
                auto sec = toolpath::sliceRegions(k, body, floorZ + std::min(0.5, (partTop - floorZ) / 2), CAM_CHORD);
                if (!sec) {
                    pr = sec.error();
                } else {
                    std::vector<toolpath::Loop> region;
                    for (const auto& l : *sec)
                        if (toolpath::regionArea({l}) < 0 && geom2::pointInPolygon(l, inside)) {
                            toolpath::Loop outer = l;
                            std::reverse(outer.begin(), outer.end());
                            region.push_back(outer);
                            for (const auto& isl : *sec)
                                if (toolpath::regionArea({isl}) > 0 && geom2::pointInPolygon(outer, isl[0])) region.push_back(isl);
                            break;
                        }
                    if (region.empty()) {
                        pr = Error("CAM_OPERATION").with("detail", std::string("the floor is not inside a pocket"));
                    } else {
                        toolpath::PocketParams pp;
                        pp.toolRadius = R;
                        pp.stepover = op.param("stepover", CAM_STEPOVER) * D;
                        pp.spiral = op.text("pattern", "spiral") == "spiral";
                        pp.zTop = partTop;
                        pp.zBottom = floorZ;
                        pp.stepdown = stepdown;
                        pp.wallStock = op.param("wallStock", 0);
                        pp.floorStock = op.param("floorStock", 0);
                        pr = toolpath::pocket(region, pp, m2);
                    }
                }
            }
        } else if (t == "drill") {
            std::vector<toolpath::Hole> holes;
            for (const auto& h : holesOf(k, body, bodyInfo(), faces)) {
                toolpath::Hole x;
                x.at = Point2(h.entry.x(), h.entry.y());
                x.top = h.entry.z();
                const std::string cyc = op.text("cycle", "simple");
                if (cyc == "spot") {
                    const double ang = tool->param("pointAngle", 90) / 2 * PI / 180;
                    x.depth = (h.diameter / 2 + CAM_SPOT_DEPTH / 2) / std::tan(ang);
                } else if (cyc == "tap") {
                    x.depth = op.param("depth", h.depth);
                } else {
                    x.depth = op.param("depth", h.depth + (h.through ? R / std::tan(tool->param("pointAngle", 118) / 2 * PI / 180) + 1 : 0));
                }
                holes.push_back(x);
            }
            toolpath::DrillCycle c;
            const std::string cyc = op.text("cycle", "simple");
            c.kind = cyc == "peck" ? toolpath::DrillCycle::Kind::Peck : cyc == "chipBreak" ? toolpath::DrillCycle::Kind::ChipBreak
                   : cyc == "dwell" ? toolpath::DrillCycle::Kind::Dwell : cyc == "tap" ? toolpath::DrillCycle::Kind::Tap : toolpath::DrillCycle::Kind::Simple;
            c.peck = op.param("peck", D);
            c.dwell = op.param("dwell", 0.5);
            c.pitch = tool->param("pitch", 0);
            c.leftHand = op.params.value("left", false);
            if (holes.empty()) pr = Error("CAM_OPERATION").with("detail", std::string("no hole along the tool axis among the references"));
            else pr = toolpath::drilling(holes, c, Point2(0, 0), m2);
        } else if (t == "chamfer") {
            std::vector<toolpath::EdgeChain> chains;
            const BodyInfo& bi = bodyInfo();
            const double w = op.param("width", 1);
            for (int f : faces) {
                if (f < 0 || size_t(f) >= bi.faces.size() || bi.faces[size_t(f)].normals.empty()) continue;
                const FaceInfo& fi = bi.faces[size_t(f)];
                const double hi = extent(fi.points, Vec3::UnitZ()).second;
                Vec2 out2(fi.normals[0].x(), fi.normals[0].y());
                if (out2.norm() < 1e-9) continue;
                out2.normalize();
                std::vector<Point3> pts;
                for (const auto& p : fi.points)
                    if (std::abs(p.z() - hi) < 1e-4) pts.push_back(Point3(p.x() + out2.x() * w, p.y() + out2.y() * w, hi));
                if (pts.size() < 2) continue;
                const Vec2 along(-out2.y(), out2.x());
                std::sort(pts.begin(), pts.end(), [&](const Point3& a, const Point3& b) { return a.x() * along.x() + a.y() * along.y() < b.x() * along.x() + b.y() * along.y(); });
                pts.erase(std::unique(pts.begin(), pts.end(), [](const Point3& a, const Point3& b) { return (a - b).norm() < 1e-6; }), pts.end());
                toolpath::EdgeChain e;
                e.points = {pts.front(), pts.back()};
                e.outward = out2;
                chains.push_back(e);
            }
            pr = toolpath::chamfer(chains, w, shape, m2);
        } else if (t == "rough3d") {
            toolpath::RoughParams rp;
            rp.toolRadius = R;
            rp.stepover = op.param("stepover", CAM_STEPOVER) * D;
            rp.stepdown = stepdown;
            rp.stock = op.param("stock", CAM_WALL_STOCK);
            rp.zTop = top;
            rp.zBottom = op.param("bottom", partBottom);
            const toolpath::Loop sq = {{frame.stock.min().x(), frame.stock.min().y()}, {frame.stock.max().x(), frame.stock.min().y()},
                                       {frame.stock.max().x(), frame.stock.max().y()}, {frame.stock.min().x(), frame.stock.max().y()}};
            pr = toolpath::rough3d(k, body, {sq}, rp, m2, cancel);
        } else if (t == "finish3dParallel") {
            auto mesh = toolpath::meshOf(k, body, CAM_CHORD, cancel);
            if (!mesh) {
                pr = mesh.error();
            } else {
                pr = toolpath::finishParallel(*mesh, shape, BBox2(Point2(frame.part.min().x(), frame.part.min().y()), Point2(frame.part.max().x(), frame.part.max().y())),
                                              op.param("stepover", CAM_FINISH_STEPOVER) * D, op.param("step", std::max(0.2, D * 0.1)), op.params.value("alongY", false),
                                              op.param("bottom", partBottom), m2, cancel);
            }
        } else if (t == "finish3dLevels") {
            pr = toolpath::finishLevels(k, body, R, partTop, op.param("bottom", partBottom), op.param("stepdown", D * 0.1), m2, cancel);
        } else if (lathe && t == "turnFace") {
            toolpath::TurnParams tf = tp;
            tf.zFront = top - partTop;
            toolpath::Toolpath fp = toolpath::turnFace(tf);
            for (auto& x : fp.moves) x.to.z() += partTop;
            pr = fp;
        } else if (lathe && (t == "turnRough" || t == "turnFinish")) {
            auto p = profile();
            if (!p) pr = p.error();
            else pr = t == "turnRough" ? toolpath::turnRough(*p, tp, op.params.value("internal", false)) : toolpath::turnFinish(*p, tp, op.params.value("internal", false));
        } else if (lathe && t == "turnGroove") {
            const double zOff = -frame.zero.z();
            pr = toolpath::turnGroove(op.param("z0", 0) + zOff, op.param("z1", 0) + zOff, op.param("top", tp.stockRadius), op.param("bottom", 0), tool->param("width", 3), tp);
        } else if (lathe && t == "turnThread") {
            const double zOff = -frame.zero.z();
            const double pitch = op.param("pitch", 1);
            pr = toolpath::turnThread(op.param("z0", 0) + zOff, op.param("z1", 0) + zOff, op.param("major", tp.stockRadius), pitch,
                                      op.param("depth", CAM_THREAD_DEPTH * pitch), int(op.param("passes", CAM_THREAD_PASSES)), op.params.value("internal", false), tp);
        } else if (lathe && t == "turnDrill") {
            pr = toolpath::turnDrill(op.param("depth", 10), op.param("peck", D), tp);
        } else {
            pr = Error("CAM_OPERATION").with("detail", std::string("an operation of another machine kind: ") + t);
        }
        if (!pr) {
            res.error = pr.error();
            out.push_back(std::move(res));
            continue;
        }
        toolpath::Toolpath path;
        auto c = mv(toolpath::MoveKind::Comment);
        c.text = op.name;
        path.moves.push_back(c);
        auto tc = mv(toolpath::MoveKind::ToolChange);
        tc.tool = tool->number;
        path.moves.push_back(tc);
        auto sp = mv(toolpath::MoveKind::Spindle);
        sp.spindle = cut.css ? cut.vc : cut.spindle;
        sp.css = cut.css;
        sp.spindleMax = m.machine.spindle[1];
        sp.clockwise = !(t == "turnThread" && op.params.value("left", false));
        path.moves.push_back(sp);
        auto co = mv(toolpath::MoveKind::Coolant);
        co.coolant = op.cutting.coolant;
        path.moves.push_back(co);
        path.moves.insert(path.moves.end(), pr->moves.begin(), pr->moves.end());
        auto off = mv(toolpath::MoveKind::Coolant);
        off.coolant = "off";
        path.moves.push_back(off);
        res.path = std::move(path);
        res.stats = toolpath::pathStats(res.path, Point3(0, 0, top + CAM_CLEARANCE), motion);
        Vec3 zeroOnMachine = m.machine.travel.center();
        if (!setup.fixtures.empty() && setup.fixtures[0].contains("position")) {
            const Json& p = setup.fixtures[0]["position"];
            zeroOnMachine = Vec3(p[0].get<double>(), p[1].get<double>(), p[2].get<double>());
        }
        if (!toolpath::checkTravel(res.path, m.machine.travel, zeroOnMachine).empty()) res.warnings.push_back("CAM_TRAVEL");
        if (toolpath::totalLength(shape) > m.machine.toolLengthMax + 1e-9 || D > m.machine.toolDiameterMax + 1e-9) res.warnings.push_back("CAM_TOOL_SIZE");
        double lowest = top;
        for (const auto& x : res.path.moves)
            if (x.kind == toolpath::MoveKind::Feed || x.kind == toolpath::MoveKind::ArcCw || x.kind == toolpath::MoveKind::ArcCcw) lowest = std::min(lowest, x.to.z());
            else if (x.kind == toolpath::MoveKind::Cycle) lowest = std::min(lowest, x.cycle.bottom);
        if (!lathe && top - lowest > shape.stickout + 1e-9) res.warnings.push_back("CAM_STICKOUT");
        out.push_back(std::move(res));
    }
    return out;
}

}
