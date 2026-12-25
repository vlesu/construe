// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"
#include "app_agent/access.h"
#include "app_features/feature_panel_frame_api.h"
#include "app_library/candidates_api.h"

#include <QMenu>

#include "app_widgets/captions.h"
#include "app_widgets/command_menu.h"
#include "app_widgets/icons.h"
#include "app_view/selection_filter.h"
#include "app_widgets/session_log_api.h"

#include "app_features/feature_panel_api.h"
#include "app_features/feature_tree_api.h"
#include "app/part_tool.h"
#include "app_assembly/mate_panel_api.h"
#include "app_widgets/messages.h"
#include "app_view/selection_hint.h"
#include "app_widgets/selection_field_api.h"
#include "app_widgets/theme.h"
#include "api/core.h"
#include "api_assembly/assembly_state.h"
#include "api_geometry/geometry.h"
#include "api_sketch/sketch.h"
#include "sketch/sketch3d.h"
#include "kernel/queries.h"

#include <QKeyEvent>
#include <QLabel>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>

#include <cmath>
#include <numbers>
#include <set>

namespace construe::app {

namespace {
constexpr int SKETCH3D_CURVE_SAMPLES = 32;
}

SelectionHint* MainWindow::selectionBubble() {
    if (!selBubble_) {
        selBubble_ = createSelectionHint(view_);
        connect(selBubble_, &SelectionHint::yes, this, [this] { selectionYes(); });
        connect(selBubble_, &SelectionHint::next, this, [this] { selectionNext(1); });
        connect(selBubble_, &SelectionHint::reset, this, [this] { selectionReset(); });
    }
    return selBubble_;
}

app_widgets::SelectionField& MainWindow::sketchSelection() {
    if (!sketchSel_) {
        sketchSel_ = app_widgets::createSelectionField(model_->session(), "plane");
        sketchSel_->setAlwaysConfirm(true);
    }
    return *sketchSel_;
}

void MainWindow::setActiveSelection(app_widgets::SelectionField* f) {
    selField_ = f;
    updateSelectionUi();
}

void MainWindow::updateSelectionUi() {
    SelectionHint* b = selectionBubble();
    const bool live = selField_ && (mode_ == Mode::PickPlane || mode_ == Mode::FeatureEdit || mode_ == Mode::Section);
    if (!live || (!selField_->pending() && !(selField_->hasSet() && !selField_->hasValue() && !selField_->hint().isEmpty()))) {
        b->hide();
        view_->update();
        return;
    }
    const api::StateRef st = mode_ == Mode::FeatureEdit && panel_ ? panel_->selectionState() : api::StateRef::final();
    if (const auto* c = selField_->current()) {
        QString t = candidateLabel(model_->session(), *c, st);
        if (selField_->variantCount() > 1)
            t += " " + text("ui.sel.counter", {{"k", QString::number(selField_->variantIndex() + 1)}, {"n", QString::number(selField_->variantCount())}});
        b->showAt(selAt_, t, true, selField_->variantCount());
        setPrompt(text("ui.sel.pendingStatus", {{"label", t}}));
    } else {
        b->showAt(selAt_, selField_->hint(), false, 0);
        setPrompt(selField_->hint());
    }
    view_->update();
}

const api::SelectionPreview* MainWindow::selectionPreview(bool* pending) const {
    if (!selField_ || (mode_ != Mode::PickPlane && mode_ != Mode::FeatureEdit && mode_ != Mode::Section)) return nullptr;
    if (const auto* c = selField_->current()) {
        if (pending) *pending = true;
        return &c->preview;
    }
    if (pending) *pending = false;
    return selField_->valuePreview() ? &*selField_->valuePreview() : nullptr;
}

void MainWindow::updateSelectionGhost() {
    const bool had = ghost_.has_value();
    ghost_.reset();
    app_widgets::SelectionField* f = selField_;
    if (!f && mode_ == Mode::PickPlane) f = &sketchSelection();
    if (f && !f->pending() && (mode_ == Mode::PickPlane || mode_ == Mode::FeatureEdit || mode_ == Mode::Section)) {
        const std::string ref = pickRef(assemblyPick(view_->hover()));
        const api::StateRef st = mode_ == Mode::FeatureEdit && panel_ ? panel_->selectionState() : api::StateRef::final();
        if (!ref.empty())
            if (auto c = f->probe(ref, st)) ghost_ = c->preview;
    }
    if (had || ghost_) view_->update();
}

void MainWindow::selectionYes() {
    if (!selField_ || !selField_->pending()) return;
    if (mode_ == Mode::PickPlane && selField_ == sketchSel_.get()) {
        const api::SelectionCandidate c = *selField_->current();
        selField_->clear();
        selField_ = nullptr;
        selectionBubble()->hide();
        if (viewPlanePick_) {
            if (!c.preview.plane) return;
            const Vec3 n = c.preview.plane->normal.normalized();
            finishViewPlanePick(api::Json{{"orientation", "plane"}, {"normal", {n.x(), n.y(), n.z()}}});
            return;
        }
        auto r = api_sketch::of(model_->session()).createSketch(c.value, c.aux);
        if (!r) {
            feedback_->fail(r.error());
            return;
        }
        view_->setSelection({});
        editSketch(*r);
        return;
    }
    if (mode_ == Mode::FeatureEdit && selField_ == baseSel_.get()) {
        const api::SelectionCandidate c = *selField_->current();
        selectionBubble()->hide();
        openBaseSketch(c.value, c.aux);
        return;
    }
    selField_->confirm();
    if (mode_ == Mode::FeatureEdit && panel_) panel_->selectionChanged();
    if (mode_ == Mode::Section) section_->selectionChanged();
    syncPanelSelection();
    updateSelectionUi();
}

void MainWindow::selectionNext(int step) {
    if (!selField_ || !selField_->pending()) return;
    selField_->nextVariant(step);
    if (mode_ == Mode::FeatureEdit && panel_) panel_->selectionChanged();
    if (mode_ == Mode::Section) section_->selectionChanged();
    updateSelectionUi();
}

void MainWindow::selectionReset() {
    if (!selField_) return;
    selField_->reset();
    if (mode_ == Mode::FeatureEdit && panel_) panel_->selectionChanged();
    if (mode_ == Mode::Section) section_->selectionChanged();
    if (mode_ == Mode::FeatureEdit && selField_ == baseSel_.get()) view_->setSelection({});
    if (mode_ == Mode::FeatureEdit || mode_ == Mode::Section) syncPanelSelection();
    else view_->setSelection({});
    setPrompt(mode_ == Mode::PickPlane ? text("ui.status.pickPlane") : QString());
    updateSelectionUi();
}

bool MainWindow::selectionEscape() {
    if (!selField_ || (mode_ != Mode::PickPlane && mode_ != Mode::FeatureEdit && mode_ != Mode::Section)) return false;
    if (!selField_->pending() && !(selField_->hasSet() && (selField_->extensible() || mode_ == Mode::PickPlane))) return false;
    selectionReset();
    return true;
}

bool MainWindow::selectionKey(QKeyEvent* k) {
    if (!selField_ || !selField_->pending() || (mode_ != Mode::PickPlane && mode_ != Mode::FeatureEdit && mode_ != Mode::Section)) return false;
    if (k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter) {
        selectionYes();
        return true;
    }
    if (k->key() == Qt::Key_Tab || k->key() == Qt::Key_Backtab) {
        selectionNext(k->key() == Qt::Key_Backtab || (k->modifiers() & Qt::ShiftModifier) ? -1 : 1);
        return true;
    }
    return false;
}

void MainWindow::pickedInPickPlane(const PickTarget& t0, bool ctrl) {
    const PickTarget t = assemblyPick(t0);
    app_widgets::SelectionField& f = sketchSelection();
    if (t.kind == PickTarget::Kind::None) {
        setPrompt(text("ui.status.pickPlane"));
        return;
    }
    if (!ctrl && !f.hasSet()) {
        if (t.kind == PickTarget::Kind::Plane) {
            createSketchOn(t.name);
            return;
        }
        if (t.kind == PickTarget::Kind::Face) {
            auto info = api_geometry::of(model_->session()).topologyInfo(t.name, api::StateRef::final());
            if (info && info->surface && info->surface->kind == kernel::SurfaceInfo::Kind::Plane) {
                createSketchOnFace(t0);
                return;
            }
        }
    }
    const auto outcome = f.click(pickRef(t), api::StateRef::final());
    if (outcome == app_widgets::SelectionField::Outcome::Rejected) {
        setPrompt(f.hint());
        return;
    }
    sketchPickTargets_[pickRef(t)] = t0;
    std::set<PickTarget> sel;
    for (const auto& r : f.picks())
        if (auto it = sketchPickTargets_.find(r); it != sketchPickTargets_.end()) sel.insert(it->second);
    view_->setSelection(sel);
    setActiveSelection(&f);
}

void MainWindow::noteViewClick(const QPoint& at) { selAt_ = at; }

bool MainWindow::sketchPicksActive() const {
    if (mode_ == Mode::PickPlane || mode_ == Mode::Mate || mode_ == Mode::InstancePattern) return true;
    if (mode_ == Mode::Sketch) return sketch_ && sketch_->tool() == SketchEditor::Tool::Project;
    if (mode_ == Mode::Part) return true;
    if (mode_ == Mode::Repair) return true;
    if (mode_ == Mode::Freeform) return true;
    if (mode_ == Mode::Solution || mode_ == Mode::SolutionRecord || mode_ == Mode::Library) return true;
    if (mode_ == Mode::Weld && weld_ && weld_->frame()) return true;
    if (mode_ == Mode::FeatureEdit && panel_ && panel_->picksSketchCurves()) return true;
    return mode_ == Mode::FeatureEdit && (dynamic_cast<PatternPanel*>(panel_) != nullptr || dynamic_cast<LoftPanel*>(panel_) != nullptr ||
                                          dynamic_cast<RevolvePanel*>(panel_) != nullptr || panel_ == frame_ ||
                                          (dynamic_cast<RefGeomPanel*>(panel_) != nullptr &&
                                           (static_cast<RefGeomPanel*>(panel_)->access()->mode() == "normalToCurve" ||
                                            static_cast<RefGeomPanel*>(panel_)->access()->mode() == "planarCurve")));
}

void MainWindow::updateSketchPicks() {
    std::vector<DrawSketchPick> picks;
    if (sketchPicksActive()) {
        auto& session = model_->session();
        const auto d = api::core(session).document().document;
        std::vector<std::string> sketches = tree_->shownSketches();
        if (mode_ == Mode::Weld) sketches.clear();
        if (auto* loft = mode_ == Mode::FeatureEdit ? dynamic_cast<LoftPanel*>(panel_) : nullptr)
            for (const auto& sec : loft->access()->sections())
                if (std::find(sketches.begin(), sketches.end(), sec.sketch) == sketches.end()) sketches.push_back(sec.sketch);
        if (mode_ == Mode::FeatureEdit && panel_ == frame_)
            for (const auto& sk : frame_->skeletonSketches())
                if (std::find(sketches.begin(), sketches.end(), sk) == sketches.end()) sketches.push_back(sk);
        if (auto* rev = mode_ == Mode::FeatureEdit ? dynamic_cast<RevolvePanel*>(panel_) : nullptr)
            if (!rev->access()->sketch().empty() && std::find(sketches.begin(), sketches.end(), rev->access()->sketch()) == sketches.end())
                sketches.push_back(rev->access()->sketch());
        for (const auto& id : sketches) {
            if (mode_ == Mode::Sketch && d->active().indexOf(id) >= d->active().indexOf(sketch_->feature())) continue;
            const auto f = d->active().find(id);
            if (f && f->type() == doc::FeatureType::Sketch3d) {
                if (mode_ == Mode::FeatureEdit && panel_ == sketch3d_ && sketch3d_->access()->editing() == id) continue;
                const auto pr = model_->result();
                const auto it = pr && pr->final ? pr->final->sketches.find(id) : decltype(pr->final->sketches.end()){};
                if (!pr || !pr->final || it == pr->final->sketches.end() || !it->second.space) continue;
                auto Q = [](const Point3& w) { return QVector3D(float(w.x()), float(w.y()), float(w.z())); };
                for (const auto& [pid, w] : it->second.space->points) picks.push_back({id, pid, DrawSketchPick::Kind::Point, false, {Q(w)}});
                for (const auto& cv : it->second.space->curves) {
                    DrawSketchPick p{id, cv.id, DrawSketchPick::Kind::Curve, cv.construction, {}};
                    if (cv.type == sketch3d::EntityType::Line) {
                        p.kind = DrawSketchPick::Kind::Line;
                        p.points = {Q(cv.a), Q(cv.b)};
                    } else {
                        for (int k = 0; k <= SKETCH3D_CURVE_SAMPLES; ++k) p.points.push_back(Q(sketch3d::curvePoint(cv, double(k) / SKETCH3D_CURVE_SAMPLES)));
                    }
                    picks.push_back(std::move(p));
                }
                continue;
            }
            auto st = api_sketch::of(session).sketchState(id);
            if (!f || !f->sketchData() || !st) continue;
            const auto& P = st->result.state.points;
            auto W = [&](const Point2& q) {
                const Point3 w = st->frame.toWorld(q);
                return QVector3D(float(w.x()), float(w.y()), float(w.z()));
            };
            for (const auto& e : f->sketchData()->entities) {
                DrawSketchPick p;
                p.sketch = id;
                p.entity = e.id;
                p.construction = e.construction;
                if (e.type == sketch::EntityType::Point && P.count(e.id)) {
                    p.kind = DrawSketchPick::Kind::Point;
                    p.points = {W(P.at(e.id))};
                } else if (e.type == sketch::EntityType::Line && P.count(e.p1) && P.count(e.p2)) {
                    p.kind = DrawSketchPick::Kind::Line;
                    p.points = {W(P.at(e.p1)), W(P.at(e.p2))};
                } else if (e.type != sketch::EntityType::Point && e.type != sketch::EntityType::Projected) {
                    const auto pls = sketchEntityPolylines(e, st->result.state, f->sketchData());
                    if (pls.empty()) continue;
                    for (size_t k = 0; k + 1 < pls.size(); ++k) {
                        DrawSketchPick q = p;
                        q.kind = DrawSketchPick::Kind::Curve;
                        for (const auto& pt : pls[k]) q.points.push_back(W(pt));
                        picks.push_back(std::move(q));
                    }
                    p.kind = DrawSketchPick::Kind::Curve;
                    for (const auto& pt : pls.back()) p.points.push_back(W(pt));
                } else {
                    continue;
                }
                picks.push_back(std::move(p));
            }
        }
    }
    if (mode_ == Mode::Weld && weld_ && weld_->frame())
        for (const auto& [idx, p] : frameWeldNodes_) {
            DrawSketchPick q;
            q.sketch = *weld_->frame();
            q.entity = "n" + std::to_string(idx);
            q.kind = DrawSketchPick::Kind::Point;
            q.points = {QVector3D(float(p.x()), float(p.y()), float(p.z()))};
            picks.push_back(std::move(q));
        }
    if (mode_ == Mode::Mate && mate_->constructionShown())
        if (const auto a = api_assembly::of(model_->session()).assembly())
            for (const auto& e : a->instances) {
                if (!e.state || e.error || e.hidden || e.suppressed || !e.pattern.empty() || !e.connection.empty()) continue;
                for (const auto& [sid, se] : e.state->sketches) {
                    const auto& P = se.result.state.points;
                    auto W = [&](const Point2& q) {
                        const Point3 w = e.world.apply(se.frame.toWorld(q));
                        return QVector3D(float(w.x()), float(w.y()), float(w.z()));
                    };
                    const std::string sketch = e.path + "/" + sid;
                    if (e.sketchEntities)
                        if (auto es = e.sketchEntities->find(sid); es != e.sketchEntities->end())
                            for (const auto& [eid, v] : es->second) {
                                DrawSketchPick p;
                                p.sketch = sketch;
                                p.entity = eid;
                                p.construction = true;
                                bool ok = true;
                                for (size_t q = 1; q < v.size(); ++q) ok = ok && P.count(v[q]);
                                if (!ok) continue;
                                if (v[0] == "line") {
                                    p.kind = DrawSketchPick::Kind::Line;
                                    p.points = {W(P.at(v[1])), W(P.at(v[2]))};
                                } else if (v[0] == "ellipse" || v[0] == "ellipseArc" || v[0] == "spline") {
                                    if (!e.sketchCurves) continue;
                                    const auto fs = e.sketchCurves->find(sid);
                                    if (fs == e.sketchCurves->end() || !fs->second.count(eid)) continue;
                                    p.kind = DrawSketchPick::Kind::Curve;
                                    for (const auto& q : fs->second.at(eid).polyline) {
                                        const Point3 w = e.world.apply(q);
                                        p.points.push_back(QVector3D(float(w.x()), float(w.y()), float(w.z())));
                                    }
                                } else {
                                    p.kind = DrawSketchPick::Kind::Curve;
                                    const Point2 c = P.at(v[1]);
                                    const auto rit = se.result.state.radii.find(eid);
                                    const double r = rit != se.result.state.radii.end() ? rit->second : v.size() > 2 ? (P.at(v[2]) - c).norm() : 0;
                                    double a0 = 0, a1 = 2 * std::numbers::pi;
                                    if (v[0] == "arc" && v.size() > 3) {
                                        const Point2 s0 = P.at(v[2]) - c, s1 = P.at(v[3]) - c;
                                        a0 = std::atan2(s0.y(), s0.x());
                                        a1 = std::atan2(s1.y(), s1.x());
                                        if (a1 <= a0) a1 += 2 * std::numbers::pi;
                                    }
                                    for (int i = 0; i <= 64; ++i) {
                                        const double ang = a0 + (a1 - a0) * i / 64;
                                        p.points.push_back(W(c + Point2(r * std::cos(ang), r * std::sin(ang))));
                                    }
                                }
                                picks.push_back(std::move(p));
                            }
                    for (const auto& [pid, q] : P) {
                        DrawSketchPick p;
                        p.sketch = sketch;
                        p.entity = pid;
                        p.construction = true;
                        p.kind = DrawSketchPick::Kind::Point;
                        p.points = {W(q)};
                        picks.push_back(std::move(p));
                    }
                }
            }
    view_->setNestedPickable(mode_ == Mode::Mate);
    if (mode_ == Mode::Mate)
        for (const auto& d : api_geometry::of(model_->session()).nestedReferenceGeometry()) {
            if (d.kind != regen::AssemblyDatum::Kind::Sketch) continue;
            const regen::DatumSketch& ds = d.entities;
            auto Q = [](const Point3& w) { return QVector3D(float(w.x()), float(w.y()), float(w.z())); };
            auto pick = [&](const std::string& eid, DrawSketchPick::Kind kind, std::vector<QVector3D> pts) {
                DrawSketchPick p;
                p.sketch = d.node + "/" + d.id;
                p.entity = eid;
                p.kind = kind;
                p.points = std::move(pts);
                picks.push_back(std::move(p));
            };
            for (const auto& [eid, l] : ds.lines) pick(eid, DrawSketchPick::Kind::Line, {Q(l.first), Q(l.second)});
            for (const auto& [eid, c] : ds.circles) {
                std::vector<QVector3D> pts;
                for (int i = 0; i <= 64; ++i) {
                    const double ang = 2 * std::numbers::pi * i / 64;
                    pts.push_back(Q(c.first + c.second * (std::cos(ang) * ds.frame.x + std::sin(ang) * ds.frame.y)));
                }
                pick(eid, DrawSketchPick::Kind::Curve, std::move(pts));
            }
            for (const auto& [eid, c] : ds.curves) {
                std::vector<QVector3D> pts;
                for (const auto& q : c.polyline) pts.push_back(Q(q));
                pick(eid, DrawSketchPick::Kind::Curve, std::move(pts));
            }
            for (const auto& [pid, q] : ds.points) pick(pid, DrawSketchPick::Kind::Point, {Q(q)});
        }
    view_->setSketchPicks(std::move(picks));
}

std::set<PickTarget> MainWindow::selectionItemTargets(const SelectionItem& item) const {
    std::set<PickTarget> out;
    for (const auto& t : item.targets) out.insert(withBody(t));
    if (!item.ref.empty()) {
        const auto f = api::core(model_->session()).document().document->active().find(item.ref);
        if (!f) {
            if (auto t = pickTargetOfRef(item.ref)) {
                out.insert(*t);
            } else {
                for (const auto& b : view_->bodies())
                    if (b.mesh.bodyId.rfind(item.ref + "/", 0) == 0)
                        for (const auto& fr : b.mesh.faceRanges) out.insert({PickTarget::Kind::Face, b.mesh.bodyId, fr.name});
            }
        } else if (f->sketchData()) {
            out.insert({PickTarget::Kind::Region, item.ref, {}});
            out.insert({PickTarget::Kind::SketchEntity, item.ref, {}});
        } else if ((f->type() == doc::FeatureType::Axis || f->type() == doc::FeatureType::Plane)) {
            out.insert({f->type() == doc::FeatureType::Axis ? PickTarget::Kind::Axis : PickTarget::Kind::Plane, {}, item.ref});
        } else {
            const auto g = featureGeometry(item.ref);
            out.insert(g.begin(), g.end());
        }
    }
    return out;
}

void MainWindow::hoverSelectionItem(const SelectionItem* item) {
    std::set<PickTarget> targets;
    std::string sketch;
    if (item) {
        targets = selectionItemTargets(*item);
        for (auto it = targets.begin(); it != targets.end();)
            if (it->name.empty()) sketch = it->body, it = targets.erase(it);
            else ++it;
        if (!sketch.empty())
            for (const auto& r : view_->regions())
                if (r.sketch == sketch) targets.insert({PickTarget::Kind::Region, r.sketch, r.regionId});
    }
    view_->setTreeHover(targets, item != nullptr);
    if (sketch != hoverSketch_) {
        hoverSketch_ = sketch;
        updateRegions();
    }
}

void MainWindow::centerOnSelectionItem(const SelectionItem& item) {
    if (!view_->centerOn(selectionItemTargets(item), !testMode_)) setPrompt(txt("ui.main.theObjectIsNotVisible"));
}

void MainWindow::setSelectionFilter(SelectionFilter f) {
    selFilter_ = f;
    view_->setSelectionFilter(f);
    for (app_drawing::SheetObjects* t : sheetObjects_) t->setSelectionFilter(f);
    if (filterActions_)
        for (QAction* a : filterActions_->actions())
            if (a->objectName() == QString("actionSelFilter") + selectionFilterName(f)) a->setChecked(true);
    traceAction(QString("selection filter %1").arg(selectionFilterName(f)));
    updateFilterButton();
}

void MainWindow::applyFilterKeys() {
    if (!filterActions_ || !appSettings_) return;
    for (SelectionFilter f : allSelectionFilters())
        for (QAction* a : filterActions_->actions())
            if (a->objectName() == QString("actionSelFilter") + selectionFilterName(f))
                a->setShortcut(QKeySequence(appSettings_->value(selectionFilterKeySetting(f)).toString()));
}

void MainWindow::updateFilterButton() {
    QToolButton* b = buttons_.count("selectionFilter") ? buttons_["selectionFilter"] : nullptr;
    if (!b) return;
    b->setIcon(commandIcon(selectionFilterIcon(selFilter_)));
    const CommandPanel* p = commandPanel();
    const bool conflict = p && selectionFilterConflict(selFilter_, p->fieldKinds());
    b->setProperty("filterConflict", conflict);
    if (conflict) {
        b->setToolTip(b->text() + " — " + text("ui.selFilter.conflict"));
        if (!filterBlink_) {
            filterBlink_ = new QTimer(this);
            filterBlink_->setInterval(FILTER_BLINK_MS);
            connect(filterBlink_, &QTimer::timeout, this, [this] {
                filterBlinkOn_ = !filterBlinkOn_;
                if (QToolButton* fb = buttons_["selectionFilter"])
                    fb->setStyleSheet(filterBlinkOn_ ? QString("background: %1;").arg(COLOR_CANCEL.color.name()) : QString());
            });
        }
        if (!filterBlink_->isActive()) {
            filterBlinkOn_ = true;
            b->setStyleSheet(QString("background: %1;").arg(COLOR_CANCEL.color.name()));
            filterBlink_->start();
        }
    } else {
        if (filterBlink_) filterBlink_->stop();
        filterBlinkOn_ = false;
        b->setStyleSheet({});
        b->setToolTip(b->text() + " — " + text("ui.selFilter.tip", {{"filter", QString::fromUtf8(txt(selectionFilterLabel(selFilter_)))}}));
    }
}

std::vector<PickTarget> MainWindow::clickCandidates(const QPoint& pos) const {
    std::vector<PickTarget> c = view_->candidatesAt(pos);
    if (const CommandPanel* p = commandPanel())
        if (const auto kinds = p->fieldKinds(); !kinds.empty())
            std::erase_if(c, [&](const PickTarget& t) { return std::find(kinds.begin(), kinds.end(), t.kind) == kinds.end(); });
    if (mode_ == Mode::Part && assemblyActive() && selFilter_ == SelectionFilter::All) {
        const auto body = std::find_if(c.begin(), c.end(), [](const PickTarget& t) {
            return !t.body.empty() && (t.kind == PickTarget::Kind::Face || t.kind == PickTarget::Kind::Edge || t.kind == PickTarget::Kind::Vertex);
        });
        if (body != c.end())
            for (const std::string& path : instanceLevelsOf(body->body))
                if (tree_->itemById(path)) c.push_back(instanceLevel(path));
    }
    return c;
}

QString MainWindow::candidateCaption(const PickTarget& t) const {
    if (isInstanceLevel(t)) {
        const QTreeWidgetItem* it = tree_->itemById(t.body);
        return it ? it->text(0) : QString::fromStdString(t.body);
    }
    const PickTarget a = assemblyPick(t);
    return objectCaption(model_->session(), pickRef(a), CaptionStyle::List, api::StateRef::final(), a.kind);
}

PickTarget MainWindow::cycledPick(const QPoint& pos, Qt::KeyboardModifiers mods, const PickTarget& first) {
    cyclePrev_.reset();
    const bool alt = mods & Qt::AltModifier, add = mods & (Qt::ControlModifier | Qt::ShiftModifier);
    std::vector<PickTarget> c = clickCandidates(pos);
    if (first.kind != PickTarget::Kind::None) {
        std::erase(c, first);
        c.insert(c.begin(), first);
    }
    const bool samePoint = cycle_.samePoint(pos, c) && view_->selection() == cycleSelection_;
    const bool plainRepeat = samePoint && mode_ == Mode::Part && !assemblyActive() && !add && !alt;
    const bool cont = samePoint && (plainRepeat || alt);
    const auto st = cycle_.click(pos, std::move(c), cont, alt);
    if (st.cycled) {
        if (add) cyclePrev_ = st.previous;
        const PickTarget t = *st.pick;
        setPrompt(text("ui.sel.cycle", {{"name", candidateCaption(t)}, {"k", QString::number(st.index + 1)}, {"n", QString::number(st.count)}}));
        return t;
    }
    return st.pick.value_or(first);
}

void MainWindow::selectInstanceLevel(const std::string& path) {
    view_->setSelection({});
    tree_->treeWidget()->clearSelection();
    if (QTreeWidgetItem* it = tree_->itemById(path)) {
        it->setSelected(true);
        tree_->treeWidget()->scrollToItem(it);
    }
    tree_->treeWidget()->viewport()->update();
}

void MainWindow::notePickApplied() { cycleSelection_ = view_->selection(); }

bool MainWindow::treeMirrored(const PickTarget& t) const {
    using K = PickTarget::Kind;
    if (t.kind != K::Plane && t.kind != K::Origin && t.kind != K::Axis && t.kind != K::Weld) return false;
    const QTreeWidgetItem* it = tree_->itemById(t.name);
    if (!it) return false;
    const QString k = it->data(0, FeatureTreeRole::KindRole).toString();
    if (k == "feature") return treeTarget(k, t.name, false).has_value();
    return k == "plane" || k == "origin" || k == "axis" || k == "weld";
}

void MainWindow::dropGoneFromViewSelection() {
    if (mode_ != Mode::Part || view_->selection().empty()) return;
    using K = PickTarget::Kind;
    std::set<PickTarget> present;
    for (const auto& b : view_->bodies()) {
        for (const auto& f : b.mesh.faceRanges) present.insert({K::Face, b.mesh.bodyId, f.name});
        for (const auto& e : b.mesh.edges) present.insert({K::Edge, b.mesh.bodyId, e.name});
        for (const auto& v : b.mesh.vertices) present.insert({K::Vertex, b.mesh.bodyId, v.name});
    }
    for (const auto& r : view_->regions()) present.insert({K::Region, r.sketch, r.regionId});
    const auto doc = api::core(model_->session()).document().document;
    auto entityExists = [&](const PickTarget& t) {
        const auto f = doc->active().find(t.body);
        return f && f->sketchData() && f->sketchData()->findEntity(t.name);
    };
    std::set<PickTarget> kept;
    bool gone = false;
    for (const auto& t : view_->selection()) {
        const bool checked = t.kind == K::Face || t.kind == K::Edge || t.kind == K::Vertex || t.kind == K::Region;
        if ((checked && !present.count(t)) || (t.kind == K::SketchEntity && !entityExists(t))) gone = true;
        else kept.insert(t);
    }
    if (gone) view_->setSelection(kept);
}

void MainWindow::resetSelectionForNewDocument() {
    if (agentDoc_) agentDoc_->newDocument();
    isolated_.clear();
    isolatedElement_.clear();
    recReports_.clear();
    pendingRecFaces_.reset();
    if (recReport_) recReport_->widget()->close();
    view_->setSelection({});
    {
        const QSignalBlocker block(tree_->treeWidget());
        tree_->treeWidget()->clearSelection();
    }
    tree_->treeWidget()->viewport()->update();
    if (drawingView_) drawingView_->setSelectedView({});
    currentSheet_.clear();
    resetPickCycle();
    cycleSelection_.clear();
    if (unfold_.reset()) syncUnfoldButton();
}

void MainWindow::resetPickCycle() {
    cycle_.reset();
    cyclePrev_.reset();
    dropTabPick();
    dropSheetTabPick();
    if (sketch_) app_sketch::sketchDropTabPick(*sketch_);
}

void MainWindow::showPickOtherMenu(const QPoint& pos, const QPoint& global, bool ask) {
    const std::vector<PickTarget> c = clickCandidates(pos);
    if (ask) {
        if (c.empty() && mode_ != Mode::Part) return;
        QMenu menu(this);
        menu.setObjectName("viewPickMenu");
        menu.setToolTipsVisible(true);
        QAction* repeat = addCommandItem(menu, "actionRepeatLast");
        repeat->setText(lastCommand_.menuText());
        QString why;
        repeat->setEnabled(lastCommandRunnable(&why));
        repeat->setToolTip(repeat->isEnabled() ? repeat->text() : why);
        QAction* other = nullptr;
        if (!c.empty()) {
            menu.addSeparator();
            other = addCommandItem(menu, "actionPickOther");
        }
        QAction* chosen = menu.exec(global);
        if (chosen && chosen == repeat) return repeatLastCommand();
        if (!chosen || chosen != other) return;
    } else if (c.empty()) {
        return;
    }
    QStringList rows;
    for (const auto& t : c) rows << candidateCaption(t);
    const auto chosen = app_library::execCandidateMenu(this, rows, [this, &c](int i) {
        if (i < 0) return view_->setTreeHover({});
        const PickTarget& t = c[size_t(i)];
        view_->setTreeHover(isInstanceLevel(t) ? instanceFaces(*view_, t.body) : std::set<PickTarget>{t}, true);
    }, global);
    if (!chosen) return;
    const PickTarget t = c[size_t(*chosen)];
    cycle_.chose(pos, c, *chosen);
    pickChosenCandidate(t, pos);
}

void MainWindow::pickChosenCandidate(const PickTarget& t, const QPoint& pos) {
    cyclePrev_.reset();
    if (partTool_) partTool_->dispatch(t, pos, Qt::NoModifier);
}

}

