// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_exchange_mesh/mesh.h"

#include "api/core.h"
#include "api/theme_host.h"
#include "kernel/kernel_measure.h"
#include "regen/part_model.h"

#include <utility>

namespace construe::api_exchange_mesh {

Meshes::Meshes(Session& s) : s_(&s) {}

Meshes of(Session& s) {
    return Meshes(s);
}

const Meshes of(const Session& s) {
    return Meshes(const_cast<Session&>(s));
}

kernel::TessParams Meshes::stlDefaultTolerances() const {
    const ThemeHost host(*s_);
    BBox3 bb;
    bb.setEmpty();
    if (auto st = host.state(StateRef::final()))
        for (const auto& b : (*st)->bodies) bb.extend(kernel::measure(host.kernel()).bbox(b.shape));
    return exchange::tessParams({}, bb);
}

Status Meshes::cancelExport(const ExportId& id) {
    return ThemeHost(*s_).cancelExport(id);
}

std::optional<exchange::Report> Meshes::exportReport(const ExportId& id) const {
    return ThemeHost(*s_).exportReport(id);
}

std::string Meshes::exportFileName(const std::string& element, const std::string& sheet) const {
    return ThemeHost(*s_).exportFileName(element.empty() ? api::core(*s_).activeElement() : element, sheet);
}

void Meshes::syncBeforeExport() {
    ThemeHost(*s_).syncBeforeExport();
}

void Meshes::setExportHoldForTest(bool hold) {
    ThemeHost(*s_).setExportHoldForTest(hold);
}

void Meshes::setExportAfterRunHookForTest(std::function<void(const ExportId&)> hook) {
    ThemeHost(*s_).setExportAfterRunHookForTest(std::move(hook));
}

}
