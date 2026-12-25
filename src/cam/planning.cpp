// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "cam/planning.h"
#include "cam/analysis.h"
#include "cam/cam_internal.h"
#include "cam/check.h"

#include "base_geom/constants.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_measure.h"
#include "kernel/operation_params.h"
#include "rec/plan.h"
#include "regen/tables.h"
#include "toolpath/operations.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace construe::cam {

namespace {

const unsigned char kCutting[] = {
#include "cam/cutting_data.inc"
};

bool parallel(const Vec3& a, const Vec3& b) { return a.normalized().dot(b.normalized()) > CAM_PARALLEL_COS; }

std::optional<double> tapDrill(const std::string& designation, double pitch) {
    const Json& t = regen::holeTables();
    for (const auto& row : t.value("sizes", Json::array())) {
        if (row.value("size", std::string()) != designation) continue;
        const Json ps = row.value("pitches", Json::array());
        for (size_t i = 0; i < ps.size(); ++i)
            if ((pitch == 0 && i == 0) || std::abs(ps[i].value("pitch", 0.0) - pitch) < 1e-9) return ps[i].value("drill", 0.0);
    }
    return std::nullopt;
}

}

Result<std::vector<Feature>> partFeatures(const kernel::Kernel& k, const kernel::Shape& body, bool lathe, const std::vector<std::string>& directions,
                                          const std::vector<ThreadFeature>& threads, const Cancel* cancel) {
    std::vector<Feature> out;
    if (lathe) {
        auto prof = toolpath::turnProfile(k, body, Point3::Zero(), Vec3::UnitZ(), CAM_CHORD);
        if (!prof) return prof.error();
        Feature face;
        face.kind = "face";
        face.at = Point3(0, 0, prof->zMax);
        out.push_back(face);
        Feature contour;
        contour.kind = "contour";
        out.push_back(contour);
        const auto& pr = prof->outer;
        for (size_t i = 1; i + 2 < pr.size(); ++i) {
            if (std::abs(pr[i].x() - pr[i - 1].x()) > 1e-6 || pr[i].y() >= pr[i - 1].y()) continue;
            if (std::abs(pr[i + 2].x() - pr[i + 1].x()) > 1e-6 || pr[i + 2].y() <= pr[i + 1].y()) continue;
            Feature g;
            g.kind = "groove";
            g.at = Point3(pr[i].y(), 0, pr[i].x());
            g.width = std::abs(pr[i].x() - pr[i + 1].x());
            g.depth = std::min(pr[i - 1].y(), pr[i + 2].y()) - pr[i].y();
            g.diameter = 2 * pr[i].y();
            out.push_back(g);
        }
        for (const auto& t : threads) {
            Feature f;
            f.kind = "thread";
            f.thread = t.designation;
            f.internal = t.internal;
            f.left = t.left;
            const auto spec = regen::threadSpec(t.designation);
            f.diameter = spec ? spec->value("d", 0.0) : 0;
            f.pitch = spec ? spec->value("pitch", 0.0) : 0;
            f.at = Point3(f.diameter / 2, 0, std::max(t.z0, t.z1));
            f.depth = std::abs(t.z1 - t.z0);
            out.push_back(f);
        }
        if (!prof->bore.empty()) {
            Feature b;
            b.kind = "bore";
            double rmin = 1e300, rmax = 0;
            for (const auto& q : prof->bore)
                if (q.y() > 0) rmin = std::min(rmin, q.y()), rmax = std::max(rmax, q.y());
            b.diameter = 2 * rmin;
            b.width = 2 * rmax;
            b.depth = prof->zMax - prof->zMin;
            out.push_back(b);
        }
        return out;
    }
    auto infoR = analyzeBody(k, body, 5, cancel);
    if (!infoR) return infoR.error();
    const BodyInfo& info = *infoR;
    std::vector<Vec3> dirs;
    for (const auto& d : directions) dirs.push_back(directionVector(d));
    std::vector<std::pair<Point3, rec::Op>> tapped;
    {
        const rec::Plan plan = rec::recognize(k, body, cancel);
        if (cancelled(cancel)) return Error("CAM_CANCELLED");
        for (const auto& op : plan.ops)
            if (op.kind == rec::Op::Kind::Hole && op.holeKind == "tapped")
                for (const auto& p : op.points) tapped.emplace_back(p, op);
    }
    std::vector<bool> used(info.faces.size(), false);
    for (const auto& h : findHoles(k, body, info)) {
        Feature f;
        f.kind = "hole";
        f.axis = h.axis;
        f.at = h.entry;
        f.diameter = h.diameter;
        f.depth = h.depth;
        f.through = h.through;
        f.faces = {h.face};
        for (const auto& [p, op] : tapped)
            if ((p - h.entry).norm() < h.diameter) {
                f.thread = op.size;
                const auto spec = regen::threadSpec(op.size);
                f.pitch = op.pitch > 0 ? op.pitch : spec ? spec->value("pitch", 0.0) : 0;
            }
        used[size_t(h.face)] = true;
        out.push_back(f);
    }
    for (const Vec3& d : dirs) {
        double top = -1e300;
        for (int c = 0; c < 8; ++c) {
            const Point3 corner((c & 1) ? info.box.max().x() : info.box.min().x(), (c & 2) ? info.box.max().y() : info.box.min().y(),
                                (c & 4) ? info.box.max().z() : info.box.min().z());
            top = std::max(top, corner.dot(d));
        }
        for (size_t f = 0; f < info.faces.size(); ++f) {
            const FaceInfo& fi = info.faces[f];
            if (fi.surface.kind != kernel::SurfaceInfo::Kind::Plane || fi.normals.empty() || !parallel(fi.normals[0], d)) continue;
            const double z = fi.centroid.dot(d);
            Feature ft;
            ft.axis = d;
            ft.at = fi.centroid;
            ft.faces = {int(f)};
            if (z > top - CAM_ZERO_TOL) {
                ft.kind = "face";
            } else {
                ft.kind = "pocket";
                ft.depth = top - z;
                for (int g : adjacentFaces(k, body, int(f))) {
                    const FaceInfo& gi = info.faces[size_t(g)];
                    if (!gi.normals.empty() && std::abs(gi.normals[0].dot(d)) < 0.1 && gi.centroid.dot(d) > z) ft.faces.push_back(g);
                }
                if (ft.faces.size() < 2) continue;
            }
            used[f] = true;
            out.push_back(ft);
        }
        for (size_t f = 0; f < info.faces.size(); ++f) {
            const FaceInfo& fi = info.faces[f];
            if (fi.surface.kind != kernel::SurfaceInfo::Kind::Plane || fi.normals.empty()) continue;
            const double c = fi.normals[0].dot(d);
            if (std::abs(c - std::sqrt(0.5)) > 0.02) continue;
            const auto [lo, hi] = extent(fi.points, d);
            Feature ft;
            ft.kind = "chamfer";
            ft.axis = d;
            ft.at = fi.centroid;
            ft.width = hi - lo;
            ft.faces = {int(f)};
            used[f] = true;
            out.push_back(ft);
        }
        Feature ct;
        ct.kind = "contour";
        ct.axis = d;
        out.push_back(ct);
        for (size_t f = 0; f < info.faces.size(); ++f) {
            const FaceInfo& fi = info.faces[f];
            if (used[f] || fi.surface.kind == kernel::SurfaceInfo::Kind::Plane || fi.normals.empty()) continue;
            if (fi.surface.kind == kernel::SurfaceInfo::Kind::Cylinder && parallel(fi.surface.dir, d)) continue;
            if (fi.normals[0].dot(d) < 0.05) continue;
            Feature ft;
            ft.kind = "other";
            ft.axis = d;
            ft.at = fi.centroid;
            ft.faces = {int(f)};
            used[f] = true;
            out.push_back(ft);
        }
    }
    return out;
}

