// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/api_export.h"
#include "doc/types.h"
#include "io_mesh/exchange_report.h"
#include "io_mesh/mesh_files.h"
#include "regen/assembly_model.h"
#include "regen/part_model.h"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::api {

CONSTRUE_API_API std::optional<std::string> partColor(const doc::Element& el);

struct ResolvedFaceColor {
    int body = 0, face = 0;
    std::string name;
    std::string color;
};
CONSTRUE_API_API std::vector<ResolvedFaceColor> resolvedFaceColors(const doc::Element& el, const regen::PartState& st);

CONSTRUE_API_API std::string instanceBaseName(const std::string& instanceName);

class CONSTRUE_API_API VariantKeys {
public:
    std::string of(const std::string& partKey, uint64_t stateKey);

private:
    std::map<std::string, std::vector<uint64_t>> seen_;
};

CONSTRUE_API_API regen::Motion3 assembledWorld(const regen::AssemblyState& a, const regen::InstanceEntry& e);
CONSTRUE_API_API regen::Motion3 outputWorld(const regen::AssemblyState& a, const regen::InstanceEntry& e, bool asShown);

CONSTRUE_API_API std::string exclusionReason(const regen::AssemblyState& a, const regen::InstanceEntry& e);

struct OutputLeaf {
    const regen::InstanceEntry* entry = nullptr;
    const doc::Document* partDocument = nullptr;
    const doc::Element* part = nullptr;
    std::string chain;
    std::string baseName;
    std::string partKey;
    std::string variantKey;
    regen::Motion3 world;
    std::optional<std::string> color;
};

CONSTRUE_API_API std::optional<std::string> instanceColor(const doc::Document& d, const regen::AssemblyState& a, const regen::LinkMap* links,
                                         const regen::InstanceEntry& e);

struct OutputFilter {
    std::set<std::string> top;
    bool instances = true;
    bool fasteners = true, frames = true;
};

CONSTRUE_API_API bool selectedForOutput(const regen::AssemblyState& a, const regen::InstanceEntry& e, const OutputFilter& f);

CONSTRUE_API_API void flattenAssembly(const doc::Document& d, const regen::AssemblyState& a, const regen::LinkMap* links,
                     const std::function<void(const OutputLeaf&)>& fn, exchange::Report* skipped = nullptr,
                     const OutputFilter& filter = {});
CONSTRUE_API_API void flattenAssemblyPlaced(const doc::Document& d, const regen::AssemblyState& a, const regen::LinkMap* links,
                                            const std::function<void(const OutputLeaf&)>& fn, exchange::Report* skipped,
                                            const OutputFilter& filter, bool asShown);
inline void flattenAssembly(const doc::Document& d, const regen::AssemblyState& a, const regen::LinkMap* links,
                            const std::function<void(const OutputLeaf&)>& fn, exchange::Report* skipped, const std::set<std::string>& top) {
    OutputFilter f;
    f.top = top;
    flattenAssembly(d, a, links, fn, skipped, f);
}

CONSTRUE_API_API void reportFeatureErrors(const doc::Element& el, const regen::PartResult& r, exchange::Report& out);

CONSTRUE_API_API std::string sanitizeFileName(const std::string& s);

class CONSTRUE_API_API UniqueFileNames {
public:
    std::string take(const std::string& stem);

private:
    std::set<std::string> taken_;
};

CONSTRUE_API_API Result<kernel::Motion> toCsysMotion(const regen::PartState& st, const std::string& csys);
CONSTRUE_API_API void moveMesh(exchange::ExportMesh& m, const kernel::Motion& motion);

}
