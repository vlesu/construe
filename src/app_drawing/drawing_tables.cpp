// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_drawing/drawing_tables.h"
#include "api_drawing/drawings.h"

#include "app_widgets/decimal_input.h"
#include "app_drawing/drawing_texts.h"
#include "app_widgets/expr_input.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"

#include "drawing_views/render.h"
#include "pmi/pmi.h"
#include "base_geom/tolerance.h"
#include "api_drawing/drawing_types.h"
#include "doc/model.h"
#include "font/font.h"

#include <QApplication>
#include <QClipboard>
#include <QFocusEvent>
#include <QFormLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>

#include <algorithm>
#include <cmath>

namespace construe::app {

namespace {

constexpr double BEND_TABLE_GAP_MM = 10;

QString sizesText(const std::vector<double>& v) {
    QStringList parts;
    for (double x : v) parts << sheetNumberText(x);
    return parts.join("; ");
}

std::optional<std::vector<double>> parseSizes(const QString& s) {
    std::vector<double> out;
    for (const QString& part : s.split(';', Qt::SkipEmptyParts)) {
        const auto v = parseDecimal(part.trimmed());
        if (!v || !(*v > 0) || !std::isfinite(*v)) return std::nullopt;
        out.push_back(*v);
    }
    if (out.empty()) return std::nullopt;
    return out;
}

api::Json stylesJson(const std::vector<font::StyleSpan>& styles) {
    if (styles.empty()) return nullptr;
    api::Json a = api::Json::array();
    for (const auto& sp : styles) {
        api::Json o{{"from", sp.from}, {"to", sp.to}};
        if (sp.bold) o["bold"] = true;
        if (sp.italic) o["italic"] = true;
        if (sp.underline) o["underline"] = true;
        a.push_back(o);
    }
    return a;
}

}

SheetTableTool::SheetTableTool(DrawingView* view, SheetHost host, std::function<void(bool)> placingChanged, QObject* parent)
    : SheetObjectTool(view, std::move(host), parent), placingChanged_(std::move(placingChanged)) {
    bar_ = toolPanelBlock(this);
    bar_->setObjectName("tableBar");
    auto* l = new QFormLayout(bar_);
    l->setContentsMargins(0, 6, 0, 0);
    auto* hdr = new QLabel(txt("ui.sheetTable.title"));
    hdr->setObjectName("tablePropsHeader");
    QFont hf = hdr->font();
    hf.setBold(true);
    hdr->setFont(hf);
    l->addRow(hdr);
    columns_ = new QLineEdit;
    columns_->setObjectName("tableColumns");
    columns_->setToolTip(txt("ui.sheetTable.sizesTip"));
    l->addRow(txt("ui.sheetTable.columns"), columns_);
    rows_ = new QLineEdit;
    rows_->setObjectName("tableRows");
    rows_->setToolTip(txt("ui.sheetTable.sizesTip"));
    l->addRow(txt("ui.sheetTable.rows"), rows_);
    height_ = new QLineEdit;
    height_->setObjectName("tableHeight");
    installDecimalInput(height_, DecimalMode::Number);
    l->addRow(txt("ui.drawingText.sizeMm"), height_);
    thinBorder_ = new QCheckBox(txt("ui.sheetTable.thinBorder"));
    thinBorder_->setObjectName("tableThinBorder");
    l->addRow(thinBorder_);
    mainGrid_ = new QCheckBox(txt("ui.sheetTable.mainGrid"));
    mainGrid_->setObjectName("tableMainGrid");
    l->addRow(mainGrid_);
    nest_ = new QWidget;
    nest_->setObjectName("tableNesting");
    auto* nl = new QFormLayout(nest_);
    nl->setContentsMargins(0, 0, 0, 0);
    nestStock_ = new QLineEdit(QString::number(drawing::CUT_DEFAULT_STOCK));
    nestStock_->setObjectName("tableNestStock");
    installDecimalInput(nestStock_, DecimalMode::Number);
    nl->addRow(txt("ui.sheetTable.nestStock"), nestStock_);
    nestKerf_ = new QLineEdit(QString::number(drawing::CUT_DEFAULT_KERF));
    nestKerf_->setObjectName("tableNestKerf");
    installDecimalInput(nestKerf_, DecimalMode::Number);
    nl->addRow(txt("ui.sheetTable.nestKerf"), nestKerf_);
    auto* nb = new QPushButton(txt("ui.sheetTable.nest"));
    nb->setObjectName("tableNest");
    nl->addRow(nb);
    nestResult_ = new QLabel;
    nestResult_->setObjectName("tableNestResult");
    nestResult_->setWordWrap(true);
    nestResult_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    nl->addRow(nestResult_);
    l->addRow(nest_);
    connect(nb, &QPushButton::clicked, this, [this] { runNesting(); });
    bar_->hide();
    auto sizes = [this](QLineEdit* f, const char* field) {
        connect(f, &QLineEdit::editingFinished, this, [this, f, field] {
            if (!f->isModified()) return;
            f->setModified(false);
            const auto v = parseSizes(f->text());
            if (!v) {
                toast(h_, text("ui.sheetTable.badSizes"), true);
                refreshBar();
                return;
            }
            apply(api::Json{{field, *v}});
        });
    };
    sizes(columns_, "columns");
    sizes(rows_, "rows");
    connect(height_, &QLineEdit::editingFinished, this, [this] {
        if (!height_->isModified()) return;
        height_->setModified(false);
        const auto v = parseDecimal(height_->text());
        if (!v || *v <= 0) {
            toast(h_, text("ui.sheetText.badSize"), true);
            refreshBar();
            return;
        }
        apply(api::Json{{"height", *v == drawing::SHEET_TABLE_DEFAULT_HEIGHT_MM ? api::Json(nullptr) : api::Json(*v)}});
    });
    connect(thinBorder_, &QCheckBox::toggled, this, [this](bool on) { apply(api::Json{{"border", on ? api::Json("thin") : api::Json(nullptr)}}); });
    connect(mainGrid_, &QCheckBox::toggled, this, [this](bool on) { apply(api::Json{{"grid", on ? api::Json("main") : api::Json(nullptr)}}); });
}

drawing::SheetTableGrid SheetTableTool::gridOf(const doc::Sheet& sh, const doc::SheetTable& t) const {
    drawing::SheetTableGrid g = drawing::sheetTableGrid(sh, t);
    if (!t.computed() || g.ys.size() < 2) return g;
    double bottom = g.ys.front() - (t.rows().empty() ? 0 : t.rows()[0]);
    for (const auto& pr : view_->graphics().primitives)
        if (pr.role == "table:" + t.id() && pr.kind == drawing::PrimitiveKind::Line)
            for (const auto& q : pr.points) bottom = std::min(bottom, q.y());
    g.ys.resize(2);
    g.ys[1] = bottom;
    return g;
}

const doc::SheetTable* SheetTableTool::tableIn(const SheetRef& sh, const std::string& id) {
    if (!sh || id.empty()) return nullptr;
    const int ti = sh->tableIndex(id);
    return ti < 0 ? nullptr : &sh->tables()[size_t(ti)];
}

bool SheetTableTool::exists(const SheetRef& s, const std::string& id) const { return tableIn(s, id) != nullptr; }

Status SheetTableTool::deleteObject(const std::string& id) { return api_drawing::drawingsOf(h_.session()).deleteSheetTable(id); }

void SheetTableTool::setPlacing(bool on) {
    if (on == placing_) return;
    placing_ = on;
    if (on) select({});
    if (placingChanged_) placingChanged_(on);
    status(h_, on ? text("ui.status.placeTable") : QString());
    view_->setCursor(on ? Qt::CrossCursor : Qt::ArrowCursor);
}

void SheetTableTool::selectionChanged() {
    anchorRow_ = anchorCol_ = endRow_ = endCol_ = -1;
    refreshBar();
}

std::string SheetTableTool::tableAt(const Point2& at) const {
    const SheetRef ref = sheet();
    if (!ref) return {};
    const double tol = safeDiv(PICK_CURVE_PX, view_->zoom());
    for (auto it = ref->tables().rbegin(); it != ref->tables().rend(); ++it) {
        const auto g = gridOf(*ref, *it);
        if (g.xs.size() < 2 || g.ys.size() < 2) continue;
        if (at.x() >= g.xs.front() - tol && at.x() <= g.xs.back() + tol && at.y() <= g.ys.front() + tol && at.y() >= g.ys.back() - tol)
            return it->id();
    }
    return {};
}

std::vector<std::string> SheetTableTool::objectsAt(const Point2& at) const {
    if (placing_ || editor_ || view_->toolActive()) return {};
    lastAt_ = at;
    const std::string id = tableAt(at);
    return id.empty() ? std::vector<std::string>{} : std::vector<std::string>{id};
}

QString SheetTableTool::caption(const std::string& id) const {
    const SheetRef ref = sheet();
    const doc::SheetTable* t = tableIn(ref, id);
    return text("ui.sel.sheetTable", {{"rows", QString::number(t ? t->rows().size() : 0)}, {"columns", QString::number(t ? t->columns().size() : 0)}});
}

std::vector<std::string> SheetTableTool::rolesOf(const std::string& id) const { return {"table:" + id}; }

std::vector<std::string> SheetTableTool::objectIds() const {
    std::vector<std::string> out;
    if (const SheetRef sh = sheet())
        for (const auto& o : sh->tables()) out.push_back(o.id());
    return out;
}

Status SheetTableTool::moveBy(const std::string& id, const Point2& d) {
    const SheetRef ref = sheet();
    const doc::SheetTable* t = tableIn(ref, id);
    if (!t) return okStatus();
    return api_drawing::drawingsOf(h_.session()).updateSheetTable(id, api::Json{{"position", {t->position()[0] + d.x(), t->position()[1] + d.y()}}});
}

bool SheetTableTool::canEdit(const std::string& id, QString* why) const {
    const SheetRef ref = sheet();
    const doc::SheetTable* t = tableIn(ref, id);
    if (t && t->computed()) {
        if (why)
            *why = text(!t->holes().empty()      ? "error.DRAWING_HOLE_TABLE_EDIT"
                        : !t->weldList().empty() ? "error.DRAWING_WELD_TABLE_EDIT"
                        : t->cutList().empty()   ? "error.DRAWING_BEND_TABLE_EDIT"
                                               : "error.DRAWING_CUT_TABLE_EDIT");
        return false;
    }
    return t != nullptr;
}

bool SheetTableTool::swallowsDoubleClick(const std::string& id) const {
    const SheetRef ref = sheet();
    const doc::SheetTable* t = tableIn(ref, id);
    return t && t->computed();
}

int SheetTableTool::editVariant() const { return 2; }

bool SheetTableTool::edit(const std::string& id) {
    const SheetRef ref = sheet();
    const doc::SheetTable* t = tableIn(ref, id);
    if (!t || t->computed()) return false;
    if (selected_ != id) select(id);
    const auto a = drawing::sheetTableCellAt(drawing::sheetTableGrid(*ref, *t), *t, lastAt_);
    if (!a) return false;
    anchorRow_ = endRow_ = a->row;
    anchorCol_ = endCol_ = a->col;
    openEditor(a->row, a->col);
    return true;
}

std::optional<SheetTableTool::CellRange> SheetTableTool::cellRange() const {
    const SheetRef ref = sheet();
    const doc::SheetTable* t = tableIn(ref, selected_);
    if (!t || anchorRow_ < 0) return std::nullopt;
    int r0 = std::min(anchorRow_, endRow_), r1 = std::max(anchorRow_, endRow_);
    int c0 = std::min(anchorCol_, endCol_), c1 = std::max(anchorCol_, endCol_);
    const auto areas = drawing::sheetTableAreas(*t);
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& a : areas) {
            const bool meets = a.row <= r1 && a.row + a.rowSpan - 1 >= r0 && a.col <= c1 && a.col + a.colSpan - 1 >= c0;
            if (!meets) continue;
            const int nr0 = std::min(r0, a.row), nr1 = std::max(r1, a.row + a.rowSpan - 1);
            const int nc0 = std::min(c0, a.col), nc1 = std::max(c1, a.col + a.colSpan - 1);
            if (nr0 != r0 || nr1 != r1 || nc0 != c0 || nc1 != c1) grew = true;
            r0 = nr0, r1 = nr1, c0 = nc0, c1 = nc1;
        }
    }
    return CellRange{r0, c0, r1 - r0 + 1, c1 - c0 + 1};
}

