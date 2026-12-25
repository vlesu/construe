// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_assembly/motion.h"

#include "api/element_record.h"
#include "api/errors.h"
#include "api/theme_host.h"
#include "api_assembly/assembly.h"
#include "api_assembly/assembly_session.h"
#include "doc/document_io.h"
#include "doc/naming.h"
#include "base_util/strings.h"
#include "regen/part_queries.h"
#include "solutions/solutions.h"

#include <Eigen/Geometry>

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <set>

namespace construe::api_assembly {

using namespace construe::api;

namespace {

const char* const MOTION_THEME = "api_assembly.motion";

struct MotionCache : ThemeData {
    std::map<std::string, std::pair<uint64_t, std::shared_ptr<const regen::MotionResult>>> byStudy;
};

MotionCache& cacheOf(Session& s) {
    return static_cast<MotionCache&>(ThemeHost(s).themeData(MOTION_THEME, [] { return std::make_unique<MotionCache>(); }));
}

const doc::MotionStudy* studyOf(const doc::Element& el, const std::string& id) {
    for (const auto& m : el.motions())
        if (m.id() == id) return &m;
    return nullptr;
}

regen::CollisionSettings settingsOf(const doc::Element& el, const std::string& study) {
    if (const auto* m = study.empty() ? nullptr : studyOf(el, study)) return regen::motionCollisionSettings(*m);
    return {};
}

Placement placementOf(const regen::Motion3& m) {
    const Eigen::Quaterniond q(m.R);
    return {{m.t.x(), m.t.y(), m.t.z()}, {q.w(), q.x(), q.y(), q.z()}};
}

}

MotionApi::MotionApi(Session& s) : s_(s) {}

Result<std::string> MotionApi::addMotion(const Json& def, const std::optional<std::string>& name) {
    AssemblySession self(s_);
    if (auto st = self.checkNoDrag(); !st) return st.error();
    if (auto st = self.requireAssembly(); !st) return st.error();
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    if (def.contains("id") || def.contains("name")) return invalidDefinition("id and name not allowed");
    std::string n;
    if (name) {
        n = trim(*name);
        if (n.empty()) return Error("API_INVALID_NAME").with("name", *name);
    }
    doc::Document probe = self.doc();
    const std::string id = doc::allocate(probe, doc::IdKind::Motion);
    if (n.empty()) {
        std::set<std::string> taken;
        for (const auto& m : probe.active().motions()) taken.insert(m.name());
        n = doc::firstFreeName(doc::nameBase("motionStudy"), taken);
    }
    Json rec = Json{{"id", id}, {"name", n}};
    for (auto it = def.begin(); it != def.end(); ++it) rec[it.key()] = it.value();
    std::string prefix;
    auto r = applyElementRecord(probe, "motions", rec, true, &prefix);
    if (!r) return recordError(r.error(), prefix, RecordErrors::All);
    if (auto st = self.commit(std::move(*r), "undo.addMotion", {}, id); !st) return st.error();
    return id;
}

Status MotionApi::updateMotion(const std::string& id, const Json& def) {
    AssemblySession self(s_);
    if (auto st = self.checkNoDrag(); !st) return st;
    if (auto st = self.requireAssembly(); !st) return st.error();
    const doc::MotionStudy* m = studyOf(self.doc().active(), id);
    if (!m) return notFound(id);
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    if (def.contains("id") || def.contains("name")) return invalidDefinition("id and name not allowed");
    Json rec = doc::motionStudyToJsonValue(*m);
    mergePatch(rec, def);
    std::string prefix;
    auto r = applyElementRecord(self.doc(), "motions", rec, true, &prefix);
    if (!r) return recordError(r.error(), prefix, RecordErrors::All);
    return self.commit(std::move(*r), "undo.updateMotion", {}, id);
}

Status MotionApi::renameMotion(const std::string& id, const std::string& name) {
    AssemblySession self(s_);
    if (auto st = self.checkNoDrag(); !st) return st;
    if (auto st = self.requireAssembly(); !st) return st.error();
    if (!studyOf(self.doc().active(), id)) return notFound(id);
    if (trim(name).empty()) return Error("API_INVALID_NAME").with("name", name);
    doc::Document nd = self.doc();
    for (auto& m : nd.active().motions())
        if (m.id() == id) m.name() = trim(name);
    return self.commit(std::move(nd), "undo.renameMotion", {}, id);
}

Status MotionApi::deleteMotion(const std::string& id) {
    AssemblySession self(s_);
    if (auto st = self.checkNoDrag(); !st) return st;
    if (auto st = self.requireAssembly(); !st) return st.error();
    if (!studyOf(self.doc().active(), id)) return notFound(id);
    doc::Document nd = self.doc();
    auto& ms = nd.active().motions();
    ms.erase(std::remove_if(ms.begin(), ms.end(), [&](const doc::MotionStudy& m) { return m.id() == id; }), ms.end());
    cacheOf(s_).byStudy.erase(id);
    return self.commit(std::move(nd), "undo.deleteMotion", {}, id);
}

Result<std::shared_ptr<const regen::MotionResult>> MotionApi::solveMotion(const std::string& id, bool continueAfterCollision,
                                                                         const std::function<void(double)>& progress,
                                                                         const std::function<bool()>& cancelled) {
    AssemblySession self(s_);
    if (auto st = self.requireAssembly(); !st) return st.error();
    const doc::MotionStudy* m = studyOf(self.doc().active(), id);
    if (!m) return notFound(id);
    self.runner_.waitIdle(solutions::SOL_SYNC_WAIT_MS);
    const auto a = self.assembly();
    if (!a) return Error("API_STATE_UNAVAILABLE");
    const auto vars = regen::documentVariables(self.doc(), &self.links_, self.selfPath());
    regen::MotionOptions o;
    o.continueAfterCollision = continueAfterCollision;
    o.progress = progress;
    o.cancelled = cancelled;
    auto res = std::make_shared<regen::MotionResult>(regen::solveMotion(self.k_, self.doc().active(), vars, self.units(), *a, *m, o));
    if (res->cancelled) return Error("API_CANCELLED");
    cacheOf(s_).byStudy[id] = {self.document().revision, res};
    return std::shared_ptr<const regen::MotionResult>(res);
}

std::shared_ptr<const regen::MotionResult> MotionApi::motionFrames(const std::string& id) const {
    AssemblySession self(s_);
    auto& c = cacheOf(s_).byStudy;
    const auto it = c.find(id);
    if (it == c.end() || it->second.first != self.document().revision) return nullptr;
    return it->second.second;
}

Status MotionApi::applyMotionFrame(const std::string& id, int k) {
    AssemblySession self(s_);
    if (auto st = self.requireAssembly(); !st) return st.error();
    if (!studyOf(self.doc().active(), id)) return notFound(id);
    const auto fr = motionFrames(id);
    if (!fr) return Error("API_STATE_UNAVAILABLE");
    if (k < 0 || k >= int(fr->frames.size())) return notFound(std::to_string(k));
    std::map<std::string, Placement> pos;
    const auto a = self.assembly();
    for (const auto& [path, w] : fr->frames[size_t(k)].placements) {
        if (path.find('/') != std::string::npos) continue;
        if (const auto* e = a ? a->find(path) : nullptr; e && !e->fixed) pos[path] = placementOf(w);
    }
    return AssemblyApi(s_).moveInstances(pos);
}

Result<regen::DrivePreview> MotionApi::previewDrive(const std::string& mate, const std::string& coordinate, double value, const std::string& study) const {
    AssemblySession self(s_);
    if (auto st = self.requireAssembly(); !st) return st.error();
    const auto a = self.assembly();
    if (!a) return Error("API_STATE_UNAVAILABLE");
    if (!a->mate(mate)) return notFound(mate);
    regen::AssemblyState st = *a;
    const auto vars = regen::documentVariables(self.doc(), &self.links_, self.selfPath());
    return regen::previewDrive(self.k_, self.doc().active(), vars, self.units(), st, mate, coordinate, value, settingsOf(self.doc().active(), study));
}

Result<regen::ExtremeResult> MotionApi::checkExtremePositions(const std::string& study) const {
    AssemblySession self(s_);
    if (auto st = self.requireAssembly(); !st) return st.error();
    const auto a = self.assembly();
    if (!a) return Error("API_STATE_UNAVAILABLE");
    const auto vars = regen::documentVariables(self.doc(), &self.links_, self.selfPath());
    return regen::checkExtremePositions(self.k_, self.doc().active(), vars, self.units(), *a, settingsOf(self.doc().active(), study));
}

Result<std::vector<regen::TracePoint>> MotionApi::motionTrace(const std::string& id, const std::string& point, const std::string& relative) const {
    AssemblySession self(s_);
    if (auto st = self.requireAssembly(); !st) return st.error();
    if (!studyOf(self.doc().active(), id)) return notFound(id);
    const auto fr = motionFrames(id);
    const auto a = self.assembly();
    if (!fr || !a) return Error("API_STATE_UNAVAILABLE");
    return regen::motionTrace(self.k_, *a, *fr, point, relative);
}

Result<std::string> MotionApi::traceToSketch(const std::string& id, const std::string& point, const std::string& relative) {
    auto tr = motionTrace(id, point, relative);
    if (!tr) return tr.error();
    if (tr->size() < 2) return invalidDefinition("trace", "/point");
    AssemblySession self(s_);
    if (auto st = self.checkNoDrag(); !st) return st.error();
    std::optional<std::pair<std::string, int>> plane;
    for (const auto& [datum, ax] : {std::pair<const char*, int>{"plane:front", 2}, {"plane:top", 1}, {"plane:right", 0}}) {
        bool in = true;
        for (const auto& p : *tr) in = in && std::abs(p.p[ax]) <= regen::TRACE_PLANE_TOL;
        if (in) {
            plane = {datum, ax};
            break;
        }
    }
    doc::Document nd = self.doc();
    const std::string fid = doc::allocate(nd, doc::IdKind::Feature);
    std::set<std::string> taken;
    for (const auto& f : nd.active().features()) taken.insert(f->name());
    Json ents = Json::array();
    Json poles = Json::array();
    for (size_t i = 0; i < tr->size(); ++i) {
        const std::string pid = doc::allocate(nd, doc::IdKind::Entity);
        const Vec3& p = (*tr)[i].p;
        if (plane) {
            double u = p.x(), v = p.y();
            if (plane->second == 1) u = p.x(), v = -p.z();
            if (plane->second == 0) u = -p.z(), v = p.y();
            ents.push_back({{"id", pid}, {"type", "point"}, {"x", u}, {"y", v}});
        } else {
            ents.push_back({{"id", pid}, {"type", "point"}, {"x", p.x()}, {"y", p.y()}, {"z", p.z()}});
        }
        poles.push_back(pid);
    }
    if (plane) {
        const int n = int(poles.size()), deg = std::min(3, n - 1);
        Json knots = Json::array(), mults = Json::array();
        for (int k = 0; k <= n - deg; ++k) {
            knots.push_back(double(k));
            mults.push_back(k == 0 || k == n - deg ? deg + 1 : 1);
        }
        ents.push_back({{"id", doc::allocate(nd, doc::IdKind::Entity)}, {"type", "bspline"}, {"poles", poles}, {"degree", deg}, {"knots", knots}, {"mults", mults}});
    } else {
        ents.push_back({{"id", doc::allocate(nd, doc::IdKind::Entity)}, {"type", "spline"}, {"poles", poles}});
    }
    Json f;
    if (plane) {
        f = {{"id", fid}, {"type", "sketch"}, {"name", doc::firstFreeName(doc::nameBase("feature.sketch"), taken)}, {"suppressed", false},
             {"plane", {{"datum", plane->first}}}, {"entities", ents}, {"constraints", Json::array()}};
    } else {
        f = {{"id", fid}, {"type", "sketch3d"}, {"name", doc::firstFreeName(doc::nameBase("feature.sketch3d"), taken)}, {"suppressed", false},
             {"entities", ents}, {"constraints", Json::array()}};
    }
    std::string prefix;
    auto r = applyElementRecord(nd, "features", f, false, &prefix);
    if (!r) return recordError(r.error(), prefix, RecordErrors::All);
    if (auto st = self.commit(std::move(*r), "undo.traceToSketch", {}, fid); !st) return st.error();
    return fid;
}

}
