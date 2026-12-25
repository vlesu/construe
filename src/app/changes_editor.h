// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "doc/types.h"
#include "base_json/json.h"

#include <QWidget>

#include <vector>

class QTableWidget;

namespace construe::app {

class ChangesEditor : public QWidget {
    Q_OBJECT
public:
    explicit ChangesEditor(const QString& prefix, QWidget* parent = nullptr);

    void setChanges(const std::vector<doc::DocumentChange>& changes);

    static Json record(const doc::DocumentChange& c);
    static Json value(const std::vector<doc::DocumentChange>& changes);

signals:
    void edited(const Json& changes);

private:
    std::vector<doc::DocumentChange> fromTable() const;
    QTableWidget* table_ = nullptr;
    std::vector<doc::DocumentChange> changes_;
};

}
