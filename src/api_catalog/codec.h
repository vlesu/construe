// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_catalog/api_catalog_export.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_json/json.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace construe::api::catalog {

using Json = construe::Json;

struct CONSTRUE_API_CATALOG_API DecodeError {
    std::string path;
    std::string detail;
    std::vector<std::string> allowed;
};

CONSTRUE_API_CATALOG_API std::string pointerToken(const std::string& key);
[[noreturn]] CONSTRUE_API_CATALOG_API void fail(const std::string& path, const std::string& detail,
                                                const std::vector<std::string>& allowed = {});
CONSTRUE_API_CATALOG_API const char* kindOf(const Json& j);

CONSTRUE_API_CATALOG_API bool enterRecordSchema(const std::string& title);
CONSTRUE_API_CATALOG_API void leaveRecordSchema(const std::string& title);

template <class T, class Enable = void>
struct Codec;

template <class T>
Json encode(const T& v) {
    return Codec<T>::encode(v);
}
template <class T>
T decode(const Json& j, const std::string& path) {
    return Codec<T>::decode(j, path);
}
template <class T>
Json schemaOf() {
    return Codec<T>::schema();
}

template <class T>
struct Fields;
template <class T>
struct EnumNames;

template <class R, class M>
struct Field {
    const char* name;
    M R::*member;
    M& get(R& v) const { return v.*member; }
    const M& get(const R& v) const { return v.*member; }
};
template <class R, class M>
constexpr Field<R, M> field(const char* name, M R::*member) {
    return {name, member};
}
template <class R, class A>
struct Prop {
    const char* name;
    A access;
    decltype(auto) get(R& v) const { return access(v); }
    decltype(auto) get(const R& v) const { return access(v); }
};
template <class R, class A>
constexpr Prop<R, A> prop(const char* name, A access) {
    return {name, access};
}

template <class T, class = void>
struct HasFields : std::false_type {};
template <class T>
struct HasFields<T, std::void_t<decltype(Fields<T>::list)>> : std::true_type {};
template <class T, class = void>
struct HasEnumNames : std::false_type {};
template <class T>
struct HasEnumNames<T, std::void_t<decltype(EnumNames<T>::list)>> : std::true_type {};

template <>
struct Codec<bool> {
    static Json encode(bool v) { return v; }
    static bool decode(const Json& j, const std::string& path) {
        if (!j.is_boolean()) fail(path, std::string("expected boolean, got ") + kindOf(j));
        return j.get<bool>();
    }
    static Json schema() { return {{"type", "boolean"}}; }
};

template <class T>
struct Codec<T, std::enable_if_t<std::is_integral_v<T> && !std::is_same_v<T, bool> && !std::is_same_v<T, char>>> {
    static Json encode(T v) { return v; }
    static T decode(const Json& j, const std::string& path) {
        if (!j.is_number_integer() && !(j.is_number_float() && j.get<double>() == static_cast<double>(static_cast<long long>(j.get<double>()))))
            fail(path, std::string("expected integer, got ") + kindOf(j));
        if constexpr (std::is_unsigned_v<T>) {
            if (j.is_number_integer() && !j.is_number_unsigned() && j.get<long long>() < 0) fail(path, "expected non-negative integer");
            return static_cast<T>(j.is_number_float() ? static_cast<unsigned long long>(j.get<double>()) : j.get<unsigned long long>());
        } else {
            return static_cast<T>(j.is_number_float() ? static_cast<long long>(j.get<double>()) : j.get<long long>());
        }
    }
    static Json schema() { return {{"type", "integer"}}; }
};

template <>
struct Codec<char> {
    static Json encode(char v) { return std::string(1, v); }
    static char decode(const Json& j, const std::string& path) {
        if (!j.is_string() || j.get_ref<const std::string&>().size() != 1) fail(path, "expected a string of one character");
        return j.get_ref<const std::string&>()[0];
    }
    static Json schema() { return {{"type", "string"}, {"minLength", 1}, {"maxLength", 1}}; }
};