void SheetTableTool::selectCellAt(const Point2& at, bool extend) {
    const SheetRef ref = sheet();
    const doc::SheetTable* t = tableIn(ref, selected_);
    if (!t || t->computed()) return;
    const auto a = drawing::sheetTableCellAt(drawing::sheetTableGrid(*ref, *t), *t, at);
    if (!a) return;
    if (extend && anchorRow_ >= 0) {
        endRow_ = a->row + a->rowSpan - 1 >= anchorRow_ ? a->row + a->rowSpan - 1 : a->row;
        endCol_ = a->col + a->colSpan - 1 >= anchorCol_ ? a->col + a->colSpan - 1 : a->col;
    } else {
        anchorRow_ = endRow_ = a->row;
        anchorCol_ = endCol_ = a->col;
    }
    view_->update();
}

void SheetTableTool::apply(const api::Json& def) {
    if (selected_.empty()) return;
    if (auto s = api_drawing::drawingsOf(h_.session()).updateSheetTable(selected_, def); !s) {
        failed(h_, s.error());
        refreshBar();
    }
}

void SheetTableTool::editOp(const api::Json& op) {
    if (selected_.empty()) return;
    if (auto s = api_drawing::drawingsOf(h_.session()).editSheetTable(selected_, op); !s) failed(h_, s.error());
    refreshBar();
    view_->update();
}

