// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_drawing/drawing.h"

#include "api_drawing/drawings.h"

#include <type_traits>
#include <utility>

namespace construe::api_drawing {

Drawings::Drawings(Session& s) : s_(&s) {}

Drawings drawingsOf(Session& s) {
    return Drawings(s);
}

const Drawings drawingsOf(const Session& s) {
    return Drawings(const_cast<Session&>(s));
}

void Drawings::setSheetFileOptions(const exchange::SheetFileOptions& o) {
    drawingData(*s_).sheetFileOptions = o;
}

const exchange::SheetFileOptions& Drawings::sheetFileOptions() const {
    return drawingData(*s_).sheetFileOptions;
}

Result<ExportId> Drawings::exportSheet(const std::string& sheetId, const std::string& path, exchange::SheetFileFormat format) {
    return DrawingApi(*s_).exportSheet(sheetId, path, format);
}

Result<std::vector<drawing::SheetGraphics>> Drawings::drawingSheets(const std::vector<std::string>& drawings) {
    return DrawingApi(*s_).drawingSheets(drawings);
}

Result<ExportId> Drawings::exportDrawingsPdf(const std::vector<std::string>& drawings, const std::string& path) {
    return DrawingApi(*s_).exportDrawingsPdf(drawings, path);
}

Result<ExportId> Drawings::exportDrawingsDxf(const std::vector<std::string>& drawings, const std::string& path) {
    return DrawingApi(*s_).exportDrawingsDxf(drawings, path);
}

Result<ExportId> Drawings::exportDrawingsSvg(const std::vector<std::string>& drawings, const std::string& path) {
    return DrawingApi(*s_).exportDrawingsSvg(drawings, path);
}

Result<std::map<std::string, std::string>> Drawings::titleBlockDefaults(const std::string& sheetId) const {
    return DrawingApi(*s_).titleBlockDefaults(sheetId);
}

Result<std::vector<std::string>> Drawings::deleteLostSheetObjects(const std::string& sheetId) {
    return DrawingApi(*s_).deleteLostSheetObjects(sheetId);
}

std::set<std::string> Drawings::lostSheetObjects(const std::string& sheetId, const drawing::SheetGraphics& built) const {
    return DrawingApi(*s_).lostSheetObjects(sheetId, built);
}

Result<std::vector<std::pair<std::string, Point2>>> Drawings::viewDragMoves(const std::string& sheetId, const std::vector<std::string>& views, const Point2& delta) const {
    return DrawingApi(*s_).viewDragMoves(sheetId, views, delta);
}

Result<std::vector<std::string>> Drawings::viewDragGroup(const std::string& sheetId, const std::vector<std::string>& dragged) const {
    return DrawingApi(*s_).viewDragGroup(sheetId, dragged);
}

Result<std::vector<std::string>> Drawings::contextViews(const std::string& sheetId, const std::vector<std::string>& selectedViews, const std::string& object) const {
    return DrawingApi(*s_).contextViews(sheetId, selectedViews, object);
}

Result<bool> Drawings::viewChainExploded(const std::string& sheetId, const std::string& viewId) const {
    return DrawingApi(*s_).viewChainExploded(sheetId, viewId);
}

std::vector<std::string> Drawings::usedLetters() const {
    return DrawingApi(*s_).usedLetters();
}

Result<std::string> Drawings::addSheet(const Json& def) {
    return DrawingApi(*s_).addSheet(def);
}

Status Drawings::updateSheet(const std::string& id, const Json& def) {
    return DrawingApi(*s_).updateSheet(id, def);
}

Status Drawings::updateDrawing(const Json& def) {
    return DrawingApi(*s_).updateDrawing(def);
}

std::vector<Error> Drawings::commandWarnings() {
    return DrawingApi(*s_).commandWarnings();
}

Status Drawings::renameSheet(const std::string& id, const std::string& name) {
    return DrawingApi(*s_).renameSheet(id, name);
}

Status Drawings::deleteSheet(const std::string& id) {
    return DrawingApi(*s_).deleteSheet(id);
}

Result<std::string> Drawings::addView(const std::string& sheetId, const Json& def) {
    return DrawingApi(*s_).addView(sheetId, def);
}

Result<std::string> Drawings::createCutPlan(const Json& targets) {
    return DrawingApi(*s_).createCutPlan(targets);
}

bool Drawings::hasSheetParts(const std::string& element, const std::string& file) const {
    return DrawingApi(*s_).hasSheetParts(element, file);
}

std::optional<Point2> Drawings::cutItemCenter(const drawing::SheetGraphics& g, const std::string& view, const std::string& key) {
    return DrawingApi::cutItemCenter(g, view, key);
}

Result<std::vector<std::string>> Drawings::addThreeViews(const std::string& sheetId, const Json& def) {
    return DrawingApi(*s_).addThreeViews(sheetId, def);
}

Result<MoldDrawing> Drawings::addMoldDrawing() {
    return DrawingApi(*s_).addMoldDrawing();
}

Status Drawings::updateView(const std::string& id, const Json& def) {
    return DrawingApi(*s_).updateView(id, def);
}

ViewSections Drawings::viewSections(const std::string& viewId) const {
    return DrawingApi(*s_).viewSections(viewId);
}

Status Drawings::renameView(const std::string& id, const std::string& name) {
    return DrawingApi(*s_).renameView(id, name);
}

Status Drawings::deleteView(const std::string& id) {
    return DrawingApi(*s_).deleteView(id);
}

Result<drawing::SheetGraphics> Drawings::sheetGraphics(const std::string& sheetId) const {
    return DrawingApi(*s_).sheetGraphics(sheetId);
}

Status Drawings::updateSpecification(const Json& def) {
    return DrawingApi(*s_).updateSpecification(def);
}

Result<std::string> Drawings::specificationCsv(const std::string& element) const {
    return DrawingApi(*s_).specificationCsv(element);
}

Result<SpecificationInfo> Drawings::specification(const std::string& element) const {
    return DrawingApi(*s_).specification(element);
}

Result<std::string> Drawings::addDimension(const std::string& sheetId, const Json& def) {
    return DrawingApi(*s_).addDimension(sheetId, def);
}

Result<std::string> Drawings::addDimension(const std::string& sheetId, const doc::SheetDimension& a) {
    return DrawingApi(*s_).addDimension(sheetId, a);
}

Status Drawings::updateDimension(const std::string& id, const Json& def) {
    return DrawingApi(*s_).updateDimension(id, def);
}

Result<DimensionVariants> Drawings::dimensionVariants(const std::string& id) const {
    return DrawingApi(*s_).dimensionVariants(id);
}

Status Drawings::setSupplementaryAngle(const std::string& id) {
    return DrawingApi(*s_).setSupplementaryAngle(id);
}

Result<std::vector<std::string>> Drawings::addModelDimensions(const std::string& sheetId, const std::vector<std::string>& views, std::vector<drawing::UnplacedDimension>* unplaced) {
    return DrawingApi(*s_).addModelDimensions(sheetId, views, unplaced);
}

Result<std::vector<drawing::DimensionPreview>> Drawings::undimensioned(const std::string& sheetId, const std::vector<std::string>& views) const {
    return DrawingApi(*s_).undimensioned(sheetId, views);
}

Status Drawings::deleteDimension(const std::string& id) {
    return DrawingApi(*s_).deleteDimension(id);
}

Result<std::string> Drawings::addSheetText(const std::string& sheetId, const Json& def) {
    return DrawingApi(*s_).addSheetText(sheetId, def);
}

Status Drawings::updateSheetText(const std::string& id, const Json& def) {
    return DrawingApi(*s_).updateSheetText(id, def);
}

Status Drawings::deleteSheetText(const std::string& id) {
    return DrawingApi(*s_).deleteSheetText(id);
}

Result<std::string> Drawings::addSheetTable(const std::string& sheetId, const Json& def) {
    return DrawingApi(*s_).addSheetTable(sheetId, def);
}

Status Drawings::updateSheetTable(const std::string& id, const Json& def) {
    return DrawingApi(*s_).updateSheetTable(id, def);
}

Status Drawings::editSheetTable(const std::string& id, const Json& op) {
    return DrawingApi(*s_).editSheetTable(id, op);
}

Status Drawings::deleteSheetTable(const std::string& id) {
    return DrawingApi(*s_).deleteSheetTable(id);
}

Result<std::string> Drawings::copySheetTable(const std::string& id, const std::array<double, 2>& offset) {
    return DrawingApi(*s_).copySheetTable(id, offset);
}

Result<std::string> Drawings::cutTableCsv(const std::string& id) const {
    return DrawingApi(*s_).cutTableCsv(id);
}

Result<std::vector<drawing::NestPlan>> Drawings::cutTableNesting(const std::string& id, double stock, double kerf) const {
    return DrawingApi(*s_).cutTableNesting(id, stock, kerf);
}

Result<CutNestResult> Drawings::nestCutPlan(const Json& def) {
    return DrawingApi(*s_).nestCutPlan(def);
}

std::vector<CutPlanPart> Drawings::cutPlanParts() const {
    return DrawingApi(*s_).cutPlanParts();
}

std::vector<double> Drawings::cutSheetlessThicknesses(const std::string& viewId) const {
    return DrawingApi(*s_).cutSheetlessThicknesses(viewId);
}

Result<std::string> Drawings::addCutThicknessSheet(const std::string& viewId, double thickness) {
    return DrawingApi(*s_).addCutThicknessSheet(viewId, thickness);
}

Result<std::string> Drawings::addConstruction(const std::string& sheetId, const Json& def) {
    return DrawingApi(*s_).addConstruction(sheetId, def);
}

Status Drawings::updateConstruction(const std::string& id, const Json& def) {
    return DrawingApi(*s_).updateConstruction(id, def);
}

Status Drawings::deleteConstruction(const std::string& id) {
    return DrawingApi(*s_).deleteConstruction(id);
}

Result<drawing::ConstructionPreview> Drawings::previewConstruction(const std::string& sheetId, const doc::SheetConstruction& c) const {
    return DrawingApi(*s_).previewConstruction(sheetId, c);
}

Result<std::vector<std::string>> Drawings::addModelMarks(const std::string& sheetId, const std::vector<std::string>& views) {
    return DrawingApi(*s_).addModelMarks(sheetId, views);
}

Result<std::vector<drawing::MarkPreview>> Drawings::unplacedMarks(const std::string& sheetId, const std::vector<std::string>& views) const {
    return DrawingApi(*s_).unplacedMarks(sheetId, views);
}

Result<std::string> Drawings::addModelMark(const std::string& sheetId, const doc::SheetMark& mark) {
    return DrawingApi(*s_).addModelMark(sheetId, mark);
}

Result<PlacedBalloons> Drawings::addAllBalloons(const std::string& sheetId, const std::vector<std::string>& views, bool grouped) {
    return DrawingApi(*s_).addAllBalloons(sheetId, views, grouped);
}

Result<std::optional<BalloonRow>> Drawings::balloonRowNumber(const std::string& sheetId, const std::string& view, const std::string& source) const {
    return DrawingApi(*s_).balloonRowNumber(sheetId, view, source);
}

Status Drawings::setDrawingRestRoughness(const std::string& sheetId, const Json& def) {
    return DrawingApi(*s_).setDrawingRestRoughness(sheetId, def);
}

Result<std::string> Drawings::addMark(const std::string& sheetId, const Json& def) {
    return DrawingApi(*s_).addMark(sheetId, def);
}

Status Drawings::updateMark(const std::string& id, const Json& def) {
    return DrawingApi(*s_).updateMark(id, def);
}

Status Drawings::deleteMark(const std::string& id) {
    return DrawingApi(*s_).deleteMark(id);
}

Result<std::optional<PartPick>> Drawings::partAt(const std::string& sheetId, const Point2& point, const std::string& view) const {
    return DrawingApi(*s_).partAt(sheetId, point, view);
}

Result<std::vector<drawing::ViewEntity>> Drawings::viewEntities(const std::string& sheetId, const std::string& viewId) const {
    return DrawingApi(*s_).viewEntities(sheetId, viewId);
}

Json Drawings::viewDefinition(const std::string& viewId) const {
    return DrawingApi(*s_).viewDefinition(viewId);
}

std::optional<double> Drawings::localSectionOffset(const std::string& sheetId, const std::string& viewId, const std::string& otherId, const Point2& sheetPoint) const {
    return DrawingApi(*s_).localSectionOffset(sheetId, viewId, otherId, sheetPoint);
}

bool Drawings::sheetPartsListPossible(const std::string& sheetId) const {
    return DrawingApi(*s_).sheetPartsListPossible(sheetId);
}

bool Drawings::sheetHasAssemblyView(const std::string& sheetId) const {
    return DrawingApi(*s_).sheetHasAssemblyView(sheetId);
}

Result<drawing::DimensionPreview> Drawings::previewDimension(const std::string& sheetId, const doc::SheetDimension& a, const std::optional<Point2>& cursor) const {
    return DrawingApi(*s_).previewDimension(sheetId, a, cursor);
}

Result<std::vector<drawing::ViewMeasureItem>> Drawings::measureView(const std::string& sheetId, const std::string& viewId, const std::vector<doc::DimensionRef>& refs) const {
    return DrawingApi(*s_).measureView(sheetId, viewId, refs);
}

}
