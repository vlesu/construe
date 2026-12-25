// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "cam/check.h"
#include "cam/analysis.h"
#include "cam/cam_internal.h"

#include "base_geom/constants.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"
#include "regen/tables.h"
#include "toolpath/operations.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

namespace construe::cam {

namespace {

constexpr double FACING_AWAY = -0.05;
constexpr double WALL_COS = 0.1;

std::string dirName(const Vec3& d) {
    static const std::pair<const char*, Vec3> axes[] = {{"+Z", Vec3::UnitZ()}, {"-Z", -Vec3::UnitZ()}, {"+X", Vec3::UnitX()},
                                                         {"-X", -Vec3::UnitX()}, {"+Y", Vec3::UnitY()}, {"-Y", -Vec3::UnitY()}};
    for (const auto& [n, v] : axes)
        if (d.dot(v) > 1 - 1e-9) return n;
    char buf[96];
    std::snprintf(buf, sizeof buf, "n(%.6f,%.6f,%.6f)", d.x(), d.y(), d.z());
    return buf;
}

std::vector<double> reach(const kernel::Kernel& k, const kernel::Shape& body, const FaceInfo& fi, const std::vector<Vec3>& cands, double r) {
    std::vector<double> out(cands.size(), 0);
    if (fi.samples.empty()) return out;
    for (size_t c = 0; c < cands.size(); ++c) {
        const Vec3& d = cands[c];
        int ok = 0;
        for (size_t s = 0; s < fi.samples.size(); ++s) {
            const Vec3& n = fi.normals[s];
            const double nd = n.dot(d);
            if (nd < FACING_AWAY) continue;
            const double off = CAM_FACE_OFFSET + (std::abs(nd) < WALL_COS ? r : 0);
            if (firstHit(k, body, fi.samples[s] + n * off, d).first < 0) ++ok;
        }
        out[c] = double(ok) / double(fi.samples.size());
    }
    return out;
}

double smallestEndMill(const std::vector<Tool>& tools) {
    double r = 0;
    for (const auto& t : tools)
        if (t.kind == "flatEndMill" || t.kind == "ballEndMill" || t.kind == "bullNoseMill")
            r = r == 0 ? t.diameter() / 2 : std::min(r, t.diameter() / 2);
    return r;
}

double longestFlute(const std::vector<Tool>& tools) {
    double l = 0;
    for (const auto& t : tools)
        if (!t.turning()) l = std::max(l, t.param("fluteLength", 0));
    return l;
}

Remark remark(const std::string& code, const std::string& severity, Json values = Json::object()) {
    Remark r;
    r.code = code;
    r.severity = severity;
    r.values = std::move(values);
    return r;
}

void addFaces(Remark& r, std::initializer_list<int> fs) {
    for (int f : fs)
        if (std::find(r.faces.begin(), r.faces.end(), f) == r.faces.end()) r.faces.push_back(f);
}

std::vector<Vec3> candidates(const BodyInfo& info) {
    std::vector<Vec3> c = {Vec3::UnitZ(), -Vec3::UnitZ(), Vec3::UnitX(), -Vec3::UnitX(), Vec3::UnitY(), -Vec3::UnitY()};
    for (const auto& f : info.faces) {
        if (f.surface.kind != kernel::SurfaceInfo::Kind::Plane || f.normals.empty()) continue;
        const Vec3 n = f.normals[0];
        if (std::none_of(c.begin(), c.end(), [&](const Vec3& v) { return v.dot(n) > CAM_PARALLEL_COS; })) c.push_back(n);
    }
    return c;
}

}

Vec3 directionVector(const std::string& name) {
    if (name == "+X") return Vec3::UnitX();
    if (name == "-X") return -Vec3::UnitX();
    if (name == "+Y") return Vec3::UnitY();
    if (name == "-Y") return -Vec3::UnitY();
    if (name == "-Z") return -Vec3::UnitZ();
    double x = 0, y = 0, z = 0;
    if (std::sscanf(name.c_str(), "n(%lf,%lf,%lf)", &x, &y, &z) == 3 && Vec3(x, y, z).norm() > 1e-9) return Vec3(x, y, z).normalized();
    return Vec3::UnitZ();
}

const std::vector<double>& drillSeries() {
    static const std::vector<double> series = [] {
        std::set<double> s;
        const Json& t = regen::holeTables();
        for (const auto& row : t.value("sizes", Json::array())) {
            const Json clearance = row.value("clearance", Json::object());
            for (const auto& [k, v] : clearance.items())
                if (v.is_number()) s.insert(std::round(v.get<double>() * 1000) / 1000);
            for (const auto& p : row.value("pitches", Json::array()))
                if (p.contains("drill") && p["drill"].is_number()) s.insert(std::round(p["drill"].get<double>() * 1000) / 1000);
        }
        for (const auto& row : t.value("tapDrills", Json::array()))
            for (const char* k : {"drill", "d"})
                if (row.contains(k) && row[k].is_number()) s.insert(std::round(row[k].get<double>() * 1000) / 1000);
        return std::vector<double>(s.begin(), s.end());
    }();
    return series;
}

std::vector<double> faceReach(const kernel::Kernel& k, const kernel::Shape& body, int face, const std::vector<Vec3>& candidates, double toolRadius,
                              const Thresholds& t) {
    auto info = analyzeBody(k, body, int(t.samples), nullptr);
    if (!info || face < 0 || face >= int(info->faces.size())) return std::vector<double>(candidates.size(), 0);
    return reach(k, body, info->faces[size_t(face)], candidates, toolRadius);
}

std::vector<std::string> chooseDirections(const kernel::Kernel& k, const kernel::Shape& body, double toolRadius, const Thresholds& t, const Cancel* cancel) {
    auto info = analyzeBody(k, body, int(t.samples), cancel);
    if (!info) return {"+Z"};
    const auto cands = candidates(*info);
    std::vector<std::vector<bool>> ok(info->faces.size());
    for (size_t f = 0; f < info->faces.size(); ++f) {
        const auto r = reach(k, body, info->faces[f], cands, toolRadius);
        for (double v : r) ok[f].push_back(v >= 1 - 1e-9);
    }
    std::vector<bool> covered(info->faces.size(), false);
    std::vector<std::string> out;
    for (;;) {
        if (cancelled(cancel)) break;
        size_t best = cands.size();
        int bestN = 0;
        for (size_t c = 0; c < cands.size(); ++c) {
            int n = 0;
            for (size_t f = 0; f < ok.size(); ++f) n += !covered[f] && ok[f][c] ? 1 : 0;
            if (n > bestN) bestN = n, best = c;
        }
        if (best == cands.size()) break;
        out.push_back(dirName(cands[best]));
        for (size_t f = 0; f < ok.size(); ++f) covered[f] = covered[f] || ok[f][best];
    }
    if (out.empty()) out.push_back("+Z");
    return out;
}

Result<CheckResult> checkMilling(const kernel::Kernel& k, const kernel::Shape& body, const std::vector<std::string>& directions, const std::vector<Tool>& tools,
                                 const Thresholds& t, const Cancel* cancel) {
    CheckResult res;
    auto infoR = analyzeBody(k, body, int(t.samples), cancel);
    if (!infoR) return infoR.error();
    const BodyInfo& info = *infoR;
    const double rMin = smallestEndMill(tools);
    res.directions = directions.empty() ? chooseDirections(k, body, rMin, t, cancel) : directions;
    if (cancelled(cancel)) return Error("CAM_CANCELLED");
    std::vector<Vec3> dirs;
    for (const auto& d : res.directions) dirs.push_back(directionVector(d));
    res.faces.assign(info.faces.size(), FaceState::Ok);
    auto worsen = [&](int f, FaceState s) {
        if (f >= 0 && size_t(f) < res.faces.size() && int(s) > int(res.faces[size_t(f)])) res.faces[size_t(f)] = s;
    };
    Remark undercut = remark("CAM_UNDERCUT", "error"), inaccessible = remark("CAM_FACE_INACCESSIBLE", "error"), partial = remark("CAM_FACE_PARTIAL", "warning");
    std::vector<int> bestDir(info.faces.size(), -1);
    for (size_t f = 0; f < info.faces.size(); ++f) {
        if (cancelled(cancel)) return Error("CAM_CANCELLED");
        const FaceInfo& fi = info.faces[f];
        if (fi.samples.empty()) continue;
        const auto r = reach(k, body, fi, dirs, rMin);
        double best = 0;
        for (size_t c = 0; c < r.size(); ++c)
            if (r[c] > best) best = r[c], bestDir[f] = int(c);
        if (best >= 1 - 1e-9) continue;
        if (best > 0) {
            addFaces(partial, {int(f)});
            worsen(int(f), FaceState::Warning);
            continue;
        }
        const bool away = std::all_of(dirs.begin(), dirs.end(), [&](const Vec3& d) {
            return std::all_of(fi.normals.begin(), fi.normals.end(), [&](const Vec3& n) { return n.dot(d) < FACING_AWAY; });
        });
        addFaces(away ? undercut : inaccessible, {int(f)});
        worsen(int(f), FaceState::Bad);
    }
    for (Remark* r : {&undercut, &inaccessible, &partial})
        if (!r->faces.empty()) {
            r->values = Json{{"count", r->faces.size()}};
            res.remarks.push_back(*r);
        }
    for (size_t f = 0; f < info.faces.size(); ++f) {
        const FaceInfo& fi = info.faces[f];
        if (!fi.concaveCylinder || fi.span >= CAM_FULL_TURN) continue;
        const Vec3 a = fi.surface.dir.normalized();
        if (std::none_of(dirs.begin(), dirs.end(), [&](const Vec3& d) { return std::abs(d.dot(a)) > CAM_PARALLEL_COS; })) continue;
        if (rMin > 0 && fi.surface.radius < rMin - CAM_ZERO_TOL) {
            Remark r = remark("CAM_CORNER_RADIUS", "warning", Json{{"radius", fi.surface.radius}, {"toolRadius", rMin}});
            addFaces(r, {int(f)});
            worsen(int(f), FaceState::Warning);
            res.remarks.push_back(r);
        }
    }
    const int ne = kernel::topology(k).counts(body).edges;
    for (int e = 0; e < ne; ++e) {
        const auto [fa, fb] = kernel::topology(k).edgeFaces(body, e);
        if (fa < 0 || fb < 0 || fa == fb) continue;
        const FaceInfo& A = info.faces[size_t(fa)];
        const FaceInfo& B = info.faces[size_t(fb)];
        if (A.surface.kind != kernel::SurfaceInfo::Kind::Plane || B.surface.kind != kernel::SurfaceInfo::Kind::Plane || A.normals.empty() || B.normals.empty()) continue;
        const auto [va, vb] = kernel::topology(k).edgeVertices(body, e);
        const Point3 p0 = kernel::measure(k).vertexPoint(body, va), p1 = kernel::measure(k).vertexPoint(body, vb);
        if ((p1 - p0).norm() < 1e-6) continue;
        const Vec3 dir = (p1 - p0).normalized();
        if (std::none_of(dirs.begin(), dirs.end(), [&](const Vec3& d) { return std::abs(d.dot(dir)) > CAM_PARALLEL_COS; })) continue;
        if ((B.centroid - A.centroid).dot(A.normals[0]) <= 1e-6 || (A.centroid - B.centroid).dot(B.normals[0]) <= 1e-6) continue;
        if (std::abs(A.normals[0].dot(B.normals[0])) > CAM_PARALLEL_COS) continue;
        Remark r = remark("CAM_CORNER_SHARP", "warning", Json{{"radius", 0}, {"toolRadius", rMin}});
        addFaces(r, {fa, fb});
        r.edges.push_back(e);
        worsen(fa, FaceState::Warning);
        worsen(fb, FaceState::Warning);
        res.remarks.push_back(r);
    }
    std::set<std::pair<int, int>> pairs;
    for (size_t f = 0; f < info.faces.size(); ++f) {
        const FaceInfo& fi = info.faces[f];
        if (fi.surface.kind != kernel::SurfaceInfo::Kind::Plane || fi.samples.empty()) continue;
        const Vec3 n = fi.normals[0];
        const Point3 p = fi.centroid;
        const Point3 q = kernel::geometry(k).closestPointOnFace(body, int(f), p);
        for (int side : {1, -1}) {
            const auto [g, dist] = firstHit(k, body, q + n * side * CAM_FACE_OFFSET, n * side);
            if (g < 0 || g == int(f)) continue;
            const FaceInfo& gi = info.faces[size_t(g)];
            if (gi.surface.kind != kernel::SurfaceInfo::Kind::Plane || gi.normals.empty() || gi.normals[0].dot(n) > -CAM_PARALLEL_COS) continue;
            const double w = dist + CAM_FACE_OFFSET;
            const int fi0 = int(f);
            const std::pair<int, int> key = fi0 < g ? std::pair<int, int>{fi0, g} : std::pair<int, int>{g, fi0};
            if (!pairs.insert({key.first * 2 + (side > 0 ? 0 : 1), key.second}).second) continue;
            if (side > 0) {
                const bool wall = std::any_of(dirs.begin(), dirs.end(), [&](const Vec3& d) { return std::abs(n.dot(d)) < WALL_COS; });
                if (!wall) continue;
                const double dMin = 2 * rMin;
                if (dMin > 0 && w < dMin - CAM_ZERO_TOL) {
                    Remark r = remark("CAM_SLOT_NARROW", "error", Json{{"width", w}, {"toolDiameter", dMin}});
                    addFaces(r, {int(f), g});
                    worsen(int(f), FaceState::Bad);
                    worsen(g, FaceState::Bad);
                    res.remarks.push_back(r);
                }
                for (const Vec3& d : dirs) {
                    if (std::abs(n.dot(d)) >= WALL_COS) continue;
                    const auto [lo, hi] = extent(fi.points, d);
                    const double depth = hi - lo;
                    if (w > 0 && depth / w > t.deepPocket) {
                        Remark r = remark("CAM_DEEP_POCKET", "warning", Json{{"depth", depth}, {"width", w}, {"ratio", depth / w}, {"limit", t.deepPocket}});
                        addFaces(r, {int(f), g});
                        worsen(int(f), FaceState::Warning);
                        worsen(g, FaceState::Warning);
                        res.remarks.push_back(r);
                    }
                    break;
                }
            } else if (w < t.thinWall - CAM_ZERO_TOL) {
                Remark r = remark("CAM_THIN_WALL", "warning", Json{{"thickness", w}, {"limit", t.thinWall}});
                addFaces(r, {int(f), g});
                worsen(int(f), FaceState::Warning);
                worsen(g, FaceState::Warning);
                res.remarks.push_back(r);
            }
        }
    }
    const double flute = longestFlute(tools);
    if (flute > 0)
        for (size_t f = 0; f < info.faces.size(); ++f) {
            if (bestDir[f] < 0 || info.faces[f].points.empty()) continue;
            const Vec3& d = dirs[size_t(bestDir[f])];
            double topCoord = -1e300;
            for (int c = 0; c < 8; ++c) {
                const Point3 corner((c & 1) ? info.box.max().x() : info.box.min().x(), (c & 2) ? info.box.max().y() : info.box.min().y(),
                                    (c & 4) ? info.box.max().z() : info.box.min().z());
                topCoord = std::max(topCoord, corner.dot(d));
            }
            const double depth = topCoord - extent(info.faces[f].points, d).first;
            if (depth > flute + CAM_ZERO_TOL) {
                Remark r = remark("CAM_TOOL_REACH", "warning", Json{{"depth", depth}, {"length", flute}});
                addFaces(r, {int(f)});
                worsen(int(f), FaceState::Warning);
                res.remarks.push_back(r);
            }
        }
    for (const auto& h : findHoles(k, body, info)) {
        auto add = [&](const char* code, Json v) {
            Remark r = remark(code, "warning", std::move(v));
            addFaces(r, {h.face});
            worsen(h.face, FaceState::Warning);
            res.remarks.push_back(r);
        };
        const auto& series = drillSeries();
        if (std::none_of(series.begin(), series.end(), [&](double d) { return std::abs(d - h.diameter) <= CAM_SERIES_TOL; }))
            add("CAM_HOLE_DIAMETER", Json{{"diameter", h.diameter}});
        if (h.depth > t.holeDepth * h.diameter) add("CAM_HOLE_DEEP", Json{{"depth", h.depth}, {"diameter", h.diameter}, {"limit", t.holeDepth}});
        if (h.flatBottom) add("CAM_HOLE_FLAT_BOTTOM", Json{{"diameter", h.diameter}});
        if (h.inclinedEntry) add("CAM_HOLE_INCLINED_ENTRY", Json{{"diameter", h.diameter}});
        if (std::none_of(dirs.begin(), dirs.end(), [&](const Vec3& d) { return d.dot(h.axis) > CAM_PARALLEL_COS; }))
            add("CAM_HOLE_AXIS", Json{{"diameter", h.diameter}});
    }
    return res;
}

Result<CheckResult> checkTurning(const kernel::Kernel& k, const kernel::Shape& body, const Point3& origin, const Vec3& axis, const std::vector<Tool>& tools,
                                 const Thresholds&, const Cancel* cancel) {
    CheckResult res;
    const int nf = kernel::topology(k).counts(body).faces;
    res.faces.assign(size_t(std::max(0, nf)), FaceState::Ok);
    auto prof = toolpath::turnProfile(k, body, origin, axis, CAM_CHORD);
    if (cancelled(cancel)) return Error("CAM_CANCELLED");
    if (!prof) {
        if (prof.error().code != "TOOLPATH_NOT_REVOLUTION") return prof.error();
        Remark r = remark("CAM_NOT_REVOLUTION", "error", Json{{"detail", [&] { const std::string* x = prof.error().stringParam("detail"); return x ? *x : std::string(); }()}});
        for (int f = 0; f < nf; ++f) r.faces.push_back(f);
        res.faces.assign(size_t(std::max(0, nf)), FaceState::Bad);
        res.remarks.push_back(r);
        return res;
    }
    const Vec3 a = axis.normalized();
    auto facesAt = [&](double z0, double z1, Remark& r, FaceState s) {
        const double lo = std::min(z0, z1) - 1e-6, hi = std::max(z0, z1) + 1e-6;
        for (int f = 0; f < nf; ++f) {
            const Point3 c = kernel::measure(k).faceCentroid(body, f);
            const double z = (c - origin).dot(a);
            if (z >= lo && z <= hi) {
                r.faces.push_back(f);
                if (int(s) > int(res.faces[size_t(f)])) res.faces[size_t(f)] = s;
            }
        }
    };
    static const std::map<std::string, double> insertAngle = {{"C", 80}, {"D", 55}, {"S", 90}, {"T", 60}, {"V", 35}, {"W", 80}, {"R", 0}};
    double allow = 0, nose = 0, grooveMin = 0;
    for (const auto& tl : tools) {
        if (tl.kind == "turnInsert" && tl.text("holderKind", "external") == "external") {
            const auto it = insertAngle.find(tl.text("shape", "C"));
            const double ins = it == insertAngle.end() ? 80 : it->second;
            allow = std::max(allow, 180 - tl.param("leadAngle", 95) - ins);
            nose = nose == 0 ? tl.param("noseRadius", 0.4) : std::min(nose, tl.param("noseRadius", 0.4));
        }
        if (tl.kind == "turnGroove") grooveMin = grooveMin == 0 ? tl.param("width", 3) : std::min(grooveMin, tl.param("width", 3));
    }
    const auto& pr = prof->outer;
    for (size_t i = 0; i + 1 < pr.size(); ++i) {
        const double dz = pr[i + 1].x() - pr[i].x(), dr = pr[i + 1].y() - pr[i].y();
        if (dr >= -1e-9 || std::abs(dz) < 1e-9) continue;
        const double ang = std::atan2(-dr, std::abs(dz)) * 180 / PI;
        if (ang > allow + 1e-6) {
            Remark r = remark("CAM_TURN_UNDERCUT", "error", Json{{"z0", pr[i].x()}, {"z1", pr[i + 1].x()}, {"angle", ang}, {"limit", allow}});
            facesAt(pr[i].x(), pr[i + 1].x(), r, FaceState::Bad);
            res.remarks.push_back(r);
        }
    }
    for (size_t i = 1; i + 2 < pr.size(); ++i) {
        if (std::abs(pr[i].x() - pr[i - 1].x()) > 1e-6 || pr[i].y() >= pr[i - 1].y()) continue;
        if (std::abs(pr[i + 2].x() - pr[i + 1].x()) > 1e-6 || pr[i + 2].y() <= pr[i + 1].y()) continue;
        const double w = std::abs(pr[i].x() - pr[i + 1].x());
        if (grooveMin > 0 && w < grooveMin - CAM_ZERO_TOL) {
            Remark r = remark("CAM_GROOVE_NARROW", "error", Json{{"width", w}, {"toolWidth", grooveMin}});
            facesAt(pr[i].x(), pr[i + 1].x(), r, FaceState::Bad);
            res.remarks.push_back(r);
        }
    }
    if (nose > 0)
        for (size_t i = 1; i + 1 < pr.size(); ++i) {
            const Vec2 d1 = pr[i] - pr[i - 1], d2 = pr[i + 1] - pr[i];
            if (d1.x() * d2.y() - d1.y() * d2.x() < -1e-9) {
                Remark r = remark("CAM_TURN_CORNER", "warning", Json{{"z", pr[i].x()}, {"radius", 0}, {"noseRadius", nose}});
                facesAt(pr[i].x(), pr[i].x(), r, FaceState::Warning);
                res.remarks.push_back(r);
            }
        }
    return res;
}

}
