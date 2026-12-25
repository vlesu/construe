// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_geom/math.h"
#include "io_sheet/io_sheet_export.h"

#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace construe::exchange {

enum class VectorKind { Point, Line, Arc, Circle, Ellipse, EllipseArc, Bezier, BSpline, FitSpline, Text };

struct VectorCurve {
    VectorKind kind = VectorKind::Line;
    std::string layer;
    std::vector<Point2> points;
    Point2 center = Point2::Zero();
    double r = 0;
    double rx = 0, ry = 0;
    double angle = 0;
    double a0 = 0, a1 = 0;
    std::vector<double> weights;
    std::vector<double> knots;
    std::vector<int> mults;
    int degree = 0;
    bool periodic = false;
    std::string text;
    double height = 0;
};

struct VectorLayer {
    std::string name;
    bool visible = true;
};

struct VectorDrawing {
    std::vector<VectorCurve> curves;
    std::vector<std::pair<size_t, size_t>> tangents;
    std::vector<VectorLayer> layers;
    double unitMm = 1;
    bool unitsFromFile = false;
    std::map<std::string, int> skipped;
};

CONSTRUE_IO_SHEET_API Result<VectorDrawing> readDxf(const std::string& bytes);
CONSTRUE_IO_SHEET_API Result<VectorDrawing> readSvg(const std::string& bytes);
CONSTRUE_IO_SHEET_API Result<VectorDrawing> readVectorFile(const std::string& path);

CONSTRUE_IO_SHEET_API std::string vectorDxf(const std::vector<VectorCurve>& curves);
CONSTRUE_IO_SHEET_API std::string vectorSvg(const std::vector<VectorCurve>& curves);
CONSTRUE_IO_SHEET_API Status writeVectorFile(const std::string& path, const std::vector<VectorCurve>& curves);

}
