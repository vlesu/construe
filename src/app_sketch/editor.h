// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_sketch/sketch_types.h"
#include "app_sketch/app_sketch_export.h"
#include "app_sketch/sketch_annotations.h"
#include "app_sketch/sketch_geometry.h"
#include "app_sketch/tools.h"
#include "base_error/error.h"
#include "base_json/json.h"
#include "base_geom/math.h"
#include "expr/quantity.h"
#include "sketch/data.h"
#include "sketch/trim.h"

#include <QColor>
#include <QMetaObject>
#include <QPoint>
#include <QPointF>
#include <QRectF>
#include <QString>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

class QLineEdit;
class QDialog;
class QObject;
class QWidget;

namespace construe::app_widgets {
class TextBox;
class ToleranceBox;
}

namespace construe::api {
class Session;
}

namespace construe::app_widgets {
class PatternBox;
}

namespace construe::app {
class View;
class ViewportTool;
}

namespace construe::app_sketch {

class CONSTRUE_APP_SKETCH_API SketchEditor {
public:
    using Tool = app::SketchTool;
    using SlotMode = app::SketchSlotMode;

    virtual ~SketchEditor();

    virtual app::ViewportTool* viewTool() = 0;

    virtual void open(const std::string& featureId) = 0;
    virtual void close() = 0;
    virtual bool isOpen() const = 0;
    virtual const std::string& feature() const = 0;
    virtual void refresh() = 0;
    virtual std::optional<api::SketchState> state() const = 0;
    virtual std::optional<std::pair<Point2, Point2>> localBounds() const = 0;
    virtual std::optional<Point2> toLocal(const QPointF& screen) const = 0;

    virtual void setTool(Tool t, const std::string& constraintType = {}) = 0;
    virtual Tool tool() const = 0;
    virtual void setCenterlineTool() = 0;
    virtual bool centerline() const = 0;
    virtual void setPolygonTool(bool inscribed) = 0;
    virtual void setPolygonSides(int n) = 0;
    virtual void setStarRays(int n) = 0;
    virtual void setSlotTool(SlotMode m) = 0;
    virtual void startTangentArc() = 0;
    virtual void startExtend() = 0;
    virtual void startCorner() = 0;
    virtual void startCornerTool(Tool t) = 0;
    virtual void startMirror() = 0;
    virtual void startOffset() = 0;
    virtual void startPattern(bool circular) = 0;
    virtual void startFormulaCurve() = 0;
    virtual void splitSelectionAtIntersections() = 0;
    virtual void toggleConstruction() = 0;
    virtual bool constructionMode() const = 0;
    virtual void setGridOn(bool on) = 0;
    virtual bool gridOn() const = 0;
    virtual void setConstraintsShown(bool on) = 0;
    virtual bool constraintsShown() const = 0;
    virtual void setCommandCheck(std::function<bool(const QString& objectName)> check) = 0;
    virtual bool escape() = 0;
    virtual bool leaveTools(bool apply) = 0;
    virtual void dropPending() = 0;
    virtual bool inlineEditOpen() const = 0;
    virtual bool isWiggling() const = 0;

    virtual std::vector<std::string> selection() const = 0;
    virtual void selectAll() = 0;
    virtual void deleteSelection() = 0;
    virtual void unlinkSelection() = 0;
    virtual bool selectionHasGroupMember() const = 0;
    virtual bool selectionHasCurve() const = 0;
    virtual void refineSelectionAt(const QPointF& at, const QPoint& globalPos) = 0;
    virtual void setPanelHover(const std::string& constraintId) = 0;

    virtual void applyConstraint(const std::string& type) = 0;
    virtual void previewConstraint(const std::string& type) = 0;
    virtual void clearConstraintPreview() = 0;
    virtual void startDimensionFromSelection() = 0;
    virtual bool dimensionAutoSelected() const = 0;
    virtual void editDimension(const std::string& constraintId) = 0;
    virtual void toggleDriven(const std::string& constraintId) = 0;
    virtual void toggleDiametral(const std::string& constraintId) = 0;
    virtual bool diametralApplicable(const std::string& constraintId) const = 0;
    virtual bool isWeak(const std::string& id) const = 0;
    virtual const sketch::Constraint* dimensionConstraint(const std::string& constraintId) const = 0;
    virtual api::FullyDefineLayout dimensionLabelLayout() const = 0;

    virtual QString dofText() const = 0;
    virtual QColor dofColor() const = 0;

