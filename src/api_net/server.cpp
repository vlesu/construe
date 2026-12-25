// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_net/server.h"

#include "api_net/server_impl.h"
#include "api_net/session_ops.h"

#include <mutex>
#include <utility>

namespace construe::api_net {

Host::~Host() = default;

Window::~Window() = default;

namespace {
std::mutex g_windowMu;
Window* g_window = nullptr;
}

void setWindow(Window* window) {
    std::lock_guard lk(g_windowMu);
    g_window = window;
}

Window* currentWindow() {
    std::lock_guard lk(g_windowMu);
    return g_window;
}
Json Host::selection(const std::string&) { return Json::array(); }
Json Host::humanLog(const std::string&, std::optional<double>, size_t) { return Json::array(); }
Result<Json> Host::render(const std::string&, const Json&) { return Error("AGENT_NO_RENDER"); }
bool Host::rendersAnyThread() const { return false; }
Result<Json> Host::renderOf(api::Session&, const Json&) { return Error("AGENT_NO_RENDER"); }
Host::Access Host::access(const ClientInfo&, const std::string&, const std::string&) { return Access::Allowed; }
void Host::askAccess(int, const ClientInfo&, const std::string&, const std::string&) {}
void Host::clientsChanged() {}
void Host::clientGreeted(const ClientInfo&) {}
Json Host::instance() { return Json{{"pid", 0}, {"version", ""}}; }
Result<std::string> Host::openDocument(const std::optional<std::string>&) {
    return Error("AGENT_UNSUPPORTED").with("request", std::string("agent.new"));
}
Status Host::closeDocument(const std::string&) { return Error("AGENT_UNSUPPORTED").with("request", std::string("agent.close")); }
void Host::documentSaved(const std::string&) {}
Status Host::quit() { return Error("AGENT_UNSUPPORTED").with("request", std::string("agent.quit")); }
Status Host::answerAccess(const std::string&, const std::string&) {
    return Error("AGENT_UNSUPPORTED").with("request", std::string("agent.answerAccess"));
}
Json Host::reportFiles(const std::string&, bool) { return Json::array(); }

struct Server::Impl : api::net::ServerImpl {
    using ServerImpl::ServerImpl;
};

Server::Server(api::Session& session, std::string key) : impl_(std::make_unique<Impl>(session, std::move(key))) {}
Server::Server(Host& host, std::string key) : impl_(std::make_unique<Impl>(host, std::move(key))) {}
Server::~Server() { api::net::forgetWindowState(static_cast<const api::net::ServerImpl*>(impl_.get())); }

std::vector<Outgoing> Server::connect(int connection) { return impl_->connect(connection); }
std::vector<Outgoing> Server::receive(int connection, const std::string& line) { return impl_->receive(connection, line); }
void Server::disconnect(int connection) { impl_->disconnect(connection); }
std::vector<Outgoing> Server::sync() { return impl_->sync(); }
std::vector<Outgoing> Server::poll() { return impl_->poll(); }
bool Server::waiting() const { return impl_->waiting(); }
std::vector<Outgoing> Server::accessDecided(int ticket, bool allowed, const std::string& decision) {
    return impl_->accessDecided(ticket, allowed, decision);
}
std::vector<Outgoing> Server::accessRecheck(int ticket) { return impl_->accessRecheck(ticket); }
std::vector<Outgoing> Server::automaticEdit(const std::string& document, const Json& edit) { return impl_->automaticEdit(document, edit); }
bool Server::waitIdle(int timeoutMs) { return impl_->waitIdle(timeoutMs); }
void Server::setBlockLimit(int ms) { impl_->setBlockLimit(ms); }
int Server::blockLimit() const { return impl_->blockLimit(); }
void Server::setCallDelayForTest(int ms) { impl_->setCallDelayForTest(ms); }
std::vector<Server::Running> Server::running() const { return impl_->running(); }
std::vector<Outgoing> Server::cancelRunning(int call) { return impl_->cancelRunning(call); }
size_t Server::connections() const { return impl_->connections(); }
std::vector<ClientInfo> Server::clients() const { return impl_->clients(); }
std::vector<DocumentEntry> Server::documents() { return impl_->documents(); }
const std::string& Server::key() const { return impl_->key(); }
Json Server::connectionInfo(int port, long long pid) const { return impl_->connectionInfo(port, pid); }
bool Server::canUndoAgent(const std::string& document) const { return impl_->canUndoAgent(document); }
Result<Json> Server::undoAgent(const std::string& document) { return impl_->undoAgent(document); }
std::string Server::newKey() { return api::net::ServerImpl::newKey(); }

Status adoptMirrorStep(api::Session& s, api::Session& mirror, const std::string& labelKey) {
    return api::net::session::adoptStepOf(s, mirror, labelKey, {});
}

}
