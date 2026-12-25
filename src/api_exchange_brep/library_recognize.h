// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_exchange_brep/brep.h"
#include "api_library/library_recognize.h"
#include "base_error/cancel.h"
#include "kernel/kernel_fwd.h"
#include "kernel/shape.h"
#include "library/catalog.h"
#include "library/standards.h"

#include <memory>
#include <optional>

namespace construe::api_exchange_brep {

class LibraryRecognizer {
public:
    LibraryRecognizer(const kernel::Kernel& k, std::shared_ptr<const library::Catalog> catalog, library::StandardFilter standards = {});
    std::optional<LibraryMatch> match(const kernel::Shape& s, const Cancel* cancel = nullptr);

private:
    const kernel::Kernel& k_;
    api_library::LibraryCandidates candidates_;
};

}
