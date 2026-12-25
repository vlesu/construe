// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_mcp/mcp_bridge.h"
#include "api_mcp/recording.h"

#include "api_mcp/bridge.h"
#include "api_mcp/record.h"

#include <utility>

namespace construe::api_mcp {

struct Bridge::Impl {
    BridgeCore bridge;
};

Bridge::Bridge(std::string clientId, std::string version, std::string session)
    : impl_(std::make_unique<Impl>(Impl{BridgeCore(std::move(clientId), std::move(version), std::move(session))})) {}
Bridge::Bridge(Bridge&& other) noexcept = default;
Bridge& Bridge::operator=(Bridge&& other) noexcept = default;
Bridge::~Bridge() = default;

void Bridge::setPrograms(std::vector<Program> programs) { impl_->bridge.setPrograms(std::move(programs)); }
std::vector<Out> Bridge::fromClient(const std::string& line, std::int64_t nowMs) {
    return impl_->bridge.fromClient(line, nowMs);
}
std::vector<Out> Bridge::fromServer(long long pid, const std::string& line, std::int64_t nowMs) {
    return impl_->bridge.fromServer(pid, line, nowMs);
}
std::vector<Out> Bridge::connected(long long pid, bool ok, const std::string& error, std::int64_t nowMs) {
    return impl_->bridge.connected(pid, ok, error, nowMs);
}
std::vector<Out> Bridge::disconnected(long long pid, std::int64_t nowMs) {
    return impl_->bridge.disconnected(pid, nowMs);
}
std::vector<Out> Bridge::tick(std::int64_t nowMs) { return impl_->bridge.tick(nowMs); }
std::vector<Out> Bridge::startFinished(bool ok, const std::string& error, std::int64_t nowMs, const Json& reportOffer) {
    return impl_->bridge.startFinished(ok, error, nowMs, reportOffer);
}
std::vector<Out> Bridge::exited(long long pid, bool ok, std::int64_t nowMs) {
    return impl_->bridge.exited(pid, ok, nowMs);
}
void Bridge::setReportOffers(const Json& offers) { impl_->bridge.setReportOffers(offers); }
std::vector<Out> Bridge::reportFinished(const Json& id, const Json& answer, bool sent, std::int64_t nowMs) {
    return impl_->bridge.reportFinished(id, answer, sent, nowMs);
}
std::string Bridge::clientName() const { return impl_->bridge.clientName(); }
std::string Bridge::session() const { return impl_->bridge.session(); }
void Bridge::startRecording(const std::string& file, const std::string& title, const std::string& work) {
    impl_->bridge.startRecording(file, title, work);
}
void Bridge::stopRecording() { impl_->bridge.stopRecording(); }
Json Bridge::recording() const { return impl_->bridge.recorder().recording(); }
Json Bridge::reportRecording() const { return impl_->bridge.reportRecorder().recording(); }

struct Replayer::Impl {
    ReplayCore replayer;
};

Replayer::Replayer(Json recording, std::string work)
    : impl_(std::make_unique<Impl>(Impl{ReplayCore(std::move(recording), std::move(work))})) {}
Replayer::Replayer(Replayer&& other) noexcept = default;
Replayer& Replayer::operator=(Replayer&& other) noexcept = default;
Replayer::~Replayer() = default;

Replayer::Step Replayer::next(std::int64_t nowMs) { return impl_->replayer.next(nowMs); }
void Replayer::fromBridge(const std::string& line, std::int64_t nowMs) { impl_->replayer.fromBridge(line, nowMs); }
void Replayer::decided(bool ok, const std::string& detail, std::int64_t nowMs) {
    impl_->replayer.decided(ok, detail, nowMs);
}
bool Replayer::done() const { return impl_->replayer.done(); }
bool Replayer::passed() const { return impl_->replayer.passed(); }
std::optional<Divergence> Replayer::divergence() const { return impl_->replayer.divergence(); }
int Replayer::calls() const { return impl_->replayer.calls(); }
std::string Replayer::report() const { return impl_->replayer.report(); }

}
