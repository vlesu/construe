// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_views/drawing_views_export.h"

#include <cstddef>
#include <initializer_list>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace construe::doc {
struct Sheet;
}
namespace construe::drawing::contract {
class ComposeMemo;
}

namespace construe::drawing {

inline constexpr size_t COMPOSE_MEMO_MAX = 4096;

class CONSTRUE_DRAWING_VIEWS_API ComposeMemoStore {
public:
    explicit ComposeMemoStore(size_t maxEntries = COMPOSE_MEMO_MAX) : max_(maxEntries) {}
    std::shared_ptr<const void> get(const std::string& key);
    void put(std::string key, std::shared_ptr<const void> value, std::vector<std::shared_ptr<const void>> keep);
    void clear();
    size_t size() const;
    int hits() const;
    int misses() const;

    template <class T, class Make>
    std::shared_ptr<const T> getOrMake(const std::string& key, std::vector<std::shared_ptr<const void>> keep, Make&& make) {
        if (auto v = get(key)) return std::static_pointer_cast<const T>(v);
        auto v = std::make_shared<const T>(make());
        put(key, v, std::move(keep));
        return v;
    }

private:
    struct Entry {
        std::string key;
        std::shared_ptr<const void> value;
        std::vector<std::shared_ptr<const void>> keep;
    };
    size_t max_;
    mutable std::mutex mu_;
    std::list<Entry> lru_;
    std::map<std::string, std::list<Entry>::iterator> index_;
    int hits_ = 0, misses_ = 0;
};

CONSTRUE_DRAWING_VIEWS_API ComposeMemoStore* memoStore(contract::ComposeMemo* memo);

CONSTRUE_DRAWING_VIEWS_API std::string memoAddress(const void* p);
CONSTRUE_DRAWING_VIEWS_API std::string memoNumbers(std::initializer_list<double> xs);
CONSTRUE_DRAWING_VIEWS_API std::string memoViewChain(const doc::Sheet& sheet, const std::string& viewId);

}
