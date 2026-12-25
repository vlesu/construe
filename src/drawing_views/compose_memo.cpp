// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/compose_memo.h"

#include "doc/document_io.h"
#include "doc/model.h"

#include <cstdint>
#include <cstdio>

namespace construe::drawing {

std::shared_ptr<const void> ComposeMemoStore::get(const std::string& key) {
    std::lock_guard lk(mu_);
    const auto it = index_.find(key);
    if (it == index_.end()) {
        ++misses_;
        return nullptr;
    }
    ++hits_;
    lru_.splice(lru_.begin(), lru_, it->second);
    return it->second->value;
}

void ComposeMemoStore::put(std::string key, std::shared_ptr<const void> value, std::vector<std::shared_ptr<const void>> keep) {
    std::lock_guard lk(mu_);
    if (const auto it = index_.find(key); it != index_.end()) {
        lru_.erase(it->second);
        index_.erase(it);
    }
    lru_.push_front(Entry{key, std::move(value), std::move(keep)});
    index_[std::move(key)] = lru_.begin();
    while (lru_.size() > max_) {
        index_.erase(lru_.back().key);
        lru_.pop_back();
    }
}

void ComposeMemoStore::clear() {
    std::lock_guard lk(mu_);
    lru_.clear();
    index_.clear();
}

size_t ComposeMemoStore::size() const {
    std::lock_guard lk(mu_);
    return lru_.size();
}

int ComposeMemoStore::hits() const {
    std::lock_guard lk(mu_);
    return hits_;
}

int ComposeMemoStore::misses() const {
    std::lock_guard lk(mu_);
    return misses_;
}

std::string memoAddress(const void* p) { return std::to_string(reinterpret_cast<std::uintptr_t>(p)); }

std::string memoNumbers(std::initializer_list<double> xs) {
    std::string out;
    char buf[32];
    for (double x : xs) {
        std::snprintf(buf, sizeof buf, "%.17g,", x);
        out += buf;
    }
    return out;
}

std::string memoViewChain(const doc::Sheet& sheet, const std::string& viewId) {
    std::string out;
    std::string id = viewId;
    for (int guard = 0; !id.empty() && guard < 64; ++guard) {
        const int vi = sheet.viewIndex(id);
        if (vi < 0) break;
        Json j = doc::viewToJsonValue(sheet.views()[size_t(vi)]);
        j.erase("position");
        j.erase("name");
        out += j.dump();
        out += '\x1E';
        id = sheet.views()[size_t(vi)].parent();
    }
    return out;
}

}