template <class T>
struct Codec<T, std::enable_if_t<std::is_floating_point_v<T>>> {
    static Json encode(T v) { return static_cast<double>(v); }
    static T decode(const Json& j, const std::string& path) {
        if (!j.is_number()) fail(path, std::string("expected number, got ") + kindOf(j));
        return static_cast<T>(j.get<double>());
    }
    static Json schema() { return {{"type", "number"}}; }
};

template <>
struct Codec<std::string> {
    static Json encode(const std::string& v) { return v; }
    static std::string decode(const Json& j, const std::string& path) {
        if (!j.is_string()) fail(path, std::string("expected string, got ") + kindOf(j));
        return j.get<std::string>();
    }
    static Json schema() { return {{"type", "string"}}; }
};

template <>
struct Codec<Json> {
    static Json encode(const Json& v) { return v; }
    static Json decode(const Json& j, const std::string&) { return j; }
    static Json schema() { return Json::object(); }
};

template <>
struct Codec<std::monostate> {
    static Json encode(std::monostate) { return nullptr; }
    static std::monostate decode(const Json& j, const std::string& path) {
        if (!j.is_null()) fail(path, "expected null");
        return {};
    }
    static Json schema() { return {{"type", "null"}}; }
};

template <class T>
Json arrayOf(const Json& items) {
    return {{"type", "array"}, {"items", items}};
}

template <class T, class A>
struct Codec<std::vector<T, A>> {
    static Json encode(const std::vector<T, A>& v) {
        Json out = Json::array();
        for (const auto& x : v) out.push_back(catalog::encode<T>(x));
        return out;
    }
    static std::vector<T, A> decode(const Json& j, const std::string& path) {
        if (!j.is_array()) fail(path, std::string("expected array, got ") + kindOf(j));
        std::vector<T, A> out;
        out.reserve(j.size());
        for (size_t i = 0; i < j.size(); ++i) out.push_back(catalog::decode<T>(j[i], path + "/" + std::to_string(i)));
        return out;
    }
    static Json schema() { return arrayOf<T>(schemaOf<T>()); }
};

template <class T, size_t N>
struct Codec<std::array<T, N>> {
    static Json encode(const std::array<T, N>& v) {
        Json out = Json::array();
        for (const auto& x : v) out.push_back(catalog::encode<T>(x));
        return out;
    }
    static std::array<T, N> decode(const Json& j, const std::string& path) {
        if (!j.is_array() || j.size() != N) fail(path, "expected array of " + std::to_string(N));
        std::array<T, N> out{};
        for (size_t i = 0; i < N; ++i) out[i] = catalog::decode<T>(j[i], path + "/" + std::to_string(i));
        return out;
    }
    static Json schema() {
        Json s = arrayOf<T>(schemaOf<T>());
        s["minItems"] = N;
        s["maxItems"] = N;
        return s;
    }
};

template <class T, class C, class A>
struct Codec<std::set<T, C, A>> {
    static Json encode(const std::set<T, C, A>& v) {
        Json out = Json::array();
        for (const auto& x : v) out.push_back(catalog::encode<T>(x));
        return out;
    }
    static std::set<T, C, A> decode(const Json& j, const std::string& path) {
        if (!j.is_array()) fail(path, std::string("expected array, got ") + kindOf(j));
        std::set<T, C, A> out;
        for (size_t i = 0; i < j.size(); ++i) out.insert(catalog::decode<T>(j[i], path + "/" + std::to_string(i)));
        return out;
    }
    static Json schema() {
        Json s = arrayOf<T>(schemaOf<T>());
        s["uniqueItems"] = true;
        return s;
    }
};

