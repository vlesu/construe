// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/camera.h"
#include "app_view/gl_renderer.h"
#include "app_view/view.h"
#include "app_view/viewport_types.h"
#include "app_widgets/theme.h"
#include "io_mesh/body_mesh.h"
#include "api/geometry_types.h"

#include <QElapsedTimer>
#include <QTimer>
#include <QImage>
#include <QOpenGLBuffer>
#include <QOpenGLFramebufferObject>
#include <QOpenGLExtraFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>

#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::app {

class Viewport : public View {
    Q_OBJECT
public:
    explicit Viewport(QWidget* parent = nullptr);
    ~Viewport() override;

    Camera& camera() override { return camera_; }
    const Camera& camera() const override { return camera_; }
    std::optional<QPointF> rotationMark() const override;
    void setCamera(const Camera& c) override;
    void animateTo(const Camera& target) override;
    void stopAnimation();
    bool isAnimating() const override { return animTimer_ != nullptr && animTimer_->isActive(); }
    Camera targetCamera() const override;
    void setAnimationMs(int ms) override { animMs_ = ms; }
    int animationMs() const override { return animMs_; }
    void setPerspective(bool on) override;
    bool perspectiveChosen() const override { return perspective_; }
    void setOrthographicForced(bool on) override;
    bool perspectiveShown() const { return perspective_ && !orthoForced_; }

    void setBodies(std::vector<DrawBody> bodies) override;
    const std::vector<DrawBody>& bodies() const override { return bodies_; }
    void setPlanesVisible(bool v) override;
    void setShownPlanes(const std::set<std::string>& ids) override;
    void setOriginHidden(bool hidden) override;
    bool originHidden() const override { return originHidden_; }
    void setTreeHover(const std::set<PickTarget>& targets, bool emphasis = false) override;
    const std::set<PickTarget>& treeHover() const override { return treeHover_; }
    bool treeHoverEmphasis() const override { return treeHoverEmphasis_; }
    bool hovered(const PickTarget& t) const override { return hover_ == t || treeHover_.count(t) > 0; }
    bool emphasized(const PickTarget& t) const override { return treeHoverEmphasis_ && treeHover_.count(t) > 0; }
    bool targetBounds(const std::set<PickTarget>& targets, QVector3D& mn, QVector3D& mx) const override;
    bool centerOn(const std::set<PickTarget>& targets, bool animated = true) override;
    void setReferenceGeometry(std::vector<DrawPlane> planes, std::vector<DrawAxis> axes, bool allShown) override;
    const std::vector<DrawPlane>& planes() const override { return planes_; }
    const std::vector<DrawAxis>& refAxes() const override { return refAxes_; }
    void setCsys(std::vector<DrawCsys> csys) override;
    void setRefPoints(std::vector<DrawRefPoint> points) override;
    const std::vector<DrawRefPoint>& refPoints() const override { return refPoints_; }
    void setForceLabels(std::vector<DrawForceLabel> labels) override;
    const std::vector<DrawForceLabel>& forceLabels() const override { return forceLabels_; }
    void setParamCurves(std::vector<DrawCurve> curves) override;
    const std::vector<DrawCurve>& paramCurves() const override { return curves_; }
    const std::vector<DrawCsys>& csys() const override { return csys_; }
    void setWelds(std::vector<DrawWeld> welds, bool pickable) override;
    const std::vector<DrawWeld>& welds() const override { return welds_; }
    void setErrorPlaces(std::vector<DrawErrorPlace> places) override;
    std::vector<std::vector<QVector3D>> targetPlaceLines(const PickTarget& t) const override;
    void setSheetOverlaps(std::vector<DrawOverlap> overlaps) override;
    const std::vector<DrawOverlap>& sheetOverlaps() const override { return overlaps_; }
    const std::vector<DrawErrorPlace>& errorPlaces() const override { return errorPlaces_; }
    void setTemporaryLines(std::vector<DrawPolyline> lines) override;
    const std::vector<DrawPolyline>& temporaryLines() const override { return temporaryLines_; }
    void setTreeHoverLines(std::vector<std::vector<QVector3D>> lines) override;
    const std::vector<std::vector<QVector3D>>& treeHoverLines() const override { return treeHoverLines_; }
    void setNestedReference(DrawNestedReference n) override;
    const DrawNestedReference& nestedReference() const override { return nested_; }
    bool nestedPlaneShown(const std::string& id) const override;
    bool partReferenceDrawn(const std::string& id, bool origin) const override;
    void setNestedPickable(bool on) override;
    bool planeShown(const std::string& id) const override { return renderScene().planeShown(id); }
    bool planesVisible() const override { return planesVisible_; }
    void setPlaneHalf(double h) override;
    double planeHalf() const override { return planeHalf_; }
    void setTool(ViewportTool* t) override { tool_ = t; update(); }