Machining suggestOperations(const Machining& base, const std::vector<Feature>& features, const std::vector<std::string>& directions,
                            const std::vector<Tool>& library) {
    Machining m = base;
    m.setups.clear();
    int opN = 0, toolN = 0;
    auto useTool = [&](const Tool& t) -> std::string {
        for (const auto& x : m.tools)
            if (x.id == t.id) return x.id;
        Tool c = t;
        c.number = ++toolN;
        m.tools.push_back(c);
        return c.id;
    };
    for (const auto& x : m.tools) toolN = std::max(toolN, x.number);
    auto largest = [&](const std::string& kind, double maxD, double minD = 0) -> const Tool* {
        const Tool* best = nullptr;
        for (const auto& t : library) {
            if (t.kind != kind) continue;
            const double d = t.kind == "turnGroove" ? t.param("width", 3) : t.diameter();
            if (maxD > 0 && d > maxD + CAM_ZERO_TOL) continue;
            if (d < minD - CAM_ZERO_TOL) continue;
            if (!best || d > (best->kind == "turnGroove" ? best->param("width", 3) : best->diameter())) best = &t;
        }
        return best;
    };
    auto byDiameter = [&](const std::string& kind, double d) -> const Tool* {
        for (const auto& t : library)
            if (t.kind == kind && std::abs(t.diameter() - d) <= CAM_SERIES_TOL) return &t;
        return nullptr;
    };
    auto byThread = [&](const std::string& kind, const std::string& thread) -> const Tool* {
        for (const auto& t : library)
            if (t.kind == kind && t.text("thread") == thread) return &t;
        return nullptr;
    };
    auto add = [&](Setup& s, const std::string& type, const std::string& name, const Tool* t, std::vector<std::string> refs, Json params) {
        if (!t) return;
        Operation o;
        o.id = "o" + std::to_string(++opN);
        o.type = type;
        o.name = name;
        o.tool = useTool(*t);
        o.refs = std::move(refs);
        o.params = std::move(params);
        s.operations.push_back(std::move(o));
    };
    auto faceRefs = [](const Feature& f) {
        std::vector<std::string> r;
        for (int x : f.faces) r.push_back("face:" + std::to_string(x));
        return r;
    };
    int setupN = 0;
    if (base.machine.lathe()) {
        Setup s;
        s.id = "s1";
        s.name = "Установка 1";
        s.axis = "+Z";
        for (const auto& f : features) {
            if (f.kind == "face") add(s, "turnFace", "Подрезка торца", largest("turnInsert", 0), {}, Json::object());
        }
        const Tool* rough = nullptr;
        for (const auto& t : library)
            if (t.kind == "turnInsert" && t.text("holderKind", "external") == "external" && (!rough || t.param("noseRadius", 0) > rough->param("noseRadius", 0))) rough = &t;
        const Tool* finish = nullptr;
        for (const auto& t : library)
            if (t.kind == "turnInsert" && t.text("holderKind", "external") == "external" && (!finish || t.param("noseRadius", 9) < finish->param("noseRadius", 9))) finish = &t;
        for (const auto& f : features)
            if (f.kind == "bore") add(s, "turnDrill", "Сверление по оси", largest("turnDrill", f.diameter), {}, Json{{"depth", f.depth}});
        add(s, "turnRough", "Черновое точение", rough, {}, Json{{"stock", CAM_TURN_STOCK}});
        add(s, "turnFinish", "Чистовое точение", finish, {}, Json::object());
        for (const auto& f : features)
            if (f.kind == "groove")
                add(s, "turnGroove", "Канавка", largest("turnGroove", f.width), {},
                    Json{{"z0", f.at.z()}, {"z1", f.at.z() - f.width}, {"bottom", f.at.x()}, {"top", f.at.x() + f.depth}});
        for (const auto& f : features)
            if (f.kind == "thread") {
                const Tool* t = nullptr;
                for (const auto& x : library)
                    if (x.kind == "turnThread" && (x.text("holderKind", "external") == "boring") == f.internal && f.pitch >= x.param("pitchMin", 0) &&
                        f.pitch <= x.param("pitchMax", 99))
                        t = &x;
                add(s, "turnThread", "Резьба " + f.thread, t, {},
                    Json{{"z0", f.at.z()}, {"z1", f.at.z() - f.depth}, {"major", f.diameter / 2}, {"pitch", f.pitch}, {"internal", f.internal}, {"left", f.left}});
            }
        m.setups.push_back(std::move(s));
        return m;
    }
    for (const auto& dn : directions) {
        const Vec3 d = directionVector(dn);
        Setup s;
        s.id = "s" + std::to_string(++setupN);
        s.name = "Установка " + std::to_string(setupN);
        s.axis = dn;
        auto here = [&](const Feature& f) { return parallel(f.axis, d); };
        bool any3d = false;
        for (const auto& f : features)
            if (here(f) && f.kind == "other") any3d = true;
        for (const auto& f : features)
            if (here(f) && f.kind == "face") {
                add(s, "facing", "Торцевание", largest("faceMill", 0) ? largest("faceMill", 0) : largest("flatEndMill", 0), faceRefs(f), Json::object());
                break;
            }
        if (any3d) {
            add(s, "rough3d", "Черновая 3D", largest("flatEndMill", 0), {}, Json{{"stock", CAM_WALL_STOCK}});
        }
        for (const auto& f : features)
            if (here(f) && f.kind == "pocket") {
                add(s, "pocket", "Карман", largest("flatEndMill", 0) ? largest("flatEndMill", 0) : nullptr, faceRefs(f),
                    Json{{"wallStock", 0}, {"floorStock", 0}});
            }
        for (const auto& f : features)
            if (here(f) && f.kind == "contour") add(s, "contour", "Контур", largest("flatEndMill", 0), {}, Json{{"side", "outside"}});
        for (const auto& f : features) {
            if (!here(f) || f.kind != "hole") continue;
            const auto refs = faceRefs(f);
            add(s, "drill", "Центровка", largest("centerDrill", 0), refs, Json{{"cycle", "spot"}});
            if (!f.thread.empty()) {
                const auto td = tapDrill(f.thread, f.pitch);
                add(s, "drill", "Сверление под резьбу " + f.thread, td ? byDiameter("drill", *td) : nullptr, refs,
                    Json{{"cycle", f.depth > 3 * f.diameter ? "peck" : "simple"}});
                add(s, "drill", "Резьба " + f.thread, byThread("tap", f.thread), refs, Json{{"cycle", "tap"}});
            } else {
                add(s, "drill", "Сверление", byDiameter("drill", f.diameter), refs, Json{{"cycle", f.depth > 3 * f.diameter ? "peck" : "simple"}});
            }
        }
        for (const auto& f : features)
            if (here(f) && f.kind == "chamfer") add(s, "chamfer", "Фаска", largest("chamferMill", 0), faceRefs(f), Json{{"width", f.width}});
        if (any3d) add(s, "finish3dParallel", "Чистовая 3D", largest("ballEndMill", 0), {}, Json::object());
        if (!s.operations.empty()) m.setups.push_back(std::move(s));
    }
    return m;
}