template <class A, class B>
struct Codec<std::pair<A, B>> {
    static Json encode(const std::pair<A, B>& v) { return Json::array({catalog::encode<A>(v.first), catalog::encode<B>(v.second)}); }
    static std::pair<A, B> decode(const Json& j, const std::string& path) {
        if (!j.is_array() || j.size() != 2) fail(path, "expected array of 2");
        return {catalog::decode<A>(j[0], path + "/0"), catalog::decode<B>(j[1], path + "/1")};
    }
    static Json schema() {
        return {{"type", "array"}, {"prefixItems", Json::array({schemaOf<A>(), schemaOf<B>()})}, {"minItems", 2}, {"maxItems", 2}};
    }
};

template <class T>
struct Codec<std::optional<T>> {
    static Json encode(const std::optional<T>& v) { return v ? catalog::encode<T>(*v) : Json(nullptr); }
    static std::optional<T> decode(const Json& j, const std::string& path) {
        if (j.is_null()) return std::nullopt;
        return catalog::decode<T>(j, path);
    }
    static Json schema() { return {{"anyOf", Json::array({schemaOf<T>(), Json{{"type", "null"}}})}}; }
};

template <class K, class V, class C, class A>
struct Codec<std::map<K, V, C, A>> {
    static constexpr bool kStringKey = std::is_same_v<K, std::string>;
    static Json encode(const std::map<K, V, C, A>& v) {
        if constexpr (kStringKey) {
            Json out = Json::object();
            for (const auto& [k, x] : v) out[k] = catalog::encode<V>(x);
            return out;
        } else {
            Json out = Json::array();
            for (const auto& [k, x] : v) out.push_back(Json::array({catalog::encode<K>(k), catalog::encode<V>(x)}));
            return out;
        }
    }
    static std::map<K, V, C, A> decode(const Json& j, const std::string& path) {
        std::map<K, V, C, A> out;
        if constexpr (kStringKey) {
            if (!j.is_object()) fail(path, std::string("expected object, got ") + kindOf(j));
            for (auto it = j.begin(); it != j.end(); ++it)
                out.emplace(it.key(), catalog::decode<V>(it.value(), path + "/" + pointerToken(it.key())));
        } else {
            if (!j.is_array()) fail(path, std::string("expected array of pairs, got ") + kindOf(j));
            for (size_t i = 0; i < j.size(); ++i) {
                const std::string p = path + "/" + std::to_string(i);
                if (!j[i].is_array() || j[i].size() != 2) fail(p, "expected array of 2");
                out.emplace(catalog::decode<K>(j[i][0], p + "/0"), catalog::decode<V>(j[i][1], p + "/1"));
            }
        }
        return out;
    }
    static Json schema() {
        if constexpr (kStringKey) return {{"type", "object"}, {"additionalProperties", schemaOf<V>()}};
        else return arrayOf<V>(Codec<std::pair<K, V>>::schema());
    }
};

template <class... Ts>
struct Codec<std::variant<Ts...>> {
    static Json encode(const std::variant<Ts...>& v) {
        return std::visit([&](const auto& x) {
            using X = std::decay_t<decltype(x)>;
            return Json{{"index", v.index()}, {"value", catalog::encode<X>(x)}};
        }, v);
    }
    static std::variant<Ts...> decode(const Json& j, const std::string& path) {
        if (!j.is_object() || !j.contains("index") || !j["index"].is_number_integer()) fail(path, "expected {index, value}");
        const size_t index = j["index"].get<size_t>();
        if (index >= sizeof...(Ts)) fail(path + "/index", "no alternative " + std::to_string(index));
        const Json value = j.contains("value") ? j["value"] : Json(nullptr);
        return pick<0, Ts...>(index, value, path + "/value");
    }
    static Json schema() {
        Json any = Json::array();
        size_t i = 0;
        ((any.push_back(Json{{"type", "object"}, {"properties", {{"index", {{"const", i++}}}, {"value", schemaOf<Ts>()}}}})), ...);
        return {{"anyOf", any}};
    }

private:
    template <size_t I, class X, class... Rest>
    static std::variant<Ts...> pick(size_t index, const Json& value, const std::string& path) {
        if (index == I) return std::variant<Ts...>(std::in_place_index<I>, catalog::decode<X>(value, path));
        if constexpr (sizeof...(Rest) > 0) return pick<I + 1, Rest...>(index, value, path);
        else fail(path, "no alternative");
    }
};