void SheetTableTool::pasteClipboard() {
    const auto r = cellRange();
    if (!r) return;
    const QString t = QApplication::clipboard()->text();
    if (t.isEmpty()) {
        toast(h_, text("ui.sheetTable.clipboardEmpty"), true);
        return;
    }
    editOp(api::Json{{"op", "paste"}, {"row", r->row}, {"col", r->col}, {"text", t.toStdString()}});
}

void SheetTableTool::bindToView(bool on) {
    const SheetRef ref = sheet();
    const doc::SheetTable* t = tableIn(ref, selected_);
    if (!t) return;
    const auto g = gridOf(*ref, *t);
    const Point2 corner(g.xs.front(), g.ys.front());
    if (!on) {
        apply(api::Json{{"view", nullptr}, {"position", {corner.x(), corner.y()}}});
        return;
    }
    std::string viewId = view_->viewAt(Point2((g.xs.front() + g.xs.back()) / 2, (g.ys.front() + g.ys.back()) / 2));
    if (viewId.empty()) viewId = view_->viewAt(corner);
    const doc::DrawingView* v = nullptr;
    for (const auto& vv : ref->views())
        if (vv.id() == viewId) v = &vv;
    if (!v) {
        toast(h_, text("ui.sheetTable.noView"), true);
        return;
    }
    apply(api::Json{{"view", viewId}, {"position", {corner.x() - v->position()[0], corner.y() - v->position()[1]}}});
}

