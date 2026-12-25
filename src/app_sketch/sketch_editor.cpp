// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_sketch/sketch_editor.h"
#include "api_sketch/sketch.h"
#include "api_variables/variables.h"
#include "api_annotations/annotations.h"
#include "api_geometry/geometry.h"
#include "api_drawing/presentation.h"
#include "api/core.h"
#include "app_widgets/command_menu.h"

#include "api_sketch/constraint_signature.h"
#include "api_sketch/sketch_ops.h"
#include "app_sketch/sketch_picker.h"

#include "app_sketch/snap.h"
#include "base_geom/geom2.h"
#include "base_ids/ids.h"
#include "sketch/curves.h"

#include <QCursor>
#include <QPixmap>

#include "app_widgets/captions.h"
#include "app_widgets/icons.h"
#include "app_widgets/expr_input.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"

#include "app_widgets/keys.h"
#include "pmi/pmi.h"
#include "doc/model.h"
#include "font/font.h"
#include <QSignalBlocker>

#include <QKeyEvent>
#include <QActionGroup>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QFontMetricsF>
#include <QPainterPath>
#include <QRegularExpression>

#include <algorithm>
#include <tuple>
#include <cmath>
#include <set>

namespace construe::app {

using Json = construe::Json;

namespace {

std::string tid(int n) { return "t" + std::to_string(n); }

constexpr int PROJECTION_TEMP_ID_BASE = 900;
constexpr int CIRCLE3_RIM_TEMP_ID_BASE = 800;
constexpr int SPLINE_MENU_MAX_DEGREE = 5;

Json pointItem(const std::string& id, const Point2& p) { return Json{{"id", id}, {"type", "point"}, {"x", p.x()}, {"y", p.y()}}; }

Json constraintItem(const std::string& type, std::vector<std::string> refs) {
    Json r = Json::array();
    for (auto& x : refs) r.push_back(x);
    return Json{{"type", type}, {"refs", r}};
}

bool isCurve(const sketch::Entity* e) {
    return e && (e->type == sketch::EntityType::Circle || e->type == sketch::EntityType::Arc);
}

bool isDrawingTool(SketchEditor::Tool t) { return sketchToolTraits(t).draws; }

}

QString SketchEditor::errorSource(const Error& e) const {
    if (feature_.empty()) return {};
    const auto d = api::core(session_).document().document;
    if (!d) return {};
    const auto f = d->active().find(feature_);
    if (!f) return {};
    const QString sketch = QString::fromStdString(f->name());
    const auto* sk = f->sketchData();
    std::string id;
    if (const auto* p = e.stringParam("id")) id = *p;
    else if (auto it = e.params.find("ids"); it != e.params.end())
        if (const auto* l = std::get_if<std::vector<std::string>>(&it->second); l && !l->empty()) id = l->front();
    if (sk && !id.empty() && (sk->findEntity(id) || sk->findConstraint(id))) return sketch + " · " + app::objectName(d.get(), id);
    return sketch;
}

SketchEditor::SketchEditor(api::Session& session, View& view, QObject* parent)
    : QObject(parent), session_(session), view_(view), drawEdit_(session, view), inlineEdit_(session, view) {
    drawEdit_.onAccept = [this] { return applyDrawInput(); };
    drawEdit_.onEscape = [this] {
        if (tool_ == Tool::Offset) setTool(Tool::Select);
    };
    drawEdit_.edit().onHint(this, [this](const QString& t) { emit hint(t); });
    connect(&inlineEdit_, &InlineDimensionEdit::applied, this, &SketchEditor::refresh);
    connect(&inlineEdit_, &InlineDimensionEdit::hint, this, &SketchEditor::hint);
    connect(&inlineEdit_, &InlineDimensionEdit::commandFailed, this, &SketchEditor::commandFailed);
    textBox_ = app_widgets::createTextBox(session_, &view_);
    textBox_->onAccepted(this, [this](const TextBoxValues& v) { textAccepted(v); });
    patternBox_ = app_widgets::createPatternBox(&view_);
    patternBox_->onChanged(this, [this] { view_.update(); });
    patternBox_->onAccepted(this, [this] { patternAccepted(); });
    patternBox_->onCancelled(this, [this] { patternClosed(); });
    patternBox_->onLinePickRequested(this, [this](bool on) {
        emit hint(on ? txt("ui.sketch.clickALinePatternDirection") : "");
        view_.setFocus();
    });
    patternBox_->onUnlinkRequested(this, [this] {
        const std::string g = patternEditing_;
        patternClosed();
        auto& s = session_;
        api::core(s).beginGroup("undo.group.sketchUnlink");
        auto r = api_sketch::of(s).sketchGroupUnlink(g);
        api::core(s).endGroup();
        if (!r) emit commandFailed(r.error());
        refresh();
    });
    primitiveBox_ = app_widgets::createPrimitiveBox(&view_);
    primitiveBox_->onAccepted(this, [this] { primitiveAccepted(); });
    primitiveBox_->onCancelled(this, [this] { primitiveClosed(); });
    primitiveBox_->onUnlinkRequested(this, [this] {
        const std::string g = primitiveEditing_;
        primitiveClosed();
        auto& s = session_;
        api::core(s).beginGroup("undo.group.sketchUnlink");
        auto r = api_sketch::of(s).sketchGroupUnlink(g);
        api::core(s).endGroup();
        if (!r) emit commandFailed(r.error());
        refresh();
    });
    toleranceBox_ = app_widgets::createToleranceBox(&view_);
    toleranceBox_->onAccepted(this, [this](const Json& t) { toleranceAccepted(t); });
    toleranceBox_->onRemoved(this, [this] { toleranceRemoved(); });
    dimPreviewTimer_ = new QTimer(this);
    dimPreviewTimer_->setSingleShot(true);
    dimPreviewTimer_->setInterval(DIM_PREVIEW_DELAY_MS);
    connect(dimPreviewTimer_, &QTimer::timeout, this, [this] {
        dimPreview_ = computeDimensionPreview(dimPreviewAt_);
        view_.update();
    });
}

void SketchEditor::open(const std::string& featureId) {
    feature_ = featureId;
    resetToolState();
    selection_.clear();
    tool_ = Tool::Select;
    drawConstruction_ = false;
    refresh();
}

void SketchEditor::close() {
    stopWiggle();
    if (underlayPick_) {
        auto c = std::move(underlayPick_->cancelled);
        underlayPick_.reset();
        if (c) c();
    }
    finishInlineEdit(false);
    toleranceBox_->widget()->hide();
    textBox_->widget()->hide();
    patternBox_->widget()->hide();
    patternEditing_.clear();
    primitiveBox_->widget()->hide();
    primitiveEditing_.clear();
    feature_.clear();
    state_.reset();
    resetToolState();
    selection_.clear();
    emit statusChanged();
}

void SketchEditor::refresh() {
    preview_.reset();
    tabPick_.reset();
    if (feature_.empty()) return;
    auto st = api_sketch::of(session_).sketchState(feature_);
    if (st) state_ = *st;
    else state_.reset();
    if (const auto* d = data()) {
        OrderedSelection keep;
        for (const auto& id : selection_)
            if (d->findEntity(id) || d->findConstraint(id)) keep.insert(id);
        selection_ = keep;
    }
    view_.update();
    emit statusChanged();
}

SketchGeometry SketchEditor::geo() const {
    const api::SketchState* base = state_ ? &*state_ : nullptr;
    const api::SketchState* active = dragState_ ? &*dragState_ : base;
    return SketchGeometry(displayData(), base, active, view_.camera());
}

SketchAnnotations SketchEditor::annotations() const {
    std::optional<std::pair<std::string, Point2>> over;
    if (!labelDrag_.empty()) over = std::pair{labelDrag_, labelDragAt_};
    SketchAnnotations a(geo(), session_, [this](const std::string& id) { return selection_.count(id); }, hover_, showConstraints_, over);
    if (!glyphDrag_.empty()) a.setGlyphDrag(glyphDrag_, glyphDragAt_);
    return a;
}

QPointF SketchEditor::toScreen(const Point2& local) const { return geo().toScreen(local); }

std::optional<Point2> SketchEditor::toLocal(const QPointF& s) const { return geo().toLocal(s); }

Snap SketchEditor::snapAt(const QPointF& s, bool suppress, const std::set<std::string>& exclude) const {
    return snapAtWith(s, suppress, exclude, dismissedHints_.keys());
}

Snap SketchEditor::hoverSnapAt(const QPointF& s, bool suppress, const std::set<std::string>& dismissed) const {
    Snap sn = snapAtWith(s, suppress, {}, dismissed);
    if (tool_ == Tool::Arc3 && clicks_.size() == 2)
        if (const auto raw = toLocal(s)) sn = arcThroughPointSnap(sn, *raw);
    return sn;
}

Snap SketchEditor::snapAtWith(const QPointF& s, bool suppress, const std::set<std::string>& exclude,
                              const std::set<std::string>& dismissed) const {
    const Snap sn = app::snapAt(geo(), view_.bodies(), s, suppress, exclude, bodyTargets(), view_.selectionFilter(), dismissed);
    return gridOn_ && !suppress ? gridSnap(sn, gridStep()) : sn;
}

double SketchEditor::gridStep() const {
    return api::core(session_).document().document->sketchGridStep().value_or(doc::SKETCH_GRID_DEFAULT_MM);
}

void SketchEditor::setGridOn(bool on) {
    gridOn_ = on;
    view_.update();
    emit statusChanged();
}

const std::vector<DrawBody>* SketchEditor::bodyTargets() const {
    if (!state_ || feature_.empty()) return nullptr;
    auto t = api_sketch::of(session_).sketchBodyTargets(feature_);
    if (!t || !*t || (*t)->empty()) return nullptr;
    if (targetsKey_ != t->get()) {
        targetsKey_ = t->get();
        targetsHold_ = *t;
        targetsBodies_ = bodyTargetsBodies(**t, state_->frame);
    }
    return &targetsBodies_;
}

std::optional<std::pair<std::string, bool>> SketchEditor::bodyTargetAt(const QPointF& s) const {
    const auto* bodies = bodyTargets();
    if (!bodies) return std::nullopt;
    const DrawBody* b = &bodies->at(1);
    const Plane& pl = state_->frame;
    auto screen = [&](const float* p) { return toScreen(pl.toLocal(Point3(p[0], p[1], p[2]))); };
    for (const auto& v : b->mesh.vertices) {
        const QPointF q = screen(v.position.data());
        if (std::hypot(q.x() - s.x(), q.y() - s.y()) <= PICK_POINT_PX) return std::pair{v.name, true};
    }
    std::optional<std::pair<std::string, bool>> best;
    double bd = PICK_CURVE_PX;
    for (const auto& e : b->mesh.edges) {
        if (e.polylines.empty() || e.polylines[0].size() != 6) continue;
        const double dd = segDist(s, screen(e.polylines[0].data()), screen(e.polylines[0].data() + 3));
        if (dd <= bd) bd = dd, best = std::pair{e.name, false};
    }
    return best;
}

Hit SketchEditor::hitAt(const QPointF& s) const { return app::hitAt(geo(), annotations(), s); }

std::string SketchEditor::trimCurveAt(const QPointF& screen) const { return geo().trimCurveAt(screen); }

std::optional<QRectF> SketchEditor::labelRect(const std::string& id) const { return annotations().labelRect(id); }

std::optional<DimPrims> SketchEditor::dimensionPrims(const std::string& id) const {
    const auto* d = data();
    const auto* c = d ? d->findConstraint(id) : nullptr;
    if (!c || !sketch::isDimensionType(c->type)) return std::nullopt;
    const auto a = annotations();
    return a.dimensionPrims(*c, a.labelPos(*c));
}

api::FullyDefineLayout SketchEditor::dimensionLabelLayout() const {
    const double pxPerMm = std::hypot(toScreen(Point2(1, 0)).x() - toScreen(Point2::Zero()).x(),
                                      toScreen(Point2(1, 0)).y() - toScreen(Point2::Zero()).y());
    if (!(pxPerMm > 0)) return {};
    QFont f;
    f.setPixelSize(DIM_TEXT_PX);
    const QFontMetricsF fm(f);
    double digit = 0;
    for (char ch = '0'; ch <= '9'; ++ch) digit = std::max(digit, fm.horizontalAdvance(QChar(ch)));
    return {(fm.height() + 2) / pxPerMm, digit / pxPerMm};
}

std::optional<QRectF> SketchEditor::glyphRect(const std::string& constraintId) const { return annotations().glyphRect(constraintId); }

std::optional<QPointF> SketchEditor::screenPosOfEntity(const std::string& id) const {
    const auto g = geo();
    return app::screenPosOfEntity(g, annotations(), id);
}

void SketchEditor::openInlineEdit(const std::string& cid) {
    const auto* d = sketch::isWeakId(cid) ? displayData() : data();
    const auto* c = d ? d->findConstraint(cid) : nullptr;
    if (!c) return;
    const auto a = annotations();
    const auto r = a.labelRect(cid).value_or(QRectF(a.labelPos(*c), QSizeF(10, 10)));
    if (sketch::isWeakId(cid)) {
        const double v = a.dimValue(*c).value_or(0);
        const bool ang = sketch::isAngleDimension(c->type);
        std::optional<std::array<double, 2>> at;
        if (const auto lp = api::sketchops::dimensionLabelPoint(dataWithProjections(), state_->result.state, *c)) at = std::array<double, 2>{lp->x(), lp->y()};
        inlineEdit_.open(cid, ang ? angleText(v) : lengthText(v), ang, r, at);
        return;
    }
    inlineEdit_.open(cid, c->value.value_or(""), sketch::isAngleDimension(c->type), r);
}

bool SketchEditor::isWeak(const std::string& id) const {
    if (!state_ || !sketch::isWeakId(id)) return false;
    return std::any_of(state_->weak.begin(), state_->weak.end(), [&](const sketch::Constraint& c) { return c.id == id; });
}

void SketchEditor::strengthenWeak(const std::string& weakId) {
    if (!isWeak(weakId)) return;
    const auto* c = displayData()->findConstraint(weakId);
    if (c && sketch::isDimensionType(c->type)) {
        openInlineEdit(weakId);
        return;
    }
    auto& s = session_;
    if (auto r = api_sketch::of(s).sketchStrengthen(weakId); !r) emit commandFailed(r.error());
    refresh();
}

const sketch::SketchData* SketchEditor::displayData() const {
    const auto* d = data();
    if (!d || !state_ || state_->weak.empty() || buildingDisplay_) return d;
    if (display_ && displayKey_ == d && displayRev_ == state_->revision) return display_.get();
    buildingDisplay_ = true;
    auto dd = std::make_shared<sketch::SketchData>(*d);
    api::sketchops::addWeakBaseEntities(*dd, *state_);
    std::vector<sketch::Constraint> dims;
    std::vector<size_t> at;
    for (const auto& w : state_->weak) {
        sketch::Constraint c = w;
        if (sketch::isDimensionType(c.type)) {
            const auto it = state_->result.reference.find(c.id);
            const double v = it != state_->result.reference.end() ? it->second : 0.0;
            c.value = sketch::isAngleDimension(c.type) ? angleText(v) : lengthText(v);
            c.driving = true;
            dims.push_back(c);
            at.push_back(dd->constraints.size());
        }
        dd->constraints.push_back(c);
    }
    sketch::SketchData base = dataWithProjections();
    api::sketchops::addWeakBaseEntities(base, *state_);
    api::FullyDefineLayout layout = dimensionLabelLayout();
    layout.maxRows = WEAK_LAYOUT_ROWS;
    const auto labels = api::sketchops::layoutDimensionLabels(base, state_->result.state, dims, layout);
    for (size_t k = 0; k < at.size() && k < labels.size(); ++k) {
        auto& c = dd->constraints[at[k]];
        c.labelOffset = api::sketchops::labelOffsetFor(base, state_->result.state, c, labels[k]);
        c.driving = false;
    }
    buildingDisplay_ = false;
    display_ = dd;
    displayKey_ = d;
    displayRev_ = state_->revision;
    return display_.get();
}

const sketch::SketchData* SketchEditor::data() const {
    if (feature_.empty()) return nullptr;
    auto info = api::core(session_).document();
    static thread_local std::shared_ptr<const doc::Document> holder;
    holder = info.document;
    const auto f = holder->active().find(feature_);
    return f ? f->sketchData() : nullptr;
}

std::string SketchEditor::axisAt(const QPointF& s) const {
    const auto p = toLocal(s);
    if (!p) return {};
    std::string best;
    double bestD = PICK_CURVE_PX;
    for (const auto& [name, q] : {std::pair<std::string, Point2>{"sketch:x", Point2(p->x(), 0)}, {"sketch:y", Point2(0, p->y())}}) {
        const QPointF qs = toScreen(q);
        const double d = std::hypot(qs.x() - s.x(), qs.y() - s.y());
        if (d <= bestD) bestD = d, best = name;
    }
    return best;
}

sketch::SketchData SketchEditor::dataWithProjections() const {
    sketch::SketchData sd = data() ? *data() : sketch::SketchData{};
    if (state_) sd.projections = state_->projections;
    return sd;
}

void SketchEditor::clickProject(const QPointF& s) {
    const std::string id = toolTargetId(toolTargetAt(s));
    if (id.rfind("src", 0) != 0) return;
    std::vector<std::string> sources = {id.substr(5)};
    if (id.rfind("srcf:", 0) == 0) {
        auto edges = api_sketch::of(session_).sketchFaceEdges(feature_, id.substr(5));
        if (!edges) {
            emit hint(txt("ui.sketch.projectFaceNotPlanar"));
            return;
        }
        sources = *edges;
    }
    std::set<std::string> have;
    if (const auto* d = data())
        for (const auto& e : d->entities)
            if (e.type == sketch::EntityType::Projected) have.insert(e.source);
    Json items = Json::array();
    for (const auto& src : sources)
        if (have.insert(src).second)
            items.push_back(Json{{"id", "t" + std::to_string(items.size() + 1)}, {"type", "projected"}, {"source", src}, {"construction", true}});
    if (items.empty()) {
        emit hint(text("ui.status.alreadyProjected"));
        return;
    }
    auto r = api_sketch::of(session_).sketchAdd(items);
    if (!r) emit commandFailed(r.error());
}

namespace {

Snap withoutCenter(Snap s) {
    if (s.kind == Snap::Kind::Center) s.kind = Snap::Kind::None;
    return s;
}

}

void SketchEditor::snapConstraint(Json& items, const std::string& tempId, const Snap& snap) const {
    appendSnapConstraints(items, tempId, snap, [this](Json& it, const std::string& source) { return projectionFor(it, source); });
}

std::string SketchEditor::projectionFor(Json& items, const std::string& source) const {
    if (const auto* d = data())
        for (const auto& e : d->entities)
            if (e.type == sketch::EntityType::Projected && e.source == source) return e.id;
    int count = 0;
    for (const auto& it : items)
        if (it.value("type", "") == "projected") {
            if (it.value("source", "") == source) return it["id"].get<std::string>();
            ++count;
        }
    const std::string id = tid(PROJECTION_TEMP_ID_BASE + count);
    items.push_back(Json{{"id", id}, {"type", "projected"}, {"source", source}, {"construction", true}});
    return id;
}

void SketchEditor::clearDragSnaps() {
    dragPoints_.clear();
    dragExclude_.clear();
    dragSnap_ = {};
    dragSnapPoint_.clear();
    dragEqual_.reset();
}

void SketchEditor::beginDragSnaps(const std::string& entity, const Point2& grab) {
    clearDragSnaps();
    dragGrab_ = grab;
    const auto* d = data();
    if (!d || !state_) return;
    const auto plan = api::sketchops::dragTargets(*d, state_->result.state, entity, grab);
    if (!plan || plan->radius) return;
    for (const auto& [id, start] : plan->points) dragPoints_.push_back({id, start});
    dragGrab_ = plan->grab;
    std::vector<std::string> ids;
    for (const auto& p : dragPoints_) ids.push_back(p.id);
    dragExclude_ = dragSnapExclude(*d, ids);
}

Point2 SketchEditor::dragSnapTarget(const Point2& cursor, bool suppress) {
    dragSnap_ = {};
    dragSnapPoint_.clear();
    if (suppress || dragPoints_.empty()) return cursor;
    const DragSnap ds = dragSnapAt(geo(), dragPoints_, dragGrab_, cursor, [&](const QPointF& at) { return snapAt(at, false, dragExclude_); });
    dragSnap_ = ds.snap;
    dragSnapPoint_ = ds.point;
    return ds.target;
}

Json SketchEditor::dragSnapItems() const {
    Json items = Json::array();
    const Snap& sn = dragSnap_;
    if (!dragSnapPoint_.empty() && (sn.kind != Snap::Kind::None || sn.alignX || sn.alignY || !sn.extLine.empty())) {
        const QPointF a = toScreen(pointPos(dragSnapPoint_)), b = toScreen(sn.at);
        if (std::hypot(a.x() - b.x(), a.y() - b.y()) <= 0.5) snapConstraint(items, dragSnapPoint_, sn);
    }
    if (dragEqual_ && !ctrlHeld_)
        if (const auto* e = data() ? data()->findEntity(dragEqual_->curve) : nullptr) {
            const double v = e->type == sketch::EntityType::Line ? (pointPos(e->p2) - pointPos(e->p1)).norm()
                                                                  : (pointPos(e->start) - pointPos(e->center)).norm();
            if (std::abs(v - dragEqual_->value) <= 0.5 * snapTolMm() / SNAP_POINT_PX)
                items.push_back(constraintItem("equal", {dragEqual_->curve, dragEqual_->sample})), items.back()["auto"] = true;
        }
    const auto* d = data();
    auto sorted = [](std::vector<std::string> v) {
        std::sort(v.begin(), v.end());
        return v;
    };
    Json out = Json::array();
    for (const auto& it : items) {
        bool dup = false;
        if (d && it.contains("refs")) {
            const auto refs = sorted(it["refs"].get<std::vector<std::string>>());
            for (const auto& c : d->constraints) dup = dup || (c.type == it.value("type", "") && sorted(c.refs) == refs);
        }
        if (!dup) out.push_back(it);
    }
    for (const auto& it : out)
        if (it.contains("refs")) return out;
    return Json::array();
}

void SketchEditor::endDrag() {
    Json items = dragSnapItems();
    dragging_ = false;
    pressed_ = false;
    auto& s = session_;
    if (items.empty()) {
        api_sketch::of(s).sketchDragEnd(true);
    } else {
        int next = 1;
        for (const auto& it : items)
            if (it.contains("id")) next = std::max(next, std::stoi(it["id"].get<std::string>().substr(1)) + 1);
        for (auto& it : items)
            if (!it.contains("id")) it["id"] = tid(next++);
        api::core(s).beginGroup("undo.sketchDragEnd");
        if (api_sketch::of(s).sketchDragEnd(true).ok()) {
            const auto before = api_sketch::of(s).sketchState(feature_);
            auto r = api_sketch::of(s).sketchAdd(items);
            if (!r) {
                emit commandFailed(r.error());
            } else {
                std::vector<std::string> added, drop;
                for (const auto& [t, id] : *r) added.push_back(id);
                const auto after = api_sketch::of(s).sketchState(feature_);
                const bool closes = before && after && before->result.dof && after->result.dof &&
                                    *after->result.dof < *before->result.dof;
                if (!after || !after->result.conflicts.empty() || !closes) {
                    drop = added;
                } else {
                    for (const auto& id : added)
                        if (std::find(after->result.redundant.begin(), after->result.redundant.end(), id) != after->result.redundant.end())
                            drop.push_back(id);
                }
                if (!drop.empty()) api_sketch::of(s).sketchDelete(drop);
            }
        }
        api::core(s).endGroup();
    }
    dragState_.reset();
    clearDragSnaps();
    refresh();
}

std::optional<Point2> SketchEditor::midpointMarker() const {
    const Snap* sn = nullptr;
    if (dragging_) {
        if (!dragSnapPoint_.empty()) sn = &dragSnap_;
    } else if (cursorValid_ && isDrawingTool(tool_)) {
        sn = &hoverSnap_;
    }
    if (!sn || sn->kind != Snap::Kind::Curve || !sn->source.empty() || sn->target.empty()) return std::nullopt;
    return curveMidpoint(geo(), sn->target);
}

double SketchEditor::snapTolMm() const {
    if (const auto at = toLocal(cursor_)) {
        const QPointF a = toScreen(*at), b = toScreen(*at + Point2(1, 0)), c = toScreen(*at + Point2(0, 1));
        const double pxPerMm = std::max(std::hypot(b.x() - a.x(), b.y() - a.y()), std::hypot(c.x() - a.x(), c.y() - a.y()));
        if (pxPerMm > 0) return SNAP_POINT_PX / pxPerMm;
    }
    return 0;
}

std::optional<DragEqual> SketchEditor::dragEqualOf(const Point2& target, bool raw) const {
    const auto* d = data();
    if (!d || !state_ || dragPoints_.empty()) return std::nullopt;
    std::vector<std::string> pts;
    for (const auto& p : dragPoints_) pts.push_back(p.id);
    const Point2 shift = dragPoints_.front().start - dragGrab_;
    auto m = dragEqualAt(*d, state_->result.state, pts, target + shift, snapTolMm(), SNAP_ANGLE_DEG * PI / 180,
                         [&](const std::string& id) { return !raw && hintDismissed("equal:" + id); });
    if (m) m->target -= shift;
    return m;
}

std::optional<api::sketchops::EqualMatch> SketchEditor::equalSnap(bool radius, double value, bool raw, double tolScale, std::optional<Point2> dir) const {
    const auto* d = data();
    if (!d || !state_) return std::nullopt;
    const double absTol = snapTolMm();
    auto m = api::sketchops::equalTarget(*d, state_->result.state, radius, value, absTol * std::max(1.0, tolScale), {}, dir,
                                         SNAP_ANGLE_DEG * PI / 180);
    if (m && !raw && hintDismissed("equal:" + m->id)) return std::nullopt;
    return m;
}

std::vector<std::string> SketchEditor::arc3Tangents(const Point2& a, const Point2& b, const Point2& m, bool raw) const {
    const auto c = api::sketchops::circumcenter(a, b, m);
    if (!c || clickSnaps_.size() < 2) return {};
    return arcEndTangents(*c, a, clickSnaps_[0], b, clickSnaps_[1], raw);
}

std::vector<std::string> SketchEditor::arcEndTangents(const Point2& c, const Point2& a, const Snap& sa, const Point2& b,
                                                      const Snap& sb, bool raw) const {
    std::vector<std::string> out;
    const auto* d = data();
    if (!d || !state_) return out;
    for (int i = 0; i < 2; ++i) {
        const Snap& sn = i == 0 ? sa : sb;
        if (sn.kind != Snap::Kind::Point || sn.target.empty() || sn.target == "origin" || !sn.source.empty()) continue;
        const Point2 r = (i == 0 ? a : b) - c;
        const std::string t = api::sketchops::tangentAtJoin(*d, state_->result.state, sn.target, Point2(-r.y(), r.x()), SNAP_TANGENT_DEG * PI / 180);
        if (!t.empty() && (raw || !hintDismissed("tangent:" + t)) && std::find(out.begin(), out.end(), t) == out.end()) out.push_back(t);
    }
    return out;
}

std::string SketchEditor::arcEnteredAt(const std::string& point, const Point2& dir, bool raw) const {
    const auto* d = data();
    if (!d || point.empty() || point == "origin") return {};
    for (const auto& e : d->entities)
        if (e.type == sketch::EntityType::Arc && (e.start == point || e.end == point)) {
            const Point2 t = snap::arcContinuation(pointPos(e.center), pointPos(point), e.start == point);
            if (snap::alongTangent(dir, -t, SNAP_TANGENT_DEG * PI / 180) && (raw || !hintDismissed("tangent:" + e.id))) return e.id;
        }
    return {};
}

QString SketchEditor::equalHint(bool raw) const {
    if (dragging_) {
        if (ctrlHeld_) return {};
        const auto de = raw ? dragEqualOf(dragEqualFrom_, true) : dragEqual_;
        return de ? QString::fromStdString(de->sample) : QString();
    }
    if (!sketchToolTraits(tool_).equalSnap || !cursorValid_ || ctrlHeld_ || clicks_.empty() || hoverSnap_.kind != Snap::Kind::None)
        return {};
    const auto at = toLocal(cursor_);
    if (!at) return {};
    std::optional<api::sketchops::EqualMatch> m;
    if ((tool_ == Tool::Circle || tool_ == Tool::ArcCenter) && clicks_.size() == 1) m = equalSnap(true, (*at - clicks_[0]).norm(), raw);
    else if (tool_ == Tool::Line) {
        const Point2 a = clicks_.back(), b = freeEndDirection(a, hoverSnap_, raw).end;
        if ((b - a).norm() > 0) m = equalSnap(false, (b - a).norm(), raw, 1, b - a);
    }
    else if ((tool_ == Tool::Arc3 || tool_ == Tool::Circle3) && clicks_.size() == 2)
        if (const auto c = api::sketchops::circumcenter(clicks_[0], clicks_[1], *at))
            m = equalSnap(true, (clicks_[0] - *c).norm(), raw, snap::arc3RadiusSensitivity(clicks_[0], clicks_[1], *at));
    return m ? QString::fromStdString(m->id) : QString();
}

QString SketchEditor::arcTangentHint(bool raw) const {
    if (!cursorValid_ || ctrlHeld_) return {};
    const auto at = toLocal(cursor_);
    if (!at) return {};
    std::vector<std::string> t;
    if (tool_ == Tool::Arc3 && clicks_.size() == 2) {
        t = arc3Tangents(clicks_[0], clicks_[1], hoverSnap_.kind != Snap::Kind::None ? hoverSnap_.at : *at, raw);
    } else if (tool_ == Tool::ArcCenter && clicks_.size() == 2 && clickSnaps_.size() == 2) {
        const Point2 c = clicks_[0], start = clicks_[1];
        const double r = (start - c).norm(), ae = geom2::angleOf(c, *at);
        Point2 end = c + r * Point2(std::cos(ae), std::sin(ae));
        Snap sEnd;
        if (hoverSnap_.kind != Snap::Kind::None && hoverSnap_.kind != Snap::Kind::Center) {
            const QPointF on = toScreen(end), hs = toScreen(hoverSnap_.at);
            if (std::hypot(on.x() - hs.x(), on.y() - hs.y()) <= SNAP_POINT_PX) end = hoverSnap_.at, sEnd = hoverSnap_;
        }
        if (r > 0) t = arcEndTangents(c, start, clickSnaps_[1], end, sEnd, raw);
    } else if (tool_ == Tool::TangentArc) {
        t = tangentArcHintsAtCursor(raw).endTangents;
    }
    return t.empty() ? QString() : QString::fromStdString(t.front());
}

std::string SketchEditor::directionHintKey(bool raw) const {
    if (tool_ != Tool::Line || clicks_.empty() || !cursorValid_ || ctrlHeld_) return {};
    const auto at = toLocal(cursor_);
    if (!at) return {};
    const Point2 b = hoverSnap_.kind != Snap::Kind::None ? hoverSnap_.at : *at;
    const DirectionSnap d = hoverSnap_.kind == Snap::Kind::None ? freeEndDirection(clicks_.back(), hoverSnap_, raw)
                                                               : directionSnap(clicks_.back(), b, raw);
    if (hoverSnap_.kind != Snap::Kind::None && d.type != "horizontal" && d.type != "vertical") {
        if (hoverSnap_.kind == Snap::Kind::Point && hoverSnap_.source.empty())
            if (const std::string arc = arcEnteredAt(hoverSnap_.target, b - clicks_.back(), raw); !arc.empty()) return "tangent:" + arc;
        return {};
    }
    return d.type.empty() ? snap::directionHintKey(d.alsoTangent.empty() ? "" : "tangent", d.alsoTangent) : snap::directionHintKey(d.type, d.other);
}

QString SketchEditor::directionHint() const {
    const std::string k = directionHintKey(false);
    if (k.rfind("tangent:", 0) == 0) return "tangent";
    if (k.rfind("dir:", 0) == 0) return QString::fromStdString(k.substr(4, k.find(':', 4) - 4));
    return {};
}

std::vector<std::string> SketchEditor::shownHintKeys(bool raw) const {
    std::vector<std::string> out;
    if (isDrawingTool(tool_) && cursorValid_ && !ctrlHeld_) {
        std::vector<Snap> chain;
        if (!raw) {
            chain.push_back(hoverSnap_);
        } else {
            std::set<std::string> skip;
            for (int guard = 0; guard < 32; ++guard) {
                chain.push_back(hoverSnapAt(cursor_, false, skip));
                bool more = false;
                for (const auto& k : snapHintKeys(chain.back()))
                    if (dismissedHints_.contains(k) && skip.insert(k).second) more = true;
                if (!more) break;
            }
        }
        for (const Snap& sn : chain)
            for (const auto& k : snapHintKeys(sn)) out.push_back(k);
    }
    if (const QString c = arcCenterHint(raw); !c.isEmpty()) out.push_back("coincident:" + c.toStdString());
    out.push_back(directionHintKey(raw));
    if (const QString t = arcTangentHint(raw); !t.isEmpty()) out.push_back("tangent:" + t.toStdString());
    if (const QString e = equalHint(raw); !e.isEmpty()) out.push_back("equal:" + e.toStdString());
    return snap::orderHintKeys(out);
}

QString SketchEditor::hintName(const std::string& key) const {
    std::string kind = key.substr(0, key.find(':'));
    if (kind == "dir") kind = key.substr(4, key.find(':', 4) - 4);
    return text("ui.sketch.snapName." + kind);
}

bool SketchEditor::dismissShownHints() {
    const auto shown = shownHintKeys(false);
    if (shown.empty() || !dismissedHints_.dismiss({shown.front()})) return false;
    if (isDrawingTool(tool_)) hoverSnap_ = hoverSnapAt(cursor_, ctrlHeld_, dismissedHints_.keys());
    if (dragging_) {
        dragEqual_ = dragEqualOf(dragEqualFrom_, false);
        const bool sticks = dragEqual_ && (dragSnapPoint_.empty() || dragSnap_.kind == Snap::Kind::None);
        if (auto r = api_sketch::of(session_).sketchDragUpdate(sticks ? dragEqual_->target : dragEqualFrom_)) dragState_ = *r;
    }
    emit hint(text("ui.sketch.hintDismissed", {{"what", hintName(shown.front())}}));
    updateClickPreview();
    view_.update();
    return true;
}

SketchEditor::DirectionSnap SketchEditor::freeEndDirection(const Point2& a, const Snap& sn, bool raw) const {
    DirectionSnap ds = directionSnap(a, sn.at, raw);
    const bool fixedByHints = sn.alignX || sn.alignY || !sn.extLine.empty();
    if (fixedByHints && (ds.end - sn.at).norm() > 1e-9) ds = DirectionSnap{}, ds.end = sn.at;
    return ds;
}

SketchEditor::DirectionSnap SketchEditor::directionSnap(const Point2& a, const Point2& b, bool raw) const {
    const auto* d = data();
    std::optional<Point2> woken, tangent;
    std::string arcId;
    if (const auto* w = wokenLine_.empty() ? nullptr : d->findEntity(wokenLine_); w && w->type == sketch::EntityType::Line)
        woken = pointPos(w->p2) - pointPos(w->p1);
    if (const auto* arc = chainEndCurve_.empty() ? nullptr : d->findEntity(chainEndCurve_);
        arc && arc->type == sketch::EntityType::Arc && (arc->start == chainEndPoint_ || arc->end == chainEndPoint_)) {
        tangent = snap::arcContinuation(pointPos(arc->center), pointPos(chainEndPoint_), arc->start == chainEndPoint_);
        arcId = arc->id;
    } else if (chainEndPoint_.empty() && clicks_.size() == 1 && !clickSnaps_.empty() && clickSnaps_.back().kind == Snap::Kind::Point) {
        const std::string& from = clickSnaps_.back().target;
        for (const auto& e : d->entities)
            if (e.type == sketch::EntityType::Arc && !from.empty() && (e.start == from || e.end == from)) {
                tangent = snap::arcContinuation(pointPos(e.center), pointPos(from), e.start == from);
                arcId = e.id;
                break;
            }
    }
    const auto r = snap::snapDirection(a, b, SNAP_ANGLE_DEG * PI / 180, woken, tangent);
    DirectionSnap ds;
    ds.end = r.end;
    switch (r.kind) {
        case snap::Direction::Horizontal: ds.type = "horizontal"; break;
        case snap::Direction::Vertical: ds.type = "vertical"; break;
        case snap::Direction::Parallel: ds.type = "parallel", ds.other = wokenLine_; break;
        case snap::Direction::Perpendicular: ds.type = "perpendicular", ds.other = wokenLine_; break;
        case snap::Direction::Tangent: ds.type = "tangent", ds.other = arcId; break;
        case snap::Direction::None: break;
    }
    if ((ds.type == "horizontal" || ds.type == "vertical" || ds.type.empty()) && tangent && tangent->squaredNorm() > 0) {
        const Point2 dir = ds.type == "horizontal" ? Point2(1, 0) : ds.type == "vertical" ? Point2(0, 1) : Point2(b - a);
        if (snap::alongTangent(dir, *tangent, SNAP_TANGENT_DEG * PI / 180) || (!ds.type.empty() && snap::alongTangent(-dir, *tangent, SNAP_TANGENT_DEG * PI / 180)))
            ds.alsoTangent = arcId;
    }
    if (!raw) {
        if (hintDismissed(snap::directionHintKey(ds.type, ds.other))) ds.type.clear(), ds.other.clear(), ds.end = b;
        if (!ds.alsoTangent.empty() && hintDismissed("tangent:" + ds.alsoTangent)) ds.alsoTangent.clear();
    }
    return ds;
}

std::string SketchEditor::lengthText(double mm) const {
    const auto u = api_variables::of(session_).units();
    return plainNumber(mm / expr::lengthFactor(u.length)).toStdString();
}

std::string SketchEditor::angleText(double rad) const {
    const auto u = api_variables::of(session_).units();
    return plainNumber(rad / expr::angleFactor(u.angle)).toStdString();
}

bool SketchEditor::hoveredReference(const std::string& id) const {
    if (hover_.kind != Hit::Kind::Label) return false;
    const auto* d = data();
    const auto* c = d ? d->findConstraint(hover_.id) : nullptr;
    return c && std::find(c->refs.begin(), c->refs.end(), id) != c->refs.end();
}

void SketchEditor::setPanelHover(const std::string& constraintId) {
    const Hit h = constraintId.empty() ? Hit{} : Hit{Hit::Kind::Label, constraintId};
    if (constraintId.empty() && hover_.kind != Hit::Kind::Label) return;
    if (h == hover_) return;
    hover_ = h;
    view_.update();
}

const char* SketchEditor::entityColorToken(const std::string& id) const {
    if (selection_.count(id)) return COLOR_SELECTED.name;
    if ((hover_.id == id && hover_.kind != Hit::Kind::None) || hoveredReference(id)) return COLOR_HOVER.name;
    if (!state_) return COLOR_SK_UNDER.name;
    auto it = state_->result.entityState.find(id);
    if (it == state_->result.entityState.end()) return COLOR_SK_UNDER.name;
    switch (it->second) {
        case sketch::EntityState::Fixed: return COLOR_SK_FULL.name;
        case sketch::EntityState::Conflict: return COLOR_SK_CONFLICT.name;
        default: return COLOR_SK_UNDER.name;
    }
}

QColor SketchEditor::entityColor(const std::string& id) const {
    const std::string t = entityColorToken(id);
    for (const ColorToken* c : {&COLOR_SELECTED, &COLOR_HOVER, &COLOR_SK_FULL, &COLOR_SK_CONFLICT, &COLOR_SK_UNDER})
        if (t == c->name) return c->color;
    return COLOR_SK_UNDER.color;
}

QString SketchEditor::dofText() const {
    if (!state_) return {};
    const auto& r = state_->result;
    switch (r.status) {
        case sketch::SketchStatus::UnderConstrained: {
            const int n = int(state_->weak.size());
            const int rest = std::max(0, r.dof.value_or(0) - state_->weakDof);
            if (n == 0) return rest == 0 ? QString(txt("ui.sketch.fullyDefined")) : QString(txt("ui.sketch.underDefinedDofN")).arg(rest);
            const QString word = n % 10 == 1 && n % 100 != 11 ? txt("ui.sketch.weak") : txt("ui.sketch.weak2");
            return QString("%1 · DOF: %2 + %3 %4").arg(rest == 0 ? txt("ui.sketch.defined") : txt("ui.sketch.underDefined")).arg(rest).arg(n).arg(word);
        }
        case sketch::SketchStatus::FullyConstrained: return txt("ui.sketch.fullyDefined");
        case sketch::SketchStatus::OverConstrainedRedundant: return QString(txt("ui.sketch.redundantConstraintsN")).arg(r.redundant.size());
        case sketch::SketchStatus::Conflict: return txt("ui.sketch.constraintConflict");
        case sketch::SketchStatus::NotConverged: return txt("ui.sketch.notSolved");
        case sketch::SketchStatus::Error: return txt("ui.sketch.sketchError");
    }
    return {};
}

QColor SketchEditor::dofColor() const {
    if (!state_) return COLOR_SK_UNDER.color;
    switch (state_->result.status) {
        case sketch::SketchStatus::UnderConstrained:
            return state_->result.dof.value_or(0) <= state_->weakDof ? COLOR_SK_FULL.color : COLOR_SK_UNDER.color;
        case sketch::SketchStatus::FullyConstrained: return COLOR_SK_FULL.color;
        case sketch::SketchStatus::OverConstrainedRedundant: return COLOR_WARNING.color;
        default: return COLOR_SK_CONFLICT.color;
    }
}

std::map<std::string, double> SketchEditor::curveSizes(const sketch::SolvedState* st) const {
    std::map<std::string, double> out;
    const auto* d = data();
    if (!d || !state_) return out;
    const sketch::SolvedState& s = st ? *st : state_->result.state;
    auto P = [&](const std::string& id) {
        if (!st) return pointPos(id);
        const auto it = s.points.find(id);
        return it != s.points.end() ? it->second : pointPos(id);
    };
    for (const auto& e : d->entities) {
        if (e.type == sketch::EntityType::Line) out[e.id] = (P(e.p2) - P(e.p1)).norm();
        if (e.type == sketch::EntityType::Arc) out[e.id] = (P(e.start) - P(e.center)).norm();
        if (e.type == sketch::EntityType::Circle)
            if (const auto it = s.radii.find(e.id); it != s.radii.end()) out[e.id] = it->second;
    }
    return out;
}

int SketchEditor::weakestHint(const Json& items) const {
    auto equalOfRadii = [&](const Json& it) {
        if (!it.contains("refs") || it["refs"].empty()) return false;
        const std::string r = it["refs"][0].get<std::string>();
        for (const auto& x : items)
            if (x.value("id", "") == r) return x.value("type", "") == "arc" || x.value("type", "") == "circle";
        const auto* e = data() ? data()->findEntity(r) : nullptr;
        return e && (e->type == sketch::EntityType::Arc || e->type == sketch::EntityType::Circle);
    };
    auto rank = [&](const Json& it) {
        const std::string t = it.value("type", "");
        if (t == "equal") return equalOfRadii(it) ? 1 : -1;
        if ((t == "horizontal" || t == "vertical") && it.contains("refs") && it["refs"].size() == 2) return 0;
        if (t == "horizontal" || t == "vertical" || t == "parallel" || t == "perpendicular" || t == "tangent") return 2;
        if (t == "coincident" || t == "pointOnObject") return 4;
        return 3;
    };
    int weakest = -1;
    for (int i = 0; i < int(items.size()); ++i)
        if (items[i].value("auto", false) && rank(items[i]) < 4 && (weakest < 0 || rank(items[i]) <= rank(items[weakest])))
            weakest = i;
    return weakest;
}

SketchEditor::ResolvedItems SketchEditor::resolveHints(const Json& itemsIn) const {
    ResolvedItems out;
    out.items = itemsIn;
    if (!state_) return out;
    const auto before = curveSizes();
    using St = sketch::SketchStatus;
    for (int guard = 0; guard < 32; ++guard) {
        auto r = api_sketch::of(session_).sketchAddPreview(out.items);
        if (!r || r->result.status == St::NotConverged || r->result.status == St::Error) return out;
        bool bad = false;
        const auto after = curveSizes(&r->result.state);
        for (const auto& [id, size] : before)
            if (const auto it = after.find(id); size > 0 && it != after.end() && it->second < AUTO_COLLAPSE_RATIO * size) bad = true;
        if (!bad) {
            out.state = std::move(*r);
            return out;
        }
        const int w = weakestHint(out.items);
        if (w < 0) return out;
        out.dropped.push_back(out.items[size_t(w)]);
        out.items.erase(out.items.begin() + w);
    }
    return out;
}

bool SketchEditor::commitItems(const Json& itemsIn, const std::string& groupKey, std::map<std::string, std::string>* ids) {
    const auto sizesBefore = curveSizes();
    Json items = itemsIn;
    markNewConstruction(items, centerline_ || drawConstruction_, drawConstruction_);
    int next = 1;
    for (const auto& it : items)
        if (it.contains("id")) next = std::max(next, std::stoi(it["id"].get<std::string>().substr(1)) + 1);
    std::vector<std::string> autoTemp;
    for (auto& it : items)
        if (!it.contains("id")) {
            it["id"] = tid(next++);
            autoTemp.push_back(it["id"]);
        }
    if (capturing_) {
        captured_ = items;
        return false;
    }
    auto& s = session_;
    api::core(s).beginGroup(groupKey);
    auto r = api_sketch::of(s).sketchAdd(items);
    const bool ok = r.ok();
    if (!ok) {
        emit commandFailed(r.error());
    } else {
        if (ids) *ids = *r;
        lastDrawn_.clear();
        for (const auto& [t, id] : *r)
            if (!id.empty() && id[0] == 'e') lastDrawn_.insert(id);
        std::vector<std::string> autoIds;
        for (const auto& t : autoTemp)
            if (auto it = r->find(t); it != r->end()) autoIds.push_back(it->second);
        const auto names = autoConstraintNames();
        QStringList removed;
        for (int guard = 0; guard < 64 && !autoIds.empty(); ++guard) {
            const auto victim = api_sketch::of(s).sketchYieldAuto(autoIds);
            if (!victim || victim->empty()) break;
            if (std::find(autoIds.begin(), autoIds.end(), *victim) == autoIds.end())
                if (auto it = names.find(*victim); it != names.end()) removed << it->second;
            std::erase(autoIds, *victim);
        }
        if (!removed.isEmpty()) emit hint(text("ui.sketch.autoYielded", {{"what", removed.join("; ")}}));
    }
    api::core(s).endGroup();
    refresh();
    if (ok) {
        bool collapsed = false;
        const auto after = curveSizes();
        for (const auto& [id, size] : sizesBefore)
            if (const auto it = after.find(id); size > 0 && it != after.end() && it->second < AUTO_COLLAPSE_RATIO * size) collapsed = true;
        if (collapsed) {
            const int weakest = weakestHint(itemsIn);
            if (weakest >= 0 && api::core(s).undo()) {
                Json fewer = itemsIn;
                fewer.erase(fewer.begin() + weakest);
                refresh();
                return commitItems(fewer, groupKey, ids);
            }
        }
    }
    return ok;
}

std::map<std::string, QString> SketchEditor::autoConstraintNames() const {
    std::map<std::string, QString> out;
    const auto doc = api::core(session_).document().document;
    if (const auto* d = data())
        for (const auto& c : d->constraints)
            if (c.automatic) {
                QString n = app::objectName(doc.get(), c.id);
                if ((c.type == "horizontal" || c.type == "vertical") && c.refs.size() == 2)
                    if (const auto* l = d->findEntity(c.refs[1]); l && l->type != sketch::EntityType::Point)
                        n += " — " + text("ui.sketch.alignMidpoint");
                out[c.id] = n;
            }
    return out;
}

std::vector<Json> SketchEditor::yieldAutoConstraints(const std::vector<std::string>& added) {
    std::vector<Json> removed;
    auto& s = session_;
    const auto names = autoConstraintNames();
    QStringList what;
    for (int guard = 0; guard < 64; ++guard) {
        Json before;
        if (const auto* d = data())
            for (const auto& c : d->constraints) before[c.id] = Json{{"type", c.type}, {"refs", c.refs}, {"auto", true}};
        const auto victim = api_sketch::of(s).sketchYieldAuto(added);
        if (!victim || victim->empty()) break;
        if (before.contains(*victim)) removed.push_back(before[*victim]);
        if (auto it = names.find(*victim); it != names.end()) what << it->second;
    }
    refresh();
    if (!what.isEmpty()) emit hint(text("ui.sketch.autoYielded", {{"what", what.join("; ")}}));
    return removed;
}

void SketchEditor::addPointWithSnap(Json& items, const std::string& tempId, const Point2& p, const Snap& snap) {
    items.push_back(pointItem(tempId, p));
    snapConstraint(items, tempId, snap);
}

void SketchEditor::clickPoint(const QPointF& s, bool suppress) {
    const Snap sn = snapAt(s, suppress);
    if (sn.kind == Snap::Kind::Point && sn.source.empty() && sn.target != "origin") {
        const auto* d = data();
        const auto* e = d ? d->findEntity(sn.target) : nullptr;
        if (e && e->type == sketch::EntityType::Point) {
            emit hint(txt("ui.sketch.pointExists"));
            return;
        }
    }
    Json items = Json::array();
    addPointWithSnap(items, "t1", sn.at, sn);
    commitItems(items, "undo.group.point");
}

void SketchEditor::clickText(const QPointF& s, bool suppress) {
    textSnap_ = snapAt(s, suppress);
    textEditing_.clear();
    textBox_->open(s.toPoint(), {"", api_drawing::Presentation::defaultFont(), 5, 0});
}

namespace {
Json stylesJson(const std::vector<font::StyleSpan>& styles) {
    if (styles.empty()) return nullptr;
    Json out = Json::array();
    for (const auto& sp : styles) {
        Json o{{"from", sp.from}, {"to", sp.to}};
        if (sp.bold) o["bold"] = true;
        if (sp.italic) o["italic"] = true;
        if (sp.underline) o["underline"] = true;
        out.push_back(o);
    }
    return out;
}
}

void SketchEditor::textAccepted(const TextBoxValues& v) {
    if (!textEditing_.empty()) {
        Json up = Json::array({{{"id", textEditing_}, {"text", v.text}, {"font", v.font}, {"height", v.heightMm}, {"angle", v.angleRad},
                                {"styles", stylesJson(v.styles)},
                                {"align", v.align.empty() ? Json() : Json(v.align)},
                                {"kerning", v.kerning ? Json(true) : Json()},
                                {"styleFiles", v.styleFiles ? Json(true) : Json()},
                                {"exactCurves", v.exactCurves ? Json(true) : Json()}}});
        if (v.fallbackFonts > 0) up[0]["fallbackFonts"] = v.fallbackFonts;
        if (auto r = api_sketch::of(session_).sketchUpdate(up); !r) emit commandFailed(r.error());
        textEditing_.clear();
        refresh();
        view_.setFocus();
        return;
    }
    Json items = Json::array();
    if (textSnap_.kind == Snap::Kind::Point && textSnap_.source.empty()) {
        items.push_back(pointItem("t1", textSnap_.at));
        items.push_back(constraintItem("coincident", {"t1", textSnap_.target}));
    } else {
        addPointWithSnap(items, "t1", textSnap_.at, textSnap_);
    }
    Json t = {{"id", "t2"}, {"type", "text"}, {"anchor", "t1"}, {"text", v.text}, {"font", v.font}, {"height", v.heightMm}};
    if (v.angleRad != 0) t["angle"] = v.angleRad;
    if (!v.styles.empty()) t["styles"] = stylesJson(v.styles);
    if (!v.align.empty()) t["align"] = v.align;
    if (v.kerning) t["kerning"] = true;
    if (v.styleFiles) t["styleFiles"] = true;
    if (v.exactCurves) t["exactCurves"] = true;
    if (v.fallbackFonts > 0) t["fallbackFonts"] = v.fallbackFonts;
    items.push_back(t);
    commitItems(items, "undo.group.text");
    view_.setFocus();
}

void SketchEditor::clickLine(const QPointF& s, bool suppress) {
    Snap sn = snapAt(s, suppress);
    if (clicks_.empty()) {
        clicks_.push_back(sn.at);
        clickSnaps_.push_back(sn);
        return;
    }
    const Point2 a = clicks_.back();
    Point2 b = sn.at;
    if ((toScreen(b) - toScreen(a)).manhattanLength() < MIN_ELEMENT_PX) {
        emit hint(text("ui.status.tooSmall"));
        return;
    }
    Json items = Json::array();
    items.push_back(pointItem("t1", a));
    if (!chainEndPoint_.empty()) items.push_back(constraintItem("coincident", {"t1", chainEndPoint_}));
    else snapConstraint(items, "t1", clickSnaps_.back());
    DirectionSnap ds;
    if (sn.kind == Snap::Kind::Curve && !sn.target.empty() && !suppress) {
        const DirectionSnap d0 = directionSnap(a, b);
        if (d0.type == "horizontal" || d0.type == "vertical") {
            const int axis = d0.type == "vertical" ? 0 : 1;
            if (auto q = curveAxisPoint(geo(), sn.target, axis, a[axis], b)) {
                const QPointF qs = toScreen(*q), cs = s;
                if (std::hypot(qs.x() - cs.x(), qs.y() - cs.y()) <= SNAP_CURVE_PX) {
                    ds = d0;
                    b = *q;
                    sn.at = b;
                    sn.alignX.reset(), sn.alignY.reset();
                    sn.alignXId.clear(), sn.alignYId.clear(), sn.alignXSource.clear(), sn.alignYSource.clear();
                }
            }
        }
    }
    if (sn.kind == Snap::Kind::None && !suppress) {
        ds = freeEndDirection(a, sn);
        b = ds.end;
    }
    if (ds.type.empty() && sn.kind != Snap::Kind::None && !suppress) {
        const DirectionSnap d0 = directionSnap(a, b);
        if (d0.type == "horizontal" || d0.type == "vertical") ds.type = d0.type, ds.alsoTangent = d0.alsoTangent;
        else if (d0.type == "tangent") ds.alsoTangent = d0.other;
        else if (d0.type.empty()) ds.alsoTangent = d0.alsoTangent;
    }
    const auto eqLen = sn.kind != Snap::Kind::None || suppress || (b - a).norm() <= 0 ? std::nullopt : equalSnap(false, (b - a).norm(), false, 1, b - a);
    if (eqLen) b = a + (b - a) * (eqLen->value / (b - a).norm());
    items.push_back(pointItem("t2", b));
    items.push_back(Json{{"id", "t3"}, {"type", "line"}, {"p1", "t1"}, {"p2", "t2"}});
    if (eqLen) items.push_back(constraintItem("equal", {"t3", eqLen->id})), items.back()["auto"] = true;
    if (ds.type == "horizontal" || ds.type == "vertical") items.push_back(constraintItem(ds.type, {"t3"})), items.back()["auto"] = true;
    else if (!ds.type.empty()) items.push_back(constraintItem(ds.type, {"t3", ds.other})), items.back()["auto"] = true;
    if (!ds.alsoTangent.empty()) items.push_back(constraintItem("tangent", {"t3", ds.alsoTangent})), items.back()["auto"] = true;
    if (!suppress && sn.kind == Snap::Kind::Point && sn.source.empty())
        if (const std::string arc = arcEnteredAt(sn.target, b - a); !arc.empty() && arc != ds.alsoTangent && arc != ds.other)
            items.push_back(constraintItem("tangent", {"t3", arc})), items.back()["auto"] = true;
    snapConstraint(items, "t2", sn);
    std::map<std::string, std::string> ids;
    if (!commitItems(items, "undo.group.line", &ids)) return;
    const bool closed = sn.kind == Snap::Kind::Point && !chainStartPoint_.empty() && sn.target == chainStartPoint_;
    if (chainStartPoint_.empty()) chainStartPoint_ = ids["t1"];
    chainEndPoint_ = ids["t2"];
    chainEndCurve_ = ids["t3"];
    wokenLine_ = ids["t3"];
    clicks_ = {b};
    clickSnaps_ = {Snap{}};
    if (closed) resetToolState();
}

void SketchEditor::clickRectangle(const QPointF& s, bool suppress) {
    const Snap sn = snapAt(s, suppress);
    if (clicks_.empty()) {
        clicks_.push_back(sn.at);
        clickSnaps_.push_back(sn);
        return;
    }
    const Point2 a = clicks_[0], c = sn.at;
    const QPointF d = toScreen(c) - toScreen(a);
    if (std::abs(d.x()) < MIN_ELEMENT_PX || std::abs(d.y()) < MIN_ELEMENT_PX) {
        emit hint(text("ui.status.tooSmall"));
        return;
    }
    auto b = api::sketchops::rectangle(a, c);
    snapConstraint(b.items, b.roles["corner0"], clickSnaps_[0]);
    snapConstraint(b.items, b.roles["corner2"], sn);
    Json& items = b.items;
    commitItems(items, "undo.group.rectangle");
    resetToolState();
}

void SketchEditor::clickCircle(const QPointF& s, bool suppress) {
    const Snap sn = snapAt(s, suppress);
    if (clicks_.empty()) {
        clicks_.push_back(sn.at);
        clickSnaps_.push_back(sn);
        return;
    }
    const Point2 c = clicks_[0];
    double r = (sn.at - c).norm();
    if ((toScreen(sn.at) - toScreen(c)).manhattanLength() < MIN_ELEMENT_PX || r <= 0) {
        emit hint(text("ui.status.tooSmall"));
        return;
    }
    const auto eq = sn.kind == Snap::Kind::Point || suppress ? std::nullopt : equalSnap(true, r);
    if (eq) r = eq->value;
    Json items = Json::array();
    addPointWithSnap(items, "t1", c, withoutCenter(clickSnaps_[0]));
    items.push_back(Json{{"id", "t2"}, {"type", "circle"}, {"center", "t1"}, {"r", r}});
    if (eq) items.push_back(constraintItem("equal", {"t2", eq->id})), items.back()["auto"] = true;
    if (sn.kind == Snap::Kind::Point) {
        const std::string through = sn.source.empty() ? sn.target : projectionFor(items, sn.source);
        items.push_back(constraintItem("pointOnObject", {through, "t2"}));
        items.back()["auto"] = true;
    }
    if (const Snap& cs = clickSnaps_[0]; cs.kind == Snap::Kind::Center) {
        const std::string target = cs.source.empty() ? cs.target : projectionFor(items, cs.source);
        items.push_back(constraintItem("concentric", {"t2", target}));
        items.back()["auto"] = true;
    }
    commitItems(items, "undo.group.circle");
    resetToolState();
}

namespace {

using geom2::angleOf;
using geom2::ccwSweep;

}

void SketchEditor::clickCenterRectangle(const QPointF& s, bool suppress) {
    const Snap sn = snapAt(s, suppress);
    if (clicks_.empty()) {
        clicks_.push_back(sn.at);
        clickSnaps_.push_back(sn);
        return;
    }
    const Point2 c = clicks_[0], k = sn.at;
    const QPointF d = toScreen(k) - toScreen(c);
    if (std::abs(d.x()) < MIN_ELEMENT_PX || std::abs(d.y()) < MIN_ELEMENT_PX) {
        emit hint(text("ui.status.tooSmall"));
        return;
    }
    auto b = api::sketchops::centerRectangle(c, k);
    snapConstraint(b.items, b.roles["center"], clickSnaps_[0]);
    snapConstraint(b.items, b.roles["corner2"], sn);
    Json& items = b.items;
    commitItems(items, "undo.group.rectangle");
    resetToolState();
}

void SketchEditor::setPolygonTool(bool inscribed) {
    polygonInscribed_ = inscribed;
    setTool(Tool::Polygon);
}

void SketchEditor::setPolygonSides(int n) {
    polygonSides_ = std::clamp(n, 3, 40);
    view_.update();
    emit statusChanged();
}

void SketchEditor::clickCircle3(const QPointF& s, bool suppress) {
    const Snap sn = snapAt(s, suppress);
    clicks_.push_back(sn.at);
    clickSnaps_.push_back(sn);
    if (clicks_.size() < 3) return;
    auto b = api::sketchops::circleThreePoints(clicks_[0], clicks_[1], clicks_[2]);
    if (!b) {
        emit hint(text("ui.status.tooSmall"));
        resetToolState();
        return;
    }
    if (!suppress)
        if (const auto center = api::sketchops::circumcenter(clicks_[0], clicks_[1], clicks_[2]))
            if (const auto eq = equalSnap(true, (clicks_[0] - *center).norm(), false,
                                          snap::arc3RadiusSensitivity(clicks_[0], clicks_[1], clicks_[2]))) {
                b->items.push_back(constraintItem("equal", {b->roles["circle"], eq->id})), b->items.back()["auto"] = true;
                const Point2 mid = (clicks_[0] + clicks_[1]) / 2, chord = clicks_[1] - clicks_[0];
                const double h2 = eq->value * eq->value - chord.squaredNorm() / 4;
                Point2 c2 = *center;
                if (h2 >= 0 && chord.norm() > 0) {
                    Point2 n(-chord.y(), chord.x());
                    n.normalize();
                    if (n.dot(*center - mid) < 0) n = -n;
                    c2 = mid + std::sqrt(h2) * n;
                }
                for (auto& it : b->items) {
                    if (it.value("id", "") == b->roles["center"]) it["x"] = c2.x(), it["y"] = c2.y();
                    if (it.value("id", "") == b->roles["circle"]) it["r"] = eq->value;
                }
            }
    int rim = 0;
    for (const Snap& k : clickSnaps_)
        if (k.kind == Snap::Kind::Point) {
            const std::string through = k.source.empty() ? k.target : projectionFor(b->items, k.source);
            b->items.push_back(constraintItem("pointOnObject", {through, b->roles["circle"]}));
            b->items.back()["auto"] = true;
        } else if (k.kind == Snap::Kind::Midpoint || k.kind == Snap::Kind::Intersection || k.kind == Snap::Kind::Center) {
            const std::string pid = tid(CIRCLE3_RIM_TEMP_ID_BASE + rim++);
            b->items.push_back(Json{{"id", pid}, {"type", "point"}, {"x", k.at.x()}, {"y", k.at.y()}});
            b->items.push_back(constraintItem("pointOnObject", {pid, b->roles["circle"]}));
            b->items.back()["auto"] = true;
            snapConstraint(b->items, pid, k);
        }
    Json& items = b->items;
    commitItems(items, "undo.group.circle");
    resetToolState();
}

void SketchEditor::clickEllipse(const QPointF& s, bool suppress) {
    const Snap sn = snapAt(s, suppress);
    if (clicks_.size() == 1 && (toScreen(sn.at) - toScreen(clicks_[0])).manhattanLength() < MIN_ELEMENT_PX) {
        emit hint(text("ui.status.tooSmall"));
        return;
    }
    if (clicks_.size() < 2) {
        clicks_.push_back(sn.at);
        clickSnaps_.push_back(sn);
        return;
    }
    const Point2 c = clicks_[0], a = clicks_[1];
    const Point2 u = (a - c).normalized();
    const Point2 foot = c + u * (sn.at - c).dot(u);
    if ((toScreen(sn.at) - toScreen(foot)).manhattanLength() < MIN_ELEMENT_PX) {
        emit hint(text("ui.status.tooSmall"));
        return;
    }
    auto b = api::sketchops::ellipse(c, a, sn.at);
    if (!b) return;
    snapConstraint(b->items, b->roles["center"], withoutCenter(clickSnaps_[0]));
    if (const Snap& cs = clickSnaps_[0]; cs.kind == Snap::Kind::Center) {
        const std::string target = cs.source.empty() ? cs.target : projectionFor(b->items, cs.source);
        b->items.push_back(constraintItem("concentric", {b->roles["ellipse"], target}));
        b->items.back()["auto"] = true;
    }
    if (sn.kind == Snap::Kind::Point) {
        const std::string through = sn.source.empty() ? sn.target : projectionFor(b->items, sn.source);
        b->items.push_back(constraintItem("pointOnObject", {through, b->roles["ellipse"]}));
        b->items.back()["auto"] = true;
    }
    Json& items = b->items;
    commitItems(items, "undo.group.ellipse");
    resetToolState();
}

void SketchEditor::clickEllipseArc(const QPointF& s, bool suppress) {
    const Snap sn = snapAt(s, suppress);
    if (clicks_.size() == 1 && (toScreen(sn.at) - toScreen(clicks_[0])).manhattanLength() < MIN_ELEMENT_PX) {
        emit hint(text("ui.status.tooSmall"));
        return;
    }
    if (clicks_.size() == 2) {
        const Point2 u = (clicks_[1] - clicks_[0]).normalized();
        const Point2 foot = clicks_[0] + u * (sn.at - clicks_[0]).dot(u);
        if ((toScreen(sn.at) - toScreen(foot)).manhattanLength() < MIN_ELEMENT_PX) {
            emit hint(text("ui.status.tooSmall"));
            return;
        }
    }
    if (clicks_.size() == 3 && (toScreen(sn.at) - toScreen(clicks_[0])).manhattanLength() < MIN_ELEMENT_PX) {
        emit hint(text("ui.status.tooSmall"));
        return;
    }
    if (clicks_.size() < 4) {
        clicks_.push_back(sn.at);
        clickSnaps_.push_back(sn);
        view_.update();
        return;
    }
    auto b = api::sketchops::ellipseArc(clicks_[0], clicks_[1], clicks_[2], clicks_[3], sn.at);
    if (!b) {
        emit hint(text("ui.status.tooSmall"));
        return;
    }
    snapConstraint(b->items, b->roles["center"], withoutCenter(clickSnaps_[0]));
    if (const Snap& cs = clickSnaps_[0]; cs.kind == Snap::Kind::Center) {
        const std::string target = cs.source.empty() ? cs.target : projectionFor(b->items, cs.source);
        b->items.push_back(constraintItem("concentric", {b->roles["ellipseArc"], target}));
        b->items.back()["auto"] = true;
    }
    for (const auto& [role, k] : {std::pair{"start", clickSnaps_[3]}, std::pair{"end", sn}})
        if (k.kind == Snap::Kind::Point) {
            const std::string at = k.source.empty() ? k.target : projectionFor(b->items, k.source);
            b->items.push_back(constraintItem("coincident", {b->roles[role], at}));
            b->items.back()["auto"] = true;
        }
    Json& items = b->items;
    commitItems(items, "undo.group.ellipseArc");
    resetToolState();
}

void SketchEditor::clickSpline(const QPointF& s, bool suppress) {
    const Snap sn = snapAt(s, suppress);
    auto closeTo = [&](const Point2& q) { return (toScreen(sn.at) - toScreen(q)).manhattanLength() < MIN_ELEMENT_PX; };
    if (!clicks_.empty() && closeTo(clicks_.back())) {
        finishSpline(false);
        return;
    }
    if (clicks_.size() >= 3 && closeTo(clicks_.front())) {
        finishSpline(true);
        return;
    }
    clicks_.push_back(sn.at);
    clickSnaps_.push_back(sn);
    view_.update();
}

void SketchEditor::finishSpline(bool closed) {
    if (clicks_.size() < 2) {
        emit hint(text("ui.status.tooSmall"));
        resetToolState();
        return;
    }
    const bool through = tool_ == Tool::SplineThrough;
    std::vector<Point2> pts = clicks_;
    std::vector<Snap> snaps = clickSnaps_;
    auto b = through ? (closed ? api::sketchops::splineThroughClosed(pts) : api::sketchops::splineThrough(pts))
                     : api::sketchops::splineByPoles(pts, closed);
    if (!b) {
        emit hint(text("ui.status.tooSmall"));
        resetToolState();
        return;
    }
    const std::string sp = b->roles["spline"];
    const size_t nPoles = b->items.size() - 1;
    if (!through) {
        for (size_t i = 0; i < snaps.size() && i < nPoles; ++i) snapConstraint(b->items, b->roles["pole" + std::to_string(i)], snaps[i]);
    } else if (closed) {
        for (size_t i = 0; i < snaps.size(); ++i)
            if (snaps[i].kind == Snap::Kind::Point) {
                const std::string on = snaps[i].source.empty() ? snaps[i].target : projectionFor(b->items, snaps[i].source);
                b->items.push_back(constraintItem("pointOnObject", {on, sp}));
                b->items.back()["auto"] = true;
            }
    } else {
        snapConstraint(b->items, b->roles["pole0"], snaps.front());
        const std::string last = b->roles["pole" + std::to_string(nPoles - 1)];
        snapConstraint(b->items, last, snaps.back());
        for (size_t i = 1; i + 1 < snaps.size(); ++i)
            if (snaps[i].kind == Snap::Kind::Point) {
                const std::string on = snaps[i].source.empty() ? snaps[i].target : projectionFor(b->items, snaps[i].source);
                b->items.push_back(constraintItem("pointOnObject", {on, sp}));
                b->items.back()["auto"] = true;
            }
    }
    Json& items = b->items;
    commitItems(items, "undo.group.spline");
    resetToolState();
}

void SketchEditor::clickArc3(const QPointF& s, bool suppress) {
    Snap sn = snapAt(s, suppress);
    if (clicks_.size() == 2)
        if (const auto raw = toLocal(s)) sn = arcThroughPointSnap(sn, *raw);
    clicks_.push_back(sn.at);
    clickSnaps_.push_back(sn);
    if (clicks_.size() < 3) return;
    const Point2 a = clicks_[0], bpt = clicks_[1];
    auto b = api::sketchops::arcThreePoints(a, bpt, clicks_[2]);
    if (!b || (toScreen(a) - toScreen(bpt)).manhattanLength() < MIN_ELEMENT_PX) {
        emit hint(text("ui.status.tooSmall"));
        resetToolState();
        return;
    }
    snapConstraint(b->items, b->roles["a"], clickSnaps_[0]);
    snapConstraint(b->items, b->roles["b"], clickSnaps_[1]);
    if (!suppress) {
        const auto center = api::sketchops::circumcenter(a, bpt, clicks_[2]);
        for (const auto& t : arc3Tangents(a, bpt, clicks_[2])) b->items.push_back(constraintItem("tangent", {t, b->roles["arc"]})), b->items.back()["auto"] = true;
        if (center)
            if (const auto eq = equalSnap(true, (a - *center).norm(), false, snap::arc3RadiusSensitivity(a, bpt, clicks_[2]))) {
                b->items.push_back(constraintItem("equal", {b->roles["arc"], eq->id})), b->items.back()["auto"] = true;
                const Point2 mid = (a + bpt) / 2, chord = bpt - a;
                const double h2 = eq->value * eq->value - chord.squaredNorm() / 4;
                if (h2 >= 0 && chord.norm() > 0) {
                    Point2 n(-chord.y(), chord.x());
                    n.normalize();
                    if (n.dot(*center - mid) < 0) n = -n;
                    const Point2 c2 = mid + std::sqrt(h2) * n;
                    for (auto& it : b->items)
                        if (it.value("id", "") == b->roles["center"]) it["x"] = c2.x(), it["y"] = c2.y();
                }
            }
    }
    if (const Snap& m = clickSnaps_[2]; m.kind == Snap::Kind::Point) {
        const std::string through = m.source.empty() ? m.target : projectionFor(b->items, m.source);
        b->items.push_back(constraintItem("pointOnObject", {through, b->roles["arc"]}));
        b->items.back()["auto"] = true;
    }
    Json& items = b->items;
    commitItems(items, "undo.group.arc");
    resetToolState();
}

void SketchEditor::clickArcCenter(const QPointF& s, bool suppress) {
    const Snap sn = snapAt(s, suppress);
    if (clicks_.size() < 2) {
        clicks_.push_back(sn.at);
        clickSnaps_.push_back(sn);
        arcSweep_ = 0;
        lastArcAngle_.reset();
        if (clicks_.size() == 2) lastArcAngle_ = angleOf(clicks_[0], clicks_[1]);
        return;
    }
    const Point2 c = clicks_[0];
    Point2 start = clicks_[1];
    double r = (start - c).norm();
    if ((toScreen(start) - toScreen(c)).manhattanLength() < MIN_ELEMENT_PX) {
        emit hint(text("ui.status.tooSmall"));
        resetToolState();
        return;
    }
    const bool typed = !drawSize_.empty();
    const auto eq = clickSnaps_[1].kind != Snap::Kind::None || suppress || typed ? std::nullopt : equalSnap(true, r);
    if (eq) start = c + (start - c) * (eq->value / r), r = eq->value;
    const double ae = angleOf(c, sn.at);
    Point2 end = c + r * Point2(std::cos(ae), std::sin(ae));
    Snap sEnd;
    if (sn.kind != Snap::Kind::None && sn.kind != Snap::Kind::Center) {
        const QPointF on = toScreen(end), at = toScreen(sn.at);
        if (std::hypot(on.x() - at.x(), on.y() - at.y()) <= SNAP_POINT_PX) end = sn.at, sEnd = sn;
    }
    if (lastArcAngle_) {
        double d = ae - *lastArcAngle_;
        while (d > PI) d -= 2 * PI;
        while (d < -PI) d += 2 * PI;
        arcSweep_ += d;
    }
    auto b = api::sketchops::arcCenterStartEnd(c, start, end, arcSweep_ >= 0);
    snapConstraint(b.items, b.roles["center"], clickSnaps_[0]);
    snapConstraint(b.items, b.roles["start"], clickSnaps_[1]);
    snapConstraint(b.items, b.roles["end"], sEnd);
    if (eq) b.items.push_back(constraintItem("equal", {b.roles["arc"], eq->id})), b.items.back()["auto"] = true;
    if (!suppress)
        for (const auto& t : arcEndTangents(c, start, clickSnaps_[1], end, sEnd))
            b.items.push_back(constraintItem("tangent", {t, b.roles["arc"]})), b.items.back()["auto"] = true;
    Json& items = b.items;
    const std::string typedRadius = drawSize_;
    auto& ss = session_;
    if (!typedRadius.empty() && !capturing_) api::core(ss).beginGroup("undo.group.arc");
    std::map<std::string, std::string> ids;
    const std::string arcTemp = b.roles["arc"];
    if (commitItems(items, "undo.group.arc", &ids) && !typedRadius.empty() && ids.count(arcTemp)) {
        auto r = api_sketch::of(ss).sketchAdd(Json::array({{{"type", "radius"}, {"refs", {ids[arcTemp]}}, {"value", typedRadius}, {"driving", true}}}));
        if (!r) emit commandFailed(r.error());
    }
    if (!typedRadius.empty() && !capturing_) api::core(ss).endGroup(), refresh();
    resetToolState();
}

SketchEditor::TangentArcHints SketchEditor::tangentArcHints(const std::string& fromPoint, const std::string& fromCurve,
                                                            const Point2& tangent, const Point2& end, const Snap& endSnap,
                                                            bool raw) const {
    TangentArcHints out;
    const auto* d = data();
    if (!d) return out;
    const Point2 p = fromPoint == chainEndPoint_ ? chainEndPos() : pointPos(fromPoint);
    auto b = api::sketchops::tangentArc(p, tangent, end, fromPoint, fromCurve);
    if (!b) return out;
    const Point2 c(b->items[0]["x"].get<double>(), b->items[0]["y"].get<double>());
    {
        const QPointF cs = toScreen(c);
        double best = SNAP_POINT_PX;
        auto consider = [&](const std::string& id, const Point2& q) {
            const QPointF qs = toScreen(q);
            const double dd = std::hypot(qs.x() - cs.x(), qs.y() - cs.y());
            if (dd <= best) best = dd, out.center = id;
        };
        consider("origin", Point2::Zero());
        for (const auto& e : d->entities)
            if (e.type == sketch::EntityType::Point) consider(e.id, pointPos(e.id));
        if (!raw && !out.center.empty() && hintDismissed("coincident:" + out.center)) out.center.clear();
    }
    if (endSnap.kind == Snap::Kind::Point && !endSnap.target.empty() && endSnap.target != "origin") {
        const Point2 rad = end - c;
        const Point2 arcDir = Point2(-rad.y(), rad.x()).normalized();
        for (const auto& e : d->entities) {
            if (e.id == fromCurve) continue;
            std::optional<Point2> dir;
            if (e.type == sketch::EntityType::Line && (e.p1 == endSnap.target || e.p2 == endSnap.target))
                dir = (pointPos(e.p2) - pointPos(e.p1)).normalized();
            if (e.type == sketch::EntityType::Arc && (e.start == endSnap.target || e.end == endSnap.target)) {
                const Point2 r2 = end - pointPos(e.center);
                dir = Point2(-r2.y(), r2.x()).normalized();
            }
            if (!dir || rad.squaredNorm() <= 0) continue;
            if (std::abs(arcDir.x() * dir->y() - arcDir.y() * dir->x()) <= std::sin(SNAP_TANGENT_DEG * PI / 180) &&
                (raw || !hintDismissed("tangent:" + e.id)))
                out.endTangents.push_back(e.id);
        }
    }
    return out;
}

SketchEditor::TangentArcHints SketchEditor::tangentArcHintsAtCursor(bool raw) const {
    if (tool_ != Tool::TangentArc || chainEndPoint_.empty() || !cursorValid_ || ctrlHeld_) return {};
    const auto tg = chainTangent();
    const auto at = toLocal(cursor_);
    if (!tg || !at) return {};
    const Point2 end = hoverSnap_.kind != Snap::Kind::None ? hoverSnap_.at : *at;
    return tangentArcHints(chainEndPoint_, chainEndCurve_, *tg, end, hoverSnap_, raw);
}

QString SketchEditor::arcCenterHint(bool raw) const { return QString::fromStdString(tangentArcHintsAtCursor(raw).center); }

bool SketchEditor::createTangentArc(const std::string& fromPoint, const std::string& fromCurve, const Point2& tangent,
                                    Point2 end, const Snap& endSnap, std::string* newEnd, bool suppress) {
    const Point2 p = fromPoint == chainEndPoint_ ? chainEndPos() : pointPos(fromPoint);
    Json items = Json::array();
    std::string from = fromPoint;
    if (fromPoint == CHAIN_FROM_VERTEX) from = projectionFor(items, chainEndSource_);
    auto b = api::sketchops::tangentArc(p, tangent, end, from, fromCurve);
    if (!b || (toScreen(end) - toScreen(p)).manhattanLength() < MIN_ELEMENT_PX) {
        emit hint(text("ui.status.tooSmall"));
        return false;
    }
    const std::string centerId = b->items[0]["id"].get<std::string>();
    for (auto& it : b->items) items.push_back(std::move(it));
    const std::string atEnd = b->roles["end"];
    snapConstraint(items, atEnd, endSnap);
    if (!suppress) {
        const TangentArcHints h = tangentArcHints(fromPoint, fromCurve, tangent, end, endSnap, false);
        if (!h.center.empty()) {
            items.push_back(constraintItem("coincident", {centerId, h.center}));
            items.back()["auto"] = true;
        }
        for (const auto& t : h.endTangents) {
            items.push_back(constraintItem("tangent", {t, b->roles["arc"]}));
            items.back()["auto"] = true;
        }
    }
    std::map<std::string, std::string> ids;
    if (!commitItems(items, "undo.group.arc", &ids)) return false;
    if (newEnd) *newEnd = ids[atEnd];
    chainEndCurve_ = ids[b->roles["arc"]];
    wokenLine_.clear();
    return true;
}

void SketchEditor::clickTangentArc(const QPointF& s, bool suppress) {
    const auto* d = data();
    if (chainEndPoint_.empty()) {
        (void)d;
        if (!startTangentArcAt(snapAt(s, false))) emit hint(txt("ui.sketch.tangentArcPickEnd"));
        return;
    }
    const auto tg = chainTangent();
    if (!tg) {
        resetToolState();
        return;
    }
    const Point2 tangent = *tg;
    const Snap sn = snapAt(s, suppress, {chainEndPoint_});
    std::string newEnd;
    const std::string fromCurve = chainEndCurve_;
    if (!createTangentArc(chainEndPoint_, fromCurve, tangent, sn.at, sn, &newEnd, suppress)) return;
    const bool closed = sn.kind == Snap::Kind::Point && !chainStartPoint_.empty() && sn.target == chainStartPoint_;
    if (returnToLine_ && closed) {
        tool_ = Tool::Line;
        returnToLine_ = false;
        resetToolState();
        emit statusChanged();
        return;
    }
    if (returnToLine_) {
        tool_ = Tool::Line;
        returnToLine_ = false;
        chainEndPoint_ = newEnd;
        clicks_ = {pointPos(newEnd)};
        clickSnaps_ = {Snap{}};
        emit statusChanged();
        return;
    }
    resetToolState();
}

std::optional<Point2> SketchEditor::chainTangent() const {
    const auto* d = data();
    const auto* e = d && !chainEndCurve_.empty() ? d->findEntity(chainEndCurve_) : nullptr;
    if (!e || chainEndPoint_.empty()) return std::nullopt;
    if (e->type == sketch::EntityType::Projected) {
        const sketch::SketchData wp = dataWithProjections();
        const auto g = api::sketchops::elementGeometry(wp, e->id);
        if (!g) return std::nullopt;
        const Point2 at = chainEndPos();
        const bool first = (g->a - at).norm() <= (g->b - at).norm();
        if (g->kind == sketch::ElementGeometry::Kind::Line) return Point2(first ? g->a - g->b : g->b - g->a);
        if (g->kind != sketch::ElementGeometry::Kind::Arc) return std::nullopt;
        const Point2 q = (first ? g->a : g->b) - g->c, ccwDir(-q.y(), q.x());
        return first ? Point2(-ccwDir) : ccwDir;
    }
    const sketch::SolvedState* st = state_ ? &state_->result.state : nullptr;
    const auto t = api::sketchops::tangentAtEnd(*d, *e, chainEndPoint_, st);
    if (!t) return std::nullopt;
    const auto ends = api::sketchops::curveEnds(*e);
    return !ends.empty() && ends.front() == chainEndPoint_ ? Point2(-*t) : *t;
}

Point2 SketchEditor::chainEndPos() const {
    const auto* d = data();
    const auto* e = d && !chainEndPoint_.empty() ? d->findEntity(chainEndPoint_) : nullptr;
    return e && e->type == sketch::EntityType::Point ? pointPos(chainEndPoint_) : chainEndPos_;
}

std::string SketchEditor::tangentArcSourceAt(const Snap& sn) const {
    const auto* d = data();
    if (!d || sn.kind != Snap::Kind::Point || sn.target == "origin") return {};
    if (!sn.target.empty() && sn.source.empty())
        for (const auto& e : d->entities) {
            const auto ends = api::sketchops::curveEnds(e);
            if (std::find(ends.begin(), ends.end(), sn.target) != ends.end()) return e.id;
        }
    const sketch::SketchData wp = dataWithProjections();
    const QPointF at = toScreen(sn.at);
    auto near = [&](const Point2& q) {
        const QPointF qs = toScreen(q);
        return std::hypot(qs.x() - at.x(), qs.y() - at.y()) <= 1.0;
    };
    for (const auto& e : d->entities) {
        if (e.type != sketch::EntityType::Projected) continue;
        const auto g = api::sketchops::elementGeometry(wp, e.id);
        if (!g || (g->kind != sketch::ElementGeometry::Kind::Line && g->kind != sketch::ElementGeometry::Kind::Arc)) continue;
        if (near(g->a) || near(g->b)) return e.id;
    }
    return {};
}

bool SketchEditor::startTangentArcAt(const Snap& sn) {
    const std::string curve = tangentArcSourceAt(sn);
    if (curve.empty()) return false;
    chainEndCurve_ = curve;
    chainEndPos_ = sn.at;
    if (const auto* e = data() ? data()->findEntity(curve) : nullptr; e && e->type == sketch::EntityType::Projected)
        if (const auto g = api::sketchops::elementGeometry(dataWithProjections(), curve))
            chainEndPos_ = (g->a - sn.at).norm() <= (g->b - sn.at).norm() ? g->a : g->b;
    chainEndSource_.clear();
    if (!sn.target.empty()) {
        chainEndPoint_ = sn.target;
    } else {
        chainEndPoint_ = CHAIN_FROM_VERTEX;
        chainEndSource_ = sn.source;
    }
    return true;
}

namespace {

bool isEntityItem(const std::string& t) {
    return t == "point" || t == "line" || t == "circle" || t == "arc" || t == "projected" || t == "text" || t == "ellipse" ||
           t == "ellipseArc" || t == "bezier" || t == "bspline";
}

std::string droppedHintKey(const Json& it) {
    const std::string t = it.value("type", "");
    const Json refs = it.value("refs", Json::array());
    auto ref = [&](size_t i) { return refs.size() > i && refs[i].is_string() ? refs[i].get<std::string>() : std::string(); };
    if (t == "equal") return "equal:" + ref(1);
    if (t == "tangent") return "tangent:" + (ref(1).rfind('t', 0) == 0 ? ref(0) : ref(1));
    if ((t == "horizontal" || t == "vertical") && refs.size() == 1) return "dir:" + t + ":";
    if (t == "parallel" || t == "perpendicular") return "dir:" + t + ":" + ref(1);
    return {};
}

}

std::optional<Json> SketchEditor::captureClick(const QPointF& s, bool suppress) {
    struct Saved {
        std::vector<Point2> clicks;
        std::vector<Snap> clickSnaps;
        std::string chainEndPoint, chainStartPoint, chainEndCurve, chainEndSource, wokenLine, drawSize;
        Point2 chainEndPos;
        double arcSweep;
        std::optional<double> lastArcAngle;
        std::set<std::string> lastDrawn;
        Tool tool;
        bool returnToLine;
        Snap hover;
    } saved{clicks_, clickSnaps_, chainEndPoint_, chainStartPoint_, chainEndCurve_, chainEndSource_, wokenLine_, drawSize_,
            chainEndPos_, arcSweep_, lastArcAngle_, lastDrawn_, tool_, returnToLine_, hoverSnap_};
    const QSignalBlocker block(this);
    capturing_ = true;
    captured_.reset();
    switch (tool_) {
        case Tool::Line: clickLine(s, suppress); break;
        case Tool::Rectangle: clickRectangle(s, suppress); break;
        case Tool::Circle: clickCircle(s, suppress); break;
        case Tool::Arc3: clickArc3(s, suppress); break;
        case Tool::CenterRectangle: clickCenterRectangle(s, suppress); break;
        case Tool::Polygon: clickPolygon(s, suppress); break;
        case Tool::Circle3: clickCircle3(s, suppress); break;
        case Tool::Ellipse: clickEllipse(s, suppress); break;
        case Tool::EllipseArc: clickEllipseArc(s, suppress); break;
        case Tool::SplineControl:
        case Tool::SplineThrough: clickSpline(s, suppress); break;
        case Tool::Star: clickStar(s, suppress); break;
        case Tool::Slot: clickSlot(s, suppress); break;
        case Tool::ArcCenter: clickArcCenter(s, suppress); break;
        case Tool::TangentArc: clickTangentArc(s, suppress); break;
        default: break;
    }
    capturing_ = false;
    clicks_ = saved.clicks, clickSnaps_ = saved.clickSnaps;
    chainEndPoint_ = saved.chainEndPoint, chainStartPoint_ = saved.chainStartPoint, chainEndCurve_ = saved.chainEndCurve;
    chainEndSource_ = saved.chainEndSource, wokenLine_ = saved.wokenLine, drawSize_ = saved.drawSize;
    chainEndPos_ = saved.chainEndPos, arcSweep_ = saved.arcSweep, lastArcAngle_ = saved.lastArcAngle;
    lastDrawn_ = saved.lastDrawn, tool_ = saved.tool, returnToLine_ = saved.returnToLine, hoverSnap_ = saved.hover;
    auto out = std::move(captured_);
    captured_.reset();
    return out;
}

QString SketchEditor::typedText() const { return drawEdit_.isOpen() && drawInput() ? drawInput()->text() : QString(); }

bool SketchEditor::clickPreviewCurrent() const {
    const auto& pv = clickPreview_;
    return pv && state_ && pv->cursor == cursor_ && pv->ctrl == ctrlHeld_ && pv->dismissed == dismissedHints_.keys() &&
           pv->clicks == clicks_ && pv->chainEnd == chainEndPoint_ && pv->tool == int(tool_) && pv->revision == state_->revision &&
           pv->typed == typedText();
}

void SketchEditor::updateClickPreview() {
    clickPreview_.reset();
    if (!state_ || !cursorValid_ || dragging_ || !isDrawingTool(tool_)) return;
    std::optional<Json> items;
    if (drawEdit_.isOpen())
        if (const TypedSizes ts = typedSizes(); ts.error.isEmpty())
            if (const auto q = typedClickPoint(ts.values)) {
                const std::string keep = drawSize_;
                if (tool_ == Tool::Star) drawSize_ = ts.texts[0];
                items = captureClick(toScreen(*q), true);
                drawSize_ = keep;
            }
    if (!items) items = captureClick(cursor_, ctrlHeld_);
    if (!items) return;
    ClickPreview pv;
    pv.items = *items;
    pv.cursor = cursor_, pv.ctrl = ctrlHeld_, pv.dismissed = dismissedHints_.keys(), pv.clicks = clicks_;
    pv.chainEnd = chainEndPoint_, pv.tool = int(tool_), pv.revision = state_->revision, pv.typed = typedText();
    const bool constrained = std::any_of(items->begin(), items->end(), [](const Json& it) { return !isEntityItem(it.value("type", "")); });
    if (constrained) {
        const ResolvedItems res = resolveHints(*items);
        pv.items = res.items;
        for (const auto& x : res.dropped)
            if (const std::string k = droppedHintKey(x); !k.empty()) pv.dropped.insert(k);
        if (res.state) {
            int64_t next = api::core(session_).document().document->counters().entity;
            const sketch::SolvedState& st = res.state->result.state;
            for (const auto& it : res.items) {
                if (!it.contains("id") || !isEntityItem(it.value("type", ""))) continue;
                const std::string t = it["id"].get<std::string>(), id = "e" + std::to_string(next++);
                if (const auto p = st.points.find(id); p != st.points.end()) pv.points[t] = p->second;
                if (const auto r = st.radii.find(id); r != st.radii.end()) pv.radii[t] = r->second;
                if (const auto e = st.ellipses.find(id); e != st.ellipses.end()) pv.ellipses[t] = e->second;
            }
        }
    }
    for (const auto& it : pv.items) {
        const std::string type = it.value("type", ""), id = it.value("id", "");
        if (type == "point" && !pv.points.count(id) && it.contains("x")) pv.points[id] = Point2(it["x"].get<double>(), it["y"].get<double>());
        if (type == "circle" && !pv.radii.count(id) && it.contains("r") && it["r"].is_number()) pv.radii[id] = it["r"].get<double>();
        if ((type == "ellipse" || type == "ellipseArc") && !pv.ellipses.count(id) && it.contains("rx"))
            pv.ellipses[id] = {it["rx"].get<double>(), it["ry"].get<double>(), it.value("angle", 0.0)};
    }
    clickPreview_ = std::move(pv);
}

std::vector<std::vector<QPointF>> SketchEditor::shownRubber() const {
    if (!clickPreviewCurrent()) {
        const Point2 fallback = clicks_.empty() ? chainEndPos() : clicks_.back();
        const Point2 cur = hoverSnap_.kind != Snap::Kind::None ? hoverSnap_.at : toLocal(cursor_).value_or(fallback);
        return rubberPolylines(cur);
    }
    const ClickPreview& pv = *clickPreview_;
    std::vector<std::vector<QPointF>> out;
    auto P = [&](const Json& it, const char* key) {
        const auto f = it.contains(key) && it[key].is_string() ? pv.points.find(it[key].get<std::string>()) : pv.points.end();
        return f != pv.points.end() ? std::optional(f->second) : std::nullopt;
    };
    auto add = [&](const std::vector<Point2>& pts) {
        std::vector<QPointF> v;
        for (const auto& q : pts) v.push_back(toScreen(q));
        if (v.size() >= 2) out.push_back(std::move(v));
    };
    for (const auto& it : pv.items) {
        const std::string type = it.value("type", ""), id = it.value("id", "");
        if (type == "line") {
            if (const auto a = P(it, "p1"), b = P(it, "p2"); a && b) add({*a, *b});
        } else if (type == "circle" || type == "arc") {
            const auto c = P(it, "center");
            if (!c) continue;
            double r = 0, a0 = 0, sw = 2 * PI;
            if (type == "circle") {
                if (!pv.radii.count(id)) continue;
                r = pv.radii.at(id);
            } else {
                const auto s = P(it, "start"), e = P(it, "end");
                if (!s || !e) continue;
                r = (*s - *c).norm();
                a0 = geom2::angleOf(*c, *s);
                sw = geom2::ccwSweepPositive(a0, geom2::angleOf(*c, *e));
            }
            const int n = std::max(8, int(sw / (2 * PI) * 96));
            std::vector<Point2> pts;
            for (int i = 0; i <= n; ++i) pts.push_back(*c + r * Point2(std::cos(a0 + sw * i / n), std::sin(a0 + sw * i / n)));
            add(pts);
        } else if (type == "ellipse" || type == "ellipseArc") {
            const auto c = P(it, "center");
            if (!c || !pv.ellipses.count(id)) continue;
            if (type == "ellipse") {
                add(ellipsePolyline(*c, pv.ellipses.at(id), 96));
            } else if (const auto s = P(it, "start"), e = P(it, "end"); s && e) {
                add(ellipseArcPolyline(*c, pv.ellipses.at(id), *s, *e, 96));
            }
        } else if (type == "bezier" || type == "bspline") {
            sketch::Entity e;
            e.type = type == "bezier" ? sketch::EntityType::Bezier : sketch::EntityType::BSpline;
            for (const auto& q : it.value("poles", Json::array())) e.poles.push_back(q.get<std::string>());
            if (it.contains("degree")) e.degree = it["degree"].get<int>();
            if (it.contains("knots")) e.knots = it["knots"].get<std::vector<double>>();
            if (it.contains("mults")) e.mults = it["mults"].get<std::vector<int>>();
            add(splinePolyline(e, [&](const std::string& q) { return pv.points.count(q) ? pv.points.at(q) : Point2::Zero(); }));
            if (tool_ == Tool::SplineControl) {
                std::vector<Point2> poly;
                for (const auto& q : e.poles)
                    if (pv.points.count(q)) poly.push_back(pv.points.at(q));
                add(poly);
            }
        }
    }
    return out;
}

std::vector<std::vector<QPointF>> SketchEditor::rubberPolylines(const Point2& cur) const {
    std::vector<std::vector<QPointF>> out;
    auto poly = [&](std::initializer_list<Point2> pts) {
        std::vector<QPointF> v;
        for (const auto& q : pts) v.push_back(toScreen(q));
        out.push_back(std::move(v));
    };
    auto arc = [&](const Point2& c, double r, double a0, double sweep) {
        std::vector<QPointF> v;
        const int n = std::max(8, int(std::abs(sweep) / (2 * PI) * 96));
        for (int i = 0; i <= n; ++i) v.push_back(toScreen(c + r * Point2(std::cos(a0 + sweep * i / n), std::sin(a0 + sweep * i / n))));
        out.push_back(std::move(v));
    };
    const Point2 a = clicks_.empty() ? cur : clicks_.front();
    switch (tool_) {
        case Tool::Line:
            if (!clicks_.empty()) poly({clicks_.back(), cur});
            break;
        case Tool::Rectangle:
            poly({a, Point2(cur.x(), a.y()), cur, Point2(a.x(), cur.y()), a});
            break;
        case Tool::CenterRectangle: {
            const Point2 dv = cur - a;
            poly({a - dv, Point2(a.x() + dv.x(), a.y() - dv.y()), a + dv, Point2(a.x() - dv.x(), a.y() + dv.y()), a - dv});
            break;
        }
        case Tool::Circle: arc(a, (cur - a).norm(), 0, 2 * PI); break;
        case Tool::Ellipse:
            if (clicks_.size() == 1) poly({a, cur});
            else if (clicks_.size() == 2)
                if (auto b = api::sketchops::ellipse(a, clicks_[1], cur)) {
                    const auto& it = b->items[1];
                    std::vector<QPointF> v;
                    for (const auto& q : ellipsePolyline(a, {it["rx"].get<double>(), it["ry"].get<double>(), it["angle"].get<double>()}, 96))
                        v.push_back(toScreen(q));
                    out.push_back(std::move(v));
                }
            break;
        case Tool::EllipseArc:
            if (clicks_.size() == 1) poly({a, cur});
            else if (clicks_.size() == 2 || clicks_.size() == 3) {
                if (auto b = api::sketchops::ellipse(a, clicks_[1], clicks_.size() == 2 ? cur : clicks_[2])) {
                    const auto& it = b->items[1];
                    std::vector<QPointF> v;
                    for (const auto& q : ellipsePolyline(a, {it["rx"].get<double>(), it["ry"].get<double>(), it["angle"].get<double>()}, 96))
                        v.push_back(toScreen(q));
                    out.push_back(std::move(v));
                }
                if (clicks_.size() == 3) poly({a, cur});
            } else if (clicks_.size() == 4) {
                if (auto b = api::sketchops::ellipseArc(a, clicks_[1], clicks_[2], clicks_[3], cur)) {
                    const auto& it = b->items[3];
                    auto pt = [&](int i) { return Point2(b->items[i]["x"].get<double>(), b->items[i]["y"].get<double>()); };
                    std::vector<QPointF> v;
                    const sketch::SolvedState::EllipseShape sh{it["rx"].get<double>(), it["ry"].get<double>(), it["angle"].get<double>()};
                    for (const auto& q : ellipseArcPolyline(a, sh, pt(1), pt(2), 96)) v.push_back(toScreen(q));
                    out.push_back(std::move(v));
                }
            }
            break;
        case Tool::SplineControl:
        case Tool::SplineThrough:
            if (!clicks_.empty()) {
                std::vector<Point2> pts = clicks_;
                pts.push_back(cur);
                std::vector<QPointF> poly;
                for (const auto& q : pts) poly.push_back(toScreen(q));
                if (tool_ == Tool::SplineControl) out.push_back(poly);
                auto b = tool_ == Tool::SplineThrough ? api::sketchops::splineThrough(pts) : api::sketchops::splineByPoles(pts, false);
                if (b) {
                    std::map<std::string, Point2> at;
                    sketch::Entity e;
                    for (const auto& it : b->items) {
                        if (it["type"] == "point") {
                            at[it["id"].get<std::string>()] = Point2(it["x"].get<double>(), it["y"].get<double>());
                            continue;
                        }
                        e.type = it["type"] == "bezier" ? sketch::EntityType::Bezier : sketch::EntityType::BSpline;
                        for (const auto& q : it["poles"]) e.poles.push_back(q.get<std::string>());
                        if (it.contains("degree")) e.degree = it["degree"].get<int>();
                        if (it.contains("knots")) e.knots = it["knots"].get<std::vector<double>>();
                        if (it.contains("mults")) e.mults = it["mults"].get<std::vector<int>>();
                    }
                    std::vector<QPointF> v;
                    for (const auto& q : splinePolyline(e, [&](const std::string& id) { return at[id]; })) v.push_back(toScreen(q));
                    out.push_back(std::move(v));
                }
            }
            break;
        case Tool::Polygon:
            if (!clicks_.empty())
                if (auto b = api::sketchops::polygon(a, cur, polygonSides_, polygonInscribed_)) {
                    std::vector<Point2> pts;
                    for (const auto& it : b->items)
                        if (it["type"] == "point" && it["id"] != b->roles.at("center")) pts.push_back(Point2(it["x"].get<double>(), it["y"].get<double>()));
                    std::vector<QPointF> v;
                    for (size_t i = 0; i < pts.size(); i += 2) v.push_back(toScreen(pts[i]));
                    if (!v.empty()) v.push_back(v.front());
                    out.push_back(std::move(v));
                }
            break;
        case Tool::Star:
            if (!clicks_.empty() && (cur - a).norm() > 0)
                if (const auto* d = data()) {
                    const Point2 v = cur - a;
                    const Json prm = {{"rays", starRays_}, {"d1", lengthText(2 * v.norm())}, {"d2", lengthText(v.norm())},
                                           {"x", a.x()}, {"y", a.y()}, {"angle", std::atan2(v.y(), v.x())}};
                    if (auto items = api::sketchops::groupItems(*d, "star", {}, prm, api_variables::of(session_).units(), api_variables::of(session_).variableValues().env())) {
                        std::vector<QPointF> pl;
                        for (int j = 0; j <= 2 * starRays_; ++j)
                            for (const auto& it : *items)
                                if (it.entity && it.role == "edge" + std::to_string(j % (2 * starRays_)) + "/p1")
                                    pl.push_back(toScreen(Point2(it.entity->x, it.entity->y)));
                        out.push_back(std::move(pl));
                    }
                }
            break;
        case Tool::Slot:
            if (slotMode_ == SlotMode::Arc && clicks_.size() == 1) {
                poly({a, cur});
            } else if (const auto prm = slotParams(cur); prm && data()) {
                auto items = api::sketchops::groupItems(*data(), "slot", {}, *prm, api_variables::of(session_).units(), api_variables::of(session_).variableValues().env());
                if (!items) break;
                std::map<std::string, Point2> at;
                for (const auto& it : *items)
                    if (it.entity && it.entity->type == sketch::EntityType::Point) at[it.entity->id] = Point2(it.entity->x, it.entity->y);
                for (const auto& it : *items) {
                    if (!it.entity) continue;
                    const sketch::Entity& e = *it.entity;
                    if (e.type == sketch::EntityType::Line && !e.construction) {
                        poly({at[e.p1], at[e.p2]});
                    } else if (e.type == sketch::EntityType::Arc && (!e.construction || slotMode_ == SlotMode::Arc)) {
                        const Point2 c = at[e.center], p0 = at[e.start], p1 = at[e.end];
                        const double a0 = std::atan2(p0.y() - c.y(), p0.x() - c.x());
                        double sw = std::atan2(p1.y() - c.y(), p1.x() - c.x()) - a0;
                        while (sw <= 0) sw += 2 * PI;
                        arc(c, (p0 - c).norm(), a0, sw);
                    }
                }
            }
            break;
        case Tool::Circle3:
            if (clicks_.size() == 1) poly({a, cur});
            else if (clicks_.size() == 2) {
                if (const auto c = api::sketchops::circumcenter(a, clicks_[1], cur)) arc(*c, (a - *c).norm(), 0, 2 * PI);
                else poly({a, clicks_[1]});
            }
            break;
        case Tool::Arc3:
            if (clicks_.size() == 1) poly({a, cur});
            else if (clicks_.size() == 2) {
                const Point2 b = clicks_[1];
                if (const auto c = api::sketchops::circumcenter(a, b, cur)) {
                    const double r = (a - *c).norm(), aa = angleOf(*c, a), ab = angleOf(*c, b), am = angleOf(*c, cur);
                    if (ccwSweep(aa, am) <= ccwSweep(aa, ab)) arc(*c, r, aa, ccwSweep(aa, ab));
                    else arc(*c, r, aa, -ccwSweep(ab, aa));
                } else {
                    poly({a, b});
                }
            }
            break;
        case Tool::ArcCenter:
            if (clicks_.size() == 1) {
                poly({a, cur});
                arc(a, (cur - a).norm(), 0, 2 * PI);
            } else if (clicks_.size() == 2) {
                const double r = (clicks_[1] - a).norm();
                arc(a, r, angleOf(a, clicks_[1]), std::clamp(arcSweep_, -2 * PI, 2 * PI));
            }
            break;
        case Tool::TangentArc:
            if (const auto tg = chainTangent()) {
                const Point2 p = chainEndPos(), t = tg->normalized(), n(-t.y(), t.x()), v = cur - p;
                const double den = 2 * v.dot(n);
                if (std::abs(den) < 1e-12) {
                    poly({p, cur});
                } else {
                    const double sgn = v.squaredNorm() / den;
                    const Point2 c = p + sgn * n;
                    const double r = std::abs(sgn), ap = angleOf(c, p), ae = angleOf(c, cur);
                    if (sgn > 0) arc(c, r, ap, ccwSweep(ap, ae));
                    else arc(c, r, ap, -ccwSweep(ae, ap));
                }
            }
            break;
        default: break;
    }
    return out;
}

void SketchEditor::toggleConstruction() {
    const auto* d = data();
    std::vector<std::string> curves;
    bool anyNormal = false;
    for (const auto& id : selection_)
        if (const auto* e = d->findEntity(id); e && e->type != sketch::EntityType::Point) {
            if (api::sketchops::isAxisProjection(*e)) continue;
            curves.push_back(id);
            anyNormal = anyNormal || !e->construction;
        }
    if (curves.empty()) {
        setConstructionMode(!drawConstruction_);
        return;
    }
    setCurvesConstruction(curves, anyNormal);
}

void SketchEditor::setConstructionMode(bool on) {
    if (drawConstruction_ == on) return;
    drawConstruction_ = on;
    if (on && tool_ == Tool::Select) setTool(Tool::Construction);
    else if (!on && tool_ == Tool::Construction) setTool(Tool::Select);
    emit statusChanged();
}

void SketchEditor::setCurvesConstruction(const std::vector<std::string>& curves, bool construction) {
    Json changes = Json::array();
    for (const auto& id : curves) changes.push_back({{"id", id}, {"construction", construction}});
    auto& s = session_;
    api::core(s).beginGroup("undo.group.construction");
    auto r = api_sketch::of(s).sketchUpdate(changes);
    bool kept = false;
    if (r)
        for (const auto& id : curves) {
            auto m = api_sketch::of(s).sketchMergeDuplicate(id);
            if (m && m->refused) kept = true;
        }
    api::core(s).endGroup();
    if (!r) emit commandFailed(r.error());
    else if (kept) emit hint(text("ui.construction.keptDuplicate"));
    refresh();
}

bool SketchEditor::clickConstructionMode(const QPointF& s) {
    const Hit h = hitAt(s);
    const auto* d = data();
    const auto* e = d && h.kind == Hit::Kind::Curve ? d->findEntity(h.id) : nullptr;
    if (!e || e->type == sketch::EntityType::Point) return false;
    if (api::sketchops::isAxisProjection(*e)) return false;
    setCurvesConstruction({e->id}, !e->construction);
    return true;
}

std::optional<std::pair<Point2, Point2>> SketchEditor::localBounds() const {
    const auto* d = data();
    if (!d || !state_) return std::nullopt;
    const auto g = geo();
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    auto add = [&](const Point2& p) {
        x0 = std::min(x0, p.x()), y0 = std::min(y0, p.y()), x1 = std::max(x1, p.x()), y1 = std::max(y1, p.y());
    };
    for (const auto& e : d->entities) {
        switch (e.type) {
            case sketch::EntityType::Point: add(g.pointPos(e.id)); break;
            case sketch::EntityType::Circle:
            case sketch::EntityType::Arc: {
                const Point2 c = g.pointPos(e.center);
                const double r = g.radius(e);
                add(c - Point2(r, r)), add(c + Point2(r, r));
                break;
            }
            case sketch::EntityType::Text:
                for (const auto& pl : (g.valid() ? sketchTextPolylines(*g.data(), e, g.active().result.state) : textPolylines(e, g.pointPos(e.center))))
                    for (const auto& q : pl) add(q);
                break;
            case sketch::EntityType::Ellipse:
            case sketch::EntityType::EllipseArc:
                if (const auto el = g.ellipseOf(e.id)) {
                    const double m = std::max(el->second.rx, el->second.ry);
                    add(el->first - Point2(m, m)), add(el->first + Point2(m, m));
                }
                break;
            case sketch::EntityType::Projected: {
                if (e.source.rfind("sketch:", 0) == 0) break;
                if (const auto le = g.lineEnds(e.id)) add(le->first), add(le->second);
                else if (const auto ci = g.circleOf(e.id)) add(ci->first - Point2(ci->second, ci->second)), add(ci->first + Point2(ci->second, ci->second));
                else if (const auto it = state_->projections.find(e.id); it != state_->projections.end() && it->second.kind == sketch::Projection::Kind::Point)
                    add(Point2(it->second.px, it->second.py));
                else if (const auto* cp = g.curvedProjection(e.id))
                    for (const Point2& q : api::sketchops::projectionPoints(*cp, PROJECTION_CURVE_SEGMENTS)) add(q);
                break;
            }
            default: break;
        }
    }
    if (x0 > x1) return std::nullopt;
    return std::pair{Point2(x0, y0), Point2(x1, y1)};
}

std::optional<std::string> SketchEditor::dimensionKind(const std::vector<std::string>& ids, const QPointF& at) const {
    const auto* d = data();
    if (!d) return std::nullopt;
    auto view = [&](const Point2& p) {
        const QPointF q = toScreen(p);
        return Point2(q.x(), q.y());
    };
    return api::sketchops::dimensionKind(dataWithProjections(), [&](const std::string& id) { return pointPos(id); }, ids, Point2(at.x(), at.y()), view,
                                         PARALLEL_DIM_TOL_DEG);
}

std::optional<TargetSpec> SketchEditor::targetSpec() const {
    TargetSpec t;
    t.filter = view_.selectionFilter();
    t.labels = tool_ == Tool::Dimension || tool_ == Tool::Constraint;
    if (sourcePick_) {
        t.bodyEdges = t.bodyVertices = t.refAxes = t.sketchAxes = false;
        return t;
    }
    switch (tool_) {
        case Tool::Dimension: t.dimension = true; return t;
        case Tool::Constraint: return t;
        case Tool::Mirror:
            t.points = false, t.linesOnly = true, t.bodyVertices = false;
            return t;
        case Tool::Project:
            t.points = t.curves = t.sketchAxes = false;
            return t;
        case Tool::PatternCircular:
            if (patternBox_ && patternBox_->widget()->isVisible()) return std::nullopt;
            t.curves = false, t.curveCenters = true;
            t.bodyEdges = t.refAxes = t.sketchAxes = false;
            return t;
        case Tool::PatternLinear:
            if (!patternBox_ || !patternBox_->widget()->isVisible() || (!patternBox_->pickingLine() && !patternBox_->pickingLine2())) return std::nullopt;
            t.points = false, t.linesOnly = true, t.bodyVertices = false;
            return t;
        default: return std::nullopt;
    }
}

ToolTarget SketchEditor::toolTargetAt(const QPointF& s) const {
    const auto spec = targetSpec();
    if (!spec) return {};
    const auto* d = data();
    auto straight = [this](const std::string& id) {
        const auto* dd = data();
        const auto* e = dd ? dd->findEntity(id) : nullptr;
        if (!e) return false;
        if (e->type == sketch::EntityType::Line) return true;
        if (e->type != sketch::EntityType::Projected || !state_) return false;
        const auto it = state_->projections.find(id);
        return it != state_->projections.end() && it->second.kind == sketch::Projection::Kind::Line;
    };
    ToolTarget t = app::toolTargetAt(*spec, picked_,
                                     {[&] { return hitAt(s); }, [&](const std::string& id) { return d ? d->findEntity(id) : nullptr; },
                                      [&] { return view_.pickAt(s.toPoint(), false, true, false); }, [&] { return bodyTargetAt(s); },
                                      [&] { return view_.refAxisAt(s.toPoint()); }, [&] { return axisAt(s); }, straight});
    if (spec->linesOnly && t.hit.id.rfind("srce:", 0) == 0 && !sourceLine(t.hit.id.substr(5))) t = {};
    if (tool_ == Tool::Project && t.hit.kind == Hit::Kind::None) {
        const PickTarget p = view_.pickAt(s.toPoint(), true, true, false);
        if (p.kind == PickTarget::Kind::Origin && p.name.rfind("point:", 0) == 0)
            t.hit = {Hit::Kind::Point, "srcv:" + std::string(sketch::REFPOINT_SOURCE_PREFIX) + p.name.substr(6)}, t.view = p;
        else if (const auto kind = p.kind == PickTarget::Kind::SketchEntity ? otherSketchEntity(p.body, p.name) : std::nullopt)
            t.hit = {*kind, (*kind == Hit::Kind::Point ? "srcv:" : "srce:") + std::string(sketch::CURVE_SOURCE_PREFIX) + p.body + "/" + p.name},
            t.view = p;
        else if (p.kind == PickTarget::Kind::Face && selectionFilterPasses(spec->filter, PickTarget::Kind::Face))
            t.hit = {Hit::Kind::Curve, "srcf:" + p.name}, t.view = p;
    }
    return t;
}

std::optional<Hit::Kind> SketchEditor::otherSketchEntity(const std::string& sketchId, const std::string& entity) const {
    const auto held = api::core(session_).document().document;
    const auto& el = held->active();
    const int mine = el.indexOf(feature_), other = el.indexOf(sketchId);
    if (other < 0 || mine < 0 || other >= mine) return std::nullopt;
    const auto* sd = el.features()[other]->sketchData();
    const auto* e = sd ? sd->findEntity(entity) : nullptr;
    if (!e) return std::nullopt;
    if (e->type == sketch::EntityType::Point) return Hit::Kind::Point;
    if (e->type == sketch::EntityType::Line || e->type == sketch::EntityType::Arc || e->type == sketch::EntityType::Circle) return Hit::Kind::Curve;
    return std::nullopt;
}

std::optional<std::pair<Point2, Point2>> SketchEditor::sourceLine(const std::string& source) const {
    if (!state_) return std::nullopt;
    const Plane& pl = state_->frame;
    std::optional<std::pair<Point2, Point2>> out;
    auto take = [&](const Point3& a, const Point3& b) {
        const Point2 p = pl.toLocal(a), q = pl.toLocal(b);
        if ((q - p).norm() > 1e-9) out = std::pair{p, q};
    };
    if (source == "sketch:x") return std::pair{Point2(-1, 0), Point2(1, 0)};
    if (source == "sketch:y") return std::pair{Point2(0, -1), Point2(0, 1)};
    if (source.rfind("refaxis:", 0) == 0) {
        if (const auto g = api_geometry::of(session_).referenceGeometry(api::StateRef::final()))
            if (const auto ax = g->axes.find(source.substr(8)); ax != g->axes.end())
                take(ax->second.point, Point3(ax->second.point + ax->second.dir));
        return out;
    }
    auto scan = [&](const std::vector<DrawBody>& bodies) {
        for (const auto& b : bodies)
            for (const auto& e : b.mesh.edges)
                if (e.name == source) {
                    if (e.polylines.size() == 1 && e.polylines[0].size() == 6) {
                        const float* p = e.polylines[0].data();
                        take(Point3(p[0], p[1], p[2]), Point3(p[3], p[4], p[5]));
                    }
                    return true;
                }
        return false;
    };
    if (scan(view_.bodies())) return out;
    if (const auto* extra = bodyTargets()) scan(*extra);
    return out;
}

std::string SketchEditor::toolHoverId() const { return toolTargetId(toolHover_); }

void SketchEditor::clickDimension(const QPointF& s) {
    Hit h = toolTargetAt(s).hit;
    const std::string pick = h.id;
    if (h.kind == Hit::Kind::Label && picked_.empty()) {
        const auto* c = isWeak(h.id) ? displayData()->findConstraint(h.id) : data() ? data()->findConstraint(h.id) : nullptr;
        if (c && sketch::isDimensionType(c->type)) {
            if (inlineEdit_.isOpen() && !inlineEdit_.finish(true)) return;
            selection_ = {h.id};
            dimAutoSelected_ = false;
            view_.update();
            emit statusChanged();
            emit selectionPicked(s);
            return;
        }
    }
    if (!selection_.empty()) selection_.clear();
    if (h.kind == Hit::Kind::Point || h.kind == Hit::Kind::Curve) {
        if (inlineEdit_.isOpen() && !inlineEdit_.finish(true)) return;
        const auto next = addDimensionPick(picked_, pick);
        if (next.size() < picked_.size() || (next.size() == 1 && next != picked_)) pickClicks_.clear();
        if (next != picked_) pickClicks_.push_back(s);
        picked_ = next;
        restartDimensionPreview();
        view_.update();
        return;
    }
    if (h.kind != Hit::Kind::None && h.kind != Hit::Kind::Label) return;
    if (inlineEdit_.isOpen() && !inlineEdit_.finish(true)) return;
    if (!data() || !dimensionPlaceable(dataWithProjections(), picked_)) return;
    dimPreview_.reset();
    createDimension(s, s);
}

bool SketchEditor::resolveBodyPicks() { return resolveBodyPicks(picked_); }

bool SketchEditor::resolveBodyPicks(std::vector<std::string>& ids) {
    for (auto& id : ids) {
        const bool v = id.rfind("srcv:", 0) == 0, e = id.rfind("srce:", 0) == 0;
        if (!v && !e) continue;
        const std::string source = id.substr(5);
        std::string found;
        if (const auto* d = data())
            for (const auto& en : d->entities)
                if (en.type == sketch::EntityType::Projected && en.source == source) found = en.id;
        if (found.empty()) {
            auto r = api_sketch::of(session_).sketchAdd(Json::array({Json{{"id", "t1"}, {"type", "projected"}, {"source", source}, {"construction", true}}}));
            if (!r) {
                emit commandFailed(r.error());
                return false;
            }
            found = r->at("t1");
            refresh();
        }
        id = found;
    }
    return true;
}

void SketchEditor::createDimension(const std::optional<QPointF>& kindAt, const QPointF& placeAt) {
    auto& session = session_;
    api::core(session).beginGroup("undo.group.dimension");
    struct GroupEnd {
        api::Session& s;
        ~GroupEnd() { api::core(s).endGroup(); }
    } groupEnd{session};
    if (!resolveBodyPicks()) {
        picked_.clear(), pickClicks_.clear();
        return;
    }
    const auto kind = dimensionKind(picked_, kindAt.value_or(QPointF(1e9, 1e9)));
    if (!kind) {
        picked_.clear(), pickClicks_.clear();
        return;
    }
    const std::string& k = *kind;
    const auto plan = api::sketchops::dimensionFor(dataWithProjections(), [&](const std::string& id) { return pointPos(id); },
                                                   state_->result.state.radii, picked_, k, toLocal(placeAt));
    if (!plan) {
        picked_.clear(), pickClicks_.clear();
        return;
    }
    const std::vector<std::string>& refs = plan->refs;
    const bool angle = plan->angle;
    const auto lbl = toLocal(placeAt).value_or(Point2::Zero());
    Json item = constraintItem(k, refs);
    item["id"] = "t1";
    item["value"] = angle ? angleText(plan->value) : plan->number ? plainNumber(plan->value).toStdString() : lengthText(plan->value);
    item["driving"] = false;
    {
        sketch::Constraint probe;
        probe.type = k, probe.refs = refs;
        if (const auto off = api::sketchops::labelOffsetFor(dataWithProjections(), state_->result.state, probe, lbl))
            item["labelOffset"] = Json::array({(*off)[0], (*off)[1]});
    }
    if (!plan->arc.empty()) item["arc"] = plan->arc;
    if (plan->side != 0) item["branch"] = Json{{"side", plan->side}};
    auto& s = session_;
    api::core(s).beginGroup("undo.group.dimension");
    auto r = api_sketch::of(s).sketchAdd(Json::array({item}));
    std::string cid;
    bool madeDriven = false;
    std::vector<Json> yielded;
    if (!r) {
        emit commandFailed(r.error());
    } else {
        cid = r->at("t1");
        double measured = plan->value;
        if (auto st0 = api_sketch::of(s).sketchState(feature_))
            if (auto it = st0->result.reference.find(cid); it != st0->result.reference.end()) measured = it->second;
        const bool signedKind = k == "distanceX" || k == "distanceY";
        const std::string valueText = angle            ? angleText(measured)
                                      : plan->number ? plainNumber(measured).toStdString()
                                                     : lengthText(signedKind ? measured : std::abs(measured));
        if (!plan->reference)
            if (auto u = api_sketch::of(s).sketchUpdate(Json::array({{{"id", cid}, {"driving", true}, {"value", valueText}}})); !u)
                emit commandFailed(u.error());
        if (!plan->reference) yielded = yieldAutoConstraints({cid});
        auto st = api_sketch::of(s).sketchState(feature_);
        if (st && !plan->reference) {
            bool over = false;
            for (const auto& g : st->result.conflicts)
                if (std::find(g.ids.begin(), g.ids.end(), cid) != g.ids.end()) over = true;
            if (std::find(st->result.redundant.begin(), st->result.redundant.end(), cid) != st->result.redundant.end()) over = true;
            if (over) {
                api_sketch::of(s).sketchUpdate(Json::array({{{"id", cid}, {"driving", false}}}));
                madeDriven = true;
            }
        }
    }
    api::core(s).endGroup();
    picked_.clear(), pickClicks_.clear();
    refresh();
    if (!cid.empty()) {
        const QString dimName = "D" + QString::fromStdString(cid.substr(1));
        if (madeDriven) emit this->madeDriven(text("ui.dimension.madeDriven", {{"dim", dimName}}), QString::fromStdString(cid));
        else if (!plan->reference) openInlineEdit(cid);
        if (!madeDriven && !yielded.empty())
            emit yieldedAuto(text("ui.dimension.yieldedAuto", {{"dim", dimName}, {"count", QString::number(yielded.size())}}),
                             QString::fromStdString(cid), QList<Json>(yielded.begin(), yielded.end()));
        if (tool_ == Tool::Dimension) {
            selection_ = {cid};
            dimAutoSelected_ = true;
            emit statusChanged();
            emit selectionPicked(placeAt);
        }
    }
}

void SketchEditor::previewConstraint(const std::string& type) {
    clearConstraintPreview();
    if (!state_ || dragging_ || selection_.empty() || !data()) return;
    const std::vector<std::string> sel(selection_.begin(), selection_.end());
    if (std::any_of(sel.begin(), sel.end(), [](const std::string& id) { return id.rfind("src", 0) == 0; })) return;
    const auto plan = api::sketchops::constraintsForSelection(dataWithProjections(), type, sel, api_variables::of(session_).units());
    if (plan.outcome != api::sketchops::ConstraintOutcome::Items) return;
    Json items = plan.items;
    int n = 1;
    for (auto& it : items) it["id"] = tid(n++);
    auto r = api_sketch::of(session_).sketchAddPreview(items);
    if (!r) return;
    using St = sketch::SketchStatus;
    const St st = r->result.status;
    if (st == St::NotConverged || st == St::Error) return;
    api::SketchState pv = *r;
    if (st == St::Conflict) {
        pv.result.state = state_->result.state;
        pv.result.profiles = state_->result.profiles;
        emit hint(text("ui.sketch.previewConflict"));
    } else if (pv.result.redundant.size() > state_->result.redundant.size()) {
        emit hint(text("ui.sketch.previewRedundant"));
    }
    preview_ = std::move(pv);
    view_.update();
}

void SketchEditor::clearConstraintPreview() {
    if (!preview_) return;
    preview_.reset();
    if (const QString h = toolHint(tool_); !h.isEmpty()) emit hint(h);
    view_.update();
}

void SketchEditor::applyConstraint(const std::string& type) {
    clearConstraintPreview();
    const auto* d = data();
    if (!d) return;
    std::vector<std::string> ents;
    for (const auto& id : selection_)
        if (id == "origin" || id.rfind("src", 0) == 0 || d->findEntity(id)) ents.push_back(id);
    const auto sd = dataWithProjections();
    using Fit = api::sketchops::SignatureFit::Kind;
    const auto fit = api::sketchops::constraintSignatureFit(sd, type, ents);
    if (fit.kind == Fit::Prefix) {
        setTool(Tool::Constraint, type);
        selection_.clear();
        for (const auto& id : ents) selection_.insert(id);
        showConstraintProgress();
        view_.update();
        return;
    }
    if (fit.kind == Fit::None) {
        const auto ok = api::sketchops::applicableConstraints(sd, ents);
        if (std::find(ok.begin(), ok.end(), type) == ok.end()) {
            emit hint(text("ui.status.constraintNotApplicable"));
            return;
        }
    }
    placeConstraint(type);
}

void SketchEditor::placeConstraint(const std::string& type) {
    clearConstraintPreview();
    const auto* d = data();
    if (!d) return;
    std::vector<std::string> sel(selection_.begin(), selection_.end());
    auto& s0 = session_;
    const bool body = std::any_of(sel.begin(), sel.end(), [](const std::string& id) { return id.rfind("src", 0) == 0; });
    if (body) api::core(s0).beginGroup("undo.group.constraint");
    struct GroupEnd {
        api::Session& s;
        bool on;
        ~GroupEnd() { if (on) api::core(s).endGroup(); }
    } groupEnd{s0, body};
    if (body && !resolveBodyPicks(sel)) return;
    d = data();
    const auto plan = api::sketchops::constraintsForSelection(dataWithProjections(), type, sel, api_variables::of(session_).units());
    switch (plan.outcome) {
        case api::sketchops::ConstraintOutcome::PickEntities: setTool(Tool::Constraint, type); return;
        case api::sketchops::ConstraintOutcome::AlreadyExists: {
            Json up = Json::array();
            for (const auto& c : d->constraints)
                if (c.automatic && c.type == type) {
                    std::set<std::string> refs(c.refs.begin(), c.refs.end());
                    bool all = !selection_.empty();
                    for (const auto& id : selection_) all = all && refs.count(id);
                    if (all) up.push_back({{"id", c.id}, {"auto", false}});
                }
            if (up.empty()) emit hint(text("ui.status.constraintExists"));
            else api_sketch::of(session_).sketchUpdate(up), refresh();
            return;
        }
        case api::sketchops::ConstraintOutcome::Items: break;
    }
    Json filtered = plan.items;
    int nextTemp = 1;
    for (auto& it : filtered) it["id"] = tid(nextTemp++);
    auto& s = session_;
    api::core(s).beginGroup("undo.group.constraint");
    auto r = api_sketch::of(s).sketchAdd(filtered);
    if (r) {
        std::vector<std::string> added;
        for (const auto& [t, id] : *r) added.push_back(id);
        yieldAutoConstraints(added);
    }
    api::core(s).endGroup();
    if (!r) emit commandFailed(r.error());
    refresh();
}

void SketchEditor::clickConstraint(const QPointF& s) {
    const Hit h = toolTargetAt(s).hit;
    if (h.kind != Hit::Kind::Point && h.kind != Hit::Kind::Curve) return;
    const auto sd = dataWithProjections();
    using Fit = api::sketchops::SignatureFit::Kind;
    const auto fitOf = [&](const OrderedSelection& ids) {
        return api::sketchops::constraintSignatureFit(sd, constraintType_, std::vector<std::string>(ids.begin(), ids.end()));
    };
    OrderedSelection next = selection_;
    next.insert(h.id);
    auto fit = fitOf(next);
    if (fit.kind == Fit::None) fit = fitOf(next = {h.id});
    if (fit.kind == Fit::None) {
        selection_.clear();
        emit hint(text("ui.status.constraintNotApplicable"));
        view_.update();
        return;
    }
    selection_ = next;
    if (fit.kind == Fit::Complete) {
        placeConstraint(constraintType_);
        selection_.clear();
    }
    showConstraintProgress();
    view_.update();
}

void SketchEditor::showConstraintProgress() {
    if (tool_ != Tool::Constraint) return;
    const auto fit = api::sketchops::constraintSignatureFit(dataWithProjections(), constraintType_,
                                                            std::vector<std::string>(selection_.begin(), selection_.end()));
    const QString h = fit.kind == api::sketchops::SignatureFit::Kind::Open
                          ? text("ui.wait.sketch.constraintFinish")
                          : text("ui.wait.sketch.constraintMore", {{"count", QString::number(fit.more)}});
    toolHint_ = h;
    emit hint(h);
    emit statusChanged();
}

void SketchEditor::deleteSelection() {
    const auto* d = data();
    if (!d || selection_.empty()) return;
    if ((sketchToolTraits(tool_).gathers && tool_ != Tool::Dimension) || sourcePick_) return;
    std::set<std::string> owned;
    for (const auto& e : d->entities)
        for (const auto* p : {&e.p1, &e.p2, &e.center, &e.start, &e.end})
            if (!p->empty()) owned.insert(*p);
    for (const auto& e : d->entities) owned.insert(e.poles.begin(), e.poles.end());
    std::vector<std::string> ids;
    bool weak = false;
    for (const auto& id : selection_)
        if (isWeak(id)) weak = true;
        else if (id != "origin" && !owned.count(id)) ids.push_back(id);
    if (ids.empty()) {
        emit hint(text(weak ? "ui.status.weakNotDeleted" : "ui.status.cannotDeleteEndpoint"));
        return;
    }
    auto r = api_sketch::of(session_).sketchDelete(ids);
    if (!r) emit commandFailed(r.error());
    selection_.clear();
    refresh();
}

void SketchEditor::selectAll() {
    const auto* d = data();
    if (!d) return;
    selection_.clear();
    for (const auto& id : massSelectable(*d)) selection_.insert(id);
    view_.update();
}

void SketchEditor::startTangentArc() {
    if (tool_ == Tool::Line && !chainEndPoint_.empty()) {
        const std::string from = chainEndPoint_, curve = chainEndCurve_;
        tool_ = Tool::TangentArc;
        chainEndPoint_ = from;
        chainEndCurve_ = curve;
        returnToLine_ = true;
        clicks_.clear();
        view_.update();
        emit statusChanged();
    } else if (tool_ == Tool::Line && chainEndPoint_.empty() && clicks_.size() == 1 && !clickSnaps_.empty() &&
               !tangentArcSourceAt(clickSnaps_.back()).empty()) {
        const Snap from = clickSnaps_.back();
        clicks_.clear();
        clickSnaps_.clear();
        tool_ = Tool::TangentArc;
        startTangentArcAt(from);
        returnToLine_ = true;
        view_.update();
        emit statusChanged();
    } else {
        setTool(Tool::TangentArc);
    }
}

void SketchEditor::setTool(Tool t, const std::string& constraintType) {
    lastDrawn_.clear();
    if ((t == Tool::Move || t == Tool::Rotate || t == Tool::Copy || t == Tool::Scale) && !startingTransform_) {
        startTransform(t);
        return;
    }
    stopWiggle();
    tabPick_.reset();
    if (t == Tool::Select && drawConstruction_) t = Tool::Construction;
    if (tool_ == Tool::Dimension && t != Tool::Dimension) selection_.clear();
    resetToolState();
    textBox_->widget()->hide();
    patternBox_->widget()->hide();
    patternEditing_.clear();
    primitiveBox_->widget()->hide();
    primitiveEditing_.clear();
    offsetContour_ = false;
    offsetEdges_.clear();
    offsetEdgeGeometry_.clear();
    offsetEditing_.clear();
    if (!isDrawingTool(tool_) || !isDrawingTool(t)) hoverSnap_ = {};
    tool_ = t;
    sourcePick_ = false;
    extendPreview_.reset();
    splitCurve_.clear();
    cornerFirst_.clear();
    trimPress_ = false;
    trimPath_.clear();
    centerline_ = false;
    returnToLine_ = false;
    constraintType_ = constraintType;
    if (t != Tool::Select && t != Tool::Constraint) selection_.clear();
    if (t == Tool::Trim) {
        QPixmap pm(24, 24);
        pm.fill(Qt::transparent);
        QPainter pp(&pm);
        QFont f = pp.font();
        f.setPixelSize(20);
        pp.setFont(f);
        pp.setPen(COLOR_SK_CONFLICT.color);
        pp.drawText(pm.rect(), Qt::AlignCenter, QString::fromUtf8("✂"));
        pp.end();
        view_.setCursor(QCursor(pm, 12, 12));
    } else {
        view_.unsetCursor();
    }
    view_.update();
    if (const QString h = toolHint(t); !h.isEmpty()) {
        if (h != toolHint_) emit hint(h);
        toolHint_ = h;
    } else if (!toolHint_.isEmpty()) {
        emit toolHintEnded(toolHint_);
        toolHint_.clear();
    }
    emit statusChanged();
}

QString SketchEditor::toolHint(Tool t) {
    switch (t) {
        case Tool::Select: return {};
        case Tool::Dimension: return text("ui.wait.sketch.dimension");
        case Tool::Constraint: return text("ui.wait.sketch.constraint");
        case Tool::Trim: return text("ui.wait.sketch.trim");
        case Tool::Extend: return text("ui.wait.sketch.extend");
        case Tool::Split: return text("ui.wait.sketch.split");
        case Tool::Corner: return text("ui.wait.sketch.corner2");
        case Tool::Project: return text("ui.wait.sketch.project");
        case Tool::SketchFillet:
        case Tool::SketchChamfer: return text("ui.wait.sketch.corner");
        case Tool::Construction: return text("ui.wait.sketch.construction");
        case Tool::Mirror:
        case Tool::Offset:
        case Tool::PatternLinear:
        case Tool::PatternCircular: return text("ui.wait.sketch.selection");
        default: return text("ui.wait.sketch.draw");
    }
}

void SketchEditor::setConstraintsShown(bool on) {
    showConstraints_ = on;
    view_.update();
    emit statusChanged();
}

void SketchEditor::updateTrimPreview() {
    trimPreview_.reset();
    if (tool_ != Tool::Trim || !cursorValid_) return;
    const auto* d = data();
    const std::string c = trimCurveAt(cursor_);
    const auto lp = toLocal(cursor_);
    if (!d || c.empty() || !lp) return;
    if (auto plan = api_sketch::of(session_).sketchTrimPreview(c, *lp)) trimPreview_ = *plan;
}

void SketchEditor::clickTrim(const QPointF& s) {
    cursor_ = s;
    cursorValid_ = true;
    updateTrimPreview();
    if (!trimPreview_) {
        const std::string c = trimCurveAt(s);
        if (const auto* e = !c.empty() && data() ? data()->findEntity(c) : nullptr; e && sketch::isFormulaCurve(*e))
            emit commandFailed(Error("SKETCH_FORMULA_CURVE").withObject(c));
        return;
    }
    const auto lp = toLocal(s);
    const int unlinked = linkedGroupsOf({trimPreview_->curve});
    auto r = api_sketch::of(session_).sketchTrim(trimPreview_->curve, *lp);
    if (!r) {
        emit commandFailed(r.error());
        return;
    }
    if (unlinked > 0) emit notice(text("ui.sketch.groupUnlinkedByEdit", {{"count", QString::number(unlinked)}}), true);
    if (!r->removedConstraints.empty())
        emit notice(text("ui.trim.removedConstraints", {{"count", QString::number(r->removedConstraints.size())}}), true);
    updateTrimPreview();
}

void SketchEditor::updateExtendPreview() {
    extendPreview_.reset();
    if (tool_ != Tool::Extend || !cursorValid_) return;
    const std::string c = trimCurveAt(cursor_);
    const auto lp = toLocal(cursor_);
    if (!data() || c.empty() || !lp) return;
    if (auto plan = api_sketch::of(session_).sketchExtendPreview(c, *lp)) extendPreview_ = *plan;
}

void SketchEditor::clickExtend(const QPointF& s) {
    cursor_ = s;
    cursorValid_ = true;
    const std::string c = trimCurveAt(s);
    const auto lp = toLocal(s);
    if (c.empty() || !lp) return;
    const int unlinked = linkedGroupsOf({c});
    auto r = api_sketch::of(session_).sketchExtend({{c, *lp}});
    if (!r) {
        emit commandFailed(r.error());
        updateExtendPreview();
        return;
    }
    if (unlinked > 0) emit notice(text("ui.sketch.groupUnlinkedByEdit", {{"count", QString::number(unlinked)}}), true);
    if (!r->removedConstraints.empty())
        emit notice(text("ui.extend.removedConstraints", {{"count", QString::number(r->removedConstraints.size())}}), true);
    updateExtendPreview();
}

void SketchEditor::startExtend() {
    std::vector<sketch::ExtendPick> picks;
    std::vector<std::string> curves;
    if (const auto* d = data())
        for (const auto& id : selection_)
            if (const auto* e = d->findEntity(id); e && e->type != sketch::EntityType::Point && e->type != sketch::EntityType::Text)
                picks.push_back({id, std::nullopt}), curves.push_back(id);
    setTool(Tool::Extend);
    if (picks.empty()) return;
    const int unlinked = linkedGroupsOf(curves);
    auto r = api_sketch::of(session_).sketchExtend(picks);
    if (!r) {
        emit commandFailed(r.error());
        return;
    }
    if (unlinked > 0) emit notice(text("ui.sketch.groupUnlinkedByEdit", {{"count", QString::number(unlinked)}}), true);
    if (!r->skipped.empty())
        emit notice(text("ui.extend.skipped", {{"count", QString::number(r->skipped.size())}}), true);
    else if (!r->removedConstraints.empty())
        emit notice(text("ui.extend.removedConstraints", {{"count", QString::number(r->removedConstraints.size())}}), true);
}

void SketchEditor::clickSplit(const QPointF& s) {
    cursor_ = s;
    cursorValid_ = true;
    const std::string c = trimCurveAt(s);
    const auto lp = toLocal(s);
    const auto* d = data();
    if (c.empty() || !lp || !d) return;
    const auto* e = d->findEntity(c);
    const bool closed = e && (e->type == sketch::EntityType::Circle || e->type == sketch::EntityType::Ellipse ||
                              (sketch::isSplineType(e->type) && e->periodic));
    std::vector<Point2> at{*lp};
    if (closed) {
        if (splitCurve_ != c) {
            splitCurve_ = c;
            splitFirst_ = *lp;
            emit hint(text("ui.wait.sketch.splitSecond"));
            view_.update();
            return;
        }
        at = {splitFirst_, *lp};
    }
    splitCurve_.clear();
    const int unlinked = linkedGroupsOf({c});
    auto r = api_sketch::of(session_).sketchSplit(c, at);
    if (!r) {
        emit commandFailed(r.error());
        return;
    }
    if (unlinked > 0) emit notice(text("ui.sketch.groupUnlinkedByEdit", {{"count", QString::number(unlinked)}}), true);
    if (!r->removedConstraints.empty())
        emit notice(text("ui.split.removedConstraints", {{"count", QString::number(r->removedConstraints.size())}}), true);
    if (const QString h = toolHint(tool_); !h.isEmpty()) emit hint(h);
    view_.update();
}

bool SketchEditor::selectionHasCurve() const {
    const auto* d = data();
    if (!d) return false;
    for (const auto& id : selection_)
        if (const auto* e = d->findEntity(id); e && curveKinds(sketch::SketchOp::TrimTarget).entities.count(e->type)) return true;
    return false;
}

void SketchEditor::startCorner() {
    std::vector<std::string> curves;
    if (const auto* d = data())
        for (const auto& id : selection_)
            if (const auto* e = d->findEntity(id); e && e->type != sketch::EntityType::Point && e->type != sketch::EntityType::Text)
                curves.push_back(id);
    setTool(Tool::Corner);
    if (curves.size() != 2) return;
    const int unlinked = linkedGroupsOf(curves);
    auto r = api_sketch::of(session_).sketchCorner(curves[0], std::nullopt, curves[1], std::nullopt);
    if (!r) {
        emit commandFailed(r.error());
        return;
    }
    if (unlinked > 0) emit notice(text("ui.sketch.groupUnlinkedByEdit", {{"count", QString::number(unlinked)}}), true);
    if (!r->removedConstraints.empty())
        emit notice(text("ui.trim.removedConstraints", {{"count", QString::number(r->removedConstraints.size())}}), true);
}

void SketchEditor::clickCorner2(const QPointF& s) {
    const std::string c = trimCurveAt(s);
    const auto lp = toLocal(s);
    if (c.empty() || !lp) return;
    if (cornerFirst_.empty() || cornerFirst_ == c) {
        cornerFirst_ = c;
        cornerFirstPick_ = *lp;
        emit hint(text("ui.wait.sketch.cornerSecond"));
        view_.update();
        return;
    }
    const std::string a = cornerFirst_;
    cornerFirst_.clear();
    const int unlinked = linkedGroupsOf({a, c});
    auto r = api_sketch::of(session_).sketchCorner(a, cornerFirstPick_, c, *lp);
    if (const QString h = toolHint(tool_); !h.isEmpty()) emit hint(h);
    if (!r) {
        emit commandFailed(r.error());
        return;
    }
    if (unlinked > 0) emit notice(text("ui.sketch.groupUnlinkedByEdit", {{"count", QString::number(unlinked)}}), true);
    if (!r->removedConstraints.empty())
        emit notice(text("ui.trim.removedConstraints", {{"count", QString::number(r->removedConstraints.size())}}), true);
    view_.update();
}

void SketchEditor::splitSelectionAtIntersections() {
    std::vector<std::string> curves;
    if (const auto* d = data())
        for (const auto& id : selection_)
            if (const auto* e = d->findEntity(id); e && e->type != sketch::EntityType::Point && e->type != sketch::EntityType::Text)
                curves.push_back(id);
    if (curves.empty()) return;
    const int unlinked = linkedGroupsOf(curves);
    auto r = api_sketch::of(session_).sketchSplitAtIntersections(curves);
    if (!r) {
        emit commandFailed(r.error());
        return;
    }
    selection_.clear();
    if (unlinked > 0) emit notice(text("ui.sketch.groupUnlinkedByEdit", {{"count", QString::number(unlinked)}}), true);
    if (!r->removedConstraints.empty())
        emit notice(text("ui.split.removedConstraints", {{"count", QString::number(r->removedConstraints.size())}}), true);
    view_.update();
}

int SketchEditor::linkedGroupsOf(const std::vector<std::string>& curves) const {
    std::set<std::string> groups;
    if (const auto* d = data())
        for (const auto& id : curves)
            if (const auto* g = id.empty() ? nullptr : d->groupOfMember(id)) groups.insert(g->id);
    return int(groups.size());
}

void SketchEditor::resetToolState() {
    if (capturing_) return;
    if (drawEdit_.isOpen()) drawEdit_.finish(false);
    dismissedHints_.clear();
    drawSize_.clear();
    transformPts_.clear();
    clicks_.clear();
    clickSnaps_.clear();
    chainEndPoint_.clear();
    chainEndSource_.clear();
    chainStartPoint_.clear();
    chainEndCurve_.clear();
    wokenLine_.clear();
    trimPreview_.reset();
    view_.setHover({});
    arcSweep_ = 0;
    lastArcAngle_.reset();
    picked_.clear();
    pickClicks_.clear();
    dimPreview_.reset();
    if (dimPreviewTimer_) dimPreviewTimer_->stop();
}

void SketchEditor::dropPending() {
    resetToolState();
    if (patternBox_->widget()->isVisible()) patternClosed();
    if (primitiveBox_->widget()->isVisible()) primitiveClosed();
    const bool sources = tool_ == Tool::Mirror || tool_ == Tool::PatternLinear || tool_ == Tool::PatternCircular;
    if (sources && !sourcePick_) {
        pending_.clear();
        setTool(Tool::Select);
    }
    if (sourcePick_ || tool_ == Tool::Constraint) selection_.clear();
    showConstraintProgress();
    view_.update();
}

bool SketchEditor::escape() {
    if (tabPick_) {
        dropTabPick();
        return true;
    }
    if (isWiggling()) {
        stopWiggle();
        return true;
    }
    if (dismissShownHints()) return true;
    if (inlineEdit_.isOpen()) {
        finishInlineEdit(false);
        return true;
    }
    if (drawEdit_.isOpen()) {
        drawEdit_.finish(false);
        if (drawEdit_.onEscape) drawEdit_.onEscape();
        return true;
    }
    if (primitiveBox_->widget()->isVisible()) {
        primitiveClosed();
        return true;
    }
    if (patternBox_->widget()->isVisible()) {
        patternClosed();
        return true;
    }
    if (boxing_) {
        boxing_ = false;
        pressed_ = false;
        view_.update();
        return true;
    }
    if (!labelDrag_.empty()) {
        labelDrag_.clear();
        pressed_ = false;
        view_.update();
        return true;
    }
    if (!glyphDrag_.empty()) {
        glyphDrag_.clear();
        pressed_ = false;
        view_.update();
        return true;
    }
    if (dragging_) {
        api_sketch::of(session_).sketchDragEnd(false);
        dragging_ = false;
        pressed_ = false;
        dragState_.reset();
        clearDragSnaps();
        view_.update();
        return true;
    }
    if (tool_ == Tool::Dimension && picked_.empty() && !selection_.empty() && dimAutoSelected_) selection_.clear();
    if (tool_ == Tool::Dimension && picked_.empty() && !selection_.empty()) {
        selection_.clear();
        view_.update();
        return true;
    }
    if (tool_ == Tool::Dimension && !picked_.empty()) {
        picked_.clear(), pickClicks_.clear();
        dimPreview_.reset();
        view_.update();
        return true;
    }
    if ((tool_ == Tool::Constraint || sourcePick_) && !selection_.empty()) {
        selection_.clear();
        showConstraintProgress();
        view_.update();
        emit statusChanged();
        return true;
    }
    if (tool_ == Tool::Construction && !selection_.empty()) {
        selection_.clear();
        view_.update();
        emit statusChanged();
        return true;
    }
    if (tool_ == Tool::Construction) {
        setConstructionMode(false);
        return true;
    }
    if (tool_ != Tool::Select) {
        setTool(Tool::Select);
        return true;
    }
    if (!selection_.empty()) {
        selection_.clear();
        view_.update();
        return true;
    }
    return false;
}

bool SketchEditor::leaveTools(bool apply) {
    if (apply && inlineEdit_.isOpen() && !inlineEdit_.finish(true)) return false;
    for (int i = 0; i < 64 && escape(); ++i) {
    }
    return true;
}

void SketchEditor::dimensionMenu(const std::string& cid, const QPoint& globalPos) {
    const bool weak = isWeak(cid);
    const auto* d = weak ? displayData() : data();
    const auto* c = d ? d->findConstraint(cid) : nullptr;
    if (!c || !sketch::isDimensionType(c->type)) return;
    selection_ = {cid};
    view_.update();
    const auto regular = [this, cid, weak](std::function<void(const std::string&)> act) {
        return [this, cid, weak, act] {
            if (!weak) return act(cid);
            auto& s = session_;
            api::core(s).beginGroup("undo.group.dimension");
            auto sr = api_sketch::of(s).sketchStrengthen(cid, std::nullopt, std::nullopt);
            if (!sr) {
                api::core(s).endGroup();
                emit commandFailed(sr.error());
                refresh();
                return;
            }
            refresh();
            selection_ = {*sr};
            act(*sr);
            api::core(s).endGroup();
            refresh();
        };
    };
    QMenu menu(&view_);
    menu.setObjectName("dimensionMenu");
    addCommandItem(menu, "dimEditValue", [this, cid] { openInlineEdit(cid); });
    const bool driving = weak || c->driving.value_or(true);
    addCommandItem(menu, "dimDriven", driving ? 0 : 1, regular([this](const std::string& id) { toggleDriven(id); }));
    if (driving && !c->yielded.empty())
        menu.addAction(txt("ui.sketch.restoreYielded"), regular([this](const std::string& id) { toggleDriven(id); }))
            ->setObjectName("dimensionRestoreYielded");
    if (diametralApplicable(cid)) {
        menu.addSeparator();
        auto* group = new QActionGroup(&menu);
        for (const bool dia : {false, true}) {
            QAction* a = addCommandItem(menu, dia ? "dimDiametral" : "dimRadial", [this, cid, dia] {
                const auto* cc = dimensionConstraint(cid);
                if (cc && cc->diametral != dia) toggleDiametral(cid);
            });
            a->setCheckable(true);
            a->setChecked(c->diametral == dia);
            group->addAction(a);
        }
        menu.addSeparator();
    }
    if (driving) {
        auto* bounds = new QActionGroup(&menu);
        const std::string cur = c->bound.value_or(std::string());
        for (const auto& [b, key, name] : {std::tuple<const char*, const char*, const char*>{"", "ui.sketch.boundExact", "dimensionBoundExact"},
                                           {"min", "ui.sketch.boundMin", "dimensionBoundMin"},
                                           {"max", "ui.sketch.boundMax", "dimensionBoundMax"}}) {
            const std::string bs = b;
            QAction* a = menu.addAction(txt(key), regular([this, bs](const std::string& id) {
                auto& s = session_;
                api::core(s).beginGroup("undo.group.dimension");
                auto r = api_sketch::of(s).sketchUpdate(Json::array({{{"id", id}, {"bound", bs.empty() ? Json(nullptr) : Json(bs)}}}));
                api::core(s).endGroup();
                if (!r) emit commandFailed(r.error());
                refresh();
            }));
            a->setObjectName(name);
            a->setCheckable(true);
            a->setChecked(cur == bs);
            bounds->addAction(a);
        }
        menu.addSeparator();
    }
    auto retype = [this, regular](const std::string& to) {
        regular([this, to](const std::string& id) {
            auto& s = session_;
            api::core(s).beginGroup("undo.group.dimension");
            auto r = api_sketch::of(s).sketchUpdate(Json::array({{{"id", id}, {"type", to}}}));
            api::core(s).endGroup();
            if (!r) emit commandFailed(r.error());
            refresh();
        })();
    };
    if (c->type == "radius" || c->type == "diameter") {
        const std::string other = c->type == "radius" ? "diameter" : "radius";
        addCommandItem(menu, "dimToggleRadius", c->type == "radius" ? 0 : 1, [retype, other] { retype(other); });
    }
    const auto* e0 = c->refs.empty() ? nullptr : d->findEntity(c->refs[0]);
    if (e0 && e0->type == sketch::EntityType::Arc && (c->type == "radius" || c->type == "diameter")) {
        addCommandItem(menu, "dimArcLength", [retype] { retype("arcLength"); });
        addCommandItem(menu, "dimArcAngle", [retype] { retype("arcAngle"); });
    }
    if ((c->type == "arcLength" || c->type == "arcAngle") && !(e0 && e0->type == sketch::EntityType::EllipseArc))
        addCommandItem(menu, "dimToggleRadius", 1, [retype] { retype("radius"); });
    if (e0 && e0->type == sketch::EntityType::EllipseArc && (c->type == "semiMajor" || c->type == "semiMinor" || c->type == "ellipseAngle")) {
        addCommandItem(menu, "dimArcLength", [retype] { retype("arcLength"); });
        addCommandItem(menu, "dimArcAngle", [retype] { retype("arcAngle"); });
    }
    if (e0 && e0->type == sketch::EntityType::EllipseArc && (c->type == "arcLength" || c->type == "arcAngle")) {
        addCommandItem(menu, "dimEllipseMajor", [retype] { retype("semiMajor"); });
        addCommandItem(menu, c->type == "arcLength" ? "dimArcAngle" : "dimArcLength",
                       [retype, to = std::string(c->type == "arcLength" ? "arcAngle" : "arcLength")] { retype(to); });
    }
    if (c->type == "semiMajor" || c->type == "semiMinor" || c->type == "ellipseAngle") {
        const char* kinds[] = {"semiMajor", "semiMinor", "ellipseAngle"};
        const char* names[] = {"dimEllipseMajor", "dimEllipseMinor", "dimEllipseAngle"};
        for (int i = 0; i < 3; ++i)
            if (c->type != kinds[i]) addCommandItem(menu, names[i], [retype, to = std::string(kinds[i])] { retype(to); });
    }
    if (c->type == "distance" && c->arc) {
        const std::string& a = *c->arc;
        const std::string to = a == "far" ? "near" : a == "near" ? "far" : a == "inside" ? "insideFar" : "inside";
        const bool toFar = to == "far" || to == "insideFar";
        addCommandItem(menu, "dimArcFarNear", toFar ? 0 : 1, regular([this, to](const std::string& id) {
            auto& s = session_;
            api::core(s).beginGroup("undo.group.dimension");
            auto r = api_sketch::of(s).sketchUpdate(Json::array({{{"id", id}, {"arc", to}}}));
            api::core(s).endGroup();
            if (!r) emit commandFailed(r.error());
            refresh();
        }));
    }
    if (c->type == "angle" && c->refs.size() == 2)
        addCommandItem(menu, "dimSupplementary", regular([this](const std::string& id) { supplementaryAngle(id); }));
    if (pmi::toleranceDimension(c->type))
        addCommandItem(menu, "dimTolerance", [this, cid] { openToleranceBox(cid); });
    menu.addSeparator();
    addCommandItem(menu, "sketchDelete", [this] { deleteSelection(); });
    bool other = false;
    if (clickHits(menuAt_).size() >= 2) addPickOther(menu, other);
    menu.exec(globalPos);
    if (other) showPickOtherList(menuAt_, globalPos);
}

void SketchEditor::supplementaryAngle(const std::string& cid) {
    const auto* c = data() ? data()->findConstraint(cid) : nullptr;
    if (!c || !state_) return;
    const auto ann = annotations();
    const auto l1 = geo().lineEnds(c->refs[0]), l2 = geo().lineEnds(c->refs[1]);
    if (!l1 || !l2) return;
    const Point2 d1 = l1->second - l1->first, d2 = l2->second - l2->first;
    int sign = geom2::cross2(d1, d2) >= 0 ? 1 : -1;
    bool supp = sketchAngleSigns(d1.normalized(), d2.normalized(), c->branch, ann.dimValue(*c))[1] < 0;
    if (c->branch && c->branch->kind == sketch::Branch::Kind::Angle) sign = c->branch->sign, supp = c->branch->supplementary;
    std::optional<std::array<double, 2>> off;
    if (const auto at = ann.supplementaryLabel(*c)) off = api::sketchops::labelOffsetFor(dataWithProjections(), state_->result.state, *c, *at);
    const auto v = ann.dimValue(*c);
    auto& s = session_;
    api::core(s).beginGroup("undo.supplementaryAngle");
    auto r = api_sketch::of(s).sketchUpdate(api::sketchops::supplementaryAngleChanges(*c, sign, supp, angleText(PI - v.value_or(0)), off));
    api::core(s).endGroup();
    if (!r) emit commandFailed(r.error());
    refresh();
}

void SketchEditor::pointMenu(const std::string& pid, const QPoint& globalPos) {
    selection_ = {pid};
    view_.update();
    QMenu menu(&view_);
    menu.setObjectName("pointMenu");
    QAction* anchor = addCommandItem(menu, "pointWeakAnchor", [this, pid] {
        auto& s = session_;
        if (auto r = api_sketch::of(s).sketchSetWeakAnchor(pid); !r) emit commandFailed(r.error());
        refresh();
    });
    anchor->setEnabled(state_ && !state_->weak.empty());
    const bool chained = data() && std::find(data()->weakChains.begin(), data()->weakChains.end(), pid) != data()->weakChains.end();
    QAction* chain = addCommandItem(menu, "pointWeakChain", [this, pid, chained] {
        auto& s = session_;
        if (auto r = api_sketch::of(s).sketchSetWeakChain(pid, !chained); !r) emit commandFailed(r.error());
        refresh();
    });
    chain->setCheckable(true);
    chain->setChecked(chained);
    chain->setEnabled(state_ && (!state_->weak.empty() || chained));
    if (const auto* pe = data() ? data()->findEntity(pid) : nullptr; pe && pe->type == sketch::EntityType::Projected)
        addCommandItem(menu, "projectionDetach", [this, pid] { detachProjections(pid); });
    if (const auto* d = data())
        for (const auto& sp : d->entities)
            if (sketch::isSplineType(sp.type)) {
                const auto it = std::find(sp.poles.begin(), sp.poles.end(), pid);
                if (it == sp.poles.end()) continue;
                QAction* del = addCommandItem(menu, "splineDeletePole", [this, id = sp.id, pid] {
                    sketch::SplineEditOp op;
                    op.kind = sketch::SplineEditOp::Kind::DeletePole;
                    op.pole = pid;
                    editSpline(id, op);
                });
                const bool end = !sp.periodic && (it == sp.poles.begin() || it + 1 == sp.poles.end());
                del->setEnabled(!end && sp.poles.size() > 2);
                break;
            }
    const auto motions = api_sketch::of(session_).sketchPointMotions(pid);
    addCommandItem(menu, "pointWiggle", [this, pid] { startWiggle(pid); })->setEnabled(motions && !motions->empty());
    menu.addSeparator();
    addCommandItem(menu, "sketchDelete", [this] { deleteSelection(); });
    bool other = false;
    if (clickHits(menuAt_).size() >= 2) addPickOther(menu, other);
    menu.exec(globalPos);
    if (other) showPickOtherList(menuAt_, globalPos);
}

void SketchEditor::projectionMenu(const std::string& id, const QPoint& globalPos) {
    if (!selection_.count(id)) selection_ = {id};
    view_.update();
    QMenu menu(&view_);
    menu.setObjectName("projectionMenu");
    addCommandItem(menu, "projectionDetach", [this, id] { detachProjections(id); });
    menu.addSeparator();
    addCommandItem(menu, "sketchDelete", [this] { deleteSelection(); });
    bool other = false;
    if (clickHits(menuAt_).size() >= 2) addPickOther(menu, other);
    menu.exec(globalPos);
    if (other) showPickOtherList(menuAt_, globalPos);
}

void SketchEditor::splineMenu(const std::string& id, const QPoint& globalPos) {
    const auto* sp = data() ? data()->findEntity(id) : nullptr;
    if (!sp) return;
    if (!selection_.count(id)) selection_ = {id};
    view_.update();
    QMenu menu(&view_);
    menu.setObjectName("splineMenu");
    const auto at = toLocal(menuAt_);
    addCommandItem(menu, "splineInsertPole", [this, id, at] {
        sketch::SplineEditOp op;
        op.kind = sketch::SplineEditOp::Kind::InsertPole;
        op.at = at.value_or(Point2::Zero());
        editSpline(id, op);
    })->setEnabled(at.has_value());
    const int degree = sp->type == sketch::EntityType::Bezier ? std::max(1, int(sp->poles.size()) - 1) : sp->degree;
    QMenu* deg = new QMenu(&menu);
    deg->setObjectName("splineDegreeMenu");
    QAction* degItem = addCommandItem(menu, "splineDegree");
    degItem->setMenu(deg);
    for (int q = 1; q <= SPLINE_MENU_MAX_DEGREE; ++q) {
        QAction* a = deg->addAction(QString::number(q));
        a->setObjectName(QString("splineDegree_%1").arg(q));
        a->setCheckable(true);
        a->setChecked(q == degree);
        connect(a, &QAction::triggered, this, [this, id, q, degree] {
            if (q == degree) return;
            sketch::SplineEditOp op;
            op.kind = sketch::SplineEditOp::Kind::SetDegree;
            op.degree = q;
            editSpline(id, op);
        });
    }
    menu.addSeparator();
    addCommandItem(menu, "sketchDelete", [this] { deleteSelection(); });
    bool other = false;
    if (clickHits(menuAt_).size() >= 2) addPickOther(menu, other);
    menu.exec(globalPos);
    if (other) showPickOtherList(menuAt_, globalPos);
}

void SketchEditor::editSpline(const std::string& id, const sketch::SplineEditOp& op) {
    const int unlinked = linkedGroupsOf({id});
    auto r = api_sketch::of(session_).sketchSplineEdit(id, op);
    if (!r) {
        emit commandFailed(r.error());
        return;
    }
    if (unlinked > 0) emit notice(text("ui.sketch.groupUnlinkedByEdit", {{"count", QString::number(unlinked)}}), true);
    if (r->shapeChanged)
        emit notice(text("ui.sketch.splineShapeChanged", {{"deviation", QString::number(r->deviation, 'g', 3)}}), true);
    else if (!r->removedConstraints.empty())
        emit notice(text("ui.sketch.splineConstraintsRemoved", {{"count", QString::number(r->removedConstraints.size())}}), true);
    selection_.clear();
    refresh();
}

void SketchEditor::detachProjections(const std::string& clicked) {
    const auto* d = data();
    if (!d) return;
    std::vector<std::string> ids{clicked};
    for (const auto& id : selection_)
        if (const auto* e = d->findEntity(id); id != clicked && e && e->type == sketch::EntityType::Projected &&
                                               !api::sketchops::isAxisProjection(*e))
            ids.push_back(id);
    if (auto r = api_sketch::of(session_).sketchDetachProjection(ids); !r) emit commandFailed(r.error());
    selection_.clear();
    refresh();
}

void SketchEditor::openToleranceBox(const std::string& cid) {
    const auto* c = dimensionConstraint(cid);
    if (!c) return;
    const SketchAnnotations an = annotations();
    const auto existing = an.dimTolerance(*c);
    const auto v = an.dimValue(*c);
    toleranceDim_ = cid;
    const auto r = an.labelRect(cid);
    const QPoint at = r ? r->bottomLeft().toPoint() + QPoint(0, 4) : QPoint(20, 20);
    toleranceBox_->editor()->setAngleLength(api_annotations::Annotations::angleSideLength(isWeak(cid) ? *displayData() : *data(), cid));
    toleranceBox_->open(at, existing.value_or(Json::object()), existing.has_value(), pmi::sizeDimension(c->type),
                        v ? std::optional<double>(std::abs(*v)) : std::nullopt, an.dimBaseText(*c), api_annotations::Annotations::angularDimension(c->type));
}

void SketchEditor::toleranceAccepted(const Json& tol) {
    auto& s = session_;
    const bool weak = isWeak(toleranceDim_);
    if (weak) {
        api::core(s).beginGroup("undo.group.dimension");
        auto sr = api_sketch::of(s).sketchStrengthen(toleranceDim_, std::nullopt, std::nullopt);
        if (!sr) {
            api::core(s).endGroup();
            emit commandFailed(sr.error());
            refresh();
            return;
        }
        refresh();
        toleranceDim_ = *sr;
        selection_ = {*sr};
    }
    struct GroupEnd {
        api::Session& s;
        bool on;
        ~GroupEnd() {
            if (on) api::core(s).endGroup();
        }
    } groupEnd{s, weak};
    const auto* c = data() ? data()->findConstraint(toleranceDim_) : nullptr;
    if (!c) return;
    Json def = {{"type", "fit"}, {"dimension", {{"sketch", feature_}, {"constraint", toleranceDim_}}}};
    for (auto it = tol.begin(); it != tol.end(); ++it) def[it.key()] = it.value();
    const auto existing = annotations().dimTolerance(*c);
    Status r = okStatus();
    if (existing) r = api_annotations::of(s).updateAnnotation((*existing)["id"].get<std::string>(), def);
    else if (auto a = api_annotations::of(s).addAnnotation(def); !a) r = a.error();
    if (!r) emit commandFailed(r.error());
    refresh();
}

void SketchEditor::toleranceRemoved() {
    const auto* c = data() ? data()->findConstraint(toleranceDim_) : nullptr;
    if (!c) return;
    if (const auto existing = annotations().dimTolerance(*c)) {
        auto& s = session_;
        if (auto r = api_annotations::of(s).deleteAnnotation((*existing)["id"].get<std::string>()); !r) emit commandFailed(r.error());
    }
    refresh();
}

double SketchEditor::pointMarkerPx(bool standalone, bool emphasized) {
    if (standalone) return emphasized ? SK_STANDALONE_POINT_PX + 2 : SK_STANDALONE_POINT_PX;
    return emphasized ? VERTEX_SELECTED_PX : SK_POINT_PX;
}

double SketchEditor::pointMarkerPx(const std::string& pointId) const {
    const auto* d = data();
    const auto* e = d ? d->findEntity(pointId) : nullptr;
    if (!e || e->type != sketch::EntityType::Point) return 0;
    for (const auto& o : d->entities)
        if (o.center == pointId) return 0;
    const bool emph = selection_.count(pointId) || hover_.id == pointId || hoveredReference(pointId) ||
                      std::find(picked_.begin(), picked_.end(), pointId) != picked_.end();
    return pointMarkerPx(!api::sketchops::ownedPoints(*d).count(pointId), emph);
}

QString SketchEditor::dimensionText(const std::string& constraintId) const {
    const auto* c = displayData() ? displayData()->findConstraint(constraintId) : nullptr;
    return c ? annotations().dimText(*c) : QString();
}

QString SketchEditor::toolTipAt(const QPoint& at) const {
    if (!state_ || !data()) return {};
    const Hit h = hitAt(QPointF(at));
    if (h.kind != Hit::Kind::Label) return {};
    if (isWeak(h.id)) return text("ui.weak.tooltip");
    const auto* c = data()->findConstraint(h.id);
    if (!c || !sketch::isDimensionType(c->type)) return {};
    QStringList lines{"D" + QString::fromStdString(c->id.substr(1))};
    if (c->value) lines << QString::fromStdString(*c->value);
    const SketchAnnotations an = annotations();
    if (const auto t = an.dimTolerance(*c)) {
        if (pmi::angleClassFit(*t)) {
            lines << txt("ui.sketch.tolerance2") + an.toleranceSuffix(*c).trimmed();
        } else if (t->contains("field")) {
            const std::string field = (*t)["field"].get<std::string>();
            const auto v = an.dimValue(*c);
            const auto d = api_annotations::Annotations::fitDeviations(field, v ? std::abs(*v) : 0.0);
            if (d)
                lines << QString(txt("ui.sketch.toleranceNNN"))
                             .arg(QString::fromStdString(field), QString::fromStdString(pmi::formatDeviation(d->upper)),
                                  QString::fromStdString(pmi::formatDeviation(d->lower)));
            else
                lines << txt("ui.sketch.tolerance2") + errorText(d.error());
        } else {
            lines << QString(txt("ui.sketch.toleranceNN"))
                         .arg(QString::fromStdString(pmi::formatDeviation((*t)["upper"].get<double>())),
                              QString::fromStdString(pmi::formatDeviation((*t)["lower"].get<double>())));
        }
    }
    return lines.join(QChar('\n'));
}

bool SketchEditor::mousePress(QMouseEvent* e) {
    if (isWiggling()) {
        stopWiggle();
        return true;
    }
    if (underlayPick_ && e->button() == Qt::LeftButton) {
        underlayPressTaken_ = underlayPointPress(e->position());
        if (underlayPressTaken_) return true;
    }
    struct SelectionWatch {
        SketchEditor* e;
        std::vector<std::string> before;
        ~SelectionWatch() {
            if (std::vector<std::string>(e->selection_.begin(), e->selection_.end()) != before) emit e->statusChanged();
        }
    } selectionWatch{this, std::vector<std::string>(selection_.begin(), selection_.end())};
    if (state_ && e->button() == Qt::RightButton && sketchToolTraits(tool_).selectActions) {
        const Hit h = hitAt(e->position());
        menuAt_ = e->position();
        if (h.kind == Hit::Kind::Label) {
            if (const auto* c = dimensionConstraint(h.id))
                dimensionMenu(c->id, e->globalPosition().toPoint());
            else if (clickHits(menuAt_).size() >= 2) {
                QMenu menu(&view_);
                menu.setObjectName("viewPickMenu");
                bool other = false;
                addPickOther(menu, other);
                menu.exec(e->globalPosition().toPoint());
                if (other) showPickOtherList(menuAt_, e->globalPosition().toPoint());
            }
            return true;
        }
        if (h.kind == Hit::Kind::Curve && data()->findEntity(h.id) && sketch::isFormulaCurve(*data()->findEntity(h.id))) {
            formulaCurveMenu(h.id, e->globalPosition().toPoint());
            return true;
        }
        if (h.kind == Hit::Kind::Point && data()->findEntity(h.id)) {
            pointMenu(h.id, e->globalPosition().toPoint());
            return true;
        }
        if (const auto* se = h.kind == Hit::Kind::Curve ? data()->findEntity(h.id) : nullptr; se && sketch::isSplineType(se->type)) {
            splineMenu(h.id, e->globalPosition().toPoint());
            return true;
        }
        if (const auto* pe = h.kind == Hit::Kind::Curve ? data()->findEntity(h.id) : nullptr;
            pe && pe->type == sketch::EntityType::Projected && !api::sketchops::isAxisProjection(*pe)) {
            projectionMenu(h.id, e->globalPosition().toPoint());
            return true;
        }
        if (clickHits(menuAt_).size() >= 2) {
            QMenu menu(&view_);
            menu.setObjectName("viewPickMenu");
            bool other = false;
            addPickOther(menu, other);
            menu.exec(e->globalPosition().toPoint());
            if (other) showPickOtherList(menuAt_, e->globalPosition().toPoint());
            return true;
        }
        return false;
    }
    if (!state_ || e->button() != Qt::LeftButton) return false;
    cursor_ = e->position();
    ctrlHeld_ = e->modifiers() & Qt::ControlModifier;
    const bool suppress = ctrlHeld_;
    if (isDrawingTool(tool_) && clicks_.empty() && chainEndPoint_.empty()) {
        const Hit h = hitAt(cursor_);
        const auto* c = h.kind != Hit::Kind::Label ? nullptr : isWeak(h.id) ? displayData()->findConstraint(h.id) : data()->findConstraint(h.id);
        const bool ofLast = c && std::any_of(c->refs.begin(), c->refs.end(), [&](const std::string& r) { return lastDrawn_.count(r) > 0; });
        if (c && ofLast && sketch::isDimensionType(c->type)) {
            const std::string id = c->id;
            setTool(Tool::Select);
            if (isWeak(id)) strengthenWeak(id);
            else openInlineEdit(id);
            view_.update();
            return true;
        }
    }
    switch (tool_) {
        case Tool::Point: clickPoint(cursor_, suppress); break;
        case Tool::Text: clickText(cursor_, suppress); break;
        case Tool::Line: clickLine(cursor_, suppress); break;
        case Tool::Rectangle: clickRectangle(cursor_, suppress); break;
        case Tool::Circle: clickCircle(cursor_, suppress); break;
        case Tool::Arc3: clickArc3(cursor_, suppress); break;
        case Tool::CenterRectangle: clickCenterRectangle(cursor_, suppress); break;
        case Tool::Polygon: clickPolygon(cursor_, suppress); break;
        case Tool::Circle3: clickCircle3(cursor_, suppress); break;
        case Tool::Ellipse: clickEllipse(cursor_, suppress); break;
        case Tool::EllipseArc: clickEllipseArc(cursor_, suppress); break;
        case Tool::SplineControl:
        case Tool::SplineThrough: clickSpline(cursor_, suppress); break;
        case Tool::Star: clickStar(cursor_, suppress); break;
        case Tool::Slot: clickSlot(cursor_, suppress); break;
        case Tool::ArcCenter: clickArcCenter(cursor_, suppress); break;
        case Tool::TangentArc: clickTangentArc(cursor_, suppress); break;
        case Tool::Dimension:
            if (picked_.empty())
                if (const Hit h = toolTargetAt(cursor_).hit;
                    h.kind == Hit::Kind::Label && (isWeak(h.id) || (data() && data()->findConstraint(h.id)))) {
                    pressed_ = true;
                    pressPos_ = cursor_;
                    pressHit_ = h;
                    break;
                }
            clickDimension(cursor_);
            break;
        case Tool::Constraint: clickConstraint(cursor_); break;
        case Tool::Trim:
            trimPress_ = true;
            trimPath_ = {cursor_};
            break;
        case Tool::Corner: clickCorner2(cursor_); break;
        case Tool::Extend: clickExtend(cursor_); break;
        case Tool::Split: clickSplit(cursor_); break;
        case Tool::Mirror: clickMirror(cursor_); break;
        case Tool::Move:
        case Tool::Rotate:
        case Tool::Copy:
        case Tool::Scale: clickTransform(cursor_); break;
        case Tool::PatternCircular: sourcePick_ ? clickSource(cursor_) : clickPatternCenter(cursor_); break;
        case Tool::PatternLinear: sourcePick_ ? clickSource(cursor_) : clickPatternLine(cursor_); break;
        case Tool::Offset: clickOffset(cursor_); break;
        case Tool::SketchFillet:
        case Tool::SketchChamfer: clickCorner(cursor_); break;
        case Tool::Project: clickProject(cursor_); break;
        case Tool::Construction:
            if (clickConstructionMode(cursor_)) break;
            [[fallthrough]];
        case Tool::Select:
            pressed_ = true;
            pressPos_ = cursor_;
            pressHit_ = hitAt(cursor_);
            break;
    }
    dismissedHints_.clear();
    updateClickPreview();
    view_.update();
    return true;
}

bool SketchEditor::mouseMove(QMouseEvent* e) {
    if (!state_) return false;
    cursor_ = e->position();
    cursorValid_ = true;
    ctrlHeld_ = e->modifiers() & Qt::ControlModifier;
    if (tool_ == Tool::Trim && trimPress_ && (e->buttons() & Qt::LeftButton)) {
        trimPath_.push_back(cursor_);
        view_.update();
    }
    if (tool_ == Tool::Dimension && !picked_.empty() && (cursor_ - dimPreviewAt_).manhattanLength() > DIM_PREVIEW_MOVE_PX) {
        const bool shown = dimPreview_.has_value();
        restartDimensionPreview();
        if (shown) view_.update();
    }
    const bool selectActions = sketchToolTraits(tool_).selectActions;
    if (selectActions && pressed_ && !dragging_ && pressHit_.kind != Hit::Kind::None &&
        pressHit_.kind != Hit::Kind::Label && (cursor_ - pressPos_).manhattanLength() > DRAG_THRESHOLD_PX) {
        const auto grab = toLocal(pressPos_).value_or(Point2::Zero());
        if (api_sketch::of(session_).sketchDragBegin(pressHit_.id, grab).ok()) {
            dragging_ = true;
            beginDragSnaps(pressHit_.id, grab);
        }
    }
    if ((selectActions || tool_ == Tool::Dimension) && pressed_ && labelDrag_.empty() && pressHit_.kind == Hit::Kind::Label &&
        (cursor_ - pressPos_).manhattanLength() > DRAG_THRESHOLD_PX)
        if (const auto* c = isWeak(pressHit_.id) ? displayData()->findConstraint(pressHit_.id) : data() ? data()->findConstraint(pressHit_.id) : nullptr;
            c && sketch::isDimensionType(c->type))
            if (const auto from = toLocal(annotations().labelPos(*c))) labelDrag_ = c->id, labelDragFrom_ = *from, labelDragAt_ = *from;
    if (!labelDrag_.empty()) {
        if (const auto a = toLocal(pressPos_), b = toLocal(cursor_); a && b) labelDragAt_ = labelDragFrom_ + (*b - *a);
        view_.update();
        return true;
    }
    if (selectActions && pressed_ && glyphDrag_.empty() && pressHit_.kind == Hit::Kind::Label && !isWeak(pressHit_.id) &&
        (cursor_ - pressPos_).manhattanLength() > DRAG_THRESHOLD_PX)
        if (const auto* c = data() ? data()->findConstraint(pressHit_.id) : nullptr;
            c && !sketch::isDimensionType(c->type) && c->type != "coincident" && c->type != "pointOnObject" && annotations().glyphRect(c->id)) {
            glyphDragFrom_ = glyphDragAt_ = annotations().glyphOffsetOf(*c);
            glyphDrag_ = c->id;
        }
    if (!glyphDrag_.empty()) {
        if (const auto a = toLocal(pressPos_), b = toLocal(cursor_); a && b) glyphDragAt_ = glyphDragFrom_ + (*b - *a);
        view_.update();
        return true;
    }
    if (selectActions && pressed_ && !dragging_ && !boxing_ && pressHit_.kind == Hit::Kind::None &&
        (cursor_ - pressPos_).manhattanLength() > DRAG_THRESHOLD_PX)
        boxing_ = true;
    if (boxing_) {
        view_.update();
        return true;
    }
    if (dragging_) {
        if (auto lp = toLocal(cursor_)) {
            Point2 target = dragSnapTarget(*lp, ctrlHeld_);
            dragEqualFrom_ = target;
            dragEqual_ = ctrlHeld_ ? std::nullopt : dragEqualOf(target, false);
            if (dragEqual_ && (dragSnapPoint_.empty() || dragSnap_.kind == Snap::Kind::None)) target = dragEqual_->target;
            auto r = api_sketch::of(session_).sketchDragUpdate(target);
            if (r) dragState_ = *r;
        }
        view_.update();
        return true;
    }
    if (tool_ == Tool::ArcCenter && clicks_.size() == 2) {
        if (auto lp = toLocal(cursor_)) {
            const double a = angleOf(clicks_[0], *lp);
            if (lastArcAngle_) {
                double d = a - *lastArcAngle_;
                while (d > PI) d -= 2 * PI;
                while (d < -PI) d += 2 * PI;
                arcSweep_ += d;
            }
            lastArcAngle_ = a;
        }
    }
    if (isDrawingTool(tool_)) hoverSnap_ = hoverSnapAt(cursor_, ctrlHeld_, dismissedHints_.keys());
    if (tabPick_ && (cursor_.toPoint() - tabPick_->pos).manhattanLength() > PICK_CYCLE_SAME_POINT_PX) tabPick_.reset();
    hover_ = tabPick_ ? tabPick_->cands[size_t(tabPick_->index)] : hitAt(cursor_);
    updateFreedom();
    if (sketchToolTraits(tool_).targetPreview && targetSpec()) {
        const ToolTarget t = toolTargetAt(cursor_);
        if (t.view.kind != toolHover_.view.kind || t.view.name != toolHover_.view.name) view_.setHover(t.view);
        toolHover_ = t;
    } else if (toolHover_.hit.kind != Hit::Kind::None) {
        if (toolHover_.view.kind != PickTarget::Kind::None) view_.setHover({});
        toolHover_ = {};
    }
    if (!clock_.isValid()) clock_.start();
    const auto* dd = data();
    const auto* he = hover_.kind == Hit::Kind::Curve && dd ? dd->findEntity(hover_.id) : nullptr;
    if (he && he->type == sketch::EntityType::Line) {
        if (hoverLine_ != he->id) hoverLine_ = he->id, hoverLineSince_ = clock_.elapsed();
        else if (tool_ != Tool::Select && clock_.elapsed() - hoverLineSince_ >= WAKE_HOVER_MS) wokenLine_ = hoverLine_;
    } else {
        hoverLine_.clear();
    }
    updateTrimPreview();
    updateExtendPreview();
    if (!dismissedHints_.empty()) {
        const auto before = dismissedHints_.keys();
        dismissedHints_.retain(shownHintKeys(true));
        if (before != dismissedHints_.keys() && isDrawingTool(tool_)) hoverSnap_ = hoverSnapAt(cursor_, ctrlHeld_, dismissedHints_.keys());
    }
    updateClickPreview();
    view_.update();
    return true;
}

bool SketchEditor::mouseRelease(QMouseEvent* e) {
    if (underlayPressTaken_) {
        underlayPressTaken_ = false;
        return true;
    }
    if (!state_ || e->button() != Qt::LeftButton) return false;
    struct SelectionWatch {
        SketchEditor* e;
        std::vector<std::string> before;
        ~SelectionWatch() {
            if (std::vector<std::string>(e->selection_.begin(), e->selection_.end()) != before) emit e->statusChanged();
        }
    } selectionWatch{this, std::vector<std::string>(selection_.begin(), selection_.end())};
    if (tool_ == Tool::Trim && trimPress_) {
        trimPress_ = false;
        const std::vector<QPointF> path = std::move(trimPath_);
        trimPath_.clear();
        double len = 0;
        for (size_t i = 0; i + 1 < path.size(); ++i) len += (path[i + 1] - path[i]).manhattanLength();
        if (len <= DRAG_THRESHOLD_PX) {
            clickTrim(path.front());
        } else {
            std::vector<Point2> local;
            for (const auto& q : path)
                if (const auto lp = toLocal(q)) local.push_back(*lp);
            const size_t groupsBefore = data() ? data()->groups.size() : 0;
            auto r = api_sketch::of(session_).sketchTrimPath(local);
            const int unlinked = r && data() && data()->groups.size() < groupsBefore ? int(groupsBefore - data()->groups.size()) : 0;
            if (!r) {
                if (r.error().code != "SKETCH_TRIM_NOTHING") emit commandFailed(r.error());
            } else {
                if (unlinked > 0) emit notice(text("ui.sketch.groupUnlinkedByEdit", {{"count", QString::number(unlinked)}}), true);
                if (!r->removedConstraints.empty())
                    emit notice(text("ui.trim.removedConstraints", {{"count", QString::number(r->removedConstraints.size())}}), true);
            }
            updateTrimPreview();
        }
        view_.update();
        return true;
    }
    if (!glyphDrag_.empty()) {
        const std::string cid = glyphDrag_;
        const Point2 off = glyphDragAt_;
        glyphDrag_.clear();
        pressed_ = false;
        auto& s = session_;
        api::core(s).beginGroup("undo.glyphMoved");
        auto r = api_sketch::of(s).sketchUpdate(Json::array({{{"id", cid}, {"glyphOffset", Json::array({off.x(), off.y()})}}}));
        api::core(s).endGroup();
        if (!r) emit commandFailed(r.error());
        refresh();
        return true;
    }
    if (!labelDrag_.empty()) {
        const std::string cid = labelDrag_;
        Point2 at = labelDragAt_;
        if (const auto* c = isWeak(cid) ? displayData()->findConstraint(cid) : data() ? data()->findConstraint(cid) : nullptr)
            at = annotations().clampLabel(*c, at);
        labelDrag_.clear();
        pressed_ = false;
        if (isWeak(cid)) {
            auto r = api_sketch::of(session_).sketchStrengthen(cid, std::nullopt, at);
            if (!r) emit commandFailed(r.error());
            refresh();
            return true;
        }
        const auto* c = data() ? data()->findConstraint(cid) : nullptr;
        const auto off = c ? api::sketchops::labelOffsetFor(dataWithProjections(), state_->result.state, *c, at) : std::nullopt;
        if (!off) return true;
        auto r = api_sketch::of(session_).sketchUpdate(Json::array({{{"id", cid}, {"labelOffset", Json::array({(*off)[0], (*off)[1]})}}}));
        if (!r) emit commandFailed(r.error());
        refresh();
        return true;
    }
    if (dragging_) {
        endDrag();
        return true;
    }
    if (boxing_) {
        cursor_ = e->position();
        finishBox(e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier));
        return true;
    }
    if (tool_ == Tool::Dimension && pressed_) {
        pressed_ = false;
        clickDimension(pressPos_);
        view_.update();
        return true;
    }
    if (sketchToolTraits(tool_).selectActions && pressed_) {
        pressed_ = false;
        const bool add = e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier), alt = e->modifiers() & Qt::AltModifier;
        std::optional<Hit> replaced;
        if (const auto taken = takeTabPick(e->position().toPoint())) {
            pressHit_ = *taken;
        } else {
            const QPoint at = e->position().toPoint();
            std::vector<Hit> c = clickHits(e->position());
            const bool same = cycle_.samePoint(at, c) && cycleSelection_ == std::vector<std::string>(selection_.begin(), selection_.end());
            const auto st = cycle_.click(at, std::move(c), same && ((!add && !alt) || alt), alt);
            if (st.cycled) {
                pressHit_ = *st.pick;
                if (add) replaced = st.previous;
                emit hint(text("ui.sel.cycle", {{"name", hitCaption(pressHit_)}, {"k", QString::number(st.index + 1)}, {"n", QString::number(st.count)}}));
            }
        }
        if (pressHit_.kind == Hit::Kind::Label && isWeak(pressHit_.id)) {
            const auto* c = displayData()->findConstraint(pressHit_.id);
            if (!(c && sketch::isDimensionType(c->type))) {
                strengthenWeak(pressHit_.id);
                view_.update();
                return true;
            }
        }
        if (pressHit_.kind == Hit::Kind::None) {
            if (!add) selection_.clear();
        } else if (add) {
            if (replaced && replaced->id != pressHit_.id) {
                selection_.erase(replaced->id);
                selection_.insert(pressHit_.id);
            } else if (!selection_.erase(pressHit_.id)) selection_.insert(pressHit_.id);
        } else {
            selection_ = {pressHit_.id};
        }
        cycleSelection_.assign(selection_.begin(), selection_.end());
        view_.update();
        emit statusChanged();
        emit selectionPicked(e->position());
    }
    return true;
}

