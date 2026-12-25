// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_service/key_bindings_editor.h"

#include "app_widgets/command_registry.h"
#include "app_widgets/keys.h"
#include "app_widgets/messages.h"

#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QStandardItemModel>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace construe::app {

namespace {

constexpr const char* KEY_FILE_SUFFIX = ".construe-keys.json";
constexpr int KEY_TABLE_MIN_H = 220;

QString keyText(const QStringList& keys) {
    if (keys.isEmpty()) return QString::fromUtf8("—");
    return keyLabel(keys.join(", "), macKeyLabels());
}

const char* contextKey(KeyContext c) {
    switch (c) {
        case KeyContext::Part: return "ui.keys.contextPart";
        case KeyContext::Sketch: return "ui.keys.contextSketch";
        default: return "ui.keys.contextAll";
    }
}

}

PhysicalKeyEdit::PhysicalKeyEdit(QWidget* parent) : QKeySequenceEdit(parent) {}

void PhysicalKeyEdit::keyPressEvent(QKeyEvent* e) {
    const int pk = physicalKey(e);
    if (pk == e->key()) {
        QKeySequenceEdit::keyPressEvent(e);
        return;
    }
    QKeyEvent latin(e->type(), pk, e->modifiers(), e->nativeScanCode(), e->nativeVirtualKey(), e->nativeModifiers(),
                    QString(QChar(pk)).toLower(), e->isAutoRepeat(), ushort(e->count()));
    QKeySequenceEdit::keyPressEvent(&latin);
    e->setAccepted(latin.isAccepted());
}

void PhysicalKeyEdit::keyReleaseEvent(QKeyEvent* e) {
    const int pk = physicalKey(e);
    if (pk == e->key()) {
        QKeySequenceEdit::keyReleaseEvent(e);
        return;
    }
    QKeyEvent latin(e->type(), pk, e->modifiers(), e->nativeScanCode(), e->nativeVirtualKey(), e->nativeModifiers(),
                    QString(QChar(pk)).toLower(), e->isAutoRepeat(), ushort(e->count()));
    QKeySequenceEdit::keyReleaseEvent(&latin);
    e->setAccepted(latin.isAccepted());
}

KeyMap keyMapOf(const app_widgets::AppSettings& s) {
    std::map<QString, QString> filters;
    for (const KeyRow& r : keyRows())
        if (r.filter) filters[r.filterSetting] = s.value(r.filterSetting).toString();
    return KeyMap::fromSettings(s.value("keys/commands").toString(), filters);
}

void storeKeyMap(app_widgets::AppSettings& s, const KeyMap& m) {
    if (s.value("keys/commands").toString() != m.settingText()) s.set("keys/commands", m.settingText());
    for (const auto& [setting, key] : m.filterKeys())
        if (s.value(setting).toString() != key) s.set(setting, key);
}

