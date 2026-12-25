// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_agent/api_server.h"

#include "api/core.h"
#include "api_net/server.h"
#include "app_service/problem_report.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QSaveFile>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include <algorithm>
#include <chrono>
#include <map>
#include <optional>
#include <thread>

namespace construe::app {

namespace {
constexpr int POLL_MS = 50;
constexpr size_t AGENT_COMMAND_PARSE_LIMIT = size_t(1) << 20;

QString str(const std::string& s) { return QString::fromStdString(s); }

std::optional<FailureAgent> commandOf(const std::vector<api_net::ClientInfo>& clients, int connection, const std::string& line) {
    const auto c = std::find_if(clients.begin(), clients.end(), [connection](const api_net::ClientInfo& i) { return i.connection == connection; });
    if (c == clients.end()) return std::nullopt;
    FailureAgent a;
    a.client = str(c->client);
    a.clientId = str(c->clientId);
    a.bridgeSession = str(c->bridgeSession);
    if (line.size() <= AGENT_COMMAND_PARSE_LIMIT) {
        const Json j = Json::parse(line, nullptr, false);
        if (j.is_object() && j.value("method", Json()).is_string()) a.command = str(j["method"].get<std::string>());
        if (j.is_object() && j.value("params", Json()).is_object() && j["params"].value("calls", Json()).is_array())
            for (const auto& call : j["params"]["calls"])
                if (call.is_object() && call.value("method", Json()).is_string()) a.package << str(call["method"].get<std::string>());
    } else if (const size_t k = line.find("\"method\""); k != std::string::npos) {
        const size_t open = line.find('"', line.find(':', k) + 1);
        const size_t close = open == std::string::npos ? open : line.find('"', open + 1);
        if (close != std::string::npos) a.command = str(line.substr(open + 1, close - open - 1));
    }
    return a;
}

struct TestHold {
    std::string method;
    int ms = 0;
};
TestHold& testHold() {
    static TestHold h;
    return h;
}

using Revisions = std::map<api::Session*, uint64_t>;
Revisions revisionsOf(api_net::Server& proto) {
    Revisions r;
    for (const auto& d : proto.documents())
        if (d.session) r[d.session] = api::core(*d.session).revision();
    return r;
}

void noteChangedBy(api_net::Server& proto, const Revisions& before, const FailureAgent& a) {
    for (const auto& d : proto.documents()) {
        if (!d.session) continue;
        const uint64_t now = api::core(*d.session).revision();
        const auto it = before.find(d.session);
        if (it == before.end() || it->second != now) noteAgentRevision(quintptr(d.session), now, a);
    }
}

std::map<std::pair<const void*, int>, FailureAgent>& lastCommands() {
    static std::map<std::pair<const void*, int>, FailureAgent> m;
    return m;
}

class AgentCommandScope {
public:
    explicit AgentCommandScope(const std::optional<FailureAgent>& a) : on_(a.has_value()) {
        if (on_) beginAgentCommand(*a);
    }
    ~AgentCommandScope() {
        if (on_) endAgentCommand();
    }
    AgentCommandScope(const AgentCommandScope&) = delete;
    AgentCommandScope& operator=(const AgentCommandScope&) = delete;

private:
    bool on_;
};

}

ApiServer::ApiServer(api::Session& session, QObject* parent)
    : QObject(parent), proto_(std::make_unique<api_net::Server>(session, api_net::Server::newKey())) {
    proto_->setBlockLimit(api_net::UI_BLOCK_LIMIT_MS);
}

ApiServer::ApiServer(api_net::Host& host, QObject* parent)
    : QObject(parent), proto_(std::make_unique<api_net::Server>(host, api_net::Server::newKey())) {
    proto_->setBlockLimit(api_net::UI_BLOCK_LIMIT_MS);
}

ApiServer::~ApiServer() {
    for (auto it = lastCommands().begin(); it != lastCommands().end();) it = it->first.first == this ? lastCommands().erase(it) : std::next(it);
    for (auto& [id, s] : sockets_) {
        s->disconnect(this);
        s->abort();
    }
    if (!file_.isEmpty()) QFile::remove(file_);
}

bool ApiServer::start(const QString& dir, QString* error) {
    server_ = new QTcpServer(this);
    if (!server_->listen(QHostAddress::LocalHost, 0)) {
        if (error) *error = server_->errorString();
        return false;
    }
    connect(server_, &QTcpServer::newConnection, this, &ApiServer::accept);
    QDir().mkpath(dir);
    const QString path = QDir(dir).filePath(QString("api-server-%1.json").arg(QCoreApplication::applicationPid()));
    QSaveFile f(path);
    const std::string text = proto_->connectionInfo(server_->serverPort(), QCoreApplication::applicationPid()).dump(1) + "\n";
    if (!f.open(QIODevice::WriteOnly) || f.write(text.data(), qint64(text.size())) != qint64(text.size()) || !f.commit()) {
        if (error) *error = f.errorString();
        server_->close();
        return false;
    }
    file_ = path;
    timer_ = new QTimer(this);
    connect(timer_, &QTimer::timeout, this, &ApiServer::poll);
    timer_->start(POLL_MS);
    return true;
}

void ApiServer::sync() { write(proto_->sync()); }

void ApiServer::poll() {
    if (!proto_->waiting()) return;
    const Revisions before = revisionsOf(*proto_);
    const auto out = proto_->poll();
    for (const auto& o : out) {
        const auto it = lastCommands().find({this, o.connection});
        if (!o.line.empty() && it != lastCommands().end()) {
            noteChangedBy(*proto_, before, it->second);
            break;
        }
    }
    write(out);
}

void ApiServer::accessDecided(int ticket, bool allowed, const std::string& decision) { write(proto_->accessDecided(ticket, allowed, decision)); }

void ApiServer::accessRecheck(int ticket) { write(proto_->accessRecheck(ticket)); }

void ApiServer::setHoldForTest(const std::string& method, int ms) { holdForTest(method, ms); }

void ApiServer::holdForTest(const std::string& method, int ms) { testHold() = {method, ms}; }

void ApiServer::automaticEdit(const std::string& document, const Json& edit) { write(proto_->automaticEdit(document, edit)); }

std::vector<api_net::ClientInfo> ApiServer::clients() const { return proto_->clients(); }

std::vector<api_net::Server::Running> ApiServer::running() const { return proto_->running(); }

void ApiServer::cancelRunning(int call) { write(proto_->cancelRunning(call)); }

void ApiServer::setCallDelayForTest(int ms) { proto_->setCallDelayForTest(ms); }

bool ApiServer::canUndoAgent(const std::string& document) const { return proto_->canUndoAgent(document); }

bool ApiServer::undoAgent(const std::string& document) {
    const bool ok = bool(proto_->undoAgent(document));
    write(proto_->sync());
    return ok;
}

void ApiServer::accept() {
    while (QTcpSocket* s = server_->nextPendingConnection()) {
        const int id = ++next_;
        sockets_[id] = s;
        connect(s, &QTcpSocket::readyRead, this, [this, s] { read(s); });
        connect(s, &QTcpSocket::disconnected, this, [this, s, id] {
            proto_->disconnect(id);
            lastCommands().erase({this, id});
            sockets_.erase(id);
            buffers_.erase(s);
            s->deleteLater();
        });
        write(proto_->connect(id));
    }
}

void ApiServer::read(QTcpSocket* socket) {
    int id = 0;
    for (const auto& [k, s] : sockets_)
        if (s == socket) id = k;
    if (!id) return;
    QByteArray& buf = buffers_[socket];
    buf += socket->readAll();
    for (;;) {
        const qsizetype nl = buf.indexOf('\n');
        if (nl < 0) {
            if (size_t(buf.size()) > api_net::MAX_MESSAGE_BYTES) {
                buf.clear();
                socket->abort();
            }
            return;
        }
        const std::string line = buf.left(nl).toStdString();
        buf.remove(0, nl + 1);
        std::vector<api_net::Outgoing> out;
        {
            const auto command = commandOf(proto_->clients(), id, line);
            const AgentCommandScope scope(command);
            if (const TestHold& hold = testHold(); hold.ms > 0 && command && command->command.toStdString() == hold.method)
                std::this_thread::sleep_for(std::chrono::milliseconds(hold.ms));
            const Revisions before = command ? revisionsOf(*proto_) : Revisions{};
            out = proto_->receive(id, line);
            if (command) {
                lastCommands()[{this, id}] = *command;
                noteChangedBy(*proto_, before, *command);
            }
        }
        write(out);
        if (!sockets_.count(id)) return;
    }
}

void ApiServer::write(const std::vector<api_net::Outgoing>& out) {
    for (const auto& o : out) {
        auto it = sockets_.find(o.connection);
        if (it == sockets_.end()) continue;
        if (!o.line.empty()) {
            it->second->write(o.line.data(), qint64(o.line.size()));
            it->second->write("\n", 1);
            it->second->flush();
        }
        if (o.close) it->second->disconnectFromHost();
    }
}

}