std::vector<Hit> SketchEditor::clickHits(const QPointF& at) const { return app::hitsAt(geo(), annotations(), at); }

bool SketchEditor::tabPick(const QPoint& at, bool back) {
    if (!state_ || !sketchToolTraits(tool_).selectActions || pressed_ || dragging_ || boxing_) return false;
    if (!tabPick_ || (at - tabPick_->pos).manhattanLength() > PICK_CYCLE_SAME_POINT_PX) {
        std::vector<Hit> c = clickHits(at);
        if (c.empty()) {
            dropTabPick();
            return false;
        }
        tabPick_ = TabPick{at, std::move(c), 0};
    }
    TabPick& t = *tabPick_;
    const int n = int(t.cands.size());
    t.index = tabStep(t.index, n, back);
    hover_ = t.cands[size_t(t.index)];
    emit hint(text("ui.sel.tabCycle", {{"name", hitCaption(hover_)}, {"k", QString::number(t.index + 1)}, {"n", QString::number(n)}}));
    view_.update();
    return true;
}

std::optional<Hit> SketchEditor::takeTabPick(const QPoint& at) {
    if (!tabPick_) return std::nullopt;
    const TabPick t = *tabPick_;
    tabPick_.reset();
    if ((at - t.pos).manhattanLength() > PICK_CYCLE_SAME_POINT_PX) return std::nullopt;
    cycle_.chose(at, t.cands, t.index);
    return t.cands[size_t(t.index)];
}