const CuttingTable& builtinCuttingTable() {
    static const CuttingTable t = [] {
        auto r = cuttingTableFromJson(Json::parse(std::string(reinterpret_cast<const char*>(kCutting), sizeof(kCutting))));
        return r ? *r : CuttingTable{};
    }();
    return t;
}

Result<CuttingTable> cuttingTableFromJson(const Json& j) {
    CuttingTable t;
    for (const auto& g : j.value("groups", Json::array())) t.groups.emplace_back(g.value("id", std::string()), g.value("materials", std::vector<std::string>{}));
    for (const auto& r : j.value("rows", Json::array())) {
        CuttingRow row;
        row.group = r.value("group", std::string());
        row.toolMaterial = r.value("toolMaterial", std::string());
        row.operation = r.value("operation", std::string());
        row.dMin = r.value("dMin", 0.0);
        row.dMax = r.value("dMax", 1e9);
        row.vc = r.value("vc", 0.0);
        row.fz = r.value("fz", 0.0);
        row.source = r.value("source", std::string());
        if (row.source.empty()) return Error("CAM_RECORD").with("name", std::string("source")).with("detail", std::string("a row without its source"));
        t.rows.push_back(row);
    }
    return t;
}

std::optional<std::string> materialGroup(const CuttingTable& t, const std::string& materialId) {
    for (const auto& [g, ms] : t.groups)
        if (std::find(ms.begin(), ms.end(), materialId) != ms.end()) return g;
    return std::nullopt;
}

