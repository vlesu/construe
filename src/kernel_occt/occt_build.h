// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "kernel/solid_spec.h"

#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Shell.hxx>

#include <optional>

namespace construe::kernel::occt {

Result<TopoDS_Shape> buildSolidFromFaces(const SolidSpec& spec, const Cancel* cancel);
Result<TopoDS_Shape> buildSolidFromSurface(const BSplineSurfaceSpec& spec, const Cancel* cancel);
Result<TopoDS_Shape> buildPrismFromSurface(const BSplineSurfaceSpec& spec, const Vec3& dir, const Cancel* cancel);
Result<TopoDS_Shape> buildSolidFromMesh(const MeshSpec& mesh, const Cancel* cancel);
Result<TopoDS_Shell> buildShellFromMesh(const MeshSpec& mesh, const Cancel* cancel);
std::optional<TopoDS_Face> buildSheetFace(const BSplineSurfaceSpec& spec);
Result<TopoDS_Shape> buildThickSurface(const BSplineSurfaceSpec& spec, double back, double front, const Cancel* cancel);
std::optional<Point3> sheetSelfIntersection(const BSplineSurfaceSpec& spec);
std::optional<TopoDS_Shape> healShape(const TopoDS_Shape& in, double maxTolerance, const Cancel* cancel = nullptr);

}
