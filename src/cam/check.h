// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "cam/cam_export.h"
#include "cam/library.h"

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_json/json.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"

#include <string>
#include <vector>

namespace construe::cam {

struct Thresholds {
    double deepPocket = 4;
    double thinWall = 1.0;
    double holeDepth = 10;
    double samples = 9;
};

struct Remark {
    std::string code;
    std::string severity = "warning";
    Json values = Json::object();
    std::vector<int> faces;
    std::vector<int> edges;
};

enum class FaceState { Ok, Warning, Bad };

struct CheckResult {
    std::vector<FaceState> faces;
    std::vector<Remark> remarks;
    std::vector<std::string> directions;
};

CONSTRUE_CAM_API std::vector<double> faceReach(const kernel::Kernel& k, const kernel::Shape& body, int face, const std::vector<Vec3>& candidates,
                                             double toolRadius, const Thresholds& t);

CONSTRUE_CAM_API std::vector<std::string> chooseDirections(const kernel::Kernel& k, const kernel::Shape& body, double toolRadius,
                                                           const Thresholds& t, const Cancel* cancel = nullptr);
CONSTRUE_CAM_API Vec3 directionVector(const std::string& name);

CONSTRUE_CAM_API Result<CheckResult> checkMilling(const kernel::Kernel& k, const kernel::Shape& body, const std::vector<std::string>& directions,
                                                  const std::vector<Tool>& tools, const Thresholds& t, const Cancel* cancel = nullptr);

CONSTRUE_CAM_API Result<CheckResult> checkTurning(const kernel::Kernel& k, const kernel::Shape& body, const Point3& origin, const Vec3& axis,
                                                  const std::vector<Tool>& tools, const Thresholds& t, const Cancel* cancel = nullptr);

CONSTRUE_CAM_API const std::vector<double>& drillSeries();

}
