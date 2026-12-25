// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "base_error/log.h"

#include <cstdio>
#include <mutex>
#include <string>

namespace construe::log {

namespace {
std::mutex g_mutex;
Sink g_sink;
}

void setSink(Sink sink) {
    std::lock_guard lock(g_mutex);
    g_sink = std::move(sink);
}

void write(Level level, std::string_view message) {
    std::lock_guard lock(g_mutex);
    if (g_sink) {
        g_sink(level, message);
        return;
    }
    if (level >= Level::Warn) std::fprintf(stderr, "%.*s\n", static_cast<int>(message.size()), message.data());
}

void warn(std::string_view m) { write(Level::Warn, m); }
void error(std::string_view m) { write(Level::Error, m); }
void info(std::string_view m) { write(Level::Info, m); }

}
