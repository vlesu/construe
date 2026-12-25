// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/path_list_edit_api.h"
#include <QStringList>
#include <QWidget>

namespace construe::app {

class PathListEdit : public QWidget, public app_widgets::PathListEdit {
    Q_OBJECT
public:
    QWidget* widget() override { return this; }
    QMetaObject::Connection onAddRequested(QObject* receiver, std::function<void()> slot) override;
    QMetaObject::Connection onRemoveRequested(QObject* receiver, std::function<void(int)> slot) override;
    QMetaObject::Connection onPathsEdited(QObject* receiver, std::function<void(const QStringList&)> slot) override;
    using Names = PathListEditNames;
    PathListEdit(const Names& names, const QString& addText, const QString& removeText, QWidget* parent = nullptr);
    QListWidget* list() const { return list_; }
    QPushButton* addButton() const { return add_; }
    QPushButton* removeButton() const { return remove_; }
    void setPaths(const QStringList& paths);
    QStringList paths() const;
    void append(const QString& path);
    void removeAt(int row);
    int currentRow() const;
    void insertButton(QPushButton* b);
    void setFolderDialog(const char* titleKey, bool nonNative);
    void setAddEnabled(bool on);
    void setRemoveAllowed(bool on);

signals:
    void addRequested();
    void removeRequested(int row);
    void pathsEdited(const QStringList& paths);

private:
    void syncButtons();
    QListWidget* list_ = nullptr;
    QHBoxLayout* buttons_ = nullptr;
    QPushButton *add_ = nullptr, *remove_ = nullptr;
    const char* folderTitle_ = nullptr;
    bool nonNative_ = false, removeAllowed_ = true;
};

}
