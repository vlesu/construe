// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_agent/agent_host.h"
#include "app_agent/agent_shown.h"

#include "api/core.h"
#include "app_agent/agent_render.h"
#include "app_agent/agent_report.h"
#include "app_agent/agent_settings_widget.h"
#include "app_agent/program_hooks.h"
#include "app_agent/api_server.h"
#include "app_widgets/app_settings_api.h"
#include "app_widgets/command_registry.h"
#include "app_view/foreground.h"
#include "app_widgets/messages.h"
#include "app_widgets/session_log_api.h"
#include "app_widgets/theme.h"
#include "api_net/queries.h"
#include "base_util/base64.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCoreApplication>
#include <QTimer>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>

namespace construe::app {

namespace {

using Json = construe::Json;

}

}

std::string construe::app_agent::nextAgentDocumentId() {
    static int counter = 0;
    return "d" + std::to_string(++counter);
}

namespace construe::app {

bool grantAgentFolder(const QString& value) {
    QString client, folder = value;
    const int eq = value.indexOf('=');
    if (eq == 32 && value.left(eq).contains(QRegularExpression("^[0-9a-f]{32}$"))) client = value.left(eq), folder = value.mid(eq + 1);
    return AgentAccess::shared().grantFolder(QFileInfo(folder).absoluteFilePath().toStdString(), client.toStdString());
}

std::string agentClientKey(const api_net::ClientInfo& client) { return client.clientId.empty() ? client.session : client.clientId; }

namespace {

std::string folderOf(const std::string& path) { return QFileInfo(QString::fromStdString(path)).absolutePath().toStdString(); }

}

std::string agentKindName(int k) {
    static const char* const kinds[] = {"none", "face", "edge", "plane", "vertex", "origin", "axis", "region", "weld", "sketchEntity"};
    return k >= 0 && k < 10 ? kinds[k] : "none";
}

AgentAccess::AgentAccess() = default;
AgentAccess::~AgentAccess() = default;

AgentAccess& AgentAccess::shared() {
    static AgentAccess* a = [] {
        auto* access = new AgentAccess();
        static AgentShownWindow* shown = new AgentShownWindow(*access);
        api_net::setWindow(shown);
        return access;
    }();
    return *a;
}

void AgentAccess::add(AgentDocument* d) {
    if (std::find(docs_.begin(), docs_.end(), d) == docs_.end()) docs_.push_back(d);
}

void AgentAccess::remove(AgentDocument* d) {
    std::erase(docs_, d);
    if (docs_.empty()) stop();
    else sync();
}

AgentDocument* AgentAccess::find(const std::string& id) const {
    for (auto* d : docs_)
        if (d->agentDocumentId() == id) return d;
    return nullptr;
}

QWidget* AgentAccess::windowOf(const std::string& document) const {
    AgentDocument* d = find(document);
    return d ? d->agentWindow() : nullptr;
}

api::Session* AgentAccess::sessionOf(const std::string& document) const {
    AgentDocument* d = find(document);
    return d ? &d->agentSession() : nullptr;
}

std::string AgentAccess::documentOfWindow(const QWidget* window) const {
    for (auto* d : docs_)
        if (window && d->agentWindow() == window) return d->agentDocumentId();
    return {};
}

void registerAgentInterfaceWords() {
    std::map<std::string, std::vector<std::string>> words;
    for (const auto& [object, names] : commandCatalogLinks()) {
        const CommandSpec* c = commandSpec(object);
        if (!c || !*c->title) continue;
        std::vector<std::string> titles;
        for (const QString& w : commandSearchWords(*c)) titles.push_back(w.toStdString());
        for (const auto& name : QString::fromUtf8(names).split(' ', Qt::SkipEmptyParts)) {
            auto& list = words[name.toStdString()];
            list.insert(list.end(), titles.begin(), titles.end());
        }
    }
    api_net::setInterfaceWords(std::move(words));
}

bool AgentAccess::start(const QString& dataDir, QString* error) {
    registerAgentInterfaceWords();
    if (server_ && QFileInfo(server_->connectionFile()).absolutePath() == QFileInfo(dataDir + "/x").absolutePath()) return true;
    stop();
    auto s = std::make_unique<ApiServer>(*this);
    s->setCallDelayForTest(callDelayMs_);
    if (!s->start(dataDir, error)) return false;
    server_ = std::move(s);
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this] { stop(); });
    return true;
}

