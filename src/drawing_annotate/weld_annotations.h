// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_annotate/welding.h"
#include "drawing_annotate/sheet.h"
#include "drawing_annotate/weld_geometry.h"
#include "pmi/weld.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::drawing {

struct WeldStandardNote {
    std::string text;
    bool here = false;
};
std::optional<WeldStandardNote> weldStandardNote(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                                 const ModelProvider& models);

std::optional<WeldStandardNote> weldsNote(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                         const ModelProvider& models);

std::vector<std::vector<Point3>> weldPolylines(const kernel::Kernel& k, const regen::PartState& s, const Json& weld);
std::vector<std::vector<Point3>> edgePolylines(const kernel::Kernel& k, const regen::PartState& s, const std::vector<int>& entries);

std::vector<std::vector<Point2>> weldSpotSigns(const std::vector<Point3>& spots, const ViewMapping& m, const kernel::HlrProjection& pr);

struct CutClip {
    std::optional<Point3> origin;
    Vec3 n = Vec3::UnitZ();
    bool sectionOnly = false;
    std::vector<std::pair<Point2, double>> circles;
    double tol = 0;
};
CutClip cutClip(const doc::Sheet& sheet, const doc::DrawingView& v, const ViewMapping& m, const ModelProvider& models);
bool keptBy(const CutClip& c, const ViewMapping& m, const Point3& P);
std::vector<std::vector<Point3>> keptPolylines(const std::vector<std::vector<Point3>>& polys, const CutClip& c, const ViewMapping& m);

bool visibleByLines(const Point2& p, const std::vector<Primitive>& lines);

struct SameWeld {
    int number = 0;
    int count = 0;
    bool head = false;
    bool unnumbered = false;
};
void appendWeldDesignation(const Json& w, const pmi::WeldTexts& texts, const Point2& S, const Point2& E, bool fromHidden,
                           const std::string& role, std::vector<Primitive>& out, const std::optional<SameWeld>& same, bool iso);

void appendWelds(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                 SheetGraphics& out);

inline constexpr double WELD_TEXT_MM = 3.5;
inline constexpr double WELD_LEADER_MM = 10;
inline constexpr double WELD_ARROW_HALF_MM = 1;
inline constexpr double WELD_TEXT_GAP_MM = 1;
inline constexpr double WELD_SAMPLE_MM = 0.5;
inline constexpr double WELD_MATCH_MM = 0.05;
inline constexpr double WELD_FACING_RATIO = 0.5;
inline constexpr double WELD_ISO_DASH_MM = 1;
inline constexpr double WELD_SPOT_MM = 2.5;

}
