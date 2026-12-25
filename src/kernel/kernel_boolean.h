// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "kernel/history.h"
#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/operation_params.h"
#include "kernel/shape.h"

#include <string>
#include <utility>
#include <vector>

namespace construe::kernel {

class CONSTRUE_KERNEL_API KernelBoolean {
public:

    virtual Result<OpResult> boolean(BoolKind kind, const Shape& target, const Shape& tool,
                                     const Cancel* cancel = nullptr) const = 0;
    virtual Result<OpResult> fillet(const Shape& body, const std::vector<EdgeRef>& edges, double radius,
                                    const Cancel* cancel = nullptr) const = 0;
    virtual Result<OpResult> chamfer(const Shape& body, const std::vector<EdgeRef>& edges, double distance,
                                     const Cancel* cancel = nullptr) const = 0;
    virtual Result<OpResult> removeFaces(const Shape& body, const std::vector<int>& faces, const Cancel* cancel = nullptr) const = 0;
    virtual Result<FaceBlend> faceBlendTool(const Shape& body, const std::vector<int>& faces1, const std::vector<int>& faces2,
                                            double radius, const Cancel* cancel = nullptr, int corner = 0) const;
    virtual Result<OpResult> knurlCut(const Shape& target, const Shape& tools, const KnurlSpec& spec, const Cancel* cancel = nullptr) const;
    virtual Result<FaceBlend> edgeBlendTool(const Shape& body, int edge, const std::vector<std::pair<double, double>>& law,
                                            bool chamfer, const Cancel* cancel = nullptr) const;
    virtual Result<std::vector<std::pair<double, double>>> edgeBlendLimits(const Shape& body, int edge, double size, int samples,
                                                                           bool chamfer, const Cancel* cancel = nullptr) const;
    virtual Result<FaceBlend> fullRoundTool(const Shape& body, int spine, int side1, int side2, int middle,
                                            const Cancel* cancel = nullptr) const;
    virtual OpResult combine(const std::vector<Shape>& shapes) const = 0;
    virtual std::vector<std::pair<Shape, std::vector<int>>> components(const Shape& s) const = 0;

protected:
    ~KernelBoolean() = default;
};

CONSTRUE_KERNEL_API const KernelBoolean& booleans(const Kernel& k);

}