void SketchEditor::dropTabPick() {
    if (!tabPick_) return;
    tabPick_.reset();
    hover_ = cursorValid_ ? hitAt(cursor_) : Hit{};
    view_.update();
}

QString SketchEditor::hitCaption(const Hit& h) const {
    const auto* d = displayData();
    if (h.kind == Hit::Kind::Label) {
        const auto* c = d ? d->findConstraint(h.id) : nullptr;
        if (c && sketch::isDimensionType(c->type)) return text("ui.sel.sketchDimension", {{"name", "D" + QString::fromStdString(c->id.substr(1))}});
        return text("ui.sel.sketchConstraint", {{"name", c ? constraintSymbol(QString::fromStdString(c->type)) : QString::fromStdString(h.id)}});
    }
    if (h.id == "origin") return objectCaption(session_, "origin", CaptionStyle::List);
    return objectCaption(session_, feature_ + ":" + h.id, CaptionStyle::List);
}

void SketchEditor::addPickOther(QMenu& menu, bool& chosen) const {
    menu.addSeparator();
    addCommandItem(menu, "actionPickOther", [&chosen] { chosen = true; });
}

void SketchEditor::showPickOtherList(const QPointF& at, const QPoint& globalPos) {
    const std::vector<Hit> c = clickHits(at);
    if (c.empty()) return;
    QMenu list(&view_);
    list.setObjectName("pickOtherMenu");
    std::map<QAction*, Hit> of;
    for (const auto& h : c) of[list.addAction(hitCaption(h))] = h;
    connect(&list, &QMenu::hovered, this, [this, &of](QAction* a) {
        if (const auto it = of.find(a); it != of.end()) hover_ = it->second, view_.update();
    });
    QAction* chosen = list.exec(globalPos);
    hover_ = {};
    view_.update();
    if (!chosen || !of.count(chosen)) return;
    const Hit h = of[chosen];
    cycle_.chose(at.toPoint(), c, int(std::find(c.begin(), c.end(), h) - c.begin()));
    selection_ = {h.id};
    cycleSelection_.assign(selection_.begin(), selection_.end());
    view_.update();
    emit statusChanged();
    emit selectionPicked(at);
}

