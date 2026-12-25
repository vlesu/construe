// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/base_geom_export.h"

#include "base_geom/math.h"

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace construe::spline {

inline constexpr int SPLINE_MAX_DEGREE = 25;
inline constexpr int SPLINE_SPAN_SAMPLES = 16;

struct Curve {
    int degree = 3;
    std::vector<Point2> poles;
    std::vector<double> weights;
    std::vector<double> knots;
    std::vector<int> mults;
    bool periodic = false;
};

struct Flat {
    int p = 3;
    std::vector<Point2> P;
    std::vector<double> w;
    std::vector<double> U;
    bool periodic = false;
    double a = 0, b = 1;
    double period() const { return b - a; }
};

CONSTRUE_BASE_GEOM_API Curve bezier(const std::vector<Point2>& poles, const std::vector<double>& weights = {});
CONSTRUE_BASE_GEOM_API std::string validate(const Curve& c);
CONSTRUE_BASE_GEOM_API Flat expand(const Curve& c);
CONSTRUE_BASE_GEOM_API Curve compress(const Flat& f);

CONSTRUE_BASE_GEOM_API double wrap(const Flat& f, double t);
CONSTRUE_BASE_GEOM_API int findSpan(const Flat& f, double t);
CONSTRUE_BASE_GEOM_API void basisDers(const Flat& f, int k, double t, int nd, double ders[3][SPLINE_MAX_DEGREE + 1]);
CONSTRUE_BASE_GEOM_API void derivs(const Flat& f, double t, Point2 out[3]);
CONSTRUE_BASE_GEOM_API Point2 eval(const Flat& f, double t);
CONSTRUE_BASE_GEOM_API int rationalBasis(const Flat& f, double t, double R[SPLINE_MAX_DEGREE + 1]);
CONSTRUE_BASE_GEOM_API double curvature(const Flat& f, double t);
CONSTRUE_BASE_GEOM_API std::vector<double> breaks(const Flat& f);

CONSTRUE_BASE_GEOM_API double closestParam(const Flat& f, const Point2& X);
CONSTRUE_BASE_GEOM_API double closestParamFrom(const Flat& f, const Point2& X, double t0);
CONSTRUE_BASE_GEOM_API Flat insertKnot(const Flat& f, double t);
CONSTRUE_BASE_GEOM_API Flat segment(const Flat& f, double s, double e);
CONSTRUE_BASE_GEOM_API Flat reversed(const Flat& f);
CONSTRUE_BASE_GEOM_API Curve interpolate(const std::vector<Point2>& points);

CONSTRUE_BASE_GEOM_API Curve interpolateClosed(const std::vector<Point2>& points);

struct Edit {
    Curve curve;
    double deviation = 0;
    std::string error;
};
CONSTRUE_BASE_GEOM_API Edit refit(const Flat& src, Curve target);
CONSTRUE_BASE_GEOM_API Edit insertPole(const Curve& c, double t);
CONSTRUE_BASE_GEOM_API Edit deletePole(const Curve& c, int i);
CONSTRUE_BASE_GEOM_API Edit setDegree(const Curve& c, int q);

CONSTRUE_BASE_GEOM_API std::vector<double> greville(const Flat& f);
CONSTRUE_BASE_GEOM_API Point2 offsetPoint(const Flat& f, double t, double d);
CONSTRUE_BASE_GEOM_API Edit offset(const Curve& src, double d, double tol, int maxPoles, double u0 = 0.0, double u1 = 1.0);

CONSTRUE_BASE_GEOM_API std::vector<double> flattenParams(const Flat& f, double tol);
CONSTRUE_BASE_GEOM_API double greenArea(const Flat& f, double s, double e);
CONSTRUE_BASE_GEOM_API double length(const Flat& f, double s, double e);
CONSTRUE_BASE_GEOM_API std::vector<double> roots(const Flat& f, const std::function<double(const Point2&)>& g, double tol);
CONSTRUE_BASE_GEOM_API std::vector<std::pair<double, double>> intersections(const Flat& A, const Flat& B, double tol);
CONSTRUE_BASE_GEOM_API bool selfIntersects(const Flat& f, double tol);

}