KeyBindingsEditor::KeyBindingsEditor(app_widgets::AppSettings& settings, bool testMode, QWidget* parent)
    : QWidget(parent), settings_(settings), testMode_(testMode) {
    setObjectName("keyCommands");
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    auto* top = new QHBoxLayout;
    top->addWidget(new QLabel(txt("ui.keys.profile")));
    profile_ = new QComboBox;
    profile_->setObjectName("setKeyProfile");
    profile_->addItem(txt("ui.keys.profileDefault"), "default");
    profile_->addItem(txt("ui.keys.profileIndustry"), "industry");
    profile_->addItem(txt("ui.keys.profileCustom"), "custom");
    top->addWidget(profile_);
    top->addStretch(1);
    v->addLayout(top);
    auto* hint = new QLabel(txt("ui.keys.hint"));
    hint->setObjectName("keysHint");
    hint->setWordWrap(true);
    v->addWidget(hint);
    search_ = new QLineEdit;
    search_->setObjectName("keySearch");
    search_->setPlaceholderText(txt("ui.keys.search"));
    search_->setClearButtonEnabled(true);
    v->addWidget(search_);
    table_ = new QTableWidget(0, 3);
    table_->setObjectName("keyTable");
    table_->setHorizontalHeaderLabels({txt("ui.keys.colCommand"), txt("ui.keys.colKey"), txt("ui.keys.colContext")});
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->verticalHeader()->hide();
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table_->setMinimumHeight(KEY_TABLE_MIN_H);
    v->addWidget(table_);
    auto* editRow = new QHBoxLayout;
    editRow->addWidget(new QLabel(txt("ui.keys.colKey")));
    edit_ = new PhysicalKeyEdit;
    edit_->setObjectName("keyEdit");
    edit_->setClearButtonEnabled(true);
    edit_->setMaximumSequenceLength(1);
    editRow->addWidget(edit_, 1);
    resetOne_ = new QPushButton(txt("ui.keys.resetOne"));
    resetOne_->setObjectName("keyResetOne");
    editRow->addWidget(resetOne_);
    v->addLayout(editRow);
    conflict_ = new QWidget;
    conflict_->setObjectName("keyConflict");
    auto* cl = new QHBoxLayout(conflict_);
    cl->setContentsMargins(0, 0, 0, 0);
    conflictText_ = new QLabel;
    conflictText_->setObjectName("keyConflictText");
    conflictText_->setWordWrap(true);
    cl->addWidget(conflictText_, 1);
    auto* take = new QPushButton(txt("ui.keys.take"));
    take->setObjectName("keyConflictTake");
    auto* cancel = new QPushButton(txt("ui.common.cancel"));
    cancel->setObjectName("keyConflictCancel");
    cl->addWidget(take);
    cl->addWidget(cancel);
    conflict_->hide();
    v->addWidget(conflict_);
    auto* bottom = new QHBoxLayout;
    auto* resetAll = new QPushButton(txt("ui.keys.resetAll"));
    resetAll->setObjectName("keyResetAll");
    auto* exp = new QPushButton(txt("ui.keys.export"));
    exp->setObjectName("keyExport");
    auto* imp = new QPushButton(txt("ui.keys.import"));
    imp->setObjectName("keyImport");
    bottom->addWidget(resetAll);
    bottom->addStretch(1);
    bottom->addWidget(exp);
    bottom->addWidget(imp);
    v->addLayout(bottom);
    message_ = new QLabel;
    message_->setObjectName("keyMessage");
    message_->setWordWrap(true);
    v->addWidget(message_);

    connect(profile_, &QComboBox::currentIndexChanged, this, [this] {
        if (syncing_) return;
        const QString p = profile_->currentData().toString();
        if (p == "custom") return;
        KeyMap m = keyMapOf(settings_);
        m.applyProfile(p == "industry" ? KeyMap::Profile::Industry : KeyMap::Profile::Default);
        hideConflict();
        storeKeyMap(settings_, m);
    });
    connect(search_, &QLineEdit::textChanged, this, [this] { applyFilter(); });
    connect(table_, &QTableWidget::itemSelectionChanged, this, [this] {
        hideConflict();
        showCurrent();
    });
    connect(edit_, &QKeySequenceEdit::editingFinished, this, [this] {
        if (syncing_ || currentRow().isEmpty()) return;
        requestAssign(currentRow(), edit_->keySequence().toString(QKeySequence::PortableText));
    });
    connect(edit_, &QKeySequenceEdit::keySequenceChanged, this, [this](const QKeySequence& k) {
        if (syncing_ || !k.isEmpty() || currentRow().isEmpty()) return;
        QTimer::singleShot(0, this, [this, row = currentRow()] {
            if (!syncing_ && edit_->keySequence().isEmpty() && currentRow() == row && !keyMapOf(settings_).keys(row).isEmpty())
                requestAssign(row, QString());
        });
    });
    connect(resetOne_, &QPushButton::clicked, this, [this] {
        const QString id = currentRow();
        const KeyRow* r = keyRow(id);
        if (!r || r->fixed) return;
        KeyMap m = keyMapOf(settings_);
        QStringList took;
        for (const QString& d : r->defaults)
            for (const QString& other : m.conflicts(id, d))
                if (const KeyRow* o = keyRow(other))
                    took << text("ui.keys.resetTook", {{"key", keyText({d})}, {"command", keyRowTitle(*o)}});
        m.reset(id);
        hideConflict();
        storeKeyMap(settings_, m);
        say(took.join("\n"));
    });
    connect(resetAll, &QPushButton::clicked, this, [this] {
        KeyMap m = keyMapOf(settings_);
        m.resetAll();
        hideConflict();
        storeKeyMap(settings_, m);
        say({});
    });
    connect(take, &QPushButton::clicked, this, [this] {
        KeyMap m = keyMapOf(settings_);
        const QString row = pendingRow_, key = pendingKey_;
        hideConflict();
        if (m.assign(row, key)) storeKeyMap(settings_, m);
        sync();
    });
    connect(cancel, &QPushButton::clicked, this, [this] {
        hideConflict();
        sync();
        emit reverted();
    });
    connect(exp, &QPushButton::clicked, this, [this] { exportKeys(); });
    connect(imp, &QPushButton::clicked, this, [this] { importKeys(); });
    rebuild();
    sync();
}

