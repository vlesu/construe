// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_drawing/panels.h"
#include "app_drawing/sheet_canvas.h"
#include "app_drawing/sheet_objects.h"
#include "app_drawing/sheet_output.h"

#include "app_widgets/delete_source_api.h"
#include "app_widgets/pick_target.h"
#include "app_drawing/cut_nest_panel.h"
#include "app_drawing/drawing_constructions.h"
#include "app_drawing/drawing_dims.h"
#include "app_drawing/drawing_marks.h"
#include "app_drawing/drawing_tables.h"
#include "app_drawing/drawing_texts.h"
#include "app_drawing/drawing_view.h"
#include "app_drawing/export_panel.h"
#include "app_drawing/import_panel.h"
#include "app_drawing/sheet_object_tool.h"
#include "app_drawing/sheet_print.h"
#include "app_drawing/sheet_selection.h"
#include "app_drawing/spec_panel_logic.h"
#include "app_drawing/title_block_form.h"

#include <QMenu>
#include <QObject>
#include <QPainter>
#include <QPrinter>
#include <QString>
#include <QWidget>

#include <memory>
#include <utility>

namespace construe::app_drawing {

SheetCanvas::~SheetCanvas() = default;
SheetObjects::~SheetObjects() = default;
ExportPanel::~ExportPanel() = default;
ImportPanel::~ImportPanel() = default;
CutNestPanel::~CutNestPanel() = default;
TitleBlockForm::~TitleBlockForm() = default;

namespace {

std::string utf8(const QString& s) { return s.toStdString(); }
QString qstr(const std::string& s) { return QString::fromStdString(s); }

class ToolLink {
public:
    virtual ~ToolLink() = default;
    virtual app::SheetObjectTool* tool() const = 0;
};

app::SheetObjectTool* toolOf(const SheetObjects* t) {
    const auto* link = dynamic_cast<const ToolLink*>(t);
    return link ? link->tool() : nullptr;
}

std::vector<app::SheetObjectTool*> toolsOf(const std::vector<SheetObjects*>& tools) {
    std::vector<app::SheetObjectTool*> r;
    r.reserve(tools.size());
    for (const SheetObjects* t : tools) r.push_back(toolOf(t));
    return r;
}

class DeleteHooks final : public app::DeleteSource {
public:
    DeleteHooks(std::function<bool()> can, std::function<void()> del, std::function<QString()> why)
        : can_(std::move(can)), del_(std::move(del)), why_(std::move(why)) {}
    bool canDelete() const override { return can_ && can_(); }
    void deleteSelection() override {
        if (del_) del_();
    }
    QString deleteRefusal() const override { return why_ ? why_() : QString(); }

private:
    std::function<bool()> can_;
    std::function<void()> del_;
    std::function<QString()> why_;
};

class CanvasImpl final : public QObject, public SheetCanvas {
public:
    explicit CanvasImpl(app::DrawingView* view) : QObject(view), view_(view) {
        using V = app::DrawingView;
        connect(view, &V::sheetClicked, this, [this](const Point2& at) {
            if (events_.clicked) events_.clicked(at);
        });
        connect(view, &V::viewDragged, this, [this](const QString& id, const Point2& d) {
            if (events_.viewDragged) events_.viewDragged(utf8(id), d);
        });
        connect(view, &V::viewsSelected, this, [this] {
            if (events_.viewsSelected) events_.viewsSelected();
        });
        connect(view, &V::cutItemDragged, this, [this](const QString& id, const QString& key, const Point2& d) {
            if (events_.cutItemDragged) events_.cutItemDragged(utf8(id), utf8(key), d);
        });
        connect(view, &V::contextRequested, this, [this](const Point2& at, const QPoint& global) {
            if (events_.contextRequested) events_.contextRequested(at, global.x(), global.y());
        });
        connect(view, &V::escapePressed, this, [this] {
            if (events_.escapePressed) events_.escapePressed();
        });
        connect(view, &V::sheetHovered, this, [this](const Point2& at) {
            if (events_.hovered) events_.hovered(at);
        });
    }

