// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QStringList>
#include <QWidget>

class QHBoxLayout;
class QListWidget;
class QPushButton;

namespace construe::app {

CONSTRUE_APP_WIDGETS_API QStringList withFolder(const QStringList& folders, const QString& dir);

struct PathListEditNames {
    QString list, add, remove;
};

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API PathListEdit {
public:
    using Names = app::PathListEditNames;
    virtual ~PathListEdit();
    virtual QWidget* widget() = 0;
    virtual QListWidget* list() const = 0;
    virtual QPushButton* addButton() const = 0;
    virtual QPushButton* removeButton() const = 0;
    virtual void setPaths(const QStringList& paths) = 0;
    virtual QStringList paths() const = 0;
    virtual void append(const QString& path) = 0;
    virtual void removeAt(int row) = 0;
    virtual int currentRow() const = 0;
    virtual void insertButton(QPushButton* b) = 0;
    virtual void setFolderDialog(const char* titleKey, bool nonNative) = 0;
    virtual void setAddEnabled(bool on) = 0;
    virtual void setRemoveAllowed(bool on) = 0;
    virtual QMetaObject::Connection onAddRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onRemoveRequested(QObject* receiver, std::function<void(int)> slot) = 0;
    virtual QMetaObject::Connection onPathsEdited(QObject* receiver, std::function<void(const QStringList&)> slot) = 0;
};
CONSTRUE_APP_WIDGETS_API PathListEdit* createPathListEdit(const PathListEdit::Names& names, const QString& addText, const QString& removeText, QWidget* parent = nullptr);

}
