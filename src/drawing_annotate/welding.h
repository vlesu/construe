// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "base_error/error.h"
#include "base_json/json.h"
#include "base_geom/math.h"
#include "doc/types.h"
#include "drawing_views/build.h"
#include "drawing_annotate/drawing_annotate_export.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "pmi/weld.h"
#include "regen/names.h"
#include "regen/part_model.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::drawing {
namespace contract {

inline constexpr double WELD_TESS_CHORD = 0.05;
inline constexpr double WELD_TESS_ANGLE = 0.2;

struct WeldPiece {
    enum class Kind { Line, Arc, Polyline };
    Kind kind = Kind::Line;
    std::vector<Point3> points;
    Point3 center = Point3::Zero();
    Vec3 axis = Vec3::UnitZ();
    double radius = 0, sweep = 0;
    int faceA = -1, faceB = -1;
    int faceA2 = -1, faceB2 = -1;
    double length = 0;
};

struct CONSTRUE_DRAWING_ANNOTATE_API WeldPath {
    std::vector<WeldPiece> pieces;
    std::vector<Point3> spots;
    std::optional<Error> error;
    double length() const;
};
CONSTRUE_DRAWING_ANNOTATE_API WeldPath weldPath(const kernel::Kernel& k, const regen::PartState& s, const Json& weld);

class CONSTRUE_DRAWING_ANNOTATE_API WeldContext {
public:
    virtual ~WeldContext();
    virtual WeldPath path(const Json& weld) = 0;
    virtual std::vector<int> contourFaces(int cap, const std::vector<int>& others) = 0;
};
CONSTRUE_DRAWING_ANNOTATE_API std::unique_ptr<WeldContext> makeWeldContext(const kernel::Kernel& k, const regen::PartState& s);

struct WeldBody {
    kernel::Shape shape;
    double volume = 0;
};
CONSTRUE_DRAWING_ANNOTATE_API WeldBody weldBodyAll(const kernel::Kernel& k, const regen::PartState& s, const WeldPath& path,
                                          const std::string& joint, int sides, std::optional<double> leg,
                                          std::optional<double> reverseLeg,
                                          std::optional<std::pair<double, double>> intermittent, bool staggered, int bevel = 0);
CONSTRUE_DRAWING_ANNOTATE_API std::vector<Point3> weldLineSpots(const WeldPath& path, double pitch, bool staggered);
CONSTRUE_DRAWING_ANNOTATE_API WeldBody weldSpotBody(const kernel::Kernel& k, const std::vector<Point3>& points, double diameter);
CONSTRUE_DRAWING_ANNOTATE_API WeldBody weldSeamBody(const kernel::Kernel& k, const WeldPath& path, double diameter);
CONSTRUE_DRAWING_ANNOTATE_API std::optional<Error> weldSizeWarning(const kernel::Kernel& k, const regen::PartState& s, const Json& weld,
                                                          const WeldPath& path, std::optional<double> diameter,
                                                          std::optional<double> pitch);
CONSTRUE_DRAWING_ANNOTATE_API bool weldIsSpot(const Json& weld);
CONSTRUE_DRAWING_ANNOTATE_API bool weldSingleSpots(const Json& weld);
CONSTRUE_DRAWING_ANNOTATE_API Result<std::array<double, 2>> weldFaceCoords(const kernel::Kernel& k, const regen::PartState& s,
                                                                          const std::string& face, const Point3& p);

struct WeldValues {
    std::optional<double> leg, length, pitch;
    std::optional<double> reverseLeg;
    std::optional<double> diameter;
    std::optional<Error> error;
};
CONSTRUE_DRAWING_ANNOTATE_API WeldValues weldValues(const doc::Document& d, const Json& weld);
CONSTRUE_DRAWING_ANNOTATE_API pmi::WeldTexts weldTexts(const WeldValues& v);
CONSTRUE_DRAWING_ANNOTATE_API std::optional<std::string> weldLostEdge(const naming::NameTable& names, const Json& weld);

CONSTRUE_DRAWING_ANNOTATE_API bool weldTargetOnSeam(const doc::Document& d, const doc::Sheet& sheet, const doc::SheetMark& m,
                                           const Point2& target, const ModelProvider& models);

CONSTRUE_DRAWING_ANNOTATE_API long weldContactSearches();
}
using namespace contract;
}