void KeyBindingsEditor::rebuild() {
    builtLanguage_ = language();
    table_->setRowCount(0);
    for (const KeyRow& r : keyRows()) {
        if (r.filter) continue;
        const int i = table_->rowCount();
        table_->insertRow(i);
        auto* name = new QTableWidgetItem(keyRowTitle(r));
        name->setData(Qt::UserRole, r.id);
        table_->setItem(i, 0, name);
        table_->setItem(i, 1, new QTableWidgetItem);
        table_->setItem(i, 2, new QTableWidgetItem(txt(contextKey(r.context))));
        if (r.fixed)
            for (int col = 0; col < 3; ++col) {
                table_->item(i, col)->setForeground(palette().brush(QPalette::Disabled, QPalette::Text));
                table_->item(i, col)->setToolTip(txt("ui.keys.fixedTip"));
            }
    }
}

void KeyBindingsEditor::sync() {
    if (builtLanguage_ != language()) {
        const QString cur = currentRow();
        rebuild();
        applyFilter();
        if (!cur.isEmpty()) selectRow(cur);
    }
    syncing_ = true;
    const KeyMap m = keyMapOf(settings_);
    for (int i = 0; i < table_->rowCount(); ++i) {
        const QString id = table_->item(i, 0)->data(Qt::UserRole).toString();
        QTableWidgetItem* k = table_->item(i, 1);
        k->setText(keyText(m.keys(id)));
        QFont f = k->font();
        f.setBold(m.assigned(id));
        k->setFont(f);
        table_->item(i, 0)->setFont(f);
    }
    const KeyMap::Profile p = m.profile();
    const QString pd = p == KeyMap::Profile::Default ? "default" : p == KeyMap::Profile::Industry ? "industry" : "custom";
    if (auto* model = qobject_cast<QStandardItemModel*>(profile_->model()))
        if (QStandardItem* it = model->item(profile_->findData("custom"))) it->setEnabled(false);
    profile_->setCurrentIndex(profile_->findData(pd));
    showCurrent();
    syncing_ = false;
    applyFilter();
}

void KeyBindingsEditor::applyFilter() {
    const QString q = search_->text().trimmed().toLower();
    for (int i = 0; i < table_->rowCount(); ++i) {
        bool show = q.isEmpty();
        if (!show) {
            const KeyRow* r = keyRow(table_->item(i, 0)->data(Qt::UserRole).toString());
            if (r)
                for (const QString& lang : interfaceLanguages()) show = show || keyRowTitle(*r, lang).toLower().contains(q);
            show = show || table_->item(i, 1)->text().toLower().contains(q);
        }
        table_->setRowHidden(i, !show);
    }
}

QString KeyBindingsEditor::currentRow() const {
    const auto sel = table_->selectedItems();
    return sel.isEmpty() ? QString() : table_->item(sel.first()->row(), 0)->data(Qt::UserRole).toString();
}

void KeyBindingsEditor::selectRow(const QString& rowId) {
    for (int i = 0; i < table_->rowCount(); ++i)
        if (table_->item(i, 0)->data(Qt::UserRole).toString() == rowId) {
            table_->setRowHidden(i, false);
            table_->selectRow(i);
            table_->scrollToItem(table_->item(i, 0));
            return;
        }
}

