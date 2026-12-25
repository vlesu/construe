// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <QString>

#include <utility>
#include <vector>

namespace construe::app {

enum class SelectedKind {
    Face, Edge, Vertex, Plane, Axis, Origin, Region, Weld, SketchElement,
    Feature, Sketch, Instance, Mate, Section, Annotation, InstancePattern,
    Entity, Constraint, Dimension,
    View, SheetDimension, Mark, SheetText, Construction, SheetTable,
    Row
};
inline constexpr int SELECTED_KIND_COUNT = int(SelectedKind::Row) + 1;

int pluralForm(int n, const QString& language);
QString selectedPart(SelectedKind k, int n);
QString selectedStatusText(const std::vector<std::pair<SelectedKind, int>>& counts);
QString cursorCoordsText(double xMm, double yMm, double unitFactorMm);
bool viewAlongNormal(double cosAngle);

}
