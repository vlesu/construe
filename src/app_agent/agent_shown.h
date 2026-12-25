// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_net/server.h"

#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <utility>

namespace construe::app {

class AgentAccess;

class AgentShownWindow : public api_net::Window {
public:
    explicit AgentShownWindow(AgentAccess& access);
    ~AgentShownWindow() override;
    Json messages(const std::string& document) override;
    Status dismiss(const std::string& document, int id) override;
    Json takeNew(const std::string& document) override;
    void agentChanged(const std::string& document, const std::string& method, uint64_t revision) override;

private:
    std::pair<std::string, std::string> sourceOf(const void* window);
    AgentAccess& access_;
    int listener_ = 0;
    std::mutex mu_;
    std::map<std::string, std::pair<uint64_t, std::string>> lastAgent_;
    std::deque<std::pair<const void*, Json>> fresh_;
};

}
