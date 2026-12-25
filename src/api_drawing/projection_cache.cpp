// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_drawing/projection_cache.h"
#include "kernel/kernel_exchange.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_measure.h"

#include <bit>

namespace construe::api_drawing {

uint64_t fnv1a64(const std::string& bytes) {
    uint64_t h = 14695981039346656037ull;
    for (const unsigned char c : bytes) {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h;
}

namespace {

uint64_t keyHash(const ProjectionCache::Key& k) {
    uint64_t h = 14695981039346656037ull;
    auto mix = [&](uint64_t v) {
        h ^= v;
        h *= 1099511628211ull;
    };
    auto num = [&](double v) { mix(std::bit_cast<uint64_t>(v)); };
    for (const auto& b : k.bodies) {
        mix(b.body.hash);
        mix(b.body.size);
        for (double v : b.r) num(v);
        num(b.t.x()), num(b.t.y()), num(b.t.z());
    }
    num(k.view.toViewer.x()), num(k.view.toViewer.y()), num(k.view.toViewer.z());
    num(k.view.up.x()), num(k.view.up.y()), num(k.view.up.z());
    num(k.chordTol);
    return h;
}

}

bool ProjectionCache::Key::operator==(const Key& o) const {
    if (body != o.body || bodies.size() != o.bodies.size() || chordTol != o.chordTol || view.toViewer != o.view.toViewer || view.up != o.view.up)
        return false;
    for (size_t i = 0; i < bodies.size(); ++i) {
        const auto &a = bodies[i], &b = o.bodies[i];
        if (!(a.body == b.body) || a.r != b.r || a.t != b.t) return false;
    }
    return true;
}

std::optional<BodyKey> ProjectionCache::bodyKey(const kernel::Kernel& k, const kernel::Shape& s) {
    if (s.null()) return BodyKey{};
    {
        std::lock_guard lk(mu_);
        const auto it = memo_.find(s.data());
        if (it != memo_.end() && it->second.first.lock().get() == s.data()) return it->second.second;
    }
    auto blob = kernel::exchange(k).shapesToBlob({s});
    if (!blob) return std::nullopt;
    if (auto back = kernel::exchange(k).shapesFromBlob(*blob); back && back->size() == 1)
        if (auto again = kernel::exchange(k).shapesToBlob({back->front()})) blob = std::move(again);
    const BodyKey key{fnv1a64(*blob), uint64_t(blob->size())};
    std::lock_guard lk(mu_);
    if (memo_.size() >= DRAWING_BODY_KEY_MEMO_MAX) std::erase_if(memo_, [](const auto& e) { return e.second.first.expired(); });
    if (memo_.size() >= DRAWING_BODY_KEY_MEMO_MAX) memo_.clear();
    memo_[s.data()] = {s.weak(), key};
    return key;
}

std::optional<ProjectionCache::Key> ProjectionCache::makeKey(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                                                             const kernel::ViewDirection& view, double chordTol) {
    Key key;
    key.view = view;
    key.chordTol = chordTol;
    for (const auto& b : bodies) {
        auto bk = bodyKey(k, b.shape);
        if (!bk) return std::nullopt;
        key.bodies.push_back({*bk, b.motion.r, b.motion.t});
    }
    return key;
}

BBox3 ProjectionCache::bodyBox(const kernel::Kernel& k, const kernel::Shape& s) {
    if (s.null()) return BBox3();
    {
        std::lock_guard lk(mu_);
        const auto it = boxes_.find(s.data());
        if (it != boxes_.end() && it->second.first.lock().get() == s.data()) return it->second.second;
    }
    const BBox3 box = kernel::measure(k).bbox(s);
    std::lock_guard lk(mu_);
    if (boxes_.size() >= DRAWING_BODY_KEY_MEMO_MAX) std::erase_if(boxes_, [](const auto& e) { return e.second.first.expired(); });
    if (boxes_.size() >= DRAWING_BODY_KEY_MEMO_MAX) boxes_.clear();
    boxes_[s.data()] = {s.weak(), box};
    return box;
}

size_t ProjectionCache::bodyProjectionsSize() const {
    std::lock_guard lk(mu_);
    return bodyLru_.size();
}

ProjectionCache::Value ProjectionCache::get(const Key& k) {
    std::lock_guard lk(mu_);
    if (k.body) {
        const auto [b, e] = bodyIndex_.equal_range(keyHash(k));
        for (auto it = b; it != e; ++it)
            if (it->second->first == k) {
                bodyLru_.splice(bodyLru_.begin(), bodyLru_, it->second);
                return bodyLru_.front().second;
            }
        return nullptr;
    }
    for (auto it = lru_.begin(); it != lru_.end(); ++it)
        if (it->first == k) {
            lru_.splice(lru_.begin(), lru_, it);
            return lru_.front().second;
        }
    return nullptr;
}

void ProjectionCache::put(Key k, Value v) {
    std::lock_guard lk(mu_);
    if (k.body) {
        const uint64_t h = keyHash(k);
        const auto [b, e] = bodyIndex_.equal_range(h);
        for (auto it = b; it != e; ++it)
            if (it->second->first == k) {
                bodyLru_.erase(it->second);
                bodyIndex_.erase(it);
                break;
            }
        bodyLru_.emplace_front(std::move(k), std::move(v));
        bodyIndex_.emplace(h, bodyLru_.begin());
        while (bodyLru_.size() > DRAWING_BODY_PROJECTION_CACHE_MAX) {
            const auto last = std::prev(bodyLru_.end());
            const auto [lb, le] = bodyIndex_.equal_range(keyHash(last->first));
            for (auto it = lb; it != le; ++it)
                if (it->second == last) {
                    bodyIndex_.erase(it);
                    break;
                }
            bodyLru_.pop_back();
        }
        ++generation_;
        return;
    }
    for (auto it = lru_.begin(); it != lru_.end(); ++it)
        if (it->first == k) {
            lru_.erase(it);
            break;
        }
    lru_.emplace_front(std::move(k), std::move(v));
    while (lru_.size() > max_) lru_.pop_back();
    ++generation_;
}

uint64_t ProjectionCache::generation() const {
    std::lock_guard lk(mu_);
    return generation_;
}

std::vector<std::pair<ProjectionCache::Key, ProjectionCache::Value>> ProjectionCache::entries() const {
    std::lock_guard lk(mu_);
    return {lru_.begin(), lru_.end()};
}

void ProjectionCache::copyEntriesOf(const ProjectionCache& src) {
    if (&src == this) return;
    std::scoped_lock lk(mu_, src.mu_);
    lru_ = src.lru_;
    sections_ = src.sections_;
    memo_ = src.memo_;
    boxes_ = src.boxes_;
    bodyLru_ = src.bodyLru_;
    bodyIndex_.clear();
    for (auto it = bodyLru_.begin(); it != bodyLru_.end(); ++it) bodyIndex_.emplace(keyHash(it->first), it);
    ++generation_;
}

void ProjectionCache::clear() {
    std::lock_guard lk(mu_);
    lru_.clear();
    sections_.clear();
    memo_.clear();
    boxes_.clear();
    bodyLru_.clear();
    bodyIndex_.clear();
    ++generation_;
    memoBuild_->clear();
}

ProjectionCache::SectionValue ProjectionCache::getSection(const SectionKey& k) {
    std::lock_guard lk(mu_);
    for (auto it = sections_.begin(); it != sections_.end(); ++it)
        if (it->first == k) {
            sections_.splice(sections_.begin(), sections_, it);
            return sections_.front().second;
        }
    return nullptr;
}

void ProjectionCache::putSection(SectionKey k, SectionValue v) {
    std::lock_guard lk(mu_);
    for (auto it = sections_.begin(); it != sections_.end(); ++it)
        if (it->first == k) {
            sections_.erase(it);
            break;
        }
    sections_.emplace_front(std::move(k), std::move(v));
    while (sections_.size() > maxSections_) sections_.pop_back();
    ++generation_;
}

size_t ProjectionCache::sectionSize() const {
    std::lock_guard lk(mu_);
    return sections_.size();
}

size_t ProjectionCache::size() const {
    std::lock_guard lk(mu_);
    return lru_.size();
}

void ProjectionCache::countProjection() {
    std::lock_guard lk(mu_);
    ++projections_;
}

void ProjectionCache::countBodyProjection() {
    std::lock_guard lk(mu_);
    ++bodyProjections_;
}

void ProjectionCache::countSection() {
    std::lock_guard lk(mu_);
    ++sectionCuts_;
}

void ProjectionCache::setComputeHookForTest(std::function<void(bool section)> hook) {
    std::lock_guard lk(mu_);
    computeHook_ = std::move(hook);
}

void ProjectionCache::beforeCompute(bool section) const {
    std::function<void(bool)> hook;
    {
        std::lock_guard lk(mu_);
        hook = computeHook_;
    }
    if (hook) hook(section);
}

std::map<std::string, int> ProjectionCache::stats() const {
    std::lock_guard lk(mu_);
    return {{"projections", projections_}, {"sections", sectionCuts_}, {"bodyProjections", bodyProjections_}};
}

}