void AgentAccess::stop() {
    server_.reset();
    emit agentsChanged();
}

QString AgentAccess::connectionFile() const { return server_ ? server_->connectionFile() : QString(); }

void AgentAccess::sync() {
    if (server_) server_->sync();
}

void AgentAccess::automaticEdit(api::Session& session, const Json& edit) {
    if (!server_) return;
    for (auto* d : docs_)
        if (&d->agentSession() == &session) server_->automaticEdit(d->agentDocumentId(), edit);
}

void AgentAccess::allowFolderForAll(const std::string& folder) { allowAll_.push_back(folder); }

bool AgentAccess::grantFolder(const std::string& folder, const std::string& clientId, const std::string& client) {
    const QFileInfo f(QString::fromStdString(folder));
    if (!f.isDir()) return false;
    AgentPermissions p = permissions();
    p.add({clientId.empty() ? std::string("*") : clientId, client, AgentPermissions::normalized(f.absoluteFilePath().toStdString()), true});
    setPermissions(p);
    return true;
}

AgentPermissions AgentAccess::permissions() const {
    try {
        return AgentPermissions::fromJson(Json::parse(app_widgets::AppSettings::shared(testMode_).record("agents/permissions").toStdString()));
    } catch (...) {
        return {};
    }
}

void AgentAccess::setPermissions(const AgentPermissions& p) {
    app_widgets::AppSettings::shared(testMode_).setRecord("agents/permissions", QString::fromStdString(p.toJson().dump()));
}

std::vector<api_net::ClientInfo> AgentAccess::clients() const { return server_ ? server_->clients() : std::vector<api_net::ClientInfo>{}; }

std::vector<api_net::Server::Running> AgentAccess::longCommands() const {
    return server_ ? server_->running() : std::vector<api_net::Server::Running>{};
}

bool AgentAccess::runningOn(const std::string& document) const {
    for (const auto& r : longCommands())
        if (r.document == document) return true;
    return false;
}

void AgentAccess::cancelRunning(int call) {
    if (server_) server_->cancelRunning(call);
}

void AgentAccess::setCallDelayForTest(int ms) {
    callDelayMs_ = ms;
    if (server_) server_->setCallDelayForTest(ms);
}

void AgentAccess::setHoldForTest(const std::string& method, int ms) { ApiServer::holdForTest(method, ms); }

bool AgentAccess::canUndoAgent(const std::string& document) const { return server_ && server_->canUndoAgent(document); }

bool AgentAccess::undoAgent(const std::string& document) { return server_ && server_->undoAgent(document); }

std::vector<api_net::DocumentEntry> AgentAccess::documents() {
    std::vector<api_net::DocumentEntry> out;
    for (auto* d : docs_) out.push_back({d->agentDocumentId(), &d->agentSession(), d->agentGeneration(), d->agentTitle()});
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        return a.id.size() != b.id.size() ? a.id.size() < b.id.size() : a.id < b.id;
    });
    return out;
}

Json AgentAccess::selection(const std::string& document) {
    const auto* d = find(document);
    return d ? d->agentSelection() : Json::array();
}

Json AgentAccess::humanLog(const std::string& document, std::optional<double> seconds, size_t limit) {
    const auto* d = find(document);
    return d ? d->agentHumanLog(seconds, limit) : Json::array();
}

Result<Json> AgentAccess::render(const std::string& document, const Json& params) {
    auto* d = find(document);
    if (!d) return Error("AGENT_NO_DOCUMENT").with("document", document);
    return renderForAgent(d->agentSession(), params);
}

Result<Json> AgentAccess::renderOf(api::Session& session, const Json& params) {
    const auto colors = themeReading();
    return renderForAgent(session, params);
}

AgentAccess::Access AgentAccess::access(const api_net::ClientInfo& client, const std::string& path, const std::string& document) {
    auto* d = find(document);
    const Access ask = d && d->agentWindow() ? Access::Ask : Access::Denied;
    if (path.empty()) return Access::Allowed;
    AgentPermissions p = permissions();
    for (const auto& f : allowAll_) p.add({"*", "", f, true});
    for (const auto& [conn, e] : connAllowed_)
        if (conn == client.connection) p.add({"*", e.client, e.path, e.folder});
    if (p.allows(client.clientId, path)) return Access::Allowed;
    return ask;
}