    void setHover(const PickTarget& t) override;
    void setSelection(const std::set<PickTarget>& s) override;
    const PickTarget& hover() const override { return hover_; }
    const std::set<PickTarget>& selection() const override { return selection_; }
    const std::vector<PickTarget>& selectionOrder() const override { return selectionOrder_; }

    PickTarget pickAt(const QPoint& p, bool facesAllowed = true, bool edgesAllowed = true, bool planesAllowed = true) const override;
    std::vector<PickTarget> candidatesAt(const QPoint& p, bool facesAllowed = true, bool edgesAllowed = true, bool planesAllowed = true) const override;
    void setSelectionFilter(SelectionFilter f) override;
    void setSurfacePick(std::function<bool()> f) override { surfacePick_ = std::move(f); }
    SelectionFilter selectionFilter() const override { return filter_; }
    std::string refAxisAt(const QPoint& p) const override;
    void setAxesVisible(bool v) override;
    void setMouseProfile(MouseProfile p) override { mouseProfile_ = p; }
    MouseProfile mouseProfile() const override { return mouseProfile_; }
    void setInvertWheel(bool on) override { invertWheel_ = on; }
    void setDisplayStyle(DisplayStyle s) override {
        style_ = s;
        ++sceneGen_;
        update();
    }
    DisplayStyle displayStyle() const override { return style_; }
    void setAnalysis(ViewAnalysis a, const QVector3D& pull = {0, 1, 0}, std::set<std::string> bodies = {}) override {
        analysis_ = a;
        analysisPull_ = pull;
        analysisBodies_ = std::move(bodies);
        ++sceneGen_;
        update();
    }
    ViewAnalysis analysis() const override { return analysis_; }
    QVector3D analysisPull() const override { return analysisPull_; }
    const std::set<std::string>& analysisBodies() const override { return analysisBodies_; }
    bool invertWheel() const override { return invertWheel_; }
    void setRegions(std::vector<DrawRegion> regions, bool onTop) override;
    void setSketchPicks(std::vector<DrawSketchPick> picks) override;
    const std::vector<DrawSketchPick>& sketchPicks() const override { return sketchPicks_; }
    const std::vector<DrawRegion>& regions() const override { return regions_; }
    bool axesVisible() const override;
    std::optional<QVector3D> pointUnder(const QPoint& p) const override;

    std::optional<QPoint> screenPosOf(const PickTarget& t) const override;
    bool frameUpToDate() const override { return !dirty_; }
    const QString& glRenderer() const override { return glRenderer_; }
    uint64_t frameNumber() const override { return frame_; }
    bool requestFrame() override;
    int frameRecoveries() const override { return frameRecoveries_; }
    QString frameState() const override;
    bool glReady() const override { return renderer_->ready(); }
    int lastFrameDrawCalls() const override { return renderer_->lastColorDrawCalls(); }
    int gpuMeshCount() const override { return renderer_->gpuMeshCount(); }
    void setInstancingForTest(bool on) override {
        renderer_->setInstancing(on);
        bodiesDirty_ = true;
        sceneGen_++;
        update();
    }

    bool sceneBounds(QVector3D& mn, QVector3D& mx) const override;
    void fitAll(bool animated = false) override;
    Camera fitted(Camera c) const override;

    bool pointVisible(const QVector3D& w) const override;

signals:
    void framePainted();

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;
    bool event(QEvent*) override;

private:
    void animationStep();
    QTimer* animTimer_ = nullptr;
    QElapsedTimer animClock_;
    Camera animFrom_, animTo_;
    int animMs_ = ANIM_VIEW_MS;

    void drawDatumsAndVertices(QPainter& p);
    void drawNestedReference(QPainter& p);
    std::optional<std::pair<double, PickTarget>> pickVertex(const QPointF& s) const;

