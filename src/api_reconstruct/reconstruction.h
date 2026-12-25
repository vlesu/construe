// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_reconstruct/api_reconstruct_export.h"
#include "api_reconstruct/reconstruct_types.h"

#include "base_error/cancel.h"
#include "base_error/error.h"

#include <string>

namespace construe::api {

class Session;

}

namespace construe::api_reconstruct {

using api::ReconstructOptions;
using api::ReconstructPrepared;
using api::ReconstructReport;
using api::Session;

class CONSTRUE_API_RECONSTRUCT_API Reconstruction {
public:
    explicit Reconstruction(Session& s);

    Result<ReconstructReport> reconstructBody(const std::string& bodyElement, const ReconstructOptions& options = {});
    Result<ReconstructPrepared> prepareReconstruct(const std::string& bodyElement, const ReconstructOptions& options = {},
                                                   const Cancel* cancel = nullptr) const;
    Result<ReconstructReport> applyReconstruct(ReconstructPrepared prepared);

private:
    Session* s_;
};

CONSTRUE_API_RECONSTRUCT_API Reconstruction of(Session& s);
CONSTRUE_API_RECONSTRUCT_API const Reconstruction of(const Session& s);

}
