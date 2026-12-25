// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <memory>

namespace construe::kernel {

struct ShapeData {
    virtual ~ShapeData() = default;
};

class Shape {
public:
    Shape() = default;
    explicit Shape(std::shared_ptr<const ShapeData> d) : d_(std::move(d)) {}
    const ShapeData* data() const { return d_.get(); }
    bool null() const { return !d_; }
    bool operator==(const Shape& o) const { return d_ == o.d_; }
    std::weak_ptr<const ShapeData> weak() const { return d_; }

private:
    std::shared_ptr<const ShapeData> d_;
};

}
