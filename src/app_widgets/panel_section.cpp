// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/panel_section.h"

#include "app_widgets/messages.h"
#include "app_widgets/popup_box.h"
#include "app_widgets/theme.h"

#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace construe::app {

namespace {

constexpr int SECTION_OPEN_SETTLE_MS = 2 * EXPR_CHECK_DEBOUNCE_MS;
const char* const COLLAPSED_GLYPH = "\u25B8";
const char* const EXPANDED_GLYPH = "\u25BE";

bool partOfInput(const QWidget* w) {
    for (const QWidget* p = w->parentWidget(); p; p = p->parentWidget())
        if (qobject_cast<const QComboBox*>(p) || qobject_cast<const QAbstractSpinBox*>(p)) return true;
    return false;
}

}

QString panelInputValue(const QWidget* w) {
    if (const auto* c = qobject_cast<const QComboBox*>(w)) return QStringLiteral("c:") + c->currentText();
    if (const auto* s = qobject_cast<const QAbstractSpinBox*>(w)) return QStringLiteral("s:") + s->text();
    if (partOfInput(w)) return {};
    if (const auto* e = qobject_cast<const QLineEdit*>(w)) return QStringLiteral("e:") + e->text();
    if (const auto* b = qobject_cast<const QAbstractButton*>(w))
        return b->isCheckable() ? QString(b->isChecked() ? "b:1" : "b:0") : QString();
    if (const auto* t = qobject_cast<const QPlainTextEdit*>(w)) return QStringLiteral("t:") + t->toPlainText();
    if (const auto* t = qobject_cast<const QTextEdit*>(w)) return QStringLiteral("t:") + t->toPlainText();
    if (const auto* l = qobject_cast<const QListWidget*>(w)) {
        QString v = QStringLiteral("l:");
        for (int i = 0; i < l->count(); ++i) {
            const auto* it = l->item(i);
            v += it->text() + (it->checkState() == Qt::Checked ? "+" : "") + "\n";
        }
        return v;
    }
    return {};
}

PanelSection::PanelSection(const QString& name, const QString& title, QWidget* parent) : QWidget(parent), title_(title) {
    setObjectName(name + "Section");
    auto* col = new QVBoxLayout(this);
    col->setContentsMargins(0, 0, 0, 0);
    col->setSpacing(0);
    auto* head = head_ = new QHBoxLayout;
    head->setContentsMargins(0, 0, 0, 0);
    header_ = new QToolButton;
    header_->setObjectName(name + "SectionHeader");
    header_->setProperty(HEADER_PROPERTY, true);
    header_->setAutoRaise(true);
    header_->setToolButtonStyle(Qt::ToolButtonTextOnly);
    header_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    header_->setStyleSheet("QToolButton { text-align: left; font-weight: bold; }");
    head->addWidget(header_, 1);
    setMark_ = new QLabel(txt("ui.panel.sectionSet"));
    setMark_->setObjectName(name + "SectionSet");
    setMark_->setToolTip(txt("ui.panel.sectionSetTip"));
    setMark_->setStyleSheet(QString("QLabel { color: %1; }").arg(COLOR_INFO.color.name()));
    setMark_->hide();
    head->addWidget(setMark_);
    errorMark_ = new QLabel("!");
    errorMark_->setObjectName(name + "SectionError");
    errorMark_->setToolTip(txt("ui.panel.sectionErrorTip"));
    errorMark_->setStyleSheet(QString("QLabel { color: %1; font-weight: bold; }").arg(COLOR_ERROR_TEXT.color.name()));
    errorMark_->hide();
    head->addWidget(errorMark_);
    col->addLayout(head);
    body_ = new QWidget;
    body_->setObjectName(name + "SectionBody");
    form_ = new QFormLayout(body_);
    form_->setContentsMargins(0, 0, 0, 0);
    form_->setVerticalSpacing(PANEL_ROW_SPACING_PX);
    body_->hide();
    col->addWidget(body_);
    connect(header_, &QToolButton::clicked, this, [this] { setExpanded(!expanded_); });
    updateHeader();
}

void PanelSection::retranslate(const QString& from, const QString& to) {
    if (const QString t = translatedText(title_, from, to); !t.isEmpty()) setTitle(t);
}

void PanelSection::addHeaderWidget(QWidget* w, int stretch) {
    head_->setStretchFactor(header_, 0);
    header_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    head_->insertWidget(head_->indexOf(setMark_), w, stretch);
}

void PanelSection::setTitle(const QString& title) {
    title_ = title;
    updateHeader();
}

void PanelSection::setExpanded(bool on) {
    if (on == expanded_) return;
    expanded_ = on;
    body_->setVisible(on);
    updateHeader();
    if (on)
        QTimer::singleShot(0, this, [this] {
            for (QWidget* p = parentWidget(); p; p = p->parentWidget())
                if (auto* s = qobject_cast<QScrollArea*>(p->parentWidget() ? p->parentWidget()->parentWidget() : nullptr);
                    s && s->widget() == p) {
                    s->ensureWidgetVisible(this, 0, 0);
                    break;
                }
        });
    emit expandedChanged(on);
}

