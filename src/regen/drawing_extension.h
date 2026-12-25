// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"
#include "kernel/kernel_fwd.h"
#include "regen/assembly_model.h"
#include "regen/part_model.h"
#include "regen/regen_export.h"

#include <memory>

namespace construe::regen {

class CONSTRUE_REGEN_API DrawingModelContributor {
public:
    virtual ~DrawingModelContributor();
    virtual void contribute(const kernel::Kernel& k, const doc::Document& pd, const PartResult& pr, const LinkMap* links,
                            DrawingModel& m) const = 0;
};

CONSTRUE_REGEN_API void addDrawingModelContributor(std::shared_ptr<const DrawingModelContributor> c);
CONSTRUE_REGEN_API void removeDrawingModelContributor(const DrawingModelContributor* c);

}
