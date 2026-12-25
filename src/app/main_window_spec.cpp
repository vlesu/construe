// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"
#include "app/changes_editor.h"

#include "app_widgets/messages.h"
#include "app_drawing/sheet_output.h"
#include "app_widgets/theme.h"
#include "api/core.h"
#include "api_drawing/drawings.h"

#include <QApplication>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace construe::app {

namespace {

enum SpecColumn { COL_SECTION, COL_POSITION, COL_DESIGNATION, COL_NAME, COL_QTY, COL_NOTE, COL_MASS, COL_FORMAT, COL_ZONE, COL_COUNT };
constexpr int SPEC_PANEL_W = 480;

const char* extraField(int column) {
    switch (column) {
        case COL_SECTION: return "section";
        case COL_FORMAT: return "format";
        case COL_ZONE: return "zone";
        case COL_POSITION: return "position";
        case COL_DESIGNATION: return "designation";
        case COL_NAME: return "name";
        case COL_QTY: return "quantity";
        case COL_NOTE: return "note";
        default: return nullptr;
    }
}

std::optional<long long> parsePosition(const QString& s, bool& ok) {
    ok = true;
    if (s.isEmpty()) return std::nullopt;
    bool num = false;
    const long long v = s.toLongLong(&num);
    if (!num || v < 1 || v > 999999) ok = false;
    return v;
}

class SpecSectionDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem&, const QModelIndex&) const override {
        auto* c = new QComboBox(parent);
        c->setObjectName("specRowSection");
        for (const auto& sec : drawing::specSections()) c->addItem(QString::fromStdString(app_drawing::specSectionLabel(sec)), QString::fromStdString(sec));
        auto* self = const_cast<SpecSectionDelegate*>(this);
        connect(c, &QComboBox::activated, self, [self, c] {
            emit self->commitData(c);
            emit self->closeEditor(c);
        });
        return c;
    }
    void setEditorData(QWidget* e, const QModelIndex& i) const override {
        auto* c = static_cast<QComboBox*>(e);
        c->setCurrentIndex(std::max(0, c->findData(i.data(Qt::UserRole))));
    }
    void setModelData(QWidget* e, QAbstractItemModel* m, const QModelIndex& i) const override {
        auto* c = static_cast<QComboBox*>(e);
        if (c->currentData() == i.data(Qt::UserRole)) return;
        {
            const QSignalBlocker b(m);
            m->setData(i, c->currentText(), Qt::DisplayRole);
        }
        m->setData(i, c->currentData(), Qt::UserRole);
    }
};

}

bool MainWindow::specificationActive() const { return api::core(model_->session()).document().document->active().isSpecification(); }

