// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/part_tool.h"

#include "app_widgets/expr_input.h"

#include "app_features/feature_panel_api.h"
#include "app/main_window.h"
#include "app_assembly/mate_logic_api.h"
#include "app_widgets/messages.h"
#include "app_widgets/pick_cycle.h"
#include "app_sketch/curves.h"
#include "app_widgets/text_box_api.h"
#include "app_widgets/theme.h"
#include "api/core.h"
#include "api_assembly/assembly_state.h"
#include "api_features/features.h"
#include "api_sketch/sketch.h"
#include "api_variables/variables.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSignalBlocker>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace construe::app {

namespace {

std::optional<std::string> ownAnnotation(std::optional<std::string> id) {
    if (id && id->find('/') != std::string::npos) return std::nullopt;
    return id;
}

}

bool PartTool::overManipulator(const QPointF& p) const {
    const auto m = w_.manipulatorScreen();
    if (!m) return false;
    const QPointF a = m->first, b = m->second, ab = b - a;
    const double l2 = ab.x() * ab.x() + ab.y() * ab.y();
    const double t = l2 > 0 ? std::clamp(((p - a).x() * ab.x() + (p - a).y() * ab.y()) / l2, 0.0, 1.0) : 0.0;
    const QPointF c = a + ab * t;
    return std::hypot(p.x() - c.x(), p.y() - c.y()) <= PICK_CURVE_PX + 2;
}

bool PartTool::overFreeManip(const QPointF& p) const {
    const auto c = w_.freeManipulatorScreen();
    return c && std::hypot(p.x() - c->x(), p.y() - c->y()) <= FREE_MANIP_PX * 1.25;
}

bool PartTool::mousePress(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return false;
    press_ = e->position().toPoint();
    chainRelease_ = false;
    dragInstance_.clear();
    dragging_ = false;
    pulling_ = false;
    boxArmed_ = boxing_ = false;
    if (overFreeManip(e->position()) && w_.freeManipBegin(press_)) {
        pulling_ = true;
        return true;
    }
    pmiDrag_.clear();
    pmiMoving_ = false;
    if (w_.mode() == Mode::Part && w_.annotationsShown()) {
        auto& o = w_.annotationOverlay();
        if (const auto id = ownAnnotation(o.anchorHit(e->position()))) pmiDrag_ = *id, pmiByAnchor_ = true;
        else if (const auto id2 = ownAnnotation(o.hit(e->position()))) pmiDrag_ = *id2, pmiByAnchor_ = false;
        if (!pmiDrag_.empty()) {
            pmiL0_ = o.labelScreen(pmiDrag_).value_or(e->position());
            pmiA0_ = o.anchorScreen(pmiDrag_).value_or(e->position());
        }
    }
    if (w_.mode() == Mode::Part && w_.assemblyActive()) {
        const PickTarget t = w_.viewport()->pickAt(press_, true, true, false);
        if ((t.kind == PickTarget::Kind::Face || t.kind == PickTarget::Kind::Edge || t.kind == PickTarget::Kind::Vertex) && !t.body.empty())
            if (const auto a = api_assembly::of(w_.model().session()).assembly()) {
                const std::string top = t.body.substr(0, t.body.find('/'));
                const auto& sel = w_.viewport()->selection();
                const bool onSub = !sel.empty() && std::all_of(sel.begin(), sel.end(), [&](const PickTarget& s) {
                    return !s.body.empty() && s.body.substr(0, s.body.find('/')) == top;
                });
                dragInstance_ = dragUnitOf(*a, t.body, onSub).path;
            }
    }
    if (w_.mode() == Mode::Part && w_.assemblyActive() && dragInstance_.empty() && pmiDrag_.empty() && !overManipulator(e->position()))
        boxArmed_ = true;
    dimDrag_.reset();
    dimDragging_ = false;
    placeKey_.clear();
    placing_ = false;
    if (w_.mode() == Mode::Part && !overManipulator(e->position())) {
        const auto dims = featureDims();
        if (const auto i = featureDimAt(e->position())) {
            if (featureDimPlainNumber(dims[*i].dim)) {
                if (const auto g = featureDimDrag(dims[*i].dim, w_.viewport()->camera())) {
                    dimDrag_ = dims[*i].dim;
                    dimFrame_ = *g;
                    dimValue_ = g->value0;
                    boxArmed_ = false;
                    pmiDrag_.clear();
                }
            } else {
                armPlacement(dims[*i].dim);
            }
        } else if (const auto k = featureDimLineAt(e->position())) {
            armPlacement(dims[*k].dim);
        }
    }
    if (overManipulator(e->position()))
        if (LengthManipulatorSource* src = w_.lengthSource())
            if (auto d = src->manipulatorValueMm()) {
                const auto m = *w_.manipulatorScreen();
                manip_ = true;
                manipCancelled_ = false;
                manipCur_ = e->position();
                d0_ = *d;
                text0_ = src->manipulatorText();
                rev0_ = src->manipulatorFlip();
                const QPointF ab = m.second - m.first;
                const double len = std::hypot(ab.x(), ab.y());
                axis_ = ab / len;
                mmPerAxisPx_ = MANIP_ARROW_PX * w_.viewport()->camera().mmPerPx() / len;
            }
    return true;
}

