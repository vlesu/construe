// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_sketch/editor.h"
#include "app_sketch/sketch3d.h"
#include "app_sketch/underlay_panel.h"
#include "app_sketch/vector_import_panel.h"

#include "app_sketch/sketch3d_tool.h"
#include "app_sketch/sketch_editor.h"
#include "app_sketch/sketch_underlay_panel.h"
#include "app_sketch/sketch_vector_import_panel.h"
#include "app_sketch/formula_curve_dialog.h"
#include "app_widgets/pattern_box_api.h"
#include "app_widgets/text_box_api.h"
#include "app_widgets/tolerance_editor_api.h"

#include <QFrame>
#include <QObject>

#include <utility>

namespace construe::app_sketch {

namespace {

class EditorAdapter final : public SketchEditor {
public:
    EditorAdapter(api::Session& session, app::View& view) : impl_(std::make_unique<app::SketchEditor>(session, view)) {}
    app::SketchEditor& impl() { return *impl_; }
    const app::SketchEditor& impl() const { return *impl_; }

    app::ViewportTool* viewTool() override { return impl_.get(); }
    void open(const std::string& featureId) override { impl_->open(featureId); }
    void close() override { impl_->close(); }
    bool isOpen() const override { return impl_->isOpen(); }
    const std::string& feature() const override { return impl_->feature(); }
    void refresh() override { impl_->refresh(); }
    std::optional<api::SketchState> state() const override { return impl_->state(); }
    std::optional<std::pair<Point2, Point2>> localBounds() const override { return impl_->localBounds(); }
    std::optional<Point2> toLocal(const QPointF& screen) const override { return impl_->toLocal(screen); }

    void setTool(Tool t, const std::string& constraintType) override { impl_->setTool(t, constraintType); }
    Tool tool() const override { return impl_->tool(); }
    void setCenterlineTool() override { impl_->setCenterlineTool(); }
    bool centerline() const override { return impl_->centerline(); }
    void setPolygonTool(bool inscribed) override { impl_->setPolygonTool(inscribed); }
    void setPolygonSides(int n) override { impl_->setPolygonSides(n); }
    void setStarRays(int n) override { impl_->setStarRays(n); }
    void setSlotTool(SlotMode m) override { impl_->setSlotTool(m); }
    void startTangentArc() override { impl_->startTangentArc(); }
    void startExtend() override { impl_->startExtend(); }
    void startCorner() override { impl_->startCorner(); }
    void startCornerTool(Tool t) override { impl_->startCornerTool(t); }
    void startMirror() override { impl_->startMirror(); }
    void startOffset() override { impl_->startOffset(); }
    void startPattern(bool circular) override { impl_->startPattern(circular); }
    void startFormulaCurve() override { impl_->startFormulaCurve(); }
    void splitSelectionAtIntersections() override { impl_->splitSelectionAtIntersections(); }
    void toggleConstruction() override { impl_->toggleConstruction(); }
    bool constructionMode() const override { return impl_->constructionMode(); }
    void setGridOn(bool on) override { impl_->setGridOn(on); }
    bool gridOn() const override { return impl_->gridOn(); }
    void setConstraintsShown(bool on) override { impl_->setConstraintsShown(on); }
    bool constraintsShown() const override { return impl_->constraintsShown(); }
    void setCommandCheck(std::function<bool(const QString& objectName)> check) override {
        impl_->setCommandCheck(std::move(check));
    }
    bool escape() override { return impl_->escape(); }
    bool leaveTools(bool apply) override { return impl_->leaveTools(apply); }
    void dropPending() override { impl_->dropPending(); }
    bool inlineEditOpen() const override { return impl_->inlineEditOpen(); }
    bool isWiggling() const override { return impl_->isWiggling(); }

    std::vector<std::string> selection() const override {
        const auto& s = impl_->selection();
        return {s.begin(), s.end()};
    }
    void selectAll() override { impl_->selectAll(); }
    void deleteSelection() override { impl_->deleteSelection(); }
    void unlinkSelection() override { impl_->unlinkSelection(); }
    bool selectionHasGroupMember() const override { return impl_->selectionHasGroupMember(); }
    bool selectionHasCurve() const override { return impl_->selectionHasCurve(); }
    void refineSelectionAt(const QPointF& at, const QPoint& globalPos) override { impl_->refineSelectionAt(at, globalPos); }
    void setPanelHover(const std::string& constraintId) override { impl_->setPanelHover(constraintId); }

