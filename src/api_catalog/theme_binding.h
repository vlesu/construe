// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_catalog/codec_hand.h"
#include "api_catalog/generated_types.h"
#include "api_catalog/registration.h"

#include <string>
#include <type_traits>

namespace construe::api_catalog::binding {

namespace cat = construe::api::catalog;

template <class T>
ParamSpec param(const char* name, bool required, const char* description = "") {
    return {name, cat::schemaOf<T>(), required, description};
}

template <class T>
T arg(const Json& params, const char* name) {
    return cat::decode<T>(params.at(name), std::string("/") + cat::pointerToken(name));
}

template <class R>
struct ResultSchema {
    static Json get() { return cat::schemaOf<std::decay_t<R>>(); }
};
template <class T>
struct ResultSchema<Result<T>> {
    static Json get() { return cat::schemaOf<std::decay_t<T>>(); }
};
template <>
struct ResultSchema<Status> {
    static Json get() { return {{"type", "null"}}; }
};
template <>
struct ResultSchema<void> {
    static Json get() { return {{"type", "null"}}; }
};
template <class R>
Json resultSchema() {
    return ResultSchema<R>::get();
}

inline Result<Json> answer(const Status& s) {
    if (!s) return s.error();
    return Json(nullptr);
}
template <class T>
Result<Json> answer(const Result<T>& r) {
    if (!r) return r.error();
    return cat::encode<std::decay_t<T>>(*r);
}
template <class T>
Result<Json> answer(const T& v) {
    return cat::encode<std::decay_t<T>>(v);
}

}