std::optional<QRectF> PartTool::selectionBox() const {
    if (!boxing_) return std::nullopt;
    return QRectF(QPointF(press_), QPointF(boxCur_)).normalized();
}

bool PartTool::mouseDoubleClick(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return false;
    if (w_.mode() == Mode::Part && w_.annotationsShown()) {
        if (const auto id = ownAnnotation(w_.annotationOverlay().hit(e->position()))) {
            w_.editAnnotation(*id);
            return true;
        }
        if (const auto r = w_.annotationOverlay().restRect(); r && r->contains(e->position())) {
            w_.cmdRestRoughness();
            return true;
        }
    }
    if (featureDimAt(e->position()) || mateHandleAt(e->position()) >= 0 || overManipulator(e->position())) return false;
    if (w_.edgeChainClick(e->position().toPoint(), e->modifiers())) {
        chainRelease_ = true;
        return true;
    }
    if (!(e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier)) && w_.openViewObjectRow(e->position().toPoint())) {
        chainRelease_ = true;
        return true;
    }
    return false;
}

bool PartTool::mouseMove(QMouseEvent* e) {
    View* v = w_.viewport();
    if (pulling_) {
        w_.freeManipUpdate(e->position().toPoint());
        return true;
    }
    if (const bool hf = overFreeManip(e->position()); hf != hoverFree_) {
        hoverFree_ = hf;
        v->update();
    }
    if (boxArmed_ && (e->buttons() & Qt::LeftButton)) {
        boxCur_ = e->position().toPoint();
        if (!boxing_ && (boxCur_ - press_).manhattanLength() > DRAG_THRESHOLD_PX) boxing_ = true;
        if (boxing_) {
            v->update();
            return true;
        }
    }
    if (!pmiDrag_.empty() && (e->buttons() & Qt::LeftButton)) {
        const QPoint d = e->position().toPoint() - press_;
        if (!pmiMoving_ && d.manhattanLength() > DRAG_THRESHOLD_PX) pmiMoving_ = true;
        if (pmiMoving_) {
            auto& o = w_.annotationOverlay();
            const auto L = o.labelScreen(pmiDrag_), A = o.anchorScreen(pmiDrag_);
            if (L && A) {
                const QPointF dd = e->position() - QPointF(press_);
                if (pmiByAnchor_) o.setDragPreview(pmiDrag_, pmiL0_ + dd, pmiA0_ + dd);
                else o.setDragPreview(pmiDrag_, pmiL0_ + dd, std::nullopt);
            }
            v->update();
            return true;
        }
    }
    if (!dragInstance_.empty() && (e->buttons() & Qt::LeftButton)) {
        const QPoint d = e->position().toPoint() - press_;
        if (!dragging_ && d.manhattanLength() > DRAG_THRESHOLD_PX) {
            dragging_ = w_.instanceDragBegin(dragInstance_, press_);
            if (!dragging_) dragInstance_.clear();
        }
        if (dragging_) {
            w_.instanceDragUpdate(d, e->modifiers() & Qt::ShiftModifier);
            return true;
        }
    }
    if (!placeKey_.empty() && (e->buttons() & Qt::LeftButton)) {
        if (!placing_ && (e->position().toPoint() - press_).manhattanLength() > DRAG_THRESHOLD_PX) placing_ = true;
        if (placing_) {
            dimPlace_[placeKey_] = featureDimPlaceValue(placeFrame_, e->position() - QPointF(press_));
            v->update();
            return true;
        }
    }
    if (dimDrag_ && (e->buttons() & Qt::LeftButton)) {
        const QPointF d = e->position() - QPointF(press_);
        if (!dimDragging_ && (e->position().toPoint() - press_).manhattanLength() > DRAG_THRESHOLD_PX) dimDragging_ = true;
        if (dimDragging_) {
            manipCur_ = e->position();
            dimValue_ = featureDimDragValue(dimFrame_, d.x() * dimFrame_.axis.x() + d.y() * dimFrame_.axis.y(),
                                            e->modifiers() & Qt::ShiftModifier);
            v->update();
            return true;
        }
    }
    if (manip_) {
        LengthManipulatorSource* src = w_.lengthSource();
        if (!src) {
            manip_ = false;
            return true;
        }
        manipCur_ = e->position();
        const QPointF d = e->position() - QPointF(press_);
        const double along = d.x() * axis_.x() + d.y() * axis_.y();
        double depth = d0_ + along * mmPerAxisPx_ * src->manipulatorScale();
        if (!(e->modifiers() & Qt::ShiftModifier)) {
            const double minStep = MANIP_SNAP_PX * v->camera().mmPerPx() * (src->manipulatorAngular() ? src->manipulatorScale() : 1.0);
            double step = std::pow(10.0, std::floor(std::log10(minStep)));
            for (double k : {1.0, 2.0, 5.0, 10.0})
                if (k * step >= minStep) {
                    step *= k;
                    break;
                }
            depth = std::round(depth / step) * step;
        }
        src->setFromManipulator(d0_, rev0_, depth - d0_);
        hoverManip_ = true;
        v->update();
        return true;
    }
    const bool hm = overManipulator(e->position());
    if (hm != hoverManip_) {
        hoverManip_ = hm;
        v->update();
    }
    auto hd = featureDimAt(e->position());
    if (!hd) hd = featureDimLineAt(e->position());
    if (hd != hoverDim_) {
        hoverDim_ = hd;
        v->update();
    }
    if (w_.mode() == Mode::Mate) {
        int hh = mateHandleAt(e->position());
        if (hh < 0) updateMateHandles(v->pickAt(e->position().toPoint(), true, true, true), e->position().toPoint());
        if (hh != hoverHandle_) {
            hoverHandle_ = hh;
            v->update();
        }
        if (hh >= 0) {
            v->setHover({});
            return true;
        }
    } else if (!handles_.empty()) {
        handles_.clear();
        handleFace_ = {};
        hoverHandle_ = -1;
    }
    v->setHover(v->pickAt(e->position().toPoint(), true, true, true));
    return true;
}