void SheetTableTool::addMenuItems(const std::string& id, QMenu& menu) {
    const SheetRef ref = sheet();
    const doc::SheetTable* t = tableIn(ref, id);
    if (!t) return;
    if (t->computed()) {
        QAction* bind = menu.addAction(txt("ui.sheetTable.bindView"), this, [this, bound = !t->view().empty()] { bindToView(!bound); });
        bind->setObjectName("tableBindView");
        bind->setCheckable(true);
        bind->setChecked(!t->view().empty());
        if (!t->cutList().empty() && exportCsv_) {
            QAction* csv = menu.addAction(txt("ui.sheetTable.cutCsv"), this, [this, id] { exportCsv_(id); });
            csv->setObjectName("tableCutCsv");
        }
        return;
    }
    if (const auto a = drawing::sheetTableCellAt(drawing::sheetTableGrid(*ref, *t), *t, lastAt_)) {
        const auto r = cellRange();
        const bool inside = r && a->row >= r->row && a->row < r->row + r->rowSpan && a->col >= r->col && a->col < r->col + r->colSpan;
        if (!inside) {
            anchorRow_ = endRow_ = a->row;
            anchorCol_ = endCol_ = a->col;
        }
    }
    const auto r = cellRange();
    auto add = [&](const char* name, const char* key, std::function<void()> f, bool enabled = true) {
        QAction* act = menu.addAction(txt(key), this, std::move(f));
        act->setObjectName(name);
        act->setEnabled(enabled);
        return act;
    };
    bool merged = false, wholeMerge = false;
    std::string align;
    if (r)
        for (const auto& c : t->cells())
            if (c.row == r->row && c.col == r->col) {
                merged = c.rowSpan > 1 || c.colSpan > 1;
                wholeMerge = c.rowSpan == r->rowSpan && c.colSpan == r->colSpan;
                align = c.align;
            }
    add("tableMerge", "ui.sheetTable.merge", [this] {
        const auto r = cellRange();
        if (r) editOp(api::Json{{"op", "merge"}, {"row", r->row}, {"col", r->col}, {"rowSpan", r->rowSpan}, {"colSpan", r->colSpan}});
    }, r && r->rowSpan * r->colSpan > 1 && !wholeMerge);
    add("tableSplit", "ui.sheetTable.split", [this] {
        const auto r = cellRange();
        if (r) editOp(api::Json{{"op", "split"}, {"row", r->row}, {"col", r->col}});
    }, merged);
    add("tablePaste", "ui.sheetTable.paste", [this] { pasteClipboard(); }, r.has_value());
    menu.addSeparator();
    for (const auto& [name, key, value] : {std::tuple{"tableAlignLeft", "ui.sheetTable.alignLeft", ""},
                                           std::tuple{"tableAlignCenter", "ui.sheetTable.alignCenter", "center"},
                                           std::tuple{"tableAlignRight", "ui.sheetTable.alignRight", "right"}}) {
        QAction* act = menu.addAction(txt(key), this, [this, v = std::string(value)] {
            const auto r = cellRange();
            if (r) editOp(api::Json{{"op", "cell"}, {"row", r->row}, {"col", r->col}, {"align", v.empty() ? api::Json(nullptr) : api::Json(v)}});
        });
        act->setObjectName(name);
        act->setCheckable(true);
        act->setChecked(align == value);
        act->setEnabled(r.has_value());
    }
    menu.addSeparator();
    add("tableInsertRow", "ui.sheetTable.insertRow", [this] {
        if (const auto r = cellRange()) editOp(api::Json{{"op", "insertRow"}, {"index", r->row}});
    }, r.has_value());
    add("tableInsertColumn", "ui.sheetTable.insertColumn", [this] {
        if (const auto r = cellRange()) editOp(api::Json{{"op", "insertColumn"}, {"index", r->col}});
    }, r.has_value());
    add("tableDeleteRow", "ui.sheetTable.deleteRow", [this] {
        if (const auto r = cellRange()) editOp(api::Json{{"op", "deleteRow"}, {"index", r->row}});
    }, r.has_value() && t->rows().size() > 1);
    add("tableDeleteColumn", "ui.sheetTable.deleteColumn", [this] {
        if (const auto r = cellRange()) editOp(api::Json{{"op", "deleteColumn"}, {"index", r->col}});
    }, r.has_value() && t->columns().size() > 1);
    menu.addSeparator();
    QAction* bind = add("tableBindView", "ui.sheetTable.bindView", [this, bound = !t->view().empty()] { bindToView(!bound); });
    bind->setCheckable(true);
    bind->setChecked(!t->view().empty());
    add("tableCopy", "ui.common.copy", [this] {
        if (selected_.empty()) return;
        auto r = api_drawing::drawingsOf(h_.session()).copySheetTable(selected_, {SHEET_TABLE_COPY_OFFSET_MM, -SHEET_TABLE_COPY_OFFSET_MM});
        if (!r) failed(h_, r.error());
        else select(*r);
    });
}

