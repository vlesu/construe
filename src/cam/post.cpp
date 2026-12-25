// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "cam/post.h"
#include "cam/cam_internal.h"

#include "base_geom/constants.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>
#include <sstream>

namespace construe::cam {

namespace {

std::string fill(std::string s, const std::map<std::string, std::string>& v) {
    for (const auto& [k, x] : v) {
        const std::string key = "{" + k + "}";
        for (size_t p = s.find(key); p != std::string::npos; p = s.find(key, p + x.size())) s.replace(p, key.size(), x);
    }
    return s;
}

std::string asciiText(const std::string& s) {
    static const char* const LOWER[] = {"a", "b", "v", "g", "d", "e", "zh", "z", "i", "y", "k", "l", "m", "n", "o", "p",
                                        "r", "s", "t", "u", "f", "kh", "ts", "ch", "sh", "shch", "", "y", "", "e", "yu", "ya"};
    std::string o;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            o += c == '(' || c == ')' ? '_' : char(c);
            ++i;
            continue;
        }
        size_t n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
        if (i + n > s.size()) n = s.size() - i;
        unsigned cp = n == 2 ? ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3Fu) : 0;
        if (cp >= 0x410 && cp <= 0x44F) {
            const bool upper = cp < 0x430;
            std::string l = LOWER[(cp - 0x410) % 32];
            if (upper && !l.empty()) l[0] = char(l[0] - 'a' + 'A');
            o += l;
        } else if (cp == 0x401 || cp == 0x451) {
            o += cp == 0x401 ? "E" : "e";
        } else if (cp == 0xD8 || cp == 0xF8) {
            o += "D";
        } else {
            o += '_';
        }
        i += n;
    }
    return o;
}

struct Writer {
    const Json& d;
    bool inch = false, lineNumbers = false;
    int line = 0, step = 10, decimals = 3;
    std::ostringstream out;
    std::optional<std::string> motion;
    std::optional<double> x, y, z, f;
    std::string comp;

    explicit Writer(const Json& data) : d(data) {}
    std::string code(const char* k, const std::map<std::string, std::string>& v = {}) const {
        return fill(d.contains(k) && d[k].is_string() ? d[k].get<std::string>() : std::string(), v);
    }
    std::string num(double v) const {
        if (inch) v /= 25.4;
        if (std::abs(v) < 0.5 * std::pow(10.0, -decimals)) v = 0;
        char buf[48];
        std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
        return buf;
    }
    void emit(const std::string& text) {
        if (text.empty()) return;
        if (lineNumbers) {
            out << "N" << line << " ";
            line += step;
        }
        out << text << "\n";
    }
    void raw(const std::string& text) {
        if (!text.empty()) out << text << "\n";
    }
    void comment(const std::string& text) { raw(fill(d.value("comment", std::string("({text})")), {{"text", asciiText(text)}})); }
    std::string feed(double v) const {
        if (std::abs(v - std::round(v)) < 1e-6) return std::to_string(long(std::lround(v)));
        char buf[48];
        std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
        return buf;
    }
};

std::string fmt(double v, int decimals = 3) {
    char buf[48];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
    return buf;
}

std::string intStr(double v) { return std::to_string(long(std::lround(v))); }

}

