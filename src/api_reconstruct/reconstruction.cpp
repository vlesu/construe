// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_reconstruct/reconstruction.h"

#include "api_reconstruct/reconstruct.h"

#include <utility>

namespace construe::api_reconstruct {

Reconstruction::Reconstruction(Session& s) : s_(&s) {}

Reconstruction of(Session& s) {
    return Reconstruction(s);
}

const Reconstruction of(const Session& s) {
    return Reconstruction(const_cast<Session&>(s));
}

Result<ReconstructReport> Reconstruction::reconstructBody(const std::string& bodyElement, const ReconstructOptions& options) {
    return api::ReconstructApi(*s_).reconstructBody(bodyElement, options);
}

Result<ReconstructPrepared> Reconstruction::prepareReconstruct(const std::string& bodyElement, const ReconstructOptions& options,
                                                               const Cancel* cancel) const {
    return api::ReconstructApi(*s_).prepareReconstruct(bodyElement, options, cancel);
}

Result<ReconstructReport> Reconstruction::applyReconstruct(ReconstructPrepared prepared) {
    return api::ReconstructApi(*s_).applyReconstruct(std::move(prepared));
}

}
