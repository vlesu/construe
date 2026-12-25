// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "fcstd/export_internal.h"

#include "sketch/sketch.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"

#include <algorithm>
#include <climits>
#include <cmath>

namespace construe::fcstd::xp {

namespace {

bool startsWith(const std::string& s, const std::string& p) { return s.compare(0, p.size(), p) == 0; }

std::pair<std::string, std::string> splitBase(const std::string& base) {
    const size_t dot = base.find('.');
    if (dot == std::string::npos) return {};
    return {base.substr(0, dot), base.substr(dot + 1)};
}

bool samePlane(const kernel::Kernel& k, const kernel::Shape& a, int fa, const kernel::Shape& b, int fb) {
    const auto sa = kernel::geometry(k).faceSurface(a, fa), sb = kernel::geometry(k).faceSurface(b, fb);
    if (sa.kind != kernel::SurfaceInfo::Kind::Plane || sb.kind != kernel::SurfaceInfo::Kind::Plane) return false;
    if (sa.dir.cross(sb.dir).norm() > 1e-7) return false;
    return std::abs((sb.point - sa.point).dot(sa.dir)) <= FCSTD_GEOM_TOL;
}

}

write::Placement flatFacePlacement(const Point3& point, const Vec3& normal, const Eigen::Quaterniond& support) {
    const Vec3 n = normal.normalized();
    const Vec3 dx = support * Vec3::UnitX(), dy = support * Vec3::UnitY(), dz = support * Vec3::UnitZ();
    const double cx = n.dot(dx), cy = n.dot(dy), cz = n.dot(dz);
    Vec3 x;
    if (std::abs(cx) >= std::abs(cy) && std::abs(cx) >= std::abs(cz)) x = cx > 0 ? dy : Vec3(-dy);
    else if (std::abs(cy) >= std::abs(cz)) x = cy > 0 ? Vec3(-dx) : dx;
    else x = dx;
    x = (x - x.dot(n) * n).normalized();
    const Point3 origin = n * n.dot(point);
    return write::frame(origin, x, n.cross(x));
}

namespace {

struct ProfileNames {
    std::map<std::string, int> geo;
    std::vector<std::string> segs;
    int minOuter = INT_MAX;
    sketch::SketchData solved;
    int geoOf(const std::string& seg) const {
        if (seg.find('@') != std::string::npos) return -1;
        auto it = geo.find(seg);
        return it == geo.end() ? -1 : it->second;
    }
};

std::optional<ProfileNames> profileNames(Ctx& c, const Ctx::WrittenExtrude& ex) {
    auto sst = c.stateAfter(ex.sketch);
    const int fi = c.element->indexOf(ex.sketch);
    if (!sst || fi < 0) return std::nullopt;
    auto se = sst->sketches.find(ex.sketch);
    const sketch::SketchData* sd = c.element->features()[size_t(fi)]->sketchData();
    if (se == sst->sketches.end() || !sd) return std::nullopt;
    ProfileNames p;
    p.solved = *sd;
    p.solved.projections = se->second.projections;
    const auto regions = sketch::regions(p.solved, se->second.result.state);
    if (regions.regions.size() != 1 || regions.regions[0].depth != 0) return std::nullopt;
    const auto& region = regions.regions[0];
    p.geo = c.sketchGeo[ex.sketch];
    for (const auto& s : region.outer.segments) {
        const int g = p.geoOf(s.id);
        if (g < 0) return std::nullopt;
        p.minOuter = std::min(p.minOuter, g);
        p.segs.push_back(s.id);
    }
    for (const auto& h : region.holes)
        for (const auto& s : h.segments) {
            if (p.geoOf(s.id) < 0) return std::nullopt;
            p.segs.push_back(s.id);
        }
    if (p.minOuter == INT_MAX) return std::nullopt;
    p.solved = sketch::applySolution(p.solved, se->second.result.state);
    return p;
}

std::string toolFaceName(const Ctx::WrittenExtrude& ex, const ProfileNames& p, const std::string& role) {
    const std::string tS = write::tagToken(ex.sketchObject);
    if (startsWith(role, "side(") && role.back() == ')') {
        const std::string seg = role.substr(5, role.size() - 6);
        if (std::find(p.segs.begin(), p.segs.end(), seg) == p.segs.end()) return {};
        return "g" + std::to_string(p.geoOf(seg)) + ";SKT;:H" + tS + ",E;:G;XTR;:H" + tS + ":7,F";
    }
    if ((role == "cap(start)" || role == "cap(end)") && ex.end == "blind") {
        std::string name = "g" + std::to_string(p.minOuter) + ";SKT;:H" + tS + ",E;FAC;:H" + tS + ":4,F";
        if (role == "cap(end)") name += ";:G0;XTR;:H" + tS + ":8,F";
        return name;
    }
    return {};
}

std::optional<std::pair<Point2, Point2>> ends(const sketch::SketchData& sd, const std::string& id) {
    const auto* e = sd.findEntity(id);
    if (!e) return std::nullopt;
    auto at = [&](const std::string& pid) -> std::optional<Point2> {
        const auto* q = sd.findEntity(pid);
        if (!q) return std::nullopt;
        return Point2(q->x, q->y);
    };
    std::optional<Point2> a, b;
    if (e->type == sketch::EntityType::Line) a = at(e->p1), b = at(e->p2);
    else if (e->type == sketch::EntityType::Arc) a = at(e->start), b = at(e->end);
    if (!a || !b) return std::nullopt;
    return std::make_pair(*a, *b);
}

std::optional<std::pair<std::string, std::string>> edgeFaces(const std::string& n) {
    if (!startsWith(n, "E{") || n.back() != '}') return std::nullopt;
    const std::string in = n.substr(2, n.size() - 3);
    int depth = 0;
    for (size_t i = 0; i < in.size(); ++i) {
        const char ch = in[i];
        if (ch == '(' || ch == '[' || ch == '{') ++depth;
        else if (ch == ')' || ch == ']' || ch == '}') --depth;
        else if (ch == '|' && depth == 0) {
            const std::string a = in.substr(0, i), b = in.substr(i + 1);
            if (a.find_first_of("[#|{") != std::string::npos || b.find_first_of("[#|{") != std::string::npos) return std::nullopt;
            return std::make_pair(a, b);
        }
    }
    return std::nullopt;
}

}

namespace {

bool modifiedFace(const regen::PartState& st, const std::string& fid, const std::string& base) {
    for (const auto& f : st.names.faces)
        if (f.base == base)
            for (const auto& nb : f.nb)
                if (!startsWith(nb, fid + ".")) return true;
    return false;
}

}

std::optional<std::pair<std::string, std::string>> edgeElement(Ctx& c, const std::string& edgeName) {
    if (!c.element || c.prevFeature.empty()) return std::nullopt;
    auto st = c.stateAfter(c.prevFeature);
    if (!st) return std::nullopt;
    const auto r = naming::resolve(edgeName, naming::EntityKind::Edge, st->names);
    if (naming::refFate(r, true) != naming::RefFate::Resolved || r.entities.size() != 1) return std::nullopt;
    const auto& ee = st->names.edges[size_t(r.entities[0].index)];
    const auto faces = edgeFaces(ee.full);
    if (!faces) return std::nullopt;
    auto [fa, ra] = splitBase(faces->first);
    auto [fb, rb] = splitBase(faces->second);
    if (fa.empty() || fa != fb) return std::nullopt;
    auto ex = c.extrudes.find(fa);
    if (ex == c.extrudes.end() || ex->second.end != "blind") return std::nullopt;
    auto fst = c.stateAfter(fa);
    if (!fst) return std::nullopt;
    bool same = false;
    for (const auto& e : fst->names.edges)
        if (e.full == ee.full) same = std::abs(e.measure - ee.measure) <= FCSTD_MATCH_TOL * std::max(1.0, ee.measure);
    if (!same) return std::nullopt;
    auto p = profileNames(c, ex->second);
    if (!p) return std::nullopt;
    const std::string tS = write::tagToken(ex->second.sketchObject);
    if (startsWith(rb, "side(")) std::swap(ra, rb);
    if (!startsWith(ra, "side(")) return std::nullopt;
    const std::string side = toolFaceName(ex->second, *p, ra);
    if (side.empty()) return std::nullopt;
    const std::string segA = ra.substr(5, ra.size() - 6);
    std::string name;
    if (rb == "cap(start)") {
        name = "g" + std::to_string(p->geoOf(segA)) + ";SKT;:H" + tS + ",E";
    } else if (rb == "cap(end)") {
        name = side + ";:U;XTR;:H" + tS + ":7,E";
    } else if (startsWith(rb, "side(") && toolFaceName(ex->second, *p, rb).size()) {
        const std::string segB = rb.substr(5, rb.size() - 6);
        auto ea = ends(p->solved, segA), eb = ends(p->solved, segB);
        if (!ea || !eb) return std::nullopt;
        const double tol = 1e-9 * std::max(1.0, (ea->first - ea->second).norm());
        std::optional<Point2> v;
        for (const Point2& x : {ea->first, ea->second})
            for (const Point2& y : {eb->first, eb->second})
                if ((x - y).norm() <= tol) v = x;
        if (!v) return std::nullopt;
        int k = INT_MAX, j = 0;
        for (const auto& [id, g] : p->geo) {
            const auto* ent = p->solved.findEntity(id);
            if (!ent || ent->construction) continue;
            auto e = ends(p->solved, id);
            if (!e) continue;
            for (int w = 0; w < 2; ++w)
                if (((w ? e->second : e->first) - *v).norm() <= tol && g < k) k = g, j = w + 1;
        }
        if (k == INT_MAX) return std::nullopt;
        name = "g" + std::to_string(k) + "v" + std::to_string(j) + ";SKT;:H" + tS + ",V;:G;XTR;:H" + tS + ":7,E";
    } else {
        return std::nullopt;
    }
    if (ex->second.hasBase) {
        auto both = modifiedFace(*fst, fa, faces->first) && modifiedFace(*fst, fa, faces->second);
        const std::string tF = write::tagToken(ex->second.object);
        name += both ? ";:M;" + std::string(ex->second.pocket ? "CUT" : "FUS") + ";:H-" + tF + ":7,E" : ";:H-" + tF + ",E";
    }
    return std::make_pair(ex->second.object, name);
}

std::optional<std::pair<std::string, std::string>> vertexElement(Ctx& c, const std::string& vertexName) {
    if (!c.element || c.prevFeature.empty()) return std::nullopt;
    auto st = c.stateAfter(c.prevFeature);
    if (!st) return std::nullopt;
    const auto r = naming::resolve(vertexName, naming::EntityKind::Vertex, st->names);
    if (naming::refFate(r, true) != naming::RefFate::Resolved || r.entities.size() != 1) return std::nullopt;
    const std::string& full = st->names.vertices[size_t(r.entities[0].index)].full;
    if (full.rfind("V{", 0) != 0 || full.back() != '}') return std::nullopt;
    std::vector<std::string> parts;
    {
        const std::string in = full.substr(2, full.size() - 3);
        int depth = 0;
        size_t from = 0;
        for (size_t i = 0; i <= in.size(); ++i) {
            const char ch = i < in.size() ? in[i] : '|';
            if (ch == '(' || ch == '[' || ch == '{') ++depth;
            else if (ch == ')' || ch == ']' || ch == '}') --depth;
            else if (ch == '|' && depth == 0) parts.push_back(in.substr(from, i - from)), from = i + 1;
        }
    }
    if (parts.size() != 3) return std::nullopt;
    std::string fid, cap;
    std::vector<std::string> sides;
    for (const auto& pp : parts) {
        if (pp.find_first_of("[#{") != std::string::npos) return std::nullopt;
        auto [id, role] = splitBase(pp);
        if (id.empty() || (!fid.empty() && id != fid)) return std::nullopt;
        fid = id;
        if (startsWith(role, "side(")) sides.push_back(role.substr(5, role.size() - 6));
        else if (role == "cap(start)" || role == "cap(end)") cap = role;
        else return std::nullopt;
    }
    if (sides.size() != 2 || cap.empty()) return std::nullopt;
    auto ex = c.extrudes.find(fid);
    if (ex == c.extrudes.end() || ex->second.end != "blind" || (ex->second.hasBase && cap != "cap(end)")) return std::nullopt;
    auto p = profileNames(c, ex->second);
    if (!p || p->geoOf(sides[0]) < 0 || p->geoOf(sides[1]) < 0) return std::nullopt;
    auto ea = ends(p->solved, sides[0]), eb = ends(p->solved, sides[1]);
    if (!ea || !eb) return std::nullopt;
    const double tol = 1e-9 * std::max(1.0, (ea->first - ea->second).norm());
    std::optional<Point2> v;
    for (const Point2& x : {ea->first, ea->second})
        for (const Point2& y : {eb->first, eb->second})
            if ((x - y).norm() <= tol) v = x;
    if (!v) return std::nullopt;
    int k = INT_MAX, j = 0;
    for (const auto& [id, g] : p->geo) {
        const auto* ent = p->solved.findEntity(id);
        if (!ent || ent->construction) continue;
        auto e = ends(p->solved, id);
        if (!e) continue;
        for (int w = 0; w < 2; ++w)
            if (((w ? e->second : e->first) - *v).norm() <= tol && g < k) k = g, j = w + 1;
    }
    if (k == INT_MAX) return std::nullopt;
    const std::string tS = write::tagToken(ex->second.sketchObject);
    if (cap == "cap(start)") return std::make_pair(ex->second.object, "g" + std::to_string(k) + "v" + std::to_string(j) + ";SKT;:H" + tS + ",V");
    const std::string top = "g" + std::to_string(k) + ";SKT;:H" + tS + ",E;:G;XTR;:H" + tS + ":7,F;:U;XTR;:H" + tS + ":7,E";
    const std::string link = ex->second.hasBase ? ";:H-" + write::tagToken(ex->second.object) + ",V" : std::string();
    return std::make_pair(ex->second.object, top + (j == 1 ? ";:U;XTR;:H" + tS + ":7,V" : ";:U2;XTR;:H" + tS + ":8,V") + link);
}

std::optional<FaceElement> faceElement(Ctx& c, const std::string& faceName, bool planarOnly) {
    if (!c.element || c.prevFeature.empty()) return std::nullopt;
    auto st = c.stateAfter(c.prevFeature);
    if (!st) return std::nullopt;
    const auto r = naming::resolve(faceName, naming::EntityKind::Face, st->names);
    if (naming::refFate(r, true) != naming::RefFate::Resolved || r.entities.size() != 1) return std::nullopt;
    const auto& fe = st->names.faces[size_t(r.entities[0].index)];
    if (fe.full != fe.base) return std::nullopt;
    const auto [fid, role] = splitBase(fe.base);
    auto ex = c.extrudes.find(fid);
    if (ex == c.extrudes.end()) return std::nullopt;
    const auto& body = st->bodies[size_t(fe.body)].shape;
    if (planarOnly && kernel::geometry(c.k).faceSurface(body, fe.face).kind != kernel::SurfaceInfo::Kind::Plane) return std::nullopt;
    auto p = profileNames(c, ex->second);
    if (!p) return std::nullopt;
    std::string name = toolFaceName(ex->second, *p, role);
    if (name.empty()) return std::nullopt;

    auto fst = c.stateAfter(fid);
    if (!fst) return std::nullopt;
    const naming::FaceEntry* own = nullptr;
    for (const auto& f : fst->names.faces)
        if (f.base == fe.base) {
            if (own) return std::nullopt;
            own = &f;
        }
    if (!own || own->full != own->base) return std::nullopt;
    const auto& ownBody = fst->bodies[size_t(own->body)].shape;
    if (ex->second.hasBase) {
        bool modified = false;
        for (const auto& nb : own->nb) {
            if (startsWith(nb, fid + ".")) continue;
            modified = true;
            for (const auto& f : fst->names.faces)
                if (f.base == nb && samePlane(c.k, ownBody, own->face, fst->bodies[size_t(f.body)].shape, f.face))
                    return std::nullopt;
        }
        const std::string tF = write::tagToken(ex->second.object);
        const std::string op = ex->second.pocket ? "CUT" : "FUS";
        name += modified ? ";:M;" + op + ";:H-" + tF + ":7,F" : ";:H-" + tF + ",F";
    }

    FaceElement out;
    auto rot = c.solidRotation.find(ex->second.object);
    if (rot == c.solidRotation.end()) return std::nullopt;
    out.support = rot->second;
    out.link = {ex->second.object, ";" + name + ".", ";" + name + "."};
    out.point = kernel::measure(c.k).faceCentroid(body, fe.face);
    out.normal = kernel::geometry(c.k).faceNormalAt(body, fe.face, out.point).normalized();
    return out;
}

}
