// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/command_registry.h"
#include "app_widgets/messages.h"
#include <QString>

#include <vector>

namespace construe::app {

struct ConstraintCommand {
    QString type;
    QString label;
    QString key;
    QString menuText() const { return key.isEmpty() ? label : label + " (" + key + ")"; }
};

inline std::vector<ConstraintCommand> sketchConstraintCommands(bool withAssigned = true) {
    std::vector<ConstraintCommand> c = {
        {"coincident", txt("ui.constraint.coincidentOnObject"), "I"}, {"horizontal", txt("ui.constraint.horizontal"), "H"},
        {"vertical", txt("ui.constraint.vertical"), "V"},               {"parallel", txt("ui.constraint.parallel"), "Shift+L"},
        {"perpendicular", txt("ui.constraint.perpendicular"), "Shift+T"}, {"tangent", txt("ui.constraint.tangent"), "N"},
        {"equal", txt("ui.common.equal"), "E"},                    {"concentric", txt("ui.constraint.concentric"), "O"},
        {"midpoint", txt("ui.common.midpoint"), "Shift+M"},            {"symmetric", txt("ui.common.symmetric"), "Y"},
        {"fix", txt("ui.constraint.fix"), "X"},                {"collinear", txt("ui.constraint.collinear"), ""},
        {"coradial", txt("ui.constraint.coradial"), ""},
        {"intersection", txt("ui.constraint.pointAtIntersection"), ""}, {"pathLength", txt("ui.constraint.pathLengthSumOfLengths"), ""},
        {"curvature", txt("ui.common.equalCurvature"), ""},
    };
    if (withAssigned)
        for (ConstraintCommand& x : c) x.key = commandEffectiveKeyOf(("actionConstraint_" + x.type).toStdString(), x.key);
    return c;
}

}
