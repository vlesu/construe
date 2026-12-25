// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_exchange_brep/library_recognize.h"

#include "rec/congruence.h"

namespace construe::api_exchange_brep {

LibraryRecognizer::LibraryRecognizer(const kernel::Kernel& k, std::shared_ptr<const library::Catalog> catalog,
                                     library::StandardFilter standards)
    : k_(k), candidates_(k, std::move(catalog), standards) {}

std::optional<LibraryMatch> LibraryRecognizer::match(const kernel::Shape& s, const Cancel* cancel) {
    if (candidates_.empty()) return std::nullopt;
    const auto ext = candidates_.extents(s);
    if (!ext) return std::nullopt;
    for (const auto& c : candidates_.rows(ext->first, ext->second)) {
        if (cancel && cancel->isRequested()) return std::nullopt;
        const kernel::Shape* body = candidates_.rowBody(*c.package, c.row, cancel);
        if (!body) continue;
        if (auto m = rec::congruentMotion(k_, *body, s)) return LibraryMatch{c.package->description.id, c.row, *m};
    }
    return std::nullopt;
}

}
