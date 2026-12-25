// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_drawing/presentation.h"

#include "api_drawing/host.h"

#include "base_util/number_format.h"
#include "drawing_annotate/dimensioning.h"
#include "drawing_annotate/tables.h"
#include "drawing_cut/cutting.h"
#include "drawing_views/standards.h"
#include "font/font.h"

#include <utility>

namespace construe::api_drawing {

Presentation::Presentation(Session& s) : s_(&s) {}

Presentation of(Session& s) {
    return Presentation(s);
}

const Presentation of(const Session& s) {
    return Presentation(const_cast<Session&>(s));
}

Result<drawing::TextOutline> Presentation::textOutline(const drawing::Primitive& text) {
    return drawing::textOutline(text);
}

std::optional<drawing::Primitive> Presentation::wavyPrimitive(const drawing::Primitive& p) {
    return drawing::wavyPrimitive(p);
}

std::optional<std::array<Point2, 4>> Presentation::sheetTextFrame(const doc::SheetText& text, size_t lineCount) {
    return drawing::sheetTextFrame(text, lineCount);
}

void Presentation::setCutPlanNameTemplate(const std::string& t) {
    drawingData(*s_).cutPlanNameTemplate = t;
}

std::string Presentation::defaultConstructionLine(const std::string& kind) {
    return drawing::defaultConstructionLine(kind);
}

void Presentation::setDrawingNameTemplate(const std::string& t) {
    drawingData(*s_).drawingNameTemplate = t;
}

void Presentation::setCutLabelFormat(const std::string& withMaterial, const std::string& withoutMaterial, const std::string& decimalSeparator) {
    drawing::setCutLabelFormat(withMaterial, withoutMaterial, decimalSeparator);
}

Status Presentation::prepareViewPlane(Json& view, const Json& def) const {
    return DrawingHost(*s_).prepareViewPlane(view, def);
}

Result<regen::StatePtr> Presentation::viewModelStateNow(const std::string& file, const std::string& element, bool exploded) const {
    return DrawingHost(*s_).viewModelStateNow(file, element, exploded);
}

std::map<std::string, int> Presentation::drawingProjectionStats() const {
    return drawingData(*s_).projCache.stats();
}

void Presentation::setDrawingComputeHookForTest(std::function<void(bool section)> hook) {
    drawingData(*s_).projCache.setComputeHookForTest(std::move(hook));
}

void Presentation::setProjectionByBodiesForTest(bool on) {
    drawingData(*s_).projCache.setByBodies(on);
}

std::vector<std::string> Presentation::fonts() {
    return font::availableFonts();
}

std::string Presentation::defaultFont() {
    return font::defaultFont();
}

std::string Presentation::builtinDefaultFont() {
    return font::builtinDefaultFont();
}

void Presentation::setPreferredFont(const std::string& name) {
    font::setPreferredFont(name);
    presentationChanged();
}

std::vector<std::string> Presentation::defaultFontDirectories() {
    return font::defaultFontDirectories();
}

void Presentation::setFontDirectories(std::vector<std::string> dirs) {
    font::setFontDirectories(std::move(dirs));
    presentationChanged();
}

std::string Presentation::defaultDrawingFont(font::DrawingStandard s) {
    return font::defaultDrawingFont(s);
}

void Presentation::setPreferredDrawingFont(font::DrawingStandard s, const std::string& name) {
    drawing::setPreferredDrawingFont(s, name);
    presentationChanged();
}

void Presentation::setDecimalSeparator(char c) {
    setDisplayDecimalSeparator(c);
    presentationChanged();
}

uint64_t Presentation::presentationGeneration() {
    return api_drawing::presentationGeneration();
}

int Presentation::undimensionedComputations() const {
    return drawingData(*s_).undimComputed.load();
}

int Presentation::sheetCompositions() const {
    return drawingData(*s_).sheetsComposed.load();
}

drawing::ComposeMemo& Presentation::projectionMemoForTests() const {
    return drawingData(*s_).projCache.memo();
}

long long Presentation::drawingModelBuilds() const {
    return ThemeHost(*s_).drawingModelBuilds();
}

}
