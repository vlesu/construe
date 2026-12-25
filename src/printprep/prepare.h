// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "printprep/printprep_export.h"

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::printprep {

inline constexpr double PRINT_CLEARANCE_DEFAULT = 0.2;

struct Options {
    double clearance = PRINT_CLEARANCE_DEFAULT;
    std::string externalThreadField = "6g";
    std::string internalThreadField = "6H";
    std::string printDirection;
    std::optional<double> gearOffset;
};

enum class ThreadProfile { Metric, Pipe55, Trapezoid };

struct FitTarget {
    std::string id;
    int face = 0;
    double upper = 0, lower = 0;
};

struct ThreadTarget {
    std::string feature;
    bool internal = false;
    Point3 origin = Point3::Zero();
    Vec3 dir = Vec3::UnitZ();
    double radius = 0, d = 0, pitch = 0, length = 0;
    double height = 0;
    bool left = false;
    ThreadProfile profile = ThreadProfile::Metric;
    int starts = 1;
    bool chamferStart = false, chamferEnd = false;
    double taper = 0;
};

struct FlatTarget {
    std::string id;
    std::vector<int> faces, opposite;
    double upper = 0, lower = 0;
};

struct HoleTarget {
    std::string id;
    int face = 0;
};

struct GearTarget {
    std::string feature;
    bool internal = false;
    Point3 origin = Point3::Zero();
    Vec3 dir = Vec3::UnitZ();
    double width = 0, d = 0, da = 0, df = 0, alpha = 0;
};

struct PrintTargets {
    std::vector<FitTarget> fits;
    std::vector<ThreadTarget> threads;
    std::vector<FlatTarget> flats;
    std::vector<HoleTarget> holes;
    std::vector<GearTarget> gears;
};

struct Change {
    enum class Kind { Fit, Thread, Flat, Hole, Gear };
    Kind kind = Kind::Fit;
    std::string id;
    bool hole = false;
    double nominal = 0;
    std::vector<double> diameters;
};

struct Prepared {
    kernel::Shape shape;
    std::vector<Change> changes;
    std::vector<Error> warnings;
};

struct ThreadDiameters {
    double major = 0, pitch = 0, minor = 0;
};

CONSTRUE_PRINTPREP_API Result<ThreadDiameters> printThreadDiameters(double d, double pitch, bool internal,
                                                                    const Options& options);
CONSTRUE_PRINTPREP_API Result<ThreadDiameters> printThreadDiameters(ThreadProfile profile, double d, double pitch,
                                                                    bool internal, const Options& options);
CONSTRUE_PRINTPREP_API double threadAirMargin(double pitch);
CONSTRUE_PRINTPREP_API Result<Prepared> prepareBody(const kernel::Kernel& k, const kernel::Shape& body,
                                                    const std::vector<FitTarget>& fits,
                                                    const std::vector<ThreadTarget>& threads, const Options& options,
                                                    const Cancel* cancel = nullptr);
CONSTRUE_PRINTPREP_API Result<Prepared> prepareBody(const kernel::Kernel& k, const kernel::Shape& body,
                                                    const PrintTargets& targets, const Options& options,
                                                    const Cancel* cancel = nullptr);
CONSTRUE_PRINTPREP_API bool threadOnBody(const kernel::Kernel& k, const kernel::Shape& body, const ThreadTarget& t);

}
