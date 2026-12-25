// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

namespace construe::app {

enum class SketchTool { Select, Point, Line, Rectangle, Circle, Dimension, Constraint, Arc3, ArcCenter, TangentArc, CenterRectangle,
                        Trim, Project, Polygon, Circle3, Mirror, Offset, SketchFillet, SketchChamfer, Text, Construction,
                        PatternLinear, PatternCircular, Ellipse, Star, SplineControl, SplineThrough, Extend, Split, Corner,
                        EllipseArc, Slot, Move, Rotate, Copy, Scale };

enum class SketchSlotMode { Centers, Center, Arc };

}
