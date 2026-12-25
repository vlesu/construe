// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/session_types.h"
#include "api_drawing/drawing_types.h"
#include "api_drawing/host.h"
#include "drawing_annotate/cut_sheet.h"
#include "drawing_annotate/dimensioning.h"
#include "drawing_annotate/specs.h"
#include "drawing_annotate/view_objects.h"
#include "drawing_cut/cutting.h"
#include "drawing_views/graphics.h"
#include "drawing_views/view_edit.h"
#include "io_sheet/sheet_files.h"

#include <array>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {

using ViewSections = api_drawing::ViewSections;
using PartPick = api_drawing::PartPick;
using DimensionVariants = api_drawing::DimensionVariants;
using BalloonRow = api_drawing::BalloonRow;
using SpecificationInfo = api_drawing::SpecificationInfo;
using CutNestSheet = api_drawing::CutNestSheet;
using CutNestResult = api_drawing::CutNestResult;
using CutPlanPart = api_drawing::CutPlanPart;
using PlacedBalloons = api_drawing::PlacedBalloons;
using MoldDrawing = api_drawing::MoldDrawing;

}

namespace construe::api_drawing {

class DrawingApi {
public:
    explicit DrawingApi(Session& s) : s_(s) {}

    Result<ExportId> exportSheet(const std::string& sheetId, const std::string& path, exchange::SheetFileFormat format);
    Result<std::vector<drawing::SheetGraphics>> drawingSheets(const std::vector<std::string>& drawings);
    Result<ExportId> exportDrawingsPdf(const std::vector<std::string>& drawings, const std::string& path);
    Result<ExportId> exportDrawingsDxf(const std::vector<std::string>& drawings, const std::string& path);
    Result<ExportId> exportDrawingsSvg(const std::vector<std::string>& drawings, const std::string& path);
    Result<std::map<std::string, std::string>> titleBlockDefaults(const std::string& sheetId) const;
    Result<std::vector<std::string>> deleteLostSheetObjects(const std::string& sheetId);
    std::set<std::string> lostSheetObjects(const std::string& sheetId, const drawing::SheetGraphics& built) const;
    Result<std::vector<std::pair<std::string, Point2>>> viewDragMoves(const std::string& sheetId, const std::vector<std::string>& views,
                                                                     const Point2& delta) const;
    Result<std::vector<std::string>> viewDragGroup(const std::string& sheetId, const std::vector<std::string>& dragged) const;
    Result<std::vector<std::string>> contextViews(const std::string& sheetId, const std::vector<std::string>& selectedViews,
                                                  const std::string& object) const;
    Result<bool> viewChainExploded(const std::string& sheetId, const std::string& viewId) const;
    std::vector<std::string> usedLetters() const;
    Result<std::string> addSheet(const Json& def = Json::object());
    Status updateSheet(const std::string& id, const Json& def);
    Status updateDrawing(const Json& def);
    std::vector<Error> commandWarnings();
    Status renameSheet(const std::string& id, const std::string& name);
    Status deleteSheet(const std::string& id);
    Result<std::string> addView(const std::string& sheetId, const Json& def);
    Result<std::string> createCutPlan(const Json& targets);
    bool hasSheetParts(const std::string& element, const std::string& file = {}) const;
    static std::optional<Point2> cutItemCenter(const drawing::SheetGraphics& g, const std::string& view, const std::string& key);
    Result<std::vector<std::string>> addThreeViews(const std::string& sheetId, const Json& def);
    Result<MoldDrawing> addMoldDrawing();
    Status updateView(const std::string& id, const Json& def);
    ViewSections viewSections(const std::string& viewId) const;
    Status renameView(const std::string& id, const std::string& name);
    Status deleteView(const std::string& id);
    Result<drawing::SheetGraphics> sheetGraphics(const std::string& sheetId) const;
    Status updateSpecification(const Json& def);
    Result<SpecificationInfo> specification(const std::string& element = {}) const;
    Result<std::string> specificationCsv(const std::string& element = {}) const;
    Result<std::string> addDimension(const std::string& sheetId, const Json& def);
    Result<std::string> addDimension(const std::string& sheetId, const doc::SheetDimension& a);
    Status updateDimension(const std::string& id, const Json& def);
    Result<DimensionVariants> dimensionVariants(const std::string& id) const;
    Status setSupplementaryAngle(const std::string& id);
    Result<std::vector<std::string>> addModelDimensions(const std::string& sheetId, const std::vector<std::string>& views = {},
                                                        std::vector<drawing::UnplacedDimension>* unplaced = nullptr);
    Result<std::vector<drawing::DimensionPreview>> undimensioned(const std::string& sheetId, const std::vector<std::string>& views = {}) const;
    Status deleteDimension(const std::string& id);
    Result<std::string> addSheetText(const std::string& sheetId, const Json& def);
    Status updateSheetText(const std::string& id, const Json& def);
    Status deleteSheetText(const std::string& id);
    Result<std::string> addSheetTable(const std::string& sheetId, const Json& def);
    Status updateSheetTable(const std::string& id, const Json& def);
    Status editSheetTable(const std::string& id, const Json& op);
    Status deleteSheetTable(const std::string& id);
    Result<std::string> copySheetTable(const std::string& id, const std::array<double, 2>& offset);
    Result<std::string> cutTableCsv(const std::string& id) const;
    Result<std::vector<drawing::NestPlan>> cutTableNesting(const std::string& id, double stock, double kerf) const;
    Result<CutNestResult> nestCutPlan(const Json& def);
    std::vector<CutPlanPart> cutPlanParts() const;
    std::vector<double> cutSheetlessThicknesses(const std::string& viewId) const;
    Result<std::string> addCutThicknessSheet(const std::string& viewId, double thickness);
    Result<std::string> addConstruction(const std::string& sheetId, const Json& def);
    Status updateConstruction(const std::string& id, const Json& def);
    Status deleteConstruction(const std::string& id);
    Result<drawing::ConstructionPreview> previewConstruction(const std::string& sheetId, const doc::SheetConstruction& c) const;
    Result<std::vector<std::string>> addModelMarks(const std::string& sheetId, const std::vector<std::string>& views = {});
    Result<std::vector<drawing::MarkPreview>> unplacedMarks(const std::string& sheetId, const std::vector<std::string>& views = {}) const;
    Result<std::string> addModelMark(const std::string& sheetId, const doc::SheetMark& mark);
    Result<PlacedBalloons> addAllBalloons(const std::string& sheetId, const std::vector<std::string>& views = {}, bool grouped = false);
    Result<std::optional<BalloonRow>> balloonRowNumber(const std::string& sheetId, const std::string& view, const std::string& source) const;
    Status setDrawingRestRoughness(const std::string& sheetId, const Json& def);
    Result<std::string> addMark(const std::string& sheetId, const Json& def);
    Status updateMark(const std::string& id, const Json& def);
    Result<std::optional<PartPick>> partAt(const std::string& sheetId, const Point2& point, const std::string& view = {}) const;
    Status deleteMark(const std::string& id);
    Result<std::vector<drawing::ViewEntity>> viewEntities(const std::string& sheetId, const std::string& viewId) const;
    Json viewDefinition(const std::string& viewId) const;
    std::optional<double> localSectionOffset(const std::string& sheetId, const std::string& viewId, const std::string& otherId,
                                             const Point2& sheetPoint) const;
    bool sheetHasAssemblyView(const std::string& sheetId) const;
    bool sheetPartsListPossible(const std::string& sheetId) const;
    Result<drawing::DimensionPreview> previewDimension(const std::string& sheetId, const doc::SheetDimension& a,
                                                       const std::optional<Point2>& cursor) const;
    Result<std::vector<drawing::ViewMeasureItem>> measureView(const std::string& sheetId, const std::string& viewId,
                                                              const std::vector<doc::DimensionRef>& refs) const;

private:
    DrawingHost& self() { return s_; }
    DrawingHost& self() const { return s_; }
    Result<BBox3> modelBox(const std::string& file, const std::string& element);
    std::optional<drawing::PartsListAssembly> partsListAssemblyOf(const doc::Element& drawing, const doc::Sheet& sheet) const;
    regen::StatePtr cutModelState(const std::string& file, const std::string& element);
    drawing::SheetGraphics composedSheet(size_t si, const std::shared_ptr<const std::map<std::string, regen::DrawingModel>>& ms) const;
    void noteDimensionRefs(const std::string& dimId);
    void noteSectionWarnings(const std::string& viewId);
    std::string undimKey(const std::string& sheetId, const std::set<std::string>& views, const std::shared_ptr<const void>& models) const;
    std::vector<drawing::MarkPreview> unplacedMarksNow(const doc::Element& el, size_t si,
                                                       const std::shared_ptr<const std::map<std::string, regen::DrawingModel>>& ms,
                                                       const std::vector<std::string>& views, const std::set<std::string>& only) const;
    Result<std::string> addCutAssemblyView(size_t sheetIndex, const Json& def);
    regen::DrawingModel cutAssemblyModel(const std::string& file, const std::string& element) const;
    Result<drawing::CutAssembly> cutAssemblyContent(const doc::Sheet& sheet, const std::string& file, const std::string& element,
                                                    const std::string& quantity) const;
    std::optional<double> cutViewThickness(const doc::Sheet& sheet, const doc::DrawingView& v) const;
    void autoNameDrawing(doc::Document& nd, const std::string& file, const std::string& element) const;
    Result<drawing::SheetGraphics> specificationSheet(const std::string& pageId) const;
    Result<std::map<std::string, std::string>> specificationTitleDefaults(const std::string& pageId) const;

    mutable DrawingHost s_;
};

}
