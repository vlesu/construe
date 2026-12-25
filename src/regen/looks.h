// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "regen/part_queries.h"

#include "appearance/look.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"
#include "regen/assembly.h"
#include "regen/state.h"

#include <memory>
#include <optional>
#include <string>

namespace construe::regen {

appearance::BodyLook bodyLook(const doc::Element& el, const PartState& st, size_t bi, const appearance::Appearance* instance);

void addLookImages(appearance::Looks& out, const doc::Document& d, const appearance::Appearance& a);

}
