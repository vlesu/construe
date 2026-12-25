// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_geom/math.h"
#include "kernel/history.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "regen/regen_export.h"

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace construe::naming {

struct NamedBody {
    std::string id;
    kernel::Shape shape;
    std::vector<std::string> bases;
};

struct FaceEntry {
    int body = 0;
    int face = 0;
    std::string base, full;
    std::set<std::string> nb;
    Point3 key = Point3::Zero();
    double measure = 0;
};

struct EdgeEntry {
    int body = 0;
    int logical = 0;
    std::vector<int> kernelEdges;
    int f1 = 0, f2 = 0;
    std::set<std::string> ends;
    std::string full;
    Point3 key = Point3::Zero();
    double measure = 0;
};

struct VertexEntry {
    int body = 0;
    int vertex = 0;
    std::vector<int> faces;
    std::string full;
    Point3 key = Point3::Zero();
    bool special = false;
};

enum class EntityKind { Face, Edge, Vertex };

struct EntityRef {
    EntityKind kind = EntityKind::Face;
    int index = 0;
    bool operator<(const EntityRef& o) const { return std::tie(kind, index) < std::tie(o.kind, o.index); }
    bool operator==(const EntityRef&) const = default;
};

struct NameTable {
    std::vector<FaceEntry> faces;
    std::vector<EdgeEntry> edges;
    std::vector<VertexEntry> vertices;
    std::map<std::string, EntityRef> byName;
    std::vector<Error> warnings;
    struct Sub {
        std::shared_ptr<const NameTable> table;
        int face0 = 0, edge0 = 0, vertex0 = 0;
    };
    std::map<std::string, Sub> subs;
};

CONSTRUE_REGEN_API void setFacePlace(Error& e, const NameTable& t, int body, int face);
CONSTRUE_REGEN_API void faceIndexToPlace(Error& e, const NameTable& t, int body = 0);

CONSTRUE_REGEN_API NameTable computeNames(const kernel::Kernel& k, const std::vector<NamedBody>& bodies);

enum class ResolveStatus { Exact, Remapped, Split, Ambiguous, Lost };

struct ResolveResult {
    ResolveStatus status = ResolveStatus::Lost;
    std::vector<EntityRef> entities;
    bool merged = false, ordinal = false;
    bool geometric = false;
    bool set = false;
    std::optional<Error> error;
};

struct PathName {
    std::string path, leaf;
};
CONSTRUE_REGEN_API PathName splitPath(const std::string& name);
CONSTRUE_REGEN_API bool hasPath(const std::string& name);

CONSTRUE_REGEN_API ResolveResult resolve(const std::string& name, EntityKind expected, const NameTable& table);

enum class RefFate { Resolved, Lost, Ambiguous };
CONSTRUE_REGEN_API RefFate refFate(const ResolveResult& rr, bool allowSplit);

CONSTRUE_REGEN_API std::vector<int> resolvedIndices(const std::string& name, EntityKind kind, const NameTable& table, bool allowSplit);

struct ParsedName {
    EntityKind kind = EntityKind::Face;
    std::string base;
    std::vector<std::string> disc;
    bool hasDisc = false;
    int ordinal = 0;
    std::vector<std::string> parts;
    std::string set;
};

CONSTRUE_REGEN_API Result<ParsedName> parse(const std::string& name);

enum class OpKind { Generate, Boolean, Combine, Fillet, Chamfer };

struct InputNames {
    std::vector<std::string> bases;
    std::vector<std::string> edgeNames;
    std::map<int, std::string> vertexNames;
    std::map<int, std::string> innerEdgeOf;
};

CONSTRUE_REGEN_API std::vector<std::string> assignBases(OpKind op, const std::string& featureId, const kernel::OpResult& result,
                                     const std::vector<InputNames>& inputs, std::vector<Error>* warnings = nullptr);

CONSTRUE_REGEN_API std::string upToBase(const std::string& featureId, bool end);

}