    virtual QMetaObject::Connection onStatusChanged(QObject* ctx, std::function<void()> f) = 0;
    virtual QMetaObject::Connection onHint(QObject* ctx, std::function<void(const QString& text)> f) = 0;
    virtual QMetaObject::Connection onToolHintEnded(QObject* ctx, std::function<void(const QString& text)> f) = 0;
    virtual QMetaObject::Connection onCommandFailed(QObject* ctx,
                                                    std::function<void(const Error& e, const QString& text)> f) = 0;
    virtual QMetaObject::Connection onNotice(QObject* ctx, std::function<void(const QString& text, bool undoable)> f) = 0;
    virtual QMetaObject::Connection onMadeDriven(QObject* ctx,
                                                 std::function<void(const QString& text, const QString& constraintId)> f) = 0;
    virtual QMetaObject::Connection onYieldedAuto(
        QObject* ctx,
        std::function<void(const QString& text, const QString& constraintId, const std::vector<Json>& restore)> f) = 0;
    virtual QMetaObject::Connection onSelectionPicked(QObject* ctx, std::function<void(const QPointF& at)> f) = 0;
    virtual QMetaObject::Connection onEscapeBottom(QObject* ctx, std::function<void()> f) = 0;
};

CONSTRUE_APP_SKETCH_API double sketchCurveWidth(bool selected, bool hovered);
CONSTRUE_APP_SKETCH_API double sketchPointMarkerPx(bool standalone, bool emphasized);
CONSTRUE_APP_SKETCH_API std::vector<std::string> sketchDimensionPicksOfSelection(app::SketchTool current,
                                                                                 const std::vector<std::string>& selection);
CONSTRUE_APP_SKETCH_API QString sketchCornerDefaultText(std::optional<double> neighbourMm, expr::LengthUnit unit);

CONSTRUE_APP_SKETCH_API std::unique_ptr<SketchEditor> createSketchEditor(api::Session& session, app::View& view);
CONSTRUE_APP_SKETCH_API QString sketchToolHint(app::SketchTool t);

CONSTRUE_APP_SKETCH_API const std::optional<sketch::TrimPlan>& sketchTrimPreview(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API QLineEdit* sketchInlineEditor(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API QLineEdit* sketchInlineToleranceEditor(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API QString sketchDimensionText(const SketchEditor& e, const std::string& constraintId);
CONSTRUE_APP_SKETCH_API std::optional<QRectF> sketchLabelRect(const SketchEditor& e, const std::string& constraintId);
CONSTRUE_APP_SKETCH_API std::optional<QRectF> sketchGlyphRect(const SketchEditor& e, const std::string& constraintId);
CONSTRUE_APP_SKETCH_API QWidget* sketchPatternBox(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API QWidget* sketchPrimitiveBox(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API QPointF sketchToScreen(const SketchEditor& e, const Point2& local);
CONSTRUE_APP_SKETCH_API std::optional<QPointF> sketchScreenPosOfEntity(const SketchEditor& e, const std::string& id);
CONSTRUE_APP_SKETCH_API std::optional<app::DimPrims> sketchDimensionPrims(const SketchEditor& e, const std::string& constraintId);
CONSTRUE_APP_SKETCH_API app_widgets::ToleranceBox* sketchToleranceBox(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API app_widgets::TextBox* sketchTextBox(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API QLineEdit* sketchDrawInput(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API app_widgets::PatternBox* sketchPatternBoxApi(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API QDialog* sketchFormulaDialog(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API QString sketchEqualHint(const SketchEditor& e, bool raw = false);
CONSTRUE_APP_SKETCH_API QString sketchDirectionHint(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API QString sketchArcTangentHint(const SketchEditor& e, bool raw = false);
CONSTRUE_APP_SKETCH_API QString sketchArcCenterHint(const SketchEditor& e, bool raw = false);
CONSTRUE_APP_SKETCH_API std::vector<std::string> sketchShownHintKeys(const SketchEditor& e, bool raw = false);
CONSTRUE_APP_SKETCH_API std::set<std::string> sketchDismissedHints(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API bool sketchTabPick(SketchEditor& e, const QPoint& at, bool back);
CONSTRUE_APP_SKETCH_API bool sketchTabPicking(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API void sketchDropTabPick(SketchEditor& e);
CONSTRUE_APP_SKETCH_API QString sketchToolTipAt(const SketchEditor& e, const QPoint& at);
CONSTRUE_APP_SKETCH_API QString sketchErrorSource(const SketchEditor& e, const Error& error);
CONSTRUE_APP_SKETCH_API const char* sketchEntityColorToken(const SketchEditor& e, const std::string& id);
CONSTRUE_APP_SKETCH_API double sketchPointMarkerSize(const SketchEditor& e, const std::string& pointId);
CONSTRUE_APP_SKETCH_API int sketchPolygonSides(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API int sketchStarRays(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API std::string sketchConstraintType(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API std::vector<std::string> sketchDimensionPicks(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API std::string sketchToolHoverId(const SketchEditor& e);
struct SketchDimensionPreview {
    sketch::Constraint c;
    QPointF label;
    std::shared_ptr<const sketch::SketchData> data;
};
CONSTRUE_APP_SKETCH_API std::optional<SketchDimensionPreview> sketchDimensionPreview(const SketchEditor& e);
struct SketchClickPreview {
    Json items;
    std::map<std::string, Point2> points;
    std::set<std::string> dropped;
};
CONSTRUE_APP_SKETCH_API std::optional<SketchClickPreview> sketchClickPreview(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API std::optional<api::SketchState> sketchConstraintPreview(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API std::optional<sketch::ExtendPlan> sketchExtendPreview(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API std::vector<std::vector<QPointF>> sketchRubberPolylines(const SketchEditor& e, const Point2& cursor);
CONSTRUE_APP_SKETCH_API std::vector<std::vector<QPointF>> sketchShownRubber(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API std::vector<std::vector<QPointF>> sketchPatternPreview(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API app::Snap sketchHoverSnap(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API std::optional<Point2> sketchMidpointMarker(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API std::string sketchDragSnapPoint(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API std::string sketchFreedomPoint(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API std::vector<Point2> sketchFreedomDirections(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API std::optional<Point2> sketchShownPoint(const SketchEditor& e, const std::string& id);
CONSTRUE_APP_SKETCH_API std::vector<Point2> sketchLastWiggleTrace(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API app::Hit sketchHoverHit(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API std::vector<app::Hit> sketchClickHits(const SketchEditor& e, const QPointF& at);
CONSTRUE_APP_SKETCH_API QString sketchHitCaption(const SketchEditor& e, const app::Hit& h);
CONSTRUE_APP_SKETCH_API std::string sketchSplitPending(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API std::string sketchPrimitiveEditing(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API std::string sketchCornerPending(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API std::optional<std::array<QPointF, 4>> sketchUnderlayScreenQuad(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API bool sketchUnderlayPointsActive(const SketchEditor& e);
CONSTRUE_APP_SKETCH_API size_t sketchImportPreviewCount(const SketchEditor& e);

}
