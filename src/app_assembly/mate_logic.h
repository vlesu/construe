// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_assembly/mate_logic_api.h"
#include "api/core.h"
#include "api_assembly/assembly_types.h"
#include "regen_assembly/assembly_solve.h"

#include <QPointF>
#include <QString>
#include <QRectF>

#include <map>

#include <functional>
#include <string>
#include <vector>

namespace construe::api {
enum class MateTurnKind;
}

namespace construe::app {

class ScreenTurn {
public:
    void start(const QPointF& centre, const QPointF& press);
    double update(const QPointF& cur);
    double angle() const { return acc_; }

private:
    QPointF c_;
    double last_ = 0, acc_ = 0;
    bool valid_ = false;
};

}
