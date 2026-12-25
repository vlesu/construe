// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "appearance/appearance.h"

#include <algorithm>
#include <cmath>
#include <regex>

namespace construe::appearance {

namespace {

Error schemaError(const std::string& path, const std::string& name) {
    return Error("DOC_SCHEMA").with("name", name).with("detail", std::string("missing or invalid")).with("path", path + "/" + name);
}

Json vec(const Vec3& v) { return Json::array({v.x(), v.y(), v.z()}); }

std::optional<Vec3> readVec(const Json& j) {
    if (!j.is_array() || j.size() != 3) return std::nullopt;
    for (const auto& x : j)
        if (!x.is_number()) return std::nullopt;
    return Vec3(j[0].get<double>(), j[1].get<double>(), j[2].get<double>());
}

bool unit01(const Json& j) { return j.is_number() && j.get<double>() >= 0 && j.get<double>() <= 1; }

bool imageRef(const std::string& s) {
    static const std::regex re("^([0-9a-f]{16}|lib:[a-z0-9_]+)$");
    return std::regex_match(s, re);
}

}

const char* kindName(Projection::Kind k) {
    switch (k) {
    case Projection::Kind::Box: return "box";
    case Projection::Kind::Planar: return "planar";
    case Projection::Kind::Cylindrical: return "cylindrical";
    }
    return "box";
}

std::optional<Projection::Kind> kindFromName(const std::string& n) {
    if (n == "box") return Projection::Kind::Box;
    if (n == "planar") return Projection::Kind::Planar;
    if (n == "cylindrical") return Projection::Kind::Cylindrical;
    return std::nullopt;
}

std::string hexColor(const std::array<uint8_t, 3>& c) {
    static const char* hex = "0123456789ABCDEF";
    std::string s = "#";
    for (uint8_t x : c) s += hex[x >> 4], s += hex[x & 15];
    return s;
}

std::optional<std::array<uint8_t, 3>> parseHexColor(const std::string& s) {
    static const std::regex re("^#[0-9A-F]{6}$");
    if (!std::regex_match(s, re)) return std::nullopt;
    std::array<uint8_t, 3> c{};
    for (int i = 0; i < 3; ++i) c[size_t(i)] = uint8_t(std::stoi(s.substr(size_t(1 + 2 * i), 2), nullptr, 16));
    return c;
}

Appearance colorAppearance(const std::array<uint8_t, 3>& rgb) {
    Appearance a;
    a.baseColor = rgb;
    return a;
}

Json toJson(const Appearance& a) {
    Json j = Json::object();
    if (!a.name.empty()) j["name"] = a.name;
    if (a.library) j["library"] = Json{{"id", a.library->id}, {"version", a.library->version}};
    j["baseColor"] = hexColor(a.baseColor);
    if (!a.baseTexture.empty()) j["baseTexture"] = Json{{"image", a.baseTexture}};
    if (!a.normalMap.empty()) j["normalMap"] = Json{{"image", a.normalMap}};
    if (!a.roughnessMap.empty()) j["roughnessMap"] = Json{{"image", a.roughnessMap}};
    j["metallic"] = a.metallic;
    j["roughness"] = a.roughness;
    j["opacity"] = a.opacity;
    if (a.normalStrength) j["normalStrength"] = *a.normalStrength;
    if (a.projection) {
        const Projection& p = *a.projection;
        Json pj = Json::object();
        pj["kind"] = kindName(p.kind);
        pj["origin"] = vec(p.origin);
        pj["u"] = vec(p.u);
        pj["v"] = vec(p.v);
        pj["scale"] = p.scale;
        pj["rotation"] = p.rotation;
        pj["offset"] = Json::array({p.du, p.dv});
        if (p.radius) pj["radius"] = *p.radius;
        j["projection"] = pj;
    }
    return j;
}

Result<Appearance> fromJson(const Json& j, const std::string& path) {
    if (!j.is_object()) return Error("DOC_SCHEMA").with("name", std::string("appearance")).with("detail", std::string("expected object")).with("path", path);
    static const char* known[] = {"name", "library", "baseColor", "baseTexture", "normalMap", "roughnessMap",
                                  "metallic", "roughness", "opacity", "normalStrength", "projection"};
    for (const auto& [k, v] : j.items())
        if (std::find_if(std::begin(known), std::end(known), [&](const char* n) { return k == n; }) == std::end(known))
            return schemaError(path, k);
    Appearance a;
    if (j.contains("name")) {
        if (!j["name"].is_string()) return schemaError(path, "name");
        a.name = j["name"].get<std::string>();
    }
    if (j.contains("library")) {
        const Json& l = j["library"];
        static const std::regex id("^[a-z0-9_]+$");
        const bool versionOk = l.is_object() && l.contains("version") && l["version"].is_number() && l["version"].get<double>() >= 1 &&
                               l["version"].get<double>() <= 2147483647.0 && std::floor(l["version"].get<double>()) == l["version"].get<double>();
        if (!l.is_object() || l.size() != 2 || !l.contains("id") || !l["id"].is_string() || !std::regex_match(l["id"].get<std::string>(), id) ||
            !versionOk)
            return schemaError(path, "library");
        a.library = Library{l["id"].get<std::string>(), int(l["version"].get<double>())};
    }
    if (!j.contains("baseColor") || !j["baseColor"].is_string()) return schemaError(path, "baseColor");
    const auto c = parseHexColor(j["baseColor"].get<std::string>());
    if (!c) return schemaError(path, "baseColor");
    a.baseColor = *c;
    for (auto [key, dst] : {std::pair<const char*, std::string*>{"baseTexture", &a.baseTexture}, {"normalMap", &a.normalMap},
                            {"roughnessMap", &a.roughnessMap}}) {
        if (!j.contains(key)) continue;
        const Json& t = j[key];
        if (!t.is_object() || t.size() != 1 || !t.contains("image") || !t["image"].is_string() || !imageRef(t["image"].get<std::string>()))
            return schemaError(path, key);
        *dst = t["image"].get<std::string>();
    }
    for (auto [key, dst] : {std::pair<const char*, double*>{"metallic", &a.metallic}, {"roughness", &a.roughness}, {"opacity", &a.opacity}}) {
        if (!j.contains(key) || !unit01(j[key])) return schemaError(path, key);
        *dst = j[key].get<double>();
    }
    if (j.contains("normalStrength")) {
        const Json& s = j["normalStrength"];
        if (!s.is_number() || s.get<double>() < 0 || s.get<double>() > 2) return schemaError(path, "normalStrength");
        a.normalStrength = s.get<double>();
    }
    if (!j.contains("projection")) return schemaError(path, "projection");
    {
        const Json& p = j["projection"];
        const std::string pp = path + "/projection";
        if (!p.is_object()) return schemaError(path, "projection");
        for (const auto& [k, v] : p.items())
            if (k != "kind" && k != "origin" && k != "u" && k != "v" && k != "scale" && k != "rotation" && k != "offset" && k != "radius")
                return schemaError(pp, k);
        Projection pr;
        if (!p.contains("kind") || !p["kind"].is_string() || !kindFromName(p["kind"].get<std::string>())) return schemaError(pp, "kind");
        pr.kind = *kindFromName(p["kind"].get<std::string>());
        for (auto [key, dst] : {std::pair<const char*, Vec3*>{"origin", &pr.origin}, {"u", &pr.u}, {"v", &pr.v}}) {
            if (!p.contains(key)) return schemaError(pp, key);
            const auto x = readVec(p[key]);
            if (!x) return schemaError(pp, key);
            *dst = *x;
        }
        if (!p.contains("scale") || !p["scale"].is_number() || !(p["scale"].get<double>() > 0)) return schemaError(pp, "scale");
        pr.scale = p["scale"].get<double>();
        if (!p.contains("rotation") || !p["rotation"].is_number()) return schemaError(pp, "rotation");
        pr.rotation = p["rotation"].get<double>();
        if (!p.contains("offset") || !p["offset"].is_array() || p["offset"].size() != 2 || !p["offset"][0].is_number() ||
            !p["offset"][1].is_number())
            return schemaError(pp, "offset");
        pr.du = p["offset"][0].get<double>(), pr.dv = p["offset"][1].get<double>();
        if (p.contains("radius")) {
            if (!p["radius"].is_number() || !(p["radius"].get<double>() > 0)) return schemaError(pp, "radius");
            pr.radius = p["radius"].get<double>();
        }
        a.projection = pr;
    }
    return a;
}

std::string canonical(const Appearance& a) { return toJson(a).dump(); }

Projection initialBinding(Projection::Kind kind, const BBox3& box, double scale) {
    Projection p;
    p.kind = kind;
    p.scale = scale > 0 ? scale : TEXTURE_DEFAULT_SCALE_MM;
    const Vec3 size = box.isEmpty() ? Vec3(1, 1, 1) : Vec3(box.sizes());
    int major = 0;
    for (int i = 1; i < 3; ++i)
        if (size[i] > size[major]) major = i;
    const Vec3 axes[3] = {Vec3::UnitX(), Vec3::UnitY(), Vec3::UnitZ()};
    if (kind == Projection::Kind::Cylindrical) {
        p.u = axes[(major + 1) % 3];
        p.v = axes[(major + 2) % 3];
        p.origin = box.isEmpty() ? Point3::Zero() : Point3(box.center());
        double r = 0;
        if (!box.isEmpty())
            for (int c = 0; c < 8; ++c) {
                const Vec3 d = Point3(box.corner(Eigen::AlignedBox3d::CornerType(c))) - p.origin;
                const Vec3 w = axes[major];
                r = std::max(r, (d - d.dot(w) * w).norm());
            }
        if (r > 0) p.radius = r;
    } else {
        p.u = axes[major];
        p.v = axes[(major + 1) % 3];
        p.origin = box.isEmpty() ? Point3::Zero() : Point3(box.min());
    }
    return p;
}

}
