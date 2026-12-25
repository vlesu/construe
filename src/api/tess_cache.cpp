// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/tess_cache.h"

#include <algorithm>

namespace construe::api {

std::optional<exchange::BodyMesh> TessCache::get(const Key& k, double acceptChord) {
    const std::lock_guard lk(s_->mu);
    auto& index_ = s_->index;
    auto& lru_ = s_->lru;
    auto it = index_.find(k);
    if (acceptChord > 0) {
        const double limit = std::max(acceptChord, k.chord);
        Key lo = k;
        lo.chord = -1;
        for (auto j = index_.lower_bound(lo); j != index_.end() && j->first.state == k.state && j->first.body == k.body; ++j)
            if (j->first.angle == k.angle && j->first.chord <= limit && (it == index_.end() || j->first.chord > it->first.chord)) it = j;
    }
    if (it == index_.end()) return std::nullopt;
    lru_.splice(lru_.begin(), lru_, it->second);
    return it->second->second;
}

void TessCache::put(const Key& k, exchange::BodyMesh mesh) {
    const std::lock_guard lk(s_->mu);
    auto& index_ = s_->index;
    auto& lru_ = s_->lru;
    if (auto it = index_.find(k); it != index_.end()) {
        lru_.erase(it->second);
        index_.erase(it);
    }
    lru_.emplace_front(k, std::move(mesh));
    index_[k] = lru_.begin();
    while (lru_.size() > s_->max) {
        index_.erase(lru_.back().first);
        lru_.pop_back();
    }
}

void TessCache::clear() {
    const std::lock_guard lk(s_->mu);
    s_->lru.clear();
    s_->index.clear();
}

size_t TessCache::size() const {
    const std::lock_guard lk(s_->mu);
    return s_->lru.size();
}

std::vector<std::pair<TessCache::Key, exchange::BodyMesh>> TessCache::entries() const {
    const std::lock_guard lk(s_->mu);
    return {s_->lru.begin(), s_->lru.end()};
}

}
