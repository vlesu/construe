// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/base_geom_export.h"

#include "base_error/error.h"
#include "base_geom/math.h"

#include <functional>
#include <string>
#include <vector>

namespace construe::approx {

inline constexpr int PARAM_INITIAL_SAMPLES = 16;
inline constexpr int PARAM_CURVE_MAX_POINTS = 4000;
inline constexpr int PARAM_SURF_MAX_GRID = 300;
inline constexpr double PARAM_MIN_STEP = 1e-9;
inline constexpr double PARAM_CURVE_TOL = 0.001;
inline constexpr double PARAM_TOL_MIN = 1e-6;
inline constexpr double PARAM_TOL_MAX = 1.0;
inline constexpr double PARAM_CURVE_MIN_LENGTH = 1e-4;
inline constexpr double PARAM_SURF_MIN_AREA = 1e-8;
inline constexpr int PARAM_TABLE_MAX_POINTS = 100000;

struct Curve3 {
    int p = 3;
    std::vector<double> U;
    std::vector<Point3> P;
    bool closed = false;
    double deviation = 0.0;
    double t0() const { return U.front(); }
    double t1() const { return U.back(); }
};

struct Surface3 {
    int pu = 3, pv = 3;
    std::vector<double> Uu, Uv;
    int nu = 0, nv = 0;
    std::vector<Point3> P;
    bool closedU = false, closedV = false;
    double deviation = 0.0;
    const Point3& pole(int i, int j) const { return P[size_t(i) * size_t(nv) + size_t(j)]; }
};

CONSTRUE_BASE_GEOM_API Point3 eval(const Curve3& c, double t);
CONSTRUE_BASE_GEOM_API Point3 eval(const Surface3& s, double u, double v);

using CurveFn = std::function<Result<Point3>(double t)>;
using SurfaceFn = std::function<Result<Point3>(double u, double v)>;

CONSTRUE_BASE_GEOM_API Result<Curve3> approximateCurve(const CurveFn& f, double t0, double t1, double tol);
CONSTRUE_BASE_GEOM_API Result<Surface3> approximateSurface(const SurfaceFn& f, double u0, double u1, double v0, double v1, double tol);

CONSTRUE_BASE_GEOM_API Result<Curve3> interpolatePoints(const std::vector<Point3>& points, const std::vector<double>& params = {});
CONSTRUE_BASE_GEOM_API Result<Curve3> smoothPoints(const std::vector<Point3>& points, double tol);
CONSTRUE_BASE_GEOM_API Result<Surface3> interpolateGrid(const std::vector<std::vector<Point3>>& rows);
CONSTRUE_BASE_GEOM_API Result<Surface3> smoothGrid(const std::vector<std::vector<Point3>>& rows, double tol);

struct PointTable {
    int columns = 0;
    bool header = false;
    std::vector<Point3> points;
    std::vector<double> params;
    std::vector<std::vector<Point3>> rows;
    std::vector<int> lines;
};
CONSTRUE_BASE_GEOM_API Result<PointTable> parsePointTable(const std::string& text, bool grid = false);

}
