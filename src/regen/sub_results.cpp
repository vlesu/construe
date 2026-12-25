// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/sub_results.h"

#include "regen/constants.h"

#include <cstring>

namespace construe::regen {

std::shared_ptr<const void> SubResults::find(uint64_t key) {
    auto it = index_.find(key);
    if (it == index_.end()) return nullptr;
    lru_.splice(lru_.begin(), lru_, it->second);
    return it->second->second;
}

std::shared_ptr<const void> SubResults::peek(uint64_t key) const {
    auto it = index_.find(key);
    return it == index_.end() ? nullptr : it->second->second;
}

void SubResults::put(uint64_t key, std::shared_ptr<const void> v) {
    if (auto it = index_.find(key); it != index_.end()) {
        it->second->second = std::move(v);
        lru_.splice(lru_.begin(), lru_, it->second);
        return;
    }
    lru_.emplace_front(key, std::move(v));
    index_[key] = lru_.begin();
    while (lru_.size() > SUB_CACHE_MAX_ENTRIES) {
        index_.erase(lru_.back().first);
        lru_.pop_back();
    }
}

void SubResults::clear() {
    lru_.clear();
    index_.clear();
}

SubContext& subContext() {
    thread_local SubContext c;
    return c;
}

KeyBytes& KeyBytes::add(double v) {
    uint64_t bits = 0;
    std::memcpy(&bits, &v, sizeof bits);
    static const char* hex = "0123456789abcdef";
    char s[16];
    for (int i = 15; i >= 0; --i, bits >>= 4) s[i] = hex[bits & 0xF];
    return add(std::string_view(s, 16));
}

}
