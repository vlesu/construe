// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_sections/api_sections_export.h"
#include "api_sections/sections_types.h"

#include "api/session_types.h"
#include "base_geom/math.h"
#include "io_mesh/body_mesh.h"
#include "kernel/tessellation.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::api {

class Session;

}

namespace construe::api_sections {

using namespace construe::api;

class CONSTRUE_API_SECTIONS_API Sections {
public:
    explicit Sections(Session& s);

    Result<std::string> addSection(const Json& def, const std::optional<std::string>& name = std::nullopt, const std::vector<Json>& aux = {});
    Status updateSection(const std::string& id, const Json& def, const std::vector<Json>& aux = {});
    Status deleteSection(const std::string& id);
    Status renameSection(const std::string& id, const std::string& name);
    Status setSectionHidden(const std::string& id, bool hidden);
    std::vector<SectionInfo> sections() const;
    Result<std::optional<Error>> sectionStatus(const Json& def, const StateRef& ref) const;
    Result<Plane> sectionPlane(const Json& def, const StateRef& ref) const;
    bool cutAwayBySections(const std::vector<Json>& defs, const Point3& p, const std::string& face) const;
    Result<exchange::BodyMesh> sectionTessellation(const std::string& bodyId, const StateRef& ref, const kernel::TessParams& params,
                                                   const std::vector<Json>& defs, double acceptChordTol = 0);

private:
    Session* s_;
};

CONSTRUE_API_SECTIONS_API Sections of(Session& s);
CONSTRUE_API_SECTIONS_API const Sections of(const Session& s);

struct SectionMesh {
    exchange::BodyMesh mesh;
    bool ready = true;
};
CONSTRUE_API_SECTIONS_API Result<SectionMesh> requestSectionTessellation(Session& s, const std::string& bodyId,
                                                                                            const StateRef& ref,
                                                                                            const kernel::TessParams& params,
                                                                                            const std::vector<Json>& defs,
                                                                                            double acceptChordTol = 0);
CONSTRUE_API_SECTIONS_API int pendingSectionMeshes(const Session& s);

}
