// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_sketch/sketch_ops.h"
#include "app_widgets/text_box_api.h"
#include "app_widgets/tolerance_editor_api.h"
#include "app_sketch/draw_input_edit.h"
#include "app_sketch/inline_dimension_edit.h"
#include "app_widgets/pattern_box_api.h"
#include "app_widgets/pick_cycle.h"
#include "app_widgets/primitive_box_api.h"
#include "app_sketch/sketch_annotations.h"
#include "app_sketch/sketch_geometry.h"
#include "app_sketch/sketch_picker.h"
#include "app_sketch/drag_equal.h"
#include "app_sketch/sketch_tool_traits.h"
#include "app_sketch/snap.h"
#include "app_view/view.h"
#include "sketch/trim.h"
#include "api_sketch/sketch_types.h"
#include "sketch/spline_edit.h"
#include "regen/part_model.h"

#include <QColor>
#include <QLineEdit>
#include <QObject>
#include <QElapsedTimer>
#include <QImage>
#include <QPointer>
#include <QTimer>

#include <algorithm>
#include <array>
#include <memory>
#include <functional>
#include <initializer_list>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

class QMenu;

namespace construe::app {

class OrderedSelection {
public:
    OrderedSelection() = default;
    OrderedSelection(std::initializer_list<std::string> ids) {
        for (const auto& i : ids) insert(i);
    }
    bool count(const std::string& id) const { return std::find(v_.begin(), v_.end(), id) != v_.end(); }
    bool insert(const std::string& id) {
        if (count(id)) return false;
        v_.push_back(id);
        return true;
    }
    bool erase(const std::string& id) {
        auto it = std::find(v_.begin(), v_.end(), id);
        if (it == v_.end()) return false;
        v_.erase(it);
        return true;
    }
    void clear() { v_.clear(); }
    bool empty() const { return v_.empty(); }
    size_t size() const { return v_.size(); }
    auto begin() const { return v_.begin(); }
    auto end() const { return v_.end(); }

private:
    std::vector<std::string> v_;
};

double sketchCurveWidth(bool selected, bool hovered);

class FormulaCurveDialog;

class SketchEditor : public QObject, public ViewportTool {
    Q_OBJECT
public:
    using Tool = SketchTool;

    SketchEditor(api::Session& session, View& view, QObject* parent = nullptr);
    const std::optional<sketch::TrimPlan>& trimPreview() const { return trimPreview_; }
    const Snap& dragSnap() const { return dragSnap_; }
    const Snap& hoverSnap() const { return hoverSnap_; }
    const std::string& dragSnapPoint() const { return dragSnapPoint_; }
    std::optional<Point2> midpointMarker() const;
    const std::optional<sketch::ExtendPlan>& extendPreview() const { return extendPreview_; }
    const std::string& splitPending() const { return splitCurve_; }
    void startExtend();
    void splitSelectionAtIntersections();
    void startCorner();
    void setGridOn(bool on);
    bool gridOn() const { return gridOn_; }
    double gridStep() const;
    const std::string& cornerPending() const { return cornerFirst_; }
    std::vector<std::vector<QPointF>> rubberPolylines(const Point2& cur) const;
    std::vector<std::vector<QPointF>> shownRubber() const;
    struct ClickPreview {
        Json items;
        std::map<std::string, Point2> points;
        std::map<std::string, double> radii;
        std::map<std::string, sketch::SolvedState::EllipseShape> ellipses;
        std::set<std::string> dropped;
        QPointF cursor;
        bool ctrl = false;
        std::set<std::string> dismissed;
        std::vector<Point2> clicks;
        std::string chainEnd;
        QString typed;
        int tool = 0;
        uint64_t revision = 0;
    };
    const std::optional<ClickPreview>& clickPreview() const { return clickPreview_; }
    void updateClickPreview();
    bool constraintsShown() const { return showConstraints_; }
    void setConstraintsShown(bool on);
    std::optional<QRectF> glyphRect(const std::string& constraintId) const;