CuttingResult cuttingData(const Operation& op, const Tool& tool, const std::string& group, const Machine& m, const CuttingTable& t) {
    CuttingResult r;
    const bool turning = tool.turning() && tool.kind != "turnDrill";
    const std::string kind = tool.kind == "tap" ? "tap" : (tool.kind == "drill" || tool.kind == "centerDrill" || tool.kind == "turnDrill") ? "drill"
                           : tool.kind == "turnGroove" ? "groove" : tool.kind == "turnThread" ? "thread" : turning ? "turn" : "mill";
    const double D = tool.kind == "turnGroove" ? tool.param("width", 3) : tool.diameter();
    const CuttingRow* row = nullptr;
    for (const auto& x : t.rows)
        if (x.group == group && x.operation == kind && x.toolMaterial == tool.text("material", "carbide") && D >= x.dMin - 1e-9 && D <= x.dMax + 1e-9) {
            row = &x;
            break;
        }
    r.vc = op.cutting.vc.value_or(row ? row->vc : 0);
    r.fz = op.cutting.fz.value_or(row ? row->fz : 0);
    r.fromTable = row && !op.cutting.vc && !op.cutting.fz && !op.cutting.spindle && !op.cutting.feed;
    if (turning) {
        r.css = !op.cutting.spindle && r.vc > 0 && op.type != "turnThread";
        r.spindle = op.cutting.spindle.value_or(r.vc > 0 && D > 0 ? 1000 * r.vc / (PI * std::max(D, 1.0)) : 0);
        if (r.css) r.spindle = m.spindle[1];
    } else {
        r.spindle = op.cutting.spindle.value_or(r.vc > 0 && D > 0 ? 1000 * r.vc / (PI * D) : 0);
    }
    if (r.spindle > m.spindle[1] + 1e-9) {
        r.spindle = m.spindle[1];
        if (!r.css) r.warnings.push_back("CAM_SPINDLE_LIMIT");
    } else if (r.spindle > 0 && r.spindle < m.spindle[0] - 1e-9) {
        r.spindle = m.spindle[0];
        r.warnings.push_back("CAM_SPINDLE_LIMIT");
    }
    if (turning) r.feed = op.cutting.feed.value_or(r.fz);
    else if (kind == "tap") r.feed = op.cutting.feed.value_or(tool.param("pitch", 0) * r.spindle);
    else r.feed = op.cutting.feed.value_or(r.fz * tool.edges() * r.spindle);
    if (!turning && r.feed > m.feedMax + 1e-9) {
        r.feed = m.feedMax;
        r.warnings.push_back("CAM_FEED_LIMIT");
    }
    r.plunge = op.cutting.plunge.value_or(r.feed / 2);
    if (r.spindle <= 0 || r.feed <= 0) r.warnings.insert(r.warnings.begin(), "CAM_CUTTING_UNSET");
    return r;
}

