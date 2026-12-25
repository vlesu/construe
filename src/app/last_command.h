// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <QString>

#include <string_view>

namespace construe::app {

bool repeatableCommand(std::string_view object);

class LastCommand {
public:
    void note(const QString& object);
    const QString& object() const { return object_; }
    bool has() const { return !object_.isEmpty(); }
    QString title() const;
    QString menuText() const;

private:
    QString object_;
};

}
