// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "base_error/error.h"
#include "base_geom/math.h"
#include "doc/types.h"
#include "doc/sheet_objects.h"
#include "drawing_annotate/drawing_annotate_export.h"
#include "drawing_views/build.h"
#include "drawing_views/graphics.h"
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::drawing {
namespace contract {

struct ViewEntity {
    enum class Kind { Point, Line, Circle, Arc, Curve };
    std::string ref;
    std::string name;
    std::string face;
    int side = 0;
    Kind kind = Kind::Point;
    Point2 a{0, 0}, b{0, 0};
    Point2 center{0, 0};
    double radius = 0;
    double start = 0, end = 0;
    std::vector<std::vector<Point2>> polylines;
    double depth = 0;
    std::optional<std::pair<Point2, double>> clip;
};
CONSTRUE_DRAWING_ANNOTATE_API Result<std::vector<ViewEntity>> viewEntities(const doc::Document& d, const doc::Element& drawing,
                                                                  const doc::Sheet& sheet, const std::string& viewId,
                                                                  const ModelProvider& models);
CONSTRUE_DRAWING_ANNOTATE_API double curveShareAt(const std::vector<std::vector<Point2>>& polylines, const Point2& q);
CONSTRUE_DRAWING_ANNOTATE_API Result<std::string> holeCalloutText(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                                                const std::string& viewId, const std::string& face, const ModelProvider& models);

CONSTRUE_DRAWING_ANNOTATE_API void mirrorProjectedViews(doc::Element& drawing);

struct MarkPreview {
    doc::SheetMark mark;
    std::vector<Primitive> primitives;
};
CONSTRUE_DRAWING_ANNOTATE_API std::vector<doc::SheetMark> modelMarks(const doc::Document& d, const doc::Element& drawing,
                                                            const doc::Sheet& sheet, const ModelProvider& models,
                                                            const std::vector<std::string>& views = {});
CONSTRUE_DRAWING_ANNOTATE_API doc::DismissedMark markKey(const doc::Sheet& sheet, const doc::SheetMark& m);
CONSTRUE_DRAWING_ANNOTATE_API bool annotationTargetOnFace(const doc::Document& d, const doc::Sheet& sheet, const doc::SheetMark& m,
                                                 const Point2& target, const ModelProvider& models);
CONSTRUE_DRAWING_ANNOTATE_API bool annotationViewAllowed(const doc::Document& d, const doc::Sheet& sheet, const doc::SheetMark& m,
                                                const std::string& view, const ModelProvider& models);
CONSTRUE_DRAWING_ANNOTATE_API void carryViewMarks(const doc::Sheet& before, doc::Sheet& after);
CONSTRUE_DRAWING_ANNOTATE_API std::set<std::string> lostObjects(const doc::Document& d, const doc::Sheet& sheet, const SheetGraphics& built);

CONSTRUE_DRAWING_ANNOTATE_API std::vector<doc::SheetMark> balloonMarks(const doc::Document& d, const doc::Element& drawing,
                                                              const doc::Sheet& sheet, const ModelProvider& models,
                                                              const std::vector<std::string>& views = {});
struct TakenBalloon {
    std::string sheet, mark, number;
};
CONSTRUE_DRAWING_ANNOTATE_API std::optional<TakenBalloon> balloonOfRow(const doc::Document& d, const doc::Element& drawing,
                                                              const doc::Sheet& sheet, const std::string& view,
                                                              const std::string& source, const ModelProvider& models);
struct AllBalloons {
    std::vector<doc::SheetMark> marks;
    std::vector<std::string> missing;
};
CONSTRUE_DRAWING_ANNOTATE_API AllBalloons allBalloons(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                             const ModelProvider& models, const std::vector<std::string>& views = {},
                                             bool grouped = false);
CONSTRUE_DRAWING_ANNOTATE_API bool balloonTargetOnPart(const doc::Document& d, const doc::Sheet& sheet, const doc::SheetMark& m,
                                              const Point2& target, const ModelProvider& models);
struct PartAt {
    std::string source, instance;
};
CONSTRUE_DRAWING_ANNOTATE_API std::optional<PartAt> partAtPoint(const doc::Sheet& sheet, const std::string& view, const Point2& q,
                                                       const ModelProvider& models);

}
using namespace contract;
}
