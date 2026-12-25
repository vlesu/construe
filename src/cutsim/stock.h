// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "cutsim/cutsim_export.h"

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "toolpath/moves.h"
#include "toolpath/tool_shape.h"

#include <array>
#include <string>
#include <utility>
#include <vector>

namespace construe::cutsim {

using Intervals = std::vector<std::pair<double, double>>;

class CONSTRUE_CUTSIM_API Stock {
public:
    Stock() = default;
    static Stock box(const BBox3& b, double step);
    static Result<Stock> fromBody(const kernel::Kernel& k, const kernel::Shape& s, const BBox3& grid, double step, double chord,
                                  const Cancel* cancel = nullptr);

    const BBox3& bounds() const { return box_; }
    double step() const { return step_; }
    std::array<int, 2> rays(int axis) const;
    const Intervals& ray(int axis, int i, int j) const;
    Intervals& ray(int axis, int i, int j);
    Point2 rayCentre(int axis, int i, int j) const;

    double volume() const;
    bool inside(const Point3& p) const;
    Stock moved(const Mat3& R, const Vec3& t) const;
    void cut(const toolpath::ToolShape& tool, const Point3& a, const Point3& b);

private:
    BBox3 box_;
    double step_ = 1;
    std::array<int, 3> n_{0, 0, 0};
    std::array<std::vector<Intervals>, 3> rays_;
};

struct Collision {
    size_t move = 0;
    std::string kind;
    Point3 at = Point3::Zero();
};

class CONSTRUE_CUTSIM_API Simulation {
public:
    Simulation(Stock stock, const toolpath::Toolpath& path, const toolpath::ToolShape& tool, const Point3& start, double chord);
    bool advance(size_t count);
    void run(const Cancel* cancel = nullptr);
    size_t position() const { return next_; }
    size_t size() const { return segments_.size(); }
    size_t currentMove() const;
    Point3 tool() const;
    const Stock& stock() const { return stock_; }
    const std::vector<Collision>& collisions() const { return collisions_; }

private:
    Stock stock_;
    toolpath::ToolShape tool_;
    std::vector<toolpath::Segment> segments_;
    Point3 start_;
    size_t next_ = 0;
    std::vector<Collision> collisions_;
};

struct Deviation {
    Point3 at = Point3::Zero();
    double value = 0;
};
struct Comparison {
    double maxUndercut = 0;
    double maxGouge = 0;
    Point3 undercutAt = Point3::Zero(), gougeAt = Point3::Zero();
    std::vector<Deviation> points;
};
CONSTRUE_CUTSIM_API Comparison compare(const Stock& rest, const Stock& part, double tolerance);

CONSTRUE_CUTSIM_API std::array<float, 3> deviationColor(double value, double tolerance);

struct SurfaceMesh {
    std::vector<std::array<float, 3>> vertices;
    std::vector<std::array<float, 3>> colors;
    std::vector<std::array<int, 3>> triangles;
};
CONSTRUE_CUTSIM_API SurfaceMesh surface(const Stock& rest, const Stock* part, double tolerance);

class CONSTRUE_CUTSIM_API TurnStock {
public:
    TurnStock() = default;
    static TurnStock bar(double z0, double z1, double ro, double ri, double dz);
    static TurnStock fromProfile(const std::vector<Point2>& outer, const std::vector<Point2>& bore, double z0, double z1, double dz);
    void cut(double noseRadius, const Point3& a, const Point3& b, bool internal);
    void cutGroove(double width, double noseRadius, const Point3& a, const Point3& b);
    double volume() const;
    size_t size() const { return outer_.size(); }
    double z(size_t i) const { return z0_ + (double(i) + 0.5) * dz_; }
    double outer(size_t i) const { return outer_[i]; }
    double inner(size_t i) const { return inner_[i]; }

private:
    double z0_ = 0, dz_ = 0.1;
    std::vector<double> outer_, inner_;
};

CONSTRUE_CUTSIM_API Comparison compareTurn(const TurnStock& rest, const TurnStock& part, double tolerance);
CONSTRUE_CUTSIM_API SurfaceMesh turnSurface(const TurnStock& rest, const TurnStock* part, double tolerance, int segments);

}
