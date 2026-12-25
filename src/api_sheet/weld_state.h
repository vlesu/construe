// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_sheet/host.h"
#include "base_json/json.h"
#include "drawing_annotate/welding.h"
#include "io_mesh/body_mesh.h"
#include "kernel/shape.h"

#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace construe::api::sheet_detail {

struct WeldGeom {
    std::string faces;
    drawing::WeldPath path;
    drawing::WeldBody body;
    mutable std::mutex mu;
    mutable std::map<double, exchange::BodyMesh> meshes;
};

struct ShownWeld {
    Json weld;
    std::shared_ptr<const doc::Document> doc;
    std::string path;
};

regen::StatePtr withFrameMembers(const kernel::Kernel& k, const regen::StatePtr& v, const regen::AssemblyState& a);
drawing::WeldBody weldBody(const kernel::Kernel& k, const regen::PartState& s, const drawing::WeldPath& path, const Json& type,
                           const Json& weld, const drawing::WeldValues& values);
std::vector<ShownWeld> collectShownWelds(const doc::Document& D, const regen::AssemblyState& a, const regen::LinkMap* links);
const Json* firstWeldRef(const Json& w);
regen::StatePtr weldVirtual(const SheetHost& h);
std::shared_ptr<const WeldGeom> weldGeom(const SheetHost& h, const regen::StatePtr& v, const Json& weld,
                                         const doc::Document* d = nullptr);
Result<doc::Document> withWeld(const SheetHost& h, const doc::Document& base, const Json& weld);
std::vector<ShownWeld> shownWelds(const SheetHost& h, const regen::AssemblyState& a);
std::optional<kernel::Shape> assemblyCutAway(const SheetHost& h, const regen::AssemblyState& a, const std::vector<Json>& defs,
                                             const std::string& top);

}