namespace construe::app {

void MainWindow::dropSheetSelection(const app_drawing::SheetObjects* keep) {
    for (app_drawing::SheetObjects* t : sheetObjects_)
        if (t != keep) t->select({});
}

app_drawing::SheetObjects* MainWindow::sheetObjectTool(const std::string& kind) const {
    for (app_drawing::SheetObjects* t : sheetObjects_)
        if (kind == t->kind()) return t;
    return nullptr;
}

namespace {

const char* sheetToolKind(const QString& treeKind) {
    if (treeKind == "dimension") return "dimension";
    if (treeKind == "sheetMark") return "mark";
    if (treeKind == "sheetConstruction") return "construction";
    if (treeKind == "sheetText") return "text";
    if (treeKind == "sheetTable") return "table";
    return nullptr;
}

}

std::string MainWindow::sheetOfObject(const std::string& id) const {
    const auto d = api::core(model_->session()).document().document;
    const auto& el = d->active();
    if (!el.isDrawing()) return {};
    for (const auto& sh : el.sheets())
        if (sh.dimensionIndex(id) >= 0 || sh.markIndex(id) >= 0 || sh.constructionIndex(id) >= 0 || sh.textIndex(id) >= 0 ||
            sh.tableIndex(id) >= 0)
            return sh.id();
    return {};
}

void MainWindow::queueTreeSheetSync() {
    if (treeSheetSyncQueued_) return;
    treeSheetSyncQueued_ = true;
    QTimer::singleShot(0, this, [this] { syncTreeSheetSelection(); });
}

void MainWindow::syncTreeSheetSelection() {
    treeSheetSyncQueued_ = false;
    if (!tree_ || !drawingView_) return;
    std::set<std::pair<std::string, std::string>> picked;
    if (drawingActive())
        for (const auto& p : app_drawing::selectedSheetObjects(sheetObjects_)) picked.insert({p.tool->kind(), p.id});
    QTreeWidget* tw = tree_->treeWidget();
    const QSignalBlocker block(tw);
    treeSheetSyncing_ = true;
    for (QTreeWidgetItemIterator i(tw); *i; ++i) {
        const char* tk = sheetToolKind((*i)->data(0, FeatureTreeRole::KindRole).toString());
        if (!tk) continue;
        const bool on = picked.count({tk, (*i)->data(0, FeatureTreeRole::IdRole).toString().toStdString()}) > 0;
        if ((*i)->isSelected() != on) (*i)->setSelected(on);
    }
    treeSheetSyncing_ = false;
    tw->viewport()->update();
}

void MainWindow::treeSheetObjectPicked() {
    if (treeSheetSyncing_ || !tree_ || tree_->selectionCause() == FeatureTreeSelectionCause::Restore || !drawingActive()) return;
    QTreeWidgetItem* it = tree_->treeWidget()->currentItem();
    if (!it || !it->isSelected()) return;
    const char* tk = sheetToolKind(it->data(0, FeatureTreeRole::KindRole).toString());
    if (!tk) return;
    const std::string id = it->data(0, FeatureTreeRole::IdRole).toString().toStdString();
    const std::string sheet = sheetOfObject(id);
    app_drawing::SheetObjects* t = sheetObjectTool(tk);
    if (sheet.empty() || !t) return;
    if (sheet != currentSheet_) selectSheet(sheet);
    t->refresh();
    t->select(id);
    queueTreeSheetSync();
}

bool MainWindow::fillTreeSheetObjectMenu(QMenu& menu, const QString& kind, const std::string& id) {
    const char* tk = sheetToolKind(kind);
    if (!tk || !drawingActive()) return tk != nullptr;
    const std::string sheet = sheetOfObject(id);
    app_drawing::SheetObjects* t = sheetObjectTool(tk);
    if (sheet.empty() || !t) return true;
    if (sheet != currentSheet_) selectSheet(sheet);
    t->refresh();
    t->select(id);
    menu.setObjectName(QString::fromStdString(t->menuName()));
    t->fillMenu(id, menu);
    return true;
}

std::vector<MainWindow::SheetPick> MainWindow::sheetCandidates(const Point2& at) const {
    std::vector<SheetPick> out;
    if (!drawingActive() || !drawingView_ || drawingTool_ != DrawingTool::None || drawingView_->toolActive()) return out;
    for (const app_drawing::SheetObjects* t : sheetObjects_)
        if (t->placing()) return out;
    std::vector<std::pair<std::string, std::vector<std::string>>> objects;
    for (const app_drawing::SheetObjects* t : sheetObjects_) objects.emplace_back(t->kind(), t->objectsAt(at));
    return sheetPickOrder(objects, drawingView_->viewsAt(at));
}

std::vector<MainWindowAccess::SheetPick> sheetPickOrder(const std::vector<std::pair<std::string, std::vector<std::string>>>& toolObjects,
                                                        const std::vector<std::string>& views) {
    std::vector<MainWindowAccess::SheetPick> out;
    auto add = [&](const std::string& kind, const std::string& id) {
        if (id.empty()) return;
        const MainWindowAccess::SheetPick p{kind, id};
        if (std::find(out.begin(), out.end(), p) == out.end()) out.push_back(p);
    };
    for (const auto& [kind, ids] : toolObjects)
        for (const auto& id : ids) add(kind, id);
    for (const auto& v : views) add("view", v);
    return out;
}

std::optional<MainWindow::SheetPick> MainWindow::currentSheetPick() const {
    for (const app_drawing::SheetObjects* t : sheetObjects_)
        if (!t->selected().empty()) return SheetPick{t->kind(), t->selected()};
    if (drawingView_ && !drawingView_->selectedView().empty()) return SheetPick{"view", drawingView_->selectedView()};
    return std::nullopt;
}

void MainWindow::selectSheetPick(const SheetPick& p) {
    app_drawing::SheetObjects* tool = sheetObjectTool(p.kind);
    dropSheetSelection(tool);
    if (!tool) return selectView(p.kind == "view" ? p.id : std::string());
    drawingView_->setSelectedView({});
    tool->select(p.id);
    refreshDrawing();
}

QString MainWindow::sheetPickCaption(const SheetPick& p) const {
    if (const app_drawing::SheetObjects* t = sheetObjectTool(p.kind)) return QString::fromStdString(t->caption(p.id));
    const app_drawing::SheetRef sh = app_drawing::sheetRef(api::core(model_->session()).document().document, currentSheet_);
    if (sh.sheet)
        for (const auto& v : sh.sheet->views())
            if (v.id() == p.id && !v.name().empty()) return text("ui.sel.sheetView", {{"name", QString::fromStdString(v.name())}});
    return text("ui.sel.sheetView", {{"name", QString::fromStdString(p.id)}});
}

bool MainWindow::sheetPressCycle(const Point2& at, const QPoint& pos, Qt::KeyboardModifiers mods) {
    if (drawingTool_ == DrawingTool::PickMarkFace || drawingTool_ == DrawingTool::PickBalloonFace || drawingTool_ == DrawingTool::PickSignFace) {
        if (!(mods & Qt::AltModifier) || (mods & (Qt::ControlModifier | Qt::ShiftModifier))) {
            faceCycle_.reset();
            return false;
        }
        auto faces = dims_->facesAt(at);
        const bool same = faceCycle_.samePoint(pos, faces);
        const auto st = faceCycle_.click(pos, std::move(faces), same, true);
        if (!st.cycled || !st.pick) return false;
        const auto f = *st.pick;
        setPrompt(text("ui.sel.cycle", {{"name", QString::fromStdString(f.second)}, {"k", QString::number(st.index + 1)}, {"n", QString::number(st.count)}}));
        sheetFacePicked(f);
        return true;
    }
    if (sheetTab_) {
        const SheetTabPick t = *sheetTab_;
        dropSheetTabPick();
        if ((pos - t.pos).manhattanLength() <= PICK_CYCLE_SAME_POINT_PX && !(mods & Qt::AltModifier)) {
            const SheetPick& p = t.cands[size_t(t.index)];
            sheetCycle_.chose(pos, t.cands, t.index);
            app_drawing::SheetObjects* tool = sheetObjectTool(p.kind);
            if ((mods & Qt::ControlModifier) && tool) {
                tool->toggle(p.id);
                refreshDrawing();
            } else {
                selectSheetPick(p);
            }
            return true;
        }
    }
    if (mods & (Qt::ControlModifier | Qt::ShiftModifier)) {
        sheetCycle_.reset();
        if ((mods & Qt::ControlModifier) && !(mods & (Qt::ShiftModifier | Qt::AltModifier)))
            for (const auto& p : sheetCandidates(at))
                if (app_drawing::SheetObjects* t = sheetObjectTool(p.kind)) {
                    t->toggle(p.id);
                    refreshDrawing();
                    return true;
                }
        return false;
    }
    std::vector<SheetPick> c = sheetCandidates(at);
    const bool alt = mods & Qt::AltModifier;
    bool same = false;
    if (sheetCycle_.samePoint(pos, c))
        if (const auto cur = currentSheetPick())
            if (const auto it = std::find(c.begin(), c.end(), *cur); it != c.end()) {
                sheetCycle_.chose(pos, c, int(it - c.begin()));
                same = true;
            }
    const auto st = sheetCycle_.click(pos, std::move(c), same, alt);
    if (!st.cycled) return false;
    selectSheetPick(*st.pick);
    setPrompt(text("ui.sel.cycle", {{"name", sheetPickCaption(*st.pick)}, {"k", QString::number(st.index + 1)}, {"n", QString::number(st.count)}}));
    return true;
}

void MainWindow::showSheetPickOther(const Point2& at, const QPoint& global) {
    const std::vector<SheetPick> c = sheetCandidates(at);
    if (c.empty()) return;
    QStringList rows;
    for (const auto& p : c) rows << sheetPickCaption(p);
    const auto chosen = app_library::execCandidateMenu(this, rows, [this, &c](int i) {
        if (i < 0) return drawingView_->setListHover({}, {});
        const SheetPick& p = c[size_t(i)];
        if (const app_drawing::SheetObjects* t = sheetObjectTool(p.kind)) drawingView_->setListHover(t->rolesOf(p.id), {});
        else drawingView_->setListHover({}, p.id);
    }, global);
    if (!chosen) return;
    const SheetPick p = c[size_t(*chosen)];
    const Point2 px = drawingView_->sheetToWidget(at);
    sheetCycle_.chose(QPointF(px.x(), px.y()).toPoint(), c, *chosen);
    selectSheetPick(p);
}

}
