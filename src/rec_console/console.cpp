// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "rec_console/console.h"

#include "api/core.h"
#include "api/geometry_types.h"
#include "api/theme_host.h"
#include "api_elements/elements.h"
#include "api_exchange_brep/brep.h"
#include "api_geometry/geometry.h"
#include "api_local/local_session.h"
#include "api_reconstruct/reconstruction.h"
#include "base_error/cancel.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_exchange.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_healing.h"
#include "kernel/kernel_topology.h"
#include "kernel/tolerances.h"
#include "rec/congruence.h"
#include "rec/plan.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>

namespace construe::rec_console {

namespace {

namespace fs = std::filesystem;

double secondsSince(std::chrono::steady_clock::time_point t) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
}

constexpr double REC_CLI_BODY_SHARE = 0.5;

class Watchdog {
public:
    Watchdog(Cancel& c, double seconds) {
        if (seconds <= 0) return;
        thread_ = std::thread([this, &c, seconds] {
            std::unique_lock lock(m_);
            if (!cv_.wait_for(lock, std::chrono::duration<double>(seconds), [this] { return done_; })) {
                expired_ = true;
                c.requested.store(true);
            }
        });
    }
    ~Watchdog() { stop(); }
    void stop() {
        if (!thread_.joinable()) return;
        {
            std::lock_guard lock(m_);
            done_ = true;
        }
        cv_.notify_all();
        thread_.join();
    }
    bool expired() {
        std::lock_guard lock(m_);
        return expired_;
    }

private:
    std::thread thread_;
    std::mutex m_;
    std::condition_variable cv_;
    bool done_ = false, expired_ = false;
};

Json partStats(const Json& document, const std::string& element) {
    Json out = {{"features", Json::array()}, {"sketches", Json::array()}};
    for (const auto& e : document.at("elements")) {
        if (e.value("id", "") != element) continue;
        for (const auto& f : e.value("features", Json::array())) {
            const std::string type = f.value("type", "");
            if (type != "sketch") {
                out["features"].push_back(type);
                continue;
            }
            Json s = {{"lines", 0}, {"arcs", 0}, {"circles", 0}, {"splines", 0}, {"points", 0}, {"texts", 0},
                      {"constraints", f.value("constraints", Json::array()).size()}};
            for (const auto& en : f.value("entities", Json::array())) {
                const std::string t = en.value("type", "");
                const char* key = t == "line" ? "lines" : t == "arc" ? "arcs" : t == "circle" ? "circles" : t == "bspline" ? "splines" : t == "point" ? "points" : t == "text" ? "texts" : nullptr;
                if (key && !en.value("construction", false)) s[key] = s[key].get<int>() + 1;
            }
            out["sketches"].push_back(s);
        }
    }
    return out;
}

Json reportJson(const api::ReconstructReport& r, const Json& document) {
    Json out = {{"element", r.element}, {"level", r.level}, {"instances", r.instances}, {"base", r.base}, {"notes", Json::array()}};
    for (const auto& [kind, detail] : r.notes) out["notes"].push_back({{"kind", kind}, {"detail", detail}});
    const Json st = partStats(document, r.element);
    out["features"] = st["features"];
    out["sketches"] = st["sketches"];
    return out;
}

std::string lower(std::string s) {
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

constexpr int REC_CLI_WAIT_MS = 600000;

int facesOf(api::Session& s, const std::string& element, const api::StateRef& ref) {
    if (!api_elements::of(s).setActiveElement(element).ok() || !api::core(s).waitIdle(REC_CLI_WAIT_MS)) return -1;
    auto b = api_geometry::of(s).bodies(ref);
    if (!b) return -1;
    int n = 0;
    for (const auto& x : *b) n += x.faces;
    return n;
}

void addFaceCounts(api::Session& s, const api::ReconstructReport& r, Json& out) {
    const int faces = facesOf(s, r.element, api::StateRef::final());
    if (faces < 0) return;
    int base = 0;
    for (const auto& [id, type] : r.features)
        if (type == "import") {
            base = facesOf(s, r.element, api::StateRef::after(id));
            break;
        }
    if (base < 0) return;
    out["faces"] = faces;
    out["baseFaces"] = base;
}

const char* opKindName(const rec::Op& op) {
    switch (op.kind) {
    case rec::Op::Kind::Extrude: return op.cut ? "cut" : "extrude";
    case rec::Op::Kind::Revolve: return op.cut ? "revolveCut" : "revolve";
    case rec::Op::Kind::Hole: return "hole";
    case rec::Op::Kind::CircleCut: return "circleCut";
    case rec::Op::Kind::Pattern: return "pattern";
    case rec::Op::Kind::Mirror: return "mirror";
    case rec::Op::Kind::Chamfer: return "chamfer";
    case rec::Op::Kind::Fillet: return "fillet";
    case rec::Op::Kind::Draft: return "draft";
    case rec::Op::Kind::Loft: return op.cut ? "loftCut" : "loft";
    case rec::Op::Kind::Shell: return "shell";
    case rec::Op::Kind::Sweep: return "sweep";
    case rec::Op::Kind::Rib: return "rib";
    }
    return "?";
}

Json planSteps(const kernel::Kernel& k, const kernel::Shape& solid, const fs::path& dir, const Cancel* cancel) {
    Json steps = Json::array();
    std::error_code ec;
    fs::create_directories(dir, ec);
    int fileNo = 0;
    auto write = [&](const kernel::Shape& body, const std::string& kind, Json& step) {
        step["faces"] = kernel::canonicalTopology(k, body).counts.faces;
        char name[64];
        std::snprintf(name, sizeof name, "%02d_%s.step", fileNo++, kind.c_str());
        kernel::StepModel m;
        m.products.push_back({.name = kind, .shape = body});
        if (kernel::exchange(k).writeStep((dir / name).string(), m).ok()) step["file"] = name;
    };
    Json first = {{"kind", "source"}};
    write(solid, "source", first);
    steps.push_back(first);
    const rec::Plan plan = rec::recognize(k, solid, cancel);
    const size_t n = plan.ops.size();
    for (size_t end = n; end > plan.baseOps && plan.after.size() == n && plan.resume.size() == n;) {
        size_t b = end - 1;
        while (b > plan.baseOps && plan.resume[b - 1] == plan.resume[b]) --b;
        std::string kind;
        for (size_t i = b; i < end; ++i) kind += (kind.empty() ? "" : "+") + std::string(opKindName(plan.ops[i]));
        Json step = {{"kind", kind}, {"ops", end - b}};
        write(b > plan.baseOps ? plan.after[b - 1] : plan.core, kind, step);
        steps.push_back(step);
        end = b;
    }
    Json base = {{"kind", "base"}, {"base", plan.baseKind}, {"ops", plan.baseOps}};
    if (!plan.core.null()) base["faces"] = kernel::canonicalTopology(k, plan.core).counts.faces;
    steps.push_back(base);
    for (const auto& note : plan.notes) steps.push_back({{"kind", "note"}, {"note", note.kind + ": " + note.detail}});
    return steps;
}

std::vector<kernel::Shape> partSolids(const kernel::Kernel& k, const Json& element, double healTolerance) {
    std::string brep;
    for (const auto& f : element.value("features", Json::array()))
        if (f.value("type", "") == "import") {
            brep = f.contains("brep") ? f.value("brep", "") : f.value("def", Json::object()).value("brep", "");
            break;
        }
    auto shape = kernel::exchange(k).shapeFromBrep(brep);
    if (!shape) return {};
    if (healTolerance > 0)
        if (auto h = kernel::healing(k).healShape(*shape, healTolerance); h && h->toleranceBefore > kernel::KERNEL_MAX_ENTITY_TOL && h->healed)
            shape = h->shape;
    std::vector<kernel::Shape> solids;
    if (kernel::topology(k).counts(*shape).solids > 1)
        for (auto& [sol, faces] : kernel::booleans(k).components(*shape)) solids.push_back(sol);
    if (solids.empty()) solids.push_back(*shape);
    if (solids.size() == 1) return solids;
    const auto groups = rec::groupCongruent(k, solids);
    std::vector<kernel::Shape> reps;
    for (size_t i = 0; i < solids.size(); ++i)
        if (groups[i].group == int(i)) reps.push_back(solids[i]);
    return reps;
}

}

std::string usage() {
    return "construe_rec_cli <file.step|file.construe> [--out result.construe] [--log log.json] [--body ID]\n"
           "                 [--round mm] [--heal mm] [--time-limit s] [--steps folder]\n";
}

double bodySeconds(const Options& o) {
    const double byDefault = api::ReconstructOptions{}.bodySeconds;
    return o.timeLimit > 0 ? std::min(byDefault, o.timeLimit * REC_CLI_BODY_SHARE / rec::REC_TIME_SCALE) : byDefault;
}

bool parseArgs(const std::vector<std::string>& args, Options& o, std::string& error) {
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        const bool hasValue = i + 1 < args.size();
        auto number = [&](double& v) {
            char* end = nullptr;
            const char* text = args[++i].c_str();
            v = std::strtod(text, &end);
            if (end && end != text && *end == 0) return true;
            error = "not a number: " + args[i];
            return false;
        };
        if (a == "--out" && hasValue) o.out = args[++i];
        else if (a == "--log" && hasValue) o.log = args[++i];
        else if (a == "--body" && hasValue) o.body = args[++i];
        else if (a == "--steps" && hasValue) o.steps = args[++i];
        else if (a == "--round" && hasValue) {
            if (!number(o.roundTolerance)) return false;
        } else if (a == "--heal" && hasValue) {
            if (!number(o.healTolerance)) return false;
        } else if (a == "--time-limit" && hasValue) {
            if (!number(o.timeLimit)) return false;
        } else if (a.rfind("--", 0) == 0) {
            error = "unknown option or missing value: " + a;
            return false;
        } else if (o.input.empty()) {
            o.input = a;
        } else {
            error = "more than one input file";
            return false;
        }
    }
    if (o.input.empty()) error = "no input file";
    return error.empty();
}

