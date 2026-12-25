// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/widgets.h"
#include "app_features/feature_dims_api.h"
#include "app_view/camera.h"
#include "base_error/error.h"
#include "app_widgets/theme.h"
#include "api_sketch/sketch_types.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <QColor>
#include <QLineF>
#include <QPainter>
#include <QObject>
#include <QPointer>
#include <QPointF>
#include <QRectF>
#include <QString>

#include <optional>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::app {

class FeatureDimensionEdit : public QObject {
    Q_OBJECT
public:
    FeatureDimensionEdit(api::Session& session, QWidget& host, QObject* parent = nullptr);
    void open(const FeatureLengthDim& d, const QRectF& under);
    const std::string& feature() const { return feature_; }
    app_widgets::InPlaceValueEdit* edit() const { return edit_; }
    bool finish(bool apply) { return edit_->finish(apply); }
    bool isOpen() const { return edit_->isOpen(); }

signals:
    void hint(const QString& text);
    void commandFailed(const construe::Error& e, const QString& context);

private:
    void commit(const app_widgets::InPlaceValueEdit::Entry& entry);

    api::Session& session_;
    app_widgets::InPlaceValueEdit* edit_;
    std::string feature_, param_, undoGroup_;
    bool angle_ = false;
    QString shown_;
};

}