std::vector<std::string> SketchEditor::dimensionPicksOfSelection(Tool current, const OrderedSelection& selection) {
    if (current == Tool::Dimension) return {};
    return {selection.begin(), selection.end()};
}

void SketchEditor::startDimensionFromSelection() {
    const std::vector<std::string> picks = dimensionPicksOfSelection(tool_, selection_);
    setTool(Tool::Dimension);
    for (const auto& id : picks) {
        picked_.push_back(id);
        pickClicks_.push_back(screenPosOfEntity(id).value_or(cursor_));
    }
    selection_.clear();
    restartDimensionPreview();
}

void SketchEditor::restartDimensionPreview() {
    dimPreview_.reset();
    dimPreviewAt_ = cursor_;
    if (tool_ == Tool::Dimension && !picked_.empty()) dimPreviewTimer_->start();
    else dimPreviewTimer_->stop();
}

std::optional<SketchEditor::DimPreview> SketchEditor::computeDimensionPreview(const QPointF& at) const {
    if (tool_ != Tool::Dimension || !state_ || !cursorValid_ || inlineEdit_.isOpen()) return std::nullopt;
    const Hit h = hitAt(at);
    if (h.kind == Hit::Kind::Point || h.kind == Hit::Kind::Curve) return std::nullopt;
    if (!dimensionPlaceable(dataWithProjections(), picked_)) return std::nullopt;
    auto sd = std::make_shared<sketch::SketchData>(dataWithProjections());
    std::vector<std::string> picks = picked_;
    std::vector<std::string> temps;
    for (auto& id : picks) {
        if (id.rfind("srce:", 0) != 0 && id.rfind("srcv:", 0) != 0) continue;
        const std::string source = id.substr(5);
        std::string found;
        for (const auto& en : sd->entities)
            if (en.type == sketch::EntityType::Projected && en.source == source) found = en.id;
        if (found.empty()) {
            sketch::Entity e;
            e.id = "preview:" + std::to_string(temps.size() + 1);
            e.type = sketch::EntityType::Projected;
            e.source = source;
            e.construction = true;
            sd->entities.push_back(e);
            temps.push_back(e.id);
            found = e.id;
        }
        id = found;
    }
    std::shared_ptr<api::SketchState> st;
    if (!temps.empty()) {
        std::vector<std::string> sources;
        for (const auto& t : temps) sources.push_back(sd->findEntity(t)->source);
        auto pr = api_sketch::of(session_).projectionPreview(feature_, sources);
        if (!pr) return std::nullopt;
        st = std::make_shared<api::SketchState>(*state_);
        for (size_t i = 0; i < temps.size(); ++i) {
            if (!(*pr)[i]) return std::nullopt;
            const sketch::Projection& g = *(*pr)[i];
            sd->projections[temps[i]] = g;
            if (g.kind == sketch::Projection::Kind::Point) st->result.state.points[temps[i]] = Point2(g.px, g.py);
        }
        st->projections = sd->projections;
    }
    const SketchGeometry g(sd.get(), st ? st.get() : &*state_, st ? st.get() : &*state_, view_.camera());
    auto posOf = [&](const std::string& id) { return g.pointPos(id); };
    auto view = [&](const Point2& p) {
        const QPointF q = toScreen(p);
        return Point2(q.x(), q.y());
    };
    const auto kind = api::sketchops::dimensionKind(*sd, posOf, picks, Point2(at.x(), at.y()), view, PARALLEL_DIM_TOL_DEG);
    if (!kind) return std::nullopt;
    const auto lbl = toLocal(at);
    if (!lbl) return std::nullopt;
    const auto plan = api::sketchops::dimensionFor(*sd, posOf, state_->result.state.radii, picks, *kind, *lbl);
    if (!plan) return std::nullopt;
    DimPreview pv;
    if (st) pv.data = sd, pv.state = st;
    pv.c.id = "preview";
    pv.c.type = *kind;
    pv.c.refs = plan->refs;
    const bool signedKind = *kind == "distanceX" || *kind == "distanceY";
    pv.c.value = plan->angle ? angleText(plan->value)
                 : plan->number ? plainNumber(plan->value).toStdString()
                                : lengthText(signedKind ? plan->value : std::abs(plan->value));
    pv.c.driving = true;
    if (!plan->arc.empty()) pv.c.arc = plan->arc;
    if (plan->side != 0) {
        sketch::Branch br;
        br.side = plan->side;
        pv.c.branch = br;
    }
    pv.label = at;
    return pv;
}

