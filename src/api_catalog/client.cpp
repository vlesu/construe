// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/client.h"

#include "api_catalog/catalog.h"
#include "api_catalog/codec.h"
#include "api_catalog/forms.h"
#include "api_catalog/registration.h"

namespace construe::api_catalog {

namespace cat = api::catalog;

std::string version() { return cat::version(); }

int versionMajor() { return cat::VERSION_MAJOR; }

int versionMinor() { return cat::VERSION_MINOR; }

bool compatible(const std::string& required) { return cat::compatible(required); }

Json call(api::Session& session, const std::string& name, const Json& params, const CallOptions& options) {
    return cat::call(session, name, params, cat::CallOptions{options.expectRevision});
}

std::optional<Json> callMeta(const std::string& name, const Json& params) { return cat::callMeta(name, params); }

std::vector<std::string> names() { return cat::names(); }

std::optional<Json> describe(const std::string& name) { return cat::describe(name); }

std::optional<Json> entry(const std::string& name) { return cat::entry(name); }

Json schema() { return cat::schema(); }

Json excluded() { return cat::excluded(); }

Json expandSetup(const Json& setup) { return cat::expandSetup(setup); }

Json errorToJson(const Error& e) { return cat::errorToJson(e); }

std::optional<Error> errorFromJson(const Json& j, Error* problem) {
    try {
        return cat::errorFromJson(j);
    } catch (const cat::DecodeError& d) {
        if (problem) *problem = invalidParams(d.path, d.detail, d.allowed);
        return std::nullopt;
    }
}

std::vector<std::pair<std::string, std::string>> filePaths(const std::string& name, const Json& params) {
    return cat::filePaths(name, params);
}

std::optional<Mismatch> mismatch(const Json& schema, const Json& value) {
    auto m = cat::mismatch(schema, value);
    if (!m) return std::nullopt;
    return Mismatch{std::move(m->path), std::move(m->detail), std::move(m->allowed)};
}

std::vector<std::pair<std::string, std::size_t>> areas() { return cat::areas(); }

std::string firstLine(const std::string& text) { return cat::firstLine(text); }

std::vector<DefinitionKind> kindsOf(const Json& schema) {
    std::vector<DefinitionKind> out;
    for (auto& k : cat::kindsOf(schema))
        out.push_back({std::move(k.kind), std::move(k.description), std::move(k.schema)});
    return out;
}

Result<Json> describeForAgent(const std::string& name, const std::string& kind) {
    return cat::describeForAgent(name, kind);
}

}