Json run(const Options& o) {
    const auto start = std::chrono::steady_clock::now();
    Json log = {{"file", o.input}, {"status", "ok"}, {"bodies", Json::array()}};
    auto finish = [&](const std::string& status, const std::string& error) {
        log["status"] = status;
        if (!error.empty()) log["error"] = error;
        log["seconds"] = secondsSince(start);
        if (!o.log.empty()) std::ofstream(fs::u8path(o.log), std::ios::binary) << log.dump(1);
        return log;
    };
    if (!fs::exists(fs::u8path(o.input))) return finish("error", "file not found");
    auto session = api_local::createSession();
    api::Session& s = *session;
    api::Core core = api::core(s);
    const std::string ext = lower(fs::u8path(o.input).extension().string());
    if (ext == ".construe") {
        if (auto st = core.openDocument(o.input); !st) return finish("error", st.error().code);
    } else {
        if (auto r = api_exchange_brep::of(s).importStep(o.input, {.healTolerance = o.healTolerance}); !r) return finish("error", r.error().code);
    }
    std::vector<std::string> bodies;
    const Json opened = Json::parse(core.documentText());
    for (const auto& e : opened.at("elements")) {
        const std::string id = e.value("id", "");
        if (e.value("kind", "") != "body" || (!o.body.empty() && id != o.body)) continue;
        bodies.push_back(id);
    }
    if (bodies.empty()) return finish("error", "no bodies");
    Cancel cancel;
    Watchdog dog(cancel, o.timeLimit);
    api::SessionPtr stepsSession;
    if (!o.steps.empty()) stepsSession = api_local::createSession();
    const kernel::Kernel* stepsKernel = stepsSession ? &api::ThemeHost(*stepsSession).kernel() : nullptr;
    for (const auto& id : bodies) {
        const auto t = std::chrono::steady_clock::now();
        Json entry = {{"element", id}};
        const int bodyFaces = facesOf(s, id, api::StateRef::final());
        if (bodyFaces >= 0) entry["faces"] = bodyFaces;
        Json steps = Json::array();
        if (stepsKernel) {
            Json element;
            for (const auto& e : opened.at("elements"))
                if (e.value("id", "") == id) element = e;
            const auto solids = partSolids(*stepsKernel, element, o.healTolerance);
            const fs::path bodyDir = fs::u8path(o.steps) / (bodies.size() > 1 ? fs::u8path(id) : fs::path());
            for (size_t i = 0; i < solids.size(); ++i)
                steps.push_back(planSteps(*stepsKernel, solids[i], solids.size() > 1 ? bodyDir / ("part" + std::to_string(i + 1)) : bodyDir, &cancel));
        }
        api::ReconstructOptions ro{.roundTolerance = o.roundTolerance, .healTolerance = o.healTolerance};
        ro.bodySeconds = bodySeconds(o);
        auto prepared = api_reconstruct::of(s).prepareReconstruct(id, ro, &cancel);
        if (!prepared) {
            entry["level"] = "none";
            entry["error"] = prepared.error().code;
            entry["seconds"] = secondsSince(t);
            log["bodies"].push_back(entry);
            if (dog.expired()) return finish("timeout", "time limit");
            continue;
        }
        auto rep = api_reconstruct::of(s).applyReconstruct(std::move(*prepared));
        if (!rep) return finish("error", rep.error().code);
        const Json document = Json::parse(core.documentText());
        entry["level"] = rep->level;
        entry["seconds"] = secondsSince(t);
        entry["instances"] = rep->instances;
        entry["parts"] = Json::array();
        std::vector<api::ReconstructReport> parts = rep->parts;
        if (parts.empty()) parts.push_back(*rep);
        int baseSum = 0;
        bool counted = bodyFaces >= 0;
        for (size_t i = 0; i < parts.size(); ++i) {
            Json pj = reportJson(parts[i], document);
            addFaceCounts(s, parts[i], pj);
            if (pj.contains("baseFaces")) baseSum += pj["baseFaces"].get<int>() * parts[i].instances;
            else counted = false;
            if (i < steps.size()) pj["steps"] = steps[i];
            entry["parts"].push_back(pj);
        }
        if (counted) entry["baseFaces"] = baseSum;
        log["bodies"].push_back(entry);
    }
    dog.stop();
    if (!o.out.empty())
        if (auto st = core.saveDocument(o.out); !st) return finish("error", st.error().code);
    return finish("ok", "");
}

std::string summary(const Json& log) {
    std::ostringstream os;
    os << log.value("file", "") << ": " << log.value("status", "") << " " << log.value("error", "") << "\n";
    for (const auto& b : log.value("bodies", Json::array())) {
        os << "  " << b.value("element", "") << " " << b.value("level", "");
        for (const auto& p : b.value("parts", Json::array())) {
            os << " [";
            for (const auto& f : p.value("features", Json::array())) os << f.get<std::string>() << " ";
            os << "]";
        }
        os << "\n";
        for (const auto& p : b.value("parts", Json::array()))
            for (const auto& n : p.value("notes", Json::array()))
                os << "    " << n.value("kind", "") << ": " << n.value("detail", "") << "\n";
    }
    return os.str();
}

}
