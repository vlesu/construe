// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/session_types.h"
#include "gear/involute.h"
#include "io_mesh/atomic_file.h"
#include "io_mesh/body_mesh.h"
#include "io_mesh/mesh_files.h"
#include "kernel/queries.h"
#include "kernel/tessellation.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "base_geom/approx.h"
#include "base_json/json.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "kernel/kernel_fwd.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {

struct BodyInfo {
    std::string bodyId;
    BBox3 bbox;
    double volume = 0, area = 0;
    int faces = 0, edges = 0, vertices = 0;
};

struct TopologyInfo {
    naming::EntityKind kind = naming::EntityKind::Face;
    std::string bodyId;
    std::optional<kernel::SurfaceInfo> surface;
    std::optional<kernel::CurveInfo> curve;
    std::optional<Point3> position;
};

inline constexpr double EDGE_BLEND_MIN_SIN = 1e-6;

inline constexpr double EDGE_BLEND_PROBE_REL = 1e-3;

inline constexpr double EDGE_BLEND_PROBE_MIN = 1e-4;

inline constexpr double MEASURE_PARALLEL_TOL = 1e-9;

inline constexpr double MEASURE_COPLANAR_TOL = 1e-6;

struct MeasureItem {
    std::string kind;
    double value = 0;
    std::optional<Point3> point;
    std::string of;
    std::optional<std::array<Point3, 2>> span;
};

inline constexpr size_t SEL_MAX_PICKS = 3;

inline constexpr double SEL_ON_TOL = 1e-4;

struct SelectionPreview {
    std::optional<Plane> plane;
    std::optional<std::pair<Point3, Vec3>> axis;
    std::optional<std::pair<Point3, Vec3>> dir;
    std::optional<Point3> point;
};

struct SelectionCandidate {
    std::string rule;
    int variant = 1;
    std::string labelKey;
    Json labelParams = Json::object();
    bool direct = false;
    bool confirm = false;
    Json value;
    std::vector<Json> aux;
    SelectionPreview preview;
};

struct SelectionResult {
    std::string status = "empty";
    std::vector<std::string> need;
    bool extensible = false;
    std::vector<SelectionCandidate> candidates;
};

struct SelectionFilter {
    bool directOnly = false;
    bool asFeature = false;
    std::optional<Plane> inPlane;
    std::vector<std::string> valueKeys;
};

struct ReferenceGeometry {
    std::map<std::string, Plane> planes;
    std::map<std::string, regen::RefAxis> axes;
    std::map<std::string, Plane> csys;
    struct CurveView {
        std::vector<Point3> points;
        bool closed = false;
    };
    std::map<std::string, CurveView> curves;
    std::map<std::string, exchange::BodyMesh> surfaces;
    std::map<std::string, std::array<bool, 2>> surfacesClosed;
    std::set<std::string> surfacesSolid;
    std::map<std::string, Point3> points;
};

struct PointTableFile {
    std::vector<Point3> points;
    std::vector<double> params;
    std::vector<std::vector<Point3>> rows;
    int columns = 0;
};

struct TangentChain {
    std::string bodyId;
    std::vector<std::string> edges;
};

struct EdgeBlendFrame {
    Point3 point = Point3::Zero();
    Vec3 toCenter = Vec3::UnitZ();
    bool convex = true;
};

struct MassInfo {
    double volume = 0, area = 0;
    Point3 centroid = Point3::Zero();
    std::array<double, 3> principalMoments{0, 0, 0};
    std::array<Vec3, 3> principalAxes{Vec3::UnitX(), Vec3::UnitY(), Vec3::UnitZ()};
    std::optional<double> density, mass;
};

}
