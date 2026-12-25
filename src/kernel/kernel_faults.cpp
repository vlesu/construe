// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel/kernel_faults.h"

#include <atomic>
#include <cstdio>
#include <memory>
#include <mutex>

namespace construe::kernel {

namespace {

std::mutex g_mu;
std::shared_ptr<const HardwareFaultListener> g_listener;
std::string g_injected;
std::atomic<bool> g_anyInjected{false};
std::atomic<unsigned> g_count{0};

}

void setHardwareFaultListener(HardwareFaultListener f) {
    std::lock_guard<std::mutex> lock(g_mu);
    g_listener = f ? std::make_shared<const HardwareFaultListener>(std::move(f)) : nullptr;
}

unsigned hardwareFaultCount() { return g_count.load(); }

void injectHardwareFaultForTest(const std::string& entry) {
    std::lock_guard<std::mutex> lock(g_mu);
    g_injected = entry;
    g_anyInjected = !entry.empty();
}

bool takeInjectedFault(const char* entry) {
    if (!g_anyInjected.load(std::memory_order_relaxed)) return false;
    std::lock_guard<std::mutex> lock(g_mu);
    if (g_injected.empty() || g_injected != entry) return false;
    g_injected.clear();
    g_anyInjected = false;
    return true;
}

void noteHardwareFault(const char* entry, const std::string& detail) {
    ++g_count;
    std::shared_ptr<const HardwareFaultListener> f;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        f = g_listener;
    }
    if (f) (*f)(entry, detail);
    else std::fprintf(stderr, "kernel hardware fault: %s: %s\n", entry, detail.c_str());
}

}
