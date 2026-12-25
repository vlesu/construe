// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_view/viewport.h"

#include <QFontMetrics>
#include <QHelpEvent>
#include <QToolTip>

#include "api/core.h"
#include "app_view/gl_setup.h"
#include "app_widgets/messages.h"
#include "app_widgets/selection_field_api.h"
#include "base_error/log.h"

#include <QApplication>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QResizeEvent>
#include <QWindow>
#include <QSurfaceFormat>
#include "app_widgets/keys.h"
#include "api_geometry/geometry.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <QNativeGestureEvent>
#include <QPointingDevice>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cmath>
#include <limits>
#include <map>

namespace construe::app {

namespace {

const QColor MOTION_SPRING_COLOR(30, 150, 60), MOTION_FORCE_COLOR(210, 40, 40);
constexpr double MOTION_GLYPH_WIDTH_PX = 2;

double segDist(const QPointF& p, const QPointF& a, const QPointF& b) {
    const QPointF ab = b - a, ap = p - a;
    const double l2 = ab.x() * ab.x() + ab.y() * ab.y();
    double t = l2 > 0 ? (ap.x() * ab.x() + ap.y() * ab.y()) / l2 : 0;
    t = std::clamp(t, 0.0, 1.0);
    const QPointF c = a + ab * t;
    return std::hypot(p.x() - c.x(), p.y() - c.y());
}

QVector3D q(const Vec3& v) { return QVector3D(float(v.x()), float(v.y()), float(v.z())); }

}

ViewportTool::~ViewportTool() = default;

View::View(QWidget* parent) : QOpenGLWidget(parent) {}
View::~View() = default;

View* createView(QWidget* parent) { return new Viewport(parent); }

Viewport::Viewport(QWidget* parent) : View(parent) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setMinimumSize(200, 200);
    camera_.setStandard(StandardView::Iso);
    setReferenceGeometry({}, {}, false);
}

Viewport::~Viewport() {
    makeCurrent();
    renderer_->release();
    doneCurrent();
}

void Viewport::setCamera(const Camera& c) {
    stopAnimation();
    const QSize vp = camera_.viewport;
    camera_ = c;
    camera_.viewport = vp;
    camera_.perspective = perspectiveShown();
    dirty_ = true;
    update();
    emit cameraChanged();
}

void Viewport::animateTo(const Camera& target) {
    if (animMs_ <= 0) {
        stopAnimation();
        setCamera(target);
        return;
    }
    animFrom_ = camera_;
    animTo_ = target;
    animTo_.viewport = camera_.viewport;
    animTo_.perspective = perspectiveShown();
    if (!animTimer_) {
        animTimer_ = new QTimer(this);
        animTimer_->setInterval(16);
        connect(animTimer_, &QTimer::timeout, this, &Viewport::animationStep);
    }
    animClock_.start();
    animTimer_->start();
}

void Viewport::animationStep() {
    const double t = double(animClock_.elapsed()) / animMs_;
    if (t >= 1) animTimer_->stop();
    Camera c = interpolateCamera(animFrom_, animTo_, t);
    c.viewport = camera_.viewport;
    c.perspective = perspectiveShown();
    camera_ = c;
    dirty_ = true;
    update();
    emit cameraChanged();
}

void Viewport::setPerspective(bool on) {
    perspective_ = on;
    applyProjection();
}

void Viewport::setOrthographicForced(bool on) {
    orthoForced_ = on;
    applyProjection();
}

void Viewport::applyProjection() {
    const bool p = perspectiveShown();
    animFrom_.perspective = animTo_.perspective = p;
    cam0_.perspective = p;
    if (camera_.perspective == p) return;
    camera_.perspective = p;
    dirty_ = true;
    update();
    emit cameraChanged();
}

void Viewport::stopAnimation() {
    if (animTimer_) animTimer_->stop();
}

Camera Viewport::targetCamera() const {
    if (!isAnimating()) return camera_;
    Camera c = animTo_;
    c.viewport = camera_.viewport;
    return c;
}

void Viewport::setBodies(std::vector<DrawBody> bodies) {
    bodies_ = std::move(bodies);
    bodiesDirty_ = true;
    ++sceneGen_;
    dirty_ = true;
    update();
    emit bodiesSet();
}

void Viewport::setPlanesVisible(bool v) {
    if (planesVisible_ == v) return;
    planesVisible_ = v;
    ++sceneGen_;
    dirty_ = true;
    update();
}

void Viewport::setTreeHover(const std::set<PickTarget>& targets, bool emphasis) {
    if (treeHover_ == targets && treeHoverEmphasis_ == emphasis) return;
    treeHover_ = targets;
    treeHoverEmphasis_ = emphasis;
    update();
}

void Viewport::setShownPlanes(const std::set<std::string>& ids) {
    if (shownPlanes_ == ids) return;
    shownPlanes_ = ids;
    ++sceneGen_;
    dirty_ = true;
    update();
}

void Viewport::setReferenceGeometry(std::vector<DrawPlane> planes, std::vector<DrawAxis> axes, bool allShown) {
    std::vector<DrawPlane> all;
    for (const auto& pd : DATUM_PLANES)
        all.push_back({pd.id, QString::fromUtf8(txt(pd.label)), *api_geometry::Geometry::datumPlane(pd.id), QVector3D(0, 0, 0)});
    for (auto& p : planes) all.push_back(std::move(p));
    planes_ = std::move(all);
    refAxes_ = std::move(axes);
    allPlanesShown_ = allShown;
    ++sceneGen_;
    dirty_ = true;
    update();
}

void Viewport::setCsys(std::vector<DrawCsys> csys) {
    csys_ = std::move(csys);
    dirty_ = true;
    update();
}

void Viewport::setRefPoints(std::vector<DrawRefPoint> points) {
    refPoints_ = std::move(points);
    dirty_ = true;
    update();
}

void Viewport::drawRefPoints(QPainter& p) {
    for (const auto& rp : refPoints_) {
        const QPointF o = camera_.project(rp.point);
        const PickTarget t{PickTarget::Kind::Origin, {}, refPointPickName(rp.id)};
        const ColorToken* m = emphasized(t) ? &COLOR_LIST_HOVER : selection_.count(t) ? &COLOR_SELECTED : hovered(t) ? &COLOR_HOVER : nullptr;
        const QColor col = m ? m->color : COLOR_AXIS_REF.color;
        p.setPen(QPen(col, m ? EDGE_SELECTED_WIDTH_PX : 2));
        const double h = VERTEX_HOVER_PX;
        p.drawLine(o + QPointF(-h, -h), o + QPointF(h, h));
        p.drawLine(o + QPointF(-h, h), o + QPointF(h, -h));
        if (m) {
            p.setBrush(col);
            p.drawEllipse(o, VERTEX_HOVER_PX / 2.0, VERTEX_HOVER_PX / 2.0);
            p.setBrush(Qt::NoBrush);
        }
        p.setPen(COLOR_PLANE_BORDER.color);
        p.drawText(o + QPointF(6, 16), rp.label);
    }
}

void Viewport::setForceLabels(std::vector<DrawForceLabel> labels) {
    forceLabels_ = std::move(labels);
    dirty_ = true;
    update();
}

void Viewport::drawForceLabels(QPainter& p) {
    const QFontMetrics fm(p.font());
    for (const auto& fl : forceLabels_) {
        const QPointF o = camera_.project(fl.point);
        QRectF r = fm.boundingRect(fl.text);
        r.moveTopLeft(o + QPointF(8, -r.height() - 4));
        r.adjust(-3, -1, 3, 1);
        p.setPen(QPen(COLOR_AXIS_REF.color, 1));
        p.setBrush(QColor(255, 255, 255, 220));
        p.drawRect(r);
        p.setBrush(Qt::NoBrush);
        p.drawLine(o, r.bottomLeft());
        p.setPen(COLOR_PLANE_BORDER.color);
        p.drawText(r, Qt::AlignCenter, fl.text);
    }
}

void Viewport::setParamCurves(std::vector<DrawCurve> curves) {
    curves_ = std::move(curves);
    dirty_ = true;
    update();
}