template <class T>
struct Codec<std::shared_ptr<T>> {
    using V = std::remove_const_t<T>;
    static Json encode(const std::shared_ptr<T>& v) { return v ? catalog::encode<V>(*v) : Json(nullptr); }
    static std::shared_ptr<T> decode(const Json& j, const std::string& path) {
        if (j.is_null()) return nullptr;
        return std::make_shared<V>(catalog::decode<V>(j, path));
    }
    static Json schema() { return Codec<std::optional<V>>::schema(); }
};

template <class T>
struct Codec<const T*> {
    static Json encode(const T* v) { return v ? catalog::encode<T>(*v) : Json(nullptr); }
    static Json schema() { return Codec<std::optional<T>>::schema(); }
};

template <int R>
struct Codec<Eigen::Matrix<double, R, 1>> {
    using T = Eigen::Matrix<double, R, 1>;
    static Json encode(const T& v) {
        Json out = Json::array();
        for (int i = 0; i < R; ++i) out.push_back(v[i]);
        return out;
    }
    static T decode(const Json& j, const std::string& path) {
        if (!j.is_array() || j.size() != size_t(R)) fail(path, "expected array of " + std::to_string(R) + " numbers");
        T v;
        for (int i = 0; i < R; ++i) {
            if (!j[i].is_number()) fail(path + "/" + std::to_string(i), "expected number");
            v[i] = j[i].get<double>();
        }
        return v;
    }
    static Json schema() {
        return {{"type", "array"}, {"items", {{"type", "number"}}}, {"minItems", R}, {"maxItems", R}};
    }
};

template <>
struct Codec<Eigen::Matrix3d> {
    static Json encode(const Eigen::Matrix3d& m) {
        Json out = Json::array();
        for (int r = 0; r < 3; ++r) out.push_back(Json::array({m(r, 0), m(r, 1), m(r, 2)}));
        return out;
    }
    static Eigen::Matrix3d decode(const Json& j, const std::string& path) {
        if (!j.is_array() || j.size() != 3) fail(path, "expected 3 rows");
        Eigen::Matrix3d m;
        for (int r = 0; r < 3; ++r) {
            const auto row = catalog::decode<Eigen::Vector3d>(j[r], path + "/" + std::to_string(r));
            m.row(r) = row.transpose();
        }
        return m;
    }
    static Json schema() { return arrayOf<void>(schemaOf<Eigen::Vector3d>()); }
};

template <>
struct Codec<Transform3> {
    static Json encode(const Transform3& t) {
        return {{"rotation", catalog::encode<Eigen::Matrix3d>(t.linear())},
                {"translation", catalog::encode<Eigen::Vector3d>(t.translation())}};
    }
    static Transform3 decode(const Json& j, const std::string& path) {
        if (!j.is_object()) fail(path, "expected {rotation, translation}");
        Transform3 t = Transform3::Identity();
        if (j.contains("rotation")) t.linear() = catalog::decode<Eigen::Matrix3d>(j["rotation"], path + "/rotation");
        if (j.contains("translation")) t.translation() = catalog::decode<Eigen::Vector3d>(j["translation"], path + "/translation");
        return t;
    }
    static Json schema() {
        return {{"type", "object"},
                {"properties", {{"rotation", schemaOf<Eigen::Matrix3d>()}, {"translation", schemaOf<Eigen::Vector3d>()}}}};
    }
};