QWidget* MainWindow::buildSpecPage() {
    specPage_ = new QWidget;
    specPage_->setObjectName("specPage");
    auto* row = new QHBoxLayout(specPage_);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    specView_ = app_drawing::createSheetCanvas();
    if (appSettings_) specView_->setInvertWheel(appSettings_->invertWheel());
    specView_->widget()->setObjectName("specView");
    row->addWidget(specView_->widget(), 1);
    auto* panel = new QFrame;
    panel->setObjectName("specPanel");
    panel->setFrameShape(QFrame::StyledPanel);
    panel->setFixedWidth(SPEC_PANEL_W);
    auto* v = new QVBoxLayout(panel);
    v->setContentsMargins(6, 6, 6, 6);
    specHeader_ = new QLabel;
    specHeader_->setObjectName("specHeader");
    QFont hf = specHeader_->font();
    hf.setBold(true);
    specHeader_->setFont(hf);
    v->addWidget(specHeader_);
    specErrors_ = new QLabel;
    specErrors_->setObjectName("specErrors");
    specErrors_->setWordWrap(true);
    specErrors_->setStyleSheet(QString("color: %1").arg(COLOR_ERROR_TEXT.color.name()));
    specErrors_->hide();
    v->addWidget(specErrors_);
    auto* langRow = new QHBoxLayout;
    langRow->addWidget(new QLabel(txt("ui.spec.nameLanguage")));
    specLanguage_ = new QComboBox;
    specLanguage_->setObjectName("specLanguage");
    specLanguage_->addItem(txt("ui.spec.langRu"), "ru");
    specLanguage_->addItem(txt("ui.spec.langEn"), "en");
    specLanguage_->addItem(txt("ui.spec.langZh"), "zh");
    langRow->addWidget(specLanguage_, 1);
    v->addLayout(langRow);
    auto* stdRow = new QHBoxLayout;
    stdRow->addWidget(new QLabel(txt("ui.spec.standard")));
    specStandard_ = new QComboBox;
    specStandard_->setObjectName("specStandard");
    specStandard_->addItem(txt("ui.common.gost"), "gost");
    specStandard_->addItem("ISO", "iso");
    stdRow->addWidget(specStandard_, 1);
    v->addLayout(stdRow);
    connect(specStandard_, &QComboBox::currentIndexChanged, this, [this] {
        if (specFilling_) return;
        const QString st = specStandard_->currentData().toString();
        const auto d = api::core(model_->session()).document().document;
        if (!d->active().isSpecification() || QString::fromStdString(d->active().standard().value_or("gost")) == st) return;
        if (auto r = api_drawing::drawingsOf(model_->session()).updateSpecification(api::Json{{"standard", st == "iso" ? api::Json("iso") : api::Json(nullptr)}}); !r)
            feedback_->fail(r.error());
    });
    specChangeLog_ = new QCheckBox(txt("ui.spec.changeLog"));
    specChangeLog_->setObjectName("specChangeLog");
    specChangeLog_->setToolTip(txt("ui.spec.changeLogTip"));
    v->addWidget(specChangeLog_);
    connect(specChangeLog_, &QCheckBox::toggled, this, [this](bool on) {
        if (specFilling_) return;
        const auto d = api::core(model_->session()).document().document;
        if (!d->active().isSpecification() || d->active().specChangeLog() == on) return;
        if (auto r = api_drawing::drawingsOf(model_->session()).updateSpecification(api::Json{{"changeLog", on ? api::Json(true) : api::Json(nullptr)}}); !r)
            feedback_->fail(r.error());
    });
    connect(specLanguage_, &QComboBox::currentIndexChanged, this, [this] {
        if (specFilling_) return;
        const QString lang = specLanguage_->currentData().toString();
        const auto d = api::core(model_->session()).document().document;
        if (!d->active().isSpecification() || QString::fromStdString(d->active().specLanguage().empty() ? "ru" : d->active().specLanguage()) == lang) return;
        if (auto r = api_drawing::drawingsOf(model_->session()).updateSpecification(api::Json{{"language", lang.toStdString()}}); !r) feedback_->fail(r.error());
    });
    specRows_ = new QTableWidget(0, COL_COUNT);
    specRows_->setObjectName("specRows");
    specRows_->setHorizontalHeaderLabels({txt("ui.common.section2"), txt("ui.spec.item"), txt("ui.common.designation"), txt("ui.common.name2"),
                                          txt("ui.spec.qty"), txt("ui.spec.note"), txt("ui.props.massKg"), txt("ui.spec.format"), txt("ui.spec.zone")});
    specRows_->setItemDelegateForColumn(COL_SECTION, new SpecSectionDelegate(specRows_));
    specRows_->verticalHeader()->hide();
    specRows_->setSelectionBehavior(QAbstractItemView::SelectRows);
    specRows_->setSelectionMode(QAbstractItemView::SingleSelection);
    specRows_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    specRows_->horizontalHeader()->setSectionResizeMode(COL_NAME, QHeaderView::Stretch);
    for (int c : {COL_SECTION, COL_POSITION, COL_QTY, COL_MASS, COL_FORMAT, COL_ZONE}) specRows_->horizontalHeader()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    v->addWidget(specRows_, 3);
    connect(specRows_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
        if (specFilling_ || !item) return;
        const int r = item->row(), c = item->column();
        const QString t = c == COL_SECTION ? item->data(Qt::UserRole).toString() : item->text().trimmed();
        QMetaObject::invokeMethod(this, [this, r, c, t] { specCellEdited(r, c, t); }, Qt::QueuedConnection);
    });
    connect(specRows_, &QTableWidget::itemSelectionChanged, this, [this] { specDeleteRow_->setEnabled(specRowDeletable()); });
    auto* rowBar = new QHBoxLayout;
    rowBar->addWidget(new QLabel(txt("ui.common.section2")));
    specSection_ = new QComboBox;
    specSection_->setObjectName("specSection");
    for (const auto& s : drawing::specSections()) specSection_->addItem(QString::fromStdString(app_drawing::specSectionLabel(s)), QString::fromStdString(s));
    specSection_->setCurrentIndex(specSection_->findData("other"));
    rowBar->addWidget(specSection_, 1);
    auto* add = new QToolButton;
    add->setObjectName("specAddRow");
    add->setText(txt("ui.spec.addRow"));
    add->setToolTip(txt("ui.spec.addAManualRowTo"));
    connect(add, &QToolButton::clicked, this, [this] { specAddRow(); });
    rowBar->addWidget(add);
    specDeleteRow_ = new QToolButton;
    specDeleteRow_->setObjectName("specDeleteRow");
    specDeleteRow_->setText(txt("ui.spec.deleteRow"));
    specDeleteRow_->setToolTip(txt("ui.spec.deleteTheSelectedManualRow"));
    specDeleteRow_->setEnabled(false);
    connect(specDeleteRow_, &QToolButton::clicked, this, [this] { specDeleteRow(); });
    rowBar->addWidget(specDeleteRow_);
    v->addLayout(rowBar);
    auto* csv = new QToolButton;
    csv->setObjectName("specSaveCsv");
    csv->setText(txt("ui.spec.saveCsv"));
    csv->setToolTip(txt("ui.spec.saveCsvTip"));
    connect(csv, &QToolButton::clicked, this, [this] { cmdSpecCsv(); });
    v->addWidget(csv);
    auto* tbTitle = new QLabel(txt("ui.spec.titleBlock"));
    tbTitle->setFont(hf);
    v->addWidget(tbTitle);
    specTitleForm_ = app_drawing::createTitleBlockForm(app_drawing::TitleBlockForm::Kind::Specification, "specTitle_", "specTitleLabel_");
    specTitleForm_->setFieldEdited([this](const std::string& key, const std::string& t) { applySpecTitleField(key, QString::fromStdString(t)); });
    v->addWidget(specTitleForm_->widget(), 2);
    specChanges_ = new ChangesEditor("spec");
    connect(specChanges_, &ChangesEditor::edited, this, [this](const Json& cs) { applyChanges(cs, specChanges_); });
    v->addWidget(specChanges_, 1);
    row->addWidget(panel);
    return specPage_;
}

