// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_drawing/app_drawing_export.h"
#include "base_geom/math.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::app::sheetsnap {

struct Source {
    Point2 at{0, 0};
    int tag = -1;
};
struct Segment {
    Point2 a{0, 0}, b{0, 0};
    int tag = -1;
};

enum class GuideKind { Vertical, Horizontal, Extension };
struct Guide {
    GuideKind kind = GuideKind::Vertical;
    int tag = -1;
    Point2 from{0, 0};
    double at = 0;
};
struct Inference {
    Point2 point{0, 0};
    std::vector<Guide> guides;
};

CONSTRUE_APP_DRAWING_API std::optional<Inference> inferAt(const std::vector<Source>& sources, const std::vector<Segment>& segments, const Point2& at, double tol);

struct OnSegment {
    Point2 point{0, 0};
    double share = 0;
    Guide guide;
};
CONSTRUE_APP_DRAWING_API std::optional<OnSegment> guideOnSegment(const Point2& a, const Point2& b, const Point2& p, const std::vector<Source>& sources,
                                        const std::vector<Segment>& segments, int skip, double tol);

CONSTRUE_APP_DRAWING_API std::vector<Point2> tangentPoints(const Point2& f, const Point2& c, double r);
CONSTRUE_APP_DRAWING_API std::optional<std::pair<Point2, double>> perpendicularFoot(const Point2& f, const Point2& a, const Point2& b);
CONSTRUE_APP_DRAWING_API bool angleOnArc(double angle, double start, double end);

struct RayHit {
    enum class Kind { Vertex, Projection, Line, Extension };
    Kind kind = Kind::Projection;
    Point2 point{0, 0};
    int tag = -1;
    double at = 0;
};
CONSTRUE_APP_DRAWING_API std::optional<RayHit> onRay(const Point2& origin, const Point2& dir, const Point2& cursor, const std::vector<Source>& vertices,
                            const std::vector<Source>& sources, const std::vector<Segment>& segments, double tol);

CONSTRUE_APP_DRAWING_API const char* guideHintKey(GuideKind k);
CONSTRUE_APP_DRAWING_API const char* guideCoord(GuideKind k);
CONSTRUE_APP_DRAWING_API const char* rayAxis(const Point2& dir);

}
