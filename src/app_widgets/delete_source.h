// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/delete_source_api.h"
#include <QObject>
#include <QString>
#include <QWidget>
#include <functional>

namespace construe::app {

class DeleteActions : public DeleteSource, public app_widgets::DeleteActions {
public:
    DeleteActions(std::function<bool()> can, std::function<void()> del, std::function<QString()> why = {})
        : can_(std::move(can)), del_(std::move(del)), why_(std::move(why)) {}
    bool canDelete() const override { return can_ && can_(); }
    void deleteSelection() override {
        if (del_) del_();
    }
    QString deleteRefusal() const override { return why_ ? why_() : QString(); }

private:
    std::function<bool()> can_;
    std::function<void()> del_;
    std::function<QString()> why_;
};

}