void MainWindow::refreshSpecification() {
    if (!center_ || !specPage_) return;
    auto& s = model_->session();
    const auto d = api::core(s).document().document;
    const doc::Element& el = d->active();
    if (!el.isSpecification()) return;
    auto info = api_drawing::drawingsOf(s).specification();
    if (!info) return;
    const int page = drawing::specPageIndex(currentSheet_);
    if (page < 0 || page >= info->pages) currentSheet_ = drawing::specPageId(0);
    if (auto g = api_drawing::drawingsOf(s).sheetGraphics(currentSheet_)) specView_->setGraphics(std::move(*g));
    const bool arrived = center_->currentWidget() != specPage_;
    center_->setCurrentWidget(specPage_);
    specHeader_->setText(QString(txt("ui.spec.billOfMaterialsN")).arg(QString::fromStdString(el.name())));
    {
        const QSignalBlocker blockLog(specChangeLog_);
        specChangeLog_->setChecked(el.specChangeLog());
        specChanges_->setChanges(el.changes());
        const QSignalBlocker block(specLanguage_);
        specLanguage_->setCurrentIndex(std::max(0, specLanguage_->findData(QString::fromStdString(el.specLanguage().empty() ? "ru" : el.specLanguage()))));
        const QSignalBlocker blockStd(specStandard_);
        specStandard_->setCurrentIndex(el.standard().value_or("") == "iso" ? 1 : 0);
    }
    QStringList errs;
    for (const auto& e : info->content.errors) errs << errorText(e, d.get());
    specErrors_->setText(errs.join("\n"));
    specErrors_->setVisible(!errs.isEmpty());
    QWidget* fw = QApplication::focusWidget();
    const bool editing = fw && fw != specRows_ && specRows_->isAncestorOf(fw);
    if (!editing) {
        const int selected = arrived ? -1 : specRows_->currentRow();
        specFilling_ = true;
        specItems_ = info->content.items;
        specRows_->setRowCount(int(specItems_.size()));
        for (int i = 0; i < int(specItems_.size()); ++i) {
            const auto& it = specItems_[size_t(i)];
            const QString cells[COL_COUNT] = {QString::fromStdString(app_drawing::specSectionLabel(it.section)), QString::fromStdString(it.position),
                                              QString::fromStdString(it.designation), QString::fromStdString(it.name),
                                              QString::fromStdString(it.quantity), QString::fromStdString(it.note),
                                              it.mass ? formatNumber(*it.mass) : QString(),
                                              QString::fromStdString(it.format), QString::fromStdString(it.zone)};
            for (int c = 0; c < COL_COUNT; ++c) {
                auto* cell = new QTableWidgetItem(cells[c]);
                if (c == COL_SECTION) cell->setData(Qt::UserRole, QString::fromStdString(it.section));
                const char* f = extraField(c);
                const bool editable = c != COL_MASS && f && (it.extra >= 0 || app_drawing::specOverridable(f));
                cell->setFlags(editable ? Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsEditable : Qt::ItemIsSelectable | Qt::ItemIsEnabled);
                specRows_->setItem(i, c, cell);
            }
        }
        if (selected >= 0 && selected < specRows_->rowCount()) {
            specRows_->selectRow(selected);
        } else {
            specRows_->setCurrentCell(-1, -1);
            specRows_->clearSelection();
        }
        specFilling_ = false;
        emit specRows_->itemSelectionChanged();
    }
    const auto defaults = api_drawing::drawingsOf(s).titleBlockDefaults(currentSheet_);
    specTitleForm_->setValues(el.specTitleBlock(), defaults ? *defaults : std::map<std::string, std::string>{});
}

