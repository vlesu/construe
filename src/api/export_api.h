// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/session_types.h"
#include "io_mesh/exchange_report.h"
#include "io_sheet/sheet_files.h"
#include "kernel/tessellation.h"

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

class SessionState;

class ExportApi {
public:
    explicit ExportApi(SessionState& s) : s_(s) {}

    std::string exportFileName(const std::string& element, const std::string& sheet = {}) const;
    Status cancelExport(const ExportId& id);
    std::optional<exchange::Report> exportReport(const ExportId& id) const;
    void setExportHoldForTest(bool hold);
    void setExportAfterRunHookForTest(std::function<void(const ExportId&)> hook);
    void syncBeforeExport();
    kernel::TessParams stlDefaultTolerances() const;

private:
    SessionState& s_;
};

}
