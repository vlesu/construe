// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <QObject>
#include <QString>

namespace construe::app {

class DocumentHub : public QObject {
    Q_OBJECT
public:
    static DocumentHub& instance() {
        static DocumentHub h;
        return h;
    }

signals:
    void saved(const QString& path);
};

}
