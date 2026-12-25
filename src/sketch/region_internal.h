// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/sketch.h"

#include <functional>
#include <vector>

namespace construe::sketch {

Point2 computeInteriorPoint(const Region& region);
std::vector<double> contactTaus(const std::function<double(double)>& g, double tol);

}
