// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"

#include "app_features/feature_panel_api.h"
#include "app_widgets/dimension_field_api.h"
#include "app_widgets/messages.h"
#include "app_view/scene.h"
#include "drawing_views/standards.h"
#include "drawing_views/view_edit.h"
#include "api/core.h"
#include "api_annotations/annotations.h"
#include "api_assembly/assembly_state.h"
#include "api_drawing/drawings.h"
#include "api_elements/elements.h"
#include "api_geometry/geometry.h"
#include "api_sections/sections.h"
#include "pmi/pmi.h"
#include "kernel/queries.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QTimer>
#include <QTreeWidget>

#include <algorithm>

namespace construe::app {

namespace {

std::string annotationFaceRef(const PickTarget& t, bool assembly) {
    if (t.kind != PickTarget::Kind::Face) return {};
    if (!assembly) return t.name;
    const auto slash = t.body.rfind('/');
    return slash == std::string::npos ? std::string() : t.body.substr(0, slash) + "/" + t.name;
}

std::vector<std::string> datumLetters(const doc::Element& el) {
    std::vector<std::string> out;
    for (const auto& a : el.annotations())
        if (a.value("type", std::string()) == "datum") out.push_back(a["letter"].get<std::string>());
    return out;
}

}

std::vector<api::Json> MainWindow::shownSections() const {
    if (mode_ == Mode::Section) {
        const api::Json def = section_->previewDefinition();
        return viewSections(api_sections::of(model_->session()).sections(), section_->editing(), &def);
    }
    return viewSections(api_sections::of(model_->session()).sections(), std::nullopt, nullptr);
}

bool MainWindow::annotationsShown() const {
    return (mode_ == Mode::Part || mode_ == Mode::Properties || mode_ == Mode::Section || mode_ == Mode::Annotation) && !drawingActive();
}

std::string MainWindow::selectedAnnotation() const {
    if (mode_ == Mode::Annotation && annotation_->editing()) return *annotation_->editing();
    return tree_->selectedAnnotation().value_or(std::string());
}

namespace {

QTreeWidgetItem* selectAnnotationRow(app_features::FeatureTree& tree, const std::string& id) {
    QTreeWidgetItem* it = tree.itemById(id);
    if (!it || it->data(0, FeatureTreeRole::KindRole).toString() != "annotation") return nullptr;
    for (QTreeWidgetItem* p = it->parent(); p; p = p->parent()) p->setExpanded(true);
    QTreeWidget* w = tree.treeWidget();
    w->setCurrentItem(it, 0, QItemSelectionModel::ClearAndSelect);
    w->scrollToItem(it);
    return it;
}

}

void MainWindow::selectAnnotationFromView(const std::string& id) {
    if (selectAnnotationRow(*tree_, id)) view_->update();
}

void MainWindow::annotationMenuFromView(const std::string& id, const QPoint& global) {
    QTreeWidgetItem* it = selectAnnotationRow(*tree_, id);
    if (!it) return;
    QTreeWidget* w = tree_->treeWidget();
    QContextMenuEvent ev(QContextMenuEvent::Mouse, w->visualItemRect(it).center(), global);
    QApplication::sendEvent(w->viewport(), &ev);
}

void MainWindow::refreshAnnotations() {
    overlay_->clear();
    if (model_->result() && !drawingActive())
        if (auto a = api_annotations::of(model_->session()).annotations(api::StateRef::final())) {
            std::vector<api_annotations::NestedAnnotation> nested;
            if (auto n = api_annotations::of(model_->session()).nestedAnnotations()) nested = std::move(*n);
            overlay_->setAnnotations(shownAnnotations(*a, nested, partAnnotations_));
        }
    std::set<std::string> hidden = tree_->hiddenAnnotations();
    {
        const std::vector<api::Json> sections = shownSections();
        for (const auto& a : overlay_->annotations())
            if (!a.partShown || (a.anchor && !sections.empty() && api_sections::of(model_->session()).cutAwayBySections(sections, *a.anchor, a.face)))
                hidden.insert(a.id);
    }
    overlay_->setHidden(std::move(hidden));
    if (!drawingActive()) {
        const auto d = api::core(model_->session()).document().document;
        const auto& el = d->active();
        if ((el.kind() == "part" || el.isBody()) && el.restRoughness() && el.restRoughness()->is_object()) {
            const bool own = std::any_of(el.annotations().begin(), el.annotations().end(),
                                         [](const api::Json& a) { return a.value("type", std::string()) == "roughness"; });
            std::optional<api::Json> rest;
            rest.emplace(*el.restRoughness());
            overlay_->setRestRoughness(std::move(rest), own);
        }
    }
    view_->update();
}

namespace {

std::string holeOfWall(const doc::Element& el, const std::string& name) {
    std::string base;
    int depth = 0;
    for (const char ch : name) {
        if (depth == 0 && (ch == '[' || ch == '#')) break;
        depth += ch == '(' ? 1 : ch == ')' ? -1 : 0;
        base += ch;
    }
    if (base.rfind("E{", 0) == 0 || base.rfind("V{", 0) == 0) return {};
    for (;;) {
        const auto dot = base.find('.');
        if (dot == std::string::npos || base.empty() || base.back() != ')') return {};
        const std::string role = base.substr(dot + 1);
        if (role.rfind("copy(", 0) == 0) {
            const auto comma = role.find(',');
            if (comma == std::string::npos) return {};
            base = role.substr(comma + 1, role.size() - comma - 2);
        } else if (role.rfind("mirror(", 0) == 0) {
            base = role.substr(7, role.size() - 8);
        } else {
            if (role.rfind("side(s1/", 0) != 0) return {};
            const auto f = el.find(base.substr(0, dot));
            return f && f->type() == doc::FeatureType::Hole ? f->id() : std::string();
        }
    }
}

}

bool MainWindow::editHoleOfWall(const std::string& face) {
    if (assemblyActive() || drawingActive()) return false;
    const std::string hole = holeOfWall(api::core(model_->session()).document().document->active(), face);
    if (hole.empty()) return false;
    if (mode_ == Mode::Annotation) setMode(Mode::Part);
    editFeature(hole);
    if (mode_ == Mode::FeatureEdit && panel_ == hole_)
        if (auto* df = app_widgets::DimensionField::of(hole_->access()->sizeBox())) df->toleranceEdit()->widget()->setFocus();
    return true;
}

void MainWindow::cmdAnnotation(const std::string& type) {
    if (mode_ != Mode::Part) return;
    markView_.clear();
    const auto d = api::core(model_->session()).document().document;
    if (d->active().isDrawing() || d->active().isSpecification()) {
        feedback_->fail(Error("API_NOT_PART").with("id", d->active().id()), FailDetails().in(d.get()));
        return;
    }
    std::optional<PickTarget> pick;
    for (const auto& t : view_->selection())
        if (t.kind == PickTarget::Kind::Face) pick = t;
    if (type == "fit" && pick && editHoleOfWall(pick->name)) return;
    const auto letters = datumLetters(d->active());
    api::Json def = {{"type", type}};
    if (type == "datum") def["letter"] = pmi::nextDatumLetter(letters);
    annotation_->start(type, std::nullopt, def, letters, QString());
    if (type == "fit") annotation_->toleranceEditor()->load(api::Json::object(), true, std::nullopt, QString());
    setMode(Mode::Annotation);
    if (pick) pickedInPanel(*pick, std::nullopt);
}

void MainWindow::cmdRestRoughness() {
    if (mode_ != Mode::Part) return;
    markView_.clear();
    const auto d = api::core(model_->session()).document().document;
    const auto& el = d->active();
    if (el.kind() != "part" && !el.isBody()) {
        feedback_->fail(Error("API_NOT_PART").with("id", el.id()), FailDetails().in(d.get()));
        return;
    }
    annotation_->start("rest", std::nullopt, el.restRoughness() ? *el.restRoughness() : api::Json(nullptr), {}, QString());
    setMode(Mode::Annotation);
}

void MainWindow::editAnnotation(const std::string& id) {
    if (mode_ != Mode::Part) return;
    markView_.clear();
    const auto d = api::core(model_->session()).document().document;
    const int i = d->active().annotationIndex(id);
    if (i < 0) return;
    const api::Json def = d->active().annotations()[size_t(i)];
    const std::string type = def["type"].get<std::string>();
    QString subject = def.contains("face") ? QString::fromStdString(def["face"].get<std::string>()) : QString();
    bool sizeAllowed = true, angular = false;
    std::optional<double> nominal, angleLength;
    for (const auto& a : overlay_->annotations())
        if (a.id == id) nominal = a.nominal;
    QString label = nominal ? "⌀" + QString::fromStdString(pmi::formatNumber(*nominal, pmi::SIZE_DECIMALS)) : QString();
    if (def.contains("dimension")) {
        const std::string sk = def["dimension"]["sketch"], cid = def["dimension"]["constraint"];
        const auto f = d->active().find(sk);
        subject = QString(txt("ui.pmi.dimensionDNN")).arg(QString::fromStdString(cid.substr(1)), f ? QString::fromStdString(f->name()) : QString::fromStdString(sk));
        if (f && f->sketchData())
            for (const auto& c : f->sketchData()->constraints)
                if (c.id == cid) {
                    sizeAllowed = pmi::sizeDimension(c.type);
                    angular = api_annotations::Annotations::angularDimension(c.type);
                    if (angular) angleLength = api_annotations::Annotations::angleSideLength(*f->sketchData(), cid);
                    const QString prefix = c.type == "diameter" || c.diametral ? "⌀" : c.type == "radius" ? "R" : "";
                    label = !nominal ? QString()
                            : angular ? QString::fromStdString(api_annotations::Annotations::angleText(*nominal))
                                      : prefix + QString::fromStdString(pmi::formatNumber(*nominal, pmi::SIZE_DECIMALS));
                }
    }
    annotation_->start(type, id, def, datumLetters(d->active()), subject);
    if (type == "fit") {
        annotation_->toleranceEditor()->setAngleLength(angleLength);
        annotation_->toleranceEditor()->load(def, sizeAllowed, nominal, label, angular);
    }
    setMode(Mode::Annotation);
}

void MainWindow::acceptAnnotation() {
    auto& s = model_->session();
    QString err;
    const bool sheetMark = !markView_.empty() && drawingActive();
    const auto def = sheetMark && !annotation_->drawingLocal() ? std::optional<Json>(Json::object()) : annotation_->definition(&err);
    if (!def) {
        annotation_->setStatus(err);
        showToast(err, true);
        return;
    }
    Status r = okStatus();
    if (drawingRest_ && drawingActive()) {
        r = api_drawing::drawingsOf(s).setDrawingRestRoughness(currentSheet_, *def);
    } else if (sheetMark) {
        if (markEdit_.empty()) {
            if (auto a = api_drawing::drawingsOf(s).addMark(currentSheet_, api::Json{{"kind", "annotation"}, {"view", markView_}, {"def", *def}}); !a) r = a.error();
            else marks_->select(*a);
        } else if (annotation_->drawingLocal()) {
            r = api_drawing::drawingsOf(s).updateMark(markEdit_, api::Json{{"local", true}, {"def", *def}});
        } else if (markLocal_) {
            r = api_drawing::drawingsOf(s).updateMark(markEdit_, api::Json{{"local", false}});
        }
    } else if (annotation_->restMode()) {
        const auto d = api::core(s).document().document;
        if (d->active().restRoughness().value_or(api::Json(nullptr)) != *def) {
            api::core(s).beginGroup("undo.group.restRoughness");
            r = api_elements::of(s).setElementProperties(d->active().id(), api::Json{{"restRoughness", *def}});
            api::core(s).endGroup();
        }
    } else if (!annotation_->hasSubject()) {
        showToast(text("ui.pmi.pickFace"), true);
        return;
    } else if (annotation_->editing()) {
        r = api_annotations::of(s).updateAnnotation(*annotation_->editing(), *def);
    } else if (auto a = api_annotations::of(s).addAnnotation(*def); !a) {
        r = a.error();
    }
    if (!r) {
        annotation_->setStatus(errorText(r.error(), api::core(s).document().document.get()));
        feedback_->fail(r.error());
        return;
    }
    markView_.clear();
    drawingRest_ = false;
    setMode(Mode::Part);
}

std::vector<std::string> MainWindow::drawingDatumLetters(const std::string& view) const {
    (void)view;
    return api_drawing::drawingsOf(model_->session()).usedLetters();
}

void MainWindow::cmdDrawingMark(const std::string& type) {
    if (!drawingActive() || mode_ != Mode::Part || currentSheet_.empty()) return;
    dims_->setActive(false);
    markType_ = type;
    setDrawingTool(DrawingTool::PickMarkFace);
}

void MainWindow::cmdDrawingRestRoughness() {
    if (!drawingActive() || mode_ != Mode::Part || currentSheet_.empty()) return;
    const auto d = api::core(model_->session()).document().document;
    const int si = d->active().sheetIndex(currentSheet_);
    if (si < 0) return;
    const doc::Sheet& sh = d->active().sheets()[size_t(si)];
    api::Json def(nullptr);
    for (const auto& m : sh.marks())
        if (m.kind == "restRoughness" && m.local && m.def) def = *m.def;
    auto mainView = [&](const doc::DrawingView* v) {
        for (int guard = 0; v && v->kind() != "base" && guard < int(sh.views().size()); ++guard) {
            const std::string p = v->parent();
            const auto it = std::find_if(sh.views().begin(), sh.views().end(), [&](const doc::DrawingView& x) { return x.id() == p; });
            v = it == sh.views().end() ? nullptr : &*it;
        }
        return v && v->kind() == "base" ? v : nullptr;
    };
    if (def.is_null())
        for (const auto& v : sh.views())
            if (v.pmi() && def.is_null())
                if (const doc::DrawingView* b = mainView(&v); b && b->refFile().empty())
                    if (const int ei = d->elementIndex(b->refElement()); ei >= 0 && d->elements()[size_t(ei)].restRoughness())
                        def = *d->elements()[size_t(ei)].restRoughness();
    dims_->setActive(false);
    setDrawingTool(DrawingTool::None);
    markView_.clear();
    drawingRest_ = true;
    annotation_->start("rest", std::nullopt, def, {}, QString());
    setMode(Mode::Annotation);
}

void MainWindow::startDrawingMark(const std::string& view, const std::string& face) {
    const auto letters = drawingDatumLetters(view);
    api::Json def = {{"type", markType_}, {"face", face}};
    if (markType_ == "datum") {
        const auto d = api::core(model_->session()).document().document;
        def["letter"] = pmi::nextDatumLetter(letters, drawing::letterSequence(drawing::drawingStandard(d->active())));
    }
    markView_ = view;
    markEdit_.clear();
    markLocal_ = true;
    annotation_->start(markType_, std::nullopt, def, letters, QString());
    setMode(Mode::Annotation);
}

bool MainWindow::editSelectedSheetMark() {
    if (!drawingActive() || mode_ != Mode::Part || marks_->selected().empty()) return false;
    return editSheetMarkId(marks_->selected());
}

static api::Json sheetMarkDef(const doc::Document& d, const doc::SheetMark& m) {
    if (m.local && m.def) return *m.def;
    for (const auto& el : d.elements())
        for (const auto& a : el.annotations())
            if (!m.source.empty() && a.value("id", std::string()) == m.source) return a;
    return {};
}

static bool editableAnnotationType(const api::Json& def) {
    const std::string type = def.is_object() ? def.value("type", std::string()) : std::string();
    return type == "roughness" || type == "geometric" || type == "datum";
}

bool MainWindow::sheetMarkEditable(const std::string& id, QString* why) const {
    const app_drawing::SheetRef sh = app_drawing::sheetRef(api::core(model_->session()).document().document, currentSheet_);
    const doc::SheetMark* m = nullptr;
    if (sh.sheet)
        for (const auto& x : sh.sheet->marks())
            if (x.id == id) m = &x;
    auto no = [why](const char* key) {
        if (why) *why = txt(key);
        return false;
    };
    if (!m) return no("ui.drawing.markNoEdit");
    if (m->kind == "restRoughness") return true;
    if (m->kind == "weld") return no("ui.drawing.markNoEditWeld");
    if (m->kind == "balloon") return no("ui.drawing.markNoEditBalloon");
    if (m->kind == "partsList") return no("ui.drawing.markNoEditPartsList");
    if (m->kind == "annotation" && editableAnnotationType(sheetMarkDef(*sh.doc, *m))) return true;
    return no(m->kind == "annotation" && !m->local ? "ui.drawing.markNoEditOtherFile" : "ui.drawing.markNoEdit");
}

bool MainWindow::editSheetMarkId(const std::string& id) {
    if (!drawingActive() || mode_ != Mode::Part || !sheetMarkEditable(id, nullptr)) return false;
    const auto d = api::core(model_->session()).document().document;
    const int si = d->active().sheetIndex(currentSheet_);
    if (si < 0) return false;
    const doc::Sheet& sh = d->active().sheets()[size_t(si)];
    const auto it = std::find_if(sh.marks().begin(), sh.marks().end(), [&](const doc::SheetMark& m) { return m.id == id; });
    if (it == sh.marks().end()) return false;
    if (it->kind == "restRoughness") {
        marks_->select(id);
        cmdDrawingRestRoughness();
        return true;
    }
    if (it->kind != "annotation") return false;
    api::Json def = sheetMarkDef(*d, *it);
    const std::string type = def.value("type", std::string());
    def.erase("id");
    marks_->select(id);
    markView_ = it->view;
    markEdit_ = id;
    markLocal_ = it->local;
    annotation_->start(type, id, def, drawingDatumLetters(it->view), QString());
    annotation_->setDrawingLocal(true, it->local, !it->source.empty());
    setMode(Mode::Annotation);
    return true;
}

CommandPanel::PickOutcome MainWindow::pickedInAnnotation(const PickTarget& t, const std::optional<QVector3D>& at) {
    using O = CommandPanel::PickOutcome;
    if (mode_ != Mode::Annotation || !annotation_->takesFace()) return O::NotTaken;
    if (t.kind != PickTarget::Kind::Face) return O::Refused;
    const std::string ref = annotationFaceRef(t, assemblyActive());
    if (ref.empty()) return O::Refused;
    if (annotation_->type() == "fit" && !annotation_->editing() && markView_.empty()) {
        if (!holeOfWall(api::core(model_->session()).document().document->active(), ref).empty() && !assemblyActive()) {
            QTimer::singleShot(0, this, [this, ref] { editHoleOfWall(ref); });
            return O::Taken;
        }
    }
    if (annotation_->type() == "fit") {
        auto ti = api_geometry::of(model_->session()).topologyInfo(ref, api::StateRef::final());
        if (!ti || !ti->surface || ti->surface->kind != kernel::SurfaceInfo::Kind::Cylinder) {
            showToast(text("ui.pmi.faceCylinder"), true);
            return O::Refused;
        }
        const double dia = 2 * ti->surface->radius;
        annotation_->toleranceEditor()->setNominal(dia, "⌀" + QString::fromStdString(pmi::formatNumber(dia, pmi::SIZE_DECIMALS)));
        annotation_->toleranceEditor()->suggestField(!ti->surface->convex);
    }
    std::optional<std::array<double, 3>> point;
    if (at) {
        Point3 q(at->x(), at->y(), at->z());
        if (const auto a = assemblyActive() ? api_assembly::of(model_->session()).assembly() : nullptr; a && a->exploded && !t.body.empty()) {
            const regen::Motion3 m = a->explodedMoveOf(t.body);
            q = Point3(m.R.transpose() * (Vec3(q) - m.t));
        }
        point = std::array<double, 3>{q.x(), q.y(), q.z()};
    }
    if ((pickModifiers_ & Qt::ControlModifier) && annotation_->toggleMoreFace(ref)) return O::Taken;
    annotation_->commandPanel()->rememberTarget(ref, t);
    annotation_->setFace(ref, point);
    return O::Taken;
}

namespace {

api::Json withPlacement(const api::Json& def, const Point3& at, const Point3& offset) {
    api::Json out = api::Json::object();
    auto arr = [](const Point3& p) { return api::Json::array({p.x(), p.y(), p.z()}); };
    for (auto it = def.begin(); it != def.end(); ++it) {
        if (it.key() == "id" || it.key() == "at" || it.key() == "labelOffset") continue;
        out[it.key()] = it.value();
        if (it.key() == "face") {
            out["at"] = arr(at);
            out["labelOffset"] = arr(offset);
        }
    }
    return out;
}

Point3 p3(const QVector3D& v) { return Point3(v.x(), v.y(), v.z()); }

}

bool MainWindow::annotationDragEnd(const std::string& id, bool byAnchor, const QPoint& at) {
    overlay_->clearDragPreview();
    if (mode_ != Mode::Part || drawingActive()) return false;
    const api::AnnotationInfo* info = nullptr;
    for (const auto& a : overlay_->annotations())
        if (a.id == id) info = &a;
    if (!info || !info->anchor || !info->def.contains("face")) {
        view_->update();
        return false;
    }
    const api::AnnotationInfo a = *info;
    const Camera& cam = view_->camera();
    const Point3 anchor = *a.anchor;
    auto onScreenPlane = [&](const QPointF& s, const Point3& through) {
        QVector3D o, dir;
        cam.ray(s, o, dir);
        const QVector3D n = dir.normalized(), x = QVector3D(float(through.x()), float(through.y()), float(through.z()));
        const float t = QVector3D::dotProduct(x - o, n) / QVector3D::dotProduct(dir, n);
        return p3(o + dir * t);
    };
    Point3 label = anchor;
    if (const auto w = annotationLabelWorld(a)) label = p3(*w);
    else if (const auto ls = overlay_->labelScreen(id)) label = onScreenPlane(*ls, anchor);
    auto& s = model_->session();
    Point3 newAt = anchor, newLabel = label;
    if (byAnchor) {
        const PickTarget t = view_->pickAt(at, true, false, false);
        const auto pt = view_->pointUnder(at);
        if (annotationFaceRef(t, assemblyActive()) != a.face || !pt) {
            view_->update();
            return false;
        }
        newAt = p3(*pt);
    } else {
        newLabel = onScreenPlane(QPointF(at), label);
        newAt = newLabel;
    }
    const double flag = (label - anchor).norm();
    const regen::Motion3& mv = a.move;
    auto docPoint = [&](const Point3& p) { return Point3(mv.R.transpose() * (Vec3(p) - mv.t)); };
    auto docVec = [&](const Point3& v) { return Point3(mv.R.transpose() * Vec3(v)); };
    api::core(s).beginGroup("undo.group.annotationMove");
    Status r = api_annotations::of(s).updateAnnotation(id, withPlacement(a.def, docPoint(newAt), docVec(newLabel - anchor)));
    if (r) {
        std::optional<Point3> resolved;
        std::optional<Vec3> normal;
        if (auto all = api_annotations::of(s).annotations(api::StateRef::final()))
            for (const auto& x : *all)
                if (x.id == id) resolved = x.anchor, normal = x.normal;
        if (resolved) {
            const Point3 off = byAnchor ? (normal ? Point3(normal->normalized() * flag) : Point3(label - anchor)) : Point3(newLabel - *resolved);
            r = api_annotations::of(s).updateAnnotation(id, withPlacement(a.def, docPoint(newAt), docVec(off)));
        }
    }
    api::core(s).endGroup();
    if (!r) feedback_->fail(r.error());
    refreshAnnotations();
    return bool(r);
}

}
