// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/model_lookup.h"
#include "drawing_views/body_projection.h"
#include "api_drawing/projection_cache.h"
#include "base_util/files.h"
#include "drawing_annotate/compose.h"
#include "drawing_annotate/cut_sheet.h"
#include "drawing_annotate/dimensioning.h"
#include "drawing_annotate/frame.h"
#include "drawing_annotate/specs.h"
#include "drawing_annotate/tables.h"
#include "drawing_annotate/view_objects.h"
#include "drawing_annotate/welding.h"
#include "drawing_views/sheet_views.h"
#include "font/font.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_hlr_select.h"
#include "kernel/kernel_projection.h"
#include "appearance/look.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::api_drawing {

using namespace construe::api;

class SessionModels final : public drawing::ModelProvider {
public:
    using Models = std::map<std::string, regen::DrawingModel>;
    struct Request {
        bool section = false;
        std::vector<kernel::PlacedShape> bodies;
        kernel::ViewDirection view;
        Point3 origin = Point3::Zero();
        kernel::HlrParams params;
        std::optional<ProjectionCache::Key> key;
        std::vector<drawing::CutGroup> tools;
        std::vector<double> toolKey;
        bool body = false;
    };
    SessionModels(const kernel::Kernel& k, std::shared_ptr<const Models> models, std::string self, ProjectionCache& cache, bool compute,
                  const Cancel* cancel, const regen::LinkMap* links = nullptr, std::vector<Request>* misses = nullptr)
        : k_(k), models_(std::move(models)), self_(std::move(self)), cache_(cache), compute_(compute), cancel_(cancel), links_(links),
          misses_(misses) {}

