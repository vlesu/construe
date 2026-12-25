// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "sketch/sketch_export.h"

#include "sketch/sketch.h"

#include <vector>

namespace construe::sketch {

CONSTRUE_SKETCH_API std::vector<Point2> loopPolyline(const Loop& loop, double chordTol);

}
