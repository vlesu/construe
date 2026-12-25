// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_catalog/api_catalog_export.h"
#include "api_catalog/codec.h"

#include "api/session_types.h"
#include "doc/document_box.h"
#include "doc/model.h"
#include "kernel/queries.h"
#include "kernel/tessellation.h"
#include "regen/assembly_model.h"
#include "regen/results.h"
#include "sketch/data.h"

namespace construe::regen {
struct PartResult;
struct PartState;
}

namespace construe::api::catalog {

#define CONSTRUE_CATALOG_HAND_CODEC(T)                     \
    template <>                                            \
    struct CONSTRUE_API_CATALOG_API Codec<T> {             \
        static Json encode(const T& v);                    \
        static T decode(const Json& j, const std::string& path); \
        static Json schema();                              \
    }

CONSTRUE_CATALOG_HAND_CODEC(Error);
CONSTRUE_CATALOG_HAND_CODEC(Unit);
CONSTRUE_CATALOG_HAND_CODEC(StateRef);
CONSTRUE_CATALOG_HAND_CODEC(kernel::TessParams);
CONSTRUE_CATALOG_HAND_CODEC(doc::Document);
CONSTRUE_CATALOG_HAND_CODEC(doc::DocumentBox);
CONSTRUE_CATALOG_HAND_CODEC(doc::Element);
CONSTRUE_CATALOG_HAND_CODEC(doc::Feature);
CONSTRUE_CATALOG_HAND_CODEC(doc::SheetDimension);
CONSTRUE_CATALOG_HAND_CODEC(doc::SheetMark);
CONSTRUE_CATALOG_HAND_CODEC(doc::SheetText);
CONSTRUE_CATALOG_HAND_CODEC(doc::SheetConstruction);
CONSTRUE_CATALOG_HAND_CODEC(doc::Section);
CONSTRUE_CATALOG_HAND_CODEC(doc::Mate);
CONSTRUE_CATALOG_HAND_CODEC(doc::InstancePattern);
CONSTRUE_CATALOG_HAND_CODEC(doc::DrawingView);
CONSTRUE_CATALOG_HAND_CODEC(doc::Sheet);
CONSTRUE_CATALOG_HAND_CODEC(sketch::Underlay);
CONSTRUE_CATALOG_HAND_CODEC(kernel::Curve2);

template <>
struct CONSTRUE_API_CATALOG_API Codec<DocumentInfo> {
    static Json encode(const DocumentInfo& v);
    static Json schema();
};
template <>
struct CONSTRUE_API_CATALOG_API Codec<regen::PartResult> {
    static Json encode(const regen::PartResult& v);
    static Json schema();
};
template <>
struct CONSTRUE_API_CATALOG_API Codec<regen::PartState> {
    static Json encode(const regen::PartState& v);
    static Json schema();
};

CONSTRUE_API_CATALOG_API Json errorRecord(const Error& e);
CONSTRUE_API_CATALOG_API Json motionRecord(const regen::Motion3& m);
CONSTRUE_API_CATALOG_API Json mateStatusRecord(const regen::MateStatus& m);
CONSTRUE_API_CATALOG_API Json assemblySummarySchema();
CONSTRUE_API_CATALOG_API Json featureStatusSchema();

template <class T>
struct AssemblyStateCodec {
    static Json encode(const T& v) {
        Json instances = Json::array();
        for (const auto& e : v.instances) instances.push_back({{"id", e.path}, {"transform", motionRecord(e.world)}});
        Json mates = Json::array(), nested = Json::array(), patterns = Json::array();
        for (const auto& m : v.mates) mates.push_back(mateStatusRecord(m));
        for (const auto& m : v.nestedMates) nested.push_back(mateStatusRecord(m));
        for (const auto& p : v.patterns) {
            Json messages = Json::array();
            if (p.error) messages.push_back(errorRecord(*p.error));
            patterns.push_back({{"id", p.id}, {"status", p.error ? "error" : "ok"}, {"messages", messages}, {"children", p.children}});
        }
        return {{"instances", instances}, {"bodies", Json::array()}, {"mates", mates}, {"nestedMates", nested}, {"patterns", patterns}};
    }
    static Json schema() { return assemblySummarySchema(); }
};
template <class T>
struct FeatureStatusCodec {
    static Json encode(const T& v) {
        Json messages = Json::array();
        for (const auto& m : v.messages) messages.push_back({{"error", m.error}, {"message", errorRecord(m.e)}});
        return {{"evaluated", v.evaluated}, {"status", v.evaluated ? Json(regen::featureStatusName(v.status)) : Json()}, {"messages", messages}};
    }
    static Json schema() { return featureStatusSchema(); }
};

#undef CONSTRUE_CATALOG_HAND_CODEC

template <class T>
struct Codec<Result<T>> {
    static Json encode(const Result<T>& v) {
        if (!v) return {{"error", Codec<Error>::encode(v.error())}};
        return {{"value", catalog::encode<T>(*v)}};
    }
    static Result<T> decode(const Json& j, const std::string& path) {
        if (j.is_object() && j.contains("error")) return Codec<Error>::decode(j["error"], path + "/error");
        if (!j.is_object() || !j.contains("value")) fail(path, "expected {value} or {error}");
        return catalog::decode<T>(j["value"], path + "/value");
    }
    static Json schema() {
        return {{"anyOf", Json::array({Json{{"type", "object"}, {"properties", {{"value", schemaOf<T>()}}}},
                                       Json{{"type", "object"}, {"properties", {{"error", Codec<Error>::schema()}}}}})}};
    }
};

}
