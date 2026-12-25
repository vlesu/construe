// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/app_view_export.h"
#include "app_view/camera.h"
#include "app_view/view_types.h"

#include <QOpenGLWidget>
#include <QPoint>
#include <QString>
#include <QVector3D>

#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

class QKeyEvent;
class QMouseEvent;
class QPainter;

namespace construe::app {

class CONSTRUE_APP_VIEW_API ViewportTool {
public:
    virtual ~ViewportTool();
    virtual bool mousePress(QMouseEvent*) { return false; }
    virtual bool mouseMove(QMouseEvent*) { return false; }
    virtual bool mouseRelease(QMouseEvent*) { return false; }
    virtual bool mouseDoubleClick(QMouseEvent*) { return false; }
    virtual bool keyPress(QKeyEvent*) { return false; }
    virtual void paint(QPainter&) {}
    virtual QString toolTipAt(const QPoint&) const { return {}; }
    virtual void leave() {}
};

class CONSTRUE_APP_VIEW_API View : public QOpenGLWidget {
    Q_OBJECT
public:
    ~View() override;

    virtual Camera& camera() = 0;
    virtual const Camera& camera() const = 0;
    virtual std::optional<QPointF> rotationMark() const = 0;
    virtual void setCamera(const Camera& c) = 0;
    virtual void animateTo(const Camera& target) = 0;
    virtual bool isAnimating() const = 0;
    virtual Camera targetCamera() const = 0;
    virtual void setAnimationMs(int ms) = 0;
    virtual int animationMs() const = 0;
    virtual void setPerspective(bool on) = 0;
    virtual bool perspectiveChosen() const = 0;
    virtual void setOrthographicForced(bool on) = 0;
    virtual bool sceneBounds(QVector3D& mn, QVector3D& mx) const = 0;
    virtual void fitAll(bool animated = false) = 0;
    virtual Camera fitted(Camera c) const = 0;

    virtual void setBodies(std::vector<DrawBody> bodies) = 0;
    virtual const std::vector<DrawBody>& bodies() const = 0;
    virtual void setPlanesVisible(bool v) = 0;
    virtual bool planesVisible() const = 0;
    virtual void setShownPlanes(const std::set<std::string>& ids) = 0;
    virtual bool planeShown(const std::string& id) const = 0;
    virtual void setOriginHidden(bool hidden) = 0;
    virtual bool originHidden() const = 0;
    virtual void setAxesVisible(bool v) = 0;
    virtual bool axesVisible() const = 0;
    virtual void setPlaneHalf(double h) = 0;
    virtual double planeHalf() const = 0;
    virtual void setReferenceGeometry(std::vector<DrawPlane> planes, std::vector<DrawAxis> axes, bool allShown) = 0;
    virtual const std::vector<DrawPlane>& planes() const = 0;
    virtual const std::vector<DrawAxis>& refAxes() const = 0;
    virtual void setCsys(std::vector<DrawCsys> csys) = 0;
    virtual const std::vector<DrawCsys>& csys() const = 0;
    virtual void setRefPoints(std::vector<DrawRefPoint> points) = 0;
    virtual const std::vector<DrawRefPoint>& refPoints() const = 0;
    virtual void setForceLabels(std::vector<DrawForceLabel> labels) = 0;
    virtual const std::vector<DrawForceLabel>& forceLabels() const = 0;
    virtual void setParamCurves(std::vector<DrawCurve> curves) = 0;
    virtual const std::vector<DrawCurve>& paramCurves() const = 0;
    virtual void setWelds(std::vector<DrawWeld> welds, bool pickable) = 0;
    virtual const std::vector<DrawWeld>& welds() const = 0;
    virtual void setErrorPlaces(std::vector<DrawErrorPlace> places) = 0;
    virtual const std::vector<DrawErrorPlace>& errorPlaces() const = 0;
    virtual void setTemporaryLines(std::vector<DrawPolyline> lines) = 0;
    virtual const std::vector<DrawPolyline>& temporaryLines() const = 0;
    virtual std::vector<std::vector<QVector3D>> targetPlaceLines(const PickTarget& t) const = 0;
    virtual void setSheetOverlaps(std::vector<DrawOverlap> overlaps) = 0;
    virtual const std::vector<DrawOverlap>& sheetOverlaps() const = 0;
    virtual void setTreeHoverLines(std::vector<std::vector<QVector3D>> lines) = 0;
    virtual const std::vector<std::vector<QVector3D>>& treeHoverLines() const = 0;
    void setExplodeLines(std::vector<std::vector<QVector3D>> lines);
    const std::vector<std::vector<QVector3D>>& explodeLines() const;
    void setMotionGlyphs(std::vector<std::vector<QVector3D>> springs, std::vector<std::vector<QVector3D>> forces);
    const std::vector<std::vector<QVector3D>>& motionSpringLines() const;
    const std::vector<std::vector<QVector3D>>& motionForceLines() const;
    virtual void setNestedReference(DrawNestedReference n) = 0;
    virtual const DrawNestedReference& nestedReference() const = 0;
    virtual bool nestedPlaneShown(const std::string& id) const = 0;
    virtual bool partReferenceDrawn(const std::string& id, bool origin) const = 0;
    virtual void setNestedPickable(bool on) = 0;
    virtual void setRegions(std::vector<DrawRegion> regions, bool onTop) = 0;
    virtual const std::vector<DrawRegion>& regions() const = 0;
    virtual void setSketchPicks(std::vector<DrawSketchPick> picks) = 0;
    virtual const std::vector<DrawSketchPick>& sketchPicks() const = 0;
    virtual void setTool(ViewportTool* t) = 0;

