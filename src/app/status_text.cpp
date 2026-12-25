// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/status_text.h"

#include "app_widgets/messages.h"
#include "app_widgets/theme.h"

#include <QStringList>

#include <cmath>
#include <map>
#include <numbers>

namespace construe::app {

namespace {
const char* kindKey(SelectedKind k) {
    switch (k) {
        case SelectedKind::Face: return "ui.status.sel.face";
        case SelectedKind::Edge: return "ui.status.sel.edge";
        case SelectedKind::Vertex: return "ui.status.sel.vertex";
        case SelectedKind::Plane: return "ui.status.sel.plane";
        case SelectedKind::Axis: return "ui.status.sel.axis";
        case SelectedKind::Origin: return "ui.status.sel.origin";
        case SelectedKind::Region: return "ui.status.sel.region";
        case SelectedKind::Weld: return "ui.status.sel.weld";
        case SelectedKind::SketchElement: return "ui.status.sel.sketchElement";
        case SelectedKind::Feature: return "ui.status.sel.feature";
        case SelectedKind::Sketch: return "ui.status.sel.sketch";
        case SelectedKind::Instance: return "ui.status.sel.instance";
        case SelectedKind::Mate: return "ui.status.sel.mate";
        case SelectedKind::Section: return "ui.status.sel.section";
        case SelectedKind::Annotation: return "ui.status.sel.annotation";
        case SelectedKind::InstancePattern: return "ui.status.sel.instancePattern";
        case SelectedKind::Entity: return "ui.status.sel.entity";
        case SelectedKind::Constraint: return "ui.status.sel.constraint";
        case SelectedKind::Dimension: return "ui.status.sel.dimension";
        case SelectedKind::View: return "ui.status.sel.view";
        case SelectedKind::SheetDimension: return "ui.status.sel.dimension";
        case SelectedKind::Mark: return "ui.status.sel.mark";
        case SelectedKind::SheetText: return "ui.status.sel.text";
        case SelectedKind::SheetTable: return "ui.status.sel.table";
        case SelectedKind::Construction: return "ui.status.sel.construction";
        case SelectedKind::Row: return "ui.status.sel.row";
    }
    return "ui.status.sel.entity";
}
}

int pluralForm(int n, const QString& language) {
    n = std::abs(n);
    if (language != "ru") return n == 1 ? 0 : 2;
    const int d = n % 10, h = n % 100;
    if (d == 1 && h != 11) return 0;
    if (d >= 2 && d <= 4 && (h < 12 || h > 14)) return 1;
    return 2;
}

QString selectedPart(SelectedKind k, int n) {
    const QStringList forms = text(kindKey(k)).split('|');
    const int i = std::min(int(forms.size()) - 1, pluralForm(n, language()));
    if (n == 1) return forms.value(0);
    return QString::number(n) + " " + forms.value(std::max(0, i));
}

QString selectedStatusText(const std::vector<std::pair<SelectedKind, int>>& counts) {
    std::map<int, int> byKind;
    for (const auto& [k, n] : counts)
        if (n > 0) byKind[int(k)] += n;
    QStringList parts;
    for (const auto& [k, n] : byKind) parts << selectedPart(SelectedKind(k), n);
    if (parts.isEmpty()) return {};
    return text("ui.status.selected", {{"items", parts.join(", ")}});
}

QString cursorCoordsText(double xMm, double yMm, double unitFactorMm) {
    const double f = unitFactorMm > 0 ? unitFactorMm : 1.0;
    return text("ui.status.coords", {{"x", formatNumber(xMm / f)}, {"y", formatNumber(yMm / f)}});
}

bool viewAlongNormal(double cosAngle) {
    return std::abs(cosAngle) >= std::cos(NORMAL_TO_REPEAT_TOL_DEG * std::numbers::pi / 180.0);
}

}