    QWidget* widget() const override { return view_; }
    void setEvents(SheetCanvasEvents events) override { events_ = std::move(events); }
    void setGraphics(drawing::SheetGraphics g) override { view_->setGraphics(std::move(g)); }
    const drawing::SheetGraphics& graphics() const override { return view_->graphics(); }
    void fitSheet() override { view_->fitSheet(); }
    double zoom() const override { return view_->zoom(); }
    void setInvertWheel(bool on) override { view_->setInvertWheel(on); }
    Point2 sheetToWidget(const Point2& p) const override {
        const QPointF q = view_->sheetToWidget(p);
        return {q.x(), q.y()};
    }
    Point2 widgetToSheet(const Point2& px) const override { return view_->widgetToSheet(QPointF(px.x(), px.y())); }
    BBox2 viewRect(const std::string& viewId) const override { return view_->viewRect(viewId); }
    std::string viewAt(const Point2& p) const override { return view_->viewAt(p); }
    std::vector<std::string> viewsAt(const Point2& p) const override { return view_->viewsAt(p); }
    void setSelectedView(const std::string& viewId) override { view_->setSelectedView(viewId); }
    std::string selectedView() const override { return view_->selectedView(); }
    void toggleSelectedView(const std::string& viewId) override { view_->toggleSelectedView(viewId); }
    void setSelectedViews(const std::vector<std::string>& ids) override { view_->setSelectedViews(ids); }
    std::vector<std::string> selectedViews() const override { return view_->selectedViews(); }
    void selectAllViews() override { view_->selectAllViews(); }
    std::optional<BBox2> lastBand() const override { return view_->lastBand(); }
    bool lastBandAdds() const override { return view_->lastBandAdds(); }
    unsigned clickModifiers() const override { return unsigned(view_->clickModifiers().toInt()); }
    void setGroupRoles(std::vector<std::string> roles) override { view_->setGroupRoles(std::move(roles)); }
    bool angleSnapHeld() const override { return view_->angleSnapHeld(); }
    bool noSnapHeld() const override { return view_->noSnapHeld(); }
    void setSnapHint(const std::string& text, const Point2& at) override { view_->setSnapHint(qstr(text), at); }
    void setDragConstraint(std::function<Point2(const std::string&, const Point2&)> f) override { view_->setDragConstraint(std::move(f)); }
    void setDragGroup(std::function<std::vector<std::string>(const std::string&)> f) override { view_->setDragGroup(std::move(f)); }
    void setOverlay(std::vector<drawing::Primitive> prims) override { view_->setOverlay(std::move(prims)); }
    void setListHover(std::vector<std::string> roles, std::string viewId) override { view_->setListHover(std::move(roles), std::move(viewId)); }
    void setErrorPlace(SheetErrorPlace place) override { view_->setErrorPlace(std::move(place)); }
    void setDoubleClickHandler(std::function<bool(const Point2&)> f) override { view_->setDoubleClickHandler(std::move(f)); }
    void setPressFilter(std::function<bool(const SheetPress&)> f) override {
        if (!f) {
            view_->setPressFilter({});
            return;
        }
        view_->setPressFilter([f = std::move(f)](const Point2& at, const QPoint& px, Qt::KeyboardModifiers m) {
            return f(SheetPress{at, px.x(), px.y(), unsigned(m.toInt())});
        });
    }
    void setToolActive(bool on) override { view_->setToolActive(on); }
    bool toolActive() const override { return view_->toolActive(); }
    void setDeleteActions(SheetDeleteActions a) override {
        std::function<QString()> why;
        if (a.refusal) why = [f = std::move(a.refusal)] { return qstr(f()); };
        del_ = std::make_unique<DeleteHooks>(std::move(a.can), std::move(a.remove), std::move(why));
        view_->setDeleteSource(del_.get());
    }
    void setTools(const std::vector<SheetObjects*>& tools, SheetGroupDragHooks hooks) override {
        view_->setTool(nullptr);
        drag_ = std::make_unique<app::SheetGroupDrag>(
            view_, app::SheetGroupDrag::Hooks{std::move(hooks.grabs), std::move(hooks.moved), std::move(hooks.clicked)});
        std::vector<app::DrawingView::Tool*> list{drag_.get()};
        for (app::SheetObjectTool* t : toolsOf(tools))
            if (t) list.push_back(t);
        group_ = std::make_unique<app::DrawingView::ToolGroup>(std::move(list));
        view_->setTool(group_.get());
    }