void SketchEditor::toggleDriven(const std::string& cid) {
    const auto* d = data();
    const auto* c = d ? d->findConstraint(cid) : nullptr;
    if (!c) return;
    const bool driving = c->driving.value_or(true);
    auto& s = session_;
    api::core(s).beginGroup("undo.group.dimension");
    auto r = api_sketch::of(s).sketchUpdate(Json::array({{{"id", cid}, {"driving", !driving}}}));
    api::core(s).endGroup();
    if (!r) emit commandFailed(r.error());
    refresh();
}

const sketch::Constraint* SketchEditor::dimensionConstraint(const std::string& cid) const {
    const auto* d = isWeak(cid) ? displayData() : data();
    const auto* c = d ? d->findConstraint(cid) : nullptr;
    return c && sketch::isDimensionType(c->type) ? c : nullptr;
}

bool SketchEditor::diametralApplicable(const std::string& cid) const {
    const auto* c = dimensionConstraint(cid);
    if (!c || !state_) return false;
    std::vector<api::sketchops::DiametralAxis> axes;
    const auto docPtr = api::core(session_).document().document;
    const auto& pts = state_->result.state.points;
    for (const auto& f : docPtr->active().features()) {
        const auto* rv = f && !f->suppressed() ? f->revolve() : nullptr;
        if (!rv || rv->sketch() != feature_) continue;
        if (const auto* l = data() ? data()->findEntity(rv->axisSketchLine()) : nullptr; l && l->type == sketch::EntityType::Line) {
            const auto a = pts.find(l->p1), b = pts.find(l->p2);
            if (a != pts.end() && b != pts.end()) axes.push_back({a->second, Point2(b->second - a->second)});
        } else if (!rv->axisFeature().empty()) {
            if (const auto g = api_geometry::of(session_).referenceGeometry(api::StateRef::final())) {
                if (const auto ax = g->axes.find(rv->axisFeature()); ax != g->axes.end()) {
                    const Vec3 n = state_->frame.normal;
                    if (std::abs(ax->second.dir.dot(n)) <= 1e-6 && std::abs((ax->second.point - state_->frame.origin).dot(n)) <= 1e-6) {
                        const Point2 o = state_->frame.toLocal(ax->second.point);
                        axes.push_back({o, Point2(state_->frame.toLocal(Point3(ax->second.point + ax->second.dir)) - o)});
                    }
                }
            }
        } else if (rv->axisDatum().size() == 6 && rv->axisDatum().rfind("axis:", 0) == 0) {
            const char k = rv->axisDatum()[5];
            const Vec3 dir = k == 'x' ? Vec3::UnitX() : k == 'y' ? Vec3::UnitY() : Vec3::UnitZ();
            const Point2 o = state_->frame.toLocal(Point3::Zero()), e = state_->frame.toLocal(Point3(dir));
            if ((e - o).norm() > 0.5) axes.push_back({o, Point2(e - o)});
        }
    }
    return api::sketchops::diametralApplicable(dataWithProjections(), state_->result.state, *c, axes);
}

