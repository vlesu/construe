// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/pattern_box_api.h"
#include "app_widgets/expr_field.h"
#include "app_widgets/popup_box.h"
#include "base_json/json.h"
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <string>

namespace construe::app {

class PatternBox : public PopupBox, public app_widgets::PatternBox {
    Q_OBJECT
public:
    QFrame* widget() override { return this; }
    QMetaObject::Connection onChanged(QObject* receiver, std::function<void()> slot) override;
    QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) override;
    QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) override;
    QMetaObject::Connection onUnlinkRequested(QObject* receiver, std::function<void()> slot) override;
    QMetaObject::Connection onLinePickRequested(QObject* receiver, std::function<void(bool)> slot) override;
    using Values = PatternBoxValues;
    explicit PatternBox(QWidget* parent);
    void open(const QPoint& at, const Values& v, bool editing);
    Values values() const;
    Json params() const;
    std::string type() const { return values_.circular ? "circularPattern" : "linearPattern"; }
    void markError(const std::string& name);
    void setLine(const std::string& line);
    bool pickingLine() const;
    void setLine2(const std::string& line);
    bool pickingLine2() const;

signals:
    void changed();
    void accepted();
    void cancelled();
    void unlinkRequested();
    void linePickRequested(bool on);

protected:
    void acceptBox() override { emit accepted(); }
    void cancelBox() override { emit cancelled(); }

private:
    Values values_;
    ExprField *count1_, *count2_, *count_;
    ExprField *step1_, *angle1_, *step2_, *angle2_, *angle_;
    QPushButton *ok_, *cancel_, *unlink_, *line_, *line2_;
    void updateLineButton();
    QLabel* title_;
    QFormLayout* form_;
};

}
