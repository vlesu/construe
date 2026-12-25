// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_sketch/app_sketch_export.h"
#include "base_error/error.h"

#include <QMetaObject>
#include <QString>

#include <functional>

class QDialog;
class QObject;
class QWidget;

namespace construe::api {
class Session;
}

namespace construe::app_sketch {

class SketchEditor;

class CONSTRUE_APP_SKETCH_API VectorImportPanel {
public:
    virtual ~VectorImportPanel();
    virtual QDialog* dialog() = 0;
    virtual bool setFile(const QString& path) = 0;
    virtual QMetaObject::Connection onNotice(QObject* ctx, std::function<void(const QString& text)> f) = 0;
    virtual QMetaObject::Connection onFailed(QObject* ctx, std::function<void(const Error& e)> f) = 0;
};

CONSTRUE_APP_SKETCH_API VectorImportPanel* createVectorImportPanel(api::Session& session, SketchEditor& editor, bool testMode,
                                                                 QWidget* parent = nullptr);

}