    void open(const std::string& featureId);
    void close();
    bool isOpen() const { return !feature_.empty(); }
    const std::string& feature() const { return feature_; }
    QString errorSource(const Error& e) const;
    void refresh();

    void setTool(Tool t, const std::string& constraintType = {});
    void setCenterlineTool() { setTool(Tool::Line); centerline_ = true; }
    void toggleConstruction();
    bool constructionMode() const { return drawConstruction_; }
    void setConstructionMode(bool on);
    Tool tool() const { return tool_; }
    const std::string& constraintType() const { return constraintType_; }
    static QString toolHint(Tool t);
    bool dimensionAutoSelected() const { return tool_ == Tool::Dimension && dimAutoSelected_ && !selection_.empty(); }
    bool centerline() const { return centerline_; }
    std::optional<std::pair<Point2, Point2>> localBounds() const;
    void setPolygonTool(bool inscribed);
    bool polygonInscribed() const { return polygonInscribed_; }
    int polygonSides() const { return polygonSides_; }
    using SlotMode = SketchSlotMode;
    void setSlotTool(SlotMode m);
    SlotMode slotMode() const { return slotMode_; }
    void setStarRays(int n);
    int starRays() const { return starRays_; }
    app_widgets::PrimitiveBox* primitiveBox() const { return primitiveBox_; }
    const std::string& primitiveEditing() const { return primitiveEditing_; }
    void setPolygonSides(int n);
    bool escape();
    bool leaveTools(bool apply);
    void deleteSelection();
    void startTangentArc();
    void applyConstraint(const std::string& type);
    void previewConstraint(const std::string& type);
    void clearConstraintPreview();
    const std::optional<api::SketchState>& constraintPreview() const { return preview_; }
    void selectAll();
    void setCommandCheck(std::function<bool(const QString& objectName)> check) { commandCheck_ = std::move(check); }
    void startDimensionFromSelection();
    static std::vector<std::string> dimensionPicksOfSelection(Tool current, const OrderedSelection& selection);
    void editDimension(const std::string& constraintId) { openInlineEdit(constraintId); }
    bool isWeak(const std::string& id) const;
    void strengthenWeak(const std::string& weakId);
    void toggleDriven(const std::string& constraintId);
    void toggleDiametral(const std::string& cid);
    bool diametralApplicable(const std::string& cid) const;
    const sketch::Constraint* dimensionConstraint(const std::string& cid) const;
    void startMirror();
    void startTransform(Tool t);
    void startOffset();
    void startFormulaCurve();
    void editFormulaCurve(const std::string& id);
    void formulaToSpline(const std::string& id);
    FormulaCurveDialog* formulaDialog() const { return formulaDialog_; }
    void startOffsetEdit(const std::string& groupId, const QPointF& at);
    void startPattern(bool circular);
    void startCornerTool(Tool t);
    static QString cornerDefaultText(std::optional<double> neighbourMm, expr::LengthUnit unit);
    void unlinkSelection();
    bool selectionHasGroupMember() const;
    bool selectionHasCurve() const;
    app_widgets::PatternBox* patternBox() const { return patternBox_; }
    const std::string& patternEditing() const { return patternEditing_; }
    std::vector<std::vector<QPointF>> patternPreview() const;
    QString directionHint() const;
    QString equalHint(bool raw = false) const;
    QString arcTangentHint(bool raw = false) const;
    QString arcCenterHint(bool raw = false) const;
    std::vector<std::string> shownHintKeys(bool raw = false) const;
    QString hintName(const std::string& key) const;
    const std::set<std::string>& dismissedHints() const { return dismissedHints_.keys(); }
    QLineEdit* drawInput() const { return drawEdit_.editor() ? drawEdit_.editor()->widget() : nullptr; }
    app_widgets::TextBox* textBox() const { return textBox_; }
    app_widgets::ToleranceBox* toleranceBox() const { return toleranceBox_; }
    QString toolTipAt(const QPoint& at) const override;
    QString dimensionText(const std::string& constraintId) const;
    static double pointMarkerPx(bool standalone, bool emphasized);
    double pointMarkerPx(const std::string& pointId) const;
    struct DimPreview {
        sketch::Constraint c;
        QPointF label;
        std::shared_ptr<const sketch::SketchData> data;
        std::shared_ptr<const api::SketchState> state;
    };
    const std::vector<std::string>& dimensionPicks() const { return picked_; }
    std::string toolHoverId() const;
    const std::optional<DimPreview>& dimensionPreview() const { return dimPreview_; }

public:
    sketch::SketchData dataWithProjections() const;
    void dropPending();
    bool inlineEditOpen() const { return inlineEdit_.isOpen(); }

