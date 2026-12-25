// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "kernel/kernel_export.h"

#include <memory>

namespace construe::kernel {

class Kernel;

}

template <>
struct CONSTRUE_KERNEL_API std::default_delete<construe::kernel::Kernel> {
    constexpr default_delete() noexcept = default;
    template <class U>
    default_delete(const std::default_delete<U>&) noexcept {}
    void operator()(construe::kernel::Kernel* k) const noexcept;
};
