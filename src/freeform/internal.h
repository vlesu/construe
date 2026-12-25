// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "freeform/freeform.h"

namespace construe::freeform {

Point3 reflect(const Mirror& m, const Point3& p);
std::vector<int> stabilizer(const std::vector<Mirror>& mirrors, const std::string& node);

Point3 evalCurve(const Curve& c, double t);
Point3 evalSurface(const Surface& s, double u, double v);
std::array<Vec3, 6> evalSurfaceDerivs(const Surface& s, double u, double v);

std::map<std::string, double, IdLess> surfaceWeights(const Cage& cage, const std::set<Edge>& sharp, const std::string& key,
                                                     double u, double v, int level);

}
