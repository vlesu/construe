// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_json/json.h"
#include "doc/types.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "regen/assembly_model.h"
#include "regen/part_model.h"
#include "regen/regen_export.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::regen {

struct SectionFrame {
    double L = 100;
    BBox3 all;
};
CONSTRUE_REGEN_API SectionFrame sectionFrame(const kernel::Kernel& k, const PartState& st);
CONSTRUE_REGEN_API SectionFrame sectionFrame(const kernel::Kernel& k, const AssemblyState& st);

struct CONSTRUE_REGEN_API SectionModel {
    const PartState* part = nullptr;
    const AssemblyState* assembly = nullptr;
    const PartState* virtualState = nullptr;
    static SectionModel ofPart(const PartState& st);
    static SectionModel ofAssembly(const AssemblyState& a, const PartState* v);
};
CONSTRUE_REGEN_API SectionFrame sectionFrame(const kernel::Kernel& k, const SectionModel& m);

CONSTRUE_REGEN_API Result<Plane> sectionPlaneFromRef(const kernel::Kernel& k, const SectionModel& m, const doc::Document& d, const doc::Section& s);

CONSTRUE_REGEN_API Result<kernel::Shape> sectionRegion(const kernel::Kernel& k, const SectionModel& m, const doc::Document& d, const doc::Section& s,
                                    const SectionFrame& fr);

CONSTRUE_REGEN_API Result<bool> sectionCutsPoint(const kernel::Kernel& k, const SectionModel& m, const doc::Document& d, const doc::Section& s,
                              const SectionFrame& fr, const Point3& p, double eps);

CONSTRUE_REGEN_API bool sectionCuts(const doc::Section& s, const std::string& top);
CONSTRUE_REGEN_API bool sectionCutsEntry(const doc::Section& s, const std::string& path, const AssemblyState* a);
CONSTRUE_REGEN_API std::vector<doc::Section> activeSections(const std::vector<doc::Section>& all, const std::string& top);
CONSTRUE_REGEN_API std::vector<doc::Section> activeSectionsForEntry(const std::vector<doc::Section>& all, const std::string& path,
                                                                    const AssemblyState* a);

CONSTRUE_REGEN_API std::optional<kernel::Shape> commonCutAway(const kernel::Kernel& k, const std::vector<kernel::Shape>& regions);

struct TracedCut {
    kernel::Shape shape;
    std::vector<int> origin;
    std::vector<int> failed;
};
CONSTRUE_REGEN_API TracedCut traceCutFaces(const kernel::Kernel& k, const kernel::Shape& body, const std::vector<kernel::Shape>& regions);

CONSTRUE_REGEN_API void appendCutFaces(const kernel::Kernel& k, const kernel::Shape& body, const std::vector<bool>& cut, int bodyIndex,
                    std::vector<DrawingCutFace>& out);

}
