// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/core.h"
#include "io_mesh/body_mesh.h"
#include "io_mesh/exchange_report.h"
#include "kernel/kernel_tessellation.h"
#include "kernel/tessellation.h"
#include "regen/assembly_model.h"
#include "regen/part_model.h"
#include "base_error/error.h"
#include "base_json/json.h"

#include <optional>
#include <string>

namespace construe::api::net::session {

SessionPtr copyOf(Session& s);
bool groupOpen(Session& s);
bool dragging(Session& s);
void setLibraryLanguage(Session& s, const std::string& language);
std::string libraryLanguage(Session& s);
Status adoptStepOf(Session& s, Session& m, const std::string& labelKey, const std::string& labelName);
Status adoptDocumentOf(Session& s, Session& copy, const std::string& labelKey, const std::string& labelName);
const kernel::Kernel& kernelOf(Session& s);
regen::AssemblyPtr assembly(Session& s);
Result<regen::StatePtr> shownState(Session& s);
Result<exchange::BodyMesh> bodyMesh(const kernel::Kernel& k, const regen::PartState& st, int bodyIndex, const kernel::TessParams& params);
std::optional<Status> exportStatus(Session& s, const std::string& exportId);
std::optional<exchange::Report> exportReport(Session& s, const std::string& exportId);

}
