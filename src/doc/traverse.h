// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_json/json.h"
#include "doc/doc_export.h"
#include "doc/model.h"
#include "font/font.h"

#include <cstddef>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace construe::doc {

using KeyFilter = std::function<bool(const std::string& key)>;

CONSTRUE_DOC_API void walkStrings(Json& j, const KeyFilter& skip, const std::function<void(std::string& value, const std::string& key)>& fn,
                 const std::string& rootKey = {});
CONSTRUE_DOC_API void forEachString(const Json& j, const KeyFilter& skip,
                   const std::function<void(const std::string& value, const std::string& key)>& fn, const std::string& rootKey = {});

CONSTRUE_DOC_API bool isIdentifierChar(char c);
CONSTRUE_DOC_API void identifierWords(const std::string& text, const std::function<void(const std::string& word, size_t pos)>& fn);

struct ObjectRef {
    std::string& file;
    std::string& element;
    bool instance;
};
struct ConstObjectRef {
    const std::string& file;
    const std::string& element;
    bool instance;
};

CONSTRUE_DOC_API void forEachObjectRef(Element& e, const std::function<void(const ObjectRef&)>& fn);
CONSTRUE_DOC_API void forEachObjectRef(const Element& e, const std::function<void(const ConstObjectRef&)>& fn);
CONSTRUE_DOC_API void forEachFileRef(Document& d, const std::function<void(std::string& file)>& fn);
CONSTRUE_DOC_API void forEachFileRef(const Document& d, const std::function<void(const std::string& file)>& fn);
CONSTRUE_DOC_API bool hasFileRefs(const Document& d);

enum class InstanceRefSite {
    Mate,
    Weld,
    Annotation,
    Connection,
    AssemblyFeature,
    PatternSource,
    PatternRef,
    SectionExclude,
    ExplodedPlacement,
};
struct InstanceRefAt {
    InstanceRefSite site;
    const std::string& owner;
    const std::string& value;
    bool path;
};
CONSTRUE_DOC_API void forEachInstanceReference(const Element& e, const std::function<void(const InstanceRefAt&)>& fn);
CONSTRUE_DOC_API void rewriteInstanceReferences(Element& e, const std::function<std::optional<std::string>(const InstanceRefAt&)>& fn);
CONSTRUE_DOC_API bool refersToInstance(const std::string& v, const std::string& root);

CONSTRUE_DOC_API void forEachSketchMut(Document& d, const std::function<std::optional<sketch::SketchData>(const sketch::SketchData& sketch, size_t element)>& fn);

struct SketchEntityAt {
    size_t element, feature, entity;
    const sketch::Entity& value;
};
CONSTRUE_DOC_API Status forEachSketchEntity(const Document& d, const std::function<Status(const SketchEntityAt&)>& fn);
CONSTRUE_DOC_API Status forEachSketchEntity(const Document& d, size_t e0, size_t e1, const std::function<Status(const SketchEntityAt&)>& fn);

CONSTRUE_DOC_API Json styleSpansToJson(const std::vector<font::StyleSpan>& spans);
CONSTRUE_DOC_API std::vector<font::StyleSpan> styleSpansFromJson(const Json& j);
CONSTRUE_DOC_API int invalidStyleSpan(const std::vector<font::StyleSpan>& spans, const std::string& text);

}
