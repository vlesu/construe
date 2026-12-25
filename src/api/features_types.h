// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/api_export.h"
#include "api/session_types.h"
#include "base_json/json.h"
#include "doc/types.h"
#include "io_mesh/atomic_file.h"
#include "io_mesh/body_mesh.h"
#include "io_mesh/mesh_files.h"
#include "kernel/tessellation.h"
#include "regen/public_constants.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "base_geom/approx.h"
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

inline constexpr int SIDE_PROBE_MAX = 64;

inline constexpr double SIDE_PROBE_CHORD = 0.5;

inline constexpr double SIDE_PROBE_EPS = 1e-4;

inline constexpr size_t THREAD_NEAREST = 2;

inline constexpr double ERROR_PLACE_DEFLECTION = 0.05;

inline constexpr int ERROR_PLACE_ARC_STEPS = 64;

struct ErrorPlace {
    StateRef input = StateRef::final();
    std::string sketch;
    std::optional<StateRef> tool;
    std::string toolFeature;
    Json definition;
};

struct LostReference {
    std::string owner = "feature";
    std::string feature, ref;
    std::vector<std::string> paths;
    std::string kind;
    std::optional<exchange::BodyMesh> ghost;
};

struct RemappedReference {
    std::string feature, ref, to;
    std::vector<std::string> paths;
    std::string how;
};

struct Rebind {
    std::string path, ref;
};

struct ThreadFitOption {
    std::string designation;
    std::string system;
    bool nominal = false;
    double tapDrill = 0;
};

struct ThreadFitNearest {
    std::string designation;
    double d = 0, pitch = 0;
    double tapMin = 0, tapMax = 0, nomMin = 0, nomMax = 0;
};

struct ThreadFit {
    double diameter = 0;
    bool internal = false;
    bool taper = false;
    double diameterMin = 0;
    std::vector<ThreadFitOption> options;
    int suggested = -1;
    std::vector<ThreadFitNearest> nearest;
};

struct AddedFeature {
    std::string id;
    std::map<std::string, std::string> ids;
};

struct FeatureStatusInfo {
    bool evaluated = false;
    regen::FeatureStatus status = regen::FeatureStatus::Ok;
    std::vector<regen::Message> messages;
};

struct PreviewResult {
    uint64_t revision = 0;
    regen::FeatureStatus status = regen::FeatureStatus::Ok;
    std::vector<regen::Message> messages;
    bool hasTool = false;
};

struct Sketch3dPreview {
    sketch::SketchStatus status = sketch::SketchStatus::Error;
    int dof = 0;
    std::map<std::string, Point3> points;
};

enum class SideMaterial { None, Partial, Full };

CONSTRUE_API_API std::vector<std::string> lostReferenceIds(const regen::FeatureResult& fr);

}
