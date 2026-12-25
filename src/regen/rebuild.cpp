// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/rebuild.h"

#include "regen/assembly_hook.h"
#include "regen/assembly_model.h"
#include "regen/drawing_extension.h"
#include "regen/regen.h"

#include <algorithm>
#include <mutex>
#include <optional>
#include <vector>

namespace construe::regen {

namespace {

std::optional<doc::Document> followReplacements(const doc::Document& d, const LinkMap* links, const std::string& selfPath) {
    if (!links || links->empty()) return std::nullopt;
    std::optional<doc::Document> out;
    std::map<std::pair<size_t, size_t>, const std::map<std::string, std::string>*> renamed;
    for (size_t ei = 0; ei < d.elements().size(); ++ei)
        for (size_t ii = 0; ii < d.elements()[ei].instances().size(); ++ii) {
            const doc::Instance& in = d.elements()[ei].instances()[ii];
            if (in.refFile().empty() || doc::isLibraryRef(in.refFile())) continue;
            const auto it = links->find(linkKey(links, selfPath, in.refFile()));
            if (it == links->end() || !it->second.doc) continue;
            const auto& linked = *static_cast<const doc::Document*>(it->second.doc);
            if (linked.elementIndex(in.refElement()) >= 0) continue;
            for (const auto& e : linked.elements())
                for (const auto& r : e.replacements())
                    if (r.element == in.refElement() && !renamed.count({ei, ii})) {
                        if (!out) out = d;
                        out->elements()[ei].instances()[ii].refElement() = e.id();
                        renamed[{ei, ii}] = &r.names;
                    }
        }
    if (!out) return std::nullopt;
    auto endOf = [&](size_t ei, const std::string& path) -> const std::map<std::string, std::string>* {
        size_t cur = ei;
        for (size_t from = 0;;) {
            const size_t slash = path.find('/', from);
            const std::string seg = path.substr(from, slash == std::string::npos ? std::string::npos : slash - from);
            const auto& ins = out->elements()[cur].instances();
            size_t ii = ins.size();
            for (size_t q = 0; q < ins.size() && ii == ins.size(); ++q)
                if (ins[q].id() == seg) ii = q;
            if (ii == ins.size()) return nullptr;
            if (slash == std::string::npos) {
                const auto it = renamed.find({cur, ii});
                return it == renamed.end() ? nullptr : it->second;
            }
            if (!ins[ii].refFile().empty()) return nullptr;
            const int next = out->elementIndex(ins[ii].refElement());
            if (next < 0) return nullptr;
            cur = size_t(next);
            from = slash + 1;
        }
    };
    auto follow = [&](size_t ei, std::string& ref) {
        const size_t slash = ref.rfind('/');
        if (slash == std::string::npos) return;
        const std::string path = ref.substr(0, slash), leaf = ref.substr(slash + 1);
        if (const auto* names = endOf(ei, path))
            if (const auto it = names->find(leaf); it != names->end()) ref = path + "/" + it->second;
    };
    for (size_t ei = 0; ei < out->elements().size(); ++ei) {
        auto& el = out->elements()[ei];
        for (auto& m : el.mates())
            for (auto& r : m.refs()) follow(ei, r);
        for (auto& w : el.welds())
            for (const char* key : {"edges", "faces", "points"})
                if (w.contains(key) && w[key].is_array())
                    for (auto& r : w[key])
                        if (r.is_string()) follow(ei, r.get_ref<std::string&>());
        for (auto& pt : el.patterns()) {
            if (pt.def().contains("directions") && pt.def()["directions"].is_array())
                for (auto& dir : pt.def()["directions"])
                    if (dir.contains("ref") && dir["ref"].is_string()) follow(ei, dir["ref"].get_ref<std::string&>());
            if (pt.def().contains("axis") && pt.def()["axis"].is_string()) follow(ei, pt.def()["axis"].get_ref<std::string&>());
        }
    }
    return out;
}

}

struct Rebuild::Impl {
    explicit Impl(const kernel::Kernel& k) : regenerator(k) {}
    RegenEngine regenerator;
};

Rebuild::Rebuild(const kernel::Kernel& k) : impl_(std::make_unique<Impl>(k)) {}
Rebuild::~Rebuild() = default;

std::optional<PartResult> Rebuild::regenerate(const doc::Document& d, uint64_t revision, const Cancel* cancel, bool countStats,
                                              const LinkMap* links, const std::string& selfPath, const expr::VariableTable* vars) {
    if (auto followed = followReplacements(d, links, selfPath))
        return impl_->regenerator.regenerate(*followed, revision, cancel, countStats, links, selfPath, vars);
    return impl_->regenerator.regenerate(d, revision, cancel, countStats, links, selfPath, vars);
}

std::optional<EvalPtr> Rebuild::evaluateFeature(const doc::Document& d, const doc::Feature& f, int featureIndex, const StatePtr& input,
                                                uint64_t inputKey, const expr::VariableTable& vars, const Cancel* cancel) {
    return impl_->regenerator.evaluateFeature(d, f, featureIndex, input, inputKey, vars, cancel);
}

std::optional<frame::ProfileSection> Rebuild::profileSection(const doc::Document& d, const std::string& library, const std::string& row,
                                                             const Cancel* cancel) {
    return impl_->regenerator.profileSection(d, library, row, cancel);
}

const std::map<std::string, int>& Rebuild::stats() const { return impl_->regenerator.stats(); }
const std::map<std::string, double>& Rebuild::timings() const { return impl_->regenerator.timings(); }
void Rebuild::clearCache() { impl_->regenerator.clearCache(); }
long long Rebuild::drawingModelBuilds() const { return impl_->regenerator.drawingModelBuilds(); }
void Rebuild::preload(const CacheEntries& entries) { impl_->regenerator.preload(entries); }
void Rebuild::startRecording() { impl_->regenerator.startRecording(); }
CacheEntries Rebuild::stopRecording() { return impl_->regenerator.stopRecording(); }
long long Rebuild::evaluations() const { return impl_->regenerator.evaluations(); }
long long Rebuild::parallelPasses() const { return impl_->regenerator.parallelPasses(); }
int Rebuild::parallelThreadsMax() const { return impl_->regenerator.parallelThreadsMax(); }
SubResultCounts Rebuild::subResults() const {
    const SubResults& s = impl_->regenerator.subResults();
    return SubResultCounts{s.computed, s.hits};
}
long long Rebuild::featurePasses() const { return impl_->regenerator.featurePasses(); }
int Rebuild::featureThreadsMax() const { return impl_->regenerator.featureThreadsMax(); }
uint64_t Rebuild::initialKey() { return RegenEngine::initialKey(); }
uint64_t Rebuild::evaluatorKey(const doc::Document& d, const doc::Feature& f, uint64_t inputKey, const expr::VariableTable& vars) {
    return RegenEngine::evaluatorKey(d, f, inputKey, vars);
}

DrawingModelContributor::~DrawingModelContributor() = default;

namespace {

using Contributors = std::vector<std::shared_ptr<const DrawingModelContributor>>;

std::mutex& contributorsMutex() {
    static std::mutex m;
    return m;
}

std::shared_ptr<const Contributors>& contributors() {
    static std::shared_ptr<const Contributors> list = std::make_shared<const Contributors>();
    return list;
}

void installContributors() {
    static std::once_flag once;
    std::call_once(once, [] {
        setDrawingModelExtras([](const kernel::Kernel& k, const doc::Document& pd, const PartResult& pr, const LinkMap* links, DrawingModel& m) {
            std::shared_ptr<const Contributors> list;
            {
                std::lock_guard lock(contributorsMutex());
                list = contributors();
            }
            for (const auto& c : *list) c->contribute(k, pd, pr, links, m);
        });
    });
}

}

void addDrawingModelContributor(std::shared_ptr<const DrawingModelContributor> c) {
    if (!c) return;
    installContributors();
    std::lock_guard lock(contributorsMutex());
    auto& list = contributors();
    if (std::any_of(list->begin(), list->end(), [&](const auto& x) { return x == c; })) return;
    auto next = std::make_shared<Contributors>(*list);
    next->push_back(std::move(c));
    list = std::move(next);
}

void removeDrawingModelContributor(const DrawingModelContributor* c) {
    std::lock_guard lock(contributorsMutex());
    auto& list = contributors();
    auto next = std::make_shared<Contributors>(*list);
    next->erase(std::remove_if(next->begin(), next->end(), [&](const auto& x) { return x.get() == c; }), next->end());
    list = std::move(next);
}

}

