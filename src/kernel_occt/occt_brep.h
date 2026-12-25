// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"

#include <TopoDS_Shape.hxx>

#include <string>

namespace construe::kernel::occt {

Result<std::string> brepWrite(const TopoDS_Shape& s);
Result<TopoDS_Shape> brepRead(const std::string& text);

}
