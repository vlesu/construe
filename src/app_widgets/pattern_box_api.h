// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include "app_widgets/expr_field_api.h"
#include "app_widgets/popup_box.h"
#include "base_json/json.h"

#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

#include <string>

namespace construe::app {

struct PatternBoxValues {
    bool circular = false;
    QString count1 = "3", count2 = "1";
    QString step1, angle1 = "0", step2, angle2 = "90";
    std::string line;
    std::string line2;
    std::string center = "origin";
    QString count = "6";
    QString angle = "360";
};

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API PatternBox {
public:
    using Values = app::PatternBoxValues;
    virtual ~PatternBox();
    virtual QFrame* widget() = 0;
    virtual void open(const QPoint& at, const Values& v, bool editing) = 0;
    virtual Values values() const = 0;
    virtual Json params() const = 0;
    virtual std::string type() const = 0;
    virtual void markError(const std::string& name) = 0;
    virtual void setLine(const std::string& line) = 0;
    virtual bool pickingLine() const = 0;
    virtual void setLine2(const std::string& line) = 0;
    virtual bool pickingLine2() const = 0;
    virtual QMetaObject::Connection onChanged(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onUnlinkRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onLinePickRequested(QObject* receiver, std::function<void(bool)> slot) = 0;
};
CONSTRUE_APP_WIDGETS_API PatternBox* createPatternBox(QWidget* parent);

}
