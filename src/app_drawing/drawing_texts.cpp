// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_drawing/drawing_texts.h"
#include "api_drawing/drawings.h"
#include "api_drawing/presentation.h"
#include "drawing_annotate/tables.h"
#include "app_widgets/decimal_input.h"

#include "app_widgets/expr_input.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "app_drawing/sheet_print.h"

#include "drawing_views/render.h"
#include "base_geom/constants.h"
#include "base_geom/tolerance.h"
#include "api_drawing/drawing_types.h"
#include "doc/model.h"
#include "font/font.h"

#include <QFormLayout>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QSignalBlocker>

#include <algorithm>
#include <cmath>

namespace construe::app {

namespace {

const char* const TEXT_SIZES[] = {"1.8", "2.5", "3.5", "5", "7", "10", "14", "20"};

bool insideText(const drawing::Primitive& pr, const Point2& p, double margin) {
    const auto [x0, x1] = textExtentAlong(pr).value_or(std::pair(0.0, 0.7 * pr.height * double(pr.text.size())));
    const Point2 q = textLocal(pr, p);
    return q.x() >= x0 - margin && q.x() <= x1 + margin && q.y() >= -margin && q.y() <= pr.height + margin;
}

void fillText(QPainter& p, const DrawingView& v, const drawing::Primitive& pr, const Point2& off, const QColor& color) {
    const QPainterPath path = sheetTextPath(pr);
    if (!path.isEmpty()) p.fillPath(v.sheetTransform().map(path.translated(off.x(), off.y())), color);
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

std::vector<std::string> trimAligns(std::vector<std::string> a) {
    while (!a.empty() && (a.back().empty() || a.back() == "left")) a.pop_back();
    for (auto& x : a)
        if (x.empty()) x = "left";
    return a;
}

api::Json alignsJson(const std::vector<std::string>& aligns) {
    const auto a = trimAligns(aligns);
    if (a.empty()) return nullptr;
    return api::Json(a);
}

Point2 frameLocal(const std::array<Point2, 4>& f, const Point2& p) {
    const Point2 ux = (f[1] - f[0]).norm() > 1e-12 ? Point2((f[1] - f[0]).normalized()) : Point2(1, 0);
    const Point2 uy(-ux.y(), ux.x());
    return Point2((p - f[0]).dot(ux), (p - f[0]).dot(uy));
}

}

QString sheetNumberText(double v) { return withUiSeparator(QString::number(v, 'g', 6)); }

SheetTextTool::SheetTextTool(DrawingView* view, SheetHost host, std::function<void(bool)> placingChanged, QObject* parent)
    : SheetObjectTool(view, std::move(host), parent), placingChanged_(std::move(placingChanged)) {
    bar_ = toolPanelBlock(this);
    bar_->setObjectName("textBar");
    auto* l = new QFormLayout(bar_);
    l->setContentsMargins(0, 6, 0, 0);
    auto* hdr = new QLabel(txt("ui.common.text"));
    hdr->setObjectName("textPropsHeader");
    QFont hf = hdr->font();
    hf.setBold(true);
    hdr->setFont(hf);
    l->addRow(hdr);
    contentField_ = app_widgets::createRichTextField("sheetTextContent", "sheetText");
    contentField_->enableAlignment();
    content_ = contentField_->edit();
    content_->setToolTip(txt("ui.drawingText.textLinesCtrlEnterOr"));
    content_->installEventFilter(this);
    l->addRow(contentField_->widget());
    font_ = new QComboBox;
    font_->setObjectName("sheetTextFont");
    fillFonts();
    l->addRow(txt("ui.common.font"), font_);
    height_ = new QComboBox;
    height_->setObjectName("sheetTextHeight");
    height_->setEditable(true);
    height_->setInsertPolicy(QComboBox::NoInsert);
    for (const char* sz : TEXT_SIZES) height_->addItem(withUiSeparator(QString::fromUtf8(sz)));
    l->addRow(txt("ui.drawingText.sizeMm"), height_);
    angle_ = app_widgets::createExprField();
    angle_->widget()->setObjectName("sheetTextAngle");
    angle_->setAllowEmpty(true);
    angle_->setNumberOnly();
    installDecimalInput(height_, DecimalMode::Number);
    l->addRow(txt("ui.drawingText.rotation"), angle_->widget());
    kerning_ = new QCheckBox(txt("ui.text.kerning"));
    kerning_->setObjectName("sheetTextKerning");
    l->addRow(QString(), kerning_);
    connect(kerning_, &QCheckBox::toggled, this, [this](bool on) { applyField(api::Json{{"kerning", on ? api::Json(true) : api::Json(nullptr)}}); });
    styleFiles_ = new QCheckBox(txt("ui.text.styleFiles"));
    styleFiles_->setObjectName("sheetTextStyleFiles");
    styleFiles_->setToolTip(txt("ui.text.styleFilesTip"));
    l->addRow(QString(), styleFiles_);
    connect(styleFiles_, &QCheckBox::toggled, this,
            [this](bool on) { applyField(api::Json{{"styleFiles", on ? api::Json(true) : api::Json(nullptr)}}); });
    anchor_ = new QComboBox;
    anchor_->setObjectName("sheetTextAnchor");
    anchor_->addItem(txt("ui.drawingText.anchorFirstLine"), QString());
    for (const char* v : {"left", "center", "right"})
        for (const char* h : {"top", "middle", "bottom"}) {
            const std::string key = std::string("ui.drawingText.anchor.") + v + "." + h;
            anchor_->addItem(txt(key.c_str()), QString::fromUtf8(v) + " " + QString::fromUtf8(h));
        }
    l->addRow(txt("ui.drawingText.anchor"), anchor_);
    connect(anchor_, &QComboBox::activated, this, [this] {
        const QString a = anchor_->currentData().toString();
        applyField(api::Json{{"anchor", a.isEmpty() ? api::Json(nullptr) : api::Json(a.toStdString())}});
    });
    boxFrame_ = new QCheckBox(txt("ui.drawingText.boxFrame"));
    boxFrame_->setObjectName("sheetTextBoxFrame");
    l->addRow(QString(), boxFrame_);
    connect(boxFrame_, &QCheckBox::toggled, this, [this](bool on) { applyField(api::Json{{"frame", on ? api::Json(true) : api::Json(nullptr)}}); });
    leader_ = new QPushButton(txt("ui.drawingText.leader"));
    leader_->setObjectName("sheetTextLeader");
    leader_->setCheckable(true);
    noLeader_ = new QPushButton(txt("ui.drawingText.noLeader"));
    noLeader_->setObjectName("sheetTextNoLeader");
    l->addRow(leader_, noLeader_);
    connect(leader_, &QPushButton::clicked, this, [this](bool on) { setPickingLeader(on); });
    connect(noLeader_, &QPushButton::clicked, this, [this] {
        setPickingLeader(false);
        applyField(api::Json{{"view", nullptr}, {"target", nullptr}});
    });
    bar_->hide();
    connect(font_, &QComboBox::activated, this, [this] {
        const QString f = font_->currentData().toString();
        applyField(api::Json{{"font", f.isEmpty() ? api::Json(nullptr) : api::Json(f.toStdString())}});
    });
    auto applyHeight = [this] {
        const auto v = parseDecimal(height_->currentText());
        if (!v || *v <= 0) {
            toast(h_, text("ui.sheetText.badSize"), true);
            refreshBar();
            return;
        }
        const SheetRef ref = sheet();
        const doc::SheetText* t = textIn(ref, selected_);
        if (t && t->height() != *v) applyField(api::Json{{"height", *v}});
    };
    connect(height_, &QComboBox::activated, this, applyHeight);
    connect(height_->lineEdit(), &QLineEdit::editingFinished, this, [this, applyHeight] {
        if (!height_->lineEdit()->isModified()) return;
        height_->lineEdit()->setModified(false);
        applyHeight();
    });
    connect(angle_->widget(), &QLineEdit::editingFinished, this, [this] {
        if (!angle_->widget()->isModified()) return;
        angle_->widget()->setModified(false);
        const auto v = angle_->number();
        if (!v) {
            toast(h_, text("ui.sheetText.badAngle"), true);
            refreshBar();
            return;
        }
        applyField(api::Json{{"angle", *v == 0 ? api::Json(nullptr) : api::Json(*v)}});
    });
}

const doc::SheetText* SheetTextTool::textIn(const SheetRef& sh, const std::string& id) {
    if (!sh || id.empty()) return nullptr;
    const int ti = sh->textIndex(id);
    return ti < 0 ? nullptr : &sh->texts()[size_t(ti)];
}

bool SheetTextTool::exists(const SheetRef& s, const std::string& id) const { return textIn(s, id) != nullptr; }

void SheetTextTool::setPlacing(bool on) {
    if (on == placing_) return;
    placing_ = on;
    if (on) select({});
    if (placingChanged_) placingChanged_(on);
    status(h_, on ? text("ui.status.placeText") : QString());
    view_->setCursor(on ? Qt::IBeamCursor : Qt::ArrowCursor);
}

void SheetTextTool::selectionChanged() {
    setPickingLeader(false);
    refreshBar();
}

void SheetTextTool::setPickingLeader(bool on) {
    if (on && selected_.empty()) on = false;
    if (on == pickingLeader_) return;
    pickingLeader_ = on;
    if (leader_) {
        const QSignalBlocker b(leader_);
        leader_->setChecked(on);
    }
    status(h_, on ? text("ui.status.pickTextLeaderEnd") : QString());
}

std::optional<std::pair<std::string, Point2>> SheetTextTool::viewPointAt(const Point2& at) const {
    const std::string v = view_->viewAt(at);
    if (v.empty()) return std::nullopt;
    for (const auto& pl : view_->graphics().placements)
        if (pl.view == v) return std::make_pair(v, pl.toView(at));
    return std::nullopt;
}

std::optional<Point2> SheetTextTool::leaderEndOf(const std::string& id) const {
    const SheetRef ref = sheet();
    const doc::SheetText* t = textIn(ref, id);
    if (!t || t->view().empty() || !t->target()) return std::nullopt;
    for (const auto& pl : view_->graphics().placements)
        if (pl.view == t->view()) return pl.toSheet(Point2((*t->target())[0], (*t->target())[1]));
    return std::nullopt;
}

std::vector<std::string> SheetTextTool::objectsAt(const Point2& at) const {
    if (placing_ || editor_ || view_->toolActive()) return {};
    const std::string id = textAt(at);
    return id.empty() ? std::vector<std::string>{} : std::vector<std::string>{id};
}

QString SheetTextTool::caption(const std::string& id) const { return text("ui.sel.sheetText", {{"name", drawnText({"text:" + id}, id)}}); }

std::vector<std::string> SheetTextTool::rolesOf(const std::string& id) const { return {"text:" + id}; }

std::vector<std::string> SheetTextTool::objectIds() const {
    std::vector<std::string> out;
    if (const SheetRef sh = sheet())
        for (const auto& o : sh->texts()) out.push_back(o.id());
    return out;
}

Status SheetTextTool::moveBy(const std::string& id, const Point2& d) {
    const SheetRef ref = sheet();
    const doc::SheetText* t = textIn(ref, id);
    if (!t) return okStatus();
    const Point2 pos = Point2(t->position()[0], t->position()[1]) + d;
    return api_drawing::drawingsOf(h_.session()).updateSheetText(id, api::Json{{"position", {pos.x(), pos.y()}}});
}

bool SheetTextTool::canEdit(const std::string& id, QString*) const { return textIn(sheet(), id) != nullptr; }

bool SheetTextTool::edit(const std::string& id) {
    const SheetRef ref = sheet();
    const doc::SheetText* t = textIn(ref, id);
    if (!t) return false;
    select(id);
    openEditor(Point2(t->position()[0], t->position()[1]), id, t->text(), t->styles());
    return true;
}

int SheetTextTool::editVariant() const { return 1; }

Status SheetTextTool::deleteObject(const std::string& id) { return api_drawing::drawingsOf(h_.session()).deleteSheetText(id); }

std::string SheetTextTool::textAt(const Point2& at) const {
    const double margin = safeDiv(PICK_CURVE_PX, view_->zoom());
    const auto& prims = view_->graphics().primitives;
    for (auto it = prims.rbegin(); it != prims.rend(); ++it)
        if (it->kind == drawing::PrimitiveKind::Text && it->role.rfind("text:", 0) == 0 && insideText(*it, at, margin))
            return it->role.substr(5);
    return {};
}

bool SheetTextTool::doubleClick(const Point2& at) {
    const std::string id = textAt(at);
    return !id.empty() && edit(id);
}

void SheetTextTool::openEditor(const Point2& at, const std::string& id, const std::string& content,
                               const std::vector<font::StyleSpan>& styles, const Point2& box) {
    closeEditor();
    editId_ = id;
    editAt_ = at;
    editBox_ = box;
    editor_ = app_widgets::createRichTextField("sheetTextEditor", "sheetEditor", view_);
    editor_->widget()->setObjectName("sheetTextEditorBox");
    editor_->widget()->setAutoFillBackground(true);
    editor_->enableAlignment();
    editor_->setValue(content, styles);
    if (!id.empty())
        if (const SheetRef ref = sheet(); const doc::SheetText* t = textIn(ref, id)) editor_->setAligns(t->aligns());
    editor_->edit()->setToolTip(txt("ui.drawingText.ctrlEnterDoneEscCancel"));
    int width = SHEET_TEXT_EDITOR_MIN_W_PX;
    QPointF corner = view_->sheetToWidget(at) - QPointF(0, 24);
    const auto fr = id.empty() ? std::optional<std::array<Point2, 4>>() : frameOf(id);
    if (fr) {
        width = std::max(width, int(std::ceil(((*fr)[1] - (*fr)[0]).norm() * view_->zoom())) + 24);
        corner = view_->sheetToWidget((*fr)[0]);
    }
    if (box.x() > 0) width = std::max(SHEET_TEXT_EDITOR_MIN_W_PX, int(std::ceil(box.x() * view_->zoom())) + 24);
    editor_->setMinimumTextWidth(width);
    editor_->widget()->adjustSize();
    const int barH = editor_->widget()->height() - editor_->edit()->height();
    editor_->widget()->move(std::max(0, int(corner.x())), std::max(0, int(corner.y()) - barH));
    editor_->onHeightChanged(editor_->widget(), [e = editor_] { e->widget()->adjustSize(); });
    editor_->edit()->installEventFilter(this);
    editor_->widget()->show();
    editor_->widget()->raise();
    editor_->edit()->setFocus(Qt::OtherFocusReason);
    editor_->edit()->moveCursor(QTextCursor::End);
    status(h_, text("ui.status.editText"));
}

void SheetTextTool::closeEditor() {
    if (!editor_) return;
    app_widgets::RichTextField* e = std::exchange(editor_, nullptr);
    e->edit()->removeEventFilter(this);
    e->widget()->hide();
    e->widget()->deleteLater();
    editId_.clear();
    status(h_, QString());
}

void SheetTextTool::commitEditor() {
    if (!editor_) return;
    const auto [body, styles] = editor_->value();
    const auto aligns = trimAligns(editor_->aligns());
    const std::string id = editId_;
    const Point2 at = editAt_, box = editBox_;
    closeEditor();
    const bool blank = body.find_first_not_of(" \t\r\n") == std::string::npos;
    auto& s = h_.session();
    if (id.empty()) {
        if (blank) return;
        api::Json def{{"position", {at.x(), at.y()}}, {"text", body}, {"height", drawing::SHEET_TEXT_DEFAULT_MM}};
        if (!styles.empty()) def["styles"] = stylesJson(styles);
        if (!aligns.empty()) def["aligns"] = alignsJson(aligns);
        if (box.x() > 0) def["boxWidth"] = box.x(), def["boxHeight"] = box.y();
        auto r = api_drawing::drawingsOf(s).addSheetText(h_.currentSheet(), def);
        if (!r) failed(h_, r.error());
        else select(*r);
        return;
    }
    const SheetRef ref = sheet();
    const doc::SheetText* t = textIn(ref, id);
    if (!t || (t->text() == body && t->styles() == styles && trimAligns(t->aligns()) == aligns)) return;
    auto st = blank ? api_drawing::drawingsOf(s).deleteSheetText(id)
                    : api_drawing::drawingsOf(s).updateSheetText(id, api::Json{{"text", body}, {"styles", stylesJson(styles)}, {"aligns", alignsJson(aligns)}});
    if (!st) failed(h_, st.error());
}

void SheetTextTool::applyField(const api::Json& def) {
    if (selected_.empty()) return;
    if (auto s = api_drawing::drawingsOf(h_.session()).updateSheetText(selected_, def); !s) {
        failed(h_, s.error());
        refreshBar();
    }
}

bool SheetTextTool::eventFilter(QObject* o, QEvent* e) {
    QObject* editor = editor_ ? editor_->edit() : nullptr;
    if (e->type() == QEvent::ShortcutOverride && (o == editor || o == content_)) {
        auto* k = static_cast<QKeyEvent*>(e);
        const bool done = (k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter) && (k->modifiers() & Qt::ControlModifier);
        if (done || (o == editor && k->key() == Qt::Key_Escape)) {
            e->accept();
            return true;
        }
    }
    if (e->type() == QEvent::KeyPress) {
        auto* k = static_cast<QKeyEvent*>(e);
        const bool done = (k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter) && (k->modifiers() & Qt::ControlModifier);
        if (o == editor) {
            if (done) {
                commitEditor();
                return true;
            }
            if (k->key() == Qt::Key_Escape) {
                closeEditor();
                return true;
            }
        } else if (o == content_ && done) {
            content_->clearFocus();
            return true;
        }
    } else if (e->type() == QEvent::FocusOut) {
        if (static_cast<QFocusEvent*>(e)->reason() == Qt::PopupFocusReason) return QObject::eventFilter(o, e);
        if (o == editor) {
            commitEditor();
        } else if (o == content_) {
            const auto [body, styles] = contentField_->value();
            const auto aligns = trimAligns(contentField_->aligns());
            const SheetRef ref = sheet();
            const doc::SheetText* t = textIn(ref, selected_);
            if (!t || (t->text() == body && t->styles() == styles && trimAligns(t->aligns()) == aligns)) return QObject::eventFilter(o, e);
            if (body.find_first_not_of(" \t\r\n") == std::string::npos) {
                toast(h_, text("ui.sheetText.empty"), true);
                refreshBar();
            } else {
                applyField(api::Json{{"text", body}, {"styles", stylesJson(styles)}, {"aligns", alignsJson(aligns)}});
            }
        }
    }
    return QObject::eventFilter(o, e);
}

bool SheetTextTool::escape() {
    if (pickingLeader_) {
        setPickingLeader(false);
        return true;
    }
    if (editor_) {
        closeEditor();
        return true;
    }
    if (placing_) {
        setPlacing(false);
        return true;
    }
    return SheetObjectTool::escape();
}

bool SheetTextTool::press(const Point2& at) {
    if (editor_) commitEditor();
    if (placing_) {
        placePressed_ = true;
        placeFrom_ = placeTo_ = at;
        return true;
    }
    if (pickingLeader_) {
        setPickingLeader(false);
        const auto vp = viewPointAt(at);
        if (!vp) {
            toast(h_, text("error.DRAWING_MARK_TARGET_OFF_PART"), true);
            return true;
        }
        applyField(api::Json{{"view", vp->first}, {"target", {vp->second.x(), vp->second.y()}}});
        return true;
    }
    if (view_->toolActive()) return false;
    if (const auto end = selected_.empty() || editor_ ? std::nullopt : leaderEndOf(selected_);
        end && (*end - at).norm() * view_->zoom() <= PICK_CURVE_PX) {
        leaderDrag_ = true;
        leaderTo_ = at;
        return true;
    }
    if (const int c = cornerAt(at); c >= 0) {
        corner_ = c;
        cornerFrame_ = *frameOf(selected_);
        cornerTo_ = at;
        return true;
    }
    const std::string id = textAt(at);
    if (id.empty()) return false;
    select(id);
    pressed_ = true;
    dragging_ = false;
    pressAt_ = at;
    dragDelta_ = Point2(0, 0);
    return true;
}

void SheetTextTool::move(const Point2& at, bool leftDown) {
    if (!leftDown) return;
    if (placePressed_) {
        placeTo_ = at;
        view_->update();
        return;
    }
    if (corner_ >= 0) {
        cornerTo_ = at;
        view_->update();
        return;
    }
    if (leaderDrag_) {
        leaderTo_ = at;
        view_->update();
        return;
    }
    if (!pressed_) return;
    if (!dragging_ && (at - pressAt_).norm() * view_->zoom() > DRAG_THRESHOLD_PX) dragging_ = true;
    if (!dragging_) return;
    dragDelta_ = at - pressAt_;
    view_->update();
}

void SheetTextTool::release(const Point2& at) {
    if (placePressed_) {
        placePressed_ = false;
        setPlacing(false);
        const Point2 d = at - placeFrom_;
        if (std::abs(d.x()) * view_->zoom() > DRAG_THRESHOLD_PX && std::abs(d.y()) * view_->zoom() > DRAG_THRESHOLD_PX) {
            const Point2 tl(std::min(at.x(), placeFrom_.x()), std::max(at.y(), placeFrom_.y()));
            const double h = drawing::SHEET_TEXT_DEFAULT_MM;
            openEditor(tl - Point2(0, drawing::SHEET_TEXT_FRAME_TOP * h), {}, {}, {}, Point2(std::abs(d.x()), std::abs(d.y())));
        } else {
            openEditor(placeFrom_, {}, {}, {});
        }
        view_->update();
        return;
    }
    if (corner_ >= 0) {
        const auto f = draggedFrame();
        corner_ = -1;
        view_->update();
        const SheetRef ref = sheet();
        const doc::SheetText* t = textIn(ref, selected_);
        if (!t) return;
        const double w = (f[1] - f[0]).norm(), hgt = (f[3] - f[0]).norm();
        const double a = t->angle() * PI / 180;
        const Point2 down(std::sin(a), -std::cos(a));
        doc::SheetText nt = *t;
        nt.boxWidth() = w;
        nt.boxHeight() = hgt;
        const Point2 pos = drawing::sheetTextPositionFor(nt, f[0] + drawing::SHEET_TEXT_FRAME_TOP * t->height() * down);
        applyField(api::Json{{"position", {pos.x(), pos.y()}}, {"boxWidth", w}, {"boxHeight", hgt}});
        return;
    }
    if (leaderDrag_) {
        leaderDrag_ = false;
        view_->update();
        const SheetRef ref = sheet();
        const doc::SheetText* t = textIn(ref, selected_);
        if (!t) return;
        for (const auto& pl : view_->graphics().placements)
            if (pl.view == t->view()) {
                const Point2 q = pl.toView(at);
                applyField(api::Json{{"target", {q.x(), q.y()}}});
            }
        return;
    }
    pressed_ = false;
    if (!dragging_) return;
    dragging_ = false;
    const Point2 d = dragDelta_;
    dragDelta_ = Point2(0, 0);
    view_->update();
    const SheetRef ref = sheet();
    const doc::SheetText* t = textIn(ref, selected_);
    if (!t) return;
    const Point2 pos = Point2(t->position()[0], t->position()[1]) + d;
    applyField(api::Json{{"position", {pos.x(), pos.y()}}});
}

std::optional<std::array<Point2, 4>> SheetTextTool::frameOf(const std::string& id) const {
    const SheetRef ref = sheet();
    const doc::SheetText* t = textIn(ref, id);
    if (!t) return std::nullopt;
    size_t lines = 0;
    double right = 0;
    const double a = t->angle() * PI / 180, c = std::cos(a), sn = std::sin(a);
    const Point2 o = drawing::sheetTextOrigin(*t);
    for (const auto& pr : view_->graphics().primitives) {
        if (pr.kind != drawing::PrimitiveKind::Text || pr.role != "text:" + id) continue;
        ++lines;
        if (t->boxWidth() > 0) continue;
        if (auto ol = api_drawing::Presentation::textOutline(pr))
            for (const auto& cont : ol->contours)
                for (const auto& cv : cont)
                    for (const Point2& v : {cv.a, cv.b}) right = std::max(right, c * (v.x() - o.x()) + sn * (v.y() - o.y()));
    }
    doc::SheetText f = *t;
    f.position() = {o.x(), o.y()};
    f.anchor().clear();
    if (f.boxWidth() <= 0) f.boxWidth() = std::max(right, t->height());
    return api_drawing::Presentation::sheetTextFrame(f, lines);
}

int SheetTextTool::cornerAt(const Point2& at) const {
    if (selected_.empty() || editor_) return -1;
    const auto f = frameOf(selected_);
    if (!f) return -1;
    const double r = safeDiv(TEXT_FRAME_HANDLE_PX, view_->zoom());
    for (int i = 0; i < 4; ++i)
        if (std::abs((*f)[size_t(i)].x() - at.x()) <= r && std::abs((*f)[size_t(i)].y() - at.y()) <= r) return i;
    return -1;
}

std::array<Point2, 4> SheetTextTool::draggedFrame() const {
    const auto& f0 = cornerFrame_;
    const Point2 opp = frameLocal(f0, f0[size_t((corner_ + 2) % 4)]);
    const Point2 cur = frameLocal(f0, cornerTo_);
    const SheetRef ref = sheet();
    const doc::SheetText* t = textIn(ref, selected_);
    const double minW = t ? t->height() : 1;
    double x0 = std::min(opp.x(), cur.x()), x1 = std::max(opp.x(), cur.x());
    double y0 = std::min(opp.y(), cur.y()), y1 = std::max(opp.y(), cur.y());
    if (x1 - x0 < minW) (cur.x() < opp.x() ? x0 : x1) = cur.x() < opp.x() ? x1 - minW : x0 + minW;
    if (y1 - y0 < minW) (cur.y() < opp.y() ? y0 : y1) = cur.y() < opp.y() ? y1 - minW : y0 + minW;
    const Point2 ux = (f0[1] - f0[0]).norm() > 1e-12 ? Point2((f0[1] - f0[0]).normalized()) : Point2(1, 0);
    const Point2 uy(-ux.y(), ux.x());
    auto at = [&](double x, double y) { return Point2(f0[0] + x * ux + y * uy); };
    return {at(x0, y1), at(x1, y1), at(x1, y0), at(x0, y0)};
}

bool SheetTextTool::key(int k) {
    if (editor_) return false;
    return SheetObjectTool::key(k);
}

void SheetTextTool::paint(QPainter& p) {
    auto quad = [&](const std::array<Point2, 4>& f, bool handles) {
        QPolygonF poly;
        for (const auto& c : f) poly << view_->sheetToWidget(c);
        p.setPen(QPen(COLOR_SELECTED.color, 1, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(poly);
        if (!handles) return;
        p.setPen(QPen(COLOR_SELECTED.color, 1));
        p.setBrush(Qt::white);
        const double r = TEXT_FRAME_HANDLE_PX / 2.0;
        for (const QPointF& c : poly) p.drawRect(QRectF(c.x() - r, c.y() - r, 2 * r, 2 * r));
    };
    if (placePressed_ && (placeTo_ - placeFrom_).norm() > 0) {
        const Point2 a = placeFrom_, b = placeTo_;
        quad({Point2(std::min(a.x(), b.x()), std::max(a.y(), b.y())), Point2(std::max(a.x(), b.x()), std::max(a.y(), b.y())),
              Point2(std::max(a.x(), b.x()), std::min(a.y(), b.y())), Point2(std::min(a.x(), b.x()), std::min(a.y(), b.y()))},
             false);
    }
    if (selected_.empty()) return;
    for (const auto& pr : view_->graphics().primitives)
        if (pr.kind == drawing::PrimitiveKind::Text && pr.role == "text:" + selected_) fillText(p, *view_, pr, dragDelta_, COLOR_SELECTED.color);
    if (leaderDrag_) {
        p.setPen(QPen(COLOR_SELECTED.color, 1));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(view_->sheetToWidget(leaderTo_), 5.0, 5.0);
        return;
    }
    if (dragging_ || editor_) return;
    if (corner_ >= 0) {
        quad(draggedFrame(), true);
    } else if (const auto f = frameOf(selected_)) {
        quad(*f, true);
    }
}

void SheetTextTool::fillFonts() {
    const QSignalBlocker b(font_);
    font_->clear();
    font_->addItem(QString::fromUtf8(txt("ui.drawingText.asInDrawing")), QString());
    for (const auto& n : api_drawing::Presentation::fonts()) font_->addItem(QString::fromStdString(n), QString::fromStdString(n));
}

void SheetTextTool::refreshBar() {
    const SheetRef ref = sheet();
    const doc::SheetText* t = textIn(ref, selected_);
    bar_->setVisible(t != nullptr);
    if (!t) return;
    const QSignalBlocker b1(font_), b2(height_), b3(kerning_), b4(styleFiles_), b5(anchor_), b6(boxFrame_);
    anchor_->setCurrentIndex(std::max(0, anchor_->findData(QString::fromStdString(t->anchor()))));
    boxFrame_->setChecked(t->frame());
    noLeader_->setEnabled(!t->view().empty());
    kerning_->setChecked(t->kerning());
    styleFiles_->setChecked(t->styleFiles());
    if (!content_->hasFocus()) {
        contentField_->setValue(t->text(), t->styles());
        contentField_->setAligns(t->aligns());
    }
    fillFonts();
    int fi = font_->findData(QString::fromStdString(t->font()));
    if (fi < 0) {
        font_->addItem(t->font() == "gost" ? QString::fromUtf8(txt("ui.drawingText.gostTypeB")) : t->font() == "iso" ? QString("ISO")
                                                                                                         : QString::fromStdString(t->font()),
                       QString::fromStdString(t->font()));
        fi = font_->count() - 1;
    }
    font_->setCurrentIndex(fi);
    if (!height_->lineEdit()->hasFocus()) {
        const QString h = sheetNumberText(t->height());
        height_->setCurrentIndex(height_->findText(h));
        height_->setEditText(h);
    }
    if (!angle_->widget()->hasFocus()) angle_->widget()->setText(sheetNumberText(t->angle()));
}

}
