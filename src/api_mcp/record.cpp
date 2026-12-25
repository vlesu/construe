// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_mcp/record.h"
#include "api_mcp/record_format.h"

#include "api_mcp/record_detail.h"
#include "base_util/base64.h"
#include "base_util/files.h"

#include <algorithm>
#include <fstream>
#include <system_error>

namespace construe::api_mcp {

namespace {

Json imageSummary(const Json& block) {
    Json s = {{"mimeType", block.value("mimeType", std::string())}};
    const std::string data = block.value("data", std::string());
    size_t bytes = data.size() / 4 * 3;
    if (data.size() >= 1 && data.back() == '=') --bytes;
    if (data.size() >= 2 && data[data.size() - 2] == '=') --bytes;
    s["bytes"] = bytes;
    if (data.size() >= 44)
        if (const auto head = base64Decode(std::string_view(data).substr(0, 44)); head && head->size() >= 24 && head->compare(12, 4, "IHDR") == 0) {
            auto be = [&](size_t at) {
                uint32_t v = 0;
                for (size_t i = 0; i < 4; ++i) v = (v << 8) | uint8_t((*head)[at + i]);
                return v;
            };
            s["width"] = be(16);
            s["height"] = be(20);
        }
    return s;
}

Json textValue(const std::string& text) {
    try {
        return Json::parse(text);
    } catch (...) {
        return text;
    }
}

}

Json resultOf(const Json& toolResult) {
    Json r = {{"isError", toolResult.value("isError", false)}};
    for (const auto& block : toolResult.value("content", Json::array())) {
        if (!block.is_object()) continue;
        const std::string type = block.value("type", std::string());
        if (type == "text" && !r.contains("text")) r["text"] = textValue(block.value("text", std::string()));
        if (type == "image" && !r.contains("image")) r["image"] = imageSummary(block);
    }
    if (!r.contains("text")) r["text"] = nullptr;
    return r;
}

std::string pendingJob(const Json& text) {
    const auto [job, state] = jobStateOf(text);
    return state == "running" ? job : std::string();
}

Json unwrapJob(const Json& result) {
    const Json& t = result.value("text", Json());
    if (!t.is_object()) return result;
    Json direct;
    Json inner;
    if (t.value("state", Json()) == "done" && t.contains("job")) inner = t;
    else if (t.value("result", Json()).is_object() && t["result"].value("state", Json()) == "done" && t["result"].contains("job"))
        inner = t["result"];
    else return result;
    if (inner.contains("error")) return Json{{"isError", true}, {"text", inner["error"]}};
    for (auto it = inner.begin(); it != inner.end(); ++it)
        if (it.key() != "job" && it.key() != "state") direct[it.key()] = it.value();
    return Json{{"isError", false}, {"text", direct}};
}

std::optional<std::string> recordingError(const Json& recording) {
    if (!recording.is_object() || !recording.contains("construeMcp"))
        return "MCP_RECORD_FORMAT: not a recording of an MCP session (no construeMcp)";
    const Json& v = recording["construeMcp"];
    if (!v.is_number_integer() || v.get<int>() != RECORD_FORMAT)
        return "MCP_RECORD_FORMAT: the recording has the version " + v.dump() + ", this program replays the version " + std::to_string(RECORD_FORMAT) +
               ": record it again";
    if (!recording.value("calls", Json()).is_array()) return "MCP_RECORD_FORMAT: calls is a list";
    std::set<int> numbers;
    size_t i = 0;
    for (const auto& e : recording["calls"]) {
        const std::string at = "MCP_RECORD_FORMAT: entry " + std::to_string(i++) + " of calls: ";
        if (!e.is_object()) return at + "not an object";
        if (e.contains("person")) {
            const Json& p = e["person"];
            if (!p.is_object() || !p.value("path", Json()).is_string() || !isDecision(p.value("decision", Json())))
                return at + "person is {decision: allowFile | allowFolder | deny, path}";
            continue;
        }
        if (e.contains("notification")) continue;
        if (!e.value("n", Json()).is_number_integer() || !e.value("tool", Json()).is_string() || !e.value("args", Json()).is_object())
            return at + "a call is {n, tool, args, answer?}";
        if (!numbers.insert(e["n"].get<int>()).second) return at + "the number " + e["n"].dump() + " is not unique";
        if (e.contains("ignore") && !e["ignore"].is_array()) return at + "ignore is a list of JSON pointers";
        if (e.contains("overlap") && !e["overlap"].is_number_unsigned()) return at + "overlap is a number of entries";
    }
    return std::nullopt;
}

std::string recordingText(const Json& recording) {
    std::string out = "{\n";
    for (auto it = recording.begin(); it != recording.end(); ++it) {
        if (it.key() == "calls") continue;
        out += "  " + Json(it.key()).dump() + ": " + it.value().dump() + ",\n";
    }
    out += "  \"calls\": [";
    const Json calls = recording.value("calls", Json::array());
    for (size_t i = 0; i < calls.size(); ++i) out += (i ? ",\n    " : "\n    ") + calls[i].dump();
    out += calls.empty() ? "]\n}\n" : "\n  ]\n}\n";
    return out;
}

void Recorder::start(std::string file, std::string title, std::string build, std::string work, std::string client) {
    *this = Recorder();
    client_ = std::move(client);
    active_ = true;
    file_ = std::move(file);
    title_ = std::move(title);
    build_ = std::move(build);
    work_ = std::move(work);
    std::replace(work_.begin(), work_.end(), '\\', '/');
    while (work_.size() > 1 && work_.back() == '/') work_.pop_back();
    write();
}

void Recorder::stop() {
    if (!active_) return;
    write();
    active_ = false;
}

Json Recorder::recording() const {
    return {{"construeMcp", RECORD_FORMAT}, {"title", title_}, {"build", build_}, {"client", client_},
            {"programs", programs_.value_or(1)}, {"calls", calls_}};
}

Json Recorder::normalized(const Json& value) const {
    if (value.is_object()) {
        Json o = Json::object();
        for (auto it = value.begin(); it != value.end(); ++it)
            if (!isVolatileKey(it.key())) o[it.key()] = normalized(it.value());
        return o;
    }
    if (value.is_array()) {
        Json a = Json::array();
        for (const auto& v : value) a.push_back(normalized(v));
        return a;
    }
    if (value.is_string() && !work_.empty()) return workVariable(value.get<std::string>(), work_);
    return value;
}

std::string Recorder::withVariables(const std::string& s) {
    std::string text = work_.empty() ? s : workVariable(s, work_);
    std::string out;
    const auto parts = tokens(text);
    for (size_t i = 0; i < parts.size(); ++i) {
        const auto& [token, isToken] = parts[i];
        if (!isToken) {
            out += token;
            continue;
        }
        if (const auto k = known_.find(token); k != known_.end()) {
            out += "${" + k->second + "}";
            continue;
        }
        const bool numeric = std::all_of(token.begin(), token.end(), [](char c) { return c >= '0' && c <= '9'; });
        if (isId(token)) {
            clientValues_.insert(token);
        } else if (numeric && token.size() < 19 && i + 1 < parts.size() && parts[i + 1].second == false && parts[i + 1].first.front() == ':') {
            const long long v = std::stoll(token);
            if (const auto p = std::find(pids_.begin(), pids_.end(), v); p != pids_.end()) {
                out += "${pid" + std::to_string(p - pids_.begin() + 1) + "}";
                continue;
            }
        }
        out += token;
    }
    return out;
}

Json Recorder::variables(const Json& value, const std::string& key) {
    if (value.is_object()) {
        Json o = Json::object();
        for (auto it = value.begin(); it != value.end(); ++it) o[it.key()] = variables(it.value(), it.key());
        return o;
    }
    if (value.is_array()) {
        Json a = Json::array();
        for (const auto& v : value) a.push_back(variables(v, key));
        return a;
    }
    if (value.is_string()) {
        const std::string s = value.get<std::string>();
        if (const auto k = known_.find(s); k != known_.end()) return "${" + k->second + "}";
        return withVariables(s);
    }
    if (value.is_number_integer() && key == "expectRevision")
        if (const auto r = revisions_.find(value.get<long long>()); r != revisions_.end()) return "${" + std::to_string(r->second) + ".revision}";
    if (value.is_number_integer() && key == "instance")
        if (const auto p = std::find(pids_.begin(), pids_.end(), value.get<long long>()); p != pids_.end())
            return "${pid" + std::to_string(p - pids_.begin() + 1) + "}";
    return value;
}

void Recorder::learn(int n, const Json& value, const std::string& path) {
    if (value.is_object()) {
        for (auto it = value.begin(); it != value.end(); ++it) {
            if (it.key() == "pid" && it.value().is_number_integer()) {
                const long long pid = it.value().get<long long>();
                if (std::find(pids_.begin(), pids_.end(), pid) == pids_.end()) pids_.push_back(pid);
                continue;
            }
            if (!referenceable(it.key())) continue;
            learn(n, it.value(), path + "." + it.key());
        }
        return;
    }
    if (value.is_array()) {
        for (size_t i = 0; i < value.size(); ++i) learn(n, value[i], path + "." + std::to_string(i));
        return;
    }
    if (!value.is_string()) return;
    const std::string s = value.get<std::string>();
    if ((isId(s) || isLibraryCopy(s)) && !clientValues_.count(s) && !known_.count(s)) known_[s] = path;
}

void Recorder::fromClient(const Json& message, size_t programs) {
    if (!active_ || !message.is_object()) return;
    const std::string method = message.value("method", std::string());
    if (method == "initialize") {
        const Json& p = message.value("params", Json::object());
        if (p.is_object() && p.value("clientInfo", Json()).is_object()) client_ = p["clientInfo"].value("name", client_);
        return;
    }
    if (method != "tools/call" || !message.contains("id")) return;
    const Json params = message.value("params", Json::object());
    if (!params.is_object() || !params.value("name", Json()).is_string()) return;
    const std::string tool = params["name"].get<std::string>();
    if (tool == "construe_record" || tool == "construe_report") return;
    if (!programs_) programs_ = programs;
    const Json args = params.value("arguments", Json::object());
    Json entry = {{"n", int(++count_)}, {"tool", tool}, {"args", variables(args.is_object() ? args : Json::object(), "")}};
    pending_[message["id"].dump()] = calls_.size();
    calls_.push_back(std::move(entry));
}

void Recorder::toClient(const std::string& line) {
    if (!active_) return;
    Json m;
    try {
        m = Json::parse(line);
    } catch (...) {
        return;
    }
    if (!m.is_object()) return;
    if (!m.contains("id")) {
        const Json data = field(field(m, "params"), "data");
        if (m.value("method", std::string()) != "notifications/message" || !data.is_object()) return;
        if (data.value("event", std::string()) == "accessAnswered") {
            Json person = {{"decision", data.value("decision", std::string())},
                           {"path", work_.empty() ? data.value("path", std::string()) : workVariable(data.value("path", std::string()), work_)}};
            if (data.value("job", Json()).is_string()) person["job"] = variables(data["job"], "job");
            if (!calls_.empty() && calls_.back().contains("person") && calls_.back()["person"].value("decision", Json()) == person["decision"]) return;
            calls_.push_back({{"person", person}});
        } else {
            calls_.push_back({{"notification", normalized(data)}});
        }
        write();
        return;
    }
    const auto it = pending_.find(m["id"].dump());
    if (it == pending_.end()) return;
    const size_t at = it->second;
    pending_.erase(it);
    Json& entry = calls_[at];
    Json result = m.contains("result") ? resultOf(m["result"]) : Json{{"isError", true}, {"text", m.value("error", Json())}};
    const int n = entry["n"].get<int>();
    learn(n, result["text"], std::to_string(n));
    if (result["text"].is_object() && result["text"].value("revision", Json()).is_number_integer())
        revisions_[result["text"]["revision"].get<long long>()] = n;
    entry["answer"] = normalized(result);
    size_t overlap = 0;
    for (size_t i = at + 1; i < calls_.size(); ++i)
        if (!calls_[i].contains("notification")) ++overlap;
    if (overlap) entry["overlap"] = overlap;
    write();
}

void Recorder::write() {
    if (file_.empty()) return;
    const std::filesystem::path target = u8path(file_);
    std::filesystem::path tmp = target;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        const std::string text = recordingText(recording());
        if (!f || !f.write(text.data(), std::streamsize(text.size()))) {
            writeError_ = "cannot write " + file_;
            return;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, target, ec);
    writeError_ = ec ? "cannot write " + file_ + ": " + ec.message() : std::string();
}

int recordFormat() { return RECORD_FORMAT; }

}