void SketchEditor::toggleDiametral(const std::string& cid) {
    if (inlineEdit_.isOpen() && !inlineEdit_.finish(true)) return;
    const auto* c = dimensionConstraint(cid);
    if (!c || !diametralApplicable(cid)) return;
    const bool to = !c->diametral;
    auto& s = session_;
    api::core(s).beginGroup("undo.group.dimension");
    std::string id = cid;
    if (isWeak(cid)) {
        auto sr = api_sketch::of(s).sketchStrengthen(cid, std::nullopt, std::nullopt);
        if (!sr) {
            api::core(s).endGroup();
            emit commandFailed(sr.error());
            refresh();
            return;
        }
        id = *sr;
        if (selection_.erase(cid)) selection_.insert(id);
    }
    auto r = api_sketch::of(s).sketchUpdate(Json::array({{{"id", id}, {"diametral", to}}}));
    api::core(s).endGroup();
    if (!r) emit commandFailed(r.error());
    refresh();
}

void SketchEditor::finishBox(bool add) {
    boxing_ = false;
    pressed_ = false;
    const Point2 c0(pressPos_.x(), pressPos_.y()), c1(cursor_.x(), cursor_.y());
    const bool window = cursor_.x() >= pressPos_.x();
    if (!add) selection_.clear();
    const auto g = geo();
    if (const auto* d = data())
        for (const auto& e : d->entities) {
            const auto pl = g.screenPolyline(e);
            if (pl.empty()) continue;
            if (window ? snap::polylineInside(pl, c0, c1) : snap::polylineTouches(pl, c0, c1)) selection_.insert(e.id);
        }
    view_.update();
    emit statusChanged();
    emit selectionPicked(cursor_);
}

