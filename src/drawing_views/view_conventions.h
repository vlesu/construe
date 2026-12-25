// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "drawing_views/drawing_views_export.h"
#include "drawing_views/view_parts.h"
#include "kernel/kernel_fwd.h"
#include "kernel/projection.h"
#include "regen/part_model.h"

#include <Eigen/Geometry>

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::doc {
struct Element;
struct Sheet;
}

namespace construe::drawing::detail {

CONSTRUE_DRAWING_VIEWS_API Eigen::AlignedBox2d curvesBox(const std::vector<kernel::ViewCurve>& curves);

struct QuarterCut {
    std::vector<Point2> contour;
    double offset = 0;
};
CONSTRUE_DRAWING_VIEWS_API std::vector<QuarterCut> quarterCuts(const std::map<std::string, double>& quarters, const Point2& axes,
                                                               const Eigen::AlignedBox2d& box, double margin);

CONSTRUE_DRAWING_VIEWS_API int viewPatternShown(const doc::Sheet& sheet, const std::string& viewId);

CONSTRUE_DRAWING_VIEWS_API std::vector<kernel::PlacedShape> skippedPatternTools(const doc::Element& model, const regen::PartState& st, int shown);
CONSTRUE_DRAWING_VIEWS_API std::vector<size_t> skippedPatternBodies(const doc::Element& assembly, const std::vector<std::string>& bodyInstances,
                                                                    int shown);
CONSTRUE_DRAWING_VIEWS_API bool planeCrossesBox(const kernel::Kernel& k, const kernel::PlacedShape& s, const Point3& origin, const Vec3& normal);

struct ContourFaces {
    std::vector<std::vector<Point2>> lines;
    std::vector<std::pair<Point2, Point2>> axes;
    std::vector<std::pair<kernel::Shape, int>> faces;
    std::vector<std::string> lost;
};
CONSTRUE_DRAWING_VIEWS_API ContourFaces contourFaces(const kernel::Kernel& k, const regen::PartState& st, const std::vector<std::string>& names,
                                                     const Frame& f, double chordTol);
CONSTRUE_DRAWING_VIEWS_API std::vector<Point2> curveSamples(const kernel::ViewCurve& c);
CONSTRUE_DRAWING_VIEWS_API bool pointsOnContour(const kernel::Kernel& k, const std::vector<Point2>& pts, const ContourFaces& cf, const Frame& f, double tol,
                                                const std::optional<double>& planeDepth);
CONSTRUE_DRAWING_VIEWS_API bool centerOnContourAxes(const Primitive& p, const ContourFaces& cf, const ToSheet& toSheet, double tol);

CONSTRUE_DRAWING_VIEWS_API void dropIndistinctSlopes(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies, const Frame& f, double scale,
                                                     double chordTol, kernel::HlrProjection& pr);

CONSTRUE_DRAWING_VIEWS_API std::optional<kernel::Shape> turnedFlangeHole(const kernel::Kernel& k, const doc::Element& model, const regen::PartState& st,
                                                                        const Point3& origin, const Vec3& normal, std::vector<std::string>& offAxis);

}
