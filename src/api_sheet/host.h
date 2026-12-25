// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/core.h"
#include "api/session_types.h"
#include "api/theme_host.h"
#include "base_error/error.h"
#include "base_json/json.h"
#include "doc/model.h"
#include "regen/assembly_model.h"
#include "regen/part_model.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::api {

class SheetHost {
public:
    explicit SheetHost(Session& s);

    const doc::Document& doc() const;
    const kernel::Kernel& kernel() const;
    uint64_t revision() const;
    std::optional<std::string> openSketch() const;
    Status checkNoDrag() const;
    std::string selfPath() const;
    const regen::LinkMap& links() const;
    Status requireAssembly() const;
    Status requireFeatureHost() const;
    PartResultPtr regenResult() const;
    regen::AssemblyPtr assembly() const;
    regen::StatePtr assemblyVirtual() const;
    Result<doc::Document> exportDocument(const std::string& element) const;
    Result<PartResultPtr> elementResult(const doc::Document& d) const;
    void placeNewInstance(const doc::Element& el, doc::Instance& in, const std::string& base,
                          const std::optional<std::array<double, 3>>& position) const;
    Result<std::string> addPointsConnection(doc::Document& nd, const regen::PartState& state, const std::string& packageId,
                                            const Json& inputs, const Json& choices) const;
    void materializeConnections(doc::Document& nd, const std::vector<std::string>& connections) const;
    Status commit(doc::Document nd, const std::string& labelKey, std::vector<std::string> touched = {},
                  const std::string& subject = {}, bool changed = false, const std::string& labelName = {});

private:
    mutable ThemeHost h_;
    mutable std::vector<std::shared_ptr<const doc::Document>> held_;
};

namespace sheet_detail {

Error apiError(const char* code);
Error notFound(const std::string& id);
Error badArg(const std::string& name);
Error notPart(const std::string& id);
Error notAssembly(const std::string& id);
Error invalidDefinition(const std::string& detail, const std::string& path = {});

enum class RecordErrors { Schema, All };
Error recordError(const Error& e, const std::string& recordPath, RecordErrors mode);
Result<doc::Document> applyElementRecord(const doc::Document& base, const std::string& collection, const Json& record,
                                         bool replace, std::string* recordPath = nullptr);

}

}
