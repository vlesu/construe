// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/assembly_state_types.h"
#include "api/geometry_types.h"
#include "api/session_types.h"
#include "io_mesh/body_mesh.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::api {

enum class MateTurnKind { None, Turn, OtherSide, InsideOutside };

struct DerivedRef {
    std::string ref;
    enum class Kind { Axis, Center, Apex } kind = Kind::Axis;
    Vec3 point = Vec3::Zero(), dir = Vec3::UnitZ();
};

struct MatePreview {
    std::map<std::string, Placement> placements;
    std::optional<Error> error, warning;
    std::map<std::string, int> freeDof;
    std::optional<int> removedDof;
};

struct Interference {
    std::string a, b;
    double volume = 0;
};

struct Clearance {
    std::string a, b;
    double distance = 0;
    Point3 pa = Point3::Zero(), pb = Point3::Zero();
};

struct FrameAnchorPoint {
    std::string key;
    std::string label;
    Point2 point = Point2::Zero();
};

struct FrameProfilePreview {
    std::vector<std::vector<Point2>> loops;
    std::vector<FrameAnchorPoint> anchors;
};

struct ContextInfo {
    std::string assembly, instance;
    bool frozen = false;
    std::vector<std::string> used, features;
};

struct AssemblyMass {
    MassInfo props;
    int missingMaterial = 0;
    int welds = 0;
    double weldVolume = 0;
    std::optional<double> weldMass;
};

struct MoldAssembly {
    std::string assembly, movingInstance, ejectorInstance;
    std::map<std::string, std::vector<std::string>> roles;
    std::vector<std::string> features, warnings;
    double open = 0, eject = 0;
};

struct MoldViolation {
    std::string position, kind;
    std::vector<std::string> parts;
    Point3 at = Point3::Zero();
    double value = 0, required = 0;
};

struct MoldCheck {
    double open = 0, eject = 0;
    std::vector<MoldViolation> violations;
};

struct DriveShaft {
    std::string shaft, package, size;
    std::string role = "driven", side = "outer";
    std::map<std::string, std::string> variables;
    std::string wheel;
};

struct InstanceSectionMesh {
    exchange::BodyMesh mesh;
    bool ready = true;
};

}