void KeyBindingsEditor::showCurrent() {
    const bool was = syncing_;
    syncing_ = true;
    const KeyRow* r = keyRow(currentRow());
    const KeyMap m = keyMapOf(settings_);
    const QStringList keys = r ? m.keys(r->id) : QStringList();
    edit_->setKeySequence(keys.isEmpty() ? QKeySequence() : QKeySequence::fromString(keys.first(), QKeySequence::PortableText));
    edit_->setEnabled(r && !r->fixed);
    resetOne_->setEnabled(r && !r->fixed && m.assigned(r->id));
    edit_->setToolTip(r && r->fixed ? txt("ui.keys.fixedTip") : QString());
    syncing_ = was;
}

bool KeyBindingsEditor::requestAssign(const QString& rowId, const QString& key) {
    const KeyRow* r = keyRow(rowId);
    if (!r) return false;
    if (r->fixed) {
        say(txt("ui.keys.fixedTip"));
        return false;
    }
    KeyMap m = keyMapOf(settings_);
    QString k;
    if (!key.isEmpty()) {
        k = normalizedKey(key);
        if (k.isEmpty() || keyForbidden(k)) {
            say(text("ui.keys.forbidden", {{"key", keyLabel(key, macKeyLabels())}}));
            sync();
            emit reverted();
            return false;
        }
        const QStringList holders = m.conflicts(rowId, k);
        if (!holders.isEmpty()) {
            showConflict(rowId, k, holders);
            return false;
        }
    }
    hideConflict();
    if (!m.assign(rowId, k)) return false;
    storeKeyMap(settings_, m);
    say({});
    return true;
}

void KeyBindingsEditor::showConflict(const QString& rowId, const QString& key, const QStringList& holders) {
    pendingRow_ = rowId;
    pendingKey_ = key;
    QStringList names;
    for (const QString& h : holders)
        if (const KeyRow* o = keyRow(h)) names << keyRowTitle(*o);
    conflictText_->setText(text("ui.keys.conflict", {{"key", keyText({key})}, {"command", names.join(QString::fromUtf8("», «"))}}));
    conflict_->show();
}

void KeyBindingsEditor::hideConflict() {
    pendingRow_.clear();
    pendingKey_.clear();
    conflict_->hide();
}

void KeyBindingsEditor::say(const QString& t) { message_->setText(t); }

void KeyBindingsEditor::resetView() {
    hideConflict();
    search_->clear();
    table_->clearSelection();
    say({});
    sync();
}

void KeyBindingsEditor::exportKeys() {
    QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
    QString path = QFileDialog::getSaveFileName(this, txt("ui.keys.export"), QString("keys") + KEY_FILE_SUFFIX, txt("ui.keys.fileFilter"), nullptr, opt);
    if (path.isEmpty()) return;
    if (!path.endsWith(KEY_FILE_SUFFIX)) path += KEY_FILE_SUFFIX;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(keyMapOf(settings_).toFile()) < 0 || !f.commit()) {
        say(text("error.IO_WRITE", {{"file", QFileInfo(path).fileName()}, {"detail", f.errorString()}}));
        return;
    }
    say(text("ui.keys.exported", {{"file", QFileInfo(path).fileName()}}));
}

void KeyBindingsEditor::importKeys() {
    QFileDialog::Options opt = testMode_ ? QFileDialog::DontUseNativeDialog : QFileDialog::Options();
    const QString path = QFileDialog::getOpenFileName(this, txt("ui.keys.import"), {}, txt("ui.keys.fileFilter"), nullptr, opt);
    if (path.isEmpty()) return;
    QFile f(path);
    const QByteArray data = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    const QString file = QFileInfo(path).fileName();
    int skipped = 0;
    const auto m = KeyMap::fromFile(data, nullptr, &skipped);
    if (!m) {
        say(text("ui.keys.importFailed", {{"file", file}}));
        return;
    }
    hideConflict();
    storeKeyMap(settings_, *m);
    QStringList lines{text("ui.keys.imported", {{"file", file}})};
    if (skipped > 0) lines << text("ui.keys.importSkipped", {{"count", QString::number(skipped)}});
    say(lines.join("\n"));
}

}