void PartTool::updateMateHandles(const PickTarget& hovered, const QPoint& pos) {
    if (hovered.kind == PickTarget::Kind::Face && hovered == handleFace_) return;
    const bool had = !handles_.empty();
    handles_.clear();
    handleFace_ = {};
    if (hovered.kind == PickTarget::Kind::Face)
        for (const auto& h : w_.mateFaceHandles(hovered, pos)) {
            Handle hd{h.target, h.kind, h.at, h.point, h.dir};
            const auto& cam = w_.viewport()->camera();
            const double clear = MATE_HANDLE_PX + 4, step = 2 * cam.mmPerPx();
            for (int i = 0; hd.kind == 0 && i < 200; ++i) {
                const QPointF s = cam.project(hd.at);
                if (std::hypot(s.x() - pos.x(), s.y() - pos.y()) >= clear) break;
                hd.at += hd.dir * float(step);
            }
            handles_.push_back(hd);
            handleFace_ = hovered;
        }
    if (had || !handles_.empty()) w_.viewport()->update();
}

int PartTool::mateHandleAt(const QPointF& p) const {
    if (w_.mode() != Mode::Mate) return -1;
    const auto& cam = w_.viewport()->camera();
    const double r = MATE_HANDLE_PX / 2.0 + 2;
    for (size_t i = 0; i < handles_.size(); ++i) {
        const QPointF s = cam.project(handles_[i].at);
        if (std::hypot(s.x() - p.x(), s.y() - p.y()) <= r) return int(i);
    }
    return -1;
}

std::vector<std::pair<PickTarget, QPointF>> PartTool::mateHandlesScreen() const {
    std::vector<std::pair<PickTarget, QPointF>> out;
    if (w_.mode() != Mode::Mate) return out;
    for (const auto& h : handles_) out.push_back({h.target, w_.viewport()->camera().project(h.at)});
    return out;
}

void PartTool::paintMateHandles(QPainter& p) {
    if (w_.mode() != Mode::Mate || handles_.empty()) return;
    const auto& cam = w_.viewport()->camera();
    const float L = float(w_.viewport()->planeHalf());
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    for (size_t i = 0; i < handles_.size(); ++i) {
        const Handle& h = handles_[i];
        const QColor c = int(i) == hoverHandle_ ? COLOR_SELECTED.color : COLOR_HOVER.color;
        const QPointF s = cam.project(h.at);
        QPointF u(1, 0);
        if (h.kind == 0) {
            p.setPen(QPen(c, EDGE_SELECTED_WIDTH_PX, Qt::DashDotLine));
            const QPointF a = cam.project(h.point - h.dir * L), b = cam.project(h.point + h.dir * L);
            p.drawLine(a, b);
            const QPointF ab = b - a;
            if (const double n = std::hypot(ab.x(), ab.y()); n > 1e-9) u = ab / n;
        }
        const double r = MATE_HANDLE_PX / 2.0;
        p.setPen(QPen(c, 2));
        p.setBrush(QColor(255, 255, 255, 220));
        p.drawEllipse(s, r, r);
        p.setBrush(Qt::NoBrush);
        if (h.kind == 0) p.drawLine(s - u * (r - 2), s + u * (r - 2));
        else if (h.kind == 1) {
            p.setBrush(c);
            p.drawEllipse(s, 2.5, 2.5);
            p.setBrush(Qt::NoBrush);
        } else {
            const double k = (r - 3) / std::sqrt(2.0);
            p.drawLine(s + QPointF(-k, -k), s + QPointF(k, k));
            p.drawLine(s + QPointF(-k, k), s + QPointF(k, -k));
        }
    }
    p.restore();
}

