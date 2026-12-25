// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "io_mesh/atomic_file.h"
#include "io_mesh/body_mesh.h"
#include "io_mesh/mesh_files.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "base_geom/approx.h"
#include "base_json/json.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "kernel/kernel_fwd.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"

#include <atomic>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace construe::api {

class TessCache {
public:
    struct Key {
        regen::StatePtr state;
        std::string body;
        double chord = 0, angle = 0;
        bool operator<(const Key& o) const {
            return std::make_tuple(state.get(), std::cref(body), chord, angle) < std::make_tuple(o.state.get(), std::cref(o.body), o.chord, o.angle);
        }
    };
    explicit TessCache(size_t maxEntries) : s_(std::make_shared<Store>(maxEntries)) {}
    std::optional<exchange::BodyMesh> get(const Key& k, double acceptChord = 0);
    void put(const Key& k, exchange::BodyMesh mesh);
    void clear();
    size_t size() const;
    std::vector<std::pair<Key, exchange::BodyMesh>> entries() const;
    void counted() { ++s_->computed; }
    int computed() const { return s_->computed; }
    void shareWith(const TessCache& other) { s_ = other.s_; }

private:
    struct Store {
        explicit Store(size_t maxEntries) : max(maxEntries) {}
        size_t max;
        mutable std::mutex mu;
        std::list<std::pair<Key, exchange::BodyMesh>> lru;
        std::map<Key, std::list<std::pair<Key, exchange::BodyMesh>>::iterator> index;
        std::atomic<int> computed{0};
    };
    std::shared_ptr<Store> s_;
};

}
