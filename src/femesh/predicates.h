// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/math.h"

namespace construe::femesh::detail {

int orient3d(const Point3& a, const Point3& b, const Point3& c, const Point3& d);

int insphere(const Point3& a, const Point3& b, const Point3& c, const Point3& d, const Point3& e);

}