void MainWindow::specCellEdited(int row, int column, const QString& text) {
    auto& s = model_->session();
    const auto d = api::core(s).document().document;
    const doc::Element& el = d->active();
    if (!el.isSpecification() || row < 0 || row >= int(specItems_.size())) return;
    const drawing::SpecItem it = specItems_[size_t(row)];
    bool ok = true;
    std::optional<long long> pos;
    if (column == COL_POSITION) {
        pos = parsePosition(text, ok);
        if (!ok) {
            showToast(::construe::app::text("ui.spec.badPosition"), true);
            refreshSpecification();
            return;
        }
    }
    Status st = okStatus();
    if (it.extra >= 0) {
        const char* f = extraField(column);
        if (!f || it.extra >= int(el.specExtraRows().size())) return;
        api::Json rows = api::Json::array();
        for (const auto& r : el.specExtraRows()) rows.push_back(r);
        api::Json& rec = rows[size_t(it.extra)];
        if (column == COL_POSITION) {
            if (pos) rec[f] = *pos;
            else rec.erase(f);
        } else if (text.isEmpty()) {
            rec.erase(f);
        } else {
            rec[f] = text.toStdString();
        }
        st = api_drawing::drawingsOf(s).updateSpecification(api::Json{{"extraRows", rows}});
    } else {
        const char* f = extraField(column);
        if (!f || !app_drawing::specOverridable(f)) return;
        std::optional<api::Json> value;
        if (column == COL_POSITION) {
            if (pos) value = *pos;
        } else if (!text.isEmpty()) {
            value = text.toStdString();
        }
        const auto rows = app_drawing::specRowsWithOverride(el.specRows(), it.key, f, value);
        st = api_drawing::drawingsOf(s).updateSpecification(api::Json{{"rows", rows.empty() ? api::Json(nullptr) : api::Json(rows)}});
    }
    if (!st) {
        feedback_->fail(st.error());
        refreshSpecification();
    }
}