void Viewport::drawParamCurves(QPainter& p) {
    for (const auto& c : curves_) {
        if (c.points.size() < 2) continue;
        QPolygonF poly;
        for (const auto& w : c.points) poly << camera_.project(w);
        const PickTarget t{PickTarget::Kind::Axis, {}, paramCurvePickName(c.id)};
        const QColor col = emphasized(t) ? COLOR_LIST_HOVER.color : selection_.count(t) ? COLOR_SELECTED.color
                         : hovered(t)    ? COLOR_HOVER.color : COLOR_PARAM_CURVE.color;
        p.setPen(QPen(col, col == COLOR_PARAM_CURVE.color ? 2 : EDGE_SELECTED_WIDTH_PX, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(poly);
        p.drawText(poly.front() + QPointF(4, -4), c.label);
    }
}

const DrawCsys* Viewport::csysOf(const std::string& id) const {
    for (const auto& c : csys_)
        if (c.id == id) return &c;
    return nullptr;
}

void Viewport::drawCsys(QPainter& p) {
    const float len = float(camera_.mmPerPx() * CSYS_ARROW_PX);
    const ColorToken* cols[3] = {&COLOR_AXIS_X, &COLOR_AXIS_Y, &COLOR_AXIS_Z};
    auto marked = [&](const PickTarget& t) -> const ColorToken* {
        if (emphasized(t)) return &COLOR_LIST_HOVER;
        if (selection_.count(t)) return &COLOR_SELECTED;
        if (hovered(t)) return &COLOR_HOVER;
        return nullptr;
    };
    for (const auto& c : csys_) {
        const QPointF o = camera_.project(c.origin);
        const QVector3D dirs[3] = {c.x, c.y, c.z};
        const char* parts[3] = {"x", "y", "z"};
        const char* planes[3] = {"xy", "yz", "zx"};
        for (int i = 0; i < 3; ++i) {
            const ColorToken* m = marked({PickTarget::Kind::Plane, {}, csysPartName(c.id, planes[i])});
            if (!m) continue;
            const QVector3D u = dirs[i] * len, v = dirs[(i + 1) % 3] * len;
            QPolygonF quad;
            quad << o << camera_.project(c.origin + u) << camera_.project(c.origin + u + v) << camera_.project(c.origin + v);
            QColor fill = m->color;
            fill.setAlpha(60);
            p.setPen(QPen(m->color, 1));
            p.setBrush(fill);
            p.drawPolygon(quad);
            p.setBrush(Qt::NoBrush);
        }
        for (int i = 0; i < 3; ++i) {
            const ColorToken* m = marked({PickTarget::Kind::Axis, {}, csysPartName(c.id, parts[i])});
            const QPointF e = camera_.project(c.origin + dirs[i] * len);
            p.setPen(QPen(m ? m->color : cols[i]->color, m ? EDGE_SELECTED_WIDTH_PX : 2));
            p.drawLine(o, e);
            const QPointF d = e - o;
            const double n = std::hypot(d.x(), d.y());
            if (n > 1) {
                const QPointF u = d / n, w(-u.y(), u.x());
                p.drawLine(e, e - u * 8 + w * 4);
                p.drawLine(e, e - u * 8 - w * 4);
            }
            p.drawText(e + QPointF(3, -3), QString::fromLatin1(parts[i]).toUpper());
        }
        if (const ColorToken* m = marked({PickTarget::Kind::Origin, {}, csysPartName(c.id, {})})) {
            p.setPen(QPen(m->color, 2));
            p.setBrush(m->color);
            p.drawEllipse(o, VERTEX_HOVER_PX / 2.0, VERTEX_HOVER_PX / 2.0);
            p.setBrush(Qt::NoBrush);
        }
        p.setPen(COLOR_PLANE_BORDER.color);
        p.drawText(o + QPointF(6, 16), c.label);
    }
}

void Viewport::setWelds(std::vector<DrawWeld> welds, bool pickable) {
    welds_ = std::move(welds);
    weldsPickable_ = pickable;
    dirty_ = true;
    update();
}

void Viewport::setNestedReference(DrawNestedReference n) {
    nested_ = std::move(n);
    dirty_ = true;
    update();
}

void Viewport::setNestedPickable(bool on) {
    if (nestedPickable_ == on) return;
    nestedPickable_ = on;
    update();
}

namespace {
PickTarget nestedTarget(PickTarget::Kind kind, const std::string& id) {
    for (const char* fn : {"/axis(", "/center(", "/apex("})
        if (const size_t at = id.find(fn); at != std::string::npos) return PickTarget{kind, id.substr(0, at), id.substr(at + 1)};
    const size_t sl = id.rfind('/');
    return sl == std::string::npos ? PickTarget{kind, {}, id} : PickTarget{kind, id.substr(0, sl), id.substr(sl + 1)};
}
}

const DrawPlane* Viewport::nestedPlaneOf(const PickTarget& t) const {
    if (t.kind != PickTarget::Kind::Plane || t.body.empty()) return nullptr;
    for (const auto& pd : nested_.planes)
        if (nestedTarget(PickTarget::Kind::Plane, pd.id) == t) return &pd;
    return nullptr;
}

const DrawAxis* Viewport::nestedAxisOf(const PickTarget& t) const {
    if (t.kind != PickTarget::Kind::Axis || t.body.empty()) return nullptr;
    for (const auto& a : nested_.axes)
        if (nestedTarget(PickTarget::Kind::Axis, a.id) == t) return &a;
    return nullptr;
}

QPolygonF Viewport::nestedPlaneQuad(const DrawPlane& pd) const {
    auto q = [](const Vec3& v) { return QVector3D(float(v.x()), float(v.y()), float(v.z())); };
    const QVector3D x = q(pd.frame.x) * float(planeHalf_), y = q(pd.frame.y) * float(planeHalf_);
    return QPolygonF{camera_.project(pd.center - x - y), camera_.project(pd.center + x - y), camera_.project(pd.center + x + y),
                     camera_.project(pd.center - x + y)};
}

bool Viewport::partReferenceDrawn(const std::string& id, bool origin) const {
    bool present = false;
    for (const auto& o : nested_.partOrigins) present = present || (origin && o.first == id);
    for (const auto& a : nested_.partAxes) present = present || (!origin && a.id == id);
    if (!present) return false;
    const PickTarget t = nestedTarget(origin ? PickTarget::Kind::Origin : PickTarget::Kind::Axis, id);
    return shownPlanes_.count(id) > 0 || emphasized(t) || selection_.count(t) > 0 || hovered(t);
}

bool Viewport::nestedPlaneShown(const std::string& id) const {
    if (!planesVisible_) return false;
    return allPlanesShown_ || bodies_.empty() || shownPlanes_.count(id) > 0;
}

void Viewport::drawNestedReference(QPainter& p) {
    auto marked = [&](const PickTarget& t) -> const ColorToken* {
        if (emphasized(t)) return &COLOR_LIST_HOVER;
        if (selection_.count(t)) return &COLOR_SELECTED;
        if (hovered(t)) return &COLOR_HOVER;
        return nullptr;
    };
    for (const auto& pd : nested_.planes) {
        const ColorToken* m = marked(nestedTarget(PickTarget::Kind::Plane, pd.id));
        if (!nestedPlaneShown(pd.id) && !m) continue;
        const QPolygonF border = nestedPlaneQuad(pd);
        p.setPen(QPen(m ? m->color : COLOR_PLANE_BORDER.color, m ? EDGE_SELECTED_WIDTH_PX : 1));
        p.drawPolygon(border);
        p.drawText(border[3] + QPointF(4, 14), pd.label);
    }
    for (const auto& a : nested_.axes) {
        const ColorToken* m = marked(nestedTarget(PickTarget::Kind::Axis, a.id));
        p.setPen(QPen(m ? m->color : COLOR_AXIS_REF.color, m ? EDGE_SELECTED_WIDTH_PX : 1, Qt::DashDotLine));
        const QVector3D d = a.dir * float(planeHalf_);
        p.drawLine(camera_.project(a.point - d), camera_.project(a.point + d));
    }
    for (const auto& a : nested_.partAxes) {
        const ColorToken* m = marked(nestedTarget(PickTarget::Kind::Axis, a.id));
        if (!m && !shownPlanes_.count(a.id)) continue;
        p.setPen(QPen(m ? m->color : COLOR_AXIS_REF.color, m ? EDGE_SELECTED_WIDTH_PX : 1, Qt::DashDotLine));
        const QVector3D d = a.dir * float(planeHalf_);
        p.drawLine(camera_.project(a.point - d), camera_.project(a.point + d));
    }
    for (const auto& [id, at] : nested_.partOrigins) {
        const ColorToken* m = marked(nestedTarget(PickTarget::Kind::Origin, id));
        if (!m && !shownPlanes_.count(id)) continue;
        const QColor c = m ? m->color : COLOR_AXIS_REF.color;
        const double r = (m == &COLOR_SELECTED ? VERTEX_SELECTED_PX : VERTEX_HOVER_PX) / 2.0;
        p.setPen(QPen(c, 2));
        p.setBrush(c);
        p.drawEllipse(camera_.project(at), r, r);
        p.setBrush(Qt::NoBrush);
    }
    p.setPen(QPen(COLOR_SK_FULL.color, SK_LINE_PX));
    for (const auto& line : nested_.sketchLines) {
        QPolygonF pl;
        for (const auto& v : line) pl << camera_.project(v);
        p.drawPolyline(pl);
    }
}

void Viewport::setPlaneHalf(double h) {
    if (planeHalf_ == h) return;
    planeHalf_ = h;
    ++sceneGen_;
    dirty_ = true;
    update();
}

void Viewport::setAxesVisible(bool v) {
    if (axesVisible_ == v) return;
    axesVisible_ = v;
    ++sceneGen_;
    dirty_ = true;
    update();
}

bool Viewport::axesVisible() const { return axesVisible_; }

void Viewport::setRegions(std::vector<DrawRegion> regions, bool onTop) {
    auto same = [](const DrawRegion& a, const DrawRegion& b) {
        return a.sketch == b.sketch && a.regionId == b.regionId && a.triangles == b.triangles;
    };
    if (onTop == regionsOnTop_ && regions.size() == regions_.size() &&
        std::equal(regions.begin(), regions.end(), regions_.begin(), same))
        return;
    regions_ = std::move(regions);
    regionsOnTop_ = onTop;
    ++sceneGen_;
    dirty_ = true;
    update();
}

void Viewport::setHover(const PickTarget& t) {
    if (hover_ == t) return;
    hover_ = t;
    dirty_ = true;
    update();
    emit hoverChanged();
}

void Viewport::setSelection(const std::set<PickTarget>& s) {
    if (selection_ == s) return;
    selection_ = s;
    std::erase_if(selectionOrder_, [&](const PickTarget& t) { return !s.count(t); });
    for (const auto& t : s)
        if (std::find(selectionOrder_.begin(), selectionOrder_.end(), t) == selectionOrder_.end()) selectionOrder_.push_back(t);
    ++sceneGen_;
    dirty_ = true;
    update();
    emit selectionChanged();
}

QString aboutGlText(const QString& renderer, const QString& autoSoftwareVersion) {
    if (renderer.isEmpty()) return text("ui.about.glUnknown");
    if (!autoSoftwareVersion.isEmpty()) return text("ui.about.glSoftwareAuto", {{"renderer", renderer}, {"version", autoSoftwareVersion}});
    return text(isSoftwareGlRenderer(renderer) ? "ui.about.glSoftware" : "ui.about.glHardware", {{"renderer", renderer}});
}

bool isSoftwareGlRenderer(const QString& renderer) {
    for (const char* k : {"llvmpipe", "softpipe", "swrast", "GDI Generic", "Basic Render"})
        if (renderer.contains(QLatin1String(k), Qt::CaseInsensitive)) return true;
    return false;
}

namespace {
bool glFailureForTest = false;
}

void View::setGlFailureForTest(bool fail) { glFailureForTest = fail; }

void Viewport::initializeGL() {
    if (glInitialized_) {
        renderer_ = std::make_unique<GlRenderer>();
        bodiesDirty_ = true;
        idImage_ = QImage();
        idGen_ = 0;
    }
    glInitialized_ = true;
    QOpenGLContext* ctx = context();
    const GLubyte* version = !glFailureForTest && ctx && ctx->isValid() && QOpenGLContext::currentContext() == ctx
                                 ? ctx->functions()->glGetString(GL_VERSION)
                                 : nullptr;
    if (!version) {
        log::warn("OpenGL: нет действующего контекста — 3D-вид не рисуется");
        return;
    }
    glRenderer_ = QString::fromLatin1(reinterpret_cast<const char*>(context()->functions()->glGetString(GL_RENDERER)));
    log::info(QString("OpenGL: %1, %2 (%3)")
                  .arg(glRenderer_, QString::fromLatin1(reinterpret_cast<const char*>(context()->functions()->glGetString(GL_VERSION))),
                       isSoftwareGlRenderer(glRenderer_) ? "software" : "hardware")
                  .toStdString());
    if (*glAutoSoftwareVersion())
        log::info(QString("OpenGL: видеокарта даёт OpenGL %1, нужен 3.0 — включён программный OpenGL").arg(glAutoSoftwareVersion()).toStdString());
    const QSurfaceFormat f = context()->format();
    log::info(QString("OpenGL: context %1.%2 %3").arg(f.majorVersion()).arg(f.minorVersion())
                  .arg(f.profile() == QSurfaceFormat::CoreProfile ? "core" : f.profile() == QSurfaceFormat::CompatibilityProfile ? "compatibility" : "no profile")
                  .toStdString());
    renderer_->initialize(f.profile() == QSurfaceFormat::CoreProfile && (f.majorVersion() > 3 || (f.majorVersion() == 3 && f.minorVersion() >= 3)));
}

void Viewport::resizeGL(int w, int h) {
    camera_.viewport = QSize(w, h);
    renderer_->resetIdBuffer();
    dirty_ = true;
    emit cameraChanged();
}

void Viewport::updateDepthRange() {
    QVector3D mn, mx;
    double r = planeHalf_ * 2;
    if (sceneBounds(mn, mx)) r = std::max(r, double((mx - mn).length()));
    const double off = sceneBounds(mn, mx) ? double(((mn + mx) * 0.5f - camera_.center).length()) : 0.0;
    camera_.depthRange = std::max(1000.0, 4 * (r + off));
}

RenderScene Viewport::renderScene() const {
    RenderScene r{camera_, bodies_, planesVisible_, planeHalf_, regions_, regionsOnTop_, hover_, selection_, shownPlanes_, planes_,
                  allPlanesShown_, style_, &treeHover_, treeHoverEmphasis_, float(devicePixelRatioF())};
    r.analysis = analysis_;
    r.pull = analysisPull_;
    r.analysisBodies = &analysisBodies_;
    return r;
}

void Viewport::ensureIdBuffer() const {
    if (inPaint_ || !isValid() || !renderer_->ready()) return;
    auto* self = const_cast<Viewport*>(this);
    self->updateDepthRange();
    const QSize sz = size() * devicePixelRatioF();
    const RenderScene scene = renderScene();
    const QMatrix4x4 vp = scene.camera.viewProjection();
    if (idGen_ == sceneGen_ && idSize_ == sz && idViewProj_ == vp && !idImage_.isNull()) return;
    self->makeCurrent();
    if (bodiesDirty_) {
        self->renderer_->uploadBodies(bodies_);
        self->bodiesDirty_ = false;
    }
    IdFrame idf = self->renderer_->renderIdPass(scene, sz);
    self->doneCurrent();
    idImage_ = std::move(idf.image);
    depth_ = std::move(idf.depth);
    pickTable_ = std::move(idf.table);
    idGen_ = sceneGen_;
    idSize_ = sz;
    idViewProj_ = vp;
}

bool Viewport::requestFrame() {
    if (frame_ != stallFrame_) {
        stallFrame_ = frame_;
        stallRequests_ = 0;
    }
    ++stallRequests_;
    const bool lost = !isValid() || defaultFramebufferObject() == 0;
    if (!isVisible() || size().isEmpty() || (!lost && stallRequests_ < FRAME_STALL_REQUESTS)) {
        update();
        return false;
    }
    ++frameRecoveries_;
    stallRequests_ = 0;
    log::warn(QString("OpenGL: 3D-вид не рисует кадр (%1) — пересоздаю буфер кадра").arg(frameState()).toStdString());
    QResizeEvent ev(size(), size());
    QCoreApplication::sendEvent(this, &ev);
    update();
    return true;
}

QString Viewport::frameState() const {
    const QWindow* wh = window()->windowHandle();
    return QString("size=%1x%2, valid=%3, fbo=%4, exposed=%5, updates=%6, glReady=%7, recoveries=%8")
        .arg(width())
        .arg(height())
        .arg(isValid())
        .arg(defaultFramebufferObject())
        .arg(wh ? int(wh->isExposed()) : -1)
        .arg(updatesEnabled())
        .arg(renderer_->ready())
        .arg(frameRecoveries_);
}

void Viewport::paintGL() {
    if (!renderer_->ready()) {
        dirty_ = false;
        ++frame_;
        emit framePainted();
        return;
    }
    inPaint_ = true;
    if (bodiesDirty_) {
        renderer_->uploadBodies(bodies_);
        bodiesDirty_ = false;
    }
    updateDepthRange();
    const QSize sz = size() * devicePixelRatioF();
    const RenderScene scene = renderScene();
    renderer_->renderColor(scene, sz, defaultFramebufferObject());

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    if (planesVisible_) {
        p.setPen(COLOR_PLANE_BORDER.color);
        for (const auto& pd : planes_) {
            if (!scene.planeShown(pd.id)) continue;
            const QVector3D corner = pd.center + (q(pd.frame.x) * -1 + q(pd.frame.y)) * float(planeHalf_);
            p.drawText(camera_.project(corner) + QPointF(4, 14), pd.label);
        }
    }
    drawNestedReference(p);
    drawOrigin(p);
    drawCsys(p);
    drawRefPoints(p);
    drawForceLabels(p);
    drawParamCurves(p);
    drawDatumsAndVertices(p);
    if (!explodeLines_.empty()) {
        p.setPen(QPen(COLOR_EDGE.color, 1, Qt::DashDotLine));
        p.setBrush(Qt::NoBrush);
        for (const auto& l : explodeLines_) {
            QPolygonF poly;
            for (const auto& w : l) poly << camera_.project(w);
            p.drawPolyline(poly);
        }
    }
    for (const auto& [lines, color] : {std::pair{&motionSprings_, MOTION_SPRING_COLOR}, std::pair{&motionForces_, MOTION_FORCE_COLOR}}) {
        p.setPen(QPen(color, MOTION_GLYPH_WIDTH_PX, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        for (const auto& l : *lines) {
            QPolygonF poly;
            for (const auto& w : l) poly << camera_.project(w);
            p.drawPolyline(poly);
        }
    }
    if (tool_) tool_->paint(p);
    if (!treeHoverLines_.empty()) {
        p.setPen(QPen(COLOR_HOVER.color, EDGE_HOVER_WIDTH_PX, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        for (const auto& l : treeHoverLines_) {
            QPolygonF poly;
            for (const auto& w : l) poly << camera_.project(w);
            p.drawPolyline(poly);
        }
    }
    for (const auto& l : temporaryLines_) {
        if (l.points.size() < 2) continue;
        p.setPen(QPen(l.color, l.width, l.dashed ? Qt::DashLine : Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        QPolygonF poly;
        for (const auto& w : l.points) poly << camera_.project(w);
        p.drawPolyline(poly);
    }
    drawSheetOverlaps(p);
    drawErrorPlaces(p);
    if (const auto c = rotationMark()) {
        p.setPen(Qt::NoPen);
        p.setBrush(COLOR_HOVER.color);
        p.drawEllipse(*c, ROTATE_CENTER_MARK_PX / 2.0, ROTATE_CENTER_MARK_PX / 2.0);
    }
    p.end();
    inPaint_ = false;
    dirty_ = false;
    ++frame_;
    emit framePainted();
}

std::optional<QPointF> Viewport::rotationMark() const {
    if (gesture_ != Gesture::Rotate) return std::nullopt;
    return camera_.project(pivot_);
}

void View::setExplodeLines(std::vector<std::vector<QVector3D>> lines) {
    auto* v = dynamic_cast<Viewport*>(this);
    if (!v || lines == v->explodeLines_) return;
    v->explodeLines_ = std::move(lines);
    v->update();
}

void View::setMotionGlyphs(std::vector<std::vector<QVector3D>> springs, std::vector<std::vector<QVector3D>> forces) {
    auto* v = dynamic_cast<Viewport*>(this);
    if (!v || (springs == v->motionSprings_ && forces == v->motionForces_)) return;
    v->motionSprings_ = std::move(springs);
    v->motionForces_ = std::move(forces);
    v->update();
}

const std::vector<std::vector<QVector3D>>& View::motionSpringLines() const {
    static const std::vector<std::vector<QVector3D>> none;
    const auto* v = dynamic_cast<const Viewport*>(this);
    return v ? v->motionSprings_ : none;
}

const std::vector<std::vector<QVector3D>>& View::motionForceLines() const {
    static const std::vector<std::vector<QVector3D>> none;
    const auto* v = dynamic_cast<const Viewport*>(this);
    return v ? v->motionForces_ : none;
}

const std::vector<std::vector<QVector3D>>& View::explodeLines() const {
    static const std::vector<std::vector<QVector3D>> none;
    const auto* v = dynamic_cast<const Viewport*>(this);
    return v ? v->explodeLines_ : none;
}

void Viewport::setTreeHoverLines(std::vector<std::vector<QVector3D>> lines) {
    if (lines == treeHoverLines_) return;
    treeHoverLines_ = std::move(lines);
    update();
}

std::vector<std::vector<QVector3D>> Viewport::targetPlaceLines(const PickTarget& t) const {
    std::vector<std::vector<QVector3D>> out;
    for (const auto& b : bodies_) {
        if (b.mesh.bodyId != t.body) continue;
        const auto& pos = b.mesh.positions;
        if (t.kind == PickTarget::Kind::Face) {
            for (const auto& fr : b.mesh.faceRanges) {
                if (fr.name != t.name) continue;
                using P = std::array<float, 3>;
                std::map<std::pair<P, P>, int> sides;
                auto key = [&](uint32_t i) { return P{pos[3 * i], pos[3 * i + 1], pos[3 * i + 2]}; };
                for (uint32_t k = fr.firstTriangle; k < fr.firstTriangle + fr.count && 3 * k + 2 < b.mesh.triangles.size(); ++k)
                    for (int j = 0; j < 3; ++j) {
                        P a = key(b.mesh.triangles[3 * k + j]), c = key(b.mesh.triangles[3 * k + (j + 1) % 3]);
                        if (c < a) std::swap(a, c);
                        ++sides[{a, c}];
                    }
                for (const auto& [s, n] : sides)
                    if (n == 1) out.push_back({QVector3D(s.first[0], s.first[1], s.first[2]), QVector3D(s.second[0], s.second[1], s.second[2])});
            }
        } else if (t.kind == PickTarget::Kind::Edge) {
            for (const auto& e : b.mesh.edges) {
                if (e.name != t.name) continue;
                for (const auto& pl : e.polylines) {
                    std::vector<QVector3D> l;
                    for (size_t i = 0; i + 2 < pl.size(); i += 3) l.emplace_back(pl[i], pl[i + 1], pl[i + 2]);
                    if (l.size() >= 2) out.push_back(std::move(l));
                }
            }
        } else if (t.kind == PickTarget::Kind::Vertex) {
            for (const auto& v : b.mesh.vertices)
                if (v.name == t.name) out.push_back({QVector3D(v.position[0], v.position[1], v.position[2])});
        }
    }
    return out;
}

void Viewport::setErrorPlaces(std::vector<DrawErrorPlace> places) {
    errorPlaces_ = std::move(places);
    update();
}

void Viewport::setTemporaryLines(std::vector<DrawPolyline> lines) {
    temporaryLines_ = std::move(lines);
    update();
}

void Viewport::setSheetOverlaps(std::vector<DrawOverlap> overlaps) {
    overlaps_ = std::move(overlaps);
    update();
}

void Viewport::drawSheetOverlaps(QPainter& p) {
    if (overlaps_.empty()) return;
    QColor fill = COLOR_ERROR_PLACE.color;
    fill.setAlpha(SHEET_OVERLAP_FILL_ALPHA);
    for (const auto& o : overlaps_) {
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        for (size_t i = 0; i + 2 < o.triangles.size(); i += 3) {
            const QPointF t[3] = {camera_.project(o.triangles[i]), camera_.project(o.triangles[i + 1]), camera_.project(o.triangles[i + 2])};
            p.drawPolygon(t, 3);
        }
        p.setPen(QPen(COLOR_ERROR_PLACE.color, SHEET_OVERLAP_EDGE_WIDTH_PX, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        for (const auto& l : o.lines) {
            QPolygonF poly;
            for (const auto& w : l) poly << camera_.project(w);
            p.drawPolyline(poly);
        }
    }
}

void Viewport::drawErrorPlaces(QPainter& p) {
    for (int pass = 0; pass < 2; ++pass)
        for (const auto& ep : errorPlaces_) {
            if (ep.hovered != (pass == 1)) continue;
            QColor c = COLOR_ERROR_PLACE.color;
            c.setAlpha(ep.hovered ? 255 : ERROR_PLACE_ALPHA);
            QPen pen(c, ep.hovered ? ERROR_PLACE_HOVER_WIDTH_PX : ERROR_PLACE_WIDTH_PX, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            for (const auto& l : ep.lines) {
                if (l.size() == 1) {
                    const QPointF s = camera_.project(l.front());
                    const double h = ERROR_PLACE_POINT_PX / 2.0;
                    p.drawLine(s + QPointF(-h, -h), s + QPointF(h, h));
                    p.drawLine(s + QPointF(-h, h), s + QPointF(h, -h));
                    continue;
                }
                QPolygonF poly;
                for (const auto& w : l) poly << camera_.project(w);
                p.drawPolyline(poly);
            }
        }
}

void Viewport::setOriginHidden(bool hidden) {
    if (originHidden_ == hidden) return;
    originHidden_ = hidden;
    update();
}

void Viewport::drawOrigin(QPainter& p) {
    if (originHidden_) return;
    const QPointF o = camera_.project(QVector3D(0, 0, 0));
    const ColorToken* cols[3] = {&COLOR_AXIS_X, &COLOR_AXIS_Y, &COLOR_AXIS_Z};
    const QVector3D axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int i = 0; i < 3; ++i) {
        const QPointF e = camera_.project(axes[i] * float(camera_.mmPerPx() * ORIGIN_TRIAD_PX));
        p.setPen(QPen(cols[i]->color, 2));
        p.drawLine(o, e);
    }
}

std::optional<std::pair<QPointF, QPointF>> Viewport::axisSegmentOf(const std::string& id) const {
    for (int i = 0; i < 3; ++i)
        if (id == DATUM_AXES[i].id) return axisSegment(i);
    if (const auto cp = csysPartOf(id); cp && cp->part.size() == 1)
        if (const DrawCsys* c = csysOf(cp->csys)) {
            const QVector3D d = cp->part == "x" ? c->x : cp->part == "y" ? c->y : c->z;
            return std::pair<QPointF, QPointF>{camera_.project(c->origin), camera_.project(c->origin + d * float(camera_.mmPerPx() * CSYS_ARROW_PX))};
        }
    for (const auto& a : refAxes_)
        if (a.id == id) {
            const QVector3D d = a.dir * float(planeHalf_);
            return std::pair<QPointF, QPointF>{camera_.project(a.point - d), camera_.project(a.point + d)};
        }
    return std::nullopt;
}

std::pair<QPointF, QPointF> Viewport::axisSegment(int i) const {
    QVector3D a(0, 0, 0);
    a[i] = float(planeHalf_);
    return {camera_.project(-a), camera_.project(a)};
}

void Viewport::drawDatumsAndVertices(QPainter& p) {
    auto marked = [&](const PickTarget& t) -> const ColorToken* {
        if (emphasized(t)) return &COLOR_LIST_HOVER;
        if (selection_.count(t)) return &COLOR_SELECTED;
        if (hovered(t)) return &COLOR_HOVER;
        return nullptr;
    };
    const ColorToken* cols[3] = {&COLOR_AXIS_X, &COLOR_AXIS_Y, &COLOR_AXIS_Z};
    for (int i = 0; i < 3; ++i) {
        const PickTarget t{PickTarget::Kind::Axis, {}, DATUM_AXES[i].id};
        const ColorToken* m = marked(t);
        if (!axesVisible_ && !m && !shownPlanes_.count(t.name)) continue;
        const auto [a, b] = axisSegment(i);
        p.setPen(QPen(m ? m->color : cols[i]->color, m ? EDGE_SELECTED_WIDTH_PX : 1, Qt::DashDotLine));
        p.drawLine(a, b);
    }
    for (const auto& a : refAxes_) {
        const PickTarget t{PickTarget::Kind::Axis, {}, a.id};
        const ColorToken* m = marked(t);
        const auto [s0, s1] = *axisSegmentOf(a.id);
        p.setPen(QPen(m ? m->color : COLOR_AXIS_REF.color, m ? EDGE_SELECTED_WIDTH_PX : 1, Qt::DashDotLine));
        p.drawLine(s0, s1);
    }
    auto ring = [&](const QPointF& c, const ColorToken* m) {
        const double r = (m == &COLOR_SELECTED ? VERTEX_SELECTED_PX : VERTEX_HOVER_PX) / 2.0;
        p.setPen(QPen(m->color, 2));
        p.setBrush(m->color);
        p.drawEllipse(c, r, r);
        p.setBrush(Qt::NoBrush);
    };
    if (const ColorToken* m = marked({PickTarget::Kind::Origin, {}, "origin"})) ring(camera_.project(QVector3D(0, 0, 0)), m);
    for (const auto& b : bodies_)
        for (const auto& v : b.mesh.vertices)
            if (const ColorToken* m = marked({PickTarget::Kind::Vertex, b.mesh.bodyId, v.name}))
                ring(camera_.project(QVector3D(v.position[0], v.position[1], v.position[2])), m);
}

bool Viewport::pointVisible(const QVector3D& w) const {
    QVector3D o, dir;
    camera_.ray(camera_.project(w), o, dir);
    const QVector3D toCam = -dir.normalized();
    const float eps = float(std::max(1e-6, camera_.mmPerPx() * 0.5));
    for (const auto& b : bodies_) {
        if (b.alpha < 1.0f) continue;
        const auto& P = b.mesh.positions;
        const auto& T = b.mesh.triangles;
        for (size_t i = 0; i + 2 < T.size(); i += 3) {
            const QVector3D a(P[3 * T[i]], P[3 * T[i] + 1], P[3 * T[i] + 2]);
            const QVector3D e1 = QVector3D(P[3 * T[i + 1]], P[3 * T[i + 1] + 1], P[3 * T[i + 1] + 2]) - a;
            const QVector3D e2 = QVector3D(P[3 * T[i + 2]], P[3 * T[i + 2] + 1], P[3 * T[i + 2] + 2]) - a;
            const QVector3D pv = QVector3D::crossProduct(toCam, e2);
            const float det = QVector3D::dotProduct(e1, pv);
            if (std::abs(det) < 1e-12f) continue;
            const QVector3D tv = w - a;
            const float u = QVector3D::dotProduct(tv, pv) / det;
            if (u < 0 || u > 1) continue;
            const QVector3D qv = QVector3D::crossProduct(tv, e1);
            const float v = QVector3D::dotProduct(toCam, qv) / det;
            if (v < 0 || u + v > 1) continue;
            if (QVector3D::dotProduct(e2, qv) / det > eps) return false;
        }
    }
    return true;
}

std::set<PickTarget> instanceFaces(const View& v, const std::string& path) {
    std::set<PickTarget> out;
    for (const auto& b : v.bodies())
        if (b.mesh.bodyId.rfind(path + "/", 0) == 0)
            for (const auto& fr : b.mesh.faceRanges) out.insert({PickTarget::Kind::Face, b.mesh.bodyId, fr.name});
    return out;
}

std::optional<PickTarget> faceUnderRay(const std::vector<DrawBody>& bodies, const Camera& camera, const QPointF& s) {
    QVector3D o, dir;
    camera.ray(s, o, dir);
    dir.normalize();
    std::optional<PickTarget> best;
    float bestT = std::numeric_limits<float>::max();
    for (const auto& b : bodies) {
        if (!b.pickable || b.pickAs || b.alpha < 1.0f) continue;
        const auto& P = b.mesh.positions;
        const auto& T = b.mesh.triangles;
        auto vtx = [&](uint32_t i) { return QVector3D(P[3 * i], P[3 * i + 1], P[3 * i + 2]); };
        for (const auto& fr : b.mesh.faceRanges)
            for (uint32_t k = fr.firstTriangle; k < fr.firstTriangle + fr.count && 3 * size_t(k) + 2 < T.size(); ++k) {
                const QVector3D a = vtx(T[3 * k]), e1 = vtx(T[3 * k + 1]) - a, e2 = vtx(T[3 * k + 2]) - a;
                const QVector3D pv = QVector3D::crossProduct(dir, e2);
                const float det = QVector3D::dotProduct(e1, pv);
                if (std::abs(det) < 1e-12f) continue;
                const QVector3D tv = o - a;
                const float u = QVector3D::dotProduct(tv, pv) / det;
                if (u < 0 || u > 1) continue;
                const QVector3D qv = QVector3D::crossProduct(tv, e1);
                const float v = QVector3D::dotProduct(dir, qv) / det;
                if (v < 0 || u + v > 1) continue;
                const float t = QVector3D::dotProduct(e2, qv) / det;
                if (camera.perspective && t < 0) continue;
                if (t < bestT) bestT = t, best = PickTarget{PickTarget::Kind::Face, b.mesh.bodyId, fr.name};
            }
    }
    return best;
}

std::optional<std::pair<double, PickTarget>> Viewport::pickVertex(const QPointF& s) const {
    std::optional<std::pair<double, PickTarget>> best;
    for (const auto& b : bodies_) {
        if (!b.pickable) continue;
        for (const auto& v : b.mesh.vertices) {
            const QVector3D w(v.position[0], v.position[1], v.position[2]);
            const QPointF ps = camera_.project(w);
            const double d = std::hypot(ps.x() - s.x(), ps.y() - s.y());
            if (d > PICK_POINT_PX) continue;
            const PickTarget t{PickTarget::Kind::Vertex, b.mesh.bodyId, v.name};
            if (best && (d > best->first || (d == best->first && !pickNameLess(t.name, best->second.name)))) continue;
            if (!pointVisible(w)) continue;
            best = {{d, t}};
        }
    }
    return best;
}

void Viewport::setSketchPicks(std::vector<DrawSketchPick> picks) {
    sketchPicks_ = std::move(picks);
    update();
}

std::optional<std::pair<double, PickTarget>> Viewport::pickSketch(const QPointF& s, bool curves) const {
    std::optional<std::pair<double, PickTarget>> best;
    for (const auto& p : sketchPicks_) {
        if ((p.kind == DrawSketchPick::Kind::Point) == curves || p.points.empty()) continue;
        double d = 1e300;
        if (p.kind == DrawSketchPick::Kind::Point) {
            const QPointF q = camera_.project(p.points[0]);
            d = std::hypot(q.x() - s.x(), q.y() - s.y());
        } else {
            for (size_t i = 0; i + 1 < p.points.size(); ++i) d = std::min(d, segDist(s, camera_.project(p.points[i]), camera_.project(p.points[i + 1])));
        }
        if (d > (curves ? PICK_CURVE_PX : PICK_POINT_PX)) continue;
        const PickTarget t{PickTarget::Kind::SketchEntity, p.sketch, p.entity};
        if (!best || d < best->first) best = {{d, t}};
    }
    return best;
}

std::optional<PickTarget> Viewport::pickDatum(const QPointF& s) const {
    const QPointF o = camera_.project(QVector3D(0, 0, 0));
    if (!originHidden_ && std::hypot(o.x() - s.x(), o.y() - s.y()) <= PICK_POINT_PX) return PickTarget{PickTarget::Kind::Origin, {}, "origin"};
    for (const auto& c : csys_) {
        const QPointF co = camera_.project(c.origin);
        if (std::hypot(co.x() - s.x(), co.y() - s.y()) <= PICK_POINT_PX) return PickTarget{PickTarget::Kind::Origin, {}, csysPartName(c.id, {})};
    }
    for (const auto& rp : refPoints_) {
        const QPointF po = camera_.project(rp.point);
        if (std::hypot(po.x() - s.x(), po.y() - s.y()) <= PICK_POINT_PX) return PickTarget{PickTarget::Kind::Origin, {}, refPointPickName(rp.id)};
    }
    std::optional<std::pair<double, PickTarget>> best;
    for (const auto& c : csys_)
        for (const char* ax : {"x", "y", "z"}) {
            const std::string name = csysPartName(c.id, ax);
            const auto [a, b] = *axisSegmentOf(name);
            const double d = segDist(s, a, b);
            if (d <= PICK_CURVE_PX && (!best || d < best->first)) best = {{d, PickTarget{PickTarget::Kind::Axis, {}, name}}};
        }
    for (int i = 0; i < 3; ++i) {
        const PickTarget t{PickTarget::Kind::Axis, {}, DATUM_AXES[i].id};
        if (!axesVisible_ && !hovered(t) && !selection_.count(t) && !shownPlanes_.count(t.name)) continue;
        const auto [a, b] = axisSegment(i);
        const double d = segDist(s, a, b);
        if (d <= PICK_CURVE_PX && (!best || d < best->first)) best = {{d, t}};
    }
    for (const auto& a : refAxes_) {
        const auto [s0, s1] = *axisSegmentOf(a.id);
        const double d = segDist(s, s0, s1);
        if (d <= PICK_CURVE_PX && (!best || d < best->first)) best = {{d, PickTarget{PickTarget::Kind::Axis, {}, a.id}}};
    }
    for (const auto& c : curves_)
        for (size_t i = 0; i + 1 < c.points.size(); ++i) {
            const double d = segDist(s, camera_.project(c.points[i]), camera_.project(c.points[i + 1]));
            if (d <= PICK_CURVE_PX && (!best || d < best->first)) best = {{d, PickTarget{PickTarget::Kind::Axis, {}, paramCurvePickName(c.id)}}};
        }
    if (nestedPickable_)
        for (const auto& a : nested_.axes) {
            const QVector3D dv = a.dir * float(planeHalf_);
            const double d = segDist(s, camera_.project(a.point - dv), camera_.project(a.point + dv));
            if (d <= PICK_CURVE_PX && (!best || d < best->first)) best = {{d, nestedTarget(PickTarget::Kind::Axis, a.id)}};
        }
    if (best) return best->second;
    return std::nullopt;
}

std::string Viewport::refAxisAt(const QPoint& p) const {
    std::string best;
    double bestD = PICK_CURVE_PX;
    for (const auto& a : refAxes_) {
        const auto seg = axisSegmentOf(a.id);
        if (!seg) continue;
        const double d = segDist(QPointF(p), seg->first, seg->second);
        if (d <= bestD) bestD = d, best = a.id;
    }
    return best;
}

PickTarget Viewport::pickAt(const QPoint& pos, bool facesAllowed, bool edgesAllowed, bool planesAllowed) const {
    const auto c = candidates(pos, facesAllowed, edgesAllowed, planesAllowed, false);
    return c.empty() ? PickTarget{} : c.front();
}

void Viewport::setSelectionFilter(SelectionFilter f) {
    if (filter_ == f) return;
    filter_ = f;
    if (hover_.kind != PickTarget::Kind::None && !selectionFilterPasses(f, hover_.kind)) {
        hover_ = {};
        emit hoverChanged();
    }
    update();
}

std::vector<PickTarget> Viewport::candidatesAt(const QPoint& pos, bool facesAllowed, bool edgesAllowed, bool planesAllowed) const {
    return candidates(pos, facesAllowed, edgesAllowed, planesAllowed, true);
}

std::vector<PickTarget> Viewport::candidates(const QPoint& pos, bool facesAllowed, bool edgesAllowed, bool planesAllowed, bool all) const {
    std::vector<PickTarget> out;
    auto add = [&](const PickTarget& t) {
        if (t.kind == PickTarget::Kind::None || !selectionFilterPasses(filter_, t.kind)) return;
        if (std::find(out.begin(), out.end(), t) == out.end()) out.push_back(t);
    };
    ensureIdBuffer();
    if (idImage_.isNull()) return out;
    const double dpr = devicePixelRatioF();
    const int cx = int(pos.x() * dpr), cy = int(pos.y() * dpr);
    const int R = int(PICK_WINDOW_PX * dpr);
    std::optional<std::pair<double, PickTarget>> bestEdge, bestFace, bestPlane, bestRegion, bestWeld;
    std::vector<std::pair<double, PickTarget>> nearFaces;
    const bool surfacesNow = surfacePick_ && surfacePick_();
    for (int y = cy - R; y <= cy + R; ++y) {
        if (y < 0 || y >= idImage_.height()) continue;
        const uchar* row = idImage_.constScanLine(y);
        for (int x = cx - R; x <= cx + R; ++x) {
            if (x < 0 || x >= idImage_.width()) continue;
            const uchar* px = row + 4 * x;
            const uint32_t id = uint32_t(px[0]) | (uint32_t(px[1]) << 8) | (uint32_t(px[2]) << 16);
            if (id == 0 || id > pickTable_.size()) continue;
            const PickTarget& t = pickTable_[id - 1];
            if (!selectionFilterPasses(filter_, t.kind)) continue;
            if (t.kind == PickTarget::Kind::Plane && paramSurfaceOf(t.name) && !surfacesNow) continue;
            const double d = std::hypot(x - cx, y - cy) / dpr;
            auto consider = [&](std::optional<std::pair<double, PickTarget>>& best, double tol) {
                if (d > tol) return;
                if (!best || d < best->first || (d == best->first && pickNameLess(t.name, best->second.name))) best = {{d, t}};
            };
            switch (t.kind) {
                case PickTarget::Kind::Edge: if (edgesAllowed) consider(bestEdge, PICK_CURVE_PX); break;
                case PickTarget::Kind::Face:
                    if (facesAllowed) {
                        consider(bestFace, 0.5);
                        if (d <= PICK_CURVE_PX) nearFaces.push_back({d, t});
                    }
                    break;
                case PickTarget::Kind::Plane: if (planesAllowed) consider(bestPlane, 0.5); break;
                case PickTarget::Kind::Region: if (facesAllowed) consider(bestRegion, 0.5); break;
                case PickTarget::Kind::Weld: if (weldsPickable_ && edgesAllowed) consider(bestWeld, 0.5); break;
                default: break;
            }
        }
    }
    auto passes = [&](const std::optional<std::pair<double, PickTarget>>& c) { return c && selectionFilterPasses(filter_, c->second.kind); };
    if (!bestFace && !nearFaces.empty() && !selectionFilterPasses(filter_, PickTarget::Kind::Edge))
        bestFace = *std::min_element(nearFaces.begin(), nearFaces.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    if (bestWeld) add(bestWeld->second);
    std::optional<std::pair<double, PickTarget>> sc;
    if (edgesAllowed) {
        auto v = pickVertex(QPointF(pos));
        if (!passes(v)) v.reset();
        auto sp = pickSketch(QPointF(pos), false);
        if (!passes(sp)) sp.reset();
        if (sp && (!v || sp->first < v->first)) std::swap(v, sp);
        if (v) add(v->second);
        if (sp) add(sp->second);
        sc = pickSketch(QPointF(pos), true);
        if (!passes(sc)) sc.reset();
        if (sc && (!bestEdge || sc->first < bestEdge->first)) add(sc->second);
    }
    if (bestEdge) add(bestEdge->second);
    if (sc) add(sc->second);
    if (bestRegion) {
        add(bestRegion->second);
        if (all && facesAllowed && !bestFace)
            if (auto f = faceUnderRay(bodies_, camera_, QPointF(pos))) add(*f);
    }
    if (bestFace) add(bestFace->second);
    if (facesAllowed)
        if (auto d = pickDatum(QPointF(pos))) add(*d);
    if (bestPlane) add(bestPlane->second);
    if (planesAllowed && nestedPickable_)
        for (const auto& pd : nested_.planes)
            if (nestedPlaneShown(pd.id) && nestedPlaneQuad(pd).containsPoint(QPointF(pos), Qt::OddEvenFill)) {
                add(nestedTarget(PickTarget::Kind::Plane, pd.id));
                break;
            }
    if (!all || out.empty()) return out;
    std::stable_sort(nearFaces.begin(), nearFaces.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    if (facesAllowed)
        for (const auto& [d, t] : nearFaces) add(t);
    if (planesAllowed)
        for (const auto& pd : planes_)
            if (nestedPlaneQuad(pd).containsPoint(QPointF(pos), Qt::OddEvenFill)) add(PickTarget{PickTarget::Kind::Plane, {}, pd.id});
    if (facesAllowed)
        for (int i = 0; i < 3; ++i) {
            const auto [a, b] = axisSegment(i);
            if (segDist(QPointF(pos), a, b) <= PICK_CURVE_PX) add(PickTarget{PickTarget::Kind::Axis, {}, DATUM_AXES[i].id});
        }
    return out;
}

std::optional<QVector3D> Viewport::pointUnder(const QPoint& pos) const {
    ensureIdBuffer();
    if (depth_.empty() || idImage_.isNull()) return std::nullopt;
    const double dpr = devicePixelRatioF();
    const int x = int(pos.x() * dpr), y = int(pos.y() * dpr);
    if (x < 0 || y < 0 || x >= idImage_.width() || y >= idImage_.height()) return std::nullopt;
    const float d = depth_[size_t(idImage_.height() - 1 - y) * idImage_.width() + x];
    if (d >= 1.0f) return std::nullopt;
    return camera_.unproject(QPointF(pos), d);
}

std::optional<QPoint> Viewport::screenPosOf(const PickTarget& t) const {
    ensureIdBuffer();
    if (idImage_.isNull()) return std::nullopt;
    if (t.kind == PickTarget::Kind::SketchEntity) {
        for (const auto& p : sketchPicks_) {
            if (p.sketch != t.body || p.entity != t.name || p.points.empty()) continue;
            std::vector<QPointF> cands;
            if (p.kind == DrawSketchPick::Kind::Point) cands.push_back(camera_.project(p.points[0]));
            for (size_t i = 0; i + 1 < p.points.size(); ++i)
                for (double f : {0.5, 0.3, 0.7}) cands.push_back(camera_.project(p.points[i] + (p.points[i + 1] - p.points[i]) * float(f)));
            for (const auto& c : cands) {
                const QPoint lp(int(std::lround(c.x())), int(std::lround(c.y())));
                if (rect().contains(lp) && pickAt(lp) == t) return lp;
            }
        }
        return std::nullopt;
    }
    if (const DrawPlane* pd = nestedPlaneOf(t)) {
        const QPolygonF quad = nestedPlaneQuad(*pd);
        for (double fx : {0.5, 0.3, 0.7, 0.15, 0.85})
            for (double fy : {0.5, 0.3, 0.7, 0.15, 0.85}) {
                const QPointF c = quad[0] + (quad[1] - quad[0]) * fx + (quad[3] - quad[0]) * fy;
                const QPoint lp(int(std::lround(c.x())), int(std::lround(c.y())));
                if (rect().contains(lp) && pickAt(lp) == t) return lp;
            }
        return std::nullopt;
    }
    if (const DrawAxis* na = nestedAxisOf(t)) {
        const QVector3D dv = na->dir * float(planeHalf_);
        const QPointF a = camera_.project(na->point - dv), b = camera_.project(na->point + dv);
        for (int k = 1; k < 64; ++k) {
            const double f = (k % 2 ? 32 + (k + 1) / 2 : 32 - k / 2) / 64.0;
            const QPointF c = a + (b - a) * f;
            const QPoint lp(int(std::lround(c.x())), int(std::lround(c.y())));
            if (rect().contains(lp) && pickAt(lp) == t) return lp;
        }
        return std::nullopt;
    }
    if (t.kind == PickTarget::Kind::Vertex || t.kind == PickTarget::Kind::Origin || t.kind == PickTarget::Kind::Axis) {
        std::vector<QPointF> cands;
        if (t.kind == PickTarget::Kind::Origin) {
            const auto cp = csysPartOf(t.name);
            const DrawCsys* c = cp ? csysOf(cp->csys) : nullptr;
            const auto rp = refPointOf(t.name);
            QVector3D at = c ? c->origin : QVector3D(0, 0, 0);
            if (rp)
                for (const auto& x : refPoints_)
                    if (x.id == *rp) at = x.point;
            cands.push_back(camera_.project(at));
        }
        if (t.kind == PickTarget::Kind::Axis)
            if (const auto seg = axisSegmentOf(t.name)) {
                const auto [a, b] = *seg;
                for (double f : {0.85, 0.15, 0.7, 0.3, 0.95, 0.05}) cands.push_back(a + (b - a) * f);
                for (int k = 1; k < 64; ++k) cands.push_back(a + (b - a) * (k / 64.0));
            }
        if (const auto pc = t.kind == PickTarget::Kind::Axis ? paramCurveOf(t.name) : std::nullopt)
            for (const auto& c : curves_)
                if (c.id == *pc)
                    for (size_t i = 0; i + 1 < c.points.size(); ++i) cands.push_back((camera_.project(c.points[i]) + camera_.project(c.points[i + 1])) / 2);
        for (const auto& b : bodies_)
            if (b.mesh.bodyId == t.body)
                for (const auto& v : b.mesh.vertices)
                    if (t.kind == PickTarget::Kind::Vertex && v.name == t.name) cands.push_back(camera_.project(QVector3D(v.position[0], v.position[1], v.position[2])));
        for (const auto& c : cands) {
            const QPoint lp(int(std::lround(c.x())), int(std::lround(c.y())));
            if (rect().contains(lp) && pickAt(lp) == t) return lp;
        }
        return std::nullopt;
    }
    uint32_t id = 0;
    for (size_t i = 0; i < pickTable_.size(); ++i)
        if (pickTable_[i] == t) id = uint32_t(i + 1);
    if (!id) return std::nullopt;
    std::vector<QPoint> pts;
    for (int y = 0; y < idImage_.height(); ++y) {
        const uchar* row = idImage_.constScanLine(y);
        for (int x = 0; x < idImage_.width(); ++x) {
            const uchar* px = row + 4 * x;
            if ((uint32_t(px[0]) | (uint32_t(px[1]) << 8) | (uint32_t(px[2]) << 16)) == id) pts.push_back({x, y});
        }
    }
    if (pts.empty()) return std::nullopt;
    double sx = 0, sy = 0;
    for (const auto& p : pts) sx += p.x(), sy += p.y();
    const QPointF c(sx / pts.size(), sy / pts.size());
    const double dpr = devicePixelRatioF();
    std::sort(pts.begin(), pts.end(), [&](const QPoint& a, const QPoint& b) {
        const double da = std::hypot(a.x() - c.x(), a.y() - c.y()), db = std::hypot(b.x() - c.x(), b.y() - c.y());
        if (da != db) return da < db;
        return a.y() != b.y() ? a.y() < b.y() : a.x() < b.x();
    });
    for (const auto& p : pts) {
        const QPoint lp(int(std::lround(p.x() / dpr)), int(std::lround(p.y() / dpr)));
        if (pickAt(lp) == t) return lp;
    }
    return std::nullopt;
}

bool Viewport::sceneBounds(QVector3D& mn, QVector3D& mx) const {
    bool any = false;
    for (const auto& b : bodies_) {
        for (size_t i = 0; i + 2 < b.mesh.positions.size(); i += 3) {
            const QVector3D p(b.mesh.positions[i], b.mesh.positions[i + 1], b.mesh.positions[i + 2]);
            if (!any) mn = mx = p, any = true;
            mn = QVector3D(std::min(mn.x(), p.x()), std::min(mn.y(), p.y()), std::min(mn.z(), p.z()));
            mx = QVector3D(std::max(mx.x(), p.x()), std::max(mx.y(), p.y()), std::max(mx.z(), p.z()));
        }
    }
    for (const auto& rp : refPoints_) {
        const QVector3D& p = rp.point;
        if (!any) mn = mx = p, any = true;
        mn = QVector3D(std::min(mn.x(), p.x()), std::min(mn.y(), p.y()), std::min(mn.z(), p.z()));
        mx = QVector3D(std::max(mx.x(), p.x()), std::max(mx.y(), p.y()), std::max(mx.z(), p.z()));
    }
    return any;
}

Camera Viewport::fitted(Camera c) const {
    QVector3D mn, mx;
    if (!sceneBounds(mn, mx)) {
        const float h = float(planeHalf_);
        mn = QVector3D(-h, -h, -h);
        mx = QVector3D(h, h, h);
    }
    c.fit(mn, mx);
    return c;
}

bool Viewport::targetBounds(const std::set<PickTarget>& targets, QVector3D& mn, QVector3D& mx) const {
    bool any = false;
    auto add = [&](const QVector3D& p) {
        if (!any) mn = mx = p, any = true;
        mn = QVector3D(std::min(mn.x(), p.x()), std::min(mn.y(), p.y()), std::min(mn.z(), p.z()));
        mx = QVector3D(std::max(mx.x(), p.x()), std::max(mx.y(), p.y()), std::max(mx.z(), p.z()));
    };
    auto pos = [](const exchange::BodyMesh& m, uint32_t v) { return QVector3D(m.positions[3 * v], m.positions[3 * v + 1], m.positions[3 * v + 2]); };
    for (const PickTarget& t : targets) {
        if (t.kind == PickTarget::Kind::Face || t.kind == PickTarget::Kind::Edge || t.kind == PickTarget::Kind::Vertex)
            for (const auto& b : bodies_) {
                if (!t.body.empty() && b.mesh.bodyId != t.body) continue;
                bool found = false;
                if (t.kind == PickTarget::Kind::Face)
                    for (const auto& fr : b.mesh.faceRanges) {
                        if (fr.name != t.name) continue;
                        for (uint32_t k = fr.firstTriangle; k < fr.firstTriangle + fr.count && 3 * k + 2 < b.mesh.triangles.size(); ++k)
                            for (int c = 0; c < 3; ++c) add(pos(b.mesh, b.mesh.triangles[3 * k + c]));
                        found = true;
                    }
                if (t.kind == PickTarget::Kind::Edge)
                    for (const auto& e : b.mesh.edges) {
                        if (e.name != t.name) continue;
                        for (const auto& pl : e.polylines)
                            for (size_t i = 0; i + 2 < pl.size(); i += 3) add(QVector3D(pl[i], pl[i + 1], pl[i + 2]));
                        found = true;
                    }
                if (t.kind == PickTarget::Kind::Vertex)
                    for (const auto& v : b.mesh.vertices)
                        if (v.name == t.name) add(QVector3D(v.position[0], v.position[1], v.position[2])), found = true;
                if (found) break;
            }
        if (t.kind == PickTarget::Kind::Origin) add(QVector3D(0, 0, 0));
        if (t.kind == PickTarget::Kind::Plane)
            for (const auto& pd : planes_) {
                if (pd.id != t.name) continue;
                auto q = [](const Vec3& v) { return QVector3D(float(v.x()), float(v.y()), float(v.z())); };
                const QVector3D x = q(pd.frame.x) * float(planeHalf_), y = q(pd.frame.y) * float(planeHalf_);
                for (float sx : {-1.0f, 1.0f})
                    for (float sy : {-1.0f, 1.0f}) add(pd.center + x * sx + y * sy);
            }
        if (t.kind == PickTarget::Kind::Axis) {
            for (int i = 0; i < 3; ++i)
                if (t.name == DATUM_AXES[i].id) {
                    QVector3D a(0, 0, 0);
                    a[i] = float(planeHalf_);
                    add(-a), add(a);
                }
            for (const auto& a : refAxes_)
                if (a.id == t.name) add(a.point - a.dir * float(planeHalf_)), add(a.point + a.dir * float(planeHalf_));
        }
        if (t.kind == PickTarget::Kind::Region)
            for (const auto& r : regions_)
                if (r.sketch == t.body && (t.name.empty() || r.regionId == t.name))
                    for (const auto& p : r.triangles) add(p);
        if (t.kind == PickTarget::Kind::SketchEntity)
            for (const auto& sp : sketchPicks_)
                if (sp.sketch == t.body && (t.name.empty() || sp.entity == t.name))
                    for (const auto& p : sp.points) add(p);
        if (t.kind == PickTarget::Kind::Weld)
            for (const auto& w : welds_)
                if (w.id == t.name)
                    for (const auto& pl : w.polylines)
                        for (const auto& p : pl) add(p);
    }
    return any;
}

bool Viewport::centerOn(const std::set<PickTarget>& targets, bool animated) {
    QVector3D mn, mx;
    if (!targetBounds(targets, mn, mx)) return false;
    Camera c = targetCamera();
    c.frameOn(mn, mx, SELECTION_FRAME_FRACTION);
    if (animated && animMs_ > 0) animateTo(c);
    else {
        stopAnimation();
        setCamera(c);
    }
    return true;
}

void Viewport::fitAll(bool animated) {
    const Camera c = fitted(targetCamera());
    if (animated) {
        animateTo(c);
        return;
    }
    stopAnimation();
    setCamera(c);
}

QVector3D Viewport::rotationPivot(const QPoint& p) const {
    bool planeUnder = false;
    ensureIdBuffer();
    if (!bodies_.empty() && !idImage_.isNull()) {
        const double dpr = devicePixelRatioF();
        const int x = int(p.x() * dpr), y = int(p.y() * dpr);
        if (x >= 0 && y >= 0 && x < idImage_.width() && y < idImage_.height()) {
            const uchar* px = idImage_.constScanLine(y) + 4 * x;
            const uint32_t id = uint32_t(px[0]) | (uint32_t(px[1]) << 8) | (uint32_t(px[2]) << 16);
            planeUnder = id > 0 && id <= pickTable_.size() && pickTable_[id - 1].kind == PickTarget::Kind::Plane;
        }
    }
    if (!planeUnder)
        if (auto w = pointUnder(p)) return *w;
    QVector3D mn, mx;
    if (sceneBounds(mn, mx)) return (mn + mx) * 0.5f;
    return QVector3D(0, 0, 0);
}

void Viewport::mousePressEvent(QMouseEvent* e) {
    stopAnimation();
    if (e->button() == Qt::LeftButton) dropRelease_ = false;
    const bool rightRotate = mouseProfile_ == MouseProfile::RightButton;
    if (e->button() == Qt::MiddleButton || (rightRotate && e->button() == Qt::RightButton)) {
        if (e->button() == Qt::RightButton) rightPress_ = e->position();
        gestureArmed_ = true;
        gestureButton_ = e->button();
        gestureMods_ = e->modifiers();
        pressPos_ = lastPos_ = e->position().toPoint();
        cam0_ = camera_;
        pivot_ = rotationPivot(pressPos_);
        return;
    }
    if (e->button() == Qt::LeftButton || e->button() == Qt::RightButton) emit clicked(e->position().toPoint(), e->button());
    if (tool_ && tool_->mousePress(e)) return;
    QOpenGLWidget::mousePressEvent(e);
}

namespace {
bool inputFieldFocused() {
    QWidget* f = QApplication::focusWidget();
    return f && (f->inherits("QLineEdit") || f->inherits("QTextEdit") || f->inherits("QPlainTextEdit"));
}
}

void Viewport::mouseMoveEvent(QMouseEvent* e) {
    const QPoint pos = e->position().toPoint();
    if (!hasFocus() && !inputFieldFocused()) setFocus(Qt::MouseFocusReason);
    if (gestureArmed_ && gesture_ == Gesture::None && (pos - pressPos_).manhattanLength() > DRAG_THRESHOLD_PX) {
        if (mouseProfile_ == MouseProfile::RightButton && gestureButton_ == Qt::MiddleButton) gesture_ = Gesture::Pan;
        else
            gesture_ = (gestureMods_ & Qt::ControlModifier) ? Gesture::Pan
                       : (gestureMods_ & Qt::ShiftModifier) ? Gesture::Zoom
                                                            : Gesture::Rotate;
        rightPress_.reset();
    }
    if (gesture_ != Gesture::None) {
        if (gesture_ == Gesture::Rotate) {
            Camera c = Camera::rotated(cam0_, QPointF(pos - pressPos_), pivot_);
            c.viewport = camera_.viewport;
            camera_ = c;
        } else if (gesture_ == Gesture::Pan) {
            camera_.panPixels(QPointF(pos - lastPos_), &pivot_);
        } else {
            camera_.zoomAt(QPointF(pressPos_), std::pow(ZOOM_STEP_FACTOR, -(pos.y() - lastPos_.y()) / 20.0));
        }
        lastPos_ = pos;
        dirty_ = true;
        update();
        emit cameraChanged();
        return;
    }
    if (tool_ && tool_->mouseMove(e)) return;
    QOpenGLWidget::mouseMoveEvent(e);
}

void Viewport::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() == gestureButton_ && gestureArmed_) {
        gestureArmed_ = false;
        if (gesture_ == Gesture::Rotate) update();
        gesture_ = Gesture::None;
        gestureButton_ = Qt::NoButton;
        if (rightPress_ && tool_) {
            QMouseEvent press(QEvent::MouseButtonPress, *rightPress_, mapToGlobal(*rightPress_), Qt::RightButton, Qt::RightButton,
                              e->modifiers());
            tool_->mousePress(&press);
            tool_->mouseRelease(e);
        }
        rightPress_.reset();
        return;
    }
    if (dropRelease_ && e->button() == Qt::LeftButton) {
        dropRelease_ = false;
        return;
    }
    if (tool_ && tool_->mouseRelease(e)) return;
    QOpenGLWidget::mouseReleaseEvent(e);
}

void Viewport::mouseDoubleClickEvent(QMouseEvent* e) {
    const ViewportTool* before = tool_;
    if (tool_ && tool_->mouseDoubleClick(e)) {
        dropRelease_ = tool_ != before;
        return;
    }
    QOpenGLWidget::mouseDoubleClickEvent(e);
}

namespace {
inline constexpr double TRACKPAD_PX_PER_ANGLE = 0.5;
inline constexpr double TRACKPAD_PINCH_GAIN = 1.0;

bool trackpadScroll(const QWheelEvent& e) {
    const QPointingDevice* d = e.pointingDevice();
    return (d && d->type() == QInputDevice::DeviceType::TouchPad) || e.phase() != Qt::NoScrollPhase;
}
}

void Viewport::wheelEvent(QWheelEvent* e) {
    stopAnimation();
    if (trackpadScroll(*e)) {
        const QPointF d = !e->pixelDelta().isNull() ? QPointF(e->pixelDelta()) : QPointF(e->angleDelta()) * TRACKPAD_PX_PER_ANGLE;
        if (d.isNull()) return;
        const QVector3D pivot = rotationPivot(e->position().toPoint());
        if (e->modifiers() & Qt::ShiftModifier) {
            Camera c = Camera::rotated(camera_, d, pivot);
            c.viewport = camera_.viewport;
            camera_ = c;
        } else {
            camera_.panPixels(d, &pivot);
        }
        dirty_ = true;
        update();
        emit cameraChanged();
        return;
    }
    const double steps = (invertWheel_ ? -1 : 1) * e->angleDelta().y() / 120.0;
    camera_.zoomAt(e->position(), std::pow(ZOOM_STEP_FACTOR, steps));
    dirty_ = true;
    update();
    emit cameraChanged();
}

void Viewport::keyPressEvent(QKeyEvent* e) {
    if (tool_ && tool_->keyPress(e)) return;
    const bool shift = e->modifiers() & Qt::ShiftModifier;
    const bool ctrl = e->modifiers() & Qt::ControlModifier;
    const bool alt = e->modifiers() & Qt::AltModifier;
    const QVector3D pivot = camera_.center;
    const double deg = shift ? 90 : KEY_ROTATE_DEG;
    bool handled = true;
    const int pk = physicalKey(e);
    if (pk == Qt::Key_Left || pk == Qt::Key_Right || pk == Qt::Key_Up || pk == Qt::Key_Down || pk == Qt::Key_Z) stopAnimation();
    switch (pk) {
        case Qt::Key_Left:
            if (ctrl) camera_.panPixels(QPointF(-camera_.viewport.width() * KEY_PAN_FRACTION, 0));
            else if (alt) camera_.rotateScreen(0, 0, -KEY_ROTATE_DEG, pivot);
            else camera_.rotateScreen(-deg, 0, 0, pivot);
            break;
        case Qt::Key_Right:
            if (ctrl) camera_.panPixels(QPointF(camera_.viewport.width() * KEY_PAN_FRACTION, 0));
            else if (alt) camera_.rotateScreen(0, 0, KEY_ROTATE_DEG, pivot);
            else camera_.rotateScreen(deg, 0, 0, pivot);
            break;
        case Qt::Key_Up:
            if (ctrl) camera_.panPixels(QPointF(0, -camera_.viewport.height() * KEY_PAN_FRACTION));
            else camera_.rotateScreen(0, -deg, 0, pivot);
            break;
        case Qt::Key_Down:
            if (ctrl) camera_.panPixels(QPointF(0, camera_.viewport.height() * KEY_PAN_FRACTION));
            else camera_.rotateScreen(0, deg, 0, pivot);
            break;
        case Qt::Key_Z: {
            const QPointF c(camera_.viewport.width() / 2.0, camera_.viewport.height() / 2.0);
            camera_.zoomAt(c, shift ? ZOOM_STEP_FACTOR : 1 / ZOOM_STEP_FACTOR);
            break;
        }
        case Qt::Key_F: fitAll(true); return;
        case Qt::Key_Space:
            if (e->modifiers() == Qt::NoModifier && !e->isAutoRepeat()) {
                emit viewMenuRequested(QCursor::pos());
                return;
            }
            handled = false;
            break;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if ((e->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier && !e->isAutoRepeat() && gesture_ == Gesture::None) {
                emit repeatRequested();
                return;
            }
            handled = false;
            break;
        default: handled = false;
    }
    if (!handled) {
        QOpenGLWidget::keyPressEvent(e);
        return;
    }
    dirty_ = true;
    update();
    emit cameraChanged();
}

void Viewport::enterEvent(QEnterEvent* e) {
    if (!inputFieldFocused()) setFocus(Qt::MouseFocusReason);
    QOpenGLWidget::enterEvent(e);
}

bool Viewport::event(QEvent* e) {
    if (e->type() == QEvent::NativeGesture) {
        auto* g = static_cast<QNativeGestureEvent*>(e);
        const QPoint at = mapFromGlobal(g->globalPosition()).toPoint();
        if (g->gestureType() == Qt::ZoomNativeGesture) {
            stopAnimation();
            camera_.zoomAt(QPointF(at), std::exp(TRACKPAD_PINCH_GAIN * g->value()));
        } else if (g->gestureType() == Qt::RotateNativeGesture) {
            stopAnimation();
            camera_.rotateScreen(0, 0, -g->value(), rotationPivot(at));
        } else {
            return QOpenGLWidget::event(e);
        }
        dirty_ = true;
        update();
        emit cameraChanged();
        e->accept();
        return true;
    }
    if (e->type() == QEvent::ToolTip && tool_) {
        auto* he = static_cast<QHelpEvent*>(e);
        const QString t = tool_->toolTipAt(he->pos());
        if (t.isEmpty()) QToolTip::hideText();
        else QToolTip::showText(he->globalPos(), t, this);
        return true;
    }
    return QOpenGLWidget::event(e);
}

void Viewport::leaveEvent(QEvent* e) {
    if (tool_) tool_->leave();
    setHover({});
    QOpenGLWidget::leaveEvent(e);
}

}