void SheetTableTool::openEditor(int row, int col) {
    closeEditor();
    const SheetRef ref = sheet();
    const doc::SheetTable* t = tableIn(ref, selected_);
    if (!t) return;
    std::string body;
    std::vector<font::StyleSpan> styles;
    for (const auto& c : t->cells())
        if (c.row == row && c.col == col) body = c.text, styles = c.styles;
    editRow_ = row;
    editCol_ = col;
    const auto g = drawing::sheetTableGrid(*ref, *t);
    int rs = 1, cs = 1;
    for (const auto& a : drawing::sheetTableAreas(*t))
        if (a.row == row && a.col == col) rs = a.rowSpan, cs = a.colSpan;
    const QPointF tl = view_->sheetToWidget(Point2(g.xs[size_t(col)], g.ys[size_t(row)]));
    const QPointF br = view_->sheetToWidget(Point2(g.xs[size_t(std::min<size_t>(g.xs.size() - 1, size_t(col + cs)))],
                                                   g.ys[size_t(std::min<size_t>(g.ys.size() - 1, size_t(row + rs)))]));
    editor_ = app_widgets::createRichTextField("sheetTableEditor", "sheetTableEditor", view_);
    editor_->widget()->setObjectName("sheetTableEditorBox");
    editor_->widget()->setAutoFillBackground(true);
    editor_->setValue(body, styles);
    editor_->edit()->setToolTip(txt("ui.drawingText.ctrlEnterDoneEscCancel"));
    editor_->setMinimumTextWidth(std::max(SHEET_TABLE_EDITOR_MIN_W_PX, int(std::ceil(br.x() - tl.x()))));
    editor_->widget()->adjustSize();
    const int barH = editor_->widget()->height() - editor_->edit()->height();
    editor_->widget()->move(std::max(0, int(tl.x())), std::max(0, int(tl.y()) - barH));
    editor_->onHeightChanged(editor_->widget(), [e = editor_] { e->widget()->adjustSize(); });
    editor_->edit()->installEventFilter(this);
    editor_->widget()->show();
    editor_->widget()->raise();
    editor_->edit()->setFocus(Qt::OtherFocusReason);
    editor_->edit()->moveCursor(QTextCursor::End);
    status(h_, text("ui.status.editTableCell"));
}

