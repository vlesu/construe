// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "cam/machining.h"
#include "cam/cam_internal.h"
#include "cam/check.h"

#include "base_geom/constants.h"

#include <cmath>
#include <cstdlib>

namespace construe::cam {

namespace {

Error recordError(const std::string& name, const std::string& detail) { return Error("CAM_RECORD").with("name", name).with("detail", detail); }

Result<double> plainLength(const std::string& s) {
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    if (end == s.c_str()) return recordError("length", "not a length: " + s);
    std::string rest(end);
    while (!rest.empty() && rest.front() == ' ') rest.erase(rest.begin());
    if (!rest.empty() && rest != "mm") return recordError("length", "not a length: " + s);
    return v;
}

std::string fmtLength(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.6g mm", v);
    return buf;
}

}

double Operation::param(const std::string& key, double fallback) const {
    return params.contains(key) && params[key].is_number() ? params[key].get<double>() : fallback;
}

std::string Operation::text(const std::string& key, const std::string& fallback) const {
    return params.contains(key) && params[key].is_string() ? params[key].get<std::string>() : fallback;
}

const Tool* Machining::tool(const std::string& id) const {
    for (const auto& t : tools)
        if (t.id == id) return &t;
    return nullptr;
}

Result<Machining> machiningFromJson(const Json& r, const std::function<Result<double>(const std::string&)>& lengths) {
    auto len = [&](const Json& v) -> Result<double> {
        if (v.is_number()) return v.get<double>();
        if (!v.is_string()) return recordError("length", "not a length");
        return lengths ? lengths(v.get<std::string>()) : plainLength(v.get<std::string>());
    };
    if (!r.is_object()) return recordError("machining", "not an object");
    Machining m;
    m.part = r.contains("part") ? r["part"].value("element", std::string()) : std::string();
    m.body = r.contains("part") ? r["part"].value("body", std::string()) : std::string();
    m.material = r.value("material", std::string());
    m.materialGroup = r.value("materialGroup", std::string());
    auto mc = machineFromJson(r.value("machine", Json::object()));
    if (!mc) return mc.error();
    m.machine = *mc;
    for (const auto& t : r.value("tools", Json::array())) {
        auto tt = toolFromJson(t);
        if (!tt) return tt.error();
        m.tools.push_back(*tt);
    }
    const Json st = r.value("stock", Json::object());
    m.stock.kind = st.value("kind", std::string("box"));
    if (st.contains("size")) {
        Vec3 v;
        for (int i = 0; i < 3; ++i) {
            auto x = len(st["size"][size_t(i)]);
            if (!x) return x.error();
            v[i] = *x;
        }
        m.stock.size = v;
    }
    if (st.contains("margins"))
        for (int i = 0; i < 6; ++i) {
            auto x = len(st["margins"][size_t(i)]);
            if (!x) return x.error();
            m.stock.margins[size_t(i)] = *x;
        }
    for (const char* k : {"diameter", "inner", "length", "margin"})
        if (st.contains(k)) {
            auto x = len(st[k]);
            if (!x) return x.error();
            (std::string(k) == "diameter" ? m.stock.diameter : std::string(k) == "inner" ? m.stock.inner : std::string(k) == "length" ? m.stock.length : m.stock.margin) = *x;
        }
    if (st.contains("faceMargins"))
        for (int i = 0; i < 2; ++i) {
            auto x = len(st["faceMargins"][size_t(i)]);
            if (!x) return x.error();
            m.stock.faceMargins[size_t(i)] = *x;
        }
    m.stock.axis = st.value("axis", std::string("z"));
    m.stock.element = st.value("element", std::string());
    m.stock.body = st.value("body", std::string());
    for (const auto& sj : r.value("setups", Json::array())) {
        Setup s;
        s.id = sj.value("id", std::string());
        s.name = sj.value("name", std::string());
        s.axis = sj.value("axis", std::string("+Z"));
        s.rotation = sj.value("rotation", 0.0);
        s.rotaryAngle = sj.value("rotaryAngle", 0.0);
        const Json z = sj.value("zero", Json::object());
        s.zero = z.value("kind", std::string("stockTop"));
        s.zeroRef = z.value("ref", std::string());
        s.offset = z.value("offset", 54);
        s.fixtures = sj.value("fixtures", Json::array());
        for (const auto& oj : sj.value("operations", Json::array())) {
            Operation o;
            o.id = oj.value("id", std::string());
            o.type = oj.value("type", std::string());
            o.name = oj.value("name", std::string());
            o.tool = oj.value("tool", std::string());
            o.suppressed = oj.value("suppressed", false);
            o.refs = oj.value("refs", std::vector<std::string>{});
            o.params = oj.value("params", Json::object());
            const Json c = oj.value("cutting", Json::object());
            auto opt = [&](const char* k) -> std::optional<double> {
                if (c.contains(k) && c[k].is_number()) return c[k].get<double>();
                return std::nullopt;
            };
            o.cutting.spindle = opt("spindle");
            o.cutting.feed = opt("feed");
            o.cutting.plunge = opt("plunge");
            o.cutting.vc = opt("vc");
            o.cutting.fz = opt("fz");
            o.cutting.coolant = c.value("coolant", std::string("flood"));
            s.operations.push_back(std::move(o));
        }
        m.setups.push_back(std::move(s));
    }
    const Json post = r.value("post", Json::object());
    m.post = post.value("id", std::string("fanuc"));
    m.postParams = post.value("params", Json::object());
    return m;
}

Json machiningToJson(const Machining& m) {
    Json r = Json::object();
    r["part"] = m.body.empty() ? Json{{"element", m.part}} : Json{{"element", m.part}, {"body", m.body}};
    if (!m.material.empty()) r["material"] = m.material;
    if (!m.materialGroup.empty()) r["materialGroup"] = m.materialGroup;
    r["machine"] = machineToJson(m.machine);
    Json ts = Json::array();
    for (const auto& t : m.tools) ts.push_back(toolToJson(t));
    r["tools"] = ts;
    Json st = Json::object();
    st["kind"] = m.stock.kind;
    if (m.stock.kind == "box") {
        if (m.stock.size) st["size"] = Json::array({fmtLength(m.stock.size->x()), fmtLength(m.stock.size->y()), fmtLength(m.stock.size->z())});
        Json mg = Json::array();
        for (double v : m.stock.margins) mg.push_back(fmtLength(v));
        st["margins"] = mg;
    } else if (m.stock.kind == "cylinder" || m.stock.kind == "tube") {
        st["diameter"] = fmtLength(m.stock.diameter);
        if (m.stock.kind == "tube") st["inner"] = fmtLength(m.stock.inner);
        st["length"] = fmtLength(m.stock.length);
        st["faceMargins"] = Json::array({fmtLength(m.stock.faceMargins[0]), fmtLength(m.stock.faceMargins[1])});
        st["axis"] = m.stock.axis;
    } else {
        if (!m.stock.element.empty()) st["element"] = m.stock.element;
        if (!m.stock.body.empty()) st["body"] = m.stock.body;
        st["margin"] = fmtLength(m.stock.margin);
    }
    r["stock"] = st;
    Json ss = Json::array();
    for (const auto& s : m.setups) {
        Json sj = Json::object();
        sj["id"] = s.id;
        sj["name"] = s.name;
        sj["axis"] = s.axis;
        if (s.rotation != 0) sj["rotation"] = s.rotation;
        if (s.rotaryAngle != 0) sj["rotaryAngle"] = s.rotaryAngle;
        Json z = Json::object();
        z["kind"] = s.zero;
        if (!s.zeroRef.empty()) z["ref"] = s.zeroRef;
        z["offset"] = s.offset;
        sj["zero"] = z;
        if (!s.fixtures.empty()) sj["fixtures"] = s.fixtures;
        Json os = Json::array();
        for (const auto& o : s.operations) {
            Json oj = Json::object();
            oj["id"] = o.id;
            oj["type"] = o.type;
            oj["name"] = o.name;
            oj["tool"] = o.tool;
            if (o.suppressed) oj["suppressed"] = true;
            if (!o.refs.empty()) oj["refs"] = o.refs;
            if (!o.params.empty()) oj["params"] = o.params;
            Json c = Json::object();
            if (o.cutting.spindle) c["spindle"] = *o.cutting.spindle;
            if (o.cutting.feed) c["feed"] = *o.cutting.feed;
            if (o.cutting.plunge) c["plunge"] = *o.cutting.plunge;
            if (o.cutting.vc) c["vc"] = *o.cutting.vc;
            if (o.cutting.fz) c["fz"] = *o.cutting.fz;
            if (o.cutting.coolant != "flood") c["coolant"] = o.cutting.coolant;
            if (!c.empty()) oj["cutting"] = c;
            os.push_back(oj);
        }
        sj["operations"] = os;
        ss.push_back(sj);
    }
    r["setups"] = ss;
    r["post"] = m.postParams.empty() ? Json{{"id", m.post}} : Json{{"id", m.post}, {"params", m.postParams}};
    return r;
}

Json newMachiningRecord(const std::string& part, const Machine& machine) {
    Machining m;
    m.part = part;
    m.machine = machine;
    if (machine.lathe()) {
        m.stock.kind = "cylinder";
        m.stock.axis = "z";
        m.stock.faceMargins = {CAM_NEW_FACE_MARGIN, CAM_NEW_FACE_MARGIN};
    } else {
        m.stock.margins = {CAM_NEW_MARGIN, CAM_NEW_MARGIN, CAM_NEW_MARGIN, CAM_NEW_MARGIN, 0, CAM_NEW_MARGIN};
    }
    Setup s;
    s.id = "s1";
    s.name = "Установка 1";
    s.axis = "+Z";
    m.setups.push_back(s);
    m.post = machine.post.empty() ? "fanuc" : machine.post;
    Json r = machiningToJson(m);
    if (machine.lathe()) {
        r["stock"]["diameter"] = "0 mm";
        r["stock"]["length"] = "0 mm";
    }
    return r;
}

Vec3 axisVector(const std::string& axis) { return directionVector(axis); }

Mat3 setupRotation(const Setup& s) {
    const Vec3 z = axisVector(s.axis);
    Vec3 x = Vec3::UnitX();
    if (std::abs(z.x()) > 0.9) x = Vec3::UnitY();
    else if (std::abs(z.y()) > 0.9) x = Vec3::UnitZ();
    else if (std::abs(z.x()) > 0.7) x = Vec3::UnitY();
    x = (x - z * x.dot(z)).normalized();
    const Vec3 y = z.cross(x);
    Mat3 r;
    r.row(0) = x.transpose();
    r.row(1) = y.transpose();
    r.row(2) = z.transpose();
    const double a = s.rotation * PI / 180;
    Mat3 rz;
    rz << std::cos(a), -std::sin(a), 0, std::sin(a), std::cos(a), 0, 0, 0, 1;
    return rz * r;
}

bool isTurningOperation(const std::string& type) { return type.rfind("turn", 0) == 0; }

}
