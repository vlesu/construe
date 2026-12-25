// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "drawing_views/build.h"
#include "drawing_views/compose_memo.h"
#include "kernel/kernel_fwd.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "base_geom/math.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace construe::api_drawing {

inline constexpr size_t DRAWING_PROJECTION_CACHE_MAX = 64;
inline constexpr size_t DRAWING_BODY_PROJECTION_CACHE_MAX = 4096;
inline constexpr size_t DRAWING_SECTION_CACHE_MAX = 32;
inline constexpr size_t DRAWING_BODY_KEY_MEMO_MAX = 1024;
inline constexpr size_t DRAWING_PARALLEL_MAX = 4;
inline constexpr int DRAWING_PRECOMPUTE_ROUNDS = 4;

size_t drawingThreads();
void setDrawingThreads(size_t n);

struct BodyKey {
    uint64_t hash = 0, size = 0;
    bool operator==(const BodyKey& o) const { return hash == o.hash && size == o.size; }
};
uint64_t fnv1a64(const std::string& bytes);

class ProjectionCache {
public:
    struct PlacedKey {
        BodyKey body;
        std::array<double, 9> r{};
        Vec3 t = Vec3::Zero();
    };
    struct Key {
        std::vector<PlacedKey> bodies;
        kernel::ViewDirection view;
        double chordTol = 0;
        bool body = false;
        bool operator==(const Key& o) const;
    };
    using Value = std::shared_ptr<const kernel::HlrProjection>;
    explicit ProjectionCache(size_t maxEntries = DRAWING_PROJECTION_CACHE_MAX, size_t maxSections = DRAWING_SECTION_CACHE_MAX)
        : max_(maxEntries), maxSections_(maxSections) {}

    std::optional<BodyKey> bodyKey(const kernel::Kernel& k, const kernel::Shape& s);
    std::optional<Key> makeKey(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies, const kernel::ViewDirection& view,
                               double chordTol);

    Value get(const Key& k);
    void put(Key k, Value v);
    BBox3 bodyBox(const kernel::Kernel& k, const kernel::Shape& s);
    size_t bodyProjectionsSize() const;
    void clear();
    void copyEntriesOf(const ProjectionCache& src);
    std::vector<std::pair<Key, Value>> entries() const;
    size_t size() const;
    uint64_t generation() const;

    struct SectionKey {
        Key key;
        Point3 origin = Point3::Zero();
        std::vector<double> tools;
        bool operator==(const SectionKey& o) const { return origin == o.origin && tools == o.tools && key == o.key; }
    };
    using SectionValue = std::shared_ptr<const kernel::SectionCut>;
    SectionValue getSection(const SectionKey& k);
    void putSection(SectionKey k, SectionValue v);
    size_t sectionSize() const;

    void countProjection();
    void countSection();
    void countBodyProjection();
    std::map<std::string, int> stats() const;
    void setComputeHookForTest(std::function<void(bool section)> hook);
    void beforeCompute(bool section) const;
    void setByBodies(bool on) { byBodies_ = on; }
    bool byBodies() const { return byBodies_; }
    drawing::ComposeMemo& memo() { return *memoBuild_; }

private:
    std::unique_ptr<drawing::ComposeMemo> memoBuild_ = drawing::makeComposeMemo();
    size_t max_, maxSections_;
    mutable std::mutex mu_;
    std::list<std::pair<Key, Value>> lru_;
    std::list<std::pair<Key, Value>> bodyLru_;
    std::unordered_multimap<uint64_t, std::list<std::pair<Key, Value>>::iterator> bodyIndex_;
    std::map<const kernel::ShapeData*, std::pair<std::weak_ptr<const kernel::ShapeData>, BBox3>> boxes_;
    std::list<std::pair<SectionKey, SectionValue>> sections_;
    std::map<const kernel::ShapeData*, std::pair<std::weak_ptr<const kernel::ShapeData>, BodyKey>> memo_;
    int projections_ = 0, sectionCuts_ = 0, bodyProjections_ = 0;
    std::function<void(bool)> computeHook_;
    uint64_t generation_ = 0;
    std::atomic<bool> byBodies_{true};
};

}