    QString dofText() const;
    QColor dofColor() const;

    QPointF toScreen(const Point2& local) const;
    std::optional<Point2> toLocal(const QPointF& screen) const;
    std::optional<QPointF> screenPosOfEntity(const std::string& id) const;
    std::optional<QRectF> labelRect(const std::string& constraintId) const;
    std::optional<DimPrims> dimensionPrims(const std::string& constraintId) const;
    api::FullyDefineLayout dimensionLabelLayout() const;
    const OrderedSelection& selection() const { return selection_; }
    std::optional<api::SketchState> state() const { return state_; }
    QColor entityColor(const std::string& id) const;
    const char* entityColorToken(const std::string& id) const;
    bool hoveredReference(const std::string& id) const;
    QLineEdit* inlineEditor() const { return inlineEdit_.editor() ? inlineEdit_.editor()->widget() : nullptr; }
    QLineEdit* inlineToleranceEditor() const {
        return inlineEdit_.toleranceEditor() ? inlineEdit_.toleranceEditor()->widget() : nullptr;
    }

    bool mousePress(QMouseEvent*) override;
    bool mouseMove(QMouseEvent*) override;
    bool mouseRelease(QMouseEvent*) override;
    bool mouseDoubleClick(QMouseEvent*) override;
    bool keyPress(QKeyEvent*) override;
    void paint(QPainter&) override;
    void paintSketch(QPainter& p);
    void paintEqualSample(QPainter& p, const std::string& id) const;
    void paintSnap(QPainter& p, const Snap& sn);
    void leave() override;

signals:
    void statusChanged();
    void hint(const QString& text);
    void toolHintEnded(const QString& text);
    void commandFailed(const construe::Error& e, const QString& text = QString());
    void notice(const QString& text, bool undoable);
    void madeDriven(const QString& text, const QString& constraintId);
    void yieldedAuto(const QString& text, const QString& constraintId, const QList<Json>& restore);
    void selectionPicked(const QPointF& at);
    void escapeBottom();

private:
    const sketch::SketchData* data() const;
    const sketch::SketchData* displayData() const;
    mutable std::shared_ptr<sketch::SketchData> display_;
    mutable const sketch::SketchData* displayKey_ = nullptr;
    mutable uint64_t displayRev_ = 0;
    mutable bool buildingDisplay_ = false;
    QString toolHint_;
    std::string axisAt(const QPointF& s) const;
    SketchGeometry geo() const;
    SketchAnnotations annotations() const;
    Point2 pointPos(const std::string& id) const { return geo().pointPos(id); }
    Snap snapAt(const QPointF& screen, bool suppress, const std::set<std::string>& exclude = {}) const;
    Snap snapAtWith(const QPointF& screen, bool suppress, const std::set<std::string>& exclude,
                    const std::set<std::string>& dismissed) const;
    Snap hoverSnapAt(const QPointF& screen, bool suppress, const std::set<std::string>& dismissed) const;
    std::string projectionFor(Json& items, const std::string& source) const;
    Hit hitAt(const QPointF& screen) const;
    std::vector<Json> yieldAutoConstraints(const std::vector<std::string>& added);
    std::map<std::string, QString> autoConstraintNames() const;
    const std::vector<DrawBody>* bodyTargets() const;
    std::optional<std::pair<std::string, bool>> bodyTargetAt(const QPointF& s) const;
    std::optional<TargetSpec> targetSpec() const;
    ToolTarget toolTargetAt(const QPointF& s) const;
    std::optional<std::pair<Point2, Point2>> sourceLine(const std::string& source) const;
    ToolTarget toolHover_;
    mutable const void* targetsKey_ = nullptr;
    mutable std::shared_ptr<const std::vector<regen::BodyTarget>> targetsHold_;
    mutable std::vector<DrawBody> targetsBodies_;
    std::string trimCurveAt(const QPointF& screen) const;
    void clickProject(const QPointF& s);
    std::optional<Point2> chainTangent() const;

