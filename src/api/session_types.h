// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/api_export.h"
#include "base_error/error.h"
#include "base_json/json.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace construe::doc {
struct Document;
}

namespace construe::regen {
struct PartResult;
}

namespace construe::api {

struct PreviewResult;

using Json = construe::Json;

using PartResultPtr = std::shared_ptr<const regen::PartResult>;

struct CONSTRUE_API_API StateRef {
    enum class Kind { Initial, After, Final, Preview, PreviewTool, Flat };
    Kind kind = Kind::Final;
    std::string id;

    static StateRef initial() { return {Kind::Initial, {}}; }
    static StateRef final() { return {Kind::Final, {}}; }
    static StateRef after(std::string f) { return {Kind::After, std::move(f)}; }
    static StateRef flat() { return {Kind::Flat, {}}; }
    static StateRef flatAfter(std::string f) { return {Kind::Flat, std::move(f)}; }
    static Result<StateRef> fromJson(const Json& j);
};

struct DocumentInfo {
    std::shared_ptr<const doc::Document> document;
    uint64_t revision = 0;
    bool modified = false;
};

struct UndoLabel {
    std::string key;
    std::map<std::string, std::string> params;
};

struct EditContext {
    std::optional<std::string> sketch;
};

struct ElementSummary {
    std::string id, name, kind;
};

using PreviewId = std::string;

using ExportId = std::string;

struct Callbacks {
    std::function<void(uint64_t)> onDocumentChanged;
    std::function<void(uint64_t)> onRegenStarted;
    std::function<void(PartResultPtr)> onRegenerated;
    std::function<void(const PreviewId&, const PreviewResult&)> onPreview;
    std::function<void(const ExportId&, const Status&)> onExportFinished;
};

}