bool PartTool::mouseRelease(QMouseEvent* e) {
    if (e->button() == Qt::RightButton && w_.mode() != Mode::Sketch) {
        if (w_.mode() == Mode::Part && w_.annotationsShown())
            if (const auto id = ownAnnotation(w_.annotationOverlay().hit(e->position()))) {
                w_.annotationMenuFromView(*id, e->globalPosition().toPoint());
                return true;
            }
        w_.showPickOtherMenu(e->position().toPoint(), e->globalPosition().toPoint());
        return true;
    }
    if (e->button() != Qt::LeftButton) return false;
    if (chainRelease_) {
        chainRelease_ = false;
        return true;
    }
    if (dragCancelled_) {
        dragCancelled_ = false;
        boxArmed_ = false;
        pmiDrag_.clear();
        dragInstance_.clear();
        return true;
    }
    if (pulling_) {
        pulling_ = false;
        if ((e->position().toPoint() - press_).manhattanLength() > DRAG_THRESHOLD_PX) {
            w_.freeManipEnd();
            return true;
        }
        w_.freeManipCancel();
    }
    if (boxing_) {
        boxing_ = boxArmed_ = false;
        boxCur_ = e->position().toPoint();
        w_.boxSelectInstances(QRectF(QPointF(press_), QPointF(boxCur_)).normalized(), boxCur_.x() >= press_.x(),
                              e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier), boxCur_);
        w_.viewport()->update();
        return true;
    }
    boxArmed_ = false;
    if (placing_) {
        placing_ = false;
        placeKey_.clear();
        w_.viewport()->update();
        return true;
    }
    placeKey_.clear();
    if (dimDragging_) {
        dimDragging_ = false;
        const FeatureLengthDim d = *dimDrag_;
        dimDrag_.reset();
        w_.viewport()->update();
        if (std::abs(dimValue_ - dimFrame_.value0) < 1e-12) return true;
        api::Session& s = w_.model().session();
        auto def = api_features::of(s).featureDefinition(d.feature);
        if (!def) return true;
        Json j = *def;
        j[Json::json_pointer(d.param)] = featureDimDragText(dimFrame_, dimValue_, api_variables::of(s).units()).toStdString();
        api::core(s).beginGroup(d.undoGroup);
        const Status r = api_features::of(s).updateFeature(d.feature, j);
        api::core(s).endGroup();
        if (!r) w_.feedback().fail(r.error(), FailDetails());
        return true;
    }
    dimDrag_.reset();
    if (pmiMoving_) {
        const std::string id = pmiDrag_;
        pmiDrag_.clear();
        pmiMoving_ = false;
        const QPointF dd = e->position() - QPointF(press_);
        w_.annotationDragEnd(id, pmiByAnchor_, ((pmiByAnchor_ ? pmiA0_ : pmiL0_) + dd).toPoint());
        return true;
    }
    pmiDrag_.clear();
    if (dragging_) {
        dragging_ = false;
        dragInstance_.clear();
        w_.instanceDragEnd();
        return true;
    }
    dragInstance_.clear();
    if (manip_ || manipCancelled_) {
        const bool click = manip_ && (e->position().toPoint() - press_).manhattanLength() <= DRAG_THRESHOLD_PX;
        const bool dragged = manip_ && !click;
        manip_ = manipCancelled_ = false;
        w_.viewport()->update();
        if (dragged)
            if (LengthManipulatorSource* src = w_.lengthSource();
                src && !parseDecimal(text0_) && !text0_.trimmed().isEmpty() && src->manipulatorText() != text0_) {
                const QString was = text0_;
                const bool flip = rev0_;
                w_.showToast(text("ui.manip.exprReplaced", {{"expr", was}, {"value", src->manipulatorText()}}), false,
                             {{text("action.restoreExpression"), [this, was, flip] {
                                   if (LengthManipulatorSource* s = w_.lengthSource()) s->restoreManipulator(was, flip);
                               }}});
            }
        if (!click) return true;
        if (LengthManipulatorSource* src = w_.lengthSource()) src->restoreManipulator(text0_, rev0_);
    }
    if ((e->position().toPoint() - press_).manhattanLength() > DRAG_THRESHOLD_PX) return true;
    View* v = w_.viewport();
    if (w_.mode() == Mode::Part && w_.annotationsShown())
        if (const auto id = ownAnnotation(w_.annotationOverlay().hit(e->position()))) {
            w_.selectAnnotationFromView(*id);
            return true;
        }
    if (const auto i = featureDimAt(e->position()); i && w_.mode() == Mode::Part) {
        const auto dims = featureDims();
        if (!dimEdit_) {
            dimEdit_.reset(app_features::createFeatureDimensionEdit(w_.model().session(), *v));
            dimEdit_->edit()->onHint(&w_, [this](const QString& t) { w_.setPrompt(t); });
            dimEdit_->edit()->onCommandFailed(&w_,
                             [this](const Error& e, const QString& t) { w_.feedback().fail(e, FailDetails().saying(t)); });
            dimEdit_->onCommandFailed(&w_, [this](const Error& e, const QString& t) {
                w_.feedback().fail(e, t.isEmpty() ? FailDetails() : FailDetails().saying(t));
            });
        }
        openFeatureDimensionEdit(*dimEdit_, dims[*i].dim, dims[*i].screen.label);
        v->update();
        return true;
    }
    if (const int hi = mateHandleAt(e->position()); hi >= 0 && hi == hoverHandle_) {
        dispatch(handles_[size_t(hi)].target, e->position().toPoint(), e->modifiers() & ~Qt::KeyboardModifiers(Qt::AltModifier));
        return true;
    }
    if (!(e->modifiers() & Qt::AltModifier))
        if (const auto tp = w_.takeTabPick(e->position().toPoint())) {
            dispatch(*tp, e->position().toPoint(), e->modifiers());
            w_.notePickApplied();
            return true;
        }
    w_.dropTabPick();
    const PickTarget t = w_.cycledPick(e->position().toPoint(), e->modifiers(), v->pickAt(e->position().toPoint(), true, true, true));
    dispatch(t, e->position().toPoint(), e->modifiers() & ~Qt::KeyboardModifiers(Qt::AltModifier));
    w_.notePickApplied();
    return true;
}