    virtual void setHover(const PickTarget& t) = 0;
    virtual const PickTarget& hover() const = 0;
    virtual void setSelection(const std::set<PickTarget>& s) = 0;
    virtual const std::set<PickTarget>& selection() const = 0;
    virtual const std::vector<PickTarget>& selectionOrder() const = 0;
    virtual void setTreeHover(const std::set<PickTarget>& targets, bool emphasis = false) = 0;
    virtual const std::set<PickTarget>& treeHover() const = 0;
    virtual bool treeHoverEmphasis() const = 0;
    virtual bool hovered(const PickTarget& t) const = 0;
    virtual bool emphasized(const PickTarget& t) const = 0;
    virtual bool targetBounds(const std::set<PickTarget>& targets, QVector3D& mn, QVector3D& mx) const = 0;
    virtual bool centerOn(const std::set<PickTarget>& targets, bool animated = true) = 0;

    virtual PickTarget pickAt(const QPoint& p, bool facesAllowed = true, bool edgesAllowed = true, bool planesAllowed = true) const = 0;
    virtual std::vector<PickTarget> candidatesAt(const QPoint& p, bool facesAllowed = true, bool edgesAllowed = true,
                                                 bool planesAllowed = true) const = 0;
    virtual void setSelectionFilter(SelectionFilter f) = 0;
    virtual SelectionFilter selectionFilter() const = 0;
    virtual void setSurfacePick(std::function<bool()> f) = 0;
    virtual std::string refAxisAt(const QPoint& p) const = 0;
    virtual std::optional<QVector3D> pointUnder(const QPoint& p) const = 0;
    virtual bool pointVisible(const QVector3D& w) const = 0;

    enum class MouseProfile { MiddleButton, RightButton };
    virtual void setMouseProfile(MouseProfile p) = 0;
    virtual MouseProfile mouseProfile() const = 0;
    virtual void setInvertWheel(bool on) = 0;
    virtual bool invertWheel() const = 0;
    virtual void setDisplayStyle(DisplayStyle s) = 0;
    virtual DisplayStyle displayStyle() const = 0;
    virtual void setAnalysis(ViewAnalysis a, const QVector3D& pull = {0, 1, 0}, std::set<std::string> bodies = {}) = 0;
    virtual ViewAnalysis analysis() const = 0;
    virtual QVector3D analysisPull() const = 0;
    virtual const std::set<std::string>& analysisBodies() const = 0;

    virtual std::optional<QPoint> screenPosOf(const PickTarget& t) const = 0;
    virtual bool frameUpToDate() const = 0;
    virtual uint64_t frameNumber() const = 0;
    virtual bool requestFrame() = 0;
    virtual int frameRecoveries() const = 0;
    virtual QString frameState() const = 0;
    virtual const QString& glRenderer() const = 0;
    virtual bool glReady() const = 0;
    virtual int lastFrameDrawCalls() const = 0;
    virtual int gpuMeshCount() const = 0;
    virtual void setInstancingForTest(bool on) = 0;
    static void setGlFailureForTest(bool fail);

signals:
    void cameraChanged();
    void selectionChanged();
    void hoverChanged();
    void bodiesSet();
    void viewMenuRequested(const QPoint& globalPos);
    void repeatRequested();
    void clicked(const QPoint& pos, Qt::MouseButton button);

protected:
    explicit View(QWidget* parent);
};

CONSTRUE_APP_VIEW_API View* createView(QWidget* parent = nullptr);

CONSTRUE_APP_VIEW_API std::set<PickTarget> instanceFaces(const View& v, const std::string& path);

CONSTRUE_APP_VIEW_API std::optional<PickTarget> faceUnderRay(const std::vector<DrawBody>& bodies, const Camera& camera,
                                                             const QPointF& s);

CONSTRUE_APP_VIEW_API bool isSoftwareGlRenderer(const QString& renderer);

CONSTRUE_APP_VIEW_API QString aboutGlText(const QString& renderer, const QString& autoSoftwareVersion);

}
