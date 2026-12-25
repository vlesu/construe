// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "cam/library.h"

#include "base_util/files.h"

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace construe::cam {

namespace {

const unsigned char kMachines[] = {
#include "cam/machines_data.inc"
};
const unsigned char kTools[] = {
#include "cam/tools_data.inc"
};
const unsigned char kPosts[] = {
#include "cam/posts_data.inc"
};

Json embedded(const unsigned char* data, size_t n) { return Json::parse(std::string(reinterpret_cast<const char*>(data), n)); }

Error recordError(const std::string& name, const std::string& detail) { return Error("CAM_RECORD").with("name", name).with("detail", detail); }

std::array<double, 2> range(const Json& j, std::array<double, 2> fallback) {
    if (!j.is_array() || j.size() != 2 || !j[0].is_number() || !j[1].is_number()) return fallback;
    return {j[0].get<double>(), j[1].get<double>()};
}

Holder holderFromJson(const Json& j) {
    Holder h;
    h.id = j.value("id", std::string());
    h.name = j.value("name", std::string());
    if (j.contains("segments"))
        for (const auto& s : j["segments"])
            if (s.is_array() && s.size() == 3) h.segments.push_back({s[0].get<double>(), s[1].get<double>(), s[2].get<double>()});
    return h;
}

Json holderToJson(const Holder& h) {
    Json j = Json::object();
    if (!h.name.empty()) j["name"] = h.name;
    Json segs = Json::array();
    for (const auto& s : h.segments) segs.push_back(Json::array({s.length, s.bottom, s.top}));
    j["segments"] = segs;
    return j;
}

}

double Tool::param(const std::string& key, double fallback) const {
    if (params.contains(key) && params[key].is_number()) return params[key].get<double>();
    return fallback;
}

std::string Tool::text(const std::string& key, const std::string& fallback) const {
    if (params.contains(key) && params[key].is_string()) return params[key].get<std::string>();
    return fallback;
}

int Tool::edges() const {
    if (kind == "faceMill") return std::max(1, int(param("inserts", 1)));
    if (kind == "drill" || kind == "tap" || kind == "centerDrill" || turning()) return 1;
    return std::max(1, int(param("flutes", 2)));
}

bool Tool::turning() const { return kind == "turnInsert" || kind == "turnGroove" || kind == "turnThread" || kind == "turnDrill"; }

toolpath::ToolShape Tool::shape() const {
    toolpath::ToolShape s;
    s.diameter = param("diameter", kind == "turnGroove" ? param("width", 3) : 10);
    s.fluteLength = param("fluteLength", s.diameter * 2);
    s.stickout = param("stickout", std::max(s.fluteLength + 5, s.diameter * 3));
    s.shankDiameter = param("shankDiameter", 0);
    if (kind == "ballEndMill") {
        s.cutter = toolpath::Cutter::Ball;
    } else if (kind == "bullNoseMill") {
        s.cutter = toolpath::Cutter::BullNose;
        s.cornerRadius = param("cornerRadius", 1);
    } else if (kind == "chamferMill") {
        s.cutter = toolpath::Cutter::Chamfer;
        s.tipDiameter = param("tipDiameter", 0);
        s.angle = param("angle", 90);
    } else if (kind == "drill" || kind == "centerDrill" || kind == "turnDrill") {
        s.cutter = toolpath::Cutter::Drill;
        s.angle = param("pointAngle", 118);
    } else {
        s.cutter = toolpath::Cutter::Flat;
    }
    if (holder) s.holder = holder->segments;
    return s;
}

const std::vector<Machine>& builtinMachines() {
    static const std::vector<Machine> list = [] {
        std::vector<Machine> out;
        const Json j = embedded(kMachines, sizeof(kMachines));
        for (const auto& m : j["machines"])
            if (auto r = machineFromJson(m)) out.push_back(*r);
        return out;
    }();
    return list;
}

const std::vector<Holder>& builtinHolders() {
    static const std::vector<Holder> list = [] {
        std::vector<Holder> out;
        const Json j = embedded(kTools, sizeof(kTools));
        for (const auto& h : j["holders"]) out.push_back(holderFromJson(h));
        return out;
    }();
    return list;
}

const std::vector<Tool>& builtinTools() {
    static const std::vector<Tool> list = [] {
        std::vector<Tool> out;
        const Json j = embedded(kTools, sizeof(kTools));
        for (Json t : j["tools"]) {
            const std::string hid = t.value("holder", std::string());
            t.erase("holder");
            auto r = toolFromJson(t);
            if (!r) continue;
            for (const auto& h : builtinHolders())
                if (h.id == hid) r->holder = h;
            out.push_back(*r);
        }
        return out;
    }();
    return list;
}

const std::vector<Post>& builtinPosts() {
    static const std::vector<Post> list = [] {
        std::vector<Post> out;
        const Json j = embedded(kPosts, sizeof(kPosts));
        for (const auto& p : j["posts"]) out.push_back({p["id"].get<std::string>(), p.value("name", std::string()), p});
        return out;
    }();
    return list;
}

const Post* findPost(const std::string& id) {
    for (const auto& p : builtinPosts())
        if (p.id == id) return &p;
    return nullptr;
}

Json machineToJson(const Machine& m) {
    Json j = Json::object();
    j["id"] = m.id;
    j["name"] = m.name;
    j["kind"] = m.kind;
    Json tr = Json::object();
    tr["x"] = Json::array({m.travel.min().x(), m.travel.max().x()});
    if (!m.lathe()) tr["y"] = Json::array({m.travel.min().y(), m.travel.max().y()});
    tr["z"] = Json::array({m.travel.min().z(), m.travel.max().z()});
    j["travel"] = tr;
    if (m.rotary)
        j["rotary"] = Json{{"axis", m.rotary->axis},
                           {"center", Json::array({m.rotary->center.x(), m.rotary->center.y(), m.rotary->center.z()})},
                           {"limits", Json::array({m.rotary->limits[0], m.rotary->limits[1]})}};
    j["spindle"] = Json::array({m.spindle[0], m.spindle[1]});
    j["feedMax"] = m.feedMax;
    j["rapid"] = m.rapid;
    j["magazine"] = Json{{"slots", m.slots}, {"changeTime", m.changeTime}, {"toolLengthMax", m.toolLengthMax}, {"toolDiameterMax", m.toolDiameterMax}};
    if (!m.post.empty()) j["post"] = m.post;
    return j;
}

Result<Machine> machineFromJson(const Json& j) {
    if (!j.is_object()) return recordError("machine", "not an object");
    Machine m;
    m.id = j.value("id", std::string());
    m.name = j.value("name", std::string());
    m.kind = j.value("kind", std::string("mill3"));
    if (m.kind != "mill3" && m.kind != "mill3+2" && m.kind != "lathe") return recordError("kind", "unknown machine kind");
    const Json tr = j.value("travel", Json::object());
    const auto x = range(tr.value("x", Json()), {0, 500}), y = range(tr.value("y", Json()), {0, 0}), z = range(tr.value("z", Json()), {-400, 0});
    m.travel = BBox3(Point3(x[0], y[0], z[0]), Point3(x[1], y[1], z[1]));
    if (j.contains("rotary") && j["rotary"].is_object()) {
        Machine::Rotary r;
        r.axis = j["rotary"].value("axis", std::string("B"));
        const Json c = j["rotary"].value("center", Json::array({0, 0, 0}));
        if (c.is_array() && c.size() == 3) r.center = Point3(c[0].get<double>(), c[1].get<double>(), c[2].get<double>());
        r.limits = range(j["rotary"].value("limits", Json()), {-120, 120});
        m.rotary = r;
    }
    m.spindle = range(j.value("spindle", Json()), {100, 10000});
    m.feedMax = j.value("feedMax", 10000.0);
    m.rapid = j.value("rapid", 20000.0);
    const Json mg = j.value("magazine", Json::object());
    m.slots = mg.value("slots", 24);
    m.changeTime = mg.value("changeTime", 5.0);
    m.toolLengthMax = mg.value("toolLengthMax", 250.0);
    m.toolDiameterMax = mg.value("toolDiameterMax", 80.0);
    m.post = j.value("post", std::string("fanuc"));
    return m;
}

Json toolToJson(const Tool& t) {
    Json j = Json::object();
    j["id"] = t.id;
    if (!t.name.empty()) j["name"] = t.name;
    j["kind"] = t.kind;
    j["number"] = t.number;
    j["params"] = t.params;
    if (t.holder) j["holder"] = holderToJson(*t.holder);
    return j;
}

Result<Tool> toolFromJson(const Json& j) {
    if (!j.is_object()) return recordError("tool", "not an object");
    Tool t;
    t.id = j.value("id", std::string());
    t.name = j.value("name", std::string());
    t.kind = j.value("kind", std::string());
    static const std::vector<std::string> kinds = {"flatEndMill", "ballEndMill", "bullNoseMill", "faceMill", "chamferMill", "centerDrill",
                                                   "drill", "tap", "turnInsert", "turnGroove", "turnThread", "turnDrill"};
    if (std::find(kinds.begin(), kinds.end(), t.kind) == kinds.end()) return recordError("kind", "unknown tool kind");
    t.number = j.value("number", 1);
    t.params = j.value("params", Json::object());
    if (j.contains("holder") && j["holder"].is_object()) t.holder = holderFromJson(j["holder"]);
    return t;
}

Result<UserLibrary> readUserLibrary(const std::string& dir) {
    UserLibrary lib;
    const std::filesystem::path d = u8path(dir);
    for (const char* file : {"machines.json", "tools.json"}) {
        const auto bytes = readFileBytes(d / file);
        if (!bytes) continue;
        Json j;
        try {
            j = Json::parse(*bytes);
        } catch (const std::exception& e) {
            return Error("CAM_LIBRARY").with("name", std::string(file)).with("detail", std::string(e.what()));
        }
        const bool machines = std::string(file) == "machines.json";
        const Json list = j.value(machines ? "machines" : "tools", Json::array());
        for (const auto& r : list) {
            if (machines) {
                auto m = machineFromJson(r);
                if (!m) return Error("CAM_LIBRARY").with("name", std::string(file)).with("detail", m.error().code);
                lib.machines.push_back(*m);
            } else {
                auto t = toolFromJson(r);
                if (!t) return Error("CAM_LIBRARY").with("name", std::string(file)).with("detail", t.error().code);
                lib.tools.push_back(*t);
            }
        }
    }
    return lib;
}

Status writeUserLibrary(const std::string& dir, const UserLibrary& lib) {
    const std::filesystem::path d = u8path(dir);
    std::error_code ec;
    std::filesystem::create_directories(d, ec);
    Json ms = Json::array(), ts = Json::array();
    for (const auto& m : lib.machines) ms.push_back(machineToJson(m));
    for (const auto& t : lib.tools) ts.push_back(toolToJson(t));
    const std::pair<const char*, Json> files[] = {{"machines.json", Json{{"format", "construe-cam-machines"}, {"version", 1}, {"machines", ms}}},
                                                  {"tools.json", Json{{"format", "construe-cam-tools"}, {"version", 1}, {"tools", ts}}}};
    for (const auto& [name, j] : files) {
        std::ofstream out(d / name, std::ios::binary);
        out << j.dump(2) << "\n";
        if (!out) return Error("CAM_LIBRARY").with("name", std::string(name)).with("detail", std::string("not written"));
    }
    return okStatus();
}

}