void PartTool::dispatch(const PickTarget& t, const QPoint& at, Qt::KeyboardModifiers mods) {
    View* v = w_.viewport();
    const bool pick = w_.mode() == Mode::PickPlane;
    w_.noteViewClick(at);
    if (isInstanceLevel(t)) {
        w_.selectInstanceLevel(t.body);
        return;
    }
    if (w_.mode() == Mode::FeatureEdit) {
        w_.pickedInFeatureEdit(t);
        return;
    }
    if (w_.commandPanel()) {
        w_.setPickModifiers(mods);
        w_.pickedInPanel(t, v->pointUnder(at));
        w_.setPickModifiers(Qt::NoModifier);
        return;
    }
    if (w_.mode() == Mode::Properties) {
        w_.faceClickedInProperties(t);
        return;
    }
    if (pick) {
        w_.pickedInPickPlane(t, mods & Qt::ControlModifier);
        return;
    }
    std::set<PickTarget> sel = v->selection();
    const bool add = mods & (Qt::ControlModifier | Qt::ShiftModifier);
    w_.noteInstanceClick(sel, t, add);
    if (t.kind == PickTarget::Kind::None) {
        if (!add) sel.clear();
    } else if (add) {
        if (const auto prev = w_.cyclePrevious(); prev && !(*prev == t)) {
            sel.erase(*prev);
            sel.insert(t);
        } else if (!sel.erase(t)) sel.insert(t);
    } else {
        sel = {t};
    }
    v->setSelection(sel);
    const QSignalBlocker block(w_.tree()->treeWidget());
    if (!add) w_.tree()->treeWidget()->clearSelection();
    else
        for (auto* it : w_.tree()->treeWidget()->selectedItems()) {
            const QString k = it->data(0, FeatureTreeRole::KindRole).toString();
            if (k == "plane" || k == "origin" || k == "axis" || k == "weld") it->setSelected(false);
        }
    for (const auto& s : sel)
        if (w_.treeMirrored(s))
            if (QTreeWidgetItem* it = w_.tree()->itemById(s.name)) it->setSelected(true);
    w_.tree()->treeWidget()->viewport()->update();
    w_.viewSelectionPicked(at);
}

namespace {
constexpr double MANIP_LABEL_OFFSET_PX = 14;
}

bool PartTool::keyPress(QKeyEvent* e) {
    if (e->key() != Qt::Key_Escape) return false;
    if (cancelDrag()) return true;
    if (!manip_) return false;
    if (LengthManipulatorSource* src = w_.lengthSource()) src->restoreManipulator(text0_, rev0_);
    manip_ = false;
    manipCancelled_ = true;
    hoverManip_ = false;
    w_.viewport()->update();
    return true;
}

bool PartTool::cancelDrag() {
    bool any = false;
    if (dragging_) {
        dragging_ = false;
        w_.instanceDragCancel();
        any = true;
    }
    dragInstance_.clear();
    if (pulling_) {
        pulling_ = false;
        w_.freeManipCancel();
        any = true;
    }
    if (boxing_) {
        boxing_ = boxArmed_ = false;
        any = true;
    }
    if (pmiMoving_) {
        pmiMoving_ = false;
        w_.annotationOverlay().clearDragPreview();
        any = true;
    }
    if (dimDragging_) {
        dimDragging_ = false;
        any = true;
    }
    dimDrag_.reset();
    if (placing_) {
        dimPlace_[placeKey_] = placeFrame_.place0;
        placing_ = false;
        any = true;
    }
    placeKey_.clear();
    if (any) {
        pmiDrag_.clear();
        dragCancelled_ = true;
        w_.viewport()->update();
    }
    return any;
}

void PartTool::closeFeatureDimensionField() {
    if (dimEdit_ && dimEdit_->edit()->isOpen()) dimEdit_->edit()->finish(false);
}

bool PartTool::dragging() const { return dragging_ || pulling_ || boxing_ || pmiMoving_ || manip_ || dimDragging_ || placing_; }

void PartTool::armPlacement(const FeatureLengthDim& d) {
    if (const auto g = featureDimPlaceDrag(d, w_.viewport()->camera())) {
        placeKey_ = d.feature + "|" + d.param;
        placeFrame_ = *g;
        boxArmed_ = false;
        pmiDrag_.clear();
    }
}