    app::DrawingView* view() const { return view_; }

private:
    app::DrawingView* view_;
    SheetCanvasEvents events_;
    std::unique_ptr<DeleteHooks> del_;
    std::unique_ptr<app::SheetGroupDrag> drag_;
    std::unique_ptr<app::DrawingView::ToolGroup> group_;
};

app::DrawingView* viewOf(const SheetCanvas& c) { return static_cast<const CanvasImpl&>(c).view(); }

template <class Api, class T>
class ObjectsImpl : public QObject, public Api, public ToolLink {
public:
    explicit ObjectsImpl(T* t) : QObject(t), t_(t) {}

    app::SheetObjectTool* tool() const override { return t_; }
    std::string kind() const override { return t_->kind(); }
    std::vector<std::string> objectsAt(const Point2& at) const override { return t_->objectsAt(at); }
    bool placing() const override { return t_->placing(); }
    std::string caption(const std::string& id) const override { return utf8(t_->caption(id)); }
    std::vector<std::string> rolesOf(const std::string& id) const override { return t_->rolesOf(id); }
    std::vector<std::string> objectIds() const override { return t_->objectIds(); }
    bool hasEditing() const override { return t_->hasEditing(); }
    bool canEdit(const std::string& id, std::string* why) const override {
        QString w;
        const bool ok = t_->canEdit(id, why ? &w : nullptr);
        if (why) *why = utf8(w);
        return ok;
    }
    bool swallowsDoubleClick(const std::string& id) const override { return t_->swallowsDoubleClick(id); }
    bool edit(const std::string& id) override { return t_->edit(id); }
    std::string menuName() const override { return utf8(t_->menuName()); }
    void fillMenu(const std::string& id, QMenu& menu) override { t_->fillMenu(id, menu); }
    void remove(const std::string& id) override { t_->remove(id); }
    std::string selected() const override { return t_->selected(); }
    void select(const std::string& id) override { t_->select(id); }
    std::vector<std::string> selection() const override { return t_->selection(); }
    void toggle(const std::string& id) override { t_->toggle(id); }
    void setSelection(const std::vector<std::string>& ids) override { t_->setSelection(ids); }
    void setSelectionFilter(app::SelectionFilter f) override { t_->setSelectionFilter(f); }
    void refresh() override { t_->refresh(); }
    bool escape() override { return t_->escape(); }
    bool key(int key) override { return t_->key(key); }

protected:
    T* t_;
};

class DimensionImpl final : public ObjectsImpl<DimensionObjects, app::DimensionTool> {
public:
    using ObjectsImpl::ObjectsImpl;
    QWidget* bar() const override { return t_->bar(); }
    bool active() const override { return t_->active(); }
    void setActive(bool on) override { t_->setActive(on); }
    void setGroupMode(const std::string& kind) override { t_->setGroupMode(kind); }
    bool measuring() const override { return t_->measuring(); }
    void setMeasuring(bool on) override { t_->setMeasuring(on); }
    void setMeasureChanged(std::function<void()> f) override { t_->setMeasureChanged(std::move(f)); }
    std::vector<MeasurePick> measurePicks() const override {
        std::vector<MeasurePick> r;
        for (auto& p : t_->measurePicks()) r.push_back(MeasurePick{std::move(p.view), std::move(p.ref)});
        return r;
    }
    std::optional<std::pair<std::string, std::string>> faceAt(const Point2& at) const override { return t_->faceAt(at); }
    std::vector<std::pair<std::string, std::string>> facesAt(const Point2& at) const override { return t_->facesAt(at); }
    std::vector<drawing::Primitive> partLines(const std::string& view, const std::string& instance, const std::string& face) const override {
        return t_->partLines(view, instance, face);
    }
    void setShowUndimensioned(bool on) override { t_->setShowUndimensioned(on); }
    bool adoptUndimensioned(const Point2& at) override { return t_->adoptUndimensioned(at); }
};

class TextImpl final : public ObjectsImpl<TextObjects, app::SheetTextTool> {
public:
    using ObjectsImpl::ObjectsImpl;
    QWidget* bar() const override { return t_->bar(); }
    void setPlacing(bool on) override { t_->setPlacing(on); }
};

class TableImpl final : public ObjectsImpl<TableObjects, app::SheetTableTool> {
public:
    using ObjectsImpl::ObjectsImpl;
    QWidget* bar() const override { return t_->bar(); }
    void setPlacing(bool on) override { t_->setPlacing(on); }
    void addBendTable(const std::string& viewId) override { t_->addBendTable(viewId); }
    void addHoleTable(const std::string& viewId) override { t_->addHoleTable(viewId); }
    void addCutTable(const std::string& viewId, const std::string& assembly) override { t_->addCutTable(viewId, assembly); }
    void addWeldTable(const std::string& viewId, const std::string& assembly) override { t_->addWeldTable(viewId, assembly); }
    void setExportCsv(std::function<void(const std::string&)> f) override { t_->setExportCsv(std::move(f)); }
};

class MarkImpl final : public ObjectsImpl<MarkObjects, app::SheetMarkTool> {
public:
    using ObjectsImpl::ObjectsImpl;
    void setEditing(std::function<bool(const std::string&, std::string*)> can, std::function<bool(const std::string&)> open) override {
        std::function<bool(const std::string&, QString*)> q;
        if (can)
            q = [can = std::move(can)](const std::string& id, QString* why) {
                std::string w;
                const bool ok = can(id, why ? &w : nullptr);
                if (why) *why = qstr(w);
                return ok;
            };
        t_->setEditing(std::move(q), std::move(open));
    }
};

class ConstructionImpl final : public ObjectsImpl<ConstructionObjects, app::ConstructionTool> {
public:
    using ObjectsImpl::ObjectsImpl;
    QWidget* bar() const override { return t_->bar(); }
    void setPlacing(const std::string& kind) override { t_->setPlacing(kind); }
    std::string placingKind() const override { return t_->placingKind(); }
};

std::vector<SheetObjectPick> toPicks(const std::vector<app::SheetObjectPick>& picks, const std::vector<SheetObjects*>& tools) {
    std::vector<SheetObjectPick> r;
    for (const auto& p : picks)
        for (SheetObjects* t : tools)
            if (toolOf(t) == p.tool) {
                r.push_back(SheetObjectPick{t, p.id});
                break;
            }
    return r;
}

SheetGroupResult toResult(app::SheetGroupResult r) { return SheetGroupResult{r.done, std::move(r.error)}; }

class ExportImpl final : public QObject, public ExportPanel {
public:
    explicit ExportImpl(app::ExportPanel* p) : QObject(p), p_(p) {
        connect(p, &app::ExportPanel::accepted, this, [this] {
            if (accepted_) accepted_();
        });
        connect(p, &app::ExportPanel::cancelled, this, [this] {
            if (cancelled_) cancelled_();
        });
    }
    QWidget* widget() const override { return p_; }
    void setDone(std::function<void()> accepted, std::function<void()> cancelled) override {
        accepted_ = std::move(accepted);
        cancelled_ = std::move(cancelled);
    }
    void reset(Kind kind) override { p_->reset(app::ExportPanel::Kind(int(kind))); }
    void setPrinterClearance(double mm) override { p_->setPrinterClearance(mm); }
    void setSelectedFaces(const std::string& element, std::vector<std::string> faces) override { p_->setSelectedFaces(element, std::move(faces)); }
    void setCsys(const std::string& id) override { p_->setCsys(id); }
    std::optional<api_exchange_mesh::MeshExportOptions> meshOptions() const override { return p_->meshOptions(); }
    bool iges() const override { return p_->iges(); }
    std::optional<api_exchange_brep::IgesExportOptions> igesOptions() const override { return p_->igesOptions(); }
    bool flat() const override { return p_->flat(); }
    std::optional<api_sheet::FlatExportOptions> flatOptions() const override { return p_->flatOptions(); }

private:
    app::ExportPanel* p_;
    std::function<void()> accepted_, cancelled_;
};

class ImportImpl final : public QObject, public ImportPanel {
public:
    explicit ImportImpl(app::ImportPanel* p) : QObject(p), p_(p) {
        connect(p, &app::ImportPanel::accepted, this, [this] {
            if (accepted_) accepted_();
        });
        connect(p, &app::ImportPanel::cancelled, this, [this] {
            if (cancelled_) cancelled_();
        });
    }
    QWidget* widget() const override { return p_; }
    void setDone(std::function<void()> accepted, std::function<void()> cancelled) override {
        accepted_ = std::move(accepted);
        cancelled_ = std::move(cancelled);
    }
    void reset(const std::string& file, bool mesh, double heal, double round) override { p_->reset(qstr(file), mesh, heal, round); }
    bool recognize() const override { return p_->recognize(); }
    double healTolerance() const override { return p_->healTolerance(); }
    double roundTolerance() const override { return p_->roundTolerance(); }

private:
    app::ImportPanel* p_;
    std::function<void()> accepted_, cancelled_;
};

class CutNestImpl final : public QObject, public CutNestPanel {
public:
    explicit CutNestImpl(app::CutNestPanel* p) : QObject(p), p_(p) {}
    QWidget* widget() const override { return p_; }
    void refresh() override { p_->refresh(); }

private:
    app::CutNestPanel* p_;
};

class TitleBlockImpl final : public QObject, public TitleBlockForm {
public:
    app::TitleBlockForm* form() const { return f_; }
    explicit TitleBlockImpl(app::TitleBlockForm* f) : QObject(f), f_(f) {
        connect(f, &app::TitleBlockForm::fieldEdited, this, [this](const std::string& key, const QString& text) {
            if (edited_) edited_(key, utf8(text));
        });
    }
    QWidget* widget() const override { return f_; }
    void setFieldEdited(std::function<void(const std::string&, const std::string&)> f) override { edited_ = std::move(f); }
    void setShownKeys(const std::vector<std::string>& keys, bool ownerLabel) override { f_->setShownKeys(keys, ownerLabel); }
    void setValues(const std::map<std::string, std::string>& values, const std::map<std::string, std::string>& defaults) override {
        f_->setValues(values, defaults);
    }
    void addBelow(QWidget* w) override { f_->addBelow(w); }

private:
    app::TitleBlockForm* f_;
    std::function<void(const std::string&, const std::string&)> edited_;
};

}

SheetCanvas* createSheetCanvas(QWidget* parent) {
    auto* view = new app::DrawingView(parent);
    return new CanvasImpl(view);
}

DimensionObjects* createDimensionObjects(SheetCanvas& canvas, SheetHost host, std::function<void(bool)> changed, QObject* parent) {
    return new DimensionImpl(new app::DimensionTool(viewOf(canvas), std::move(host), std::move(changed), parent));
}

TextObjects* createTextObjects(SheetCanvas& canvas, SheetHost host, std::function<void(bool)> changed, QObject* parent) {
    return new TextImpl(new app::SheetTextTool(viewOf(canvas), std::move(host), std::move(changed), parent));
}

TableObjects* createTableObjects(SheetCanvas& canvas, SheetHost host, std::function<void(bool)> changed, QObject* parent) {
    return new TableImpl(new app::SheetTableTool(viewOf(canvas), std::move(host), std::move(changed), parent));
}

MarkObjects* createMarkObjects(SheetCanvas& canvas, SheetHost host, QObject* parent) {
    return new MarkImpl(new app::SheetMarkTool(viewOf(canvas), std::move(host), parent));
}

ConstructionObjects* createConstructionObjects(SheetCanvas& canvas, SheetHost host, std::function<void(bool)> changed,
                                               std::function<bool()> busy, QObject* parent) {
    return new ConstructionImpl(
        new app::ConstructionTool(viewOf(canvas), std::move(host), std::move(changed), std::move(busy), parent));
}

BBox2 sheetRolesBox(const SheetCanvas& canvas, const std::vector<std::string>& roles) { return viewOf(canvas)->rolesBox(roles); }

QPointF sheetCanvasToWidget(const SheetCanvas& canvas, const Point2& p) { return viewOf(canvas)->sheetToWidget(p); }

std::string sheetCanvasCutItemAt(const SheetCanvas& canvas, const Point2& p) { return viewOf(canvas)->cutItemAt(p); }

double sheetWheelZoomFactor(int deltaY, bool invert) { return app::DrawingView::wheelZoomFactor(deltaY, invert); }

bool filterTakesEntity(app::SelectionFilter f, const drawing::ViewEntity& e) { return app::filterTakesEntity(f, e); }

std::string sheetNumberText(double v) { return utf8(app::sheetNumberText(v)); }

SheetRef sheetRef(std::shared_ptr<const doc::Document> d, const std::string& sheetId) {
    app::SheetRef r = app::sheetRef(std::move(d), sheetId);
    return SheetRef{std::move(r.doc), r.sheet};
}

std::vector<SheetObjectPick> selectedSheetObjects(const std::vector<SheetObjects*>& tools) {
    return toPicks(app::selectedSheetObjects(toolsOf(tools)), tools);
}

size_t sheetSelectionSize(const std::vector<SheetObjects*>& tools, const SheetCanvas& canvas) {
    return app::sheetSelectionSize(toolsOf(tools), *viewOf(canvas));
}

std::vector<SheetObjectPick> sheetObjectsInside(const std::vector<SheetObjects*>& tools, const SheetCanvas& canvas,
                                                const std::optional<BBox2>& box) {
    return toPicks(app::sheetObjectsInside(toolsOf(tools), *viewOf(canvas), box), tools);
}

void selectSheetObjects(const std::vector<SheetObjects*>& tools, const std::vector<SheetObjectPick>& picks, bool add) {
    std::vector<app::SheetObjectPick> p;
    p.reserve(picks.size());
    for (const auto& k : picks) p.push_back(app::SheetObjectPick{toolOf(k.tool), k.id});
    app::selectSheetObjects(toolsOf(tools), p, add);
}

std::vector<std::string> sheetGroupRoles(const std::vector<SheetObjects*>& tools, const SheetCanvas& canvas) {
    return app::sheetGroupRoles(toolsOf(tools), *viewOf(canvas));
}

SheetGroupResult deleteSheetSelection(api::Session& s, const std::vector<SheetObjects*>& tools, const std::vector<std::string>& views) {
    return toResult(app::deleteSheetSelection(s, toolsOf(tools), views));
}

SheetGroupResult moveSheetSelection(api::Session& s, const std::vector<SheetObjects*>& tools, const std::string& sheetId,
                                    const std::vector<std::string>& views, const Point2& delta) {
    return toResult(app::moveSheetSelection(s, toolsOf(tools), sheetId, views, delta));
}

ExportPanel* createExportPanel(api::Session& session, QWidget* parent) { return new ExportImpl(new app::ExportPanel(session, parent)); }

ImportPanel* createImportPanel(QWidget* parent) { return new ImportImpl(new app::ImportPanel(parent)); }

CutNestPanel* createCutNestPanel(SheetHost host, std::function<void(const std::string&)> nested, QWidget* parent) {
    return new CutNestImpl(new app::CutNestPanel(std::move(host), std::move(nested), parent));
}

TitleBlockForm* createTitleBlockForm(TitleBlockForm::Kind kind, const std::string& fieldPrefix, const std::string& labelPrefix,
                                     QWidget* parent) {
    const auto k = kind == TitleBlockForm::Kind::Drawing ? app::TitleBlockForm::Kind::Drawing : app::TitleBlockForm::Kind::Specification;
    return new TitleBlockImpl(new app::TitleBlockForm(k, qstr(fieldPrefix), qstr(labelPrefix), parent));
}

void setTitleBlockIso(TitleBlockForm& form, bool iso) { static_cast<TitleBlockImpl&>(form).form()->setIso(iso); }

std::optional<Json> titleBlockPatch(const std::map<std::string, std::string>& titleBlock, const std::string& key, const std::string& text) {
    return app::TitleBlockForm::patch(titleBlock, key, qstr(text));
}

void paintSheet(QPainter& p, const drawing::SheetGraphics& g, double pxPerMm, double originX, double originY) {
    app::paintSheet(p, g, pxPerMm, QPointF(originX, originY));
}

bool printSheets(QPrinter& printer, const std::vector<drawing::SheetGraphics>& sheets) { return app::printSheets(printer, sheets); }

void applyCutLabelFormat(api::Session& s) { app::applyCutLabelFormat(s); }

bool drawingPickChecked(bool cutPlan, bool active, bool forDxf) { return app::drawingPickChecked(cutPlan, active, forDxf); }

std::string specSectionLabel(const std::string& section) { return utf8(app::specSectionLabel(section)); }

bool specOverridable(const std::string& field) { return app::specOverridable(field); }

std::vector<Json> specRowsWithOverride(const std::vector<Json>& rows, const std::string& key, const std::string& field,
                                       const std::optional<Json>& value) {
    return app::specRowsWithOverride(rows, key, field, value);
}

bool specRowOverridden(const std::vector<Json>& rows, const std::string& key) { return app::specRowOverridden(rows, key); }

std::vector<Json> specRowsWithout(const std::vector<Json>& rows, const std::string& key) { return app::specRowsWithout(rows, key); }

namespace {
template <class T>
const T* implOf(const SheetObjects& tool) {
    return dynamic_cast<const T*>(toolOf(&tool));
}
const app::DrawingView* canvasView(const SheetCanvas& c) {
    const auto* impl = dynamic_cast<const CanvasImpl*>(&c);
    return impl ? impl->view() : nullptr;
}
}

const std::vector<drawing::Primitive>& sheetCanvasOverlay(const SheetCanvas& canvas) {
    const auto* v = canvasView(canvas);
    static const std::vector<drawing::Primitive> none;
    return v ? v->overlay() : none;
}
const SheetErrorPlace& sheetCanvasErrorPlace(const SheetCanvas& canvas) {
    const auto* v = canvasView(canvas);
    static const SheetErrorPlace none;
    return v ? v->errorPlace() : none;
}
std::string sheetCanvasSnapHint(const SheetCanvas& canvas) {
    const auto* v = canvasView(canvas);
    return v ? utf8(v->snapHint()) : std::string();
}
const std::vector<std::string>& sheetCanvasListHoverRoles(const SheetCanvas& canvas) {
    const auto* v = canvasView(canvas);
    static const std::vector<std::string> none;
    return v ? v->listHoverRoles() : none;
}
const std::string& sheetCanvasListHoverView(const SheetCanvas& canvas) {
    const auto* v = canvasView(canvas);
    static const std::string none;
    return v ? v->listHoverView() : none;
}
const std::vector<std::string>& sheetCanvasGroupRoles(const SheetCanvas& canvas) {
    const auto* v = canvasView(canvas);
    static const std::vector<std::string> none;
    return v ? v->groupRoles() : none;
}

app::SelectionFilter sheetObjectsSelectionFilter(const SheetObjects& tool) {
    const auto* t = toolOf(&tool);
    return t ? t->selectionFilter() : app::SelectionFilter{};
}
const std::vector<drawing::DimensionPreview>& dimensionUndimensioned(const DimensionObjects& tool) {
    const auto* t = implOf<app::DimensionTool>(tool);
    static const std::vector<drawing::DimensionPreview> none;
    return t ? t->undimensioned() : none;
}
int dimensionUndimensionedAt(const DimensionObjects& tool, const Point2& at) {
    const auto* t = implOf<app::DimensionTool>(tool);
    return t ? t->undimensionedAt(at) : -1;
}
const std::vector<drawing::MarkPreview>& dimensionUnplacedMarks(const DimensionObjects& tool) {
    const auto* t = implOf<app::DimensionTool>(tool);
    static const std::vector<drawing::MarkPreview> none;
    return t ? t->unplacedMarks() : none;
}
int dimensionUnplacedMarkAt(const DimensionObjects& tool, const Point2& at) {
    const auto* t = implOf<app::DimensionTool>(tool);
    return t ? t->unplacedMarkAt(at) : -1;
}
bool dimensionShowsUndimensioned(const DimensionObjects& tool) {
    const auto* t = implOf<app::DimensionTool>(tool);
    return t && t->showUndimensioned();
}
std::vector<std::array<std::string, 3>> dimensionLinesAt(const DimensionObjects& tool, const Point2& at) {
    const auto* t = implOf<app::DimensionTool>(tool);
    return t ? t->linesAt(at) : std::vector<std::array<std::string, 3>>{};
}
std::string dimensionLastPickName(const DimensionObjects& tool) {
    const auto* t = implOf<app::DimensionTool>(tool);
    return t ? t->lastPickName() : std::string();
}
std::string dimensionHoverName(const DimensionObjects& tool) {
    const auto* t = implOf<app::DimensionTool>(tool);
    return t ? t->hoverName() : std::string();
}
std::string dimensionHoverRef(const DimensionObjects& tool) {
    const auto* t = implOf<app::DimensionTool>(tool);
    return t ? t->hoverRef() : std::string();
}
std::string dimensionGroupMode(const DimensionObjects& tool) {
    const auto* t = implOf<app::DimensionTool>(tool);
    return t ? t->groupMode() : std::string();
}
bool dimensionPrefetchPending(const DimensionObjects& tool) {
    const auto* t = implOf<app::DimensionTool>(tool);
    return t && t->prefetchPending();
}
std::string constructionSnapKindAt(const ConstructionObjects& tool, const Point2& at) {
    const auto* t = implOf<app::ConstructionTool>(tool);
    return t ? t->snapKindAt(at) : std::string();
}
std::optional<Point2> constructionHoverMid(const ConstructionObjects& tool) {
    const auto* t = implOf<app::ConstructionTool>(tool);
    return t ? t->hoverMid() : std::nullopt;
}
size_t constructionPickedCount(const ConstructionObjects& tool) {
    const auto* t = implOf<app::ConstructionTool>(tool);
    return t ? t->pickedCount() : 0;
}
const std::vector<drawing::Primitive>& constructionPreview(const ConstructionObjects& tool) {
    const auto* t = implOf<app::ConstructionTool>(tool);
    static const std::vector<drawing::Primitive> none;
    return t ? t->previewPrimitives() : none;
}
std::string sheetMarkAt(const MarkObjects& tool, const Point2& at) {
    const auto* t = implOf<app::SheetMarkTool>(tool);
    return t ? t->markAt(at) : std::string();
}
QTextEdit* sheetTextEditor(const TextObjects& tool) {
    const auto* t = implOf<app::SheetTextTool>(tool);
    return t ? t->editor() : nullptr;
}
app_widgets::RichTextField* sheetTextEditorField(const TextObjects& tool) {
    const auto* t = implOf<app::SheetTextTool>(tool);
    return t ? t->editorField() : nullptr;
}
std::string sheetTextAt(const TextObjects& tool, const Point2& at) {
    const auto* t = implOf<app::SheetTextTool>(tool);
    return t ? t->textAt(at) : std::string();
}
std::optional<std::array<Point2, 4>> sheetTextFrame(const TextObjects& tool, const std::string& id) {
    const auto* t = implOf<app::SheetTextTool>(tool);
    return t ? t->frameOf(id) : std::nullopt;
}
app_widgets::RichTextField* sheetTableEditorField(const TableObjects& tool) {
    const auto* t = implOf<app::SheetTableTool>(tool);
    return t ? t->editorField() : nullptr;
}
std::optional<SheetCellRange> sheetTableCellRange(const TableObjects& tool) {
    const auto* t = implOf<app::SheetTableTool>(tool);
    const auto r = t ? t->cellRange() : std::nullopt;
    if (!r) return std::nullopt;
    return SheetCellRange{r->row, r->col, r->rowSpan, r->colSpan};
}

}
