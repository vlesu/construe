// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_net/server_impl.h"

#include "api_net/session_ops.h"

#include "api/core.h"
#include "api/document_save.h"
#include "api/theme_host.h"
#include "api_catalog/client.h"
#include "api_mcp/agent_guide.h"
#include "api_mcp/answers.h"
#include "doc/model.h"
#include "base_util/base64.h"
#include "base_util/files.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <map>
#include <mutex>
#include <random>
#include <thread>

namespace construe::api::net {

namespace {

struct WindowState {
    std::map<std::string, Json> pending;
    std::string agentMethod;
};

std::mutex g_windowStatesMu;
std::map<const void*, WindowState>& windowStates() {
    static std::map<const void*, WindowState> m;
    return m;
}

WindowState& windowState(const void* server) {
    std::lock_guard lk(g_windowStatesMu);
    return windowStates()[server];
}

}

namespace {

Json errorLine(const Json& id, const Error& e, std::uint64_t revision) {
    return {{"id", id}, {"error", api_catalog::errorToJson(e)}, {"revision", revision}};
}

Error invalid(const std::string& detail, const std::string& path = "") {
    Error e("API_INVALID_PARAMS");
    e.with("detail", detail);
    if (!path.empty()) e.path = path;
    return e;
}

Json ok(const Json& result, uint64_t revision) { return {{"result", result}, {"revision", revision}}; }
Json fail(const Error& e, uint64_t revision) { return {{"error", api_catalog::errorToJson(e)}, {"revision", revision}}; }

Json documentJson(Session& s) {
    try {
        return Json::parse(api::core(s).documentText());
    } catch (...) {
        return Json::object();
    }
}

class OneSession : public Host {
public:
    explicit OneSession(Session& s) : s_(s) {}
    std::vector<DocumentEntry> documents() override { return {{"d1", &s_, 0, {}}}; }

private:
    Session& s_;
};

bool documentless(const std::string& m) {
    return m == "agent.documents" || m == "agent.find" || m == "agent.describe" || m == "agent.help" || m == "agent.job" ||
           m == "agent.more" || m == "agent.answerAccess" || m.rfind("catalog.", 0) == 0;
}

bool afterRegen(const std::string& m) { return m == "agent.topology" || m == "agent.pick" || m == "agent.render" || m == "agent.tree"; }

bool readsResult(const std::string& m) {
    return m.rfind("geometry.", 0) == 0 || m.rfind("assemblyState.", 0) == 0 || m == "features.featureStatus" || m == "features.lostReferences" ||
           m == "session.regenResult" || m == "drawing.addAllBalloons" || m == "drawing.sheetGraphics" || m == "drawing.lostSheetObjects";
}

constexpr int BATCH_RESTARTS = 3;
constexpr int BATCH_IDLE_SLICE_MS = 50;

std::optional<Error> documentEntryRefused(const std::string& method, const Json& params, bool own, const std::string& document, bool bounded) {
    for (const auto& [entry, use] : agent::documentEntries())
        if (method == entry) return Error("AGENT_DOCUMENT_REQUEST").with("method", method).with("use", use);
    if (bounded)
        for (const auto& [entry, use] : agent::wholeEntries())
            if (method == entry) return Error("AGENT_WHOLE_ANSWER").with("method", method).with("use", use);
    const bool saveAs = method == "session.saveDocument" && params.is_object() && params.contains("path") && !params["path"].is_null();
    if (!own && (saveAs || method == "exchange.openFcstd"))
        return Error("AGENT_NOT_OWN_DOCUMENT").with("document", document).with("method", method).with("use", std::string(saveAs ? "agent.save" : "agent.new"));
    if (!own)
        for (const auto& entry : agent::windowSettingEntries())
            if (method == entry) return Error("AGENT_NOT_OWN_DOCUMENT").with("document", document).with("method", method).with("use", std::string("agent.new"));
    return std::nullopt;
}

std::string ownerKey(const ClientInfo& c) {
    if (!c.bridgeSession.empty()) return c.bridgeSession;
    return c.clientId.empty() ? c.session : c.clientId;
}

std::string clientKey(const ClientInfo& c) { return c.clientId.empty() ? c.session : c.clientId; }

constexpr size_t JOBS_KEPT = 64;

bool isExportEntry(const std::string& m) {
    const auto& e = agent::exportEntries();
    return std::find(e.begin(), e.end(), m) != e.end();
}

bool mirrored(const std::string& m) {
    const auto d = api_catalog::describe(m);
    if (!d || isExportEntry(m)) return false;
    if (const std::string kind = d->value("kind", std::string()); kind != "command" && kind != "query") return false;
    for (const char* area : {"session.", "links."})
        if (m.rfind(area, 0) == 0) return false;
    static const std::set<std::string> state = {
        "elements.setActiveElement",     "sketch.enterSketch",          "sketch.exitSketch",           "sketch.sketchCancel",
        "sketch.sketchDragBegin",        "sketch.sketchDragUpdate",     "sketch.sketchDragEnd",        "features.previewFeature",
        "features.cancelPreview",        "assembly.previewInstanceDrag", "assembly.previewInstancePull", "assembly.previewMate",
        "catalogs.refreshLibrary",       "catalogs.setLibraryDirectories", "catalogs.setLibraryLanguage", "library.saveLibraryPart",
        "library.setLibraryStandard",    "library.setLibraryNoSection", "solutions.saveSolution",      "solutions.setConnectionEditing",
        "presentation.setCutLabelFormat", "presentation.setCutPlanNameTemplate", "presentation.setDrawingNameTemplate",
        "drawing.setSheetFileOptions",   "exchange.cancelExport",         "exchange.exportReport",       "exchange.syncBeforeExport",
        "exchange.exportFcstd",          "exchange.openFcstd"};
    return !state.count(m);
}

std::string jobName(const Json& request) {
    return request.is_object() && request.contains("job") && request["job"].is_string() ? request["job"].get<std::string>() : std::string();
}

Json jobState(const std::string& name, const std::string& state, const std::string& path, const std::string& client) {
    Json r = {{"job", name}, {"state", state}};
    if (state == "waitingForPermission") r["path"] = path, r["client"] = client;
    return r;
}

}

ServerImpl::Waiting ServerImpl::waitingFor(int connection, const Json& request, const std::string& document, uint64_t generation, const std::string& kind,
                                   const std::string& job) {
    Waiting w;
    w.connection = connection;
    w.request = request;
    w.document = document;
    w.generation = generation;
    w.kind = kind;
    w.job = job;
    return w;
}

namespace {

}

ServerImpl::ServerImpl(Session& session, std::string key) : own_(std::make_unique<OneSession>(session)), host_(*own_), key_(std::move(key)) {
    for (const auto& d : host_.documents()) docs_[d.id].revision = api::core(*d.session).revision(), docs_[d.id].generation = d.generation;
}

ServerImpl::ServerImpl(Host& host, std::string key) : host_(host), key_(std::move(key)) {
    for (const auto& d : host_.documents()) docs_[d.id].revision = api::core(*d.session).revision(), docs_[d.id].generation = d.generation;
}

ServerImpl::~ServerImpl() {
    for (auto& w : waiting_) drop(w);
    waiting_.clear();
    reap(true);
}

ServerImpl::LongCall::~LongCall() {
    {
        const std::lock_guard lk(mu);
        released = true;
    }
    cv.notify_all();
    if (thread.joinable()) thread.join();
}

bool ServerImpl::LongCall::waitDone(int ms) {
    std::unique_lock lk(mu);
    return cv.wait_for(lk, std::chrono::milliseconds(std::max(ms, 0)), [this] { return done; });
}

bool ServerImpl::SaveCall::waitDone(int ms) {
    std::unique_lock lk(mu);
    if (ms < 0) {
        cv.wait(lk, [this] { return done; });
        return true;
    }
    return cv.wait_for(lk, std::chrono::milliseconds(ms), [this] { return done; });
}

std::string ServerImpl::newKey() {
    std::random_device rd;
    static const char* hex = "0123456789abcdef";
    std::string k;
    for (int i = 0; i < 32; ++i) k += hex[rd() % 16];
    return k;
}

Json ServerImpl::connectionInfo(int port, long long pid) const {
    return {{"port", port}, {"key", key_}, {"pid", pid}, {"catalogVersion", api_catalog::version()}};
}

std::vector<ClientInfo> ServerImpl::clients() const {
    std::vector<ClientInfo> out;
    for (const auto& [conn, c] : conns_)
        if (c.hello) out.push_back(c.info);
    return out;
}

std::vector<Outgoing> ServerImpl::connect(int connection) {
    if (conns_.size() >= MAX_CLIENTS) {
        Error e("API_NET_BUSY");
        e.with("max", double(MAX_CLIENTS));
        const auto docs = host_.documents();
        return {{connection, errorLine(nullptr, e, docs.empty() ? 0 : api::core(*docs.front().session).revision()).dump(), true}};
    }
    conns_[connection] = Conn{};
    return {};
}

void ServerImpl::disconnect(int connection) {
    const bool greeted = conns_.count(connection) && conns_[connection].hello;
    conns_.erase(connection);
    for (auto w = waiting_.begin(); w != waiting_.end();) {
        const auto j = jobs_.find(jobName(w->request));
        if (w->connection != connection || !w->job.empty() || (j != jobs_.end() && j->second.direct)) {
            ++w;
            continue;
        }
        drop(*w);
        w = waiting_.erase(w);
    }
    for (auto& [name, j] : jobs_) std::erase_if(j.waiters, [&](const auto& x) { return x.first == connection; });
    if (greeted) host_.clientsChanged();
}

std::vector<Outgoing> ServerImpl::receive(int connection, const std::string& line) {
    auto it = conns_.find(connection);
    if (it == conns_.end()) return {};
    if (line.size() > MAX_MESSAGE_BYTES) return {{connection, "", true}};
    Json request;
    try {
        request = Json::parse(line);
    } catch (const std::exception& e) {
        const auto docs = host_.documents();
        return {{connection, errorLine(nullptr, invalid(std::string("not a JSON object: ") + e.what()), docs.empty() ? 0 : api::core(*docs.front().session).revision()).dump()}};
    }
    if (it->second.busy) {
        it->second.queue.push_back(std::move(request));
        return {};
    }
    return process(connection, it->second, request);
}

std::optional<DocumentEntry> ServerImpl::documentOf(const Json& request, Error& error) {
    const auto docs = host_.documents();
    if (docs.empty()) {
        error = Error("AGENT_NO_DOCUMENT").with("document", std::string()).with("open", std::vector<std::string>{});
        return std::nullopt;
    }
    if (!request.contains("document")) return docs.front();
    const Json& d = request["document"];
    std::vector<std::string> open;
    for (const auto& e : docs) {
        open.push_back(e.id);
        if (!d.is_string()) continue;
        const std::string want = d.get<std::string>();
        if (e.id == want) return e;
        if (const auto p = api::core(*e.session).path(); p && *p == want) return e;
    }
    error = Error("AGENT_NO_DOCUMENT").with("document", d.is_string() ? d.get<std::string>() : d.dump()).with("open", open);
    return std::nullopt;
}

bool ServerImpl::idle(const DocumentEntry& d) { return api::core(*d.session).waitIdle(0); }

Json ServerImpl::withSelection(Json answer, const std::string& document) {
    answer["selection"] = host_.selection(document);
    return answer;
}

std::vector<Outgoing> ServerImpl::process(int connection, Conn& c, const Json& request, const std::string& job, const std::set<std::string>& granted) {
    const auto docsNow = host_.documents();
    const uint64_t rev0 = docsNow.empty() ? 0 : api::core(*docsNow.front().session).revision();
    if (!request.is_object()) return {{connection, errorLine(nullptr, invalid("a request is a JSON object"), rev0).dump()}};
    const Json id = request.value("id", Json());
    if (!id.is_null() && !id.is_number() && !id.is_string()) return {{connection, errorLine(nullptr, invalid("id is a number or a string", "/id"), rev0).dump()}};
    if (!request.contains("method") || !request["method"].is_string()) return {{connection, errorLine(id, invalid("missing method", "/method"), rev0).dump()}};
    const std::string method = request["method"].get<std::string>();
    const Json params = request.value("params", Json::object());
    if (method == "hello") {
        const Json key = params.value("key", Json()), version = params.value("catalogVersion", Json());
        if (!key.is_string() || key.get<std::string>() != key_) return {{connection, errorLine(id, Error("API_NET_BAD_KEY"), rev0).dump(), true}};
        if (!version.is_string() || !api_catalog::compatible(version.get<std::string>())) {
            Error e("API_CATALOG_VERSION");
            e.with("required", version.is_string() ? version.get<std::string>() : std::string()).with("supported", api_catalog::version());
            return {{connection, errorLine(id, e, rev0).dump(), true}};
        }
        if (params.value("probe", false) == true)
            return {{connection, Json{{"id", id}, {"result", {{"probe", true}, {"catalogVersion", api_catalog::version()}}}, {"revision", rev0}}.dump()}};
        if (!c.hello) {
            c.hello = true;
            c.info.connection = connection;
            c.info.session = "c" + std::to_string(++counter_);
            c.info.client = params.value("client", std::string("client"));
            c.info.clientId = params.value("clientId", std::string());
            c.info.since = agent::nowMs();
            c.info.bridgeSession = params.value("bridgeSession", Json()).is_string() ? params["bridgeSession"].get<std::string>() : std::string();
            c.bounded = params.value("bounded", false) == true;
            for (const auto& d : docsNow) c.baseline[d.id] = documentJson(*d.session);
            host_.clientsChanged();
            host_.clientGreeted(c.info);
        }
        return {{connection, Json{{"id", id}, {"result", {{"session", c.info.session}, {"catalogVersion", api_catalog::version()}, {"revision", rev0}}}, {"revision", rev0}}.dump()}};
    }
    if (!c.hello) return {{connection, errorLine(id, Error("API_NET_NO_HELLO"), rev0).dump()}};
    if (!params.is_object()) return {{connection, errorLine(id, invalid("params is an object", "/params"), rev0).dump()}};

    if (job.empty() && request.value("async", false) && method != "agent.job") {
        const std::string j = "j" + std::to_string(++jobCounter_);
        Job nj;
        nj.owner = clientKey(c.info);
        nj.request = request;
        nj.seq = ++jobSeq_;
        jobs_[j] = std::move(nj);
        Json inner = request;
        inner.erase("async");
        std::vector<Outgoing> out{{connection, Json{{"id", id}, {"result", {{"job", j}, {"state", "running"}}}, {"revision", rev0}}.dump()}};
        for (auto& o : process(connection, c, inner, j)) out.push_back(std::move(o));
        return out;
    }

    if (documentless(method)) {
        Json answer;
        if (method == "agent.documents") {
            Json docs = Json::array();
            for (const auto& d : docsNow) docs.push_back(documentInfo(c, d));
            answer = ok({{"documents", docs}, {"instance", host_.instance()}}, rev0);
        } else if (method == "agent.find" || method == "agent.describe") {
            auto r = method == "agent.find" ? agent::find(params) : agent::describe(params);
            if (r && method == "agent.find" && !docsNow.empty() && !params.contains("area") && params.value("offset", Json(0)) == Json(0)) {
                Session& s = *docsNow.front().session;
                const std::string window = session::libraryLanguage(s);
                const Json asked = request.value("language", Json());
                std::vector<std::string> languages{asked.is_string() && !asked.get<std::string>().empty() ? asked.get<std::string>() : window};
                if (languages.front() != agent::FIND_LIBRARY_FALLBACK_LANGUAGE) languages.push_back(agent::FIND_LIBRARY_FALLBACK_LANGUAGE);
                for (const auto& language : languages) {
                    if (language != window) session::setLibraryLanguage(s, language);
                    const Json lib = api_catalog::call(s, "library.libraryFind", {{"query", params["query"]}, {"limit", agent::FIND_LIBRARY}});
                    if (language != window) session::setLibraryLanguage(s, window);
                    if (const Json p = agent::libraryPointer(lib.value("result", Json())); !p.is_null()) {
                        (*r)["library"] = p;
                        break;
                    }
                }
            }
            if (r && method == "agent.find" && r->value("total", 0) == 0 && !r->contains("library")) (*r)["hint"] = agent::FIND_NOTHING_HINT;
            answer = r ? ok(*r, rev0) : fail(r.error(), rev0);
        } else if (method == "agent.help") {
            answer = ok({{"text", api_mcp::guideAnswer(params.value("topic", std::string()))}}, rev0);
        } else if (method == "agent.more") {
            const std::string a = params.value("answer", std::string());
            const auto kept = std::find_if(c.answers.begin(), c.answers.end(), [&](const auto& x) { return x.first == a; });
            const Json path = params.value("path", Json(""));
            const Json offset = params.value("offset", Json(0));
            if (kept == c.answers.end()) {
                answer = fail(Error("AGENT_NO_ANSWER").with("answer", a), rev0);
            } else if (!path.is_string() || !offset.is_number_integer() || offset.get<long long>() < 0) {
                answer = fail(invalid("path is a JSON pointer, offset a non-negative integer", path.is_string() ? "/offset" : "/path"), rev0);
            } else if (auto part = api_mcp::part(kept->second, path.get<std::string>(), size_t(offset.get<long long>()))) {
                (*part)["answer"] = a;
                answer = ok(*part, rev0);
            } else {
                answer = fail(invalid("no such place in the answer", "/path").with("path", path.get<std::string>()), rev0);
            }
        } else if (method == "agent.job") {
            std::string bad;
            if (!params.value("job", Json()).is_string()) bad = "/job";
            for (const char* k : {"wait", "cancel"})
                if (bad.empty() && params.contains(k) && !params[k].is_boolean()) bad = std::string("/") + k;
            if (!bad.empty()) {
                answer = fail(invalid(bad == "/job" ? "job is the name of a job" : "wait and cancel are true or false", bad), rev0);
                return finish(connection, id, answer, job, request);
            }
            const std::string j = params["job"].get<std::string>();
            auto it = jobs_.find(j);
            if (it == jobs_.end())
                for (auto x = jobs_.begin(); x != jobs_.end(); ++x)
                    if (x->second.exportId == j && x->second.owner == clientKey(c.info) && (it == jobs_.end() || x->second.seq > it->second.seq)) it = x;
            if (it == jobs_.end() || it->second.owner != clientKey(c.info)) {
                answer = fail(Error("AGENT_NO_JOB").with("job", j), rev0);
            } else if (params.value("cancel", false)) {
                Job& jb = it->second;
                const std::string name = it->first;
                bool applied = true;
                std::vector<Outgoing> stopped;
                if (jb.state == "running" || jb.state == "waitingForPermission") {
                    jb.state = "cancelled";
                    for (auto w = waiting_.begin(); w != waiting_.end();) {
                        const bool running = w->kind == "long" || w->kind == "batch";
                        const bool its = w->job == name || (running && w->job.empty() && jobName(w->request) == name);
                        if (!its) {
                            ++w;
                            continue;
                        }
                        if (w->call || w->kind == "queued" || (w->run && w->run->step)) applied = false;
                        Waiting gone = std::move(*w);
                        w = waiting_.erase(w);
                        if (running && gone.job.empty()) {
                            Error e("AGENT_CANCELLED");
                            e.with("by", std::string("agent")).with("method", gone.request.value("method", std::string()));
                            for (auto& o : stopWaiting(std::move(gone), fail(e, rev0))) stopped.push_back(std::move(o));
                        } else {
                            drop(gone);
                        }
                    }
                    for (auto a = asking_.begin(); a != asking_.end();) a = a->second.job == name ? asking_.erase(a) : std::next(a);
                    std::erase_if(exports_, [&](const ExportWatch& x) { return x.job == name; });
                }
                answer = ok({{"job", name}, {"state", jb.state}, {"applied", applied}}, rev0);
                auto out = finish(connection, id, answer, job, request);
                for (auto& o : stopped) out.push_back(std::move(o));
                return out;
            } else if (it->second.state == "running" || it->second.state == "waitingForPermission") {
                if (params.value("wait", false)) {
                    it->second.waiters.emplace_back(connection, id);
                    return {};
                }
                answer = ok(jobState(it->first, it->second.state, it->second.path, it->second.client), rev0);
            } else {
                Json r = {{"job", it->first}, {"state", it->second.state}};
                for (auto kv = it->second.answer.begin(); kv != it->second.answer.end(); ++kv) r[kv.key()] = kv.value();
                answer = ok(r, rev0);
            }
        } else if (method == "agent.answerAccess") {
            const Json path = params.value("path", Json()), decision = params.value("decision", Json());
            const std::vector<std::string> allowed = {"allowFile", "allowFolder", "deny"};
            if (!path.is_string() || path.get<std::string>().empty()) {
                answer = fail(invalid("path is the path the window asks about", "/path"), rev0);
            } else if (!decision.is_string() || std::find(allowed.begin(), allowed.end(), decision.get<std::string>()) == allowed.end()) {
                answer = fail(invalid("decision is allowFile, allowFolder or deny", "/decision").with("allowed", allowed), rev0);
            } else if (const Status st = host_.answerAccess(path.get<std::string>(), decision.get<std::string>()); !st) {
                answer = fail(st.error(), rev0);
            } else {
                answer = ok({{"answered", true}}, rev0);
            }
        } else if (auto m = api_catalog::callMeta(method, params)) {
            answer = std::move(*m);
            answer["revision"] = rev0;
        } else {
            answer = fail(Error("API_UNKNOWN_COMMAND").with("name", method), rev0);
        }
        return finish(connection, id, answer, job, request);
    }

    if (method == "agent.quit") {
        std::vector<std::string> unsaved;
        for (const auto& d : docsNow)
            if (api::core(*d.session).document().modified) unsaved.push_back(d.id);
        if (!unsaved.empty()) return finish(connection, id, fail(Error("MCP_UNSAVED").with("documents", unsaved), rev0), job, request);
        if (const Status st = host_.quit(); !st) return finish(connection, id, fail(st.error(), rev0), job, request);
        return finish(connection, id, ok({{"quitting", true}, {"instance", host_.instance()}}, rev0), job, request);
    }

    if (method == "agent.new" || method == "agent.open") {
        if (method == "agent.open") {
            if (!params.contains("path") || !params["path"].is_string() || params["path"].get<std::string>().empty())
                return finish(connection, id, fail(invalid("path is the file of a document", "/path"), rev0), job, request);
            const std::string p = params["path"].get<std::string>();
            if (!u8path(p).is_absolute()) return finish(connection, id, fail(invalid("path is absolute", "/path"), rev0), job, request);
            const std::string where = docsNow.empty() ? std::string() : docsNow.front().id;
            const uint64_t gen = docsNow.empty() ? 0 : docsNow.front().generation;
            if (auto refused = checkAccess(connection, c, request, {*agent::absolutePath(p, "")}, where, gen, rev0, job, granted)) return *refused;
        }
        inCall_ = true;
        Json answer = openRequest(c, method, params, rev0);
        inCall_ = false;
        auto out = finish(connection, id, answer, job, request);
        for (auto& e : changed(c.info.session)) out.push_back(std::move(e));
        return out;
    }

    if (method == "agent.report") {
        const Json attach = params.value("attachDocument", Json(true));
        if (!attach.is_boolean()) return finish(connection, id, fail(invalid("attachDocument is true or false", "/attachDocument"), rev0), job, request);
        std::optional<DocumentEntry> d;
        if (!docsNow.empty() || request.contains("document")) {
            Error e;
            d = documentOf(request, e);
            if (!d) return finish(connection, id, fail(e, rev0), job, request);
        }
        Json files = Json::array();
        if (d) {
            const auto path = api::core(*d->session).path();
            if (attach.get<bool>() && path)
                if (auto refused = checkAccess(connection, c, request, {*agent::absolutePath(*path, "")}, d->id, d->generation, api::core(*d->session).revision(), job, granted))
                    return *refused;
            if (const auto it = docs_.find(d->id); it != docs_.end() && it->second.generation == d->generation && !it->second.journal.empty()) {
                Json journal = Json::array();
                for (const auto& e : it->second.journal) journal.push_back(e.toJson());
                auto file = [](const std::string& name, const Json& value) {
                    const std::string text = value.dump(2) + "\n";
                    return Json{{"name", name}, {"part", "attachments"}, {"data", base64Encode(text)}};
                };
                files.push_back(file("journal.json", journal));
                files.push_back(file("script.json", agent::scriptOf(it->second.journal)));
            }
        }
        for (const auto& f : host_.reportFiles(d ? d->id : std::string(), attach.get<bool>())) files.push_back(f);
        return finish(connection, id, ok({{"files", files}, {"document", d ? Json(d->id) : Json()}}, d ? api::core(*d->session).revision() : rev0), job, request);
    }

    Error docError;
    const auto d = documentOf(request, docError);
    if (!d) return finish(connection, id, fail(docError, rev0), job, request);
    Session& s = *d->session;
    Doc& dd = docs_[d->id];
    if (dd.generation != d->generation) dd = Doc{}, dd.generation = d->generation, dd.revision = api::core(s).revision();

    const bool catalogEntry = method.rfind("agent.", 0) != 0;
    const bool mine = own(c, *d);
    const Json language = catalogEntry ? request.value("language", Json()) : params.value("language", Json());
    if (!language.is_null() && (!language.is_string() || language.get<std::string>().empty()))
        return finish(connection, id, fail(invalid("language is a language code: ru, en, …", catalogEntry ? "/language" : "/params/language"), api::core(s).revision()), job,
                      request);
    if (catalogEntry)
        if (auto refused = documentEntryRefused(method, params, mine, d->id, c.bounded)) return finish(connection, id, fail(*refused, api::core(s).revision()), job, request);
    if (method == "agent.save" && params.contains("path") && !params["path"].is_null()) {
        if (!params["path"].is_string() || params["path"].get<std::string>().empty())
            return finish(connection, id, fail(invalid("path is a file path", "/path"), api::core(s).revision()), job, request);
        if (!u8path(params["path"].get<std::string>()).is_absolute())
            return finish(connection, id, fail(invalid("path is absolute", "/path"), api::core(s).revision()), job, request);
        if (!mine)
            return finish(connection, id,
                          fail(Error("AGENT_NOT_OWN_DOCUMENT").with("document", d->id).with("method", method).with("use", std::string("agent.new")), api::core(s).revision()),
                          job, request);
    }
    std::vector<std::pair<std::string, std::string>> raw;
    if (catalogEntry) raw = api_catalog::filePaths(method, params);
    if (method == "agent.save" && params.value("path", Json()).is_string()) raw.emplace_back("/path", params["path"].get<std::string>());
    if (method == "agent.batch" || method == "agent.script") {
        Json calls = Json::array();
        std::string prefix = "/calls/";
        if (method == "agent.batch" && params.value("calls", Json()).is_array()) calls = params["calls"];
        if (method == "agent.script" && params.value("action", "") == "play") {
            prefix = "/script/calls/";
            if (auto cs = agent::scriptCalls(params.value("script", Json()))) calls = *cs;
        }
        for (size_t i = 0; i < calls.size(); ++i) {
            const Json& call = calls[i];
            if (!call.is_object() || !call.value("method", Json()).is_string()) continue;
            const std::string m = call["method"].get<std::string>();
            const Json cp = call.value("params", Json::object());
            if (auto refused = documentEntryRefused(m, cp, mine, d->id, c.bounded)) {
                Error e("AGENT_BATCH_FAILED");
                e.with("index", double(i)).with("method", m).with("cause", api_catalog::errorToJson(*refused).dump());
                return finish(connection, id, fail(e, api::core(s).revision()), job, request);
            }
            if (!cp.is_object()) continue;
            for (const auto& [ptr, p] : api_catalog::filePaths(m, cp)) raw.emplace_back(prefix + std::to_string(i) + "/params" + ptr, p);
        }
    }
    std::vector<std::string> paths;
    const auto docPath = api::core(s).path();
    paths.push_back(docPath ? *agent::absolutePath(*docPath, "") : std::string());
    const std::string folder = docPath ? u8str(u8path(*docPath).parent_path()) : std::string();
    for (const auto& [ptr, p] : raw) {
        const auto a = agent::absolutePath(p, folder);
        if (!a)
            return finish(connection, id, fail(invalid("a relative file path needs a document with a file: give the full path", ptr), api::core(s).revision()), job, request);
        paths.push_back(*a);
    }
    if (auto refused = checkAccess(connection, c, request, paths, d->id, d->generation, api::core(s).revision(), job, granted)) return *refused;

    const std::string action = params.value("action", Json()).is_string() ? params["action"].get<std::string>() : std::string();
    const bool changes = (catalogEntry && agent::isCommand(method)) || method == "agent.batch" || (method == "agent.script" && action == "play") ||
                         (method == "agent.task" && action == "undo");
    if (changes && longOn(d->id)) {
        std::string name = job;
        std::vector<Outgoing> out;
        if (name.empty()) {
            name = jobName(request);
            if (name.empty() || jobs_.count(name)) name = "j" + std::to_string(++jobCounter_);
            Job nj;
            nj.owner = clientKey(c.info);
            nj.request = request;
            nj.seq = ++jobSeq_;
            jobs_[name] = std::move(nj);
            out = finish(connection, id, ok(jobState(name, "running", "", ""), api::core(s).revision()), {}, Json());
        }
        Waiting q = waitingFor(connection, request, d->id, d->generation, "queued", name);
        q.info = c.info, q.bounded = c.bounded, q.granted = granted;
        waiting_.push_back(std::move(q));
        return out;
    }

    const bool saving = catalogEntry && method == "session.saveDocument";
    const bool changing = catalogEntry && agent::isCommand(method) && !saving;
    if ((method == "agent.batch" || method == "agent.script" || changing || readsResult(method)) && !idle(*d)) {
        Waiting start = waitingFor(connection, request, d->id, d->generation, "start", job);
        start.info = c.info, start.bounded = c.bounded, start.granted = granted;
        waiting_.push_back(std::move(start));
        deferred(c, request);
        c.busy = true;
        return {};
    }
    Waiting wait = waitingFor(connection, request, d->id, d->generation, "", job);
    wait.info = c.info, wait.bounded = c.bounded, wait.granted = granted;
    if (request.contains("expect") && catalogEntry)
        if (auto bad = agent::checkExpect(request["expect"], Json::object()); bad && bad->code == "API_INVALID_PARAMS")
            return finish(connection, id, fail(*bad, api::core(s).revision()), job, request);
    if (changing) {
        wait.before = documentJson(s);
        wait.placements = agent::placementsBefore(s);
        wait.automatic = dd.automatic.size();
    }
    const uint64_t revBefore = api::core(s).revision();
    Json answer;
    if (catalogEntry && blockLimitMs_ >= 0 && mirrored(method) && !session::groupOpen(s) && !session::dragging(s)) {
        api_catalog::CallOptions options;
        if (auto bad = callOptions(request, s, options)) return finish(connection, id, *bad, job, request);
        wait.kind = "long";
        wait.revBefore = revBefore;
        wait.depthBefore = api::core(s).undoDepth();
        wait.call = startLong(s, method, params, request, options);
        if (wait.call->waitDone(blockLimitMs_)) answer = endLong(c, *d, wait);
        if (answer.is_null()) {
            waiting_.push_back(wait);
            deferred(c, request);
            if (job.empty()) c.busy = true;
            return {};
        }
        wait.kind.clear();
    } else {
        inCall_ = true;
        if (!catalogEntry) answer = agentCall(c, *d, method, params, &wait);
        else if (saving) answer = startSave(c, *d, method, params, &wait);
        else answer = catalogCall(c, *d, method, params, request);
        inCall_ = false;
    }
    if (catalogEntry && isExportEntry(method) && answer.contains("result") && answer["result"].is_string()) {
        const std::string name = "j" + std::to_string(++jobCounter_);
        Job xj;
        xj.owner = clientKey(c.info);
        xj.request = request;
        xj.exportId = answer["result"].get<std::string>();
        xj.document = d->id;
        xj.seq = ++jobSeq_;
        jobs_[name] = std::move(xj);
        exports_.push_back({name, d->id, answer["result"].get<std::string>(), d->generation});
        answer["job"] = name;
    }
    return answerCall(connection, c, *d, std::move(wait), std::move(answer), changing, revBefore, request, job);
}

std::vector<Outgoing> ServerImpl::answerCall(int connection, Conn& c, const DocumentEntry& d, Waiting wait, Json answer, bool changing,
                                         uint64_t revBefore, const Json& request, const std::string& job) {
    Session& s = *d.session;
    const bool catalogEntry = request.value("method", std::string()).rfind("agent.", 0) != 0;
    if (catalogEntry && answer.contains("result") && (request.contains("expect") || (changing && api::core(s).revision() != revBefore))) wait.kind = "after";
    windowState(this).agentMethod = request.value("method", std::string());
    if (answer.is_null()) {
        waiting_.push_back(wait);
        deferred(c, request);
        c.busy = true;
        return changed(c.info.session);
    }
    if (!wait.kind.empty()) {
        wait.answer = answer;
        waiting_.push_back(wait);
        deferred(c, request);
        c.busy = true;
        return changed(c.info.session);
    }
    auto out = finish(connection, request.value("id", Json()), withSelection(answer, d.id), job, request);
    for (auto& e : changed(c.info.session)) out.push_back(std::move(e));
    return out;
}

std::optional<Json> ServerImpl::callOptions(const Json& request, Session& s, api_catalog::CallOptions& options) {
    if (!request.contains("expectRevision")) return std::nullopt;
    const Json& e = request["expectRevision"];
    if (!e.is_number_unsigned() && !(e.is_number_integer() && e.get<long long>() >= 0))
        return fail(invalid("expectRevision is a revision", "/expectRevision"), api::core(s).revision());
    options.expectRevision = e.get<std::uint64_t>();
    return std::nullopt;
}

std::shared_ptr<ServerImpl::LongCall> ServerImpl::startWork(SessionPtr session, uint64_t revision,
                                                    std::function<Json(Session&, LongCall&)> work, int delayMs) {
    auto call = std::make_shared<LongCall>();
    call->id = ++callCounter_;
    call->revision = revision;
    call->mirror = std::move(session);
    LongCall* c = call.get();
    c->thread = WorkerThread([c, work = std::move(work), delayMs] {
        bool stopped = false;
        {
            std::unique_lock lk(c->mu);
            if (delayMs > 0) c->cv.wait_for(lk, std::chrono::milliseconds(delayMs), [c] { return c->released; });
            stopped = c->released;
        }
        Json answer;
        std::exception_ptr error;
        if (!stopped) {
            try {
                answer = work(*c->mirror, *c);
            } catch (...) {
                error = std::current_exception();
            }
        }
        {
            std::unique_lock lk(c->mu);
            c->answer = std::move(answer);
            c->error = error;
            c->done = true;
            c->cv.notify_all();
            c->cv.wait(lk, [c] { return c->released; });
        }
        c->mirror.reset();
        const std::lock_guard lk(c->mu);
        c->ended = true;
    });
    return call;
}

bool ServerImpl::LongCall::stopping() {
    const std::lock_guard lk(mu);
    return released;
}

std::shared_ptr<ServerImpl::LongCall> ServerImpl::startLong(Session& s, const std::string& method, const Json& params, const Json& request,
                                                    const api_catalog::CallOptions& options) {
    auto mirror = api::core(s).mirror();
    if (const Json language = request.value("language", Json()); language.is_string())
        session::setLibraryLanguage(*mirror, language.get<std::string>());
    return startWork(std::move(mirror), api::core(s).revision(),
                     [method, params, options](Session& m, LongCall&) { return api_catalog::call(m, method, params, options); }, callDelayMs_);
}

std::shared_ptr<ServerImpl::LongCall> ServerImpl::startQuery(Session& s, const Waiting& w) {
    const std::string kind = w.kind;
    if (blockLimitMs_ < 0 || (kind != "topology" && kind != "pick" && kind != "tree" && kind != "render" && kind != "after")) return nullptr;
    if (kind == "render" && !host_.rendersAnyThread()) return nullptr;
    const Json params = w.request.value("params", Json::object());
    const Json expect = w.request.value("expect", Json());
    Host* host = &host_;
    return startWork(api::core(s).mirror(), api::core(s).revision(),
                     [kind, params, expect, before = w.before, placements = w.placements, host](Session& m, LongCall&) -> Json {
                         if (kind == "after") {
                             const Json report = before.is_null() ? Json::object() : agent::regenReport(m, before, placements);
                             Json r = {{"report", report}};
                             if (!expect.is_null())
                                 if (auto bad = agent::checkExpect(expect, agent::metrics(m), report)) r["bad"] = api_catalog::errorToJson(*bad);
                             return r;
                         }
                         const Result<Json> r = kind == "topology" ? agent::topology(m, params)
                                                : kind == "pick"   ? agent::pick(m, params)
                                                : kind == "tree"   ? agent::tree(m, params)
                                                                   : host->renderOf(m, params);
                         return r ? Json{{"result", *r}} : Json{{"error", api_catalog::errorToJson(r.error())}};
                     },
                     0);
}

void ServerImpl::drop(Waiting& w) {
    retire(w.call);
    w.call.reset();
    if (w.run) {
        retire(w.run->step);
        w.run->step.reset();
    }
}

Json ServerImpl::endLong(Conn& c, const DocumentEntry& d, Waiting& w) {
    Session& s = *d.session;
    LongCall& call = *w.call;
    if (call.error) {
        const std::exception_ptr e = call.error;
        retire(w.call);
        w.call.reset();
        std::rethrow_exception(e);
    }
    Json answer = call.answer;
    const std::string method = w.request.value("method", std::string());
    const Json params = w.request.value("params", Json::object());
    const bool changed = answer.contains("result") && agent::isCommand(method) && call.mirror && api::core(*call.mirror).revision() != call.revision;
    if (changed && api::core(s).revision() != call.revision) {
        if (w.request.contains("expectRevision") || ++w.restarts > BATCH_RESTARTS) {
            answer = fail(Error("API_REVISION_CONFLICT").with("expected", double(call.revision)).with("actual", double(api::core(s).revision())), api::core(s).revision());
        } else {
            retire(w.call);
            w.revBefore = api::core(s).revision();
            w.depthBefore = api::core(s).undoDepth();
            if (!w.before.is_null()) {
                w.before = documentJson(s);
                w.placements = agent::placementsBefore(s);
                w.automatic = docs_[d.id].automatic.size();
            }
            w.call = startLong(s, method, params, w.request, api_catalog::CallOptions{});
            return Json();
        }
    } else if (changed) {
        inCall_ = true;
        const Status st = session::adoptStepOf(s, *call.mirror, "undo.group.agent", agentStepName(c, d));
        inCall_ = false;
        if (!st) answer = fail(st.error(), api::core(s).revision());
    }
    retire(w.call);
    w.call.reset();
    answer["revision"] = api::core(s).revision();
    journal(c, d, method, params, answer);
    if (api::core(s).revision() != w.revBefore) afterChange(c, d, w.revBefore, w.depthBefore);
    return answer;
}

void ServerImpl::retire(const std::shared_ptr<LongCall>& call) {
    if (!call) return;
    {
        const std::lock_guard lk(call->mu);
        call->released = true;
    }
    call->cv.notify_all();
    retired_.push_back(call);
}

void ServerImpl::reap(bool all) {
    std::erase_if(retired_, [all](const std::shared_ptr<LongCall>& call) {
        bool ended = false;
        {
            const std::lock_guard lk(call->mu);
            ended = call->ended;
        }
        if (!ended && !all) return false;
        if (call->thread.joinable()) call->thread.join();
        return true;
    });
}

bool ServerImpl::longOn(const std::string& document) const {
    for (const auto* list : {&waiting_, pollPending_, pollKeep_})
        if (list)
            for (const auto& w : *list)
                if (w.document == document && ((w.run && w.kind == "batch") || (w.call && w.kind == "long" && agent::isCommand(w.request.value("method", std::string())))))
                    return true;
    return false;
}

std::vector<Outgoing> ServerImpl::stopWaiting(Waiting w, const Json& answer) {
    drop(w);
    auto out = finish(w.connection, w.request.value("id", Json()), answer, w.job, w.request);
    if (const auto ci = conns_.find(w.connection); ci != conns_.end() && w.job.empty()) {
        ci->second.busy = false;
        for (auto& l : drain(w.connection)) out.push_back(std::move(l));
    }
    return out;
}

std::vector<Server::Running> ServerImpl::running() const {
    std::vector<Running> out;
    for (const auto& w : waiting_)
        if ((w.kind == "long" && w.call) || (w.kind == "batch" && w.run && w.run->step)) {
            Running r;
            r.call = w.call ? w.call->id : w.run->step->id;
            r.document = w.document;
            r.client = w.info.client;
            r.session = w.info.session;
            r.method = w.request.value("method", std::string());
            r.job = w.job.empty() ? jobName(w.request) : w.job;
            out.push_back(std::move(r));
        }
    return out;
}

std::vector<Outgoing> ServerImpl::cancelRunning(int call) {
    for (auto w = waiting_.begin(); w != waiting_.end(); ++w) {
        const LongCall* c = w->kind == "long" ? w->call.get() : w->kind == "batch" && w->run ? w->run->step.get() : nullptr;
        if (!c || c->id != call) continue;
        Waiting gone = std::move(*w);
        waiting_.erase(w);
        uint64_t revision = 0;
        for (const auto& d : host_.documents())
            if (d.id == gone.document) revision = api::core(*d.session).revision();
        Error e("AGENT_CANCELLED");
        e.with("by", std::string("person")).with("method", gone.request.value("method", std::string()));
        return stopWaiting(std::move(gone), fail(e, revision));
    }
    return {};
}

Json ServerImpl::bounded(int connection, const Json& request, Json answer) {
    const auto ci = conns_.find(connection);
    if (ci == conns_.end() || !ci->second.bounded || !request.is_object()) return answer;
    Conn& c = ci->second;
    const std::string method = request.value("method", "");
    if (method == "agent.render" || method == "agent.more" || method == "agent.report" || method == "hello") return answer;
    if (method == "agent.job") {
        const auto j = jobs_.find(request.value("params", Json::object()).value("job", std::string()));
        if (j != jobs_.end() && j->second.request.value("method", "") == "agent.render") return answer;
    }
    if (answer.contains("result")) {
        Json r = api_mcp::prepared(answer["result"], request.value("binary", false) == true);
        if (!api_mcp::fits(r)) {
            const std::string key = "a" + std::to_string(++answerCounter_);
            c.answers.emplace_back(key, std::move(r));
            while (c.answers.size() > api_mcp::ANSWERS_KEPT) c.answers.pop_front();
            r = *api_mcp::part(c.answers.back().second, "", 0);
            r["answer"] = key;
        }
        answer["result"] = std::move(r);
    }
    if (answer.contains("error") && answer["error"].is_object()) {
        Json e = api_mcp::clipped(answer["error"]);
        std::string code = e.value("code", "");
        if (code == "AGENT_BATCH_FAILED") {
            try {
                code = Json::parse(answer["error"]["params"].value("cause", std::string("{}"))).value("code", "");
            } catch (...) {
                code.clear();
            }
        }
        if (const std::string hint = agent::errorHint(code); !hint.empty()) e["hint"] = hint;
        if (code == "API_UNKNOWN_COMMAND" && e.contains("params") && e["params"].is_object() && e["params"].contains("name") && e["params"]["name"].is_string())
            e["params"].update(agent::unknownCommandAdvice(e["params"]["name"].get<std::string>()));
        answer["error"] = std::move(e);
    }
    if (answer.contains("selection") && answer["selection"].is_array() && answer["selection"].size() > api_mcp::LIST_LIMIT) {
        const size_t total = answer["selection"].size();
        answer["selection"].erase(answer["selection"].begin() + long(api_mcp::LIST_LIMIT), answer["selection"].end());
        answer["selectionTotal"] = total;
    }
    return answer;
}

Json ServerImpl::catalogCall(Conn& c, const DocumentEntry& d, const std::string& method, const Json& params, const Json& request) {
    Session& s = *d.session;
    api_catalog::CallOptions options;
    if (auto bad = callOptions(request, s, options)) return *bad;
    if (auto refused = documentEntryRefused(method, params, own(c, d), d.id, c.bounded)) return fail(*refused, api::core(s).revision());
    const uint64_t rev = api::core(s).revision();
    const size_t depth = api::core(s).undoDepth();
    const Json language = request.value("language", Json());
    const std::string windowLanguage = session::libraryLanguage(s);
    if (language.is_string()) session::setLibraryLanguage(s, language.get<std::string>());
    Json answer = api_catalog::call(s, method, params, options);
    if (language.is_string()) session::setLibraryLanguage(s, windowLanguage);
    journal(c, d, method, params, answer);
    if (api::core(s).revision() != rev) afterChange(c, d, rev, depth);
    return answer;
}

void ServerImpl::journal(Conn& c, const DocumentEntry& d, const std::string& method, const Json& params, const Json& answer) {
    if (method != "agent.batch" && method != "agent.script" && !agent::isCommand(method)) return;
    Doc& dd = docs_[d.id];
    agent::JournalEntry e;
    e.seq = ++dd.seq;
    e.time = agent::nowMs();
    e.session = c.info.session;
    e.client = c.info.client;
    e.method = method == "agent.script" ? "agent.batch" : method;
    e.params = method == "agent.script" ? Json{{"calls", answer.contains("calls") ? answer["calls"] : params.value("calls", Json::array())}, {"dryRun", params.value("dryRun", false)}} : params;
    e.ok = answer.contains("result");
    e.error = answer.contains("error") ? answer["error"] : Json();
    e.revision = api::core(*d.session).revision();
    e.task = c.task && c.task->open ? c.task->id : std::string();
    dd.journal.push_back(std::move(e));
    if (dd.journal.size() > agent::JOURNAL_DEPTH) dd.journal.erase(dd.journal.begin());
}

void ServerImpl::afterChange(Conn& c, const DocumentEntry& d, uint64_t revBefore, size_t depthBefore) {
    Session& s = *d.session;
    Task* t = c.task && c.task->open && c.task->document == d.id ? &*c.task : nullptr;
    Task implicit;
    if (!t) {
        implicit.id = "t" + std::to_string(++taskCounter_);
        implicit.title = c.info.client;
        implicit.document = d.id;
        implicit.open = false;
        t = &implicit;
    }
    if (t->lastRevision && *t->lastRevision == revBefore && t->depth == depthBefore && api::core(s).undoDepth() == depthBefore + 1)
        (void)api::core(s).mergeLastUndo("undo.group.agent", t->title.empty() ? c.info.client : t->title);
    t->lastRevision = api::core(s).revision();
    t->depth = api::core(s).undoDepth();
    docs_[d.id].lastTask = *t;
    c.baseline[d.id] = documentJson(s);
}

Json ServerImpl::startBatch(Conn& c, const DocumentEntry& d, const std::string& method, const Json& calls, bool dryRun, const Json& journalParams,
                        Waiting* wait) {
    Session& s = *d.session;
    if (!calls.is_array()) return fail(invalid("calls is an array", "/calls"), api::core(s).revision());
    for (size_t i = 0; i < calls.size(); ++i) {
        const Json& call = calls[i];
        if (!call.is_object() || !call.contains("method") || !call["method"].is_string())
            return fail(invalid("a call is {method, params}", "/calls/" + std::to_string(i)), api::core(s).revision());
        const std::string m = call["method"].get<std::string>();
        if (m.rfind("agent.", 0) == 0 || m.rfind("catalog.", 0) == 0)
            return fail(invalid("a batch calls catalog entries", "/calls/" + std::to_string(i) + "/method"), api::core(s).revision());
        if (auto refused = documentEntryRefused(m, call.value("params", Json::object()), own(c, d), d.id, c.bounded)) {
            Error e("AGENT_BATCH_FAILED");
            e.with("index", double(i)).with("method", m).with("cause", api_catalog::errorToJson(*refused).dump());
            return fail(e, api::core(s).revision());
        }
    }
    auto run = std::make_shared<BatchRun>();
    run->calls = calls;
    run->dryRun = dryRun;
    run->method = method;
    run->journalParams = journalParams;
    run->revision = api::core(s).revision();
    run->before = agent::metrics(s);
    run->document = documentJson(s);
    run->placements = agent::placementsBefore(s);
    run->copy = session::copyOf(s);
    if (const Json language = wait->request.value("params", Json::object()).value("language", Json()); language.is_string())
        session::setLibraryLanguage(*run->copy, language.get<std::string>());
    wait->kind = "batch";
    wait->run = run;
    return stepBatch(c, d, *wait);
}

Json ServerImpl::stepBatch(Conn& c, const DocumentEntry& d, Waiting& w) {
    BatchRun& r = *w.run;
    Session& s = *d.session;
    auto done = [&](Json answer) {
        journal(c, d, r.method, r.journalParams, answer);
        return answer;
    };
    if (!r.step) {
        r.step = startWork(std::move(r.copy), r.revision,
                           [calls = r.calls, document = r.document, placements = r.placements](Session& copy, LongCall& self) -> Json {
                               auto regenerated = [&] {
                                   while (!api::core(copy).waitIdle(BATCH_IDLE_SLICE_MS))
                                       if (self.stopping()) return false;
                                   return true;
                               };
                               Json results = Json::array();
                               for (size_t i = 0; i < calls.size(); ++i) {
                                   const std::string m = calls[i]["method"].get<std::string>();
                                   if ((i == 0 || readsResult(m)) && !regenerated()) return Json();
                                   const Json a = api_catalog::call(copy, m, calls[i].value("params", Json::object()));
                                   if (a.contains("error")) return Json{{"failed", i}, {"method", m}, {"cause", a["error"].dump()}};
                                   results.push_back(a["result"]);
                               }
                               if (!regenerated()) return Json();
                               return Json{{"results", results}, {"after", agent::metrics(copy)}, {"report", agent::regenReport(copy, document, placements)}};
                           },
                           0);
    }
    if (!r.step->waitDone(0)) return Json();
    if (r.step->error) {
        const std::exception_ptr e = r.step->error;
        drop(w);
        std::rethrow_exception(e);
    }
    const Json out = r.step->answer;
    r.copy = std::move(r.step->mirror);
    retire(r.step);
    r.step.reset();
    if (out.contains("failed")) {
        r.results = Json::array();
        Error e("AGENT_BATCH_FAILED");
        e.with("index", double(out["failed"].get<size_t>())).with("method", out["method"].get<std::string>()).with("cause", out["cause"].get<std::string>());
        return done(fail(e, api::core(s).revision()));
    }
    r.results = out["results"];
    r.next = r.calls.size();
    Json after = out["after"];
    const Json report = out["report"];
    if (!r.dryRun) {
        if (api::core(s).revision() != r.revision) {
            if (++r.restarts > BATCH_RESTARTS)
                return done(fail(Error("API_REVISION_CONFLICT").with("expected", double(r.revision)).with("actual", double(api::core(s).revision())), api::core(s).revision()));
            r.next = 0;
            r.results = Json::array();
            r.revision = api::core(s).revision();
            r.before = agent::metrics(s);
            r.document = documentJson(s);
            r.placements = agent::placementsBefore(s);
            r.copy = session::copyOf(s);
            if (const Json language = w.request.value("params", Json::object()).value("language", Json()); language.is_string())
                session::setLibraryLanguage(*r.copy, language.get<std::string>());
            return Json();
        }
        const size_t depth = api::core(s).undoDepth();
        inCall_ = true;
        const Status st = session::adoptDocumentOf(s, *r.copy, "undo.group.agent", agentStepName(c, d));
        inCall_ = false;
        if (!st) return done(fail(st.error(), api::core(s).revision()));
        if (api::core(s).revision() != r.revision) afterChange(c, d, r.revision, depth);
        after["revision"] = api::core(s).revision();
    }
    Json answer = ok({{"results", r.results}, {"compare", {{"before", r.before}, {"after", after}}}, {"dryRun", r.dryRun}}, api::core(s).revision());
    const Json expect = w.request.value("params", Json::object()).value("expect", Json());
    if (!expect.is_null())
        if (auto bad = agent::checkExpect(expect, after, report)) answer = fail(*bad, api::core(s).revision());
    if (!report.empty()) answer["regen"] = report;
    return done(answer);
}

Json ServerImpl::agentCall(Conn& c, const DocumentEntry& d, const std::string& method, const Json& params, Waiting* wait) {
    Session& s = *d.session;
    const uint64_t rev = api::core(s).revision();
    Doc& dd = docs_[d.id];
    if (afterRegen(method)) {
        wait->kind = method.substr(6);
        return Json();
    }
    if (method == "agent.batch" || method == "agent.script") {
        Json calls = params.value("calls", Json());
        const bool dryRun = params.value("dryRun", false);
        if (method == "agent.script") {
            const std::string action = params.value("action", "");
            if (action == "export") {
                return ok(agent::scriptOf(dd.journal, params.value("since", uint64_t(0))), rev);
            }
            if (action != "play") return fail(invalid("action is export or play", "/action"), rev);
            auto cs = agent::scriptCalls(params.value("script", Json()));
            if (!cs) return fail(cs.error(), rev);
            calls = *cs;
        }
        if (params.contains("expect"))
            if (auto bad = agent::checkExpect(params["expect"], Json::object()); bad && bad->code == "API_INVALID_PARAMS") return fail(*bad, rev);
        const Json journalParams = method == "agent.script" ? Json{{"calls", calls}, {"dryRun", dryRun}} : params;
        Json answer = startBatch(c, d, method, calls, dryRun, journalParams, wait);
        if (wait->kind != "batch") journal(c, d, method, journalParams, answer);
        else if (!answer.is_null()) wait->kind.clear(), wait->run.reset();
        return answer;
    }
    if (method == "agent.save") return startSave(c, d, method, params, wait);
    if (method == "agent.close") return documentRequest(c, d, params);
    if (method == "agent.journal") {
        const std::string kind = params.value("kind", "commands");
        const size_t limit = params.value("limit", agent::JOURNAL_LIMIT);
        std::optional<double> seconds;
        if (params.contains("seconds") && params["seconds"].is_number()) seconds = params["seconds"].get<double>();
        if (kind == "human") return ok(host_.humanLog(d.id, seconds, limit), rev);
        if (kind != "commands") return fail(invalid("kind is commands or human", "/kind"), rev);
        Json out = Json::array();
        const int64_t from = seconds ? agent::nowMs() - int64_t(*seconds * 1000) : 0;
        for (const auto& e : dd.journal)
            if (e.time >= from) out.push_back(e.toJson());
        while (out.size() > limit) out.erase(out.begin());
        return ok(out, rev);
    }
    if (method == "agent.task") {
        const std::string action = params.value("action", "");
        if (action == "begin") {
            c.task = Task{"t" + std::to_string(++taskCounter_), params.value("title", c.info.client), d.id, std::nullopt, api::core(s).undoDepth(), true};
            return ok({{"id", c.task->id}, {"title", c.task->title}, {"document", d.id}}, rev);
        }
        if (action == "end") {
            if (!c.task) return fail(Error("AGENT_NO_TASK"), rev);
            c.task->open = false;
            c.baseline[d.id] = documentJson(s);
            return ok({{"id", c.task->id}, {"title", c.task->title}, {"lastRevision", c.task->lastRevision ? Json(*c.task->lastRevision) : Json()}}, rev);
        }
        if (action == "undo") {
            const auto& t = dd.lastTask;
            if (!t || !t->lastRevision) return fail(Error("AGENT_NO_TASK"), rev);
            if (api::core(s).revision() != *t->lastRevision || api::core(s).undoDepth() != t->depth) return fail(Error("AGENT_TASK_NOT_LAST"), rev);
            const std::string undone = t->id;
            if (auto st = api::core(s).undo(); !st) return fail(st.error(), api::core(s).revision());
            dd.lastTask.reset();
            c.baseline[d.id] = documentJson(s);
            return ok({{"undone", undone}}, api::core(s).revision());
        }
        return fail(invalid("action is begin, end or undo", "/action"), rev);
    }
    if (method == "agent.window") {
        api_net::Window* w = api_net::currentWindow();
        if (!w) return ok({{"window", false}, {"messages", Json::array()}, {"tree", Json::array()}}, rev);
        return ok(w->messages(d.id), rev);
    }
    if (method == "agent.dismiss") {
        const Json id = params.value("id", Json());
        if (!id.is_number_integer()) return fail(invalid("id is the id of a message of agent.window", "/id"), rev);
        api_net::Window* w = api_net::currentWindow();
        if (!w) return fail(Error("API_NOT_FOUND").with("id", std::to_string(id.get<int>())), rev);
        if (auto st = w->dismiss(d.id, id.get<int>()); !st) return fail(st.error(), rev);
        return ok({{"dismissed", id}}, rev);
    }
    if (method == "agent.changes") {
        if (!c.baseline.count(d.id)) c.baseline[d.id] = documentJson(s);
        Json r = agent::changes(c.baseline[d.id], documentJson(s));
        r["since"] = rev;
        return ok(r, rev);
    }
    return fail(Error("API_UNKNOWN_COMMAND").with("name", method), rev);
}

std::vector<Outgoing> ServerImpl::finish(int connection, const Json& id, Json answer, const std::string& job, const Json& request) {
    if (!job.empty()) return jobDone(job, answer);
    std::vector<Outgoing> out;
    if (const auto it = jobs_.find(jobName(request)); it != jobs_.end() && it->second.direct && it->second.state == "running") out = jobDone(it->first, answer);
    answer = bounded(connection, request, std::move(answer));
    if (const std::string doc = request.is_object() ? request.value("document", std::string()) : std::string(); !doc.empty()) {
        for (auto& e : windowEvents()) out.push_back(std::move(e));
        Json news = windowNews(doc);
        if (!news.empty()) answer["window"] = std::move(news);
    }
    Json line = {{"id", id}};
    for (auto it = answer.begin(); it != answer.end(); ++it) line[it.key()] = it.value();
    out.push_back({connection, line.dump()});
    return out;
}

std::vector<Outgoing> ServerImpl::jobDone(const std::string& name, const Json& answer) {
    std::vector<Outgoing> out;
    auto it = jobs_.find(name);
    if (it == jobs_.end() || it->second.state == "cancelled" || it->second.state == "done") return out;
    Job& j = it->second;
    j.state = "done";
    j.answer = answer;
    j.path.clear(), j.client.clear();
    Json r = {{"job", name}, {"state", "done"}};
    for (auto kv = answer.begin(); kv != answer.end(); ++kv) r[kv.key()] = kv.value();
    const Json waitRequest = {{"method", "agent.job"}, {"params", {{"job", name}}}};
    for (const auto& [conn, wid] : j.waiters)
        if (conns_.count(conn)) out.push_back({conn, bounded(conn, waitRequest, Json{{"id", wid}, {"result", r}, {"revision", answer.value("revision", Json())}}).dump()});
    j.waiters.clear();
    finished_.push_back(name);
    while (finished_.size() > JOBS_KEPT) {
        jobs_.erase(finished_.front());
        finished_.pop_front();
    }
    return out;
}

void ServerImpl::deferred(const Conn& c, const Json& request) {
    const std::string name = jobName(request);
    if (name.empty() || jobs_.count(name)) return;
    Job j;
    j.owner = clientKey(c.info);
    j.request = request;
    j.direct = true;
    j.seq = ++jobSeq_;
    jobs_[name] = std::move(j);
}

ServerImpl::Conn& ServerImpl::connOf(const Waiting& w, Conn& standIn) {
    if (const auto it = conns_.find(w.connection); it != conns_.end()) return it->second;
    standIn.hello = true;
    standIn.info = w.info;
    standIn.bounded = w.bounded;
    return standIn;
}

std::vector<Outgoing> ServerImpl::drain(int connection) {
    std::vector<Outgoing> out;
    for (;;) {
        auto it = conns_.find(connection);
        if (it == conns_.end() || it->second.busy || it->second.queue.empty()) return out;
        Json r = std::move(it->second.queue.front());
        it->second.queue.pop_front();
        for (auto& o : process(connection, it->second, r)) out.push_back(std::move(o));
    }
}

bool ServerImpl::waiting() const { return !waiting_.empty() || !exports_.empty(); }

std::vector<Outgoing> ServerImpl::poll() {
    reap(false);
    std::vector<Outgoing> out = pollExports();
    const auto docs = host_.documents();
    std::vector<Waiting> pending;
    pending.swap(waiting_);
    std::vector<Waiting> keep;
    pollPending_ = &pending;
    pollKeep_ = &keep;
    for (auto& w : pending) {
        auto ci = conns_.find(w.connection);
        const auto named = jobs_.find(jobName(w.request));
        const bool kept = !w.job.empty() || (named != jobs_.end() && named->second.direct);
        if (ci == conns_.end() && !kept) {
            drop(w);
            continue;
        }
        Conn standIn;
        Conn& c = connOf(w, standIn);
        const DocumentEntry* d = nullptr;
        for (const auto& e : docs)
            if (e.id == w.document) d = &e;
        const Json id = w.request.value("id", Json());
        const bool holds = w.kind != "queued" && !(w.kind == "long" && !w.job.empty());
        auto release = [&](std::vector<Outgoing> lines) {
            for (auto& l : lines) out.push_back(std::move(l));
            if (ci != conns_.end() && holds) {
                ci->second.busy = false;
                for (auto& l : drain(w.connection)) out.push_back(std::move(l));
            }
        };
        if (!d || d->generation != w.generation) {
            drop(w);
            release(finish(w.connection, id, fail(Error("AGENT_DOCUMENT_GONE").with("document", w.document), 0), w.job, w.request));
            continue;
        }
        if (w.kind == "save") {
            Json answer = saveAnswer(c, *d, w);
            if (answer.is_null()) {
                keep.push_back(std::move(w));
                continue;
            }
            release(finish(w.connection, id, answer, w.job, w.request));
            continue;
        }
        if (w.kind == "queued") {
            keep.push_back(std::move(w));
            continue;
        }
        if (w.kind == "long") {
            if (!w.call->waitDone(0)) {
                keep.push_back(std::move(w));
                continue;
            }
            Json answer = endLong(c, *d, w);
            if (answer.is_null()) {
                keep.push_back(std::move(w));
                continue;
            }
            if (holds) c.busy = false;
            const uint64_t revBefore = w.revBefore;
            const Json request = w.request;
            const std::string job = w.job;
            w.kind.clear();
            for (auto& l : answerCall(w.connection, c, *d, std::move(w), std::move(answer), true, revBefore, request, job)) out.push_back(std::move(l));
            if (ci != conns_.end() && !c.busy)
                for (auto& l : drain(ci->first)) out.push_back(std::move(l));
            continue;
        }
        Session& s = *d->session;
        if (w.kind == "batch") {
            Json answer = stepBatch(c, *d, w);
            if (answer.is_null()) {
                keep.push_back(std::move(w));
                continue;
            }
            const std::string by = c.info.session;
            windowState(this).agentMethod = w.request.value("method", std::string("agent.batch"));
            release(finish(w.connection, id, withSelection(answer, w.document), w.job, w.request));
            for (auto& e : changed(by)) out.push_back(std::move(e));
            continue;
        }
        const Json params = w.request.value("params", Json::object());
        auto queryAnswer = [&](LongCall& q) {
            if (q.error) {
                const std::exception_ptr e = q.error;
                drop(w);
                std::rethrow_exception(e);
            }
            const Json r = q.answer;
            drop(w);
            return r;
        };
        auto queryDone = [&](const Json& r) {
            Json answer;
            if (w.kind == "after") {
                answer = w.answer;
                if (r.contains("bad")) answer = Json{{"error", r["bad"]}, {"revision", api::core(s).revision()}};
                if (!r["report"].empty()) answer["regen"] = r["report"];
                const auto& automatic = docs_[w.document].automatic;
                if (!w.before.is_null() && automatic.size() > w.automatic)
                    answer["automatic"] = Json(std::vector<Json>(automatic.begin() + long(w.automatic), automatic.end()));
            } else {
                answer = r.contains("result") ? ok(r["result"], api::core(s).revision()) : Json{{"error", r["error"]}, {"revision", api::core(s).revision()}};
            }
            release(finish(w.connection, id, withSelection(answer, w.document), w.job, w.request));
        };
        if (w.call) {
            if (!w.call->waitDone(0)) {
                keep.push_back(std::move(w));
                continue;
            }
            queryDone(queryAnswer(*w.call));
            continue;
        }
        if (!idle(*d)) {
            keep.push_back(std::move(w));
            continue;
        }
        if (w.kind != "start")
            if (auto q = startQuery(s, w)) {
                if (!q->waitDone(blockLimitMs_)) {
                    w.call = q;
                    keep.push_back(std::move(w));
                    continue;
                }
                w.call = q;
                queryDone(queryAnswer(*q));
                continue;
            }
        Json answer;
        if (w.kind == "start") {
            c.busy = false;
            for (auto& l : process(w.connection, c, w.request, w.job, w.granted)) out.push_back(std::move(l));
            if (ci != conns_.end() && !c.busy)
                for (auto& l : drain(w.connection)) out.push_back(std::move(l));
            continue;
        }
        auto answerOf = [&](const Result<Json>& r) { return r ? ok(*r, api::core(s).revision()) : fail(r.error(), api::core(s).revision()); };
        if (w.kind == "topology") answer = answerOf(agent::topology(s, params));
        else if (w.kind == "pick") answer = answerOf(agent::pick(s, params));
        else if (w.kind == "tree") answer = answerOf(agent::tree(s, params));
        else if (w.kind == "render") answer = answerOf(host_.render(w.document, params));
        else if (w.kind == "after") {
            answer = w.answer;
            const Json report = w.before.is_null() ? Json::object() : agent::regenReport(s, w.before, w.placements);
            const Json expect = w.request.value("expect", Json());
            if (!expect.is_null())
                if (auto bad = agent::checkExpect(expect, agent::metrics(s), report)) answer = fail(*bad, api::core(s).revision());
            if (!report.empty()) answer["regen"] = report;
            const auto& automatic = docs_[w.document].automatic;
            if (!w.before.is_null() && automatic.size() > w.automatic)
                answer["automatic"] = Json(std::vector<Json>(automatic.begin() + long(w.automatic), automatic.end()));
        }
        release(finish(w.connection, id, withSelection(answer, w.document), w.job, w.request));
    }
    for (auto& w : waiting_) keep.push_back(std::move(w));
    waiting_ = std::move(keep);
    pollPending_ = pollKeep_ = nullptr;
    for (size_t i = 0; i < waiting_.size();) {
        if (waiting_[i].kind != "queued" || longOn(waiting_[i].document)) {
            ++i;
            continue;
        }
        Waiting q = std::move(waiting_[i]);
        waiting_.erase(waiting_.begin() + long(i));
        const auto jt = jobs_.find(q.job);
        if (jt == jobs_.end() || jt->second.state != "running") continue;
        Conn standIn;
        for (auto& l : process(q.connection, connOf(q, standIn), q.request, q.job, q.granted)) out.push_back(std::move(l));
    }
    for (auto& e : changed("app")) out.push_back(std::move(e));
    for (auto& e : windowEvents()) out.push_back(std::move(e));
    return out;
}

std::vector<Outgoing> ServerImpl::pollExports() {
    std::vector<Outgoing> out;
    if (exports_.empty()) return out;
    const auto docs = host_.documents();
    std::vector<ExportWatch> keep;
    std::vector<ExportWatch> all;
    all.swap(exports_);
    for (auto& x : all) {
        const DocumentEntry* d = nullptr;
        for (const auto& e : docs)
            if (e.id == x.document && e.generation == x.generation) d = &e;
        Json answer;
        uint64_t revision = 0;
        if (!d) {
            answer = fail(Error("AGENT_DOCUMENT_GONE").with("document", x.document), 0);
        } else {
            revision = api::core(*d->session).revision();
            const auto st = session::exportStatus(*d->session, x.exportId);
            if (!st) {
                keep.push_back(x);
                continue;
            }
            if (*st) {
                Json report = Json::array();
                if (const auto r = session::exportReport(*d->session, x.exportId))
                    for (const auto& e : *r)
                        report.push_back({{"object", e.object}, {"label", e.label}, {"type", e.type}, {"kind", exchange::reportKindName(e.kind)}, {"reasons", e.reasons}});
                Json result = {{"export", x.exportId}, {"report", report}};
                if (const auto j = jobs_.find(x.job); j != jobs_.end()) {
                    const Json p = j->second.request.value("params", Json::object());
                    if (p.is_object() && p.value("path", Json()).is_string()) result["path"] = p["path"];
                }
                answer = ok(result, revision);
            } else {
                answer = fail(st->error(), revision);
            }
        }
        const auto j = jobs_.find(x.job);
        if (j == jobs_.end() || j->second.state == "cancelled") continue;
        const std::string owner = j->second.owner;
        for (auto& o : jobDone(x.job, answer)) out.push_back(std::move(o));
        Json event = {{"event", "jobFinished"}, {"job", x.job}, {"export", x.exportId}, {"document", x.document}, {"revision", revision},
                      {"ok", answer.contains("result")}};
        if (answer.contains("error")) event["error"] = answer["error"];
        const std::string line = event.dump();
        for (const auto& [conn, c] : conns_)
            if (c.hello && clientKey(c.info) == owner) out.push_back({conn, line});
    }
    for (auto& x : exports_) keep.push_back(std::move(x));
    exports_ = std::move(keep);
    return out;
}

bool ServerImpl::waitIdle(int timeoutMs) {
    bool all = true;
    for (const auto& w : waiting_)
        if (w.run && w.run->copy && !api::core(*w.run->copy).waitIdle(timeoutMs)) all = false;
    for (const auto& w : waiting_) {
        if (w.save && !w.save->waitDone(timeoutMs)) all = false;
        if (w.call && !w.call->waitDone(timeoutMs)) all = false;
        if (w.run && w.run->step && !w.run->step->waitDone(timeoutMs)) all = false;
    }
    const int64_t until = agent::nowMs() + timeoutMs;
    for (const auto& x : exports_)
        for (const auto& d : host_.documents()) {
            if (d.id != x.document || d.generation != x.generation) continue;
            while (!session::exportStatus(*d.session, x.exportId) && agent::nowMs() < until) std::this_thread::sleep_for(std::chrono::milliseconds(5));
            if (!session::exportStatus(*d.session, x.exportId)) all = false;
        }
    return all;
}

std::vector<Outgoing> ServerImpl::automaticEdit(const std::string& document, const Json& edit) {
    std::vector<Outgoing> out;
    uint64_t revision = 0;
    for (const auto& d : host_.documents())
        if (d.id == document) revision = api::core(*d.session).revision();
    docs_[document].automatic.push_back(edit);
    Json event = {{"event", "automaticEdit"}, {"document", document}, {"revision", revision}, {"by", "app"}};
    for (auto it = edit.begin(); it != edit.end(); ++it) event[it.key()] = it.value();
    const std::string line = event.dump();
    for (const auto& [conn, c] : conns_)
        if (c.hello) out.push_back({conn, line});
    return out;
}

std::vector<Outgoing> ServerImpl::accessDecided(int ticket, bool allowed, const std::string& decision) {
    auto it = asking_.find(ticket);
    if (it == asking_.end()) return {};
    Waiting w = std::move(it->second);
    asking_.erase(it);
    const auto jt = jobs_.find(w.job);
    if (jt == jobs_.end() || jt->second.state != "waitingForPermission") return {};
    jt->second.state = "running";
    const std::string shown = w.kind.rfind("doc:", 0) == 0 ? w.kind.substr(4) : w.kind;
    std::vector<Outgoing> out;
    const std::string event = Json{{"event", "accessAnswered"}, {"job", w.job}, {"path", shown}, {"document", w.document}, {"client", w.info.client},
                                   {"decision", decision.empty() ? std::string(allowed ? "allow" : "deny") : decision}}.dump();
    for (const auto& [conn, c] : conns_)
        if (c.hello && clientKey(c.info) == jt->second.owner) out.push_back({conn, event});
    if (!allowed) {
        if (const auto ci = conns_.find(w.connection); ci != conns_.end()) ci->second.denied.insert(w.kind);
        for (auto& o : jobDone(w.job, fail(Error("AGENT_ACCESS_DENIED").with("path", shown).with("client", w.info.client), 0))) out.push_back(std::move(o));
        return out;
    }
    std::set<std::string> granted = w.granted;
    granted.insert(w.kind);
    Conn standIn;
    for (auto& o : process(w.connection, connOf(w, standIn), w.request, w.job, granted)) out.push_back(std::move(o));
    return out;
}

std::vector<Outgoing> ServerImpl::accessRecheck(int ticket) {
    auto it = asking_.find(ticket);
    if (it == asking_.end()) return {};
    Waiting w = std::move(it->second);
    asking_.erase(it);
    const auto jt = jobs_.find(w.job);
    if (jt == jobs_.end() || jt->second.state != "waitingForPermission") return {};
    jt->second.state = "running";
    Conn standIn;
    return process(w.connection, connOf(w, standIn), w.request, w.job, w.granted);
}

std::optional<std::vector<Outgoing>> ServerImpl::checkAccess(int connection, Conn& c, const Json& request, const std::vector<std::string>& paths,
                                                         const std::string& document, uint64_t generation, uint64_t revision,
                                                         const std::string& job, const std::set<std::string>& granted) {
    const Json id = request.value("id", Json());
    for (const auto& p : paths) {
        const std::string key = p.empty() ? "doc:" + document : p;
        const std::string shown = p.empty() ? document : p;
        if (granted.count(key)) continue;
        const auto denied = [&] {
            return finish(connection, id, fail(Error("AGENT_ACCESS_DENIED").with("path", shown).with("client", c.info.client), revision), job, request);
        };
        if (c.denied.count(key)) return denied();
        const auto a = host_.access(c.info, p, document);
        if (a == Host::Access::Denied) return denied();
        if (a == Host::Access::Ask) {
            std::string name = job;
            if (name.empty()) {
                name = jobName(request);
                if (name.empty() || jobs_.count(name)) name = "j" + std::to_string(++jobCounter_);
            }
            Job& j = jobs_[name];
            if (j.seq == 0) j.seq = ++jobSeq_;
            j.owner = clientKey(c.info);
            j.request = request;
            j.direct = false;
            j.state = "waitingForPermission";
            j.path = shown;
            j.client = c.info.client;
            const int ticket = ++tickets_;
            Waiting w = waitingFor(connection, request, document, generation, key, name);
            w.info = c.info, w.bounded = c.bounded, w.granted = granted;
            asking_[ticket] = std::move(w);
            host_.askAccess(ticket, c.info, p, document);
            if (!job.empty()) return std::vector<Outgoing>{};
            return finish(connection, id, ok(jobState(name, "waitingForPermission", shown, c.info.client), revision), {}, Json());
        }
    }
    return std::nullopt;
}

bool ServerImpl::own(const Conn& c, const DocumentEntry& d) const {
    const auto it = owners_.find(d.id);
    return it != owners_.end() && it->second.generation == d.generation && it->second.client == ownerKey(c.info);
}

Json ServerImpl::documentInfo(const Conn& c, const DocumentEntry& d) const {
    const auto p = api::core(*d.session).path();
    return {{"id", d.id},
            {"path", p ? Json(*p) : Json()},
            {"title", d.title},
            {"revision", api::core(*d.session).revision()},
            {"modified", api::core(*d.session).document().modified},
            {"activeElement", api::core(*d.session).activeElement()},
            {"own", own(c, d)}};
}

Json ServerImpl::openRequest(Conn& c, const std::string& method, const Json& params, uint64_t revision) {
    std::optional<std::string> path;
    if (method == "agent.open") {
        path = params["path"].get<std::string>();
        const auto want = std::filesystem::path(*path).lexically_normal();
        for (const auto& d : host_.documents())
            if (const auto p = api::core(*d.session).path(); p && std::filesystem::path(*p).lexically_normal() == want) {
                Json info = documentInfo(c, d);
                info["opened"] = false;
                return ok(info, api::core(*d.session).revision());
            }
    }
    auto opened = host_.openDocument(path);
    if (!opened) return fail(opened.error(), revision);
    for (const auto& d : host_.documents())
        if (d.id == *opened) {
            owners_[d.id] = Owner{ownerKey(c.info), d.generation};
            Doc& dd = docs_[d.id];
            dd = Doc{};
            dd.generation = d.generation;
            dd.revision = api::core(*d.session).revision();
            c.baseline[d.id] = documentJson(*d.session);
            Json info = documentInfo(c, d);
            info["opened"] = true;
            return ok(info, api::core(*d.session).revision());
        }
    return fail(Error("AGENT_NO_DOCUMENT").with("document", *opened).with("open", std::vector<std::string>{}), revision);
}

Json ServerImpl::documentRequest(Conn& c, const DocumentEntry& d, const Json& params) {
    Session& s = *d.session;
    const uint64_t rev = api::core(s).revision();
    const bool mine = own(c, d);
    if (host_.documents().size() <= 1) return fail(Error("AGENT_LAST_DOCUMENT").with("document", d.id), rev);
    if (api::core(s).document().modified && !(mine && params.value("discard", false)))
        return fail(Error("AGENT_UNSAVED").with("document", d.id).with("own", mine ? std::string("true") : std::string("false")), rev);
    const std::string closed = d.id;
    if (const Status st = host_.closeDocument(closed); !st) return fail(st.error(), rev);
    docs_.erase(closed);
    owners_.erase(closed);
    for (auto& [conn, other] : conns_) other.baseline.erase(closed);
    return ok({{"closed", closed}}, rev);
}

Json ServerImpl::startSave(Conn& c, const DocumentEntry& d, const std::string& method, const Json& params, Waiting* wait) {
    Session& s = *d.session;
    const uint64_t rev = api::core(s).revision();
    if (!params.is_object()) return fail(invalid("params is an object", ""), rev);
    if (method != "agent.save")
        for (auto it = params.begin(); it != params.end(); ++it)
            if (it.key() != "path") return fail(invalid("unknown parameter " + it.key(), "/" + it.key()), rev);
    std::optional<std::string> path;
    if (params.contains("path") && !params["path"].is_null()) {
        if (!params["path"].is_string() || params["path"].get<std::string>().empty()) return fail(invalid("path is a file path", "/path"), rev);
        path = params["path"].get<std::string>();
    }
    auto call = std::make_shared<SaveCall>();
    const Status started = api::saveDocumentInBackground(s, path, [call](const Status& st) {
        {
            std::lock_guard lk(call->mu);
            call->status = st;
            call->done = true;
        }
        call->cv.notify_all();
    });
    if (!started) {
        Json answer = fail(started.error(), api::core(s).revision());
        if (method != "agent.save") journal(c, d, method, params, answer);
        return answer;
    }
    wait->kind = "save";
    wait->save = call;
    if (!call->waitDone(blockLimitMs_)) return Json();
    Json answer = saveAnswer(c, d, *wait);
    wait->kind.clear();
    wait->save.reset();
    return answer;
}

Json ServerImpl::saveAnswer(Conn& c, const DocumentEntry& d, Waiting& w) {
    if (!w.save->waitDone(0)) return Json();
    Status st = okStatus();
    {
        std::lock_guard lk(w.save->mu);
        st = w.save->status;
    }
    Session& s = *d.session;
    const std::string method = w.request.value("method", std::string());
    Json answer;
    if (!st) {
        answer = fail(st.error(), api::core(s).revision());
    } else {
        host_.documentSaved(d.id);
        answer = ok(method == "agent.save" ? documentInfo(c, d) : Json(), api::core(s).revision());
    }
    if (method != "agent.save") journal(c, d, method, w.request.value("params", Json::object()), answer);
    return answer;
}

std::string ServerImpl::agentStepName(const Conn& c, const DocumentEntry& d) {
    if (c.task && c.task->open && c.task->document == d.id && !c.task->title.empty()) return c.task->title;
    return c.info.client;
}

bool ServerImpl::canUndoAgent(const std::string& document) const {
    const auto it = docs_.find(document);
    if (it == docs_.end() || !it->second.lastTask || !it->second.lastTask->lastRevision) return false;
    for (const auto& d : const_cast<Host&>(host_).documents())
        if (d.id == document) return api::core(*d.session).revision() == *it->second.lastTask->lastRevision && api::core(*d.session).undoDepth() == it->second.lastTask->depth;
    return false;
}

Result<Json> ServerImpl::undoAgent(const std::string& document) {
    if (!canUndoAgent(document)) return Error("AGENT_TASK_NOT_LAST");
    for (const auto& d : host_.documents())
        if (d.id == document) {
            if (auto st = api::core(*d.session).undo(); !st) return st.error();
            docs_[document].lastTask.reset();
            return Json{{"revision", api::core(*d.session).revision()}};
        }
    return Error("AGENT_NO_DOCUMENT").with("document", document);
}

std::vector<Outgoing> ServerImpl::sync() { return inCall_ ? std::vector<Outgoing>{} : changed("app"); }

Json ServerImpl::windowNews(const std::string& document) {
    auto& pending = windowState(this).pending;
    const auto it = pending.find(document);
    if (it == pending.end()) return Json::array();
    Json news = std::move(it->second);
    pending.erase(it);
    return news;
}

std::vector<Outgoing> ServerImpl::windowEvents() {
    std::vector<Outgoing> out;
    api_net::Window* w = api_net::currentWindow();
    if (!w) return out;
    bool anyone = false;
    for (const auto& [conn, c] : conns_) anyone = anyone || c.hello;
    for (const auto& d : host_.documents()) {
        Json news = w->takeNew(d.id);
        if (news.empty()) continue;
        for (const auto& m : news) windowState(this).pending[d.id].push_back(m);
        if (!anyone) continue;
        const std::string line = Json{{"event", "windowMessage"}, {"document", d.id}, {"messages", news}}.dump();
        for (const auto& [conn, c] : conns_)
            if (c.hello) out.push_back({conn, line});
    }
    return out;
}

std::vector<Outgoing> ServerImpl::changed(const std::string& by) {
    std::vector<Outgoing> out;
    bool anyone = false;
    for (const auto& [conn, c] : conns_) anyone = anyone || c.hello;
    for (const auto& d : host_.documents()) {
        Doc& dd = docs_[d.id];
        if (dd.generation != d.generation) {
            dd = Doc{};
            dd.generation = d.generation;
        }
        const uint64_t rev = api::core(*d.session).revision();
        if (rev == dd.revision) continue;
        dd.revision = rev;
        if (by != "app")
            if (api_net::Window* w = api_net::currentWindow()) w->agentChanged(d.id, windowState(this).agentMethod, rev);
        if (!anyone) continue;
        const Json now = documentJson(*d.session);
        const Json event = {{"event", "documentChanged"}, {"document", d.id}, {"revision", rev}, {"by", by},
                            {"features", dd.features.is_null() ? std::vector<std::string>{} : agent::changedFeatures(dd.features, now)}};
        dd.features = now;
        const std::string line = event.dump();
        for (const auto& [conn, c] : conns_)
            if (c.hello) out.push_back({conn, line});
    }
    return out;
}

void forgetWindowState(const void* server) {
    std::lock_guard lk(g_windowStatesMu);
    windowStates().erase(server);
}

}
