// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include "app_widgets/expr_field_api.h"
#include "app_widgets/tolerance_edit_api.h"

#include <QObject>
#include <QPointer>
#include <QRectF>
#include <QString>

#include <optional>
#include <string>

namespace construe::api {
class Session;
}

namespace construe::app {

struct InPlaceValueEditEntry {
    std::string value;
    QString text;
    double entered = 0;
    bool toleranceChanged = false;
    std::optional<Json> tolerance;
    std::optional<std::string> name;
};

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API InPlaceValueEdit {
public:
    using Entry = app::InPlaceValueEditEntry;
    virtual ~InPlaceValueEdit();
    virtual QObject* object() = 0;
    virtual bool finish(bool apply) = 0;
    virtual bool isOpen() const = 0;
    virtual ExprField* editor() const = 0;
    virtual ToleranceField* toleranceEditor() const = 0;
    virtual void allowName(bool on) = 0;
    virtual ExprField* openValue(const QString& objectName, const QString& text, bool angle, const QRectF& under) = 0;
    virtual ExprField* openValueAt(const QString& objectName, const QString& text, std::optional<expr::Dim> dim,
                                   const QPointF& at, bool selectAll) = 0;
    virtual ToleranceField* openTolerance(const QString& text, bool sizeAllowed, bool angular = false) = 0;
    virtual QMetaObject::Connection onHint(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onCommandFailed(QObject* receiver, std::function<void(const construe::Error&, const QString&)> slot) = 0;
};
struct InPlaceValueHooks {
    std::function<bool(const InPlaceValueEdit::Entry&)> accept;
    std::function<void(const InPlaceValueEdit::Entry&)> commit;
    std::function<void()> escaped;
};
CONSTRUE_APP_WIDGETS_API InPlaceValueEdit* createInPlaceValueEdit(api::Session& session, QWidget& host, InPlaceValueHooks hooks,
                                                                  QObject* parent = nullptr);

}