    void updateTrimPreview();
    void clickTrim(const QPointF& s);
    void updateExtendPreview();
    void clickExtend(const QPointF& s);
    void clickSplit(const QPointF& s);
    void clickCorner2(const QPointF& s);
    void clickMirror(const QPointF& s);
    void corner(const std::string& point, const QPointF& s);
    void clickSource(const QPointF& s);
    void startSourcePick(Tool t);
    void clickPatternCenter(const QPointF& s);
    void openPatternBox(const PatternBoxValues& v, const std::string& editing);
    void clickStar(const QPointF& s, bool suppress);
    void clickSlot(const QPointF& s, bool suppress);
    std::optional<Json> slotParams(const Point2& cur, std::optional<double> width = std::nullopt) const;
    bool applySlotInput(const QString& typed);
    bool openPrimitiveBox(const std::string& memberId, const QPointF& at);
    void primitiveAccepted();
    void primitiveClosed();
    bool createPrimitive(const char* undoKey, const std::string& type, const Json& params,
                         const std::vector<std::pair<std::string, Snap>>& snaps);
    app_widgets::PrimitiveBox* primitiveBox_ = nullptr;
    std::string primitiveEditing_;
    int starRays_ = 5;
    SlotMode slotMode_ = SlotMode::Centers;
    void patternAccepted();
    std::optional<Hit::Kind> otherSketchEntity(const std::string& sketchId, const std::string& entity) const;
    bool previewModelRefs(sketch::SketchData& sd, Json& params) const;
    void patternClosed();
    app_widgets::PatternBox* patternBox_ = nullptr;
    std::string patternEditing_;
    void clickOffset(const QPointF& s);
    void clickCorner(const QPointF& s);
    std::string cornerPoint_;
    std::vector<std::string> pending_;
    std::vector<Point2> transformPts_;
    bool startingTransform_ = false;
    void clickTransform(const QPointF& s);
    std::optional<Point2> transformPoint(const QPointF& s) const;
    std::optional<api::sketchops::Motion> transformMotion(const Point2& p) const;
    bool applyTransform(const api::sketchops::Motion& m, int copies);
    bool applyTransformInput();
    std::vector<std::vector<QPointF>> transformPreview() const;
    bool sourcePick_ = false;
    int offsetSide_ = 1;
    bool offsetContour_ = false;
    std::vector<std::string> offsetEdges_;
    std::map<std::string, sketch::Projection> offsetEdgeGeometry_;
    std::string offsetEditing_;
    void offsetChoice(const std::string& curve, const QPointF& s);
    std::string offsetCurveAt(const QPointF& s) const;
    void openOffsetValue(const QPointF& s, const QString& value, const char* hintKey);
    void toggleOffsetSource(const QPointF& s);
    void setOffsetEdges(std::vector<std::string> edges);
    bool applyOffsetInput();
    sketch::SketchData offsetData(std::vector<std::string>& sources) const;
    std::vector<std::vector<QPointF>> offsetPreview(std::vector<std::vector<QPointF>>& edges) const;
    std::string lengthText(double mm) const;
    std::string angleText(double rad) const;
    void supplementaryAngle(const std::string& cid);

