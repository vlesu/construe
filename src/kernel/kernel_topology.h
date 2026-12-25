// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/queries.h"
#include "kernel/shape.h"

#include <utility>
#include <vector>

namespace construe::kernel {

class KernelTopology {
public:

    virtual Counts counts(const Shape& s) const = 0;
    virtual std::vector<int> solidFaces(const Shape& s, int solid) const = 0;
    virtual std::vector<int> faceEdges(const Shape& s, int face) const = 0;
    virtual std::pair<int, int> edgeFaces(const Shape& s, int edge) const = 0;
    virtual std::pair<int, int> edgeVertices(const Shape& s, int edge) const = 0;
    virtual std::vector<int> vertexFaces(const Shape& s, int vertex) const = 0;
    virtual std::vector<int> vertexEdges(const Shape& s, int vertex) const = 0;

protected:
    ~KernelTopology() = default;
};

CONSTRUE_KERNEL_API const KernelTopology& topology(const Kernel& k);

}