Result<StockShape> stockShape(const kernel::Kernel& k, const StockDef& s, const kernel::Shape& part, const kernel::Shape* stockBody) {
    StockShape out;
    out.kind = s.kind;
    const BBox3 pb = kernel::measure(k).bbox(part);
    if (s.kind == "box") {
        if (s.size) {
            const Point3 c = pb.center();
            out.box = BBox3(c - *s.size / 2, c + *s.size / 2);
        } else {
            out.box = BBox3(pb.min() - Vec3(s.margins[0], s.margins[2], s.margins[4]), pb.max() + Vec3(s.margins[1], s.margins[3], s.margins[5]));
        }
    } else if (s.kind == "cylinder" || s.kind == "tube") {
        const int ax = s.axis == "x" ? 0 : s.axis == "y" ? 1 : 2;
        out.axis = Vec3::Unit(ax);
        double rPart = 0;
        for (int c = 0; c < 8; ++c) {
            Point3 q((c & 1) ? pb.max().x() : pb.min().x(), (c & 2) ? pb.max().y() : pb.min().y(), (c & 4) ? pb.max().z() : pb.min().z());
            q[ax] = 0;
            rPart = std::max(rPart, q.norm());
        }
        out.ro = s.diameter > 0 ? s.diameter / 2 : rPart + CAM_NEW_FACE_MARGIN / 2;
        out.ri = s.kind == "tube" ? s.inner / 2 : 0;
        double z0 = pb.min()[ax] - s.faceMargins[0], z1 = pb.max()[ax] + s.faceMargins[1];
        if (s.length > 0) z0 = z1 - s.length;
        Point3 lo = Point3::Constant(-out.ro), hi = Point3::Constant(out.ro);
        lo[ax] = z0, hi[ax] = z1;
        out.box = BBox3(lo, hi);
    } else {
        if (!stockBody) return Error("CAM_STOCK").with("detail", std::string("no stock body"));
        out.body = *stockBody;
        const BBox3 b = kernel::measure(k).bbox(*stockBody);
        out.box = BBox3(b.min() - Vec3::Constant(s.margin), b.max() + Vec3::Constant(s.margin));
    }
    if (!out.box.contains(pb.min() + Vec3::Constant(1e-6)) || !out.box.contains(pb.max() - Vec3::Constant(1e-6)))
        return Error("CAM_STOCK").with("detail", std::string("the stock does not contain the part"));
    return out;
}