    void applyConstraint(const std::string& type) override { impl_->applyConstraint(type); }
    void previewConstraint(const std::string& type) override { impl_->previewConstraint(type); }
    void clearConstraintPreview() override { impl_->clearConstraintPreview(); }
    void startDimensionFromSelection() override { impl_->startDimensionFromSelection(); }
    bool dimensionAutoSelected() const override { return impl_->dimensionAutoSelected(); }
    void editDimension(const std::string& constraintId) override { impl_->editDimension(constraintId); }
    void toggleDriven(const std::string& constraintId) override { impl_->toggleDriven(constraintId); }
    void toggleDiametral(const std::string& constraintId) override { impl_->toggleDiametral(constraintId); }
    bool diametralApplicable(const std::string& constraintId) const override {
        return impl_->diametralApplicable(constraintId);
    }
    bool isWeak(const std::string& id) const override { return impl_->isWeak(id); }
    const sketch::Constraint* dimensionConstraint(const std::string& constraintId) const override {
        return impl_->dimensionConstraint(constraintId);
    }
    api::FullyDefineLayout dimensionLabelLayout() const override { return impl_->dimensionLabelLayout(); }

    QString dofText() const override { return impl_->dofText(); }
    QColor dofColor() const override { return impl_->dofColor(); }

    QMetaObject::Connection onStatusChanged(QObject* ctx, std::function<void()> f) override {
        return QObject::connect(impl_.get(), &app::SketchEditor::statusChanged, ctx, std::move(f));
    }
    QMetaObject::Connection onHint(QObject* ctx, std::function<void(const QString&)> f) override {
        return QObject::connect(impl_.get(), &app::SketchEditor::hint, ctx, std::move(f));
    }
    QMetaObject::Connection onToolHintEnded(QObject* ctx, std::function<void(const QString&)> f) override {
        return QObject::connect(impl_.get(), &app::SketchEditor::toolHintEnded, ctx, std::move(f));
    }
    QMetaObject::Connection onCommandFailed(QObject* ctx, std::function<void(const Error&, const QString&)> f) override {
        return QObject::connect(impl_.get(), &app::SketchEditor::commandFailed, ctx, std::move(f));
    }
    QMetaObject::Connection onNotice(QObject* ctx, std::function<void(const QString&, bool)> f) override {
        return QObject::connect(impl_.get(), &app::SketchEditor::notice, ctx, std::move(f));
    }
    QMetaObject::Connection onMadeDriven(QObject* ctx, std::function<void(const QString&, const QString&)> f) override {
        return QObject::connect(impl_.get(), &app::SketchEditor::madeDriven, ctx, std::move(f));
    }
    QMetaObject::Connection onYieldedAuto(
        QObject* ctx, std::function<void(const QString&, const QString&, const std::vector<Json>&)> f) override {
        return QObject::connect(impl_.get(), &app::SketchEditor::yieldedAuto, ctx,
                                [f = std::move(f)](const QString& text, const QString& cid, const QList<Json>& restore) {
                                    f(text, cid, std::vector<Json>(restore.begin(), restore.end()));
                                });
    }
    QMetaObject::Connection onSelectionPicked(QObject* ctx, std::function<void(const QPointF&)> f) override {
        return QObject::connect(impl_.get(), &app::SketchEditor::selectionPicked, ctx, std::move(f));
    }
    QMetaObject::Connection onEscapeBottom(QObject* ctx, std::function<void()> f) override {
        return QObject::connect(impl_.get(), &app::SketchEditor::escapeBottom, ctx, std::move(f));
    }

private:
    std::unique_ptr<app::SketchEditor> impl_;
};

class UnderlayAdapter final : public UnderlayPanel {
public:
    explicit UnderlayAdapter(app::UnderlayPanel* impl) : impl_(impl) {}
    QDialog* dialog() override { return impl_; }
    void refresh() override { impl_->refresh(); }
    QMetaObject::Connection onNotice(QObject* ctx, std::function<void(const QString&)> f) override {
        return QObject::connect(impl_, &app::UnderlayPanel::notice, ctx, std::move(f));
    }
    QMetaObject::Connection onFailed(QObject* ctx, std::function<void(const Error&)> f) override {
        return QObject::connect(impl_, &app::UnderlayPanel::failed, ctx, std::move(f));
    }

private:
    app::UnderlayPanel* impl_;
};

class VectorImportAdapter final : public VectorImportPanel {
public:
    explicit VectorImportAdapter(app::VectorImportPanel* impl) : impl_(impl) {}
    QDialog* dialog() override { return impl_; }
    bool setFile(const QString& path) override { return impl_->setFile(path); }
    QMetaObject::Connection onNotice(QObject* ctx, std::function<void(const QString&)> f) override {
        return QObject::connect(impl_, &app::VectorImportPanel::notice, ctx, std::move(f));
    }
    QMetaObject::Connection onFailed(QObject* ctx, std::function<void(const Error&)> f) override {
        return QObject::connect(impl_, &app::VectorImportPanel::failed, ctx, std::move(f));
    }

private:
    app::VectorImportPanel* impl_;
};

class Sketch3dAdapter final : public Sketch3dTool {
public:
    Sketch3dAdapter(app::ViewportTool& base, Host host) : impl_(base, convert(std::move(host))) {}
    app::ViewportTool* viewTool() override { return &impl_; }
    const std::optional<app::Sketch3dPlace>& hovered() const override { return impl_.hovered(); }

private:
    static app::Sketch3dTool::Host convert(Host h) {
        app::Sketch3dTool::Host r;
        r.view = std::move(h.view);
        r.sketch = std::move(h.sketch);
        r.vertexAt = std::move(h.vertexAt);
        r.placed = std::move(h.placed);
        r.finished = std::move(h.finished);
        return r;
    }
    app::Sketch3dTool impl_;
};

}

SketchEditor::~SketchEditor() = default;
UnderlayPanel::~UnderlayPanel() = default;
Sketch3dTool::~Sketch3dTool() = default;

std::unique_ptr<SketchEditor> createSketchEditor(api::Session& session, app::View& view) {
    return std::make_unique<EditorAdapter>(session, view);
}

QString sketchToolHint(app::SketchTool t) { return app::SketchEditor::toolHint(t); }
double sketchCurveWidth(bool selected, bool hovered) { return app::sketchCurveWidth(selected, hovered); }
double sketchPointMarkerPx(bool standalone, bool emphasized) { return app::SketchEditor::pointMarkerPx(standalone, emphasized); }
std::vector<std::string> sketchDimensionPicksOfSelection(app::SketchTool current, const std::vector<std::string>& selection) {
    app::OrderedSelection s;
    for (const auto& id : selection) s.insert(id);
    return app::SketchEditor::dimensionPicksOfSelection(current, s);
}
QString sketchCornerDefaultText(std::optional<double> neighbourMm, expr::LengthUnit unit) {
    return app::SketchEditor::cornerDefaultText(neighbourMm, unit);
}

UnderlayPanel* createUnderlayPanel(api::Session& session, SketchEditor& editor, bool testMode, QWidget* parent) {
    auto* impl = new app::UnderlayPanel(session, static_cast<EditorAdapter&>(editor).impl(), testMode, parent);
    auto* a = new UnderlayAdapter(impl);
    QObject::connect(impl, &QObject::destroyed, [a] { delete a; });
    return a;
}

VectorImportPanel::~VectorImportPanel() = default;

VectorImportPanel* createVectorImportPanel(api::Session& session, SketchEditor& editor, bool testMode, QWidget* parent) {
    auto* impl = new app::VectorImportPanel(session, static_cast<EditorAdapter&>(editor).impl(), testMode, parent);
    auto* a = new VectorImportAdapter(impl);
    QObject::connect(impl, &QObject::destroyed, [a] { delete a; });
    return a;
}

std::unique_ptr<Sketch3dTool> createSketch3dTool(app::ViewportTool& base, Sketch3dTool::Host host) {
    return std::make_unique<Sketch3dAdapter>(base, std::move(host));
}

namespace {
const app::SketchEditor* implOf(const SketchEditor& e) {
    const auto* a = dynamic_cast<const EditorAdapter*>(&e);
    return a ? &a->impl() : nullptr;
}
}

const std::optional<sketch::TrimPlan>& sketchTrimPreview(const SketchEditor& e) {
    static const std::optional<sketch::TrimPlan> none;
    const auto* s = implOf(e);
    return s ? s->trimPreview() : none;
}
QLineEdit* sketchInlineEditor(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->inlineEditor() : nullptr;
}
std::optional<QRectF> sketchLabelRect(const SketchEditor& e, const std::string& constraintId) {
    const auto* s = implOf(e);
    return s ? s->labelRect(constraintId) : std::nullopt;
}
QLineEdit* sketchInlineToleranceEditor(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->inlineToleranceEditor() : nullptr;
}
QString sketchDimensionText(const SketchEditor& e, const std::string& constraintId) {
    const auto* s = implOf(e);
    return s ? s->dimensionText(constraintId) : QString();
}
std::optional<QRectF> sketchGlyphRect(const SketchEditor& e, const std::string& constraintId) {
    const auto* s = implOf(e);
    return s ? s->glyphRect(constraintId) : std::nullopt;
}
QWidget* sketchPatternBox(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s && s->patternBox() ? s->patternBox()->widget() : nullptr;
}
QWidget* sketchPrimitiveBox(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s && s->primitiveBox() ? s->primitiveBox()->widget() : nullptr;
}
std::optional<app::DimPrims> sketchDimensionPrims(const SketchEditor& e, const std::string& constraintId) {
    const auto* s = implOf(e);
    return s ? s->dimensionPrims(constraintId) : std::nullopt;
}
app_widgets::ToleranceBox* sketchToleranceBox(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->toleranceBox() : nullptr;
}
app_widgets::TextBox* sketchTextBox(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->textBox() : nullptr;
}
QPointF sketchToScreen(const SketchEditor& e, const Point2& local) {
    const auto* s = implOf(e);
    return s ? s->toScreen(local) : QPointF();
}
std::optional<QPointF> sketchScreenPosOfEntity(const SketchEditor& e, const std::string& id) {
    const auto* s = implOf(e);
    return s ? s->screenPosOfEntity(id) : std::nullopt;
}
QLineEdit* sketchDrawInput(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->drawInput() : nullptr;
}
app_widgets::PatternBox* sketchPatternBoxApi(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->patternBox() : nullptr;
}
QDialog* sketchFormulaDialog(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->formulaDialog() : nullptr;
}
QString sketchEqualHint(const SketchEditor& e, bool raw) {
    const auto* s = implOf(e);
    return s ? s->equalHint(raw) : QString();
}
QString sketchDirectionHint(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->directionHint() : QString();
}
QString sketchArcTangentHint(const SketchEditor& e, bool raw) {
    const auto* s = implOf(e);
    return s ? s->arcTangentHint(raw) : QString();
}
QString sketchArcCenterHint(const SketchEditor& e, bool raw) {
    const auto* s = implOf(e);
    return s ? s->arcCenterHint(raw) : QString();
}
std::vector<std::string> sketchShownHintKeys(const SketchEditor& e, bool raw) {
    const auto* s = implOf(e);
    return s ? s->shownHintKeys(raw) : std::vector<std::string>();
}
std::set<std::string> sketchDismissedHints(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->dismissedHints() : std::set<std::string>();
}
bool sketchTabPick(SketchEditor& e, const QPoint& at, bool back) {
    auto* a = dynamic_cast<EditorAdapter*>(&e);
    return a && a->impl().tabPick(at, back);
}
bool sketchTabPicking(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s && s->tabPicking();
}
void sketchDropTabPick(SketchEditor& e) {
    if (auto* a = dynamic_cast<EditorAdapter*>(&e)) a->impl().dropTabPick();
}
QString sketchToolTipAt(const SketchEditor& e, const QPoint& at) {
    const auto* s = implOf(e);
    return s ? s->toolTipAt(at) : QString();
}
QString sketchErrorSource(const SketchEditor& e, const Error& error) {
    const auto* s = implOf(e);
    return s ? s->errorSource(error) : QString();
}
const char* sketchEntityColorToken(const SketchEditor& e, const std::string& id) {
    const auto* s = implOf(e);
    return s ? s->entityColorToken(id) : nullptr;
}
double sketchPointMarkerSize(const SketchEditor& e, const std::string& pointId) {
    const auto* s = implOf(e);
    return s ? s->pointMarkerPx(pointId) : 0.0;
}
int sketchPolygonSides(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->polygonSides() : 0;
}
int sketchStarRays(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->starRays() : 0;
}
std::string sketchConstraintType(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->constraintType() : std::string();
}
std::vector<std::string> sketchDimensionPicks(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->dimensionPicks() : std::vector<std::string>();
}
std::string sketchToolHoverId(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->toolHoverId() : std::string();
}
std::optional<SketchDimensionPreview> sketchDimensionPreview(const SketchEditor& e) {
    const auto* s = implOf(e);
    if (!s || !s->dimensionPreview()) return std::nullopt;
    return SketchDimensionPreview{s->dimensionPreview()->c, s->dimensionPreview()->label, s->dimensionPreview()->data};
}
std::optional<SketchClickPreview> sketchClickPreview(const SketchEditor& e) {
    const auto* s = implOf(e);
    if (!s || !s->clickPreview()) return std::nullopt;
    return SketchClickPreview{s->clickPreview()->items, s->clickPreview()->points, s->clickPreview()->dropped};
}
std::optional<api::SketchState> sketchConstraintPreview(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->constraintPreview() : std::nullopt;
}
std::optional<sketch::ExtendPlan> sketchExtendPreview(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->extendPreview() : std::nullopt;
}
std::vector<std::vector<QPointF>> sketchRubberPolylines(const SketchEditor& e, const Point2& cursor) {
    const auto* s = implOf(e);
    return s ? s->rubberPolylines(cursor) : std::vector<std::vector<QPointF>>();
}
std::vector<std::vector<QPointF>> sketchShownRubber(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->shownRubber() : std::vector<std::vector<QPointF>>();
}
std::vector<std::vector<QPointF>> sketchPatternPreview(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->patternPreview() : std::vector<std::vector<QPointF>>();
}
app::Snap sketchHoverSnap(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->hoverSnap() : app::Snap();
}
std::optional<Point2> sketchMidpointMarker(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->midpointMarker() : std::nullopt;
}
std::string sketchDragSnapPoint(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->dragSnapPoint() : std::string();
}
std::string sketchFreedomPoint(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->freedomPoint() : std::string();
}
std::vector<Point2> sketchFreedomDirections(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->freedomDirections() : std::vector<Point2>();
}
std::optional<Point2> sketchShownPoint(const SketchEditor& e, const std::string& id) {
    const auto* s = implOf(e);
    return s ? s->shownPoint(id) : std::nullopt;
}
std::vector<Point2> sketchLastWiggleTrace(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->lastWiggleTrace() : std::vector<Point2>();
}
app::Hit sketchHoverHit(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->hoverHit() : app::Hit();
}
std::vector<app::Hit> sketchClickHits(const SketchEditor& e, const QPointF& at) {
    const auto* s = implOf(e);
    return s ? s->clickHits(at) : std::vector<app::Hit>();
}
QString sketchHitCaption(const SketchEditor& e, const app::Hit& h) {
    const auto* s = implOf(e);
    return s ? s->hitCaption(h) : QString();
}
std::string sketchSplitPending(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->splitPending() : std::string();
}
std::string sketchPrimitiveEditing(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->primitiveEditing() : std::string();
}
std::string sketchCornerPending(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->cornerPending() : std::string();
}
std::optional<std::array<QPointF, 4>> sketchUnderlayScreenQuad(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->underlayScreenQuad() : std::nullopt;
}
bool sketchUnderlayPointsActive(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s && s->underlayPointsActive();
}
size_t sketchImportPreviewCount(const SketchEditor& e) {
    const auto* s = implOf(e);
    return s ? s->importPreviewCount() : 0;
}

}