void AgentAccess::askAccess(int ticket, const api_net::ClientInfo& client, const std::string& path, const std::string& document) {
    if (setupOpen(agentClientKey(client))) {
        setupTickets_[agentClientKey(client)].push_back(ticket);
        return;
    }
    const std::string key = folderOf(path);
    auto it = questions_.find(key);
    if (it != questions_.end()) {
        it->second.tickets.push_back(ticket);
        return;
    }
    questions_[key] = Question{{ticket}, client, path, document};
    showQuestion(key);
}

void AgentAccess::showQuestion(const std::string& key) {
    const Question& q = questions_.at(key);
    auto* d = find(q.document);
    QWidget* parent = d ? d->agentWindow() : nullptr;
    const QString client = QString::fromStdString(q.client.client);
    const QString msg = ::construe::app::text("ui.agent.accessText", {{"client", client}, {"file", QString::fromStdString(q.path)},
                                                                      {"folder", QString::fromStdString(key)}});
    auto* box = new QDialog(parent, Qt::Dialog);
    box->setObjectName("agentAccessDialog");
    box->setWindowTitle(txt("ui.agent.accessTitle"));
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setModal(false);
    auto* layout = new QVBoxLayout(box);
    auto* label = new QLabel(msg);
    label->setWordWrap(true);
    layout->addWidget(label);
    auto* buttons = new QDialogButtonBox;
    auto* file = buttons->addButton(txt("ui.agent.allowFile"), QDialogButtonBox::AcceptRole);
    file->setObjectName("agentAllowFile");
    auto* folder = buttons->addButton(txt("ui.agent.allowFolder"), QDialogButtonBox::AcceptRole);
    folder->setObjectName("agentAllowFolder");
    auto* deny = buttons->addButton(txt("ui.agent.deny"), QDialogButtonBox::RejectRole);
    deny->setObjectName("agentDeny");
    layout->addWidget(buttons);
    const std::string path = q.path, document = q.document;
    box->setProperty("agentQuestion", QString::fromStdString(key));
    connect(buttons, &QDialogButtonBox::clicked, this, [this, box, file, folder, path, document](QAbstractButton* b) {
        answer(path, document, b == file ? 1 : b == folder ? 2 : 0);
        box->close();
    });
    connect(box, &QDialog::rejected, this, [this, path, document] { answer(path, document, 0); });
    bringToFront(box);
    QApplication::alert(box);
    box->setProperty("agentAttention", true);
    emit accessAsked(QString::fromStdString(q.path));
}

void AgentAccess::answer(const std::string& path, const std::string& document, int decision) {
    (void)document;
    auto it = questions_.find(folderOf(path));
    if (it == questions_.end()) return;
    const Question q = it->second;
    questions_.erase(it);
    if (decision != 0) {
        const std::string canonical = AgentPermissions::normalized(q.path);
        const AgentPermission e{q.client.clientId, q.client.client, decision == 2 ? AgentPermissions::normalized(folderOf(canonical)) : canonical,
                                decision == 2};
        if (q.client.clientId.empty()) {
            connAllowed_.push_back({q.client.connection, e});
        } else {
            AgentPermissions p = permissions();
            p.add(e);
            setPermissions(p);
        }
    }
    if (server_)
        for (int t : q.tickets) server_->accessDecided(t, decision != 0, decision == 1 ? "allowFile" : decision == 2 ? "allowFolder" : "deny");
}

Status AgentAccess::answerAccess(const std::string& path, const std::string& decision) {
    if (!testMode_) return Error("AGENT_UNSUPPORTED").with("request", std::string("agent.answerAccess"));
    const std::string key = folderOf(AgentPermissions::normalized(path));
    std::string found;
    for (const auto& [folder, q] : questions_)
        if (folder == key || folderOf(AgentPermissions::normalized(q.path)) == key) found = folder;
    if (found.empty()) return Error("API_NOT_FOUND").with("path", path);
    const char* button = decision == "allowFile" ? "agentAllowFile" : decision == "allowFolder" ? "agentAllowFolder" : "agentDeny";
    QTimer::singleShot(0, this, [this, found, button] {
        for (QWidget* t : QApplication::topLevelWidgets())
            if (t->objectName() == "agentAccessDialog" && t->property("agentQuestion").toString().toStdString() == found)
                if (auto* b = t->findChild<QAbstractButton*>(button)) {
                    b->click();
                    return;
                }
        const auto q = questions_.find(found);
        if (q != questions_.end()) answer(q->second.path, q->second.document, std::string(button) == "agentAllowFile" ? 1 : std::string(button) == "agentAllowFolder" ? 2 : 0);
    });
    return okStatus();
}

