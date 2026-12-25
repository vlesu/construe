// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_drawing/api_drawing_export.h"

#include "api/session_types.h"
#include "doc/model.h"
#include "drawing_views/compose_memo.h"
#include "drawing_views/graphics.h"
#include "drawing_views/paint.h"
#include "font/font.h"
#include "regen/part_model.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {

class Session;

}

namespace construe::api_drawing {

using namespace construe::api;

class CONSTRUE_API_DRAWING_API Presentation {
public:
    explicit Presentation(Session& s);

    static Result<drawing::TextOutline> textOutline(const drawing::Primitive& text);
    static std::optional<drawing::Primitive> wavyPrimitive(const drawing::Primitive& p);
    static std::optional<std::array<Point2, 4>> sheetTextFrame(const doc::SheetText& text, size_t lineCount);
    void setCutPlanNameTemplate(const std::string& t);
    static std::string defaultConstructionLine(const std::string& kind);
    void setDrawingNameTemplate(const std::string& t);
    void setCutLabelFormat(const std::string& withMaterial, const std::string& withoutMaterial, const std::string& decimalSeparator);
    Status prepareViewPlane(Json& view, const Json& def) const;
    Result<regen::StatePtr> viewModelStateNow(const std::string& file, const std::string& element, bool exploded) const;
    std::map<std::string, int> drawingProjectionStats() const;
    void setDrawingComputeHookForTest(std::function<void(bool section)> hook);
    void setProjectionByBodiesForTest(bool on);
    static std::vector<std::string> fonts();
    static std::string defaultFont();
    static std::string builtinDefaultFont();
    static void setPreferredFont(const std::string& name);
    static std::vector<std::string> defaultFontDirectories();
    static void setFontDirectories(std::vector<std::string> dirs);
    static std::string defaultDrawingFont(font::DrawingStandard s);
    static void setPreferredDrawingFont(font::DrawingStandard s, const std::string& name);
    static void setDecimalSeparator(char c);
    static uint64_t presentationGeneration();
    int undimensionedComputations() const;
    int sheetCompositions() const;
    drawing::ComposeMemo& projectionMemoForTests() const;
    long long drawingModelBuilds() const;

private:
    Session* s_;
};

CONSTRUE_API_DRAWING_API Presentation of(Session& s);
CONSTRUE_API_DRAWING_API const Presentation of(const Session& s);

}
