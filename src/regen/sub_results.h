// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_ids/hash.h"

#include <cstdint>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace construe::regen {

class SubResults {
public:
    std::shared_ptr<const void> find(uint64_t key);
    std::shared_ptr<const void> peek(uint64_t key) const;
    void put(uint64_t key, std::shared_ptr<const void> v);
    void clear();
    size_t size() const { return lru_.size(); }

    std::map<std::string, long long> computed;
    long long hits = 0;

private:
    std::list<std::pair<uint64_t, std::shared_ptr<const void>>> lru_;
    std::map<uint64_t, std::list<std::pair<uint64_t, std::shared_ptr<const void>>>::iterator> index_;
};

struct SubStage {
    std::vector<std::pair<uint64_t, std::shared_ptr<const void>>> entries;
    std::map<uint64_t, size_t> index;
    std::map<std::string, long long> computed;
    long long hits = 0;
};

struct SubContext {
    SubResults* cache = nullptr;
    const SubResults* readOnly = nullptr;
    SubStage* stage = nullptr;
    bool speculative = false;
};

SubContext& subContext();

class SubScope {
public:
    explicit SubScope(const SubContext& c) : saved_(subContext()) { subContext() = c; }
    ~SubScope() { subContext() = saved_; }
    SubScope(const SubScope&) = delete;
    SubScope& operator=(const SubScope&) = delete;

private:
    SubContext saved_;
};

inline bool speculative() { return subContext().speculative; }

template <class T, class F>
std::shared_ptr<const T> subResult(const char* kind, uint64_t key, F&& compute) {
    SubContext& c = subContext();
    key = hashCombine(key, std::string_view(kind));
    if (c.stage) {
        if (auto it = c.stage->index.find(key); it != c.stage->index.end()) {
            ++c.stage->hits;
            return std::static_pointer_cast<const T>(c.stage->entries[it->second].second);
        }
        if (c.readOnly)
            if (auto v = c.readOnly->peek(key)) {
                ++c.stage->hits;
                return std::static_pointer_cast<const T>(v);
            }
        std::shared_ptr<const T> v = compute();
        if (!v) return v;
        ++c.stage->computed[kind];
        c.stage->index[key] = c.stage->entries.size();
        c.stage->entries.emplace_back(key, v);
        return v;
    }
    if (c.cache) {
        if (auto v = c.cache->find(key)) {
            ++c.cache->hits;
            return std::static_pointer_cast<const T>(v);
        }
        std::shared_ptr<const T> v = compute();
        if (!v) return v;
        ++c.cache->computed[kind];
        c.cache->put(key, v);
        return v;
    }
    return compute();
}

class KeyBytes {
public:
    KeyBytes& add(std::string_view s) {
        b_ += s;
        b_ += '\x1F';
        return *this;
    }
    KeyBytes& add(double v);
    KeyBytes& add(long long v) { return add(std::string_view(std::to_string(v))); }
    uint64_t hash() const { return hash64(std::string_view(b_)); }

private:
    std::string b_;
};

}
