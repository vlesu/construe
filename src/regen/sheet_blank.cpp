// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/sheet_blank.h"

#include "base_json/json.h"

#include "base_geom/constants.h"

#include <cmath>

namespace construe::regen {

namespace {

using construe::Json;

Json p2(const Point2& p) { return Json::array({p.x(), p.y()}); }
Json v3(const Vec3& p) { return Json::array({p.x(), p.y(), p.z()}); }

Json seg(const sheet::Seg& s) {
    switch (s.kind) {
        case sheet::Seg::Kind::Line: return Json::array({"l", s.a.x(), s.a.y(), s.b.x(), s.b.y(), s.label});
        case sheet::Seg::Kind::Arc: return Json::array({"a", s.c.x(), s.c.y(), s.r, s.a.x(), s.a.y(), s.b.x(), s.b.y(), s.rev ? 1 : 0, s.label});
        case sheet::Seg::Kind::Circle: return Json::array({"c", s.c.x(), s.c.y(), s.r, s.label});
        case sheet::Seg::Kind::Spline: {
            Json poles = Json::array();
            for (const auto& q : s.curve.poles) poles.push_back(p2(q));
            return Json::array({"s", s.curve.degree, poles, s.curve.weights, s.curve.knots, s.curve.mults, s.rev ? 1 : 0, s.label});
        }
    }
    return Json::array({"l", s.a.x(), s.a.y(), s.b.x(), s.b.y(), s.label});
}
Json developMap(const kernel::DevelopMap& m) {
    using MK = kernel::DevelopMap::Kind;
    Json j = {{"kind", m.kind == MK::Cylinder ? "cylinder" : m.kind == MK::Cone ? "cone" : "plane"},
              {"origin", v3(m.origin)},
              {"axis", v3(m.axis)},
              {"xRef", v3(m.xRef)}};
    if (m.kind != MK::Plane) j["radius"] = m.radius;
    if (m.kind == MK::Cone) j["halfAngle"] = m.halfAngle;
    return j;
}
Json loop(const sheet::Loop& l) {
    Json a = Json::array();
    for (const auto& s : l) a.push_back(seg(s));
    return a;
}
Json region(const sheet::Region& r) {
    Json j = {{"outer", loop(r.outer)}};
    if (!r.holes.empty()) {
        Json h = Json::array();
        for (const auto& l : r.holes) h.push_back(loop(l));
        j["holes"] = h;
    }
    return j;
}

struct Reader {
    std::string bad;
    bool fail(const std::string& d) {
        if (bad.empty()) bad = d;
        return false;
    }
    bool num(const Json& j, double& out, const char* d) {
        if (!j.is_number()) return fail(d);
        out = j.get<double>();
        return std::isfinite(out) || fail(d);
    }
    bool pt2(const Json& j, Point2& out, const char* d) {
        double x, y;
        if (!j.is_array() || j.size() != 2 || !num(j[0], x, d) || !num(j[1], y, d)) return fail(d);
        out = {x, y};
        return true;
    }
    bool vec3(const Json& j, Vec3& out, const char* d) {
        double x, y, z;
        if (!j.is_array() || j.size() != 3 || !num(j[0], x, d) || !num(j[1], y, d) || !num(j[2], z, d)) return fail(d);
        out = {x, y, z};
        return true;
    }
    bool segment(const Json& j, sheet::Seg& s) {
        if (!j.is_array() || j.empty() || !j[0].is_string() || !j.back().is_string()) return fail("region");
        const std::string k = j[0];
        s.label = j.back();
        auto n = [&](size_t i, double& v) { return i < j.size() && num(j[i], v, "region"); };
        double v[9];
        if (k == "l" && j.size() == 6) {
            for (int i = 0; i < 4; ++i)
                if (!n(size_t(i + 1), v[i])) return false;
            s.kind = sheet::Seg::Kind::Line, s.a = {v[0], v[1]}, s.b = {v[2], v[3]};
            return true;
        }
        if (k == "a" && j.size() == 10) {
            for (int i = 0; i < 8; ++i)
                if (!n(size_t(i + 1), v[i])) return false;
            s.kind = sheet::Seg::Kind::Arc, s.c = {v[0], v[1]}, s.r = v[2], s.a = {v[3], v[4]}, s.b = {v[5], v[6]}, s.rev = v[7] != 0;
            return s.r > 0 || fail("region");
        }
        if (k == "c" && j.size() == 5) {
            for (int i = 0; i < 3; ++i)
                if (!n(size_t(i + 1), v[i])) return false;
            s.kind = sheet::Seg::Kind::Circle, s.c = {v[0], v[1]}, s.r = v[2];
            return s.r > 0 || fail("region");
        }
        if (k == "s" && j.size() == 8) {
            spline::Curve& c = s.curve;
            if (!isIntegral(j[1]) || !j[2].is_array() || !j[3].is_array() || !j[4].is_array() || !j[5].is_array()) return fail("region");
            c.degree = j[1].get<int>();
            if (c.degree < 1) return fail("region");
            for (const auto& q : j[2]) {
                Point2 pt;
                if (!pt2(q, pt, "region")) return false;
                c.poles.push_back(pt);
            }
            for (const auto& w : j[3]) {
                double x;
                if (!num(w, x, "region") || x <= 0) return fail("region");
                c.weights.push_back(x);
            }
            for (const auto& u : j[4]) {
                double x;
                if (!num(u, x, "region")) return false;
                c.knots.push_back(x);
            }
            int total = 0;
            for (const auto& mu : j[5]) {
                if (!isIntegral(mu) || mu.get<int>() < 1) return fail("region");
                c.mults.push_back(mu.get<int>());
                total += c.mults.back();
            }
            if (!j[6].is_number()) return fail("region");
            s.rev = j[6].get<double>() != 0;
            const size_t n = c.poles.size();
            if (n < size_t(c.degree) + 1 || (!c.weights.empty() && c.weights.size() != n) || c.knots.size() < 2 ||
                c.knots.size() != c.mults.size() || total != int(n) + c.degree + 1)
                return fail("region");
            for (size_t i = 1; i < c.knots.size(); ++i)
                if (!(c.knots[i] > c.knots[i - 1])) return fail("region");
            s.kind = sheet::Seg::Kind::Spline, s.a = c.poles.front(), s.b = c.poles.back();
            return true;
        }
        return fail("region");
    }
    bool mapOf(const Json& j, kernel::DevelopMap& m) {
        using MK = kernel::DevelopMap::Kind;
        if (!j.is_object() || !j.contains("kind") || !j["kind"].is_string()) return fail("map");
        const std::string k = j["kind"];
        if (k == "cylinder") m.kind = MK::Cylinder;
        else if (k == "cone") m.kind = MK::Cone;
        else if (k == "plane") m.kind = MK::Plane;
        else return fail("map");
        Vec3 o;
        if (!j.contains("origin") || !vec3(j["origin"], o, "map") || !j.contains("axis") || !vec3(j["axis"], m.axis, "map") ||
            !j.contains("xRef") || !vec3(j["xRef"], m.xRef, "map"))
            return fail("map");
        m.origin = o;
        if (std::abs(m.axis.norm() - 1) > 1e-9 || std::abs(m.xRef.norm() - 1) > 1e-9 || std::abs(m.axis.dot(m.xRef)) > 1e-9) return fail("map");
        if (m.kind != MK::Plane && (!j.contains("radius") || !num(j["radius"], m.radius, "map") || m.radius <= 0)) return fail("map");
        if (m.kind == MK::Cone && (!j.contains("halfAngle") || !num(j["halfAngle"], m.halfAngle, "map") || m.halfAngle <= 0 || m.halfAngle >= PI / 2))
            return fail("map");
        return true;
    }
    bool loopOf(const Json& j, sheet::Loop& l) {
        if (!j.is_array() || j.empty()) return fail("region");
        for (const auto& s : j) {
            l.emplace_back();
            if (!segment(s, l.back())) return false;
        }
        return true;
    }
    bool regionOf(const Json& j, sheet::Region& r) {
        if (!j.is_object() || !j.contains("outer") || !loopOf(j["outer"], r.outer)) return fail("region");
        if (j.contains("holes")) {
            if (!j["holes"].is_array()) return fail("region");
            for (const auto& h : j["holes"]) {
                r.holes.emplace_back();
                if (!loopOf(h, r.holes.back())) return false;
            }
        }
        return true;
    }
};

}

Json opsToJson(const std::vector<sheet::PieceOp>& ops) {
    Json a = Json::array();
    for (const auto& op : ops)
        a.push_back({{"kind", op.kind == sheet::PieceOp::Kind::Subtract ? "subtract" : op.kind == sheet::PieceOp::Kind::Add ? "add" : "intersect"},
                     {"region", region(op.region)}});
    return a;
}

std::optional<std::vector<sheet::PieceOp>> opsFromJson(const Json& j) {
    if (!j.is_array()) return std::nullopt;
    Reader rd;
    std::vector<sheet::PieceOp> out;
    for (const auto& jo : j) {
        sheet::PieceOp op;
        if (!jo.is_object() || !jo.contains("kind") || !jo["kind"].is_string()) return std::nullopt;
        const std::string k = jo["kind"];
        if (k != "subtract" && k != "add" && k != "intersect") return std::nullopt;
        op.kind = k == "subtract" ? sheet::PieceOp::Kind::Subtract : k == "add" ? sheet::PieceOp::Kind::Add : sheet::PieceOp::Kind::Intersect;
        if (!jo.contains("region") || !rd.regionOf(jo["region"], op.region)) return std::nullopt;
        out.push_back(std::move(op));
    }
    return out;
}

Json blankToJson(const sheet::Model& m) {
    Json j;
    j["thickness"] = m.params.thickness;
    j["root"] = {{"origin", v3(m.root.translation())}, {"x", v3(m.root.linear().col(0))}, {"z", v3(m.root.linear().col(2))}};
    Json ps = Json::array();
    for (const auto& p : m.pieces) {
        Json jp;
        jp["kind"] = p.kind == sheet::Piece::Kind::Wall   ? "wall"
                     : p.kind == sheet::Piece::Kind::Roll ? "roll"
                     : p.kind == sheet::Piece::Kind::Ruled ? "ruled"
                                                           : "bend";
        jp["parent"] = p.parent;
        if (p.kind == sheet::Piece::Kind::Roll) {
            jp["faces"] = Json::array({p.faceA, p.faceB});
            jp["region"] = region(p.region);
            jp["map"] = developMap(p.roll);
        } else if (p.kind == sheet::Piece::Kind::Wall) {
            jp["faces"] = Json::array({p.faceA, p.faceB});
            jp["region"] = region(p.region);
        } else if (p.kind == sheet::Piece::Kind::Ruled) {
            jp["faces"] = Json::array({p.faceA, p.faceB});
            jp["region"] = region(p.region);
            Json pa = Json::array(), pb = Json::array(), nk = Json::array();
            for (size_t k = 0; k < p.ruled.pa.size(); ++k) pa.push_back(v3(p.ruled.pa[k])), pb.push_back(v3(p.ruled.pb[k])), nk.push_back(v3(p.ruled.nk[k]));
            jp["ruled"] = {{"normal", v3(p.ruled.normal)}, {"ca", v3(p.ruled.ca)}, {"cb", v3(p.ruled.cb)}, {"pa", pa}, {"pb", pb}, {"nk", nk},
                           {"open", p.ruled.open}};
        } else {
            jp["origin"] = p2(p.origin);
            jp["out"] = p2(Point2(p.out));
            jp["w"] = Json::array({p.w0, p.w1});
            jp["ba"] = p.ba;
            jp["angle"] = p.angle;
            jp["radius"] = p.radius;
            jp["up"] = p.up;
            jp["faces"] = Json::array({p.faceIn, p.faceOut, p.faceL, p.faceR, p.faceS, p.faceE});
        }
        if (!p.ops.empty()) jp["ops"] = opsToJson(p.ops);
        ps.push_back(jp);
    }
    j["pieces"] = ps;
    return j;
}

Result<sheet::Model> blankFromJson(const Json& j) {
    Reader rd;
    sheet::Model m;
    auto err = [&](const std::string& d) { return Error("SHEET_BLANK_INVALID").with("detail", rd.bad.empty() ? d : rd.bad); };
    if (!j.is_object()) return err("blank");
    if (!j.contains("thickness") || !rd.num(j["thickness"], m.params.thickness, "thickness") || m.params.thickness <= 0) return err("thickness");
    if (!j.contains("root") || !j["root"].is_object()) return err("root");
    Vec3 o, x, z;
    const Json& r = j["root"];
    if (!r.contains("origin") || !r.contains("x") || !r.contains("z") || !rd.vec3(r["origin"], o, "root") || !rd.vec3(r["x"], x, "root") ||
        !rd.vec3(r["z"], z, "root"))
        return err("root");
    if (std::abs(x.norm() - 1) > 1e-9 || std::abs(z.norm() - 1) > 1e-9 || std::abs(x.dot(z)) > 1e-9) return err("root");
    m.root = Transform3::Identity();
    m.root.linear().col(0) = x;
    m.root.linear().col(1) = z.cross(x);
    m.root.linear().col(2) = z;
    m.root.translation() = o;
    if (!j.contains("pieces") || !j["pieces"].is_array() || j["pieces"].empty()) return err("pieces");
    for (const auto& jp : j["pieces"]) {
        sheet::Piece p;
        if (!jp.is_object() || !jp.contains("kind") || !jp["kind"].is_string() || !jp.contains("parent") || !jp["parent"].is_number())
            return err("pieces");
        {
            const double pv = jp["parent"].get<double>();
            if (!std::isfinite(pv) || pv != std::floor(pv) || std::abs(pv) > 1e9) return err("parent");
            p.parent = int(pv);
        }
        if (p.parent < -1 || p.parent >= int(m.pieces.size()) || (p.parent < 0 && !m.pieces.empty())) return err("parent");
        const std::string kind = jp["kind"];
        const Json& fs = jp.contains("faces") ? jp["faces"] : Json();
        auto faces = [&](size_t n) {
            if (!fs.is_array() || fs.size() != n) return false;
            for (const auto& f : fs)
                if (!f.is_string() || f.get<std::string>().empty()) return false;
            return true;
        };
        if (kind == "wall") {
            p.kind = sheet::Piece::Kind::Wall;
            if (!faces(2)) return err("faces");
            p.faceA = fs[0], p.faceB = fs[1];
            if (!jp.contains("region") || !rd.regionOf(jp["region"], p.region)) return err("region");
        } else if (kind == "roll") {
            p.kind = sheet::Piece::Kind::Roll;
            if (p.parent != -1) return err("parent");
            if (!faces(2)) return err("faces");
            p.faceA = fs[0], p.faceB = fs[1];
            if (!jp.contains("region") || !rd.regionOf(jp["region"], p.region)) return err("region");
            if (!jp.contains("map") || !rd.mapOf(jp["map"], p.roll)) return err("map");
        } else if (kind == "ruled") {
            p.kind = sheet::Piece::Kind::Ruled;
            if (p.parent != -1) return err("parent");
            if (!faces(2)) return err("faces");
            p.faceA = fs[0], p.faceB = fs[1];
            if (!jp.contains("region") || !rd.regionOf(jp["region"], p.region)) return err("region");
            const Json& rj = jp.contains("ruled") ? jp["ruled"] : Json();
            if (!rj.is_object() || !rj.contains("normal") || !rd.vec3(rj["normal"], p.ruled.normal, "ruled") || !rj.contains("ca") ||
                !rd.vec3(rj["ca"], p.ruled.ca, "ruled") || !rj.contains("cb") || !rd.vec3(rj["cb"], p.ruled.cb, "ruled"))
                return err("ruled");
            auto list = [&](const char* key, std::vector<Point3>& out) {
                if (!rj.contains(key) || !rj[key].is_array()) return false;
                for (const auto& x : rj[key]) {
                    Vec3 v;
                    if (!rd.vec3(x, v, "ruled")) return false;
                    out.push_back(v);
                }
                return true;
            };
            std::vector<Point3> nk;
            if (!list("pa", p.ruled.pa) || !list("pb", p.ruled.pb) || !list("nk", nk) || p.ruled.pa.size() < 2 ||
                p.ruled.pb.size() != p.ruled.pa.size() || nk.size() != p.ruled.pa.size() || !rj.contains("open") || !rj["open"].is_boolean())
                return err("ruled");
            for (const auto& v : nk) p.ruled.nk.push_back(v);
            p.ruled.open = rj["open"].get<bool>();
        } else if (kind == "bend") {
            p.kind = sheet::Piece::Kind::Bend;
            if (!faces(6)) return err("faces");
            p.faceIn = fs[0], p.faceOut = fs[1], p.faceL = fs[2], p.faceR = fs[3], p.faceS = fs[4], p.faceE = fs[5];
            Point2 out;
            if (!jp.contains("origin") || !rd.pt2(jp["origin"], p.origin, "origin") || !jp.contains("out") || !rd.pt2(jp["out"], out, "out"))
                return err("bend");
            if (std::abs(out.norm() - 1) > 1e-9) return err("out");
            p.out = out;
            p.axis = Vec2(-out.y(), out.x());
            if (!jp.contains("w") || !jp["w"].is_array() || jp["w"].size() != 2 || !rd.num(jp["w"][0], p.w0, "w") || !rd.num(jp["w"][1], p.w1, "w") ||
                p.w0 >= p.w1)
                return err("w");
            if (!jp.contains("ba") || !rd.num(jp["ba"], p.ba, "ba") || p.ba < 0) return err("ba");
            if (!jp.contains("angle") || !rd.num(jp["angle"], p.angle, "angle") || p.angle <= 0 || p.angle > PI + 1e-12) return err("angle");
            if (!jp.contains("radius") || !rd.num(jp["radius"], p.radius, "radius") || p.radius < 0) return err("radius");
            if (!jp.contains("up") || !jp["up"].is_boolean()) return err("up");
            p.up = jp["up"].get<bool>();
            if (p.parent < 0 || m.pieces[size_t(p.parent)].kind != sheet::Piece::Kind::Wall) return err("parent");
            p.region = sheet::bendRect(p.origin, p.axis, p.out, p.w0, p.w1, 0, p.ba, p.faceS, p.faceE, p.faceL, p.faceR);
        } else {
            return err("kind");
        }
        if (p.kind == sheet::Piece::Kind::Wall && p.parent >= 0 && m.pieces[size_t(p.parent)].kind == sheet::Piece::Kind::Bend) {
            for (const auto& q : m.pieces)
                if (q.kind == sheet::Piece::Kind::Wall && q.parent == p.parent) return err("parent");
        }
        if (jp.contains("ops")) {
            auto ops = opsFromJson(jp["ops"]);
            if (!ops) return err("ops");
            p.ops = std::move(*ops);
        }
        m.pieces.push_back(std::move(p));
    }
    if (m.pieces.front().kind == sheet::Piece::Kind::Bend) return err("pieces");
    if (m.pieces.front().kind == sheet::Piece::Kind::Roll && m.pieces.size() != 1) return err("pieces");
    if (m.pieces.front().kind == sheet::Piece::Kind::Ruled && m.pieces.size() != 1) return err("pieces");
    return m;
}

}