void SheetTableTool::closeEditor() {
    if (!editor_) return;
    app_widgets::RichTextField* e = std::exchange(editor_, nullptr);
    e->edit()->removeEventFilter(this);
    e->widget()->hide();
    e->widget()->deleteLater();
    editRow_ = editCol_ = -1;
    status(h_, QString());
}

void SheetTableTool::commitEditor() {
    if (!editor_) return;
    const auto [body, styles] = editor_->value();
    const int row = editRow_, col = editCol_;
    closeEditor();
    const SheetRef ref = sheet();
    const doc::SheetTable* t = tableIn(ref, selected_);
    if (!t) return;
    for (const auto& c : t->cells())
        if (c.row == row && c.col == col && c.text == body && c.styles == styles) return;
    if (body.empty() && std::none_of(t->cells().begin(), t->cells().end(), [&](const auto& c) { return c.row == row && c.col == col; })) return;
    editOp(api::Json{{"op", "cell"}, {"row", row}, {"col", col}, {"text", body}, {"styles", stylesJson(styles)}});
}

bool SheetTableTool::eventFilter(QObject* o, QEvent* e) {
    QObject* editor = editor_ ? editor_->edit() : nullptr;
    if (o == editor && e->type() == QEvent::ShortcutOverride) {
        auto* k = static_cast<QKeyEvent*>(e);
        const bool done = (k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter) && (k->modifiers() & Qt::ControlModifier);
        if (done || k->key() == Qt::Key_Escape) {
            e->accept();
            return true;
        }
    }
    if (o == editor && e->type() == QEvent::KeyPress) {
        auto* k = static_cast<QKeyEvent*>(e);
        const bool done = (k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter) && (k->modifiers() & Qt::ControlModifier);
        if (done) {
            commitEditor();
            return true;
        }
        if (k->key() == Qt::Key_Escape) {
            closeEditor();
            return true;
        }
    } else if (o == editor && e->type() == QEvent::FocusOut) {
        if (static_cast<QFocusEvent*>(e)->reason() != Qt::PopupFocusReason) commitEditor();
    }
    return QObject::eventFilter(o, e);
}

bool SheetTableTool::escape() {
    if (editor_) {
        closeEditor();
        return true;
    }
    if (placing_) {
        setPlacing(false);
        return true;
    }
    if (!holePickView_.empty()) {
        holePickView_.clear();
        view_->update();
        return true;
    }
    return SheetObjectTool::escape();
}

bool SheetTableTool::press(const Point2& at) {
    if (editor_) commitEditor();
    if (!holePickView_.empty()) {
        finishHoleTable(at);
        return true;
    }
    if (placing_) {
        placePressed_ = true;
        placeFrom_ = placeTo_ = at;
        return true;
    }
    if (view_->toolActive()) return false;
    const std::string id = tableAt(at);
    if (id.empty()) return false;
    const bool extend = id == selected_ && (view_->clickModifiers() & Qt::ShiftModifier);
    if (id != selected_) select(id);
    selectCellAt(at, extend);
    pressed_ = true;
    dragging_ = false;
    pressAt_ = at;
    dragDelta_ = Point2(0, 0);
    return true;
}

void SheetTableTool::move(const Point2& at, bool leftDown) {
    if (!leftDown) return;
    if (placePressed_) {
        placeTo_ = at;
        view_->update();
        return;
    }
    if (!pressed_) return;
    if (!dragging_ && (at - pressAt_).norm() * view_->zoom() > DRAG_THRESHOLD_PX) dragging_ = true;
    if (!dragging_) return;
    dragDelta_ = at - pressAt_;
    view_->update();
}