    Result<regen::StatePtr> model(const std::string& file, const std::string& element) const override {
        auto m = find(file, element);
        if (!m) return m.error();
        return (*m)->state;
    }
    Result<std::vector<kernel::PlacedShape>> modelBodies(const std::string& file, const std::string& element) const override {
        auto m = find(file, element);
        if (!m) return m.error();
        return (*m)->bodies;
    }
    std::vector<std::string> modelColors(const std::string& file, const std::string& element) const override {
        auto m = find(file, element);
        if (!m) return {};
        return (*m)->colors;
    }
    std::shared_ptr<const appearance::Looks> modelAppearances(const std::string& file, const std::string& element) const override {
        auto m = find(file, element);
        if (!m) return nullptr;
        return (*m)->looks;
    }
    std::vector<std::string> modelHatches(const std::string& file, const std::string& element) const override {
        auto m = find(file, element);
        if (!m) return {};
        return (*m)->hatches;
    }
    std::vector<std::string> modelPartKeys(const std::string& file, const std::string& element) const override {
        auto m = find(file, element);
        if (!m) return {};
        return (*m)->partKeys;
    }
    std::vector<std::string> modelBodyInstances(const std::string& file, const std::string& element) const override {
        auto m = find(file, element);
        if (!m) return {};
        return (*m)->bodyInstances;
    }
    std::vector<std::string> modelWeldHosts(const std::string& file, const std::string& element) const override {
        auto m = find(file, element);
        if (!m) return {};
        return (*m)->weldHosts;
    }
    std::vector<regen::DrawingWeld> modelWelds(const std::string& file, const std::string& element) const override {
        auto m = find(file, element);
        if (!m) return {};
        return (*m)->welds;
    }
    std::vector<regen::OmittedAxis> modelOmittedAxes(const std::string& file, const std::string& element) const override {
        auto m = find(file, element);
        if (!m) return {};
        return (*m)->omittedAxes;
    }
    std::vector<regen::DrawingCutFace> modelCutFaces(const std::string& file, const std::string& element) const override {
        auto m = find(file, element);
        if (!m) return {};
        return (*m)->cutFaces;
    }
    Result<std::shared_ptr<const kernel::HlrProjection>> projection(const std::vector<kernel::PlacedShape>& bodies,
                                                                   const kernel::ViewDirection& view,
                                                                   const kernel::HlrParams& params) const override {
        auto key = cache_.makeKey(k_, bodies, view, params.chordTol);
        if (key)
            if (auto hit = cache_.get(*key)) return hit;
        if (key && bodies.size() > 1 && cache_.byBodies() && kernel::hlrSelectOps(k_)) {
            auto r = byBodies(bodies, view, params, *key);
            if (r || r.error().code == drawing::VIEW_PENDING) return r;
        }
        if (misses_) {
            misses_->push_back({false, bodies, view, Point3::Zero(), params, key, {}, {}});
            return Error(drawing::VIEW_PENDING);
        }
        if (!compute_ || cancelled(cancel_)) return Error(drawing::VIEW_PENDING);
        return computeProjection(k_, cache_, bodies, view, params, key, cancel_);
    }
    Result<std::shared_ptr<const kernel::HlrProjection>> byBodies(const std::vector<kernel::PlacedShape>& bodies, const kernel::ViewDirection& view,
                                                                 const kernel::HlrParams& params, const ProjectionCache::Key& viewKey) const {
        std::vector<drawing::ViewFrame> frames;
        for (const auto& b : bodies) frames.push_back(drawing::viewFrame(cache_.bodyBox(k_, b.shape), b.motion, view));
        const auto scenes = drawing::bodyScenes(frames);
        std::vector<std::shared_ptr<const kernel::HlrProjection>> parts(bodies.size());
        bool missing = false;
        for (size_t i = 0; i < scenes.size(); ++i) {
            ProjectionCache::Key key = viewKey;
            key.bodies.clear();
            key.body = true;
            std::vector<kernel::PlacedShape> scene;
            for (int j : scenes[i]) {
                scene.push_back(bodies[size_t(j)]);
                key.bodies.push_back(viewKey.bodies[size_t(j)]);
            }
            if (auto hit = cache_.get(key)) {
                parts[i] = hit;
                continue;
            }
            if (misses_) {
                Request q{false, std::move(scene), view, Point3::Zero(), params, key, {}, {}};
                q.body = true;
                misses_->push_back(std::move(q));
                missing = true;
                continue;
            }
            if (!compute_ || cancelled(cancel_)) return Error(drawing::VIEW_PENDING);
            auto r = computeBodyProjection(k_, cache_, scene, view, params, key, cancel_);
            if (!r) return r.error();
            parts[i] = *r;
        }
        if (missing) return Error(drawing::VIEW_PENDING);
        auto v = std::make_shared<const kernel::HlrProjection>(drawing::assembleProjection(parts));
        cache_.put(viewKey, v);
        return v;
    }
    static Result<std::shared_ptr<const kernel::HlrProjection>> computeBodyProjection(const kernel::Kernel& k, ProjectionCache& cache,
                                                                                    const std::vector<kernel::PlacedShape>& scene,
                                                                                    const kernel::ViewDirection& view,
                                                                                    const kernel::HlrParams& params,
                                                                                    const std::optional<ProjectionCache::Key>& key,
                                                                                    const Cancel* cancel) {
        cache.beforeCompute(false);
        auto r = kernel::hiddenLineProjectionOf(k, scene, {0}, view, params, cancel);
        if (!r && r.error().code == "KERNEL_CANCELLED") return Error(drawing::VIEW_PENDING);
        cache.countProjection();
        cache.countBodyProjection();
        if (!r) return r.error();
        auto v = std::make_shared<const kernel::HlrProjection>(std::move(*r));
        if (key) cache.put(*key, v);
        return v;
    }
    Result<std::shared_ptr<const kernel::SectionCut>> sectionCut(const std::vector<kernel::PlacedShape>& bodies,
                                                                const kernel::ViewDirection& view, const Point3& origin,
                                                                const kernel::HlrParams& params) const override {
        auto key = cache_.makeKey(k_, bodies, view, params.chordTol);
        if (key)
            if (auto hit = cache_.getSection({*key, origin, {}})) return hit;
        if (misses_) {
            misses_->push_back({true, bodies, view, origin, params, key, {}, {}});
            return Error(drawing::VIEW_PENDING);
        }
        if (!compute_ || cancelled(cancel_)) return Error(drawing::VIEW_PENDING);
        return computeSection(k_, cache_, bodies, view, origin, params, key, cancel_);
    }
    Result<std::shared_ptr<const kernel::SectionCut>> toolCut(const std::vector<kernel::PlacedShape>& bodies,
                                                             const kernel::ViewDirection& view, const std::vector<drawing::CutGroup>& tools,
                                                             const kernel::HlrParams& params) const override {
        auto key = cache_.makeKey(k_, bodies, view, params.chordTol);
        const auto tk = toolsKey(tools);
        if (key)
            if (auto hit = cache_.getSection({*key, Point3::Zero(), tk})) return hit;
        if (misses_) {
            misses_->push_back({true, bodies, view, Point3::Zero(), params, key, tools, tk});
            return Error(drawing::VIEW_PENDING);
        }
        if (!compute_ || cancelled(cancel_)) return Error(drawing::VIEW_PENDING);
        return computeToolCut(k_, cache_, bodies, view, tools, key, cancel_);
    }
    static std::vector<double> toolsKey(const std::vector<drawing::CutGroup>& groups) {
        std::vector<double> o;
        for (const auto& g : groups) {
            o.push_back(double(g.tools.size()));
            o.insert(o.end(), g.motion.r.begin(), g.motion.r.end());
            o.insert(o.end(), {g.motion.t.x(), g.motion.t.y(), g.motion.t.z()});
            for (const auto& t : g.tools) {
                for (const Vec3& v : {Vec3(t.plane.origin), t.plane.x, t.plane.y, t.plane.normal}) o.insert(o.end(), {v.x(), v.y(), v.z()});
                o.insert(o.end(), {t.symmetric ? 1.0 : 0.0, t.depth, t.cap ? 1.0 : 0.0, double(t.polygon.size())});
                for (const auto& q : t.polygon) o.insert(o.end(), {q.x(), q.y()});
            }
        }
        return o;
    }
    static Result<std::shared_ptr<const kernel::SectionCut>> computeToolCut(const kernel::Kernel& k, ProjectionCache& cache,
                                                                           const std::vector<kernel::PlacedShape>& bodies,
                                                                           const kernel::ViewDirection& view,
                                                                           const std::vector<drawing::CutGroup>& tools,
                                                                           const std::optional<ProjectionCache::Key>& key,
                                                                           const Cancel* cancel) {
        cache.beforeCompute(true);
        auto r = drawing::computeToolCut(k, bodies, view, tools, cancel);
        if (!r && r.error().code == "KERNEL_CANCELLED") return Error(drawing::VIEW_PENDING);
        cache.countSection();
        if (!r) return r.error();
        auto v = std::make_shared<const kernel::SectionCut>(std::move(*r));
        if (key) cache.putSection({*key, Point3::Zero(), toolsKey(tools)}, v);
        return v;
    }
    static Result<std::shared_ptr<const kernel::HlrProjection>> computeProjection(const kernel::Kernel& k, ProjectionCache& cache,
                                                                                const std::vector<kernel::PlacedShape>& bodies,
                                                                                const kernel::ViewDirection& view,
                                                                                const kernel::HlrParams& params,
                                                                                const std::optional<ProjectionCache::Key>& key,
                                                                                const Cancel* cancel) {
        cache.beforeCompute(false);
        auto r = kernel::projection(k).hiddenLineProjection(bodies, view, params, cancel);
        if (!r && r.error().code == "KERNEL_CANCELLED") return Error(drawing::VIEW_PENDING);
        cache.countProjection();
        if (!r) return r.error();
        auto v = std::make_shared<const kernel::HlrProjection>(std::move(*r));
        if (key) cache.put(*key, v);
        return v;
    }
    static Result<std::shared_ptr<const kernel::SectionCut>> computeSection(const kernel::Kernel& k, ProjectionCache& cache,
                                                                           const std::vector<kernel::PlacedShape>& bodies,
                                                                           const kernel::ViewDirection& view, const Point3& origin,
                                                                           const kernel::HlrParams& params,
                                                                           const std::optional<ProjectionCache::Key>& key,
                                                                           const Cancel* cancel) {
        cache.beforeCompute(true);
        auto r = kernel::projection(k).sectionCut(bodies, view, origin, params, cancel);
        if (!r && r.error().code == "KERNEL_CANCELLED") return Error(drawing::VIEW_PENDING);
        cache.countSection();
        if (!r) return r.error();
        auto v = std::make_shared<const kernel::SectionCut>(std::move(*r));
        if (key) cache.putSection({*key, origin, {}}, v);
        return v;
    }
    const kernel::Kernel& kernel() const override { return k_; }
    drawing::ComposeMemo* memo() const override { return &cache_.memo(); }
    const doc::Document* linkedDocument(const std::string& file) const override {
        if (file.empty()) return nullptr;
        return api::linkedDocument(links_, regen::linkPath(regen::parentDir(self_), file));
    }
    std::string selfFileName() const override { return self_.empty() ? std::string() : fileNameU8(self_); }
    std::vector<std::pair<std::string, const doc::Document*>> folderDocuments() const override {
        return api::folderDocuments(links_, self_);
    }
    regen::AssemblyPtr modelAssembly(const std::string& file, const std::string& element) const override {
        auto m = find(file, element);
        return m ? (*m)->assembly : nullptr;
    }

private:
    Result<const regen::DrawingModel*> find(const std::string& file, const std::string& element) const {
        if (!models_) return Error(drawing::VIEW_PENDING);
        const std::string abs = file.empty() ? std::string() : regen::linkPath(regen::parentDir(self_), file);
        const auto it = models_->find(regen::drawingModelKey(abs, element));
        if (it == models_->end()) return Error(drawing::VIEW_PENDING);
        if (it->second.error) return *it->second.error;
        return &it->second;
    }

    const kernel::Kernel& k_;
    std::shared_ptr<const Models> models_;
    std::string self_;
    ProjectionCache& cache_;
    bool compute_;
    const Cancel* cancel_;
    const regen::LinkMap* links_;
    std::vector<Request>* misses_;
};

}
