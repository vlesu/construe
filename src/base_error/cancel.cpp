// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "base_error/cancel.h"

namespace construe {

bool Cancel::isRequested() const {
    return requested.load(std::memory_order_relaxed) || (parent && parent->isRequested()) ||
           (deadline && std::chrono::steady_clock::now() >= *deadline);
}

bool cancelled(const Cancel* c) { return c && c->isRequested(); }

void reportProgress(const Cancel* c, int done, int total) {
    if (!c) return;
    c->total.store(total, std::memory_order_relaxed);
    c->done.store(done, std::memory_order_relaxed);
}

}