void SheetTableTool::release(const Point2& at) {
    if (placePressed_) {
        placePressed_ = false;
        setPlacing(false);
        const Point2 d = at - placeFrom_;
        std::vector<double> cols(3, drawing::SHEET_TABLE_DEFAULT_COLUMN_MM), rows(3, drawing::SHEET_TABLE_DEFAULT_ROW_MM);
        Point2 tl = placeFrom_;
        if (std::abs(d.x()) * view_->zoom() > DRAG_THRESHOLD_PX && std::abs(d.y()) * view_->zoom() > DRAG_THRESHOLD_PX) {
            const double w = std::abs(d.x()), hgt = std::abs(d.y());
            const int nc = std::max(1, int(std::lround(w / drawing::SHEET_TABLE_DEFAULT_COLUMN_MM)));
            const int nr = std::max(1, int(std::lround(hgt / drawing::SHEET_TABLE_DEFAULT_ROW_MM)));
            cols.assign(size_t(nc), w / nc);
            rows.assign(size_t(nr), hgt / nr);
            tl = Point2(std::min(at.x(), placeFrom_.x()), std::max(at.y(), placeFrom_.y()));
        }
        auto r = api_drawing::drawingsOf(h_.session()).addSheetTable(h_.currentSheet(), api::Json{{"position", {tl.x(), tl.y()}}, {"columns", cols}, {"rows", rows}});
        if (!r) failed(h_, r.error());
        else select(*r);
        view_->update();
        return;
    }
    pressed_ = false;
    if (!dragging_) return;
    dragging_ = false;
    const Point2 d = dragDelta_;
    dragDelta_ = Point2(0, 0);
    view_->update();
    const SheetRef ref = sheet();
    const doc::SheetTable* t = tableIn(ref, selected_);
    if (!t) return;
    apply(api::Json{{"position", {t->position()[0] + d.x(), t->position()[1] + d.y()}}});
}

bool SheetTableTool::key(int k) {
    if (editor_) return false;
    return SheetObjectTool::key(k);
}

void SheetTableTool::paint(QPainter& p) {
    auto rect = [&](Point2 a, Point2 b, const QPen& pen, const QBrush& brush) {
        p.setPen(pen);
        p.setBrush(brush);
        p.drawRect(QRectF(view_->sheetToWidget(a), view_->sheetToWidget(b)).normalized());
    };
    if (placePressed_ && (placeTo_ - placeFrom_).norm() > 0) rect(placeFrom_, placeTo_, QPen(COLOR_SELECTED.color, 1, Qt::DashLine), Qt::NoBrush);
    const SheetRef ref = sheet();
    const doc::SheetTable* t = tableIn(ref, selected_);
    if (!t) return;
    const auto g = gridOf(*ref, *t);
    if (g.xs.size() < 2 || g.ys.size() < 2) return;
    const Point2 off = dragging_ ? dragDelta_ : Point2(0, 0);
    p.setPen(QPen(COLOR_SELECTED.color, 2));
    for (const auto& pr : view_->graphics().primitives)
        if (pr.role == "table:" + selected_ && pr.kind == drawing::PrimitiveKind::Line && pr.points.size() == 2)
            p.drawLine(view_->sheetToWidget(pr.points[0] + off), view_->sheetToWidget(pr.points[1] + off));
    if (dragging_ || editor_) return;
    if (const auto r = cellRange()) {
        QColor fill = COLOR_SELECTED.color;
        fill.setAlpha(40);
        rect(Point2(g.xs[size_t(r->col)], g.ys[size_t(r->row)]), Point2(g.xs[size_t(r->col + r->colSpan)], g.ys[size_t(r->row + r->rowSpan)]),
             QPen(COLOR_SELECTED.color, 1), fill);
    }
}

void SheetTableTool::addBendTable(const std::string& viewId) { addModelTable(viewId, {}); }

void SheetTableTool::addCutTable(const std::string& viewId, const std::string& assembly) { addModelTable(viewId, assembly); }

void SheetTableTool::addWeldTable(const std::string& viewId, const std::string& assembly) { addModelTable(viewId, assembly, true); }

void SheetTableTool::addHoleTable(const std::string& viewId) {
    if (placing_) setPlacing(false);
    holePickView_ = viewId;
    toast(h_, text("ui.drawing.holeTablePick"), false);
    view_->update();
}

void SheetTableTool::finishHoleTable(const Point2& at) {
    const std::string viewId = holePickView_;
    holePickView_.clear();
    std::string origin;
    double best = tolMm(PICK_POINT_PX), bestDepth = -1e300;
    constexpr double SAME_POINT_MM = 1e-9;
    for (const auto& e : entitiesOf(viewId)) {
        if (e.kind != drawing::ViewEntity::Kind::Point || e.ref != "vertex") continue;
        const double dist = (e.a - at).norm();
        if (dist > best + SAME_POINT_MM || (dist > best - SAME_POINT_MM && e.depth <= bestDepth)) continue;
        best = std::min(best, dist);
        bestDepth = e.depth;
        origin = e.name;
    }
    api::Json source{{"holes", viewId}};
    if (!origin.empty()) source["holeOrigin"] = origin;
    addModelTable(viewId, {}, false, source);
}