bool SketchEditor::mouseDoubleClick(QMouseEvent* e) {
    if (!state_) return false;
    const Hit h = hitAt(e->position());
    if (h.kind == Hit::Kind::Label && isWeak(h.id)) {
        if (tool_ != Tool::Select && tool_ != Tool::Dimension && clicks_.size() == 1 && chainEndPoint_.empty()) clicks_.clear(), clickSnaps_.clear();
        strengthenWeak(h.id);
        return true;
    }
    if (h.kind == Hit::Kind::Label)
        if (const auto* c = data()->findConstraint(h.id); c && sketch::isDimensionType(c->type)) {
            if (tool_ != Tool::Select && tool_ != Tool::Dimension && clicks_.size() == 1 && chainEndPoint_.empty()) clicks_.clear(), clickSnaps_.clear();
            if (tool_ == Tool::Dimension) picked_.clear(), pickClicks_.clear(), dimPreview_.reset();
            openInlineEdit(h.id);
            return true;
        }
    if (sketchToolTraits(tool_).selectActions && h.kind == Hit::Kind::Label)
        if (const auto* c = data()->findConstraint(h.id); c && !sketch::isDimensionType(c->type) && c->glyphOffset) {
            auto& s = session_;
            api::core(s).beginGroup("undo.glyphReset");
            auto r = api_sketch::of(s).sketchUpdate(Json::array({{{"id", h.id}, {"glyphOffset", nullptr}}}));
            api::core(s).endGroup();
            if (!r) emit commandFailed(r.error());
            refresh();
            return true;
        }
    if (sketchToolTraits(tool_).selectActions && h.kind == Hit::Kind::Label) return true;
    const auto editable = [&] {
        const auto& tr = sketchToolTraits(tool_);
        if (tool_ == Tool::Construction) return h.kind != Hit::Kind::Curve;
        if (tr.selectActions) return true;
        if (tr.draws) return clicks_.size() <= 1 && chainEndPoint_.empty();
        return tr.gathers;
    };
    const auto dropFirstClick = [&] {
        if (sketchToolTraits(tool_).draws) clicks_.clear(), clickSnaps_.clear();
        if (tool_ == Tool::Dimension) picked_.clear(), pickClicks_.clear(), dimPreview_.reset();
        if (tool_ == Tool::Constraint) selection_.erase(h.id);
    };
    const bool editMode = editable() && (h.kind == Hit::Kind::Curve || h.kind == Hit::Kind::Point);
    if (editMode && h.kind == Hit::Kind::Curve)
        if (const auto* te = data()->findEntity(h.id); te && te->type == sketch::EntityType::Text) {
            dropFirstClick();
            textEditing_ = te->id;
            textBox_->open(e->position().toPoint(), {te->text, te->font, te->height, te->angle, te->styles, te->align, te->kerning, te->styleFiles, te->exactCurves, te->fallbackFonts});
            return true;
        }
    if (editMode && data()->groupOfMember(h.id)) {
        const auto* g = data()->groupOfMember(h.id);
        if (g->type == "polygon" || g->type == "star" || g->type == "slot") {
            dropFirstClick();
            if (openPrimitiveBox(h.id, e->position())) return true;
        }
    }
    if (editMode)
        if (const auto* g = data()->groupOfMember(h.id); g && g->type == "offset") {
            dropFirstClick();
            startOffsetEdit(g->id, e->position());
            return true;
        }
    if (editMode)
        if (const auto* g = data()->groupOfMember(h.id); g && (g->type == "linearPattern" || g->type == "circularPattern")) {
            dropFirstClick();
            PatternBoxValues v;
            v.circular = g->type == "circularPattern";
            auto num = [&](const char* k, int def) {
                const auto it = g->params.find(k);
                if (it == g->params.end()) return QString::number(def);
                return it->second.kind == sketch::GroupParam::Kind::Text ? QString::fromStdString(it->second.text)
                                                                         : QString::number(int(it->second.number));
            };
            auto txt = [&](const char* k) {
                const auto it = g->params.find(k);
                return it == g->params.end() ? QString() : QString::fromStdString(it->second.text);
            };
            v.count1 = num("count1", 2), v.count2 = num("count2", 1), v.count = num("count", 2);
            v.step1 = txt("step1"), v.angle1 = txt("angle1"), v.step2 = txt("step2"), v.angle2 = txt("angle2"), v.angle = txt("angle");
            v.center = txt("center").toStdString();
            v.line = txt("line").toStdString();
            v.line2 = txt("line2").toStdString();
            const std::string gid = g->id;
            setTool(v.circular ? Tool::PatternCircular : Tool::PatternLinear);
            pending_ = data()->findGroup(gid)->sources;
            cursor_ = e->position();
            openPatternBox(v, gid);
            return true;
        }
    if (tool_ == Tool::Line && !clicks_.empty()) {
        resetToolState();
        return true;
    }
    if ((tool_ == Tool::SplineControl || tool_ == Tool::SplineThrough) && !clicks_.empty()) {
        finishSpline(false);
        return true;
    }
    return mousePress(e);
}

void SketchEditor::openDrawInput(const QString& first, std::optional<expr::Dim> dim, bool selectAll) {
    drawEdit_.open(first, dim, cursor_, selectAll);
    if (QLineEdit* in = drawInput())
        connect(in, &QLineEdit::textChanged, this, [this] {
            updateClickPreview();
            view_.update();
        });
    updateClickPreview();
}

void SketchEditor::startMirror() {
    std::vector<std::string> sel(selection_.begin(), selection_.end());
    if (sel.empty()) {
        startSourcePick(Tool::Mirror);
        return;
    }
    setTool(Tool::Mirror);
    pending_ = sel;
    for (const auto& id : sel) selection_.insert(id);
    emit hint(txt("ui.sketch.selectAnAxisSketchLine"));
    view_.update();
}

void SketchEditor::startSourcePick(Tool t) {
    setTool(t);
    selection_.clear();
    sourcePick_ = true;
    toolHint_ = txt("ui.sketch.pickSources");
    emit hint(toolHint_);
    emit statusChanged();
    view_.update();
}

void SketchEditor::clickSource(const QPointF& s) {
    const Hit h = toolTargetAt(s).hit;
    const auto* d = data();
    const auto* e = d && (h.kind == Hit::Kind::Point || h.kind == Hit::Kind::Curve) ? d->findEntity(h.id) : nullptr;
    if (!e) return;
    if (!selection_.erase(h.id)) selection_.insert(h.id);
    emit statusChanged();
    view_.update();
}

void SketchEditor::clickMirror(const QPointF& s) {
    if (sourcePick_) {
        clickSource(s);
        return;
    }
    const auto d = dataWithProjections();
    std::string axis;
    Point2 a, b;
    Json items = Json::array();
    const std::string id = toolTargetId(toolTargetAt(s));
    const auto* e = id.empty() ? nullptr : d.findEntity(id);
    if (e && e->type == sketch::EntityType::Line) {
        axis = e->id;
        a = Point2(d.findEntity(e->p1)->x, d.findEntity(e->p1)->y), b = Point2(d.findEntity(e->p2)->x, d.findEntity(e->p2)->y);
    } else if (e && e->type == sketch::EntityType::Projected && d.projections.count(e->id) &&
               d.projections.at(e->id).kind == sketch::Projection::Kind::Line) {
        const auto& pg = d.projections.at(e->id);
        axis = e->id, a = Point2(pg.x1, pg.y1), b = Point2(pg.x2, pg.y2);
    } else if (id.rfind("srce:", 0) == 0) {
        const std::string src = id.substr(5);
        if (const auto ln = sourceLine(src)) axis = projectionFor(items, src), a = ln->first, b = ln->second;
    }
    if (axis.empty()) {
        emit hint(txt("ui.sketch.requiredSketchLineOrAxis"));
        return;
    }
    auto batch = api::sketchops::mirror(d, pending_, axis, a, b);
    if (!batch) return;
    for (auto& it : batch->items) items.push_back(it);
    commitItems(items, "undo.group.mirror");
    setTool(Tool::Select);
}

void SketchEditor::startCornerTool(Tool t) {
    const auto* d = data();
    const std::string point = selection_.size() == 1 ? *selection_.begin() : std::string();
    const auto* e = d && !point.empty() ? d->findEntity(point) : nullptr;
    setTool(t);
    if (e && e->type == sketch::EntityType::Point) corner(e->id, toScreen(Point2(e->x, e->y)));
}

void SketchEditor::clickCorner(const QPointF& s) {
    const Hit h = hitAt(s);
    corner(h.kind == Hit::Kind::Point ? h.id : std::string(), s);
}

void SketchEditor::corner(const std::string& point, const QPointF& s) {
    const auto* d = data();
    const auto* e = d && !point.empty() ? d->findEntity(point) : nullptr;
    if (!e) {
        emit hint(text("ui.corner.notPoint"));
        return;
    }
    if (const auto f = api::sketchops::findCorner(*d, e->id); !f.problem.empty()) {
        emit commandFailed(Error(), cornerProblemText(f.problem, f.lines));
        return;
    }
    cornerPoint_ = e->id;
    clicks_ = {Point2(e->x, e->y)};
    cursor_ = s;
    const auto u = api_variables::of(session_).units();
    std::optional<double> neighbour;
    if (tool_ == Tool::SketchFillet && state_) neighbour = api::sketchops::neighborFilletRadius(*d, state_->result.state, e->id);
    openDrawInput(cornerDefaultText(neighbour, u.length), tool_ == Tool::SketchFillet ? std::optional(expr::LENGTH) : std::nullopt, true);
}

QString SketchEditor::cornerDefaultText(std::optional<double> neighbourMm, expr::LengthUnit unit) {
    return plainNumber(neighbourMm.value_or(SKETCH_FILLET_DEFAULT) / expr::lengthFactor(unit));
}

SketchEditor::TypedSizes SketchEditor::typedSizes() const {
    TypedSizes out;
    QLineEdit* in = drawInput();
    if (!in) {
        out.error = text("ui.status.tooSmall");
        return out;
    }
    const bool rect = tool_ == Tool::Rectangle || tool_ == Tool::CenterRectangle;
    QStringList fields = in->text().split(';');
    if (!rect || fields.size() > 2) fields = {in->text()};
    for (const QString& f : fields) {
        const std::string t = normalizeExprInput(f);
        auto q = api_variables::of(session_).checkExpression(t, expr::LENGTH);
        if (!q || !(q->value > 0)) {
            out.error = q ? text("ui.status.tooSmall") : errorText(q.error());
            return out;
        }
        out.texts.push_back(t), out.values.push_back(q->value);
    }
    if (rect && out.values.size() == 1) out.texts.push_back(out.texts[0]), out.values.push_back(out.values[0]);
    return out;
}

std::optional<Point2> SketchEditor::typedClickPoint(const std::vector<double>& values) const {
    if (clicks_.size() != 1 || values.empty()) return std::nullopt;
    const Point2 a = clicks_[0];
    const auto cur = toLocal(cursor_);
    Point2 dir = cur ? Point2(*cur - a) : Point2(1, 0);
    if (geom2::isZeroVec(dir)) dir = Point2(1, 0);
    const Point2 u = dir.normalized();
    switch (tool_) {
        case Tool::Line: {
            Point2 v = u;
            if (!ctrlHeld_ && cur)
                if (const DirectionSnap ds = directionSnap(a, *cur); !ds.type.empty() && !geom2::isZeroVec(Point2(ds.end - a)))
                    v = Point2(ds.end - a).normalized();
            return a + v * values[0];
        }
        case Tool::Circle: return a + Point2(values[0] / 2, 0);
        case Tool::Rectangle:
        case Tool::CenterRectangle: {
            if (values.size() < 2) return std::nullopt;
            const double sx = dir.x() < 0 ? -1 : 1, sy = dir.y() < 0 ? -1 : 1;
            const double k = tool_ == Tool::Rectangle ? 1.0 : 0.5;
            return a + Point2(sx * values[0] * k, sy * values[1] * k);
        }
        case Tool::Polygon:
        case Tool::Star: return a + u * (values[0] / 2);
        default: return std::nullopt;
    }
}

bool SketchEditor::applyDrawInput() {
    if (tool_ == Tool::Move || tool_ == Tool::Rotate || tool_ == Tool::Copy || tool_ == Tool::Scale) return applyTransformInput();
    QLineEdit* in = drawInput();
    if (in && (tool_ == Tool::SketchFillet || tool_ == Tool::SketchChamfer)) {
        const QString t = in->text().trimmed();
        auto& s = session_;
        Result<std::map<std::string, std::string>> r = std::map<std::string, std::string>{};
        int unlinked = 0;
        if (const auto* d = data()) {
            const auto corner = api::sketchops::findCorner(*d, cornerPoint_);
            unlinked = linkedGroupsOf({corner.l1, corner.l2});
        }
        if (tool_ == Tool::SketchFillet) {
            r = api_sketch::of(s).sketchFillet(cornerPoint_, normalizeExprInput(t));
        } else {
            const QStringList parts = t.split(';');
            const std::string d1 = normalizeExprInput(parts.value(0));
            QString second = parts.size() > 1 ? parts.value(1).trimmed() : parts.value(0).trimmed();
            const bool angle = second.contains(QChar(0x00B0)) || second.contains("deg");
            second.replace(QChar(0x00B0), " deg");
            r = api_sketch::of(s).sketchChamfer(cornerPoint_, d1, normalizeExprInput(second), angle);
        }
        if (!r) {
            emit commandFailed(r.error(), cornerErrorText(r.error(), api::core(s).document().document.get()));
            return false;
        }
        clicks_.clear();
        refresh();
        if (unlinked > 0) emit notice(text("ui.sketch.groupUnlinkedByEdit", {{"count", QString::number(unlinked)}}), true);
        return true;
    }
    if (in && tool_ == Tool::Offset) return applyOffsetInput();
    if (in && tool_ == Tool::Slot) return applySlotInput(in->text());
    if (!in || clicks_.size() != 1) return false;
    const bool rect = tool_ == Tool::Rectangle || tool_ == Tool::CenterRectangle;
    const TypedSizes sizes = typedSizes();
    if (!sizes.error.isEmpty()) {
        emit hint(sizes.error);
        return false;
    }
    const std::vector<std::string>& typedAll = sizes.texts;
    const std::vector<double>& values = sizes.values;
    const std::string typed = typedAll[0];
    const Point2 a = clicks_[0];
    const auto cur = toLocal(cursor_);
    Point2 dir = cur ? Point2(*cur - a) : Point2(1, 0);
    if (geom2::isZeroVec(dir)) dir = Point2(1, 0);
    const Point2 u = dir.normalized();
    auto& s = session_;
    std::set<std::string> before;
    if (const auto* d = data())
        for (const auto& en : d->entities) before.insert(en.id);
    auto created = [&](auto pred) {
        std::vector<const sketch::Entity*> out;
        if (const auto* d = data())
            for (const auto& en : d->entities)
                if (!before.count(en.id) && pred(en)) out.push_back(&en);
        return out;
    };
    Json dims = Json::array();
    auto dim = [&](const char* type, const std::string& ref, const std::string& value) {
        dims.push_back({{"type", type}, {"refs", {ref}}, {"value", value}, {"driving", true}});
    };
    if (tool_ == Tool::ArcCenter) {
        clicks_.push_back(a + u * values[0]);
        clickSnaps_.push_back(Snap{});
        arcSweep_ = 0;
        lastArcAngle_ = angleOf(clicks_[0], clicks_[1]);
        drawSize_ = typed;
        view_.update();
        return true;
    }
    const char* group = tool_ == Tool::Line ? "undo.group.line" : tool_ == Tool::Circle ? "undo.group.circle"
                        : rect ? "undo.group.rectangle" : tool_ == Tool::Polygon ? "undo.group.polygon" : "undo.group.star";
    api::core(s).beginGroup(group);
    switch (tool_) {
        case Tool::Line: {
            DirectionSnap ds;
            if (!ctrlHeld_ && cur) ds = directionSnap(a, *cur);
            clickLine(toScreen(*typedClickPoint(values)), true);
            const auto lines = created([](const sketch::Entity& e) { return e.type == sketch::EntityType::Line; });
            if (!lines.empty()) {
                const std::string id = lines.back()->id;
                dim("length", id, typed);
                auto weak = [&](Json c) {
                    c["auto"] = true;
                    dims.push_back(c);
                };
                if (ds.type == "horizontal" || ds.type == "vertical") weak(constraintItem(ds.type, {id}));
                else if (!ds.type.empty()) weak(constraintItem(ds.type, {id, ds.other}));
                if (!ds.alsoTangent.empty() && ds.alsoTangent != ds.other) weak(constraintItem("tangent", {id, ds.alsoTangent}));
            }
            break;
        }
        case Tool::Circle: {
            clickCircle(toScreen(*typedClickPoint(values)), true);
            const auto c = created([](const sketch::Entity& e) { return e.type == sketch::EntityType::Circle; });
            if (!c.empty()) dim("diameter", c.back()->id, typed);
            break;
        }
        case Tool::Rectangle:
        case Tool::CenterRectangle: {
            const Point2 corner = *typedClickPoint(values);
            if (tool_ == Tool::Rectangle) clickRectangle(toScreen(corner), true);
            else clickCenterRectangle(toScreen(corner), true);
            std::string wSide, hSide;
            for (const auto* e : created([](const sketch::Entity& e) { return e.type == sketch::EntityType::Line && !e.construction; })) {
                const Point2 d = pointPos(e->p2) - pointPos(e->p1);
                if (wSide.empty() && std::abs(d.y()) < 1e-9 * std::max(1.0, d.norm())) wSide = e->id;
                else if (hSide.empty() && std::abs(d.x()) < 1e-9 * std::max(1.0, d.norm())) hSide = e->id;
            }
            if (!wSide.empty()) dim("length", wSide, typedAll[0]);
            if (!hSide.empty()) dim("length", hSide, typedAll[1]);
            break;
        }
        case Tool::Polygon: {
            clickPolygon(toScreen(*typedClickPoint(values)), true);
            const auto c = created([](const sketch::Entity& e) { return e.type == sketch::EntityType::Circle; });
            if (!c.empty()) dim("diameter", c.back()->id, typed);
            break;
        }
        case Tool::Star:
            drawSize_ = typed;
            clickStar(toScreen(*typedClickPoint(values)), true);
            drawSize_.clear();
            break;
        default: break;
    }
    if (!dims.empty()) {
        auto r = api_sketch::of(s).sketchAdd(dims);
        if (!r) emit commandFailed(r.error());
    }
    api::core(s).endGroup();
    refresh();
    return true;
}

bool SketchEditor::keyPress(QKeyEvent* e) {
    if (!state_) return false;
    if (underlayPick_ && physicalKey(e) == Qt::Key_Escape) {
        auto c = std::move(underlayPick_->cancelled);
        underlayPick_.reset();
        view_.update();
        if (c) c();
        return true;
    }
    const Qt::KeyboardModifiers m = e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier);
    const bool shift = m == Qt::ShiftModifier;
    const bool none = m == Qt::NoModifier;
    const auto buttonOn = [this](const char* name) { return !commandCheck_ || commandCheck_(QString(name)); };
    const bool transformTool = tool_ == Tool::Move || tool_ == Tool::Rotate || tool_ == Tool::Copy || tool_ == Tool::Scale;
    if (transformTool && !sourcePick_ && !transformPts_.empty() && (none || shift) && !e->text().isEmpty()) {
        const QChar ch = e->text().at(0);
        if (ch.isDigit() || ch == '.' || ch == ',' || ch == '-') {
            const std::optional<expr::Dim> dim = tool_ == Tool::Rotate ? std::optional(expr::ANGLE)
                                                 : tool_ == Tool::Scale  ? std::optional(expr::DIMLESS)
                                                                         : std::nullopt;
            openDrawInput(e->text(), dim, false);
            return true;
        }
    }
    if (sizeInputStep() && (none || shift) && !e->text().isEmpty()) {
        const QChar ch = e->text().at(0);
        if (ch.isDigit() || ch == '.' || ch == ',' || ch == '-') {
            const bool rect = tool_ == Tool::Rectangle || tool_ == Tool::CenterRectangle;
            openDrawInput(e->text(), rect ? std::nullopt : std::optional(expr::LENGTH), false);
            return true;
        }
    }
    if ((tool_ == Tool::SplineControl || tool_ == Tool::SplineThrough) && !clicks_.empty() &&
        (physicalKey(e) == Qt::Key_Return || physicalKey(e) == Qt::Key_Enter)) {
        finishSpline(false);
        return true;
    }
    if (sourcePick_ && (physicalKey(e) == Qt::Key_Return || physicalKey(e) == Qt::Key_Enter)) {
        if (selection_.empty()) emit hint(txt("ui.sketch.pickSources"));
        else if (tool_ == Tool::Mirror) startMirror();
        else if (transformTool) startTransform(tool_);
        else startPattern(tool_ == Tool::PatternCircular);
        return true;
    }
    if (tool_ == Tool::Constraint && (physicalKey(e) == Qt::Key_Return || physicalKey(e) == Qt::Key_Enter)) {
        const auto fit = api::sketchops::constraintSignatureFit(dataWithProjections(), constraintType_,
                                                                std::vector<std::string>(selection_.begin(), selection_.end()));
        if (fit.kind == api::sketchops::SignatureFit::Kind::Open) {
            placeConstraint(constraintType_);
            selection_.clear();
            showConstraintProgress();
            view_.update();
        }
        return true;
    }
    switch (physicalKey(e)) {
        case Qt::Key_Escape:
            if (!escape()) emit escapeBottom();
            return true;
        case Qt::Key_Delete: deleteSelection(); return true;
        case Qt::Key_P: if (none) { setTool(Tool::Point); return true; } break;
        case Qt::Key_L:
            if (none) { setTool(Tool::Line); return true; }
            if (shift) { applyConstraint("parallel"); return true; }
            break;
        case Qt::Key_R:
            if (none) { setTool(Tool::Rectangle); return true; }
            if (shift) { setTool(Tool::CenterRectangle); return true; }
            break;
        case Qt::Key_C:
            if (none) { setTool(Tool::Circle); return true; }
            if (shift) { setConstraintsShown(!showConstraints_); return true; }
            break;
        case Qt::Key_D:
            if (none) {
                startDimensionFromSelection();
                return true;
            }
            if (shift && selection_.size() == 1) {
                toggleDiametral(*selection_.begin());
                return true;
            }
            break;
        case Qt::Key_I: if (none) { applyConstraint("coincident"); return true; } break;
        case Qt::Key_H: if (none) { applyConstraint("horizontal"); return true; } break;
        case Qt::Key_V: if (none) { applyConstraint("vertical"); return true; } break;
        case Qt::Key_E: if (none) { applyConstraint("equal"); return true; } break;
        case Qt::Key_T:
            if (shift) { applyConstraint("perpendicular"); return true; }
            if (none) {
                startTangentArc();
                return true;
            }
            break;
        case Qt::Key_Q: if (none) { toggleConstruction(); return true; } break;
        case Qt::Key_U:
            if (none) {
                if (buttonOn("ribbon_project")) setTool(Tool::Project);
                return true;
            }
            break;
        case Qt::Key_N: if (none) { applyConstraint("tangent"); return true; } break;
        case Qt::Key_O: if (none) { applyConstraint("concentric"); return true; } break;
        case Qt::Key_M:
            if (shift) { applyConstraint("midpoint"); return true; }
            if (none) {
                if (buttonOn("ribbon_trim")) setTool(Tool::Trim);
                return true;
            }
            break;
        case Qt::Key_Y: if (none) { applyConstraint("symmetric"); return true; } break;
        case Qt::Key_X: if (none) { applyConstraint("fix"); return true; } break;
        case Qt::Key_A:
            if (m == Qt::ControlModifier) {
                if (buttonOn("tool_selectAll")) selectAll();
                return true;
            }
            if (none) { setTool(Tool::Arc3); return true; }
            if (shift) { setTool(Tool::ArcCenter); return true; }
            break;
        default: break;
    }
    return false;
}