    std::optional<PickTarget> pickDatum(const QPointF& s) const;
    std::vector<PickTarget> candidates(const QPoint& p, bool faces, bool edges, bool planes, bool all) const;
    std::optional<std::pair<double, PickTarget>> pickSketch(const QPointF& s, bool curves) const;
    std::pair<QPointF, QPointF> axisSegment(int i) const;
    std::optional<std::pair<QPointF, QPointF>> axisSegmentOf(const std::string& id) const;
    const DrawPlane* nestedPlaneOf(const PickTarget& t) const;
    const DrawAxis* nestedAxisOf(const PickTarget& t) const;
    QPolygonF nestedPlaneQuad(const DrawPlane& pd) const;
    void drawOrigin(QPainter& p);
    RenderScene renderScene() const;
    void ensureIdBuffer() const;
    QVector3D rotationPivot(const QPoint& p) const;
    void updateDepthRange();

    Camera camera_;
    bool perspective_ = false, orthoForced_ = false;
    void applyProjection();
    std::vector<DrawBody> bodies_;
    bool bodiesDirty_ = true;
    bool planesVisible_ = true;
    std::set<std::string> shownPlanes_;
    bool originHidden_ = false;
    std::set<PickTarget> treeHover_;
    bool treeHoverEmphasis_ = false;
    std::vector<DrawPlane> planes_;
    std::vector<DrawAxis> refAxes_;
    std::vector<DrawCsys> csys_;
    const DrawCsys* csysOf(const std::string& id) const;
    void drawCsys(QPainter& p);
    void drawRefPoints(QPainter& p);
    std::vector<DrawRefPoint> refPoints_;
    void drawForceLabels(QPainter& p);
    std::vector<DrawForceLabel> forceLabels_;
    void drawParamCurves(QPainter& p);
    std::vector<DrawCurve> curves_;
    std::vector<DrawWeld> welds_;
    std::vector<DrawErrorPlace> errorPlaces_;
    std::vector<DrawPolyline> temporaryLines_;
    std::vector<DrawOverlap> overlaps_;
    void drawSheetOverlaps(QPainter& p);
    std::vector<std::vector<QVector3D>> treeHoverLines_;
    std::vector<std::vector<QVector3D>> explodeLines_;
    std::vector<std::vector<QVector3D>> motionSprings_, motionForces_;
    friend class View;
    void drawErrorPlaces(QPainter& p);
    DrawNestedReference nested_;
    bool nestedPickable_ = false;
    bool weldsPickable_ = false;
    bool allPlanesShown_ = false;
    bool axesVisible_ = false;
    std::vector<DrawRegion> regions_;
    std::vector<DrawSketchPick> sketchPicks_;
    bool regionsOnTop_ = false;
    double planeHalf_ = PLANE_MIN_HALF_MM;
    ViewportTool* tool_ = nullptr;
    PickTarget hover_;
    std::set<PickTarget> selection_;
    std::function<bool()> surfacePick_;
    std::vector<PickTarget> selectionOrder_;
    SelectionFilter filter_ = SelectionFilter::All;

    std::unique_ptr<GlRenderer> renderer_ = std::make_unique<GlRenderer>();
    bool glInitialized_ = false;
    mutable QImage idImage_;
    mutable std::vector<float> depth_;
    mutable std::vector<PickTarget> pickTable_;
    uint64_t sceneGen_ = 1;
    mutable uint64_t idGen_ = 0;
    mutable QMatrix4x4 idViewProj_;
    mutable QSize idSize_;
    bool inPaint_ = false;
    QString glRenderer_;
    bool dirty_ = true;
    uint64_t frame_ = 0;
    int frameRecoveries_ = 0;
    uint64_t stallFrame_ = 0;
    int stallRequests_ = 0;

    enum class Gesture { None, Rotate, Pan, Zoom };
    Gesture gesture_ = Gesture::None;
    bool gestureArmed_ = false;
    Qt::MouseButton gestureButton_ = Qt::NoButton;
    Qt::KeyboardModifiers gestureMods_;
    MouseProfile mouseProfile_ = MouseProfile::MiddleButton;
    bool invertWheel_ = false;
    DisplayStyle style_ = DisplayStyle::ShadedEdges;
    ViewAnalysis analysis_ = ViewAnalysis::None;
    QVector3D analysisPull_{0, 1, 0};
    std::set<std::string> analysisBodies_;
    bool dropRelease_ = false;
    std::optional<QPointF> rightPress_;
    QPoint pressPos_;
    QPoint lastPos_;
    Camera cam0_;
    QVector3D pivot_;
};

}