SetupFrame setupFrame(const Setup& s, const BBox3& stockBox, const BBox3& partBox) {
    SetupFrame f;
    f.rotation = setupRotation(s);
    auto rotBox = [&](const BBox3& b) {
        BBox3 r;
        for (int c = 0; c < 8; ++c)
            r.extend(Point3(f.rotation * Point3((c & 1) ? b.max().x() : b.min().x(), (c & 2) ? b.max().y() : b.min().y(), (c & 4) ? b.max().z() : b.min().z())));
        return r;
    };
    const BBox3 st = rotBox(stockBox), pt = rotBox(partBox);
    if (s.zero == "stockCorner") f.zero = Point3(st.min().x(), st.min().y(), st.max().z());
    else if (s.zero == "stockCenter") f.zero = st.center();
    else if ((s.zero == "partVertex" || s.zero == "faceCenter") && s.zeroPoint) f.zero = Point3(f.rotation * *s.zeroPoint);
    else f.zero = Point3(st.center().x(), st.center().y(), st.max().z());
    f.stock = BBox3(st.min() - f.zero, st.max() - f.zero);
    f.part = BBox3(pt.min() - f.zero, pt.max() - f.zero);
    return f;
}

Result<kernel::Shape> toSetup(const kernel::Kernel& k, const kernel::Shape& s, const SetupFrame& f) {
    kernel::Motion mo;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) mo.r[size_t(3 * i + j)] = f.rotation(i, j);
    mo.t = -f.zero;
    auto r = kernel::build(k).transform(s, mo);
    if (!r) return r.error();
    return r->shape;
}

}