Result<std::string> postProgram(const ProgramInput& in, const Post& post, const Json& params) {
    if (!in.machining) return Error("CAM_POST").with("name", post.id).with("detail", std::string("no machining"));
    const Machining& m = *in.machining;
    if (in.setup >= m.setups.size()) return Error("CAM_POST").with("name", post.id).with("detail", std::string("no setup"));
    const Setup& setup = m.setups[in.setup];
    bool anyMove = false;
    for (const auto& p : in.paths)
        for (const auto& x : p.path.moves)
            anyMove = anyMove || x.kind == toolpath::MoveKind::Feed || x.kind == toolpath::MoveKind::Rapid || x.kind == toolpath::MoveKind::Cycle;
    if (!anyMove) return Error("CAM_EMPTY_PROGRAM");
    const Json& d = post.data;
    Writer w(d);
    w.inch = params.value("units", std::string("mm")) == "inch";
    const Json ln = d.value("lineNumbers", Json::object());
    w.lineNumbers = params.value("lineNumbers", ln.value("on", false));
    w.line = ln.value("start", 10);
    w.step = ln.value("step", 10);
    w.decimals = d.value("decimals", 3);
    const bool lathe = m.machine.lathe();
    const bool diameter = lathe && d.value("latheDiameter", true);
    const std::string units = d.value("units", Json::object()).value(w.inch ? "inch" : "mm", std::string("21"));
    const bool rotary = m.machine.kind == "mill3+2" && m.machine.rotary;
    const bool perPosition = params.value("offsetPerPosition", false);
    int offset = setup.offset;
    if (rotary && !perPosition && !m.setups.empty()) offset = m.setups.front().offset;
    Mat3 rot = Mat3::Identity();
    Vec3 shift = Vec3::Zero();
    if (rotary && !perPosition) {
        const double a = setup.rotaryAngle * PI / 180;
        Mat3 ra = Mat3::Identity();
        if (m.machine.rotary->axis == "A") ra << 1, 0, 0, 0, std::cos(a), -std::sin(a), 0, std::sin(a), std::cos(a);
        else ra << std::cos(a), 0, std::sin(a), 0, 1, 0, -std::sin(a), 0, std::cos(a);
        Vec3 c = Vec3::Zero();
        if (params.contains("rotaryCenter") && params["rotaryCenter"].is_array() && params["rotaryCenter"].size() == 3)
            c = Vec3(params["rotaryCenter"][0].get<double>(), params["rotaryCenter"][1].get<double>(), params["rotaryCenter"][2].get<double>());
        rot = ra * in.frame.rotation.transpose();
        shift = ra * (in.frame.rotation.transpose() * in.frame.zero - c);
    }
    Vec3 tip = Vec3::Zero();
    auto place = [&](const Point3& p) { return Point3(rot * p + shift + tip); };
    w.raw(d.value("start", std::string("%")));
    const std::string number = fill(d.value("programNumber", std::string()), {{"number", [&] {
                                                                                    char b[16];
                                                                                    std::snprintf(b, sizeof b, "%04d", in.number);
                                                                                    return std::string(b);
                                                                                }()}});
    if (!number.empty()) w.raw(number + " (" + asciiText(in.name) + ")");
    else w.comment(in.name);
    w.comment("MACHINE " + m.machine.name);
    w.comment("SETUP " + setup.name + " G" + std::to_string(offset) + " " + setup.zero);
    std::vector<std::string> listed;
    for (const auto& p : in.paths) {
        if (p.error) continue;
        for (const auto& t : m.tools) {
            bool used = false;
            for (const auto& s : m.setups[in.setup].operations)
                if (s.id == p.operation && s.tool == t.id) used = true;
            if (!used || std::find(listed.begin(), listed.end(), t.id) != listed.end()) continue;
            listed.push_back(t.id);
            w.comment("T" + std::to_string(t.number) + " D" + fmt(t.turning() ? t.param("noseRadius", 0) * 2 : t.diameter()) + " " + (t.name.empty() ? t.kind : t.name));
        }
    }
    w.emit(fill(lathe ? d.value("safeLathe", std::string()) : d.value("safe", std::string()), {{"units", units}}));
    w.emit(w.code("workOffset", {{"offset", std::to_string(offset)}}));
    if (rotary) w.emit(w.code("rotary", {{"axis", m.machine.rotary->axis}, {"angle", fmt(setup.rotaryAngle)}}));
    int currentTool = 0;
    int pendingLength = 0;
    double currentRpm = 0;
    const std::string lengthComp = d.value("lengthComp", std::string("G43 H{tool}"));
    std::vector<const OperationPath*> done;
    for (const auto& op : in.paths)
        if (!op.error) done.push_back(&op);
    auto toolOf = [](const OperationPath& p) {
        for (const auto& x : p.path.moves)
            if (x.kind == toolpath::MoveKind::ToolChange) return x.tool;
        return 0;
    };
    for (size_t oi = 0; oi < done.size(); ++oi) {
        const OperationPath& op = *done[oi];
        bool cycle = false;
        bool perRev = false;
        Point3 at = Point3::Zero();
        bool haveAt = false;
        for (const auto& x : op.path.moves) {
            switch (x.kind) {
                case toolpath::MoveKind::Comment:
                    w.comment(x.text);
                    break;
                case toolpath::MoveKind::ToolChange:
                    if (x.tool != currentTool) {
                        w.emit(w.code(lathe ? "latheToolChange" : "toolChange", {{"tool", lathe ? (x.tool < 10 ? "0" : "") + std::to_string(x.tool) : std::to_string(x.tool)}}));
                        currentTool = x.tool;
                        if (!lathe) pendingLength = x.tool;
                        tip = Vec3::Zero();
                        for (const auto& t : m.tools)
                            if (lathe && t.number == x.tool && t.kind == "turnInsert") {
                                const double r = t.param("noseRadius", 0);
                                tip = Vec3(t.text("holderKind", "external") == "boring" ? r : -r, 0, -r);
                            }
                        w.x.reset(), w.y.reset(), w.z.reset(), w.motion.reset(), w.f.reset();
                    }
                    break;
                case toolpath::MoveKind::Spindle:
                    if (x.css) {
                        const std::string lim = w.code("spindleLimit", {{"max", intStr(x.spindleMax)}});
                        if (!lim.empty()) w.emit(lim);
                        w.emit(w.code("css", {{"vc", intStr(x.spindle)}, {"max", intStr(x.spindleMax)}}) + " " + (x.clockwise ? "M3" : "M4"));
                    } else {
                        if (lathe) w.emit(w.code("rpmMode"));
                        w.emit(w.code(x.clockwise ? "spindleCw" : "spindleCcw", {{"rpm", intStr(x.spindle)}}));
                        currentRpm = double(std::lround(x.spindle));
                    }
                    break;
                case toolpath::MoveKind::Coolant: {
                    const Json c = d.value("coolant", Json::object());
                    w.emit(c.value(x.coolant, std::string()));
                    break;
                }
                case toolpath::MoveKind::Rapid:
                case toolpath::MoveKind::Feed:
                case toolpath::MoveKind::ArcCw:
                case toolpath::MoveKind::ArcCcw: {
                    if (cycle) {
                        w.emit(d["cycles"].value("cancel", std::string("G80")));
                        cycle = false;
                    }
                    const Point3 p = place(x.to);
                    std::string word;
                    const bool feedMove = x.kind != toolpath::MoveKind::Rapid;
                    const bool thread = x.text == "thread";
                    if (feedMove && x.feedPerRev != perRev) {
                        perRev = x.feedPerRev;
                        w.emit(lathe ? w.code(perRev ? "latheFeedPerRev" : "latheFeedPerMin") : w.code(perRev ? "feedPerRev" : "feedPerMin"));
                        w.f.reset();
                    }
                    const std::string mcode = thread ? d.value("thread", std::string("G32"))
                                            : x.kind == toolpath::MoveKind::Rapid ? w.code("rapid")
                                            : x.kind == toolpath::MoveKind::Feed ? w.code("feed")
                                            : x.kind == toolpath::MoveKind::ArcCw ? w.code("cw") : w.code("ccw");
                    if (x.compensation == 40) word += w.code("compCancel") + " ";
                    if (x.compensation == 41) word += w.code("compLeft", {{"tool", std::to_string(currentTool)}}) + " ";
                    if (x.compensation == 42) word += w.code("compRight", {{"tool", std::to_string(currentTool)}}) + " ";
                    if (!w.motion || *w.motion != mcode || thread) {
                        word += mcode + " ";
                        w.motion = mcode;
                    }
                    auto axis = [&](char name, double v, std::optional<double>& last) {
                        if (!last || std::abs(*last - v) > 0.5 * std::pow(10.0, -w.decimals)) {
                            word += std::string(1, name) + w.num(v) + " ";
                            last = v;
                        }
                    };
                    if (lathe) {
                        axis('X', diameter ? 2 * p.x() : p.x(), w.x);
                        axis('Z', p.z(), w.z);
                    } else {
                        axis('X', p.x(), w.x);
                        axis('Y', p.y(), w.y);
                        axis('Z', p.z(), w.z);
                    }
                    if (x.kind == toolpath::MoveKind::ArcCw || x.kind == toolpath::MoveKind::ArcCcw) {
                        const Point3 c = place(x.center);
                        const Point3 from = haveAt ? place(at) : p;
                        if (lathe) word += "I" + w.num(c.x() - from.x()) + " K" + w.num(c.z() - from.z()) + " ";
                        else word += "I" + w.num(c.x() - from.x()) + " J" + w.num(c.y() - from.y()) + " ";
                    }
                    if (feedMove) {
                        const double f = thread ? x.feed : (w.inch && !perRev ? x.feed / 25.4 : x.feed);
                        if (thread) {
                            word += (d.value("thread", std::string("G32")) == "G33" ? "K" : "F") + fmt(f, 4) + " ";
                        } else if (!w.f || std::abs(*w.f - f) > 1e-9) {
                            word += "F" + (perRev ? fmt(f, 3) : w.feed(f)) + " ";
                            w.f = f;
                        }
                        if (thread) w.motion.reset();
                    }
                    if (pendingLength > 0 && word.find('Z') != std::string::npos) {
                        word += fill(lengthComp, {{"tool", std::to_string(pendingLength)}}) + " ";
                        pendingLength = 0;
                    }
                    if (!word.empty() && word.back() == ' ') word.pop_back();
                    if (!word.empty() && word != mcode) w.emit(word);
                    at = x.to;
                    haveAt = true;
                    break;
                }
                case toolpath::MoveKind::Cycle: {
                    const Point3 p = place(x.to);
                    const Json cy = d.value("cycles", Json::object());
                    std::string kind = x.cycle.kind == toolpath::DrillCycle::Kind::Peck ? "peck" : x.cycle.kind == toolpath::DrillCycle::Kind::ChipBreak ? "chipBreak"
                                     : x.cycle.kind == toolpath::DrillCycle::Kind::Dwell ? "dwell" : x.cycle.kind == toolpath::DrillCycle::Kind::Tap ? (x.cycle.leftHand ? "tapLeft" : "tap")
                                     : "simple";
                    const std::string g = cy.value(kind, std::string());
                    const double bottom = place(Point3(x.to.x(), x.to.y(), x.cycle.bottom)).z(), r = place(Point3(x.to.x(), x.to.y(), x.cycle.retract)).z();
                    if (pendingLength > 0) {
                        w.emit(w.code("rapid") + " Z" + w.num(std::max(r, p.z())) + " " + fill(lengthComp, {{"tool", std::to_string(pendingLength)}}));
                        pendingLength = 0;
                    }
                    const bool tapCycle = x.cycle.kind == toolpath::DrillCycle::Kind::Tap;
                    const double cycleFeed = tapCycle && currentRpm > 0 && x.cycle.pitch > 0 ? x.cycle.pitch * currentRpm : x.feed;
                    if (lathe || g.empty() || g == "G33.1") {
                        if (cycle) {
                            w.emit(cy.value("cancel", std::string("G80")));
                            cycle = false;
                        }
                        const double xs = lathe && diameter ? 2 * p.x() : p.x();
                        w.emit(w.code("rapid") + " X" + w.num(xs) + (lathe ? "" : " Y" + w.num(p.y())));
                        w.emit(w.code("rapid") + " Z" + w.num(r));
                        if (g == "G33.1") {
                            w.emit("G33.1 Z" + w.num(bottom) + " K" + fmt(x.cycle.pitch, 4));
                        } else {
                            const double peck = x.cycle.kind == toolpath::DrillCycle::Kind::Peck && x.cycle.peck > 0 ? x.cycle.peck : r - bottom;
                            for (double zz = r - peck; ; zz -= peck) {
                                const double zc = std::max(zz, bottom);
                                w.emit(w.code("feed") + " Z" + w.num(zc) + " F" + (x.feedPerRev ? fmt(x.feed, 3) : w.feed(x.feed)));
                                w.emit(w.code("rapid") + " Z" + w.num(r));
                                if (zc <= bottom + 1e-9) break;
                            }
                        }
                        w.motion.reset(), w.x.reset(), w.y.reset(), w.z.reset(), w.f.reset();
                        break;
                    }
                    std::string word = cy.value("retract", std::string("G98")) + " " + g + " X" + w.num(p.x()) + " Y" + w.num(p.y()) + " Z" + w.num(bottom) + " R" + w.num(r);
                    if (kind == "peck" || kind == "chipBreak") word += " Q" + w.num(x.cycle.peck);
                    if (kind == "dwell") word += " P" + intStr(x.cycle.dwell * 1000);
                    word += " F" + w.feed(w.inch ? cycleFeed / 25.4 : cycleFeed);
                    w.emit(word);
                    cycle = true;
                    w.motion.reset(), w.x.reset(), w.y.reset(), w.z.reset(), w.f.reset();
                    break;
                }
                case toolpath::MoveKind::Rotary:
                    w.emit(w.code("rotary", {{"axis", rotary ? m.machine.rotary->axis : "B"}, {"angle", fmt(x.angle)}}));
                    break;
            }
        }
        if (cycle) w.emit(d["cycles"].value("cancel", std::string("G80")));
        const int next = oi + 1 < done.size() ? toolOf(*done[oi + 1]) : -1;
        if (next != currentTool || next == 0) {
            if (!lathe) w.emit(w.code("lengthCancel"));
            w.emit(w.code("spindleStop"));
        }
    }
    w.emit(lathe ? w.code("latheHome") : w.code("home"));
    for (const auto& e : d.value("end", Json::array())) w.raw(e.get<std::string>());
    return w.out.str();
}