void SheetTableTool::addModelTable(const std::string& viewId, const std::string& assembly, bool welds, const api::Json& holes) {
    const std::string sheetId = h_.currentSheet();
    const SheetRef ref = sheet();
    if (!ref) return;
    const doc::DrawingView* v = nullptr;
    for (const auto& vv : ref->views())
        if (vv.id() == viewId) v = &vv;
    if (!v) return;
    const std::string prefix = "view:" + viewId;
    double right = v->position()[0], top = v->position()[1];
    bool any = false;
    for (const auto& pr : view_->graphics().primitives) {
        if (pr.role != prefix && pr.role.rfind(prefix + ":", 0) != 0) continue;
        for (const auto& q : pr.points) {
            right = any ? std::max(right, q.x()) : q.x();
            top = any ? std::max(top, q.y()) : q.y();
            any = true;
        }
    }
    std::vector<double> cols(drawing::BEND_TABLE_COLUMNS_MM.begin(), drawing::BEND_TABLE_COLUMNS_MM.end());
    api::Json source{{"bends", viewId}};
    if (holes.is_object()) {
        cols.assign(drawing::HOLE_TABLE_COLUMNS_MM.begin(), drawing::HOLE_TABLE_COLUMNS_MM.end());
        source = holes;
    } else if (!assembly.empty() && welds) {
        cols.assign(drawing::WELD_TABLE_COLUMNS_MM.begin(), drawing::WELD_TABLE_COLUMNS_MM.end());
        source = api::Json{{"weldList", assembly}};
    } else if (!assembly.empty()) {
        cols.assign(drawing::CUT_TABLE_COLUMNS_MM.begin(), drawing::CUT_TABLE_COLUMNS_MM.end());
        source = api::Json{{"cutList", assembly}};
    }
    api::Json def{{"view", viewId},
                        {"position", {right + BEND_TABLE_GAP_MM - v->position()[0], top - v->position()[1]}},
                        {"columns", cols},
                        {"rows", {drawing::SHEET_TABLE_DEFAULT_ROW_MM, drawing::SHEET_TABLE_DEFAULT_ROW_MM}}};
    def.update(source);
    auto r = api_drawing::drawingsOf(h_.session()).addSheetTable(sheetId, def);
    if (!r) failed(h_, r.error());
    else select(*r);
    view_->update();
}

void SheetTableTool::refreshBar() {
    const SheetRef ref = sheet();
    const doc::SheetTable* t = tableIn(ref, selected_);
    bar_->setVisible(t != nullptr);
    if (!t) return;
    const QSignalBlocker b1(thinBorder_), b2(mainGrid_);
    if (!columns_->hasFocus()) columns_->setText(sizesText(t->columns()));
    if (!rows_->hasFocus()) rows_->setText(sizesText(t->rows()));
    if (!height_->hasFocus()) height_->setText(sheetNumberText(t->height()));
    thinBorder_->setChecked(t->thinBorder());
    mainGrid_->setChecked(t->mainGrid());
    if (nest_->isHidden() == !t->cutList().empty()) nestResult_->clear();
    nest_->setVisible(!t->cutList().empty());
}

void SheetTableTool::runNesting() {
    const auto stock = parseDecimal(nestStock_->text()), kerf = parseDecimal(nestKerf_->text());
    if (!stock || !kerf) {
        toast(h_, text("ui.sheetTable.nestBad"), true);
        return;
    }
    auto r = api_drawing::drawingsOf(h_.session()).cutTableNesting(selected_, *stock, *kerf);
    if (!r) {
        failed(h_, r.error());
        return;
    }
    QStringList lines;
    for (const auto& p : *r) {
        QString line = text("ui.sheetTable.nestLine", {{"name", QString::fromStdString(p.designation)},
                                                       {"bars", QString::number(p.bars.size())},
                                                       {"bound", QString::number(p.lowerBound)},
                                                       {"waste", QString::fromStdString(pmi::formatNumber(p.waste, drawing::CUT_TABLE_DECIMALS))}});
        if (!p.tooLong.empty()) line += " " + text("ui.sheetTable.nestTooLong", {{"count", QString::number(p.tooLong.size())}});
        lines << line;
    }
    nestResult_->setText(lines.isEmpty() ? text("ui.sheetTable.nestNone") : lines.join("\n"));
}

}
