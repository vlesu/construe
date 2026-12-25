// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

namespace construe::doc::fields {

template <class T>
void putOpt(Json& j, const char* key, const std::optional<T>& v) {
    if (v) j[key] = *v;
}
inline void putFlag(Json& j, const char* key, bool on) {
    if (on) j[key] = true;
}
template <class T, class D>
void putIfNot(Json& j, const char* key, const T& v, const D& def) {
    if (!(v == def)) j[key] = v;
}
template <class T>
void putNonEmpty(Json& j, const char* key, const T& v) {
    if (!v.empty()) j[key] = v;
}
template <class T, std::size_t N>
Json vec(const std::array<T, N>& a) {
    Json r = Json::array();
    for (const T& x : a) r.push_back(x);
    return r;
}
inline Json vec2(const std::array<double, 2>& a) { return vec(a); }
template <class T, std::size_t N>
void putVec(Json& j, const char* key, const std::optional<std::array<T, N>>& v) {
    if (v) j[key] = vec(*v);
}
template <class C, class F>
void putList(Json& j, const char* key, const C& items, F&& fn) {
    if (items.empty()) return;
    Json a = Json::array();
    for (const auto& x : items) a.push_back(fn(x));
    j[key] = std::move(a);
}

template <class T>
std::optional<T> getOpt(const Json& j, const char* key) {
    if (!j.contains(key)) return std::nullopt;
    return j[key].get<T>();
}
template <class T>
std::optional<T> getOptIf(const Json& j, const char* key) {
    if (!j.contains(key)) return std::nullopt;
    const Json& v = j[key];
    bool fits;
    if constexpr (std::is_same_v<T, std::string>) fits = v.is_string();
    else if constexpr (std::is_same_v<T, bool>) fits = v.is_boolean();
    else if constexpr (std::is_arithmetic_v<T>) fits = v.is_number();
    else if constexpr (std::is_same_v<T, Json>) fits = true;
    else fits = v.is_array() || v.is_object();
    if (!fits) return std::nullopt;
    return v.get<T>();
}
template <class T>
void getTo(const Json& j, const char* key, T& out) {
    if (j.contains(key)) out = j[key].get<T>();
}
template <class T, std::size_t N>
void readVec(const Json& a, std::array<T, N>& out) {
    for (std::size_t k = 0; k < N; ++k) out[k] = a[k].template get<T>();
}
template <std::size_t N, class T = double>
std::array<T, N> toVec(const Json& a) {
    std::array<T, N> r{};
    readVec(a, r);
    return r;
}
inline std::array<double, 2> vec2(const Json& a) { return toVec<2>(a); }
template <std::size_t N, class T = double>
std::optional<std::array<T, N>> getVec(const Json& j, const char* key) {
    if (!j.contains(key)) return std::nullopt;
    return toVec<N, T>(j[key]);
}
template <class T, class F>
void getList(const Json& j, const char* key, std::vector<T>& out, F&& fn) {
    if (!j.contains(key)) return;
    for (const auto& x : j[key]) out.push_back(fn(x));
}

}