template <>
struct Codec<BBox3> {
    static Json encode(const BBox3& b) {
        if (b.isEmpty()) return nullptr;
        return {{"min", catalog::encode<Eigen::Vector3d>(b.min())}, {"max", catalog::encode<Eigen::Vector3d>(b.max())}};
    }
    static BBox3 decode(const Json& j, const std::string& path) {
        if (j.is_null()) return BBox3();
        if (!j.is_object()) fail(path, "expected {min, max} or null");
        return BBox3(catalog::decode<Eigen::Vector3d>(j.value("min", Json()), path + "/min"),
                     catalog::decode<Eigen::Vector3d>(j.value("max", Json()), path + "/max"));
    }
    static Json schema() {
        return {{"anyOf", Json::array({Json{{"type", "object"}, {"properties", {{"min", schemaOf<Eigen::Vector3d>()}, {"max", schemaOf<Eigen::Vector3d>()}}}},
                                       Json{{"type", "null"}}})}};
    }
};

template <class T>
struct Codec<T, std::enable_if_t<HasEnumNames<T>::value>> {
    static Json encode(T v) {
        for (const auto& [value, name] : EnumNames<T>::list)
            if (value == v) return name;
        return static_cast<long long>(v);
    }
    static T decode(const Json& j, const std::string& path) {
        if (j.is_string())
            for (const auto& [value, name] : EnumNames<T>::list)
                if (j.get_ref<const std::string&>() == name) return value;
        std::vector<std::string> all;
        for (const auto& [value, name] : EnumNames<T>::list) all.push_back(name);
        fail(path, "expected one of " + names(), all);
    }
    static Json schema() {
        Json e = Json::array();
        for (const auto& [value, name] : EnumNames<T>::list) e.push_back(name);
        return {{"enum", e}, {"title", EnumNames<T>::title}};
    }
    static std::string names() {
        std::string s;
        for (const auto& [value, name] : EnumNames<T>::list) s += (s.empty() ? "" : ", ") + std::string(name);
        return s;
    }
};

template <class T>
struct Codec<T, std::enable_if_t<HasFields<T>::value>> {
    static Json encode(const T& v) {
        Json out = Json::object();
        std::apply([&](const auto&... f) {
            ((out[f.name] = catalog::encode<std::decay_t<decltype(f.get(v))>>(f.get(v))), ...);
        }, Fields<T>::list);
        return out;
    }
    static T decode(const Json& j, const std::string& path) {
        if (!j.is_object()) fail(path, std::string("expected object, got ") + kindOf(j));
        T v{};
        size_t known = 0;
        std::apply([&](const auto&... f) {
            ((j.contains(f.name) ? (++known, void(f.get(v) = catalog::decode<std::decay_t<decltype(f.get(v))>>(
                                                  j[f.name], path + "/" + f.name)))
                                 : void()),
             ...);
        }, Fields<T>::list);
        if (known != j.size())
            for (auto it = j.begin(); it != j.end(); ++it)
                if (!hasField(it.key())) fail(path + "/" + pointerToken(it.key()), "unknown field " + it.key(), fieldNames());
        return v;
    }
    static Json schema() {
        if (!enterRecordSchema(Fields<T>::title)) return {{"$ref", Fields<T>::title}};
        struct Leave {
            ~Leave() { leaveRecordSchema(Fields<T>::title); }
        } leave;
        Json props = Json::object();
        std::apply([&](const auto&... f) {
            ((props[f.name] = schemaOf<std::decay_t<decltype(f.get(std::declval<T&>()))>>()), ...);
        }, Fields<T>::list);
        return {{"type", "object"}, {"title", Fields<T>::title}, {"properties", props}};
    }
    static std::vector<std::string> fieldNames() {
        std::vector<std::string> out;
        std::apply([&](const auto&... f) { (out.push_back(f.name), ...); }, Fields<T>::list);
        return out;
    }
    static bool hasField(const std::string& key) {
        bool found = false;
        std::apply([&](const auto&... f) { ((found = found || key == f.name), ...); }, Fields<T>::list);
        return found;
    }
};

}