std::optional<std::pair<QString, QPointF>> PartTool::manipLabel() const {
    const auto u = api_variables::of(w_.model().session()).units();
    if (dimDragging_) {
        const QString value = featureDimDragText(dimFrame_, dimValue_, u);
        const QPointF at = manipCur_ + QPointF(MANIP_LABEL_OFFSET_PX, -MANIP_LABEL_OFFSET_PX);
        if (dimFrame_.angular)
            return std::pair{u.angle == expr::AngleUnit::deg ? value + QChar(0x00B0) : value + " " + QString::fromLatin1(expr::angleUnitName(u.angle)), at};
        return std::pair{value + " " + (u.length == expr::LengthUnit::mm ? QString(txt("ui.common.mm2")) : QString::fromLatin1(expr::lengthUnitName(u.length))), at};
    }
    if (!manip_) return std::nullopt;
    const LengthManipulatorSource* src = w_.lengthSource();
    if (!src) return std::nullopt;
    const QString value = src->manipulatorText();
    const QPointF at = manipCur_ + QPointF(MANIP_LABEL_OFFSET_PX, -MANIP_LABEL_OFFSET_PX);
    if (src->manipulatorAngular())
        return std::pair{u.angle == expr::AngleUnit::deg ? value + QChar(0x00B0) : value + " " + QString::fromLatin1(expr::angleUnitName(u.angle)), at};
    const QString unit = u.length == expr::LengthUnit::mm ? QString(txt("ui.common.mm2")) : QString::fromLatin1(expr::lengthUnitName(u.length));
    return std::pair{value + " " + unit, at};
}

void PartTool::paint(QPainter& p) {
    if (const auto lbl = manipLabel()) {
        const QRectF r = QRectF(p.fontMetrics().boundingRect(lbl->first)).adjusted(-4, -2, 4, 2).translated(lbl->second);
        p.setPen(QPen(COLOR_MANIP.color, 1));
        p.setBrush(QColor(255, 255, 255, 230));
        p.drawRect(r);
        p.setPen(COLOR_MANIP.color);
        p.drawText(r, Qt::AlignCenter, lbl->first);
        p.setBrush(Qt::NoBrush);
    }
    if (const auto m = w_.manipulatorScreen()) {
        const QColor c = (hoverManip_ || manip_) ? COLOR_HOVER.color : COLOR_MANIP.color;
        p.setPen(QPen(c, 2.5));
        p.drawLine(m->first, m->second);
        const QPointF ab = m->second - m->first;
        const double len = std::hypot(ab.x(), ab.y());
        const QPointF u = ab / len, nrm(-u.y(), u.x());
        QPolygonF cone{m->second + u * 12, m->second + nrm * 5, m->second - nrm * 5};
        p.setBrush(c);
        p.drawPolygon(cone);
        p.setBrush(Qt::NoBrush);
    }
    paintFreeManip(p);
    paintMateHandles(p);
    if (boxing_) {
        QColor fill = COLOR_SELECTED.color;
        fill.setAlpha(BOX_FILL_ALPHA);
        p.setPen(QPen(COLOR_SELECTED.color, 1, boxCur_.x() >= press_.x() ? Qt::SolidLine : Qt::DashLine));
        p.setBrush(fill);
        p.drawRect(QRectF(QPointF(press_), QPointF(boxCur_)).normalized());
        p.setBrush(Qt::NoBrush);
    }
    if (w_.annotationsShown())
        w_.annotationOverlay().paint(p, w_.viewport()->camera(), w_.selectedAnnotation(),
                                     [this](const QVector3D& q) { return w_.viewport()->pointVisible(q); });
    if (dimEdit_ && dimEdit_->edit()->isOpen() && w_.mode() != Mode::Part) dimEdit_->edit()->finish(false);
    if (w_.mode() == Mode::Sketch) return;
    paintSelection(p);
    for (const auto& id : w_.tree()->shownSketches())
        if (id != w_.hoveredSketch()) paintSketchCurves(p, id, COLOR_SK_FULL.color);
    paintFeatureDims(p);
}

std::vector<std::vector<Point2>> sketchEntityPolylines(const sketch::Entity& e, const sketch::SolvedState& st, const sketch::SketchData* s) {
    std::vector<std::vector<Point2>> out;
    auto P = [&](const std::string& pid) {
        auto it = st.points.find(pid);
        return it != st.points.end() ? it->second : Point2::Zero();
    };
    auto add = [&](std::vector<Point2> pl) {
        if (pl.size() >= 2) out.push_back(std::move(pl));
    };
    if (e.type == sketch::EntityType::Line) add({P(e.p1), P(e.p2)});
    if (e.type == sketch::EntityType::Text)
        for (const auto& pl : s ? sketchTextPolylines(*s, e, st) : textPolylines(e, P(e.center))) add(pl);
    if (sketch::isEllipseType(e.type)) {
        auto it = st.ellipses.find(e.id);
        const auto sh = it != st.ellipses.end() ? it->second : sketch::SolvedState::EllipseShape{e.rx, e.ry, e.angle};
        add(e.type == sketch::EntityType::EllipseArc ? ellipseArcPolyline(P(e.center), sh, P(e.start), P(e.end), 96)
                                                     : ellipsePolyline(P(e.center), sh, 96));
    }
    if (e.type == sketch::EntityType::Bezier || e.type == sketch::EntityType::BSpline) add(splinePolyline(e, P));
    if (e.type == sketch::EntityType::Circle || e.type == sketch::EntityType::Arc) {
        const Point2 c = P(e.center);
        double r = e.r, a0 = 0, a1 = 2 * std::numbers::pi;
        if (auto it = st.radii.find(e.id); it != st.radii.end()) r = it->second;
        if (e.type == sketch::EntityType::Arc) {
            const Point2 s0 = P(e.start) - c, s1 = P(e.end) - c;
            r = s0.norm();
            a0 = std::atan2(s0.y(), s0.x());
            a1 = std::atan2(s1.y(), s1.x());
            if (a1 <= a0) a1 += 2 * std::numbers::pi;
        }
        std::vector<Point2> pl;
        for (int i = 0; i <= 96; ++i) {
            const double a = a0 + (a1 - a0) * i / 96;
            pl.push_back(c + Point2(r * std::cos(a), r * std::sin(a)));
        }
        add(pl);
    }
    return out;
}

