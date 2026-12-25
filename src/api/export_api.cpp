// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/export_api.h"

#include "api/session_state.h"

#include <utility>

namespace construe::api {

std::string ExportApi::exportFileName(const std::string& element, const std::string& sheet) const {
    return std::as_const(s_).exportFileName(element, sheet);
}

Status ExportApi::cancelExport(const ExportId& id) {
    return s_.cancelExport(id);
}

std::optional<exchange::Report> ExportApi::exportReport(const ExportId& id) const {
    return std::as_const(s_).exportReport(id);
}

void ExportApi::setExportHoldForTest(bool hold) {
    return s_.setExportHoldForTest(hold);
}

void ExportApi::setExportAfterRunHookForTest(std::function<void(const ExportId&)> hook) {
    return s_.setExportAfterRunHookForTest(std::move(hook));
}

void ExportApi::syncBeforeExport() {
    return s_.syncBeforeExport();
}

kernel::TessParams ExportApi::stlDefaultTolerances() const {
    return std::as_const(s_).stlDefaultTolerances();
}

}
