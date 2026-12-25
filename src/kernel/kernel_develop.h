// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "kernel/develop.h"
#include "kernel/history.h"
#include "kernel/kernel_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/profile.h"
#include "kernel/shape.h"

#include <string>
#include <vector>

namespace construe::kernel {

class CONSTRUE_KERNEL_API KernelDevelop {
public:

    virtual Result<OpResult> developedSolid(const DevelopedSpec& spec, const Cancel* cancel = nullptr) const;
    virtual Result<Developability> faceDevelopability(const Shape& s, int face) const;
    virtual Result<std::vector<DevelopedSection>> sectionCurvesOnFace(const Shape& tool, const DevelopMap& map, const Profile& region,
                                                                   const Cancel* cancel = nullptr) const;
    virtual Result<RuledDevelopment> developRuled(const Shape& s, int face, double tol, const Cancel* cancel = nullptr) const;
    virtual Result<OpResult> splitFace(const Shape& s, int face, const std::vector<Segment3>& cuts, const Cancel* cancel = nullptr) const;

protected:
    ~KernelDevelop() = default;
};

CONSTRUE_KERNEL_API const KernelDevelop& develop(const Kernel& k);

}