void AgentAccess::clientGreeted(const api_net::ClientInfo& client) {
    const std::string key = agentClientKey(client);
    if (setupShown_.count(key)) return;
    QWidget* window = nullptr;
    for (auto* d : docs_)
        if (!window) window = d->agentWindow();
    if (!window) return;
    if (!allowAll_.empty()) return;
    const AgentPermissions granted = permissions();
    for (const auto& e : granted.list())
        if (e.clientId == "*" || (!client.clientId.empty() && e.clientId == client.clientId)) return;
    for (const auto& [conn, e] : connAllowed_)
        if (conn == client.connection) return;
    setupShown_.insert(key);
    setups_.insert(key);
    auto* dialog = new AgentSetupDialog(testMode_, client, window);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::finished, this, [this, key] { setupClosed(key); });
    bringToFront(dialog);
    QApplication::alert(dialog);
    emit setupShown(QString::fromStdString(client.client));
}

void AgentAccess::setupClosed(const std::string& clientKey) {
    if (!setups_.erase(clientKey)) return;
    const std::vector<int> tickets = setupTickets_[clientKey];
    setupTickets_.erase(clientKey);
    if (server_)
        for (int t : tickets) server_->accessRecheck(t);
}

void AgentAccess::clientsChanged() { emit agentsChanged(); }

Result<std::string> AgentAccess::openDocument(const std::optional<std::string>& path) {
    if (!opener_) return Error("AGENT_UNSUPPORTED").with("request", std::string(path ? "agent.open" : "agent.new"));
    auto d = opener_(path);
    if (!d) return d.error();
    add(*d);
    return (*d)->agentDocumentId();
}

Status AgentAccess::closeDocument(const std::string& document) {
    auto* d = find(document);
    if (!d) return Error("AGENT_NO_DOCUMENT").with("document", document);
    d->agentClose();
    std::erase(docs_, d);
    return okStatus();
}

void AgentAccess::documentSaved(const std::string& document) {
    if (auto* d = find(document)) d->agentSaved();
}

Status AgentAccess::quit() {
    if (!quitter_) return Error("AGENT_UNSUPPORTED").with("request", std::string("agent.quit"));
    QTimer::singleShot(0, this, [q = quitter_] { q(); });
    return okStatus();
}

Json AgentAccess::reportFiles(const std::string& document, bool attachDocument) {
    Json out = Json::array();
    int attachments = 0;
    auto add = [&](const QString& name, const QByteArray& data, const char* part) {
        out.push_back(reportFileJson({name, data}, part));
        if (std::string(part) == "attachments") ++attachments;
    };
    if (const QString log = sessionLogPath(); !log.isEmpty()) {
        QFile f(log);
        if (f.open(QIODevice::ReadOnly)) add("construe.log", f.readAll(), "attachments");
    }
    if (const QByteArray trace = app_widgets::actionTrace().text(); !trace.isEmpty()) add("actions.log", trace, "attachments");
    AgentDocument* d = document.empty() ? nullptr : find(document);
    if (!d) return out;
    api::Session& s = d->agentSession();
    if (attachDocument) {
        const auto p = api::core(s).path();
        const QString path = p ? QFileInfo(QString::fromStdString(*p)).absoluteFilePath() : QString();
        const QString name = p ? QFileInfo(path).fileName() : QString("document.construe");
        const int room = REPORT_MAX_FILES - 2 - attachments;
        for (const auto& f : reportDocumentFiles(name, QByteArray::fromStdString(api::core(s).documentText()), path, room)) add(f.name, f.data, "attachments");
    }
    if (auto picture = renderForAgent(s, Json{{"view", "iso"}, {"size", {1024, 768}}}); picture && picture->value("png", Json()).is_string()) {
        if (const auto png = base64Decode((*picture)["png"].get<std::string>())) add("model.png", QByteArray::fromStdString(*png), "screenshots");
    }
    return out;
}

Json AgentAccess::instance() {
    return {{"pid", QCoreApplication::applicationPid()}, {"version", std::to_string(buildInfo().number)}, {"commit", buildInfo().commit}};
}

}