std::vector<std::vector<QVector3D>> sketchWorldPolylines(const api::Session& session, const std::string& id) {
    std::vector<std::vector<QVector3D>> out;
    const auto d = api::core(session).document().document;
    const auto f = d->active().find(id);
    auto st = api_sketch::of(session).sketchState(id);
    if (!f || !st || !f->sketchData()) return out;
    auto W = [&](const Point2& q) {
        const Point3 wp = st->frame.toWorld(q);
        return QVector3D(float(wp.x()), float(wp.y()), float(wp.z()));
    };
    auto add = [&](const std::vector<Point2>& pl) {
        if (pl.size() < 2) return;
        std::vector<QVector3D> w;
        w.reserve(pl.size());
        for (const auto& q : pl) w.push_back(W(q));
        out.push_back(std::move(w));
    };
    for (const auto& e : f->sketchData()->entities) {
        if (e.construction) continue;
        for (const auto& pl : sketchEntityPolylines(e, st->result.state, f->sketchData())) add(pl);
    }
    return out;
}

void PartTool::paintSketchCurves(QPainter& p, const std::string& id, const QColor& color) {
    const Camera& cam = w_.viewport()->camera();
    p.setPen(QPen(color, SK_LINE_PX));
    for (const auto& pl : sketchWorldPolylines(w_.model().session(), id)) {
        QPainterPath path;
        for (size_t i = 0; i < pl.size(); ++i) i == 0 ? path.moveTo(cam.project(pl[i])) : path.lineTo(cam.project(pl[i]));
        p.drawPath(path);
    }
}

void PartTool::paintFeatureDims(QPainter& p) {
    const auto dims = featureDims();
    for (size_t i = 0; i < dims.size(); ++i) {
        QColor col = COLOR_DIM.color;
        if (auto st = api_features::of(w_.model().session()).featureStatus(dims[i].dim.feature)) {
            std::string param = dims[i].dim.param.substr(dims[i].dim.param.rfind('/', 0) == 0 ? 1 : 0);
            std::replace(param.begin(), param.end(), '/', '.');
            if (auto kind = paramMessage(st->messages, param)) col = (*kind ? COLOR_ERROR : COLOR_WARNING).color;
        }
        paintFeatureDim(p, dims[i].screen, hoverDim_ == i ? COLOR_HOVER.color : col);
    }
}

std::vector<PartTool::ShownFeatureDim> PartTool::featureDims() const {
    std::vector<ShownFeatureDim> out;
    const bool panel = w_.mode() == Mode::FeatureEdit;
    if (w_.mode() != Mode::Part && !panel) return out;
    auto& session = w_.model().session();
    const auto units = api_variables::of(session).units();
    const Camera& cam = w_.viewport()->camera();
    const auto* fp = panel ? dynamic_cast<const FeaturePanelAccess*>(w_.commandPanel()) : nullptr;
    const std::string panelFeature = fp && fp->editing() ? *fp->editing() : std::string();
    if (panel && panelFeature.empty()) return out;
    for (auto& d : featureLengthDims(session, panel ? std::vector<std::string>{} : w_.tree()->shownSketches(), panelFeature)) {
        if (const auto it = dimPlace_.find(d.feature + "|" + d.param); it != dimPlace_.end()) d.place = it->second;
        if (auto s = layoutFeatureDim(d, cam, units)) out.push_back({std::move(d), std::move(*s)});
    }
    return out;
}

std::optional<size_t> PartTool::featureDimAt(const QPointF& p) const {
    const auto dims = featureDims();
    for (size_t i = dims.size(); i-- > 0;)
        if (dims[i].screen.label.contains(p)) return i;
    return std::nullopt;
}

std::optional<size_t> PartTool::featureDimLineAt(const QPointF& p) const {
    const auto dims = featureDims();
    for (size_t i = dims.size(); i-- > 0;)
        if (featureDimLineHit(dims[i].screen, p)) return i;
    return std::nullopt;
}