void PanelSection::endOpening() {
    refreshMarks();
    opening_ = false;
}

void PanelSection::setAvailable(bool on) {
    available_ = on;
    updateShown();
}

void PanelSection::updateShown() {
    bool rows = false;
    for (QWidget* w : body_->findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
        if (!w->isHidden()) {
            rows = true;
            break;
        }
    const bool on = available_ && rows;
    if (isHidden() != on) return;
    setVisible(on);
    if (on && opensWhenShown_ && !opening_) setExpanded(true);
}

void PanelSection::updateHeader() {
    header_->setText(QString::fromUtf8(expanded_ ? EXPANDED_GLYPH : COLLAPSED_GLYPH) + " " + title_);
}

std::vector<QWidget*> PanelSection::inputs() const {
    std::vector<QWidget*> out;
    for (QWidget* w : body_->findChildren<QWidget*>())
        if (!panelInputValue(w).isNull()) out.push_back(w);
    return out;
}

void PanelSection::captureDefaults() {
    defaults_.clear();
    for (QWidget* w : inputs()) defaults_.emplace_back(w, panelInputValue(w));
    captured_ = true;
    armed_ = false;
    watch();
    refreshMarks();
    QTimer::singleShot(SECTION_OPEN_SETTLE_MS, this, [this] {
        error_ = hasError();
        armed_ = true;
    });
}

void PanelSection::watch() {
    for (QWidget* w : body_->findChildren<QWidget*>()) {
        if (w->property("construeSectionWatched").toBool() || w == header_ || w == setMark_ || w == errorMark_) continue;
        w->setProperty("construeSectionWatched", true);
        w->installEventFilter(this);
        if (auto* e = qobject_cast<QLineEdit*>(w)) connect(e, &QLineEdit::textChanged, this, &PanelSection::queueRefresh);
        else if (auto* c = qobject_cast<QComboBox*>(w))
            connect(c, &QComboBox::currentIndexChanged, this, &PanelSection::queueRefresh);
        else if (auto* b = qobject_cast<QAbstractButton*>(w))
            connect(b, &QAbstractButton::toggled, this, &PanelSection::queueRefresh);
        else if (auto* l = qobject_cast<QListWidget*>(w))
            connect(l, &QListWidget::itemChanged, this, &PanelSection::queueRefresh);
    }
}

bool PanelSection::eventFilter(QObject* o, QEvent* e) {
    if (e->type() == QEvent::DynamicPropertyChange || e->type() == QEvent::StyleChange ||
        e->type() == QEvent::EnabledChange || e->type() == QEvent::ShowToParent || e->type() == QEvent::HideToParent)
        queueRefresh();
    return QWidget::eventFilter(o, e);
}

void PanelSection::queueRefresh() {
    if (refreshQueued_) return;
    refreshQueued_ = true;
    QTimer::singleShot(0, this, [this] {
        refreshQueued_ = false;
        refreshMarks();
    });
}

bool PanelSection::isSet() const {
    if (setTest_) return setTest_();
    if (!captured_) return false;
    for (const auto& [w, value] : defaults_) {
        if (!w || !w->isEnabled() || !w->isVisibleTo(body_)) continue;
        if (panelInputValue(w) != value) return true;
    }
    return false;
}

bool PanelSection::hasError() const {
    for (QWidget* w : body_->findChildren<QWidget*>()) {
        if (!w->isVisibleTo(body_) || !w->isEnabled()) continue;
        if (w->property(FIELD_MARK_PROPERTY).toInt() == int(FieldMark::Error) && !w->styleSheet().isEmpty()) return true;
        if (w->property("previewMark").toString() == "error") return true;
    }
    return false;
}

void PanelSection::refreshMarks() {
    watch();
    updateShown();
    setMark_->setVisible(isSet());
    const bool error = hasError();
    errorMark_->setVisible(error);
    if (error && !error_ && armed_) setExpanded(true);
    error_ = error;
}

PanelForm::PanelForm(QWidget* parent) : QFormLayout(parent) { setVerticalSpacing(PANEL_ROW_SPACING_PX); }

PanelSection* PanelForm::addSection(const QString& name, const QString& title, PanelSection* in) {
    auto* s = new PanelSection(name, title);
    if (in) in->form()->addRow(s);
    else addRow(s);
    sections_.push_back(s);
    return s;
}

namespace {

bool layoutHolds(const QLayout* l, const QWidget* w) {
    for (int i = 0; i < l->count(); ++i) {
        QLayoutItem* it = l->itemAt(i);
        if (QWidget* iw = it->widget(); iw && (iw == w || iw->isAncestorOf(w))) return true;
        if (QLayout* il = it->layout(); il && layoutHolds(il, w)) return true;
    }
    return false;
}

int rowHolding(const QFormLayout* f, const QWidget* w) {
    for (int r = 0; r < f->rowCount(); ++r)
        for (auto role : {QFormLayout::LabelRole, QFormLayout::FieldRole, QFormLayout::SpanningRole}) {
            QLayoutItem* it = f->itemAt(r, role);
            if (!it) continue;
            if (QWidget* iw = it->widget(); iw && (iw == w || iw->isAncestorOf(w))) return r;
            if (QLayout* il = it->layout(); il && layoutHolds(il, w)) return r;
        }
    return -1;
}

}

void PanelForm::moveToSection(PanelSection* section, std::initializer_list<QWidget*> rows) {
    for (QWidget* w : rows) {
        if (!w) continue;
        QFormLayout* from = nullptr;
        int row = -1;
        holderOf(w, from, row, section);
        if (row < 0) continue;
        const QFormLayout::TakeRowResult r = from->takeRow(row);
        if (!r.fieldItem) continue;
        QWidget* label = r.labelItem ? r.labelItem->widget() : nullptr;
        QWidget* fieldWidget = r.fieldItem->widget();
        QLayout* fieldLayout = r.fieldItem->layout();
        if (fieldLayout) fieldLayout->setParent(nullptr);
        QFormLayout* to = section->form();
        if (label && fieldWidget) to->addRow(label, fieldWidget);
        else if (label && fieldLayout) to->addRow(label, fieldLayout);
        else if (fieldWidget) to->addRow(fieldWidget);
        else if (fieldLayout) to->addRow(fieldLayout);
        delete r.labelItem;
        if (!fieldLayout) delete r.fieldItem;
    }
}

QFormLayout* PanelForm::formOf(const QObject* field) const {
    auto holds = [field](const QFormLayout* f) {
        int row = -1;
        QFormLayout::ItemRole role{};
        if (auto* w = qobject_cast<const QWidget*>(field)) f->getWidgetPosition(const_cast<QWidget*>(w), &row, &role);
        else if (auto* l = qobject_cast<const QLayout*>(field)) f->getLayoutPosition(const_cast<QLayout*>(l), &row, &role);
        return row >= 0;
    };
    if (holds(this)) return const_cast<PanelForm*>(this);
    for (auto* s : sections_)
        if (holds(s->form())) return s->form();
    return nullptr;
}

void PanelForm::holderOf(const QWidget* w, QFormLayout*& form, int& row, const PanelSection* skip) const {
    for (auto it = sections_.rbegin(); it != sections_.rend(); ++it) {
        if (*it == skip) continue;
        if (const int r = rowHolding((*it)->form(), w); r >= 0) {
            form = (*it)->form(), row = r;
            return;
        }
    }
    row = rowHolding(this, w);
    form = row >= 0 ? const_cast<PanelForm*>(this) : nullptr;
}

void PanelForm::setRowVisibleOf(QWidget* inside, bool on) {
    QFormLayout* f = nullptr;
    int r = -1;
    holderOf(inside, f, r);
    if (!f) return;
    if (f == this) QFormLayout::setRowVisible(r, on);
    else f->setRowVisible(r, on);
}

PanelSection* PanelForm::sectionOf(const QObject* field) const {
    QFormLayout* f = formOf(field);
    for (auto* s : sections_)
        if (s->form() == f) return s;
    return nullptr;
}

void PanelForm::setRowVisible(QWidget* field, bool on) {
    if (auto* f = formOf(field)) f->setRowVisible(field, on);
}

void PanelForm::setRowVisible(QLayout* field, bool on) {
    if (auto* f = formOf(field)) f->setRowVisible(field, on);
}

QWidget* PanelForm::labelForField(QWidget* field) const {
    auto* f = formOf(field);
    return f ? f->labelForField(field) : nullptr;
}

QWidget* PanelForm::labelForField(QLayout* field) const {
    auto* f = formOf(field);
    return f ? f->labelForField(field) : nullptr;
}

void PanelForm::collapseSections() {
    for (auto* s : sections_) {
        s->beginOpening();
        s->setExpanded(false);
    }
}

void PanelForm::endOpening() {
    for (auto* s : sections_) s->endOpening();
}

void PanelForm::captureSectionDefaults(bool force) {
    for (auto* s : sections_)
        if (force || !s->defaultsCaptured()) s->captureDefaults();
}

PanelScroll::PanelScroll(QWidget* content, QWidget* parent) : QScrollArea(parent) {
    setObjectName("panelScroll");
    setFrameShape(QFrame::NoFrame);
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    content->setAutoFillBackground(false);
    setWidget(content);
    viewport()->setAutoFillBackground(false);
}

QSize PanelScroll::minimumSizeHint() const {
    const QWidget* w = widget();
    const int width = w ? w->minimumSizeHint().width() + verticalScrollBar()->sizeHint().width() : 0;
    return {width, 0};
}

QSize PanelScroll::sizeHint() const {
    const QWidget* w = widget();
    if (!w) return QScrollArea::sizeHint();
    const QSize s = w->sizeHint();
    return {s.width() + verticalScrollBar()->sizeHint().width(), s.height()};
}

}