    bool commitItems(const Json& items, const std::string& groupKey, std::map<std::string, std::string>* ids = nullptr);
    std::map<std::string, double> curveSizes(const sketch::SolvedState* st = nullptr) const;
    int weakestHint(const Json& items) const;
    struct ResolvedItems {
        Json items;
        std::optional<api::SketchState> state;
        std::vector<Json> dropped;
    };
    ResolvedItems resolveHints(const Json& items) const;
    std::optional<Json> captureClick(const QPointF& s, bool suppress);
    struct TypedSizes {
        std::vector<std::string> texts;
        std::vector<double> values;
        QString error;
    };
    TypedSizes typedSizes() const;
    std::optional<Point2> typedClickPoint(const std::vector<double>& values) const;
    bool clickPreviewCurrent() const;
    QString typedText() const;
    bool capturing_ = false;
    std::optional<Json> captured_;
    std::optional<ClickPreview> clickPreview_;
    void clickLine(const QPointF& s, bool suppress);
    void clickRectangle(const QPointF& s, bool suppress);
    void clickCircle(const QPointF& s, bool suppress);
    void clickArc3(const QPointF& s, bool suppress);
    void clickCenterRectangle(const QPointF& s, bool suppress);
    void clickPolygon(const QPointF& s, bool suppress);
    void clickCircle3(const QPointF& s, bool suppress);
    void clickEllipse(const QPointF& s, bool suppress);
    void clickEllipseArc(const QPointF& s, bool suppress);
    void clickSpline(const QPointF& s, bool suppress);
    void finishSpline(bool closed);
    void clickArcCenter(const QPointF& s, bool suppress);
    void clickTangentArc(const QPointF& s, bool suppress);
    bool createTangentArc(const std::string& fromPoint, const std::string& fromCurve, const Point2& tangent, Point2 end,
                          const Snap& endSnap, std::string* newEnd, bool suppress = false);
    struct TangentArcHints {
        std::string center;
        std::vector<std::string> endTangents;
    };
    TangentArcHints tangentArcHints(const std::string& fromPoint, const std::string& fromCurve, const Point2& tangent,
                                    const Point2& end, const Snap& endSnap, bool raw) const;
    TangentArcHints tangentArcHintsAtCursor(bool raw) const;
    void clickPoint(const QPointF& s, bool suppress);
    void clickText(const QPointF& s, bool suppress);
    void textAccepted(const TextBoxValues& v);
    void clickDimension(const QPointF& s);
    void clickConstraint(const QPointF& s);
    void placeConstraint(const std::string& type);
    void showConstraintProgress();
    bool clickConstructionMode(const QPointF& s);
    void setCurvesConstruction(const std::vector<std::string>& curves, bool construction);
    void createDimension(const std::optional<QPointF>& kindAt, const QPointF& labelAt);
    std::optional<DimPreview> computeDimensionPreview(const QPointF& at) const;
    void restartDimensionPreview();
    bool resolveBodyPicks();
    bool resolveBodyPicks(std::vector<std::string>& ids);
    void openInlineEdit(const std::string& constraintId);
    void finishInlineEdit(bool apply) { inlineEdit_.finish(apply); }
    std::optional<std::string> dimensionKind(const std::vector<std::string>& ids, const QPointF& at) const;
    void resetToolState();
public:
    std::vector<Hit> clickHits(const QPointF& at) const;
    QString hitCaption(const Hit& h) const;
    bool tabPick(const QPoint& at, bool back);
    bool tabPicking() const { return tabPick_.has_value(); }
    void dropTabPick();
    const Hit& hoverHit() const { return hover_; }
    void setPanelHover(const std::string& constraintId);
    void refineSelectionAt(const QPointF& at, const QPoint& globalPos) { showPickOtherList(at, globalPos); }
private:
    void dimensionMenu(const std::string& constraintId, const QPoint& globalPos);
    void pointMenu(const std::string& pointId, const QPoint& globalPos);
    void formulaCurveMenu(const std::string& curveId, const QPoint& globalPos);
    QString formulaCheck(const Json& formula) const;
    FormulaCurveDialog* formulaDialog_ = nullptr;
    void projectionMenu(const std::string& id, const QPoint& globalPos);
    void splineMenu(const std::string& id, const QPoint& globalPos);
    void editSpline(const std::string& id, const sketch::SplineEditOp& op);
    void detachProjections(const std::string& clicked);
    void addPickOther(QMenu& menu, bool& chosen) const;
    void showPickOtherList(const QPointF& at, const QPoint& globalPos);
    void clickPatternLine(const QPointF& s);
    void addPointWithSnap(Json& items, const std::string& tempId, const Point2& p, const Snap& snap);
    void snapConstraint(Json& items, const std::string& tempId, const Snap& snap) const;
    struct DirectionSnap {
        std::string type;
        std::string other;
        Point2 end = Point2::Zero();
        std::string alsoTangent;
    };
    DirectionSnap directionSnap(const Point2& a, const Point2& b, bool raw = false) const;
    DirectionSnap freeEndDirection(const Point2& a, const Snap& sn, bool raw = false) const;
    std::optional<api::sketchops::EqualMatch> equalSnap(bool radius, double value, bool raw = false, double tolScale = 1,
                                                                std::optional<Point2> dir = std::nullopt) const;
    std::vector<std::string> arc3Tangents(const Point2& a, const Point2& b, const Point2& m, bool raw = false) const;
    std::vector<std::string> arcEndTangents(const Point2& c, const Point2& a, const Snap& sa, const Point2& b, const Snap& sb,
                                            bool raw = false) const;
    std::string arcEnteredAt(const std::string& point, const Point2& dir, bool raw = false) const;
    std::string directionHintKey(bool raw) const;
    bool hintDismissed(const std::string& key) const { return dismissedHints_.contains(key); }
    bool dismissShownHints();
    snap::DismissedHints dismissedHints_;

