// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_library/api_library_export.h"
#include "base_error/cancel.h"
#include "base_geom/math.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "library/catalog.h"
#include "library/package.h"
#include "library/standards.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::api_library {

inline constexpr double LIB_REC_TOL = 0.02;
inline constexpr double LIB_REC_ABS = 0.1;

struct PrincipalFrame {
    Eigen::Matrix3d axes = Eigen::Matrix3d::Identity();
    Eigen::Vector3d moments = Eigen::Vector3d::Zero();
    int axis = 0;
};
CONSTRUE_API_LIBRARY_API std::optional<PrincipalFrame> principalFrame(const Eigen::Matrix3d& inertia);

struct RowCandidate {
    const library::Package* package = nullptr;
    std::string row;
};

class CONSTRUE_API_LIBRARY_API LibraryCandidates {
public:
    LibraryCandidates(const kernel::Kernel& k, std::shared_ptr<const library::Catalog> catalog, library::StandardFilter standards = {});
    std::optional<std::pair<double, double>> extents(const kernel::Shape& s) const;
    std::vector<RowCandidate> rows(double A, double W) const;
    const kernel::Shape* rowBody(const library::Package& p, const std::string& row, const Cancel* cancel = nullptr);
    bool empty() const { return !catalog_; }

private:
    const kernel::Kernel& k_;
    std::shared_ptr<const library::Catalog> catalog_;
    library::StandardFilter standards_;
    std::map<std::string, std::optional<kernel::Shape>> bodies_;
};

}
