// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/session_types.h"
#include "api/theme_host.h"
#include "api_reconstruct/reconstruct_types.h"
#include "base_geom/math.h"
#include "base_error/cancel.h"
#include "doc/model.h"
#include "kernel/shape.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace construe::rec {
struct Plan;
}

namespace construe::api {

class Session;

class HostView {
    Session& s_;
    ThemeHost host_;
    mutable std::vector<std::shared_ptr<const doc::Document>> held_;

public:
    explicit HostView(Session& s);

    const kernel::Kernel& k_;
    const doc::Document& doc() const;
    uint64_t revision() const;
    std::optional<std::string> ctx() const;
    std::string selfPath() const;
    const regen::LinkMap& links() const;
    Status checkNoDrag() const;
    Status commit(doc::Document nd, const std::string& labelKey, const std::string& subject);
};

class ReconstructApi {
public:
    explicit ReconstructApi(Session& s) : s_(s) {}

    Result<ReconstructPrepared> prepareReconstruct(const std::string& bodyElement, const ReconstructOptions& options = {},
                                                   const Cancel* cancel = nullptr) const;
    Result<ReconstructReport> applyReconstruct(ReconstructPrepared prepared);
    Result<ReconstructReport> reconstructBody(const std::string& bodyElement, const ReconstructOptions& options = {});

private:
    HostView& self() { return s_; }
    const HostView& self() const { return s_; }
    std::optional<doc::Document> buildReconstruction(const doc::Document& from, const std::string& bodyId, int position, const std::string& name,
                                                     const rec::Plan& plan, const std::optional<kernel::Shape>& base, size_t first,
                                                     const std::set<size_t>& skipOps, bool verify, const kernel::Shape& source,
                                                     double roundTol, ReconstructReport& report, size_t& failedOp,
                                                     const Cancel* cancel = nullptr) const;
    Status remapBodyMateRefs(doc::Document& d, const std::string& bodyId, const std::string& result, double tol, int& remapped,
                             std::vector<std::pair<std::string, std::string>>& lost, std::vector<std::string>& lostKinds,
                             const Cancel* cancel) const;
    std::optional<doc::Document> reconstructSolid(const doc::Document& from, const std::string& bodyId, int position, const std::string& name,
                                                  const kernel::Shape& solid, double roundTol, ReconstructReport& report,
                                                  const Cancel* cancel = nullptr, bool importOnly = false, double bodySeconds = 0) const;

    mutable HostView s_;
};

}
