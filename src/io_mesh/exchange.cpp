// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "io_mesh/exchange_report.h"
#include "io_mesh/mesh_files.h"

namespace construe::exchange {

bool MeshCheck::ok() const { return openEdges == 0 && flippedEdges == 0 && nonManifoldEdges == 0 && degenerate == 0; }

const char* reportKindName(ReportKind kind) {
    switch (kind) {
        case ReportKind::Transferred: return "transferred";
        case ReportKind::Approximate: return "approximate";
        case ReportKind::BaseBody: return "baseBody";
        case ReportKind::Skipped: return "skipped";
    }
    return "?";
}

}