bool MainWindow::specRowDeletable() const {
    if (!specRows_ || !specRows_->selectionModel()->hasSelection()) return false;
    const int r = specRows_->currentRow();
    if (r < 0 || r >= int(specItems_.size())) return false;
    const auto& it = specItems_[size_t(r)];
    if (it.extra >= 0) return true;
    const auto d = api::core(model_->session()).document().document;
    return d->active().isSpecification() && app_drawing::specRowOverridden(d->active().specRows(), it.key);
}

void MainWindow::specAddRow() {
    auto& s = model_->session();
    const auto d = api::core(s).document().document;
    const doc::Element& el = d->active();
    if (!el.isSpecification()) return;
    api::Json rows = api::Json::array();
    for (const auto& r : el.specExtraRows()) rows.push_back(r);
    rows.push_back(api::Json{{"section", specSection_->currentData().toString().toStdString()}});
    const int added = int(rows.size()) - 1;
    if (auto st = api_drawing::drawingsOf(s).updateSpecification(api::Json{{"extraRows", rows}}); !st) {
        feedback_->fail(st.error());
        return;
    }
    for (int i = 0; i < int(specItems_.size()); ++i)
        if (specItems_[size_t(i)].extra == added) specRows_->selectRow(i);
}

void MainWindow::specDeleteRow() {
    auto& s = model_->session();
    const auto d = api::core(s).document().document;
    const doc::Element& el = d->active();
    const int r = specRows_->currentRow();
    if (!el.isSpecification() || r < 0 || r >= int(specItems_.size())) return;
    const int extra = specItems_[size_t(r)].extra;
    if (extra < 0) {
        const std::string& key = specItems_[size_t(r)].key;
        if (!app_drawing::specRowOverridden(el.specRows(), key)) return;
        const auto rows = app_drawing::specRowsWithout(el.specRows(), key);
        if (auto st = api_drawing::drawingsOf(s).updateSpecification(api::Json{{"rows", rows.empty() ? api::Json(nullptr) : api::Json(rows)}}); !st) feedback_->fail(st.error());
        return;
    }
    if (extra >= int(el.specExtraRows().size())) return;
    api::Json rows = api::Json::array();
    for (int i = 0; i < int(el.specExtraRows().size()); ++i)
        if (i != extra) rows.push_back(el.specExtraRows()[size_t(i)]);
    specRows_->clearSelection();
    if (auto st = api_drawing::drawingsOf(s).updateSpecification(api::Json{{"extraRows", rows.empty() ? api::Json(nullptr) : rows}}); !st)
        feedback_->fail(st.error());
}

void MainWindow::applySpecTitleField(const std::string& key, const QString& text) {
    auto& s = model_->session();
    const auto d = api::core(s).document().document;
    const doc::Element& el = d->active();
    if (!el.isSpecification()) return;
    const auto tb = app_drawing::titleBlockPatch(el.specTitleBlock(), key, text.toStdString());
    if (!tb) return;
    if (auto st = api_drawing::drawingsOf(s).updateSpecification(api::Json{{"titleBlock", *tb}}); !st) {
        feedback_->fail(st.error());
        refreshSpecification();
    }
}

}