void SketchEditor::leave() {
    tabPick_.reset();
    cursorValid_ = false;
    hover_ = {};
    view_.update();
}

double sketchCurveWidth(bool selected, bool hovered) {
    return selected ? EDGE_SELECTED_WIDTH_PX : hovered ? EDGE_HOVER_WIDTH_PX : SK_LINE_PX;
}

void SketchEditor::paint(QPainter& p) {
    if (preview_ && state_) {
        std::swap(*state_, *preview_);
        struct Back {
            SketchEditor& e;
            ~Back() { std::swap(*e.state_, *e.preview_); }
        } back{*this};
        paintSketch(p);
        return;
    }
    paintSketch(p);
    paintFreedom(p);
    paintImportPreview(p);
}

void SketchEditor::paintEqualSample(QPainter& p, const std::string& id) const {
    const auto* d = data();
    if (const auto* te = d ? d->findEntity(id) : nullptr) {
        p.setPen(QPen(COLOR_SNAP.color, SNAP_SAMPLE_WIDTH_PX));
        if (te->type == sketch::EntityType::Line) {
            p.drawLine(toScreen(pointPos(te->p1)), toScreen(pointPos(te->p2)));
        } else {
            const Point2 c = pointPos(te->center);
            const double r = te->type == sketch::EntityType::Circle ? geo().radius(*te) : (pointPos(te->start) - c).norm();
            double a0 = 0, a1 = 2 * PI;
            if (te->type == sketch::EntityType::Arc) {
                const Point2 s0 = pointPos(te->start) - c, s1 = pointPos(te->end) - c;
                a0 = std::atan2(s0.y(), s0.x());
                a1 = std::atan2(s1.y(), s1.x());
                if (a1 <= a0) a1 += 2 * PI;
            }
            QPainterPath path;
            for (int i = 0; i <= 96; ++i) {
                const double a = a0 + (a1 - a0) * i / 96;
                const QPointF q = toScreen(c + Point2(r * std::cos(a), r * std::sin(a)));
                i == 0 ? path.moveTo(q) : path.lineTo(q);
            }
            p.drawPath(path);
        }
    }
}

void SketchEditor::paintSketch(QPainter& p) {
    const auto* d = data();
    if (!d || !state_) return;
    paintUnderlay(p);
    const auto g = geo();
    const auto ann = annotations();
    const auto& st = dragState_ ? *dragState_ : *state_;
    auto radius = [&](const sketch::Entity& e) {
        auto it = st.result.state.radii.find(e.id);
        return it != st.result.state.radii.end() ? it->second : e.r;
    };
    auto pen = [&](const std::string& id, bool construction) {
        const bool picked = std::find(picked_.begin(), picked_.end(), id) != picked_.end();
        const bool selected = selection_.count(id) || picked;
        bool hovered = hover_.id == id && hover_.kind != Hit::Kind::None;
        if (hover_.kind == Hit::Kind::Label)
            if (const auto* hc = g.data()->findConstraint(hover_.id))
                hovered = hovered || std::find(hc->refs.begin(), hc->refs.end(), id) != hc->refs.end();
        const double width = sketchCurveWidth(selected, hovered);
        QPen pe(picked ? COLOR_SELECTED.color : entityColor(id), width);
        if (construction) pe.setDashPattern(dashInWidths(CONSTRUCTION_DASH, width)), pe.setCapStyle(Qt::FlatCap);
        return pe;
    };
    if (gridOn_) {
        const double step = gridStep();
        const QPointF o = toScreen(Point2::Zero()), ox = toScreen(Point2(step, 0));
        const int k = gridStride(std::hypot(ox.x() - o.x(), ox.y() - o.y()));
        const QSize sz = view_.size();
        std::optional<Point2> lo, hi;
        for (const QPointF& c : {QPointF(0, 0), QPointF(sz.width(), 0), QPointF(0, sz.height()), QPointF(sz.width(), sz.height())})
            if (const auto l = toLocal(c)) {
                lo = lo ? Point2(std::min(lo->x(), l->x()), std::min(lo->y(), l->y())) : *l;
                hi = hi ? Point2(std::max(hi->x(), l->x()), std::max(hi->y(), l->y())) : *l;
            }
        if (k > 0 && lo && hi) {
            const double s = step * k;
            const long long i0 = (long long)std::floor(lo->x() / s), i1 = (long long)std::ceil(hi->x() / s);
            const long long j0 = (long long)std::floor(lo->y() / s), j1 = (long long)std::ceil(hi->y() / s);
            if (i1 - i0 <= 2000 && j1 - j0 <= 2000) {
                p.setPen(QPen(COLOR_SK_GRID.color, 1));
                for (long long i = i0; i <= i1; ++i) p.drawLine(toScreen(Point2(i * s, lo->y())), toScreen(Point2(i * s, hi->y())));
                for (long long j = j0; j <= j1; ++j) p.drawLine(toScreen(Point2(lo->x(), j * s)), toScreen(Point2(hi->x(), j * s)));
            }
        }
    }
    for (const auto& e : d->entities) {
        if (e.type != sketch::EntityType::Projected) continue;
        const auto pl = g.projectedScreen(e.id);
        if (pl.empty()) continue;
        QPen pe = pen(e.id, false);
        if (!selection_.count(e.id) && hover_.id != e.id) pe.setColor(COLOR_SK_FULL.color);
        if (pl.size() == 1) {
            p.setPen(Qt::NoPen);
            p.setBrush(pe.color());
            p.drawEllipse(pl[0], SK_POINT_PX / 2.0 + 1, SK_POINT_PX / 2.0 + 1);
            p.setBrush(Qt::NoBrush);
            continue;
        }
        if (e.construction) {
            pe.setDashPattern(dashInWidths(PROJECTED_DASH, pe.widthF()));
            pe.setCapStyle(Qt::FlatCap);
        }
        p.setPen(pe);
        p.drawPolyline(pl.data(), int(pl.size()));
    }
    for (const auto& e : d->entities) {
        if (e.type == sketch::EntityType::Text) {
            p.setPen(pen(e.id, e.construction));
            const SketchGeometry tg = geo();
            for (const auto& pl : tg.valid() ? sketchTextPolylines(*tg.data(), e, tg.active().result.state) : textPolylines(e, pointPos(e.center))) {
                QPainterPath path;
                for (size_t i = 0; i < pl.size(); ++i) {
                    const QPointF q = toScreen(pl[i]);
                    if (i == 0) path.moveTo(q);
                    else path.lineTo(q);
                }
                p.drawPath(path);
            }
        } else if (e.type == sketch::EntityType::Line) {
            p.setPen(pen(e.id, e.construction));
            p.drawLine(toScreen(pointPos(e.p1)), toScreen(pointPos(e.p2)));
        } else if (sketch::isSplineType(e.type)) {
            QPen poly(COLOR_SK_FULL.color, 1);
            poly.setDashPattern({3, 3});
            p.setPen(poly);
            QPainterPath pp;
            for (size_t i = 0; i < e.poles.size(); ++i) i == 0 ? pp.moveTo(toScreen(pointPos(e.poles[i]))) : pp.lineTo(toScreen(pointPos(e.poles[i])));
            if (e.periodic && !e.poles.empty()) pp.lineTo(toScreen(pointPos(e.poles.front())));
            p.drawPath(pp);
            p.setPen(pen(e.id, e.construction));
            if (const auto pl = geo().splineEntityPolyline(e); !pl.empty()) {
                QPainterPath path;
                for (size_t i = 0; i < pl.size(); ++i) i == 0 ? path.moveTo(toScreen(pl[i])) : path.lineTo(toScreen(pl[i]));
                p.drawPath(path);
            }
        } else if (sketch::isEllipseType(e.type)) {
            p.setPen(pen(e.id, e.construction));
            if (const auto pl = geo().ellipseEntityPolyline(e, 128); !pl.empty()) {
                QPainterPath path;
                for (size_t i = 0; i < pl.size(); ++i) i == 0 ? path.moveTo(toScreen(pl[i])) : path.lineTo(toScreen(pl[i]));
                p.drawPath(path);
            }
        } else if (e.type == sketch::EntityType::Circle || e.type == sketch::EntityType::Arc) {
            p.setPen(pen(e.id, e.construction));
            const Point2 c = pointPos(e.center);
            double r = e.type == sketch::EntityType::Circle ? radius(e) : (pointPos(e.start) - c).norm();
            double a0 = 0, a1 = 2 * PI;
            if (e.type == sketch::EntityType::Arc) {
                const Point2 s0 = pointPos(e.start) - c, s1 = pointPos(e.end) - c;
                a0 = std::atan2(s0.y(), s0.x());
                a1 = std::atan2(s1.y(), s1.x());
                if (a1 <= a0) a1 += 2 * PI;
            }
            QPainterPath path;
            const int N = 128;
            for (int i = 0; i <= N; ++i) {
                const double a = a0 + (a1 - a0) * i / N;
                const QPointF q = toScreen(c + Point2(r * std::cos(a), r * std::sin(a)));
                if (i == 0) path.moveTo(q);
                else path.lineTo(q);
            }
            p.drawPath(path);
        }
    }
    std::set<std::string> centers;
    for (const auto& e : d->entities)
        if (!e.center.empty()) centers.insert(e.center);
    const std::set<std::string> owned = api::sketchops::ownedPoints(*d);
    for (const auto& e : d->entities) {
        if (e.type != sketch::EntityType::Point) continue;
        const QPointF q = toScreen(pointPos(e.id));
        const bool emph = selection_.count(e.id) || hover_.id == e.id || hoveredReference(e.id) ||
                          std::find(picked_.begin(), picked_.end(), e.id) != picked_.end();
        const QColor col = std::find(picked_.begin(), picked_.end(), e.id) != picked_.end() ? COLOR_SELECTED.color : entityColor(e.id);
        if (centers.count(e.id)) {
            p.setPen(QPen(col, emph ? 2 : 1));
            const double h = SK_CENTER_PX / 2.0;
            p.drawLine(q + QPointF(-h, 0), q + QPointF(h, 0));
            p.drawLine(q + QPointF(0, -h), q + QPointF(0, h));
        } else if (!owned.count(e.id)) {
            const double r = pointMarkerPx(true, emph) / 2.0;
            p.setPen(QPen(COLOR_SK_POINT_OUTLINE.color, SK_POINT_OUTLINE_PX));
            p.setBrush(col);
            p.drawEllipse(q, r, r);
            p.setBrush(Qt::NoBrush);
        } else {
            const double h = pointMarkerPx(false, emph) / 2.0;
            p.fillRect(QRectF(q.x() - h, q.y() - h, 2 * h, 2 * h), col);
        }
    }
    {
        const QPointF o = toScreen(Point2::Zero());
        p.setPen(Qt::NoPen);
        p.setBrush(hover_.id == "origin" || selection_.count("origin") ? COLOR_HOVER.color : COLOR_ORIGIN_POINT.color);
        p.drawEllipse(o, 3.5, 3.5);
        p.setBrush(Qt::NoBrush);
    }
    {
        QFont gf;
        gf.setPixelSize(GLYPH_PX - 5);
        p.setFont(gf);
        std::set<std::string> conflict(st.result.redundant.begin(), st.result.redundant.end()), redundant = conflict;
        conflict.clear();
        for (const auto& grp : st.result.conflicts) conflict.insert(grp.ids.begin(), grp.ids.end());
        for (const auto& gl : ann.glyphs()) {
            QColor bg = COLOR_GLYPH_BG.color, fg = COLOR_GLYPH_FG.color;
            if (sketch::isWeakId(gl.constraint)) fg = COLOR_DIM_WEAK.color;
            if (conflict.count(gl.constraint)) bg = COLOR_SK_CONFLICT.color, fg = Qt::white;
            else if (redundant.count(gl.constraint)) bg = COLOR_WARNING.color, fg = Qt::white;
            if (selection_.count(gl.constraint)) bg = COLOR_SELECTED.color, fg = Qt::white;
            else if (hover_.id == gl.constraint) bg = COLOR_HOVER.color, fg = Qt::white;
            if (gl.leader) {
                p.setPen(QPen(bg == COLOR_GLYPH_BG.color ? COLOR_GLYPH_FG.color : bg, 1, Qt::DashLine));
                p.drawLine(*gl.leader);
            }
            p.fillRect(gl.rect, bg);
            p.setPen(fg);
            p.drawText(gl.rect, Qt::AlignCenter, gl.symbol);
        }
    }
    QFont df;
    df.setPixelSize(DIM_TEXT_PX);
    p.setFont(df);
    for (const auto& c : g.data()->constraints) {
        if (!sketch::isDimensionType(c.type)) continue;
        const auto rect = ann.labelRect(c.id);
        if (!rect) continue;
        const bool weak = sketch::isWeakId(c.id);
        const bool driven = !c.driving.value_or(true) && !weak;
        bool err = false;
        for (const auto& e : st.result.errors)
            if (const auto* id = e.stringParam("id"); id && *id == c.id) err = true;
        QColor col = err ? COLOR_SK_CONFLICT.color : weak ? COLOR_DIM_WEAK.color : driven ? COLOR_DIM_DRIVEN.color : COLOR_DIM.color;
        if (selection_.count(c.id)) col = COLOR_SELECTED.color;
        else if (hover_.id == c.id) col = COLOR_HOVER.color;
        Point2 m = Point2::Zero();
        int n = 0;
        for (const auto& r : c.refs) {
            const auto* e = r == "origin" ? nullptr : g.data()->findEntity(r);
            if (!e || e->type == sketch::EntityType::Point) m += pointPos(r);
            else if (e->type == sketch::EntityType::Line) m += (pointPos(e->p1) + pointPos(e->p2)) / 2;
            else m += pointPos(e->center);
            ++n;
        }
        if (n) m /= n;
        if (!ann.drawDimensionGeometry(p, c, rect->center(), col)) {
            p.setPen(QPen(col, 1, Qt::DashLine));
            p.drawLine(toScreen(m), rect->center());
        }
        p.fillRect(*rect, QColor(255, 255, 255, 200));
        p.setPen(col);
        p.drawText(*rect, Qt::AlignCenter, ann.dimText(c));
    }
    if (dimPreview_) {
        QColor col = COLOR_DIM.color;
        col.setAlpha(DIM_PREVIEW_ALPHA);
        std::optional<SketchAnnotations> own;
        if (dimPreview_->data)
            own.emplace(SketchGeometry(dimPreview_->data.get(), dimPreview_->state.get(), dimPreview_->state.get(), view_.camera()),
                        session_, [](const std::string&) { return false; }, Hit{}, false);
        const SketchAnnotations& pa = own ? *own : ann;
        pa.drawDimensionGeometry(p, dimPreview_->c, dimPreview_->label, col);
        const QString t = pa.dimText(dimPreview_->c);
        QRectF r = QFontMetricsF(df).boundingRect(t);
        r.adjust(-3, -1, 3, 1);
        r.moveCenter(dimPreview_->label);
        p.fillRect(r, QColor(255, 255, 255, 160));
        p.setPen(col);
        p.drawText(r, Qt::AlignCenter, t);
    }
    if (cursorValid_ && (!clicks_.empty() || (tool_ == Tool::TangentArc && !chainEndPoint_.empty()))) {
        QPen rp(COLOR_SK_UNDER.color, 1, Qt::DashLine);
        rp.setDashPattern(dashInWidths(RUBBER_DASH, 1));
        rp.setCapStyle(Qt::FlatCap);
        p.setPen(rp);
        p.setBrush(Qt::NoBrush);
        for (const auto& pl : shownRubber()) p.drawPolyline(pl.data(), int(pl.size()));
        const std::set<std::string> dropped = clickPreviewCurrent() ? clickPreview_->dropped : std::set<std::string>{};
        const QString dir = dropped.count(directionHintKey(false)) ? QString() : directionHint();
        QFont hf = p.font();
        hf.setPixelSize(SNAP_HINT_PX);
        hf.setBold(true);
        QString eqTarget = equalHint();
        if (dropped.count("equal:" + eqTarget.toStdString())) eqTarget.clear();
        if (!eqTarget.isEmpty()) paintEqualSample(p, eqTarget.toStdString());
        p.setFont(hf);
        for (const auto& [target, sym] : {std::pair<QString, QString>{eqTarget, "="}, {arcTangentHint(), QString::fromUtf8("◠")},
                                          {arcCenterHint(), QString::fromUtf8("⊙")}}) {
            if (target.isEmpty() || (sym != QString("=") && dropped.count(std::string(sym == QString::fromUtf8("⊙") ? "coincident:" : "tangent:") + target.toStdString()))) continue;
            p.setPen(QPen(COLOR_SNAP.color, 2));
            p.drawText(QRectF(cursor_ + QPointF(SNAP_HINT_PX / 2, -SNAP_HINT_PX * 3 / 2), QSizeF(SNAP_HINT_PX, SNAP_HINT_PX)), Qt::AlignCenter, sym);
            if (const auto q = screenPosOfEntity(target.toStdString()))
                p.drawText(QRectF(*q + QPointF(SNAP_HINT_PX / 2, -SNAP_HINT_PX), QSizeF(SNAP_HINT_PX, SNAP_HINT_PX)), Qt::AlignCenter, sym);
        }
        if (!dir.isEmpty()) {
            static const std::map<QString, QString> symbol = {{"horizontal", "H"}, {"vertical", "V"}, {"parallel", "∥"},
                                                              {"perpendicular", "⊥"}, {"tangent", "◠"}};
            p.setPen(QPen(COLOR_SNAP.color, 2));
            p.drawText(QRectF(cursor_ + QPointF(SNAP_HINT_PX / 2, SNAP_HINT_PX / 2), QSizeF(SNAP_HINT_PX, SNAP_HINT_PX)), Qt::AlignCenter,
                       symbol.count(dir) ? symbol.at(dir) : dir);
        }
    }
    if (dragging_ && cursorValid_)
        if (const QString eq = equalHint(); !eq.isEmpty()) {
            paintEqualSample(p, eq.toStdString());
            QFont hf = p.font();
            hf.setPixelSize(SNAP_HINT_PX);
            hf.setBold(true);
            p.setFont(hf);
            p.setPen(QPen(COLOR_SNAP.color, 2));
            p.drawText(QRectF(cursor_ + QPointF(SNAP_HINT_PX / 2, -SNAP_HINT_PX * 3 / 2), QSizeF(SNAP_HINT_PX, SNAP_HINT_PX)), Qt::AlignCenter, "=");
            if (const auto q = screenPosOfEntity(eq.toStdString()))
                p.drawText(QRectF(*q + QPointF(SNAP_HINT_PX / 2, -SNAP_HINT_PX), QSizeF(SNAP_HINT_PX, SNAP_HINT_PX)), Qt::AlignCenter, "=");
        }
    if (tool_ == Tool::Offset) {
        std::vector<std::vector<QPointF>> edges;
        const auto preview = offsetPreview(edges);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(COLOR_SELECTED.color, EDGE_SELECTED_WIDTH_PX));
        for (const auto& pl : edges) p.drawPolyline(pl.data(), int(pl.size()));
        QPen rp(COLOR_SK_UNDER.color, 1, Qt::DashLine);
        rp.setDashPattern(dashInWidths(RUBBER_DASH, 1));
        rp.setCapStyle(Qt::FlatCap);
        p.setPen(rp);
        for (const auto& pl : preview) p.drawPolyline(pl.data(), int(pl.size()));
    }
    if (tool_ == Tool::Move || tool_ == Tool::Rotate || tool_ == Tool::Copy || tool_ == Tool::Scale) {
        QPen rp(COLOR_SK_UNDER.color, 1, Qt::DashLine);
        rp.setDashPattern(dashInWidths(RUBBER_DASH, 1));
        rp.setCapStyle(Qt::FlatCap);
        p.setPen(rp);
        p.setBrush(Qt::NoBrush);
        for (const auto& pl : transformPreview()) p.drawPolyline(pl.data(), int(pl.size()));
    }
    if (patternBox_->widget()->isVisible()) {
        QPen rp(COLOR_SK_UNDER.color, 1, Qt::DashLine);
        rp.setDashPattern(dashInWidths(RUBBER_DASH, 1));
        rp.setCapStyle(Qt::FlatCap);
        p.setPen(rp);
        p.setBrush(Qt::NoBrush);
        for (const auto& pl : patternPreview()) p.drawPolyline(pl.data(), int(pl.size()));
    }
    if (boxing_) {
        p.setPen(QPen(COLOR_SELECTED.color, 1, cursor_.x() >= pressPos_.x() ? Qt::SolidLine : Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(pressPos_, cursor_).normalized());
    }
    if (trimPreview_) {
        QPen tp(COLOR_SK_CONFLICT.color, EDGE_SELECTED_WIDTH_PX, Qt::DashLine);
        p.setPen(tp);
        const auto& rp = trimPreview_->removed;
        if (rp.kind == sketch::TrimPiece::Kind::Line) {
            p.drawLine(toScreen(rp.a), toScreen(rp.b));
        } else if (rp.kind == sketch::TrimPiece::Kind::Ellipse || rp.kind == sketch::TrimPiece::Kind::EllipseArc) {
            const sketch::SolvedState::EllipseShape sh{rp.rx, rp.ry, rp.angle};
            const auto pl = rp.kind == sketch::TrimPiece::Kind::Ellipse ? ellipsePolyline(rp.center, sh, 128)
                                                                       : ellipseArcPolyline(rp.center, sh, rp.start, rp.end, 96);
            QPolygonF poly;
            for (const auto& q : pl) poly << toScreen(q);
            p.drawPolyline(poly);
        } else {
            const double r = rp.kind == sketch::TrimPiece::Kind::Circle ? rp.r : (rp.start - rp.center).norm();
            double a0 = 0, sw = 2 * PI;
            if (rp.kind == sketch::TrimPiece::Kind::Arc) {
                a0 = std::atan2((rp.start - rp.center).y(), (rp.start - rp.center).x());
                const double a1 = std::atan2((rp.end - rp.center).y(), (rp.end - rp.center).x());
                sw = geom2::ccwSweepPositive(a0, a1);
            }
            QPolygonF poly;
            const int n = 96;
            for (int i = 0; i <= n; ++i) {
                const double a = a0 + sw * i / n;
                poly << toScreen(rp.center + r * Point2(std::cos(a), std::sin(a)));
            }
            p.drawPolyline(poly);
        }
    }
    if (extendPreview_) {
        p.setPen(QPen(COLOR_HOVER.color, EDGE_SELECTED_WIDTH_PX, Qt::DashLine));
        const auto& ap = extendPreview_->added;
        if (ap.kind == sketch::TrimPiece::Kind::Line) {
            p.drawLine(toScreen(ap.a), toScreen(ap.b));
        } else {
            QPolygonF poly;
            if (ap.kind == sketch::TrimPiece::Kind::EllipseArc) {
                const sketch::SolvedState::EllipseShape sh{ap.rx, ap.ry, ap.angle};
                for (const auto& q : ellipseArcPolyline(ap.center, sh, ap.start, ap.end, 96)) poly << toScreen(q);
            } else {
                const double r = (ap.start - ap.center).norm();
                const double a0 = std::atan2((ap.start - ap.center).y(), (ap.start - ap.center).x());
                const double sw = geom2::ccwSweepPositive(a0, std::atan2((ap.end - ap.center).y(), (ap.end - ap.center).x()));
                for (int i = 0; i <= 96; ++i) poly << toScreen(ap.center + r * Point2(std::cos(a0 + sw * i / 96), std::sin(a0 + sw * i / 96)));
            }
            p.drawPolyline(poly);
        }
    }
    if (tool_ == Tool::Trim && trimPress_ && trimPath_.size() > 1) {
        p.setPen(QPen(COLOR_SK_CONFLICT.color, 1, Qt::DashLine));
        p.drawPolyline(trimPath_.data(), int(trimPath_.size()));
    }
    if (tool_ == Tool::Corner && !cornerFirst_.empty()) {
        p.setPen(QPen(COLOR_HOVER.color, SNAP_MARK_WIDTH_PX));
        p.drawEllipse(toScreen(cornerFirstPick_), 4.0, 4.0);
    }
    if (tool_ == Tool::Split && !splitCurve_.empty()) {
        p.setPen(QPen(COLOR_HOVER.color, SNAP_MARK_WIDTH_PX));
        const QPointF q = toScreen(splitFirst_);
        p.drawEllipse(q, 4.0, 4.0);
    }
    if (cursorValid_ && sketchToolTraits(tool_).targetPreview && toolHover_.view.kind == PickTarget::Kind::None &&
        toolHover_.hit.id.rfind("src", 0) == 0) {
        const std::string src = toolHover_.hit.id.substr(5);
        p.setPen(QPen(COLOR_HOVER.color, SNAP_MARK_WIDTH_PX));
        if (src == "sketch:x" || src == "sketch:y") {
            const bool x = src == "sketch:x";
            const QPointF o = toScreen(Point2::Zero()), e = toScreen(x ? Point2(1, 0) : Point2(0, 1));
            const QPointF dv = e - o;
            const double len = std::hypot(dv.x(), dv.y());
            if (len > 0) {
                const QPointF u = dv / len * double(view_.width() + view_.height());
                p.drawLine(o - u, o + u);
            }
        } else if (src.rfind("refaxis:", 0) == 0) {
            if (const auto g = api_geometry::of(session_).referenceGeometry(api::StateRef::final())) {
                if (const auto ax = g->axes.find(src.substr(8)); ax != g->axes.end()) {
                    const QPointF a = toScreen(state_->frame.toLocal(ax->second.point));
                    const QPointF b = toScreen(state_->frame.toLocal(Point3(ax->second.point + ax->second.dir)));
                    const QPointF dv = b - a;
                    const double len = std::hypot(dv.x(), dv.y());
                    if (len > 0) {
                        const QPointF u = dv / len * double(view_.width() + view_.height());
                        p.drawLine(a - u, a + u);
                    }
                }
            }
        } else if (const auto* tbs = bodyTargets()) {
            for (const DrawBody& tb : *tbs) {
                for (const auto& ed : tb.mesh.edges)
                    if (ed.name == src) {
                        QPolygonF poly;
                        for (const auto& pl : ed.polylines)
                            for (size_t i = 0; i + 2 < pl.size(); i += 3) poly << toScreen(state_->frame.toLocal(Point3(pl[i], pl[i + 1], pl[i + 2])));
                        p.drawPolyline(poly);
                    }
                for (const auto& v : tb.mesh.vertices)
                    if (v.name == src) p.drawEllipse(toScreen(state_->frame.toLocal(Point3(v.position[0], v.position[1], v.position[2]))), SNAP_MARK_PX, SNAP_MARK_PX);
            }
        }
    }
    if (cursorValid_ && tool_ != Tool::Select && tool_ != Tool::Dimension && tool_ != Tool::Constraint && tool_ != Tool::Trim && !dragging_)
        paintSnap(p, hoverSnap_);
    if (dragging_ && !dragSnapPoint_.empty()) paintSnap(p, dragSnap_);
}

void SketchEditor::paintSnap(QPainter& p, const Snap& sn) {
    const QPointF q = toScreen(sn.at);
    const double m = SNAP_MARK_PX;
    p.setPen(QPen(COLOR_SNAP.color, SNAP_MARK_WIDTH_PX));
    if (sn.kind == Snap::Kind::Point || sn.kind == Snap::Kind::Center) p.drawEllipse(q, m, m);
    else if (sn.kind == Snap::Kind::Midpoint) p.drawPolygon(QPolygonF{q + QPointF(0, -m), q + QPointF(m, 0), q + QPointF(0, m), q + QPointF(-m, 0)});
    else if (sn.kind == Snap::Kind::Curve) p.drawArc(QRectF(q.x() - m, q.y() - m, 2 * m, 2 * m), 0, 180 * 16);
    else if (sn.kind == Snap::Kind::Intersection) {
        p.drawLine(q + QPointF(-m, -m), q + QPointF(m, m));
        p.drawLine(q + QPointF(-m, m), q + QPointF(m, -m));
    }
    if (const auto* tbs = bodyTargets())
        for (const DrawBody& tb : *tbs)
            for (const auto& ed : tb.mesh.edges)
                if (ed.name == sn.source || ed.name == sn.source2) {
                    QPolygonF poly;
                    for (const auto& pl : ed.polylines)
                        for (size_t i = 0; i + 2 < pl.size(); i += 3) poly << toScreen(state_->frame.toLocal(Point3(pl[i], pl[i + 1], pl[i + 2])));
                    p.setPen(QPen(COLOR_SNAP.color, SNAP_MARK_WIDTH_PX - 1));
                    p.drawPolyline(poly);
                }
    QPen al(COLOR_SNAP.color, 1, Qt::DashLine);
    p.setPen(al);
    if (sn.alignX) p.drawLine(QPointF(toScreen(*sn.alignX).x(), 0), QPointF(toScreen(*sn.alignX).x(), view_.height()));
    if (sn.alignY) p.drawLine(QPointF(0, toScreen(*sn.alignY).y()), QPointF(view_.width(), toScreen(*sn.alignY).y()));
    if (const auto* ln = sn.extLine.empty() ? nullptr : data()->findEntity(sn.extLine)) {
        const Point2 a = pointPos(ln->p1), b = pointPos(ln->p2);
        const Point2 from = (a - sn.at).norm() < (b - sn.at).norm() ? a : b;
        p.drawLine(toScreen(from), toScreen(sn.at));
    }
    if (const auto mid = midpointMarker()) {
        const QPointF c = toScreen(*mid);
        p.setPen(QPen(COLOR_SNAP.color, 1));
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(QPolygonF{c + QPointF(0, -m), c + QPointF(m, 0), c + QPointF(0, m), c + QPointF(-m, 0)});
    }
}

}