namespace construe::regen {

AssemblySolver::~AssemblySolver() = default;

std::optional<double> AssemblySolver::flexMeasure(const kernel::Kernel&, const AssemblyState&, const std::string&, const std::string&,
                                                  const std::string&) const {
    return std::nullopt;
}

namespace {

std::mutex& solverMutex() {
    static std::mutex m;
    return m;
}

std::shared_ptr<const AssemblySolver>& solverSlot() {
    static std::shared_ptr<const AssemblySolver> s;
    return s;
}

std::shared_ptr<const AssemblySolver> solver() {
    std::lock_guard lock(solverMutex());
    return solverSlot();
}

}

void setAssemblySolver(std::shared_ptr<const AssemblySolver> s) {
    std::lock_guard lock(solverMutex());
    solverSlot() = std::move(s);
}

namespace assembly_hook {

void solveMates(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars, const expr::DocumentUnits& units,
                AssemblyState& st, const std::optional<std::pair<std::string, Motion3>>& drag, std::map<std::string, double>* residuals,
                const MateSolveOptions& opts) {
    if (const auto s = solver()) s->solveMates(k, asmEl, vars, units, st, drag, residuals, opts);
}

void solveMatesOnPatternChildren(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                                 const expr::DocumentUnits& units, AssemblyState& st, const MateSolveOptions& base,
                                 const std::optional<std::pair<std::string, Motion3>>& drag) {
    if (const auto s = solver()) s->solveMatesOnPatternChildren(k, asmEl, vars, units, st, base, drag);
}

void evaluateInstancePatterns(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                              const expr::DocumentUnits& units, AssemblyState& st, const AssemblyState* reuse) {
    if (const auto s = solver()) s->evaluateInstancePatterns(k, asmEl, vars, units, st, reuse);
}

AssemblyState explodedSolve(const kernel::Kernel& k, const doc::Element& asmEl, const expr::VariableTable& vars,
                            const expr::DocumentUnits& units, const AssemblyState& st, bool& autoComputed,
                            std::vector<std::string>& autoSuppressed) {
    if (const auto s = solver()) return s->explodedSolve(k, asmEl, vars, units, st, autoComputed, autoSuppressed);
    autoComputed = false;
    return st;
}

AssemblyPtr applyExploded(const kernel::Kernel& k, const doc::Element& asmEl, const AssemblyState& final, const AssemblyState& solved,
                          bool autoComputed, const std::vector<std::string>& autoSuppressed) {
    if (const auto s = solver()) return s->applyExploded(k, asmEl, final, solved, autoComputed, autoSuppressed);
    return std::make_shared<const AssemblyState>(final);
}

std::string mateUnitOf(const AssemblyState& st, const std::string& path, const std::set<std::string>* rigid) {
    if (const auto s = solver()) return s->mateUnitOf(st, path, rigid);
    return topInstanceOf(path);
}

std::optional<double> flexMeasure(const kernel::Kernel& k, const AssemblyState& st, const std::string& a, const std::string& b,
                                  const std::string& kind) {
    if (const auto s = solver()) return s->flexMeasure(k, st, a, b, kind);
    return std::nullopt;
}

}

}
