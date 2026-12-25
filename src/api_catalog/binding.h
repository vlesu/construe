// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_catalog/registry.h"
#include "api_catalog/codec_hand.h"
#include "api_catalog/generated_types.h"

namespace construe::api::catalog {

template <class T>
Param param(const char* name, bool required, const char* description = "") {
    return {name, schemaOf<T>(), required, description};
}

template <class R>
struct ResultOf {
    static Json schema() { return schemaOf<std::decay_t<R>>(); }
};
template <class T>
struct ResultOf<Result<T>> {
    static Json schema() { return schemaOf<std::decay_t<T>>(); }
};
template <>
struct ResultOf<Status> {
    static Json schema() { return {{"type", "null"}}; }
};
template <>
struct ResultOf<void> {
    static Json schema() { return {{"type", "null"}}; }
};

inline Answer answer(const Status& s) {
    if (!s) return s.error();
    return Json(nullptr);
}
template <class T>
Answer answer(const Result<T>& r) {
    if (!r) return r.error();
    return catalog::encode<std::decay_t<T>>(*r);
}
template <class T>
Answer answer(const T& v) {
    return catalog::encode<std::decay_t<T>>(v);
}

}
