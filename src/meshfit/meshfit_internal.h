// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "meshfit/meshfit.h"
#include "meshfit/steps.h"
#include "kernel/operation_params.h"

#include <algorithm>
#include <array>
#include <optional>
#include <set>

namespace construe::meshfit {

bool consistent(const FitContext& c, const SurfaceSpec& s, int sign, int t);
bool smoothStep(const FitContext& c, const SurfaceSpec& s, int a, int b);
bool regionConsistent(const FitContext& c, const SurfaceSpec& s, int sign, const std::vector<int>& tris);
int facetSign(const FitContext& c, const SurfaceSpec& s, int t);
std::vector<int> regionVertices(const Topo& t, const std::vector<int>& tris);
int simplicity(Kind k);
double facetDeviation(const FitContext& c, const SurfaceSpec& s, const std::vector<int>& tris);
Result<std::vector<Seg>> segment(const FitContext& c, const Cancel* cancel);

Point3 splinePoint(const kernel::BSplineSurfaceSpec& s, double u, double v, Vec3* su = nullptr, Vec3* sv = nullptr);
void splineClosest(const SurfaceSpec& s, const Point3& p, double* u, double* v);
bool splineRing(const kernel::BSplineSurfaceSpec& s);
bool splineBall(const kernel::BSplineSurfaceSpec& s);
std::optional<SurfaceSpec> fitSplineBall(const FitContext& c, const std::vector<int>& tris);
std::optional<SurfaceSpec> fitSplinePatch(const FitContext& c, const std::vector<int>& tris);
struct SplinePiece {
    SurfaceSpec surface;
    std::vector<int> tris;
};
std::optional<std::vector<SplinePiece>> fitCreasedRing(const FitContext& c, const std::vector<int>& tris);

void snapRegions(const FitContext& c, std::vector<Seg>& regions, bool grid = true);

SurfaceSpec canonical(const SurfaceSpec& s);

enum class Lock { Dir, Axis, AxisAngle };
std::optional<SurfaceSpec> initialSurface(Kind kind, const std::vector<Point3>& pts, const std::vector<Vec3>& nrm);
FitResult refineLocked(const SurfaceSpec& start, const std::vector<Point3>& pts, Lock lock);

}