    api::Session& session_;
    View& view_;
    std::string feature_;
    std::optional<api::SketchState> state_;
    std::optional<api::SketchState> preview_;
    Tool tool_ = Tool::Select;
    std::string constraintType_;

    std::vector<Point2> clicks_;
    bool polygonInscribed_ = true;
    int polygonSides_ = 6;
    DrawInputEdit drawEdit_;
    std::string drawSize_;
    bool sizeInputStep() const;
    app_widgets::TextBox* textBox_ = nullptr;
    app_widgets::ToleranceBox* toleranceBox_ = nullptr;
    std::string toleranceDim_;
    void openToleranceBox(const std::string& cid);
    void toleranceAccepted(const Json& tol);
    void toleranceRemoved();
    Snap textSnap_;
    std::string textEditing_;
    void openDrawInput(const QString& first, std::optional<expr::Dim> dim, bool selectAll);
    bool applyDrawInput();
    int linkedGroupsOf(const std::vector<std::string>& curves) const;
    std::vector<Snap> clickSnaps_;
    std::string chainEndPoint_;
    std::string chainStartPoint_;
    std::string chainEndCurve_;
    static constexpr const char* CHAIN_FROM_VERTEX = "~vertex";
    std::string chainEndSource_;
    Point2 chainEndPos_ = Point2::Zero();
    Point2 chainEndPos() const;
    std::string tangentArcSourceAt(const Snap& sn) const;
    bool startTangentArcAt(const Snap& sn);
    bool returnToLine_ = false;
    bool centerline_ = false;
    bool drawConstruction_ = false;
    bool dimAutoSelected_ = false;
    std::set<std::string> lastDrawn_;
    double arcSweep_ = 0;
    std::optional<double> lastArcAngle_;
    std::optional<sketch::TrimPlan> trimPreview_;
    std::optional<sketch::ExtendPlan> extendPreview_;
    std::string splitCurve_;
    std::vector<QPointF> trimPath_;
    bool trimPress_ = false;
    bool gridOn_ = false;
    std::string cornerFirst_;
    Point2 cornerFirstPick_ = Point2::Zero();
    Point2 splitFirst_ = Point2::Zero();
    std::string hoverLine_;
    qint64 hoverLineSince_ = 0;
    std::string wokenLine_;
    QElapsedTimer clock_;
    QPointF cursor_;
    bool cursorValid_ = false;
    bool ctrlHeld_ = false;
    Snap hoverSnap_;