void PartTool::paintFreeManip(QPainter& p) {
    const auto c = w_.freeManipulatorScreen();
    if (!c) return;
    const QColor col = (hoverFree_ || pulling_) ? COLOR_HOVER.color : COLOR_MANIP.color;
    const double a = FREE_MANIP_PX * 0.6, h = 5;
    p.setPen(QPen(col, 2));
    p.setBrush(col);
    for (const QPointF u : {QPointF(1, 0), QPointF(-1, 0), QPointF(0, 1), QPointF(0, -1)}) {
        const QPointF tip = *c + u * a, nrm(-u.y(), u.x());
        p.drawLine(*c, tip);
        p.drawPolygon(QPolygonF{tip + u * h * 1.6, tip + nrm * h, tip - nrm * h});
    }
    p.setBrush(Qt::NoBrush);
    const double r = FREE_MANIP_PX;
    const QRectF box(c->x() - r, c->y() - r, 2 * r, 2 * r);
    p.drawArc(box, 30 * 16, 300 * 16);
    const double end = 330 * std::numbers::pi / 180;
    const QPointF tip(c->x() + r * std::cos(end), c->y() - r * std::sin(end));
    const QPointF tan(std::sin(end), std::cos(end));
    const QPointF nrm(-tan.y(), tan.x());
    p.setBrush(col);
    p.drawPolygon(QPolygonF{tip + tan * h * 1.6, tip + nrm * h, tip - nrm * h});
    p.setBrush(Qt::NoBrush);
}

void PartTool::paintSelection(QPainter& p) {
    View* v = w_.viewport();
    const Camera& cam = v->camera();
    auto hl = [&](const DrawSketchPick& sp) -> std::optional<QColor> {
        const PickTarget t{PickTarget::Kind::SketchEntity, sp.sketch, sp.entity};
        if (v->selection().count(t)) return COLOR_SELECTED.color;
        if (v->hovered(t)) return COLOR_HOVER.color;
        return std::nullopt;
    };
    for (const auto& sp : v->sketchPicks()) {
        const auto c = hl(sp);
        if (sp.kind == DrawSketchPick::Kind::Point) {
            const QPointF q = cam.project(sp.points[0]);
            const double r = c ? SK_POINT_PX : SK_POINT_PX / 2.0;
            p.fillRect(QRectF(q.x() - r / 2, q.y() - r / 2, r, r), c ? *c : COLOR_SK_FULL.color);
            continue;
        }
        if (!sp.construction && !c) continue;
        QPen pen(c ? *c : COLOR_DIM_WEAK.color, c ? EDGE_SELECTED_WIDTH_PX : 1.0, sp.construction ? Qt::DashDotLine : Qt::SolidLine);
        p.setPen(pen);
        QPainterPath path;
        for (size_t i = 0; i < sp.points.size(); ++i) i == 0 ? path.moveTo(cam.project(sp.points[i])) : path.lineTo(cam.project(sp.points[i]));
        p.drawPath(path);
    }
    bool pending = false;
    if (const api::SelectionPreview* pr = w_.selectionPreview(&pending)) paintCandidate(p, *pr, COLOR_CANDIDATE.color);
    if (const api::SelectionPreview* g = w_.selectionGhost()) {
        QColor c = COLOR_CANDIDATE.color;
        c.setAlphaF(CANDIDATE_GHOST_ALPHA);
        paintCandidate(p, *g, c);
    }
}

void PartTool::paintCandidate(QPainter& p, const api::SelectionPreview& prv, const QColor& col) {
    View* v = w_.viewport();
    const Camera& cam = v->camera();
    const api::SelectionPreview* pr = &prv;
    auto P = [&](const Point3& q) { return cam.project(QVector3D(float(q.x()), float(q.y()), float(q.z()))); };
    auto arrow = [&](const QPointF& a, const QPointF& b, Qt::PenStyle style) {
        p.setPen(QPen(col, 2, style));
        p.drawLine(a, b);
        const QPointF ab = b - a;
        const double len = std::hypot(ab.x(), ab.y());
        if (len < 1) return;
        const QPointF u = ab / len, n(-u.y(), u.x());
        p.setBrush(col);
        p.setPen(QPen(col, 1));
        p.drawPolygon(QPolygonF{b + u * 10, b + n * 4, b - n * 4});
        p.setBrush(Qt::NoBrush);
    };
    const double half = v->planeHalf();
    if (pr->plane) {
        const Plane& pl = *pr->plane;
        const Point3 c0(cam.center.x(), cam.center.y(), cam.center.z());
        const Point3 c = c0 - (c0 - pl.origin).dot(pl.normal) * pl.normal;
        QPolygonF sq;
        for (auto [a, b] : {std::pair{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}) sq << P(c + half * (a * pl.x + b * pl.y));
        QColor fill = col;
        fill.setAlphaF(CANDIDATE_ALPHA);
        p.setBrush(fill);
        p.setPen(QPen(col, 1.5, Qt::DashLine));
        p.drawPolygon(sq);
        p.setBrush(Qt::NoBrush);
        arrow(P(c), P(c + 0.4 * half * pl.normal), Qt::SolidLine);
    }
    if (pr->axis) {
        const auto& [pt, d] = *pr->axis;
        p.setPen(QPen(col, 2, Qt::DashDotLine));
        p.drawLine(P(pt - half * d), P(pt + half * d));
    }
    if (pr->dir) {
        const auto& [pt, d] = *pr->dir;
        arrow(P(pt), P(pt + 0.5 * half * d), Qt::DashLine);
    }
    if (pr->point) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(col, 2));
        p.drawEllipse(P(*pr->point), CANDIDATE_POINT_PX / 2.0, CANDIDATE_POINT_PX / 2.0);
    }
}

}
