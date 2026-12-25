// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_net/server.h"
#include "base_json/json.h"

#include <QByteArray>
#include <QObject>
#include <QString>

#include <map>
#include <memory>
#include <string>
#include <vector>

class QTcpServer;
class QTcpSocket;
class QTimer;

namespace construe::api {
class Session;
}

namespace construe::app {

class ApiServer : public QObject {
    Q_OBJECT
public:
    ApiServer(api::Session& session, QObject* parent = nullptr);
    ApiServer(api_net::Host& host, QObject* parent = nullptr);
    ~ApiServer() override;

    bool start(const QString& dir, QString* error = nullptr);
    QString connectionFile() const { return file_; }
    void sync();
    void accessDecided(int ticket, bool allowed, const std::string& decision = {});
    void accessRecheck(int ticket);
    void automaticEdit(const std::string& document, const Json& edit);
    std::vector<api_net::ClientInfo> clients() const;
    std::vector<api_net::Server::Running> running() const;
    void cancelRunning(int call);
    void setCallDelayForTest(int ms);
    void setHoldForTest(const std::string& method, int ms);
    static void holdForTest(const std::string& method, int ms);
    bool canUndoAgent(const std::string& document) const;
    bool undoAgent(const std::string& document);

private:
    void accept();
    void read(QTcpSocket* socket);
    void write(const std::vector<api_net::Outgoing>& out);
    void poll();

    std::unique_ptr<api_net::Server> proto_;
    QTcpServer* server_ = nullptr;
    QTimer* timer_ = nullptr;
    std::map<int, QTcpSocket*> sockets_;
    std::map<QTcpSocket*, QByteArray> buffers_;
    QString file_;
    int next_ = 0;
};

}
