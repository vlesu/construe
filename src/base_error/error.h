// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/base_error_export.h"

#include <cassert>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace construe {

using ParamValue = std::variant<std::string, double, std::vector<std::string>>;

struct CONSTRUE_BASE_ERROR_API Error {
    std::string code;
    std::map<std::string, ParamValue> params;
    std::optional<std::string> path;

    Error() = default;
    explicit Error(std::string c);

    Error& with(const std::string& key, ParamValue value);
    Error& withObject(const std::string& id);
    Error& at(std::string jsonPointer);

    const std::string* stringParam(const std::string& key) const;
    std::optional<double> numberParam(const std::string& key) const;
};

template <typename T>
class Result {
public:
    Result(T value) : data_(std::move(value)) {}
    Result(Error error) : data_(std::move(error)) {}

    bool ok() const { return std::holds_alternative<T>(data_); }
    explicit operator bool() const { return ok(); }

    T& value() {
        assert(ok());
        return std::get<T>(data_);
    }
    const T& value() const {
        assert(ok());
        return std::get<T>(data_);
    }
    T& operator*() { return value(); }
    const T& operator*() const { return value(); }
    T* operator->() { return &value(); }
    const T* operator->() const { return &value(); }

    const Error& error() const {
        assert(!ok());
        return std::get<Error>(data_);
    }

private:
    std::variant<T, Error> data_;
};

struct Unit {};
using Status = Result<Unit>;
CONSTRUE_BASE_ERROR_API Status okStatus();

}