std::string setupSheet(const std::vector<ProgramInput>& setups, const std::string& pngBase64, const std::string& language) {
    const bool ru = language != "en";
    auto L = [&](const char* r, const char* e) { return std::string(ru ? r : e); };
    auto esc = [](const std::string& s) {
        std::string o;
        for (char c : s) {
            if (c == '<') o += "&lt;";
            else if (c == '>') o += "&gt;";
            else if (c == '&') o += "&amp;";
            else o += c;
        }
        return o;
    };
    std::ostringstream h;
    h << "<!doctype html>\n<html lang=\"" << (ru ? "ru" : "en") << "\"><head><meta charset=\"utf-8\"><title>" << L("Карта наладки", "Setup sheet")
      << "</title>\n<style>body{font-family:sans-serif;margin:16px}table{border-collapse:collapse;margin:8px 0}td,th{border:1px solid #888;padding:3px 8px;text-align:left}</style></head><body>\n";
    if (setups.empty() || !setups[0].machining) return h.str() + "</body></html>\n";
    const Machining& m = *setups[0].machining;
    h << "<h1>" << L("Карта наладки", "Setup sheet") << ": " << esc(setups[0].name) << "</h1>\n";
    h << "<p>" << L("Станок", "Machine") << ": " << esc(m.machine.name) << "</p>\n";
    h << "<p>" << L("Заготовка", "Stock") << ": " << esc(m.stock.kind);
    if (!m.material.empty()) h << ", " << esc(m.material);
    h << "</p>\n";
    if (!pngBase64.empty()) h << "<p><img alt=\"view\" style=\"max-width:100%\" src=\"data:image/png;base64," << pngBase64 << "\"></p>\n";
    double total = 0;
    for (const auto& in : setups) {
        const Setup& s = m.setups[in.setup];
        h << "<h2>" << esc(s.name) << "</h2>\n<p>" << L("Ось инструмента", "Tool axis") << ": " << esc(s.axis) << "; " << L("нуль", "zero") << ": G" << s.offset
          << " " << esc(s.zero) << "; " << L("габарит заготовки", "stock size") << ": " << fmt(in.frame.stock.sizes().x(), 1) << " × " << fmt(in.frame.stock.sizes().y(), 1)
          << " × " << fmt(in.frame.stock.sizes().z(), 1) << "</p>\n";
        if (!s.fixtures.empty()) h << "<p>" << L("Оснастка", "Fixtures") << ": " << esc(s.fixtures.dump()) << "</p>\n";
        h << "<table><tr><th>T</th><th>" << L("Инструмент", "Tool") << "</th><th>" << L("Вылет", "Stickout") << "</th><th>" << L("Операция", "Operation")
          << "</th><th>" << L("Время, мин", "Time, min") << "</th></tr>\n";
        for (const auto& p : in.paths) {
            const Operation* op = nullptr;
            for (const auto& o : s.operations)
                if (o.id == p.operation) op = &o;
            const Tool* t = op ? m.tool(op->tool) : nullptr;
            h << "<tr><td>" << (t ? std::to_string(t->number) : "") << "</td><td>" << esc(t ? (t->name.empty() ? t->kind : t->name) : "") << "</td><td>"
              << (t ? fmt(t->param("stickout", 0), 1) : "") << "</td><td>" << esc(op ? op->name : p.operation) << "</td><td>" << fmt(p.stats.time / 60, 2) << "</td></tr>\n";
            total += p.stats.time;
        }
        h << "</table>\n";
    }
    h << "<p>" << L("Общее время, мин", "Total time, min") << ": " << fmt(total / 60, 2) << "</p>\n</body></html>\n";
    return h.str();
}

}
