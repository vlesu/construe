// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"
#include "doc/doc_export.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace construe::doc {

class CONSTRUE_DOC_API Schema {
public:
    static const Schema& document();

    explicit Schema(Json root);

    Status validate(const Json& instance) const;
    Status validateDef(const Json& instance, const std::string& defName) const;

    std::string writeCanonical(const Json& instance) const;
    std::string writeCompact(const Json& instance, const std::string& defName) const;
    static std::string writeInline(const Json& value);

    using ObjectVisitor =
        std::function<void(const std::string& schemaAt, const Json& schema, const Json& object, const std::string& at)>;
    void forEachObject(const Json& instance, const ObjectVisitor& visit) const;

private:
    friend struct SchemaAccess;
    struct Impl;
    std::shared_ptr<const Impl> impl_;
};

CONSTRUE_DOC_API void toIntegerIfIntegral(Json& v);

CONSTRUE_DOC_API Schema embeddedSchema(const unsigned char* data, size_t size);

CONSTRUE_DOC_API const Json& documentSchemaJson();

CONSTRUE_DOC_API std::string pointerSegment(const std::string& key);

}
