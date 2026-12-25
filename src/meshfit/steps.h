// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_geom/math.h"
#include "kernel/solid_spec.h"
#include "meshfit/meshfit_export.h"
#include "meshfit/solid_fit.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <set>
#include <vector>

namespace construe::meshfit {

inline constexpr double MESHFIT_ABS_TOL = 1e-4;
inline constexpr double MESHFIT_QUANT_REL = 2e-6;
inline constexpr double MESHFIT_MAX_FACET_ANGLE = 0.4;
inline constexpr double MESHFIT_MAX_RADIUS_REL = 100;
inline constexpr double MESHFIT_MAX_STEP_ANGLE = 0.6;
inline constexpr double MESHFIT_MAX_SAGITTA_REL = 0.01;
inline constexpr size_t MESHFIT_LM_MAX_POINTS = 4000;
inline constexpr int MESHFIT_LM_MAX_ITER = 100;
inline constexpr size_t MESHFIT_NEIGHBORHOOD = 40;
inline constexpr size_t MESHFIT_RANSAC_PAIRS = 12;
inline constexpr size_t MESHFIT_RANSAC_CONE_FIRST = 3;
inline constexpr size_t MESHFIT_MAX_UNION_TRIES = 400;
inline constexpr size_t MESHFIT_MAX_SEEDS = 2000;
inline constexpr size_t MESHFIT_MAX_MESH_FACES = 5000;
inline constexpr double MESHFIT_SLIVER_FACTOR = 2;
inline constexpr double MESHFIT_BAND_TANGENT = 0.05;
inline constexpr int MESHFIT_MIN_EXTRA_VERTICES = 3;
inline constexpr double MESHFIT_SNAP_GRID = 1e-3;
inline constexpr double MESHFIT_SNAP_ANGLE = 1e-3;
inline constexpr double MESHFIT_ANGLE_GRID = 0.5;
inline constexpr double MESHFIT_SNAP_CHECK = 3;
inline constexpr double MESHFIT_SNAP_NOISE = 3;
inline constexpr double MESHFIT_SNAP_QUANT_REL = 4e-7;
inline constexpr size_t MESHFIT_INSIDE_CANDIDATES = 200;
inline constexpr double MESHFIT_VERTEX_TOL = 1e-3;
inline constexpr double MESHFIT_SEW_TOL = 1e-4;
inline constexpr double MESHFIT_VOLUME_REL = 0.03;
inline constexpr size_t MESHFIT_CHECK_POINTS = 400;
inline constexpr double MESHFIT_CHECK_DIST = 10;
inline constexpr double MESHFIT_NOISE_FLAT_ANGLE = 0.3;
inline constexpr size_t MESHFIT_NOISE_SAMPLES = 2000;
inline constexpr size_t MESHFIT_NOISE_MIN_POINTS = 12;
inline constexpr size_t MESHFIT_NOISE_MIN_PATCHES = 10;
inline constexpr double MESHFIT_NOISE_MAX_CORR = -0.1;
inline constexpr size_t MESHFIT_NOISE_MIN_CUBIC_POINTS = 19;
inline constexpr double MESHFIT_NOISE_MIN_CUBIC_RATIO = 0.5;
inline constexpr double MESHFIT_NOISE_QUANTILE = 0.9;
inline constexpr double MESHFIT_NOISE_GATE = 10;
inline constexpr double MESHFIT_NOISE_FACTOR = 4;
inline constexpr size_t MESHFIT_SPLINE_MIN_TRIANGLES = 8;
inline constexpr size_t MESHFIT_FREEFORM_MIN_PIECES = 6;
inline constexpr double MESHFIT_SPLINE_MIN_COS = 0.2;
inline constexpr double MESHFIT_SPLINE_MARGIN = 0.1;
inline constexpr double MESHFIT_SPLINE_SMOOTH = 1e-6;
inline constexpr double MESHFIT_SPLINE_RING_SMOOTH = 1e-9;
inline constexpr double MESHFIT_SPLINE_RING_GAP = 1.0471975511965976;
inline constexpr double MESHFIT_SPLINE_CREASE_TURN = 0.7;
inline constexpr int MESHFIT_CREASE_PASSES = 8;
inline constexpr double MESHFIT_SPLINE_CREASE_SNAP = 1e-6;

CONSTRUE_MESHFIT_API Point3 projectToSurface(const SurfaceSpec& s, const Point3& p);
CONSTRUE_MESHFIT_API int parameterCount(Kind k);

struct FitResult {
    bool ok = false;
    SurfaceSpec surface;
    double rms = 0, maxDev = 0;
};

CONSTRUE_MESHFIT_API FitResult fitSurface(Kind kind, const std::vector<Point3>& points, const std::vector<Vec3>& normals);
CONSTRUE_MESHFIT_API FitResult refineSurface(const SurfaceSpec& start, const std::vector<Point3>& points);

struct Topo {
    const Mesh* mesh = nullptr;
    std::vector<std::array<int, 3>> nbr;
    std::vector<Vec3> normal;
    std::vector<double> area;
    std::vector<Point3> centroid;
    double diag = 0, maxCoord = 0;
};
CONSTRUE_MESHFIT_API Topo buildTopo(const Mesh& m);
CONSTRUE_MESHFIT_API double estimateNoise(const Topo& topo);

struct Seg {
    SurfaceSpec surface;
    std::vector<int> tris;
    int sign = 1;
    bool mesh = false;
    bool band = false;
};

struct FitContext {
    const Topo* topo = nullptr;
    double eps = 0;
    bool noisy = false;
    double sagitta = 0;
    double cosFacet = 0;
};

CONSTRUE_MESHFIT_API bool plausible(const FitContext& c, const SurfaceSpec& s, int ref);

template <class R, class Area, class Attach, class Small, class Takes>
bool attachAndMerge(const std::vector<std::array<int, 3>>& nbr, std::vector<int>& regionOf, std::vector<R>& regions,
                    Area area, Attach attach, Small small, Takes takes, bool orEqual) {
    bool changed = false;
    const int n = int(regionOf.size());
    for (int i = 0; i < n; ++i) {
        if (regionOf[size_t(i)] >= 0) continue;
        for (int nb : nbr[size_t(i)]) {
            if (nb < 0 || regionOf[size_t(nb)] < 0) continue;
            if (!attach(regions[size_t(regionOf[size_t(nb)])], i)) continue;
            regionOf[size_t(i)] = regionOf[size_t(nb)];
            changed = true;
            break;
        }
    }
    for (auto& r : regions) r.tris.clear();
    for (int i = 0; i < n; ++i)
        if (regionOf[size_t(i)] >= 0) regions[size_t(regionOf[size_t(i)])].tris.push_back(i);
    for (size_t a = 0; a < regions.size(); ++a) {
        if (regions[a].tris.empty() || !small(regions[a])) continue;
        std::set<int> nbs;
        for (int i : regions[a].tris)
            for (int nb : nbr[size_t(i)])
                if (nb >= 0 && regionOf[size_t(nb)] >= 0 && regionOf[size_t(nb)] != int(a)) nbs.insert(regionOf[size_t(nb)]);
        const double areaA = area(regions[a].tris);
        for (int b : nbs) {
            R& rb = regions[size_t(b)];
            if (rb.tris.empty()) continue;
            const double areaB = area(rb.tris);
            if (orEqual ? areaB < areaA : areaB <= areaA) continue;
            if (!takes(rb, regions[a])) continue;
            for (int i : regions[a].tris) regionOf[size_t(i)] = b;
            rb.tris.insert(rb.tris.end(), regions[a].tris.begin(), regions[a].tris.end());
            std::sort(rb.tris.begin(), rb.tris.end());
            regions[a].tris.clear();
            changed = true;
            break;
        }
    }
    return changed;
}

CONSTRUE_MESHFIT_API Result<kernel::SolidSpec> buildSolidSpec(const FitContext& c, const std::vector<Seg>& regions);

}