    std::vector<std::string> picked_;
    std::vector<QPointF> pickClicks_;
    std::optional<DimPreview> dimPreview_;
    QTimer* dimPreviewTimer_ = nullptr;
    QPointF dimPreviewAt_;
    OrderedSelection selection_;
    Hit hover_;
    std::function<bool(const QString&)> commandCheck_;

    bool pressed_ = false;
    QPointF pressPos_;
    Hit pressHit_;
    PickCycle<Hit> cycle_;
    struct TabPick {
        QPoint pos;
        std::vector<Hit> cands;
        int index = 0;
    };
    std::optional<TabPick> tabPick_;
    std::optional<Hit> takeTabPick(const QPoint& at);
    std::vector<std::string> cycleSelection_;
    QPointF menuAt_;
    bool dragging_ = false;
    bool boxing_ = false;
    bool showConstraints_ = true;
    std::string labelDrag_;
    std::string glyphDrag_;
    Point2 glyphDragFrom_ = Point2::Zero(), glyphDragAt_ = Point2::Zero();
    Point2 labelDragFrom_ = Point2::Zero(), labelDragAt_ = Point2::Zero();
    void finishBox(bool add);
    std::optional<api::SketchState> dragState_;
    std::vector<DragSnapPoint> dragPoints_;
    Point2 dragGrab_ = Point2::Zero();
    std::set<std::string> dragExclude_;
    Snap dragSnap_;
    std::string dragSnapPoint_;
    void beginDragSnaps(const std::string& entity, const Point2& grab);
    void clearDragSnaps();
    Point2 dragSnapTarget(const Point2& cursor, bool suppress);
    std::optional<DragEqual> dragEqual_;
    Point2 dragEqualFrom_ = Point2::Zero();
    std::optional<DragEqual> dragEqualOf(const Point2& target, bool raw) const;
    double snapTolMm() const;
    Json dragSnapItems() const;
    void endDrag();

    InlineDimensionEdit inlineEdit_;

public:
    bool isWiggling() const { return wiggle_.has_value(); }
    const std::vector<Point2>& freedomDirections() const { return freedomDirs_; }
    const std::string& freedomPoint() const { return freedomPoint_; }
    std::optional<Point2> shownPoint(const std::string& id) const;
    const std::vector<Point2>& lastWiggleTrace() const { return wiggleTrace_; }
    void startWiggle(const std::string& pointId);
    void stopWiggle();
private:
    void updateFreedom();
    void paintFreedom(QPainter& p) const;
    void wiggleFrame();
    std::string freedomPoint_;
    uint64_t freedomRevision_ = 0;
    std::vector<Point2> freedomDirs_;
    struct Wiggle {
        std::string point;
        std::vector<Point2> dirs;
        Point2 origin = Point2::Zero();
        double amplitude = 0;
        QElapsedTimer clock;
    };
    std::optional<Wiggle> wiggle_;
    std::vector<Point2> wiggleTrace_;
    QTimer* wiggleTimer_ = nullptr;

public:
    std::optional<std::array<QPointF, 4>> underlayScreenQuad() const;
    void startUnderlayPoints(std::function<void(int)> progress, std::function<void(const Point2&, const Point2&)> done,
                             std::function<void()> cancelled);
    void cancelUnderlayPoints();
    bool underlayPointsActive() const { return underlayPick_.has_value(); }
    void setImportPreview(std::vector<std::vector<Point2>> polylines);
    size_t importPreviewCount() const { return importPreview_.size(); }
private:
    std::vector<std::vector<Point2>> importPreview_;
    void paintImportPreview(QPainter& p) const;
    void paintUnderlay(QPainter& p) const;
    bool underlayPointPress(const QPointF& at);
    struct UnderlayPick {
        std::vector<Point2> points;
        std::function<void(int)> progress;
        std::function<void(const Point2&, const Point2&)> done;
        std::function<void()> cancelled;
    };
    std::optional<UnderlayPick> underlayPick_;
    bool underlayPressTaken_ = false;
    mutable std::shared_ptr<const sketch::Underlay> underlayKey_;
    mutable QImage underlayImage_;
    const QImage* underlayPicture() const;
};

}
