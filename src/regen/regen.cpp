// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/regen.h"
#include "doc/document_io.h"
#include "regen/constants.h"
#include "regen/assembly_hook.h"
#include "regen/sketch_free_curve.h"
#include "sketch/sketch3d.h"
#include "regen/section_cut.h"
#include "regen/eval_common.h"
#include "regen/resolve_axis.h"
#include "regen/flat_pattern.h"
#include "kernel/kernel_build.h"
#include "kernel/surface_axis.h"
#include "regen/hole_tables.h"

#include "base_geom/tolerance.h"

#include "base_util/files.h"
#include "base_ids/hash.h"
#include "base_ids/ids.h"
#include "base_util/number_format.h"
#include "base_geom/spline.h"
#include "base_geom/geom2.h"
#include "base_util/thread.h"
#include "kernel/kernel_fwd.h"

#include <algorithm>
#include <atomic>
#include <exception>
#include <cstdint>
#include <cstdio>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <limits>
#include <set>
#include <thread>

namespace construe::regen {

RegenSummary summaryOf(const PartResult& r) { return {r.revision, r.featureStatus}; }

const char* featureStatusName(FeatureStatus s) {
    switch (s) {
        case FeatureStatus::Ok: return "ok";
        case FeatureStatus::Warning: return "warning";
        case FeatureStatus::Error: return "error";
        case FeatureStatus::Suppressed: return "suppressed";
        case FeatureStatus::RolledBack: return "rolledBack";
    }
    return "?";
}

namespace {

std::vector<long long> creationKey(const std::string& id) {
    std::vector<long long> key;
    size_t i = 6;
    size_t j = i;
    while (j < id.size() && std::isdigit(static_cast<unsigned char>(id[j]))) ++j;
    key.push_back(std::stoll(id.substr(i, j - i)));
    i = j;
    if (i < id.size() && id[i] == '.' && i + 1 < id.size() && id[i + 1] != 's') {
        j = i + 1;
        while (j < id.size() && std::isdigit(static_cast<unsigned char>(id[j]))) ++j;
        key.push_back(std::stoll(id.substr(i + 1, j - i - 1)));
        i = j;
    } else {
        key.push_back(0);
    }
    while (i + 2 < id.size() && id[i] == '.' && id[i + 1] == 's') {
        j = i + 2;
        while (j < id.size() && std::isdigit(static_cast<unsigned char>(id[j]))) ++j;
        key.push_back(std::stoll(id.substr(i + 2, j - i - 2)));
        i = j;
    }
    return key;
}

}

bool bodyIdLess(const std::string& a, const std::string& b) { return creationKey(a) < creationKey(b); }

std::optional<Plane> planeFromFrame(const std::array<double, 9>& f) {
    Plane p;
    p.origin = Point3(f[0], f[1], f[2]);
    Vec3 x(f[3], f[4], f[5]), y(f[6], f[7], f[8]);
    if (x.norm() < LINEAR_TOL) return std::nullopt;
    x.normalize();
    y -= y.dot(x) * x;
    if (y.norm() < LINEAR_TOL) return std::nullopt;
    y.normalize();
    p.x = x, p.y = y, p.normal = x.cross(y);
    return p;
}

kernel::Profile toKernelProfile(const sketch::Region& r, const Plane& frame) {
    kernel::Profile p;
    p.plane = frame;
    const bool reflected = frame.x.cross(frame.y).dot(frame.normal) < 0;
    if (reflected) p.plane.y = -frame.y;
    auto W = [&](const Point2& q) { return frame.toWorld(q); };
    auto loop = [&](const sketch::Loop& l) {
        kernel::Loop3 out;
        for (const auto& s : l.segments) {
            kernel::Segment3 g;
            g.id = s.id;
            g.reversed = s.reversed;
            switch (s.kind) {
                case sketch::Segment::Kind::Line:
                    g.kind = kernel::Segment3::Kind::Line;
                    g.p1 = W(s.p1);
                    g.p2 = W(s.p2);
                    break;
                case sketch::Segment::Kind::Arc:
                    g.kind = kernel::Segment3::Kind::Arc;
                    g.center = W(s.center);
                    g.start = W(s.start);
                    g.end = W(s.end);
                    g.radius = (s.start - s.center).norm();
                    if (reflected) std::swap(g.start, g.end), g.reversed = !g.reversed;
                    break;
                case sketch::Segment::Kind::Circle:
                    g.kind = kernel::Segment3::Kind::Circle;
                    g.center = W(s.center);
                    g.radius = s.radius;
                    break;
                case sketch::Segment::Kind::Ellipse:
                    g.kind = kernel::Segment3::Kind::Ellipse;
                    g.center = W(s.center);
                    g.radius = s.radius;
                    g.minorRadius = s.minorRadius;
                    g.xDir = (std::cos(s.angle) * frame.x + std::sin(s.angle) * frame.y).normalized();
                    break;
                case sketch::Segment::Kind::Spline:
                    g.kind = kernel::Segment3::Kind::Spline;
                    for (const auto& q : s.curve.poles) g.poles.push_back(W(q));
                    g.weights = s.curve.weights;
                    g.knots = s.curve.knots;
                    g.mults = s.curve.mults;
                    g.degree = s.curve.degree;
                    break;
                case sketch::Segment::Kind::EllipseArc:
                    g.kind = kernel::Segment3::Kind::EllipseArc;
                    g.center = W(s.center);
                    g.radius = s.radius;
                    g.minorRadius = s.minorRadius;
                    g.xDir = (std::cos(s.angle) * frame.x + std::sin(s.angle) * frame.y).normalized();
                    g.start = W(s.start);
                    g.end = W(s.end);
                    if (reflected) std::swap(g.start, g.end), g.reversed = !g.reversed;
                    break;
            }
            out.segments.push_back(g);
        }
        return out;
    };
    p.outer = loop(r.outer);
    for (const auto& h : r.holes) p.holes.push_back(loop(h));
    return p;
}

expr::DocumentUnits documentUnits(const doc::Document& d) {
    return {expr::parseLengthUnit(d.lengthUnit()).value_or(expr::LengthUnit::mm),
            expr::parseAngleUnit(d.angleUnit()).value_or(expr::AngleUnit::deg)};
}

RegenEngine::RegenEngine(const kernel::Kernel& k) : k_(k) {}

uint64_t RegenEngine::initialKey() { return hash64("construe-initial"); }

namespace {

std::vector<std::string> featureExpressions(const doc::Feature& f) {
    std::vector<std::string> out;
    for (const auto& e : doc::expressionFields(f))
        if (e.driving) out.push_back(e.text);
    return out;
}

std::string hex16(uint64_t v) {
    static const char* d = "0123456789abcdef";
    std::string s(16, '0');
    for (int i = 15; i >= 0; --i) {
        s[i] = d[v & 0xF];
        v >>= 4;
    }
    return s;
}

}

std::string featureRecord(const doc::Feature& f) {
    const auto* sd = f.sketchData();
    if (f.tolerances() || (sd && sd->underlay)) {
        doc::Feature plain = f;
        plain.tolerances().reset();
        if (auto* ps = plain.sketchData()) ps->underlay.reset();
        return doc::serializeFeature(plain);
    }
    return doc::serializeFeature(f);
}

void addProjection(KeyBytes& kb, const sketch::Projection& p) {
    kb.add(static_cast<long long>(p.kind));
    for (double v : {p.px, p.py, p.x1, p.y1, p.x2, p.y2, p.cx, p.cy, p.r, p.sx, p.sy, p.ex, p.ey, p.rx, p.ry, p.angle}) kb.add(v);
    kb.add(static_cast<long long>(p.spline.degree)).add(static_cast<long long>(p.spline.periodic));
    for (const auto& q : p.spline.poles) kb.add(q.x()).add(q.y());
    kb.add(std::string_view("w"));
    for (double w : p.spline.weights) kb.add(w);
    kb.add(std::string_view("k"));
    for (double u : p.spline.knots) kb.add(u);
    for (int m : p.spline.mults) kb.add(static_cast<long long>(m));
}

void addProfile(KeyBytes& kb, const kernel::Profile& p) {
    auto pt = [&](const Point3& q) { kb.add(q.x()).add(q.y()).add(q.z()); };
    pt(p.plane.origin), pt(p.plane.x), pt(p.plane.y), pt(p.plane.normal);
    auto loop = [&](const kernel::Loop3& l) {
        kb.add(std::string_view("loop")).add(static_cast<long long>(l.segments.size()));
        for (const auto& g : l.segments) {
            kb.add(std::string_view(g.id)).add(static_cast<long long>(g.kind));
            pt(g.p1), pt(g.p2), pt(g.center), pt(g.xDir), pt(g.start), pt(g.end);
            kb.add(g.radius).add(g.minorRadius).add(static_cast<long long>(g.degree)).add(static_cast<long long>(g.reversed));
            for (const auto& q : g.poles) pt(q);
            kb.add(std::string_view("w"));
            for (double w : g.weights) kb.add(w);
            kb.add(std::string_view("k"));
            for (double u : g.knots) kb.add(u);
            for (int m : g.mults) kb.add(static_cast<long long>(m));
        }
    };
    loop(p.outer);
    for (const auto& h : p.holes) loop(h);
    if (p.start) pt(*p.start);
}

uint64_t RegenEngine::evaluatorKey(const doc::Document& d, const doc::Feature& f, uint64_t inputKey,
                                   const expr::VariableTable& vars) {
    std::string bytes = std::to_string(REGEN_ALGO_VERSION);
    bytes += '\x1F';
    bytes += featureRecord(f);
    bytes += '\x1F';
    bytes += hex16(inputKey);
    bytes += '\x1F';
    bytes += d.lengthUnit() + "/" + d.angleUnit();
    std::set<std::string> names;
    for (const auto& text : featureExpressions(f)) {
        auto ast = expr::parse(text);
        if (!ast) continue;
        for (const auto& n : expr::references(*ast)) names.insert(n);
    }
    for (const auto& n : names) {
        bytes += '\x1F';
        bytes += n + "=";
        const expr::VariableEntry* e = vars.find(n);
        if (!e) bytes += "U";
        else if (e->isFunction()) bytes += "F:" + e->text;
        else if (!e->value.ok()) bytes += "E:" + e->value.error().code;
        else
            bytes += canonicalNumber(e->value->value) + expr::dimDigest(e->value->dim);
    }
    return hash64(bytes);
}

EvalPtr RegenEngine::cacheGet(uint64_t key) {
    auto it = index_.find(key);
    if (it == index_.end()) {
        if (!parent_) return nullptr;
        auto pt = parent_->index_.find(key);
        if (pt == parent_->index_.end()) return nullptr;
        EvalPtr r = pt->second->second;
        cachePut(key, r);
        return r;
    }
    lru_.splice(lru_.begin(), lru_, it->second);
    if (recording_ || parent_) record(key, it->second->second);
    return it->second->second;
}

void RegenEngine::record(uint64_t key, const EvalPtr& r) {
    if (capture_) capture_->emplace_back(key, r);
    if (auto it = recordedIndex_.find(key); it != recordedIndex_.end()) {
        recorded_[it->second].second = r;
        return;
    }
    recordedIndex_[key] = recorded_.size();
    recorded_.emplace_back(key, r);
}

void RegenEngine::startRecording() {
    recording_ = true;
    recorded_.clear();
    recordedIndex_.clear();
}

std::vector<std::pair<uint64_t, EvalPtr>> RegenEngine::stopRecording() {
    recording_ = false;
    recordedIndex_.clear();
    return std::exchange(recorded_, {});
}

void RegenEngine::preload(const std::vector<std::pair<uint64_t, EvalPtr>>& entries) {
    const bool was = recording_;
    recording_ = false;
    for (const auto& [k, r] : entries) cachePut(k, r);
    recording_ = was;
}

void RegenEngine::cachePut(uint64_t key, EvalPtr r) {
    if (recording_ || parent_) record(key, r);
    if (auto it = index_.find(key); it != index_.end()) {
        it->second->second = std::move(r);
        lru_.splice(lru_.begin(), lru_, it->second);
        return;
    }
    lru_.emplace_front(key, std::move(r));
    index_[key] = lru_.begin();
    while (lru_.size() > CACHE_MAX_ENTRIES) {
        index_.erase(lru_.back().first);
        lru_.pop_back();
    }
}

namespace {
std::atomic<int> g_regenThreads{0};
}

int defaultRegenThreads() {
    const unsigned hw = std::thread::hardware_concurrency();
    return std::clamp(hw == 0 ? 1 : int(hw), 1, REGEN_THREADS_MAX);
}

void setRegenThreads(int n) { g_regenThreads.store(n <= 0 ? 0 : std::clamp(n, 1, REGEN_THREADS_MAX)); }

int regenThreads() {
    const int n = g_regenThreads.load();
    return n == 0 ? defaultRegenThreads() : n;
}

bool RegenEngine::regeneratePartJobs(std::vector<PartJob>& jobs, uint64_t revision, const Cancel* cancel, const LinkMap* links) {
    std::vector<std::vector<size_t>> groups;
    std::map<std::string, size_t> groupOf;
    for (size_t i = 0; i < jobs.size(); ++i) {
        auto [it, fresh] = groupOf.emplace(jobs[i].element, groups.size());
        if (fresh) groups.emplace_back();
        groups[it->second].push_back(i);
    }
    const size_t threads = parent_ ? 1 : std::min(groups.size(), size_t(regenThreads()));
    if (threads <= 1) {
        for (auto& j : jobs) {
            auto pr = regenerate(j.pd, revision, cancel, false, links, j.file, &j.vars);
            if (!pr) return false;
            j.final = pr->final;
            j.finalKey = pr->finalKey;
        }
        return true;
    }
    ++parallelPasses_;
    parallelThreadsMax_ = std::max(parallelThreadsMax_, int(threads));
    struct Worker {
        std::unique_ptr<RegenEngine> r;
        std::exception_ptr error;
        bool cancelled = false;
    };
    std::vector<Worker> workers(groups.size());
    std::atomic<size_t> next{0};
    auto work = [&] {
        for (size_t g = next++; g < groups.size(); g = next++) {
            Worker& w = workers[g];
            try {
                w.r = std::make_unique<RegenEngine>(k_);
                w.r->parent_ = this;
                w.r->contextBuilding_ = contextBuilding_;
                w.r->contextSolving_ = contextSolving_;
                for (size_t i : groups[g]) {
                    auto pr = w.r->regenerate(jobs[i].pd, revision, cancel, false, links, jobs[i].file, &jobs[i].vars);
                    if (!pr) {
                        w.cancelled = true;
                        break;
                    }
                    jobs[i].final = pr->final;
                    jobs[i].finalKey = pr->finalKey;
                }
            } catch (...) {
                w.error = std::current_exception();
            }
        }
    };
    {
        std::vector<WorkerThread> pool;
        for (size_t t = 1; t < threads; ++t) pool.emplace_back(work);
        work();
        for (auto& t : pool) t.join();
    }
    bool anyCancelled = false;
    for (auto& w : workers) {
        if (w.r) {
            evaluations_ += w.r->evaluations_;
            for (auto& [k, r] : w.r->recorded_) cachePut(k, r);
        }
        if (w.error) std::rethrow_exception(w.error);
        anyCancelled = anyCancelled || w.cancelled;
    }
    return !anyCancelled;
}

std::string parentDir(const std::string& path) {
    if (path.empty()) return {};
    return u8str(u8path(path).parent_path());
}

std::string libraryLinkKey(const std::string& ownerFile, const std::string& ref) {
    return ownerFile.empty() ? ref : ref + doc::LIBRARY_KEY_OWNER_SEPARATOR + ownerFile;
}

std::string linkKey(const LinkMap* links, const std::string& ownerFile, const std::string& ref) {
    if (!doc::isLibraryRef(ref)) return linkPath(parentDir(ownerFile), ref);
    if (links && !ownerFile.empty())
        if (std::string own = libraryLinkKey(ownerFile, ref); links->count(own)) return own;
    return ref;
}

std::string linkPath(const std::string& dir, const std::string& ref) {
    if (doc::isLibraryRef(ref)) return ref;
    std::filesystem::path p = u8path(ref);
    if (p.is_relative() && !dir.empty()) p = u8path(dir) / p;
    return u8str(p.lexically_normal());
}

Motion3 motionOf(const std::array<double, 3>& p, const std::array<double, 4>& q0) {
    const double n = std::sqrt(q0[0] * q0[0] + q0[1] * q0[1] + q0[2] * q0[2] + q0[3] * q0[3]);
    const Eigen::Quaterniond q = n > 0 ? Eigen::Quaterniond(q0[0] / n, q0[1] / n, q0[2] / n, q0[3] / n) : Eigen::Quaterniond::Identity();
    Motion3 m;
    m.R = q.toRotationMatrix();
    m.t = Vec3(p[0], p[1], p[2]);
    return m;
}

void appendInstanceState(const kernel::Kernel& k, PartState& v, const std::string& path, const PartState& part, const Motion3& M,
                         const std::map<std::string, kernel::Shape>* reuse) {
    const kernel::Motion km = toKernel(M);
    const bool identity = M.R == Eigen::Matrix3d::Identity() && M.t == Vec3::Zero();
    const int body0 = int(v.bodies.size());
    const int face0 = int(v.names.faces.size()), edge0 = int(v.names.edges.size()), vertex0 = int(v.names.vertices.size());
    for (const auto& b : part.bodies) {
        Body nb = b;
        nb.id = path + "/" + b.id;
        const kernel::Shape* pre = nullptr;
        if (reuse)
            if (auto it = reuse->find(nb.id); it != reuse->end()) pre = &it->second;
        if (pre) nb.shape = *pre;
        else if (identity) nb.shape = b.shape;
        else if (auto t = kernel::build(k).transform(b.shape, km)) nb.shape = t->shape;
        v.bodies.push_back(nb);
    }
    for (auto f : part.names.faces) {
        f.body += body0, f.full = path + "/" + f.full, f.key = M.apply(f.key);
        v.names.byName[f.full] = {naming::EntityKind::Face, int(v.names.faces.size())};
        v.names.faces.push_back(std::move(f));
    }
    for (auto ed : part.names.edges) {
        ed.body += body0, ed.f1 += face0, ed.f2 += face0, ed.full = path + "/" + ed.full, ed.key = M.apply(ed.key);
        v.names.byName[ed.full] = {naming::EntityKind::Edge, int(v.names.edges.size())};
        v.names.edges.push_back(std::move(ed));
    }
    for (auto vx : part.names.vertices) {
        vx.body += body0, vx.full = path + "/" + vx.full, vx.key = M.apply(vx.key);
        for (auto& fi : vx.faces) fi += face0;
        v.names.byName[vx.full] = {naming::EntityKind::Vertex, int(v.names.vertices.size())};
        v.names.vertices.push_back(std::move(vx));
    }
    v.names.subs[path] = {std::make_shared<const naming::NameTable>(part.names), face0, edge0, vertex0};
}

namespace {
void contextNamesIn(const Json& j, std::vector<std::string>& out) {
    if (j.is_array()) {
        for (const auto& x : j) contextNamesIn(x, out);
    } else if (j.is_object()) {
        for (auto it = j.begin(); it != j.end(); ++it) {
            if (it->is_string() && (it.key() == "face" || it.key() == "edge" || it.key() == "vertex") &&
                naming::hasPath(it->get<std::string>())) {
                out.push_back(it->get<std::string>());
            } else if (it.key() == "edges" && it->is_array()) {
                for (const auto& e : *it)
                    if (e.is_string() && naming::hasPath(e.get<std::string>())) out.push_back(e.get<std::string>());
            } else {
                contextNamesIn(*it, out);
            }
        }
    }
}
}

void detail_contextNames(const Json& j, std::vector<std::string>& out) { contextNamesIn(j, out); }

namespace detail {
const PartState& refStateOf(const PartState& in, const Json& r) {
    if (!in.context) return in;
    std::vector<std::string> names;
    contextNamesIn(r, names);
    return names.empty() ? in : *in.context;
}
}

std::vector<std::string> contextRefs(const doc::Element& el) {
    std::vector<std::string> out;
    for (const auto& f : el.features())
        if (const auto* g = f->refGeom(); g && (f->type() == doc::FeatureType::Plane || f->type() == doc::FeatureType::Axis ||
                                                f->type() == doc::FeatureType::Point)) {
            contextNamesIn(g->def(), out);
        } else if (const auto* s = f->sketchData()) {
            if (naming::hasPath(s->plane.face)) out.push_back(s->plane.face);
            for (const auto& e : s->entities) {
                if (e.type != sketch::EntityType::Projected) continue;
                const std::string src = sketch::projectionSourceRef(e.source);
                if (naming::hasPath(src)) out.push_back(src);
            }
        } else {
            contextNamesIn(doc::featureToJsonValue(*f), out);
        }
    return out;
}

std::vector<std::string> usedContextPaths(const doc::Element& el) {
    std::set<std::string, IdLess> paths;
    for (const auto& r : contextRefs(el)) {
        const std::string p = naming::splitPath(r).path;
        paths.insert(topInstanceOf(p));
    }
    return {paths.begin(), paths.end()};
}

namespace detail {
uint64_t instanceKey(uint64_t h, const std::string& path, uint64_t stateKey, const Motion3& M) {
    h = construe::hashCombine(h, std::string_view(path));
    h = construe::hashCombine(h, stateKey);
    for (int i = 0; i < 9; ++i) h = construe::hashCombine(h, double(M.R(i / 3, i % 3)));
    for (int i = 0; i < 3; ++i) h = construe::hashCombine(h, double(M.t[i]));
    return h;
}

const doc::Instance* contextInstance(const doc::Document& d, const doc::Element& el, const std::string& path) {
    if (!el.context() || el.context()->detached()) return nullptr;
    const int ai = d.elementIndex(el.context()->assembly());
    if (ai < 0 || !d.elements()[size_t(ai)].isAssembly()) return nullptr;
    for (const auto& in : d.elements()[size_t(ai)].instances())
        if (in.id() == path) return &in;
    return nullptr;
}
}

namespace {
bool dependsRec(const doc::Document& d, const std::string& from, const std::string& target, std::set<std::string>& seen) {
    if (!seen.insert(from).second) return false;
    const int fi = d.elementIndex(from);
    if (fi < 0) return false;
    const doc::Element& el = d.elements()[size_t(fi)];
    if (el.isAssembly()) {
        for (const auto& in : el.instances()) {
            if (in.suppressed() || !in.refFile().empty()) continue;
            if (in.refElement() == target || dependsRec(d, in.refElement(), target, seen)) return true;
        }
        return false;
    }
    if (!el.context() || el.context()->frozen()) return false;
    for (const auto& p : usedContextPaths(el)) {
        const doc::Instance* in = detail::contextInstance(d, el, p);
        if (!in || !in->refFile().empty()) continue;
        if (in->refElement() == target) return true;
        if (dependsRec(d, in->refElement(), target, seen)) return true;
    }
    return false;
}
}

std::vector<std::string> visibleSketchIds(const doc::Element& el) {
    std::set<std::string> used;
    for (const auto& f : el.features()) {
        if (const auto* x = f->extrude()) used.insert(x->sketch());
        if (const auto* r = f->revolve()) used.insert(r->sketch());
        if (f->type() == doc::FeatureType::SheetWall) used.insert(f->pattern()->def().value("sketch", std::string()));
        if (f->type() == doc::FeatureType::Rib) used.insert(f->pattern()->def().value("sketch", std::string()));
        if (f->type() == doc::FeatureType::Sweep) {
            const auto& d = f->pattern()->def();
            used.insert(d.value("sketch", std::string()));
            if (d["path"].is_object() && d["path"].contains("sketch")) used.insert(d["path"]["sketch"].get<std::string>());
        }
        if (f->type() == doc::FeatureType::Loft)
            for (const auto& s : f->pattern()->def()["sections"]) used.insert(s["sketch"].get<std::string>());
        if (f->type() == doc::FeatureType::Frame)
            for (const auto& r : doc::frameFeatureRefs(f->pattern()->def())) used.insert(r.id);
    }
    std::vector<std::string> out;
    for (const auto& f : el.features())
        if ((f->sketchData() || f->type() == doc::FeatureType::Sketch3d) && !f->suppressed() && !used.count(f->id())) out.push_back(f->id());
    return out;
}

namespace detail {

DatumSketch datumSketch3dOf(const sketch3d::Solution& sol) {
    DatumSketch ds;
    for (const auto& [pid, q] : sol.points) ds.points[pid] = q;
    for (const auto& c : sol.curves) {
        if (c.type == sketch3d::EntityType::Line) {
            ds.lines[c.id] = {c.a, c.b};
        } else if (c.type == sketch3d::EntityType::Arc) {
            ds.circles[c.id] = {c.center, c.radius};
            ds.normals[c.id] = c.normal.normalized();
        } else if (c.type == sketch3d::EntityType::Spline) {
            if (auto fc = spaceFreeCurve(c.spline)) ds.curves[c.id] = SketchCurve3{std::move(fc->eval), Motion3{}, std::move(fc->polyline)};
        }
    }
    return ds;
}

DatumSketch datumSketchOf(const doc::Feature& f, const SketchEntry& se) {
    if (se.space) return datumSketch3dOf(*se.space);
    DatumSketch ds;
    if (!f.sketchData()) return ds;
    ds.frame = se.frame;
    const auto& P = se.result.state.points;
    for (const auto& [pid, q] : P) ds.points[pid] = se.frame.toWorld(q);
    for (const auto& e : f.sketchData()->entities) {
        if (e.type == sketch::EntityType::Line && P.count(e.p1) && P.count(e.p2))
            ds.lines[e.id] = {se.frame.toWorld(P.at(e.p1)), se.frame.toWorld(P.at(e.p2))};
        else if (e.type == sketch::EntityType::Circle && P.count(e.center)) {
            const auto rit = se.result.state.radii.find(e.id);
            ds.circles[e.id] = {se.frame.toWorld(P.at(e.center)), rit != se.result.state.radii.end() ? rit->second : e.r};
        } else if (e.type == sketch::EntityType::Arc && P.count(e.center) && P.count(e.start))
            ds.circles[e.id] = {se.frame.toWorld(P.at(e.center)), (P.at(e.start) - P.at(e.center)).norm()};
        else if (auto fc = sketchFreeCurve(e, se.result.state, se.frame, f.sketchData()))
            ds.curves[e.id] = SketchCurve3{std::move(fc->eval), Motion3{}, std::move(fc->polyline)};
    }
    return ds;
}

}

namespace {

Point2 ellipseAt(const Point2& c, const sketch::SolvedState::EllipseShape& sh, double t) {
    const double x = sh.rx * std::cos(t), y = sh.ry * std::sin(t), cs = std::cos(sh.angle), sn = std::sin(sh.angle);
    return c + Point2(x * cs - y * sn, x * sn + y * cs);
}
double ellipseParamOf(const Point2& c, const sketch::SolvedState::EllipseShape& sh, const Point2& p) {
    const double cs = std::cos(sh.angle), sn = std::sin(sh.angle);
    const Point2 w = p - c;
    return std::atan2((-w.x() * sn + w.y() * cs) / sh.ry, (w.x() * cs + w.y() * sn) / sh.rx);
}

std::vector<Point3> curvePolyline(const sketch::Entity& e, const SketchEntry& se) {
    const auto& st = se.result.state;
    const auto& P = st.points;
    std::vector<Point2> pl;
    if (sketch::isEllipseType(e.type) && P.count(e.center)) {
        const auto it = st.ellipses.find(e.id);
        const auto sh = it != st.ellipses.end() ? it->second : sketch::SolvedState::EllipseShape{e.rx, e.ry, e.angle};
        if (sh.rx <= 0 || sh.ry <= 0) return {};
        const Point2 c = P.at(e.center);
        double t0 = 0, sweep = TWO_PI;
        if (e.type == sketch::EntityType::EllipseArc) {
            if (!P.count(e.start) || !P.count(e.end)) return {};
            t0 = ellipseParamOf(c, sh, P.at(e.start));
            sweep = geom2::ccwSweepPositive(t0, ellipseParamOf(c, sh, P.at(e.end)));
        }
        const int steps = std::max(8, int(std::ceil(48 * sweep / TWO_PI)));
        for (int i = 0; i <= steps; ++i) pl.push_back(ellipseAt(c, sh, t0 + sweep * i / steps));
    } else if (sketch::isSplineType(e.type)) {
        for (const auto& q : e.poles)
            if (!P.count(q)) return {};
        const spline::Curve c = sketch::splineCurve(e, st);
        if (!spline::validate(c).empty() || c.poles.empty()) return {};
        Point2 lo = c.poles[0], hi = c.poles[0];
        for (const auto& q : c.poles) lo = lo.cwiseMin(q), hi = hi.cwiseMax(q);
        const spline::Flat f = spline::expand(c);
        for (double t : spline::flattenParams(f, std::max(1e-6, 1e-3 * (hi - lo).norm()))) pl.push_back(spline::eval(f, t));
    }
    std::vector<Point3> out;
    for (const auto& q : pl) out.push_back(se.frame.toWorld(q));
    return out;
}

}

namespace detail {
std::optional<Result<approx::Curve3>> sketchCurve3(const sketch::Entity& e, const SketchEntry& se, double tol) {
    const auto& st = se.result.state;
    const auto& P = st.points;
    if (sketch::isEllipseType(e.type)) {
        if (!P.count(e.center)) return std::nullopt;
        const auto it = st.ellipses.find(e.id);
        const auto sh = it != st.ellipses.end() ? it->second : sketch::SolvedState::EllipseShape{e.rx, e.ry, e.angle};
        if (sh.rx <= 0 || sh.ry <= 0) return std::nullopt;
        const Point2 c = P.at(e.center);
        double t0 = 0, sweep = TWO_PI;
        if (e.type == sketch::EntityType::EllipseArc) {
            if (!P.count(e.start) || !P.count(e.end)) return std::nullopt;
            t0 = ellipseParamOf(c, sh, P.at(e.start));
            sweep = geom2::ccwSweepPositive(t0, ellipseParamOf(c, sh, P.at(e.end)));
        }
        const Plane fr = se.frame;
        return approx::approximateCurve([=](double t) -> Result<Point3> { return fr.toWorld(ellipseAt(c, sh, t0 + sweep * t)); }, 0.0, 1.0, tol);
    }
    if (!sketch::isSplineType(e.type)) return std::nullopt;
    for (const auto& q : e.poles)
        if (!P.count(q)) return std::nullopt;
    const spline::Curve c = sketch::splineCurve(e, st);
    if (!spline::validate(c).empty() || c.poles.empty()) return std::nullopt;
    const spline::Flat f = spline::expand(c);
    const Plane fr = se.frame;
    return approx::approximateCurve([=](double t) -> Result<Point3> { return fr.toWorld(spline::eval(f, t)); }, f.a, f.b, tol);
}
}

std::vector<AssemblyDatum> ownAssemblyDatums(const doc::Element& el, const PartState& final) {
    std::vector<AssemblyDatum> out;
    for (const auto& f : el.features()) {
        if (f->suppressed()) continue;
        AssemblyDatum a;
        a.id = f->id();
        a.name = f->name();
        if (auto it = final.planes.find(f->id()); it != final.planes.end()) {
            a.kind = AssemblyDatum::Kind::Plane;
            a.plane = it->second;
            out.push_back(std::move(a));
        } else if (auto ax = final.axes.find(f->id()); ax != final.axes.end()) {
            a.kind = AssemblyDatum::Kind::Axis;
            a.point = ax->second.point;
            a.dir = ax->second.dir;
            out.push_back(std::move(a));
        } else if (auto cs = final.csys.find(f->id()); cs != final.csys.end()) {
            a.kind = AssemblyDatum::Kind::Csys;
            a.plane = cs->second;
            out.push_back(std::move(a));
        } else if (auto pt = final.points.find(f->id()); pt != final.points.end()) {
            a.kind = AssemblyDatum::Kind::Point;
            a.point = pt->second;
            out.push_back(std::move(a));
        }
    }
    for (const auto& id : visibleSketchIds(el)) {
        const auto it = final.sketches.find(id);
        const auto f = el.find(id);
        if (it == final.sketches.end() || !f) continue;
        AssemblyDatum a;
        a.kind = AssemblyDatum::Kind::Sketch;
        a.id = id;
        a.name = f->name();
        for (const auto& c : it->second.curves) {
            std::vector<Point3> pl;
            if (c.kind == WorldCurve::Kind::Line) {
                pl = {c.a, c.b};
            } else {
                const Vec3 n = c.axis.normalized();
                Vec3 u0 = c.a - c.center;
                if (c.kind == WorldCurve::Kind::Circle) u0 = n.unitOrthogonal() * c.radius;
                double sweep = TWO_PI;
                if (c.kind == WorldCurve::Kind::Arc) {
                    const Vec3 u1 = c.b - c.center;
                    sweep = geom2::sweepFromSinCos(n.dot(u0.cross(u1)), u0.dot(u1));
                }
                const int steps = std::max(8, int(std::ceil(48 * sweep / TWO_PI)));
                for (int i = 0; i <= steps; ++i)
                    pl.push_back(c.center + Eigen::AngleAxisd(sweep * i / steps, n).toRotationMatrix() * u0);
            }
            a.polylines.push_back(std::move(pl));
        }
        if (const auto* sd = f->sketchData()) {
            for (const auto& e : sd->entities)
                if (!e.construction && (sketch::isEllipseType(e.type) || sketch::isSplineType(e.type)))
                    if (auto pl = curvePolyline(e, it->second); pl.size() >= 2) a.polylines.push_back(std::move(pl));
        } else if (const auto& sp = it->second.space) {
            for (const auto& cv : sp->curves)
                if (!cv.construction && cv.type == sketch3d::EntityType::Spline)
                    if (auto fc = spaceFreeCurve(cv.spline); fc && fc->polyline.size() >= 2) a.polylines.push_back(std::move(fc->polyline));
        }
        a.entities = detail::datumSketchOf(*f, it->second);
        out.push_back(std::move(a));
    }
    return out;
}

std::shared_ptr<const PartState> mirroredState(const kernel::Kernel& k, const PartState& src, int axis, double c, const std::string& patternId) {
    auto st = std::make_shared<PartState>(src);
    kernel::Motion m;
    m.r = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    m.r[size_t(4 * axis)] = -1;
    m.t = Vec3::Zero();
    m.t[axis] = 2 * c;
    for (auto& b : st->bodies) {
        auto r = kernel::build(k).transform(b.shape, m);
        if (!r) return nullptr;
        std::vector<std::string> bases(r->history.faceOrigins.size());
        for (size_t fi = 0; fi < bases.size(); ++fi)
            for (const auto& o : r->history.faceOrigins[fi])
                if (o.kind == kernel::Origin::Kind::FromFace && o.input.face < static_cast<int>(b.bases.size()))
                    bases[fi] = naming::mirrorBase(patternId, b.bases[size_t(o.input.face)]);
        b.shape = r->shape;
        b.bases = std::move(bases);
    }
    st->threads.clear(), st->gears.clear(), st->sprockets.clear(), st->pulleys.clear(), st->springs.clear(), st->dresses.clear();
    detail::rename(k, *st);
    return st;
}

AssemblyPtr withLateMates(const kernel::Kernel& k, const doc::Element& A, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                          const AssemblyPtr& a, const AssemblyPtr& before, const PartState& final) {
    std::set<std::string> late;
    for (const auto& [id, pl] : final.planes)
        if (!a->datumPlanes.count(id) && A.find(id)) late.insert(id);
    for (const auto& [id, ax] : final.axes)
        if (!a->datumAxes.count(id) && A.find(id)) late.insert(id);
    for (const auto& [id, cs] : final.csys)
        if (!a->datumCsys.count(id) && A.find(id)) late.insert(id);
    for (const auto& [id, pt] : final.points)
        if (!a->datumPoints.count(id) && A.find(id)) late.insert(id);
    std::set<std::string> changed;
    for (const auto& e : a->instances)
        if (const InstanceEntry* b = before ? before->find(e.path) : nullptr; b && b->state != e.state) changed.insert(e.path);
    bool any = false;
    for (const auto& m : A.mates()) {
        if (m.suppressed()) continue;
        const MateStatus* ms = a->mate(m.id());
        for (const auto& r : m.refs()) {
            if (late.count(r)) any = true;
            if (ms && ms->error && r.find('/') != std::string::npos) {
                std::string p = r.substr(0, r.rfind('/'));
                for (; !p.empty(); p = p.find('/') == std::string::npos ? std::string() : p.substr(0, p.rfind('/')))
                    if (changed.count(p)) any = true;
            }
        }
    }
    if (!any) return a;
    auto st = std::make_shared<AssemblyState>(*a);
    for (const auto& id : late) {
        if (auto it = final.planes.find(id); it != final.planes.end()) st->datumPlanes[id] = it->second;
        if (auto it = final.axes.find(id); it != final.axes.end()) st->datumAxes[id] = {it->second.point, it->second.dir};
        if (auto it = final.csys.find(id); it != final.csys.end()) st->datumCsys[id] = it->second;
        if (auto it = final.points.find(id); it != final.points.end()) st->datumPoints[id] = it->second;
    }
    MateSolveOptions o;
    for (const auto& p : changed) o.still.insert(assembly_hook::mateUnitOf(*st, p));
    std::vector<std::string> names;
    for (const auto& id : late)
        if (const auto f = A.find(id)) detail_contextNames(doc::featureToJsonValue(*f), names);
    for (const auto& n : names) o.still.insert(assembly_hook::mateUnitOf(*st, n.substr(0, n.find('/'))));
    std::map<std::string, int> held;
    for (const auto& u : o.still)
        if (const auto* e = st->find(u)) held[u] = e->freeDof;
    assembly_hook::solveMates(k, A, vars, units, *st, std::nullopt, nullptr, o);
    for (const auto& [u, f] : held)
        if (auto* e = const_cast<InstanceEntry*>(st->find(u)); e && f >= 0) {
            e->freeDof = f;
            st->dof += f;
        }
    return st;
}

std::vector<AssemblyDatum> nestedDatumsWorld(const AssemblyState& st) {
    std::vector<AssemblyDatum> out;
    for (const auto& a : st.datums) {
        if (a.node.empty()) continue;
        const InstanceEntry* e = st.find(a.node);
        if (!e || e->hidden || e->suppressed || e->error) continue;
        const Motion3& M = e->world;
        AssemblyDatum w = a;
        w.plane.origin = M.apply(a.plane.origin);
        w.plane.x = M.applyDir(a.plane.x);
        w.plane.y = M.applyDir(a.plane.y);
        w.plane.normal = M.applyDir(a.plane.normal);
        w.point = M.apply(a.point);
        w.dir = M.applyDir(a.dir);
        for (auto& pl : w.polylines)
            for (auto& q : pl) q = M.apply(q);
        DatumSketch& ds = w.entities;
        ds.frame.origin = M.apply(ds.frame.origin);
        ds.frame.x = M.applyDir(ds.frame.x);
        ds.frame.y = M.applyDir(ds.frame.y);
        ds.frame.normal = M.applyDir(ds.frame.normal);
        for (auto& [id, q] : ds.points) q = M.apply(q);
        for (auto& [id, l] : ds.lines) l = {M.apply(l.first), M.apply(l.second)};
        for (auto& [id, c] : ds.circles) c.first = M.apply(c.first);
        for (auto& [id, n] : ds.normals) n = M.applyDir(n);
        for (auto& [id, c] : ds.curves) {
            c.place = M * c.place;
            for (auto& q : c.polyline) q = M.apply(q);
        }
        out.push_back(std::move(w));
    }
    return out;
}

std::optional<AssemblyPtr> RegenEngine::nestedAssembly(const doc::Document& D, const doc::Element& asmEl, const std::string& file,
                                                       uint64_t revision, const Cancel* cancel, const LinkMap* links,
                                                       const expr::VariableTable& vars, const std::vector<std::string>& chain,
                                                       const std::vector<doc::Instance::FormPlacement>& form) {
    std::string key = file + "#" + asmEl.id() + "#" + std::to_string(variableTableDigest(vars));
    for (const auto& c : chain) key += "|" + c;
    for (const auto& f : form) {
        key += "@" + f.path + "=";
        for (double x : {f.position[0], f.position[1], f.position[2], f.rotation[0], f.rotation[1], f.rotation[2], f.rotation[3]})
            key += roundTrip(x) + ",";
    }
    if (nestedMemo_)
        if (auto it = nestedMemo_->find(key); it != nestedMemo_->end()) return it->second;
    doc::Document pd = D;
    pd.activeElement() = asmEl.id();
    for (const auto& f : form) {
        const size_t sl = f.path.find('/');
        doc::Instance* in = nullptr;
        for (auto& x : pd.active().instances())
            if (x.id() == f.path.substr(0, sl)) in = &x;
        if (!in) continue;
        if (sl == std::string::npos) {
            in->position() = f.position;
            in->rotation() = f.rotation;
            continue;
        }
        doc::Instance::FormPlacement g = f;
        g.path = f.path.substr(sl + 1);
        auto it = std::find_if(in->form().begin(), in->form().end(), [&](const auto& x) { return x.path == g.path; });
        if (it != in->form().end()) *it = g;
        else in->form().push_back(g);
    }
    const std::vector<std::string> saved = asmChain_;
    asmChain_ = chain;
    nestedCall_ = true;
    auto pr = regenerate(pd, revision, cancel, false, links, file, &vars);
    nestedCall_ = false;
    asmChain_ = saved;
    if (!pr) return std::nullopt;
    AssemblyPtr out = pr->assembly ? pr->assembly : std::make_shared<AssemblyState>();
    if (nestedMemo_) (*nestedMemo_)[key] = out;
    return out;
}

bool contextDependsOn(const doc::Document& d, const std::string& from, const std::string& target) {
    std::set<std::string> seen;
    return dependsRec(d, from, target, seen);
}

bool ownedByAssembly(const doc::Feature& f, const std::string& assemblyId, bool sameDocument, const std::string& partFile,
                     const std::string& assemblyFile) {
    if (f.type() != doc::FeatureType::ConnectionCut || !f.pattern()) return false;
    const Json& o = f.pattern()->def()["owner"];
    if (o.contains("library")) return false;
    if (o.contains("detached")) return false;
    if (o["assembly"].get<std::string>() != assemblyId) return false;
    if (!o.contains("file")) return sameDocument;
    return !assemblyFile.empty() && linkPath(parentDir(partFile), o["file"].get<std::string>()) == assemblyFile;
}

void withoutOwnedCuts(doc::Element& el, const std::string& assemblyId, bool sameDocument, const std::string& partFile,
                      const std::string& assemblyFile) {
    std::vector<doc::FeaturePtr> kept;
    for (const auto& f : el.features()) {
        if (!ownedByAssembly(*f, assemblyId, sameDocument, partFile, assemblyFile)) {
            kept.push_back(f);
            continue;
        }
        if (el.rollback().kind == doc::Rollback::Kind::After && el.rollback().feature == f->id())
            el.rollback() = kept.empty() ? doc::Rollback{doc::Rollback::Kind::Start, {}} : doc::Rollback{doc::Rollback::Kind::After, kept.back()->id()};
    }
    el.features() = std::move(kept);
}

std::optional<EvalPtr> RegenEngine::evaluateFeature(const doc::Document& d, const doc::Feature& f, int featureIndex,
                                                    const StatePtr& input, uint64_t inputKey,
                                                    const expr::VariableTable& vars, const Cancel* cancel) {
    const uint64_t k = evaluatorKey(d, f, inputKey, vars);
    if (EvalPtr r = cacheGet(k)) return r;
    bool wasCancelled = false;
    EvalPtr r = evaluate(d, f, featureIndex, input, vars, cancel, wasCancelled);
    if (wasCancelled) return std::nullopt;
    cachePut(k, r);
    return r;
}

using namespace detail;

EvalPtr RegenEngine::evaluate(const doc::Document& d, const doc::Feature& f, int featureIndex, const StatePtr& input,
                              const expr::VariableTable& vars, const Cancel* cancel, bool& cancelledOut) {
    std::optional<SubScope> scope;
    if (!subContext().stage) scope.emplace(SubContext{&sub_, nullptr, nullptr, false});
    EvalPtr r = evaluateFeature(d, f, featureIndex, input, vars, cancel, cancelledOut);
    const bool sheetFeature = f.type() == doc::FeatureType::SheetMetal || f.type() == doc::FeatureType::SheetWall ||
                              f.type() == doc::FeatureType::SheetFlange || f.type() == doc::FeatureType::SheetBend ||
                              f.type() == doc::FeatureType::SheetCut || f.type() == doc::FeatureType::SheetCorner ||
                              f.type() == doc::FeatureType::SheetForm;
    if (!r || !r->stateOut || sheetFeature || !sheetIntact(*input) || sheetIntact(*r->stateOut)) return r;
    auto w = std::make_shared<EvalResult>(*r);
    w->messages.push_back({false, Error("SHEET_NOT_IN_FLAT").with("id", f.id())});
    if (w->status == FeatureStatus::Ok) w->status = FeatureStatus::Warning;
    return w;
}

EvalPtr RegenEngine::evaluateFeature(const doc::Document& d, const doc::Feature& f, int featureIndex, const StatePtr& input,
                                     const expr::VariableTable& vars, const Cancel* cancel, bool& cancelledOut) {
    Ctx c{k_, d, f, "/elements/" + std::to_string(d.activeIndex()) + "/features/" + std::to_string(featureIndex), vars, documentUnits(d), cancel, {}, false};
    auto st = std::make_shared<PartState>(*input);
    const RefHintScope hints(f.refHints() ? &*f.refHints() : nullptr, &f);

    try {
        if (f.refGeom()) {
            evalRefGeometry(c, *input, *st, f);
            return finish(c, st);
        }
        if (f.type() == doc::FeatureType::Sketch3d) {
            evalSketch3d(c, *input, *st, f);
            return finish(c, st);
        }
        if (f.type() == doc::FeatureType::Shell || f.type() == doc::FeatureType::Draft) return evalShellDraft(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::Pattern || f.type() == doc::FeatureType::Mirror) {
            if (sheetIntact(*input)) return evalSheetPattern(c, input, st, cancelledOut);
            kernel::Shape preview;
            const RebuildTool rebuild = [&](const std::string& id, const kernel::Motion& m, Error& err) -> std::optional<ToolBuild> {
                const doc::Element& el = d.active();
                const int at = el.indexOf(id);
                if (at < 0) {
                    err = Error("REGEN_INPUT_ERROR").with("id", id);
                    return std::nullopt;
                }
                const doc::Feature& sf = *el.features()[size_t(at)];
                auto moved = std::make_shared<PartState>(*input);
                auto sk = moved->sketches.find(rebuildSketch(sf));
                if (sk == moved->sketches.end()) {
                    err = Error("REGEN_INPUT_ERROR").with("id", rebuildSketch(sf));
                    return std::nullopt;
                }
                moveSketch(sk->second, m);
                bool stopped = false;
                const EvalPtr r = evaluateFeature(d, sf, at, moved, vars, cancel, stopped);
                if (stopped || !r) {
                    err = Error();
                    return std::nullopt;
                }
                for (const auto& msg : r->messages)
                    if (msg.error) {
                        err = msg.e;
                        return std::nullopt;
                    }
                const ToolEntry* t = nullptr;
                if (r->stateOut)
                    if (auto it = r->stateOut->tools.find(id); it != r->stateOut->tools.end()) t = &it->second;
                if (!t) {
                    err = Error("REGEN_PATTERN_SOURCE_NOT_REPEATED").with("id", id);
                    return std::nullopt;
                }
                ToolBuild tb;
                tb.shape = t->shape, tb.bases = t->bases, tb.ok = !tb.shape.null();
                return tb;
            };
            const bool ok = evalPattern(c, *input, *st, preview, rebuild);
            if (c.cancelled) return cancelledResult(cancelledOut);
            if (!ok) return finish(c, input, preview);
            rename(k_, *st);
            nameTableMessages(c, *input, *st);
            return finish(c, st, preview);
        }
        if (const auto* s = f.sketchData()) {
            std::optional<Plane> frame;
            if (s->plane.sheetFlat) {
                if (!input->sheet || !input->sheet->model || input->sheet->body.empty()) c.error(Error("SHEET_NO_WALL"), "/plane");
                else if (!(frame = flatSketchFrame(*input->sheet->model, s->plane.frame))) c.error(refGeometry("frame", "degenerate frame"), "/plane/frame");
            } else if (s->plane.onCsys()) {
                auto it = input->csys.find(s->plane.csys);
                if (it == input->csys.end()) c.error(Error("REGEN_INPUT_ERROR").with("id", s->plane.csys), "/plane/csys");
                else frame = csysPlane(it->second, s->plane.csysPlane);
            } else if (s->plane.onFeature()) {
                auto it = input->planes.find(s->plane.feature);
                if (it == input->planes.end()) c.error(Error("REGEN_INPUT_ERROR").with("id", s->plane.feature), "/plane/feature");
                else frame = it->second;
            } else if (s->plane.frame) {
                frame = planeFromFrame(*s->plane.frame);
                if (!frame) c.error(refGeometry("frame", "degenerate frame"), "/plane/frame");
            } else if (!s->plane.onFace()) {
                frame = sketch::datumPlane(s->plane.datum);
            } else {
                std::vector<Message> warnings;
                auto pl = sketchPlaneOnFace(s->plane.face, *input, k_, warnings);
                for (auto& w : warnings) c.messages.push_back(w);
                if (!pl) c.error(pl.error(), "/plane/face");
                else frame = *pl;
            }
            if (!frame) return finish(c, input);
            sketch::SketchData sd = *s;
            for (const auto& e : s->entities)
                if (e.type == sketch::EntityType::Projected) {
                    const StatePtr refs = s->plane.sheetFlat ? flatSketchInput(k_, input) : input;
                    ProjectionResult pr = resolveProjections(*s, *frame, *refs, k_);
                    for (auto& m : pr.messages) c.messages.push_back(m);
                    sd.projections = std::move(pr.projections);
                    break;
                }
            if (sketch::hasFormulaCurves(sd)) {
                const sketch::FormulaRefresh fr = sketch::refreshFormulaCurves(sd, formulaContext(*input, *frame, vars, c.units));
                for (const auto& e : fr.errors) c.error(e, formulaPath(*s, e));
                for (const auto& w : fr.warnings) c.warning(w, formulaPath(*s, w));
            }
            const sketch::Values values = dimensionValues(sd, vars, c.units, c.fpath);
            sketch::SketchResult sr;
            if (sketch::hasFormulaCurves(sd)) {
                sr = sketch::solveKeeping(sd, values);
            } else {
                KeyBytes kb;
                kb.add(std::string_view("sketch")).add(static_cast<long long>(REGEN_ALGO_VERSION)).add(featureRecord(f));
                for (const auto& [pid, pj] : sd.projections) {
                    kb.add(std::string_view(pid));
                    addProjection(kb, pj);
                }
                for (const auto& [name, v] : values) {
                    kb.add(std::string_view(name));
                    if (v.ok()) kb.add(*v);
                    else kb.add(std::string_view("E:" + v.error().code));
                }
                sr = *subResult<sketch::SketchResult>("sketch", kb.hash(), [&] {
                    return std::make_shared<const sketch::SketchResult>(sketch::solveKeeping(sd, values));
                });
            }
            const bool err = sr.status == sketch::SketchStatus::Conflict || sr.status == sketch::SketchStatus::NotConverged ||
                             sr.status == sketch::SketchStatus::Error || !sr.errors.empty();
            for (const auto& e : sr.errors) c.error(e);
            for (const auto& m : sr.messages) (m.code == "SKETCH_REDUNDANT" ? c.messages.push_back({false, m}) : c.messages.push_back({err, m}));
            for (const auto& m : sr.profiles.messages) c.warning(m);
            std::vector<WorldCurve> curves, construction;
            std::map<std::string, Point3> points;
            {
                const auto& P = sr.state.points;
                auto W = [&](const std::string& id) { return frame->toWorld(P.at(id)); };
                for (const auto& e : sd.entities) {
                    if (e.type == sketch::EntityType::Point) {
                        if (P.count(e.id)) points[e.id] = W(e.id);
                        continue;
                    }
                    auto& list = e.construction ? construction : curves;
                    if (e.type == sketch::EntityType::Line && P.count(e.p1) && P.count(e.p2))
                        list.push_back({e.id, WorldCurve::Kind::Line, W(e.p1), W(e.p2), {}, frame->normal, 0});
                    else if (e.type == sketch::EntityType::Arc && P.count(e.start) && P.count(e.end) && P.count(e.center))
                        list.push_back({e.id, WorldCurve::Kind::Arc, W(e.start), W(e.end), W(e.center), frame->normal,
                                        (P.at(e.start) - P.at(e.center)).norm()});
                    else if (e.type == sketch::EntityType::Circle && P.count(e.center)) {
                        const auto rit = sr.state.radii.find(e.id);
                        const double r = rit != sr.state.radii.end() ? rit->second : e.r;
                        list.push_back({e.id, WorldCurve::Kind::Circle, {}, {}, W(e.center), frame->normal, r});
                    }
                }
            }
            st->sketches[f.id()] = {sr, *frame, sd.projections, curves, construction, points};
            return finish(c, st);
        }

        if (f.type() == doc::FeatureType::SheetMetal || f.type() == doc::FeatureType::SheetWall || f.type() == doc::FeatureType::SheetFlange ||
            f.type() == doc::FeatureType::SheetBend || f.type() == doc::FeatureType::SheetCut || f.type() == doc::FeatureType::SheetCorner ||
            f.type() == doc::FeatureType::SheetForm)
            return evalSheet(c, input, st, cancelledOut);
        if (doc::isHelicalSweep(f)) return evalHelicalSweep(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::Sweep) return evalSweep(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::Import) return evalImport(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::SurfaceCopy) return evalSurfaceCopy(c, input, st);
        if (f.type() == doc::FeatureType::Thread) return evalThread(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::Hole) return evalHole(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::Gear) return evalGear(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::Sprocket) return evalSprocket(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::PulleyGroove) return evalPulleyGroove(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::Drive) return evalDrive(c, input, st);
        if (f.type() == doc::FeatureType::Rib) return evalRib(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::SolidFromSurface) return evalSolidFromSurface(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::Thicken) return evalThicken(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::SurfaceTrim) return evalSurfaceTrim(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::PartingLine) return evalPartingLine(c, input, st);
        if (f.type() == doc::FeatureType::Mold) return evalMold(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::MoldSide) return evalMoldSide(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::MoldInsert) return evalMoldInsert(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::MoldFeed) return evalMoldFeed(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::Derive) return evalDerive(c, input, st);
        if (f.type() == doc::FeatureType::MoldPocket) return evalMoldPocket(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::MoldCooling) return evalMoldCooling(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::Freeform) return evalFreeform(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::Connection) return evalConnection(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::ConnectionCut) return evalConnectionCut(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::TabSlot) return evalTabSlot(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::Frame) return evalFrame(c, input, st, cancelledOut);
        if (f.type() == doc::FeatureType::Loft) return evalLoft(c, input, st, cancelledOut);
        if (const auto* x = f.extrude()) return evalExtrude(c, input, st, cancelledOut, x);

        if (const auto* rv = f.revolve()) return evalRevolve(c, input, st, cancelledOut, rv);

        if (const auto* ef = f.edgeFeature()) return evalEdgeFeature(c, input, st, cancelledOut, ef);
    } catch (const std::exception& e) {
        c.error(Error("REGEN_KERNEL_FAILURE").with("detail", std::string(e.what())));
        return finish(c, input);
    }
    return finish(c, input);
}

RefPreview previewReference(const kernel::Kernel& k, const doc::Document& d, const PartState& in, const Json& def,
                            const expr::VariableTable& vars) {
    RefPreview out;
    const std::string type = def.value("type", std::string());
    doc::Feature f;
    f.id() = "f0";
    f.type() = type == "plane"   ? doc::FeatureType::Plane
             : type == "csys"  ? doc::FeatureType::Csys
             : type == "point" ? doc::FeatureType::Point
                               : doc::FeatureType::Axis;
    f.data() = doc::RefGeomData{def};
    Ctx c{k, d, f, std::string(), vars, documentUnits(d), nullptr, {}, false};
    try {
        if (type == "direction") {
            out.axis = resolveAxis(c, in, def["ref"], "/ref", AxisField{AXIS_ANY | AXIS_NORMAL, "ref", {}});
        } else if (type == "plane" || type == "axis" || type == "csys" || type == "point") {
            PartState st;
            if (evalRefGeometry(c, in, st, f)) {
                if (auto it = st.planes.find(f.id()); it != st.planes.end()) out.plane = it->second;
                if (auto it = st.csys.find(f.id()); it != st.csys.end()) out.plane = it->second;
                if (auto it = st.axes.find(f.id()); it != st.axes.end()) out.axis = it->second;
                if (auto it = st.points.find(f.id()); it != st.points.end()) out.point = it->second;
            }
        }
    } catch (const std::exception& e) {
        c.error(Error("REGEN_KERNEL_FAILURE").with("detail", std::string(e.what())));
    }
    out.messages = std::move(c.messages);
    if (!out.plane && !out.axis && !out.point && out.messages.empty()) out.messages.push_back({true, Error("REGEN_INPUT_ERROR")});
    return out;
}

int regenAlgoVersion() { return REGEN_ALGO_VERSION; }

}
