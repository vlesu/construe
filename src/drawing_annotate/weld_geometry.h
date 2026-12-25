// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "drawing_annotate/welding.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "doc/types.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "regen/part_model.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::drawing {

inline constexpr double WELD_CONTACT_TOL = 1e-3;
inline constexpr double WELD_CONTACT_STEP = 1.0;
inline constexpr int WELD_CONTACT_MIN_SAMPLES = 16;
inline constexpr int WELD_CIRCLE_SEGMENTS = 64;
inline constexpr int WELD_CONTACT_REFINE = 30;
inline constexpr double WELD_REFINE_TOL = 1e-7;
inline constexpr double WELD_MIN_PIECE = 0.01;
inline constexpr double WELD_PARALLEL_SIN = 0.17364817766693033;
inline constexpr double WELD_DISPLAY_LEG_MM = 4;
inline constexpr double WELD_BEAD_HALF_MM = 3;
inline constexpr double WELD_BEAD_HEIGHT_MM = 1.5;
inline constexpr double WELD_BEVEL_ONE_DEG = 45;
inline constexpr double WELD_BEVEL_TWO_DEG = 25;
inline constexpr double WELD_SIZE_TOL = 1e-6;

class WeldLines {
public:
    WeldLines(const kernel::Kernel& k, const regen::PartState& s);
    ~WeldLines();
    WeldLines(const WeldLines&) = delete;
    WeldLines& operator=(const WeldLines&) = delete;
    WeldPath path(const Json& weld);
    std::vector<int> contourFaces(int cap, const std::vector<int>& others);

private:
    class Impl;
    Impl* impl_;
};
struct WeldSpots;
WeldSpots weldSpots(const regen::PartState& s, const Json& weld, const kernel::Kernel& k);

WeldBody weldBody(const kernel::Kernel& k, const regen::PartState& s, const WeldPath& path, const std::string& joint,
                  std::optional<double> leg, std::optional<std::pair<double, double>> intermittent = std::nullopt, double shift = 0,
                  int bevel = 0, int sides = 1);
WeldPath weldSecondSide(const kernel::Kernel& k, const regen::PartState& s, const WeldPath& path);
double weldThickness(const kernel::Kernel& k, const regen::PartState& s, int face, const Point3& P);
Point3 weldPieceAt(const WeldPiece& p, double x);
std::vector<Point3> weldSpotCenters(const kernel::Kernel& k, const regen::PartState& s, const Json& weld, std::optional<double> pitch);
std::vector<std::pair<double, double>> weldSections(double s0, double len, double length, double pitch, double from = 0);

struct WeldSpots {
    std::vector<Point3> points;
    std::optional<Error> error;
};

}
