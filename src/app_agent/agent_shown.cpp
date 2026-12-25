// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_agent/agent_shown.h"

#include "app_agent/agent_host.h"

#include "api/core.h"
#include "app_widgets/messages.h"
#include "app_widgets/session_log_api.h"
#include "doc/model.h"
#include "regen/part_model.h"
#include "regen/results.h"

#include <QWidget>

namespace construe::app {

namespace {

constexpr size_t FRESH_MAX = 200;

Json messageJson(const ShownMessage& m) {
    Json j = {{"id", m.id},         {"channel", m.channel}, {"level", m.level},   {"text", m.text},
              {"source", m.source}, {"open", m.open},       {"posted", m.postedMs}};
    if (!m.title.empty()) j["title"] = m.title;
    if (!m.code.empty()) j["code"] = m.code;
    if (!m.feature.empty()) j["feature"] = m.feature;
    if (!m.element.empty()) j["element"] = m.element;
    if (!m.command.empty()) j["command"] = m.command;
    if (!m.open && m.closedMs) j["closed"] = m.closedMs;
    return j;
}

bool ofWindow(const ShownMessage& m, const void* window) { return m.window == window || m.window == nullptr; }

}

AgentShownWindow::AgentShownWindow(AgentAccess& access) : access_(access) {
    listener_ = addShownMessageListener([this](const ShownMessage& m) {
        if (m.level != "error" && m.level != "warning" && m.channel != "dialog") return;
        std::lock_guard lk(mu_);
        fresh_.push_back({m.window, messageJson(m)});
        while (fresh_.size() > FRESH_MAX) fresh_.pop_front();
    });
    setShownMessageSource([this](const void* window) { return sourceOf(window); });
}

AgentShownWindow::~AgentShownWindow() {
    removeShownMessageListener(listener_);
    setShownMessageSource(nullptr);
}

std::pair<std::string, std::string> AgentShownWindow::sourceOf(const void* window) {
    const std::string doc = access_.documentOfWindow(static_cast<const QWidget*>(window));
    api::Session* s = doc.empty() ? nullptr : access_.sessionOf(doc);
    if (!s) return {"person", ""};
    std::lock_guard lk(mu_);
    const auto it = lastAgent_.find(doc);
    if (it != lastAgent_.end() && it->second.first == api::core(*s).revision()) return {"agent", it->second.second};
    return {"person", ""};
}

Json AgentShownWindow::messages(const std::string& document) {
    const QWidget* window = access_.windowOf(document);
    Json list = Json::array();
    if (window)
        for (const auto& m : shownMessages())
            if (ofWindow(m, window)) list.push_back(messageJson(m));
    Json tree = Json::array();
    if (api::Session* s = access_.sessionOf(document))
        if (const auto r = api::core(*s).regenResult()) {
            const auto d = api::core(*s).document().document;
            for (const auto& f : d->active().features()) {
                const auto it = r->featureStatus.find(f->id());
                if (it == r->featureStatus.end() || it->second.messages.empty()) continue;
                const auto st = it->second.status;
                if (st != regen::FeatureStatus::Error && st != regen::FeatureStatus::Warning) continue;
                tree.push_back({{"feature", f->id()},
                                {"element", d->active().id()},
                                {"name", f->name()},
                                {"level", st == regen::FeatureStatus::Error ? "error" : "warning"},
                                {"code", it->second.messages.front().e.code},
                                {"text", errorText(it->second.messages.front().e, d.get()).toStdString()}});
            }
        }
    return {{"window", window != nullptr}, {"messages", list}, {"tree", tree}};
}

Status AgentShownWindow::dismiss(const std::string& document, int id) {
    const QWidget* window = access_.windowOf(document);
    for (const auto& m : shownMessages())
        if (m.id == id && m.open && window && m.window == window && closeShownMessage(id)) return okStatus();
    return Error("API_NOT_FOUND").with("id", std::to_string(id));
}

Json AgentShownWindow::takeNew(const std::string& document) {
    const QWidget* window = access_.windowOf(document);
    Json out = Json::array();
    std::lock_guard lk(mu_);
    for (auto it = fresh_.begin(); it != fresh_.end();)
        if (it->first == window || it->first == nullptr) {
            out.push_back(std::move(it->second));
            it = fresh_.erase(it);
        } else {
            ++it;
        }
    return out;
}

void AgentShownWindow::agentChanged(const std::string& document, const std::string& method, uint64_t revision) {
    std::lock_guard lk(mu_);
    lastAgent_[document] = {revision, method};
}

}
