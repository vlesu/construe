// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <tuple>
#include <string>
#include <vector>

namespace construe::naming {

inline constexpr double NAMING_ORDER_TOL = 1e-5;
inline constexpr double NAMING_MEASURE_REL_TOL = 1e-9;
inline constexpr int NAMING_VERSION = 2;

std::string copyBase(const std::string& featureId, const std::string& label, const std::string& base);

std::string mirrorBase(const std::string& featureId, const std::string& base);

std::string innerBase(const std::string& featureId, const std::string& base);

std::optional<std::string> outerBaseOfInner(const std::string& base);

std::vector<std::string> sectionCutBases(const std::string& sectionId, const std::vector<std::string>& bases, const std::vector<int>& origin);

std::vector<std::string> thickenBases(const std::string& featureId, const std::vector<std::optional<kernel::Origin::Kind>>& kinds);

inline bool isGeometricQuery(const ParsedName& p) { return p.set == "top" || p.set == "along" || p.set == "normal"; }

std::string format(const ParsedName& p);

}
