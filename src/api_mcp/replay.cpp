// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_mcp/record.h"

#include "api_mcp/record_detail.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace construe::api_mcp {

namespace {

std::optional<Json> some(Json v) { return std::optional<Json>(std::in_place, std::move(v)); }

std::string shown(const Json& v) {
    std::string s = v.dump();
    if (s.size() > 300) s = s.substr(0, 300) + "…";
    return s;
}

std::string kindOf(const Json& v) {
    if (v.is_object()) return "an object";
    if (v.is_array()) return "a list";
    if (v.is_null()) return "nothing";
    return shown(v);
}

std::vector<std::string> pointer(const std::string& p) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < p.size()) {
        if (p[i] != '/') return {};
        const size_t j = p.find('/', i + 1);
        out.push_back(p.substr(i + 1, j == std::string::npos ? std::string::npos : j - i - 1));
        if (j == std::string::npos) break;
        i = j;
    }
    return out;
}

bool matches(const std::vector<std::string>& patterns, const std::string& path) {
    const auto p = pointer(path);
    for (const auto& pattern : patterns) {
        const auto q = pointer(pattern);
        if (q.size() != p.size()) continue;
        bool same = true;
        for (size_t i = 0; i < q.size() && same; ++i) same = q[i] == "*" || q[i] == p[i];
        if (same) return true;
    }
    return false;
}

struct Comparison {
    const std::vector<std::string>& ignore;
    const std::vector<std::string>& loose;

    std::optional<Divergence> differ(const std::string& path, const std::string& expected, const std::string& actual) const {
        Divergence d;
        d.path = path.empty() ? "/" : path;
        d.expected = expected;
        d.actual = actual;
        return d;
    }

    std::vector<std::string> keys(const Json& o, const std::string& path) const {
        std::vector<std::string> k;
        for (auto it = o.begin(); it != o.end(); ++it)
            if (!isVolatileKey(it.key()) && !matches(ignore, path + "/" + it.key())) k.push_back(it.key());
        std::sort(k.begin(), k.end());
        return k;
    }

    std::optional<Divergence> scalar(const Json& e, const Json& a, const std::string& path, const std::string& key) const {
        if (key == "code" || key == "status" || key == "state") {
            if (e != a) return differ(path, shown(e), shown(a));
            return std::nullopt;
        }
        if ((key == "volume" || key == "bbox") && e.is_number()) {
            if (!a.is_number()) return differ(path, shown(e), shown(a));
            const double x = e.get<double>(), y = a.get<double>();
            const double tol = key == "volume" ? REPLAY_TOL * std::max(std::abs(x), 1.0) : REPLAY_TOL;
            if (std::abs(x - y) > tol) return differ(path, shown(e), shown(a));
            return std::nullopt;
        }
        if (key == "bodies" && e.is_number()) {
            if (e != a) return differ(path, shown(e), shown(a));
        }
        return std::nullopt;
    }

    std::optional<Divergence> compare(const Json& e, const Json& a, const std::string& path, const std::string& key) const {
        if (matches(ignore, path)) return std::nullopt;
        if (e.is_object()) {
            if (!a.is_object()) return differ(path, "an object", kindOf(a));
            const auto ke = keys(e, path), ka = keys(a, path);
            if (ke != ka) {
                std::vector<std::string> missing, extra;
                std::set_difference(ke.begin(), ke.end(), ka.begin(), ka.end(), std::back_inserter(missing));
                std::set_difference(ka.begin(), ka.end(), ke.begin(), ke.end(), std::back_inserter(extra));
                return differ(path, "the keys " + Json(missing).dump() + (missing.empty() ? "" : " too"),
                              extra.empty() ? "without them" : "the keys " + Json(extra).dump() + " too");
            }
            for (const auto& k : ke)
                if (auto d = compare(e[k], a[k], path + "/" + k, k)) return d;
            return std::nullopt;
        }
        if (e.is_array()) {
            if (!a.is_array()) return differ(path, "a list", kindOf(a));
            if (matches(loose, path)) return std::nullopt;
            if (e.size() != a.size()) return differ(path, std::to_string(e.size()) + " items", std::to_string(a.size()) + " items");
            std::vector<bool> used(a.size(), false);
            for (size_t i = 0; i < e.size(); ++i) {
                const std::string at = path + "/" + std::to_string(i);
                std::optional<Divergence> first = compare(e[i], a[i], at, key);
                if (!first && !used[i]) {
                    used[i] = true;
                    continue;
                }
                bool found = false;
                for (size_t j = 0; j < a.size() && !found; ++j)
                    if (!used[j] && j != i && !compare(e[i], a[j], at, key)) used[j] = found = true;
                if (found) continue;
                if (first) return first;
                for (size_t j = 0; j < a.size(); ++j)
                    if (!used[j])
                        if (auto d = compare(e[i], a[j], at, key)) return d;
                return differ(at, shown(e[i]), "no matching item");
            }
            return std::nullopt;
        }
        return scalar(e, a, path, key);
    }
};

std::optional<Divergence> expected(const Json& e, const Json& a, const std::string& path) {
    auto differ = [&](const std::string& x, const std::string& y) {
        Divergence d;
        d.path = path.empty() ? "/" : path;
        d.expected = x;
        d.actual = y;
        return d;
    };
    if (e.is_object()) {
        if (!a.is_object()) return differ("an object", kindOf(a));
        for (auto it = e.begin(); it != e.end(); ++it) {
            if (!a.contains(it.key())) return differ(shown(it.value()), "no " + it.key());
            if (auto d = expected(it.value(), a[it.key()], path + "/" + it.key())) return d;
        }
        return std::nullopt;
    }
    if (e.is_array()) {
        if (!a.is_array() || a.size() != e.size()) return differ(shown(e), shown(a));
        for (size_t i = 0; i < e.size(); ++i)
            if (auto d = expected(e[i], a[i], path + "/" + std::to_string(i))) return d;
        return std::nullopt;
    }
    if (e.is_number() && a.is_number()) {
        const double x = e.get<double>(), y = a.get<double>();
        if (std::abs(x - y) > REPLAY_TOL * std::max(std::abs(x), 1.0)) return differ(shown(e), shown(a));
        return std::nullopt;
    }
    if (e != a) return differ(shown(e), shown(a));
    return std::nullopt;
}

}

std::optional<Divergence> compareResults(const Json& recorded, const Json& actual, const std::vector<std::string>& ignore,
                                         const std::vector<std::string>& loose) {
    const Comparison c{ignore, loose};
    if (recorded.value("isError", false) != actual.value("isError", false))
        return c.differ("/isError", shown(recorded.value("isError", false)), shown(actual.value("isError", false)) + " " + shown(actual.value("text", Json())));
    if (auto d = c.compare(recorded.value("text", Json()), actual.value("text", Json()), "", "")) return d;
    if (recorded.contains("image")) {
        if (!actual.contains("image")) return c.differ("/image", "a picture", "none");
        for (const char* k : {"mimeType", "width", "height"})
            if (recorded["image"].value(k, Json()) != actual["image"].value(k, Json()))
                return c.differ(std::string("/image/") + k, shown(recorded["image"].value(k, Json())), shown(actual["image"].value(k, Json())));
    }
    return std::nullopt;
}

std::optional<Divergence> compareExpectation(const Json& expect, const Json& actual) {
    if (expect.contains("isError") && expect["isError"] != actual.value("isError", false)) {
        Divergence d;
        d.path = "/isError";
        d.expected = shown(expect["isError"]);
        d.actual = shown(actual.value("isError", false)) + " " + shown(actual.value("text", Json()));
        return d;
    }
    if (expect.contains("text"))
        if (auto d = expected(expect["text"], actual.value("text", Json()), "")) return d;
    if (expect.contains("image"))
        if (auto d = expected(expect["image"], actual.value("image", Json()), "/image")) return d;
    return std::nullopt;
}

ReplayCore::ReplayCore(Json recording, std::string work) : recording_(std::move(recording)), work_(std::move(work)) {
    std::replace(work_.begin(), work_.end(), '\\', '/');
    while (work_.size() > 1 && work_.back() == '/') work_.pop_back();
    calls_ = recording_.value("calls", Json::array());
}

std::optional<Json> ReplayCore::lookup(const std::string& ref) const {
    if (ref == "work") return some(work_);
    if (ref.rfind("pid", 0) == 0 && ref.size() > 3 && ref.find_first_not_of("0123456789", 3) == std::string::npos) {
        const size_t k = std::stoul(ref.substr(3));
        if (k >= 1 && k <= pids_.size()) return some(pids_[k - 1]);
        return std::nullopt;
    }
    std::vector<std::string> path;
    for (size_t i = 0;;) {
        const size_t dot = ref.find('.', i);
        path.push_back(ref.substr(i, dot == std::string::npos ? std::string::npos : dot - i));
        if (dot == std::string::npos) break;
        i = dot + 1;
    }
    if (path.empty() || path[0].empty() || path[0].find_first_not_of("0123456789") != std::string::npos) return std::nullopt;
    const int n = std::stoi(path[0]);
    for (const auto* source : {&actual_, &firstText_}) {
        const auto it = source->find(n);
        if (it == source->end()) continue;
        const Json* node = &it->second;
        bool found = true;
        for (size_t i = 1; i < path.size() && found; ++i) {
            if (node->is_object() && node->contains(path[i])) node = &(*node)[path[i]];
            else if (node->is_array() && !path[i].empty() && path[i].find_first_not_of("0123456789") == std::string::npos && std::stoul(path[i]) < node->size())
                node = &(*node)[std::stoul(path[i])];
            else found = false;
        }
        if (found) return some(*node);
    }
    return std::nullopt;
}

std::optional<Json> ReplayCore::resolve(const Json& value, std::string& missing) const {
    if (value.is_object()) {
        Json o = Json::object();
        for (auto it = value.begin(); it != value.end(); ++it) {
            auto v = resolve(it.value(), missing);
            if (!v) return std::nullopt;
            o[it.key()] = std::move(*v);
        }
        return some(std::move(o));
    }
    if (value.is_array()) {
        Json a = Json::array();
        for (const auto& x : value) {
            auto v = resolve(x, missing);
            if (!v) return std::nullopt;
            a.push_back(std::move(*v));
        }
        return some(std::move(a));
    }
    if (!value.is_string()) return some(value);
    const std::string s = value.get<std::string>();
    if (s.find("${") == std::string::npos) return some(value);
    if (s.rfind("${", 0) == 0 && s.find('}') == s.size() - 1 && s.find("${", 2) == std::string::npos) {
        const std::string ref = s.substr(2, s.size() - 3);
        auto v = lookup(ref);
        if (!v) missing = ref;
        return v;
    }
    std::string out;
    for (size_t i = 0; i < s.size();) {
        const size_t open = s.find("${", i);
        if (open == std::string::npos) {
            out += s.substr(i);
            break;
        }
        const size_t close = s.find('}', open);
        if (close == std::string::npos) {
            out += s.substr(i);
            break;
        }
        out += s.substr(i, open - i);
        const std::string ref = s.substr(open + 2, close - open - 2);
        const auto v = lookup(ref);
        if (!v) {
            missing = ref;
            return std::nullopt;
        }
        out += v->is_string() ? v->get<std::string>() : v->dump();
        i = close + 1;
    }
    return some(out);
}

void ReplayCore::fail(size_t entry, std::string path, std::string expectedText, std::string actualText) {
    if (divergence_) return;
    Divergence d;
    for (size_t i = std::min(entry + 1, calls_.size()); i-- > 0;)
        if (calls_[i].contains("n")) {
            d.call = calls_[i]["n"].get<int>();
            d.tool = calls_[i].value("tool", std::string());
            break;
        }
    if (calls_.size() > entry && calls_[entry].contains("person")) d.tool = "window";
    d.path = std::move(path);
    d.expected = std::move(expectedText);
    d.actual = std::move(actualText);
    divergence_ = d;
}

std::string ReplayCore::send(const std::string& tool, const Json& args, Flight f, int64_t nowMs) {
    const int id = ++nextId_;
    f.since = nowMs;
    flights_[id] = f;
    return Json{{"jsonrpc", "2.0"}, {"id", id}, {"method", "tools/call"}, {"params", {{"name", tool}, {"arguments", args}}}}.dump();
}

ReplayCore::Step ReplayCore::next(int64_t nowMs) {
    Step step;
    if (done_) {
        step.kind = Step::Kind::Done;
        return step;
    }
    if (!initSent_) {
        initSent_ = true;
        initId_ = ++nextId_;
        initSince_ = nowMs;
        step.kind = Step::Kind::Send;
        step.line = Json{{"jsonrpc", "2.0"},
                         {"id", initId_},
                         {"method", "initialize"},
                         {"params", {{"protocolVersion", "2025-06-18"}, {"capabilities", Json::object()},
                                     {"clientInfo", {{"name", recording_.value("client", std::string("mcp"))}, {"version", "replay"}}}}}}
                        .dump();
        return step;
    }
    if (!initDone_) {
        if (nowMs - initSince_ > REPLAY_WAIT_MS) fail(0, "/", "the answer of initialize", "none");
        if (divergence_) return next(nowMs);
        return step;
    }
    if (divergence_) {
        done_ = true;
        step.kind = Step::Kind::Done;
        return step;
    }
    if (!polls_.empty()) {
        Poll p = polls_.front();
        polls_.erase(polls_.begin());
        step.kind = Step::Kind::Send;
        step.line = send("construe_job", {{"job", p.flight.job}, {"wait", true}}, p.flight, nowMs);
        return step;
    }
    if (deciding_) return step;
    if (!awaitedDecision_.empty()) {
        if (nowMs - decisionSince_ > REPLAY_WAIT_MS) {
            fail(decisionEntry_, "/person", "the decision reaching the agent", "none");
            return next(nowMs);
        }
        return step;
    }
    while (true) {
        for (const auto& [id, f] : flights_)
            if (f.before <= pos_) {
                if (nowMs - f.since > REPLAY_WAIT_MS) {
                    fail(f.entry, "/", "an answer", "none within " + std::to_string(REPLAY_WAIT_MS / 1000) + " s");
                    return next(nowMs);
                }
                return step;
            }
        if (pos_ >= calls_.size()) {
            done_ = true;
            step.kind = Step::Kind::Done;
            return step;
        }
        const size_t at = pos_;
        const Json& e = calls_[at];
        if (e.contains("notification")) {
            ++pos_;
            continue;
        }
        if (e.contains("person")) {
            std::string missing;
            const auto path = resolve(e["person"].value("path", Json("")), missing);
            if (!path || !path->is_string()) {
                fail(at, "/person/path", "a value of ${" + missing + "}", "none");
                return next(nowMs);
            }
            ++pos_;
            deciding_ = true;
            decisionEntry_ = at;
            step.kind = Step::Kind::Decide;
            step.path = path->get<std::string>();
            step.decision = e["person"].value("decision", std::string());
            return step;
        }
        const int n = e["n"].get<int>();
        const std::string tool = e.value("tool", std::string());
        std::string missing;
        const auto args = resolve(e.value("args", Json::object()), missing);
        if (!args) {
            const std::string ref = missing.substr(0, missing.find('.'));
            const bool digits = !ref.empty() && ref.find_first_not_of("0123456789") == std::string::npos;
            if (tool == "construe_job" && digits && early_.count(std::stoi(ref))) {
                const Json direct = actual_[std::stoi(ref)];
                const Json recorded = field(field(e, "answer"), "text");
                Json done = {{"job", "replayed"}, {"state", "done"}};
                if (direct.is_object())
                    for (auto it = direct.begin(); it != direct.end(); ++it) done[it.key()] = it.value();
                actual_[n] = recorded.is_object() && recorded.contains("state") ? done : Json{{"result", done}};
                ++replayed_;
                ++pos_;
                continue;
            }
            fail(at, "/args", "a value of ${" + missing + "}", "none in the answers of this run");
            return next(nowMs);
        }
        ++pos_;
        Flight f;
        f.entry = at;
        size_t overlap = e.value("overlap", size_t(0)), before = pos_;
        while (overlap > 0 && before < calls_.size()) {
            if (!calls_[before].contains("notification")) --overlap;
            ++before;
        }
        f.before = before;
        step.kind = Step::Kind::Send;
        step.line = send(tool, *args, f, nowMs);
        return step;
    }
}

void ReplayCore::fromBridge(const std::string& line, int64_t nowMs) {
    Json m;
    try {
        m = Json::parse(line);
    } catch (...) {
        return;
    }
    if (!m.is_object()) return;
    if (!m.contains("id")) {
        const Json data = field(field(m, "params"), "data");
        if (data.is_object() && data.value("event", std::string()) == "accessAnswered") awaitedDecision_.clear();
        return;
    }
    if (!m["id"].is_number_integer()) return;
    const int id = m["id"].get<int>();
    if (id == initId_) {
        initDone_ = true;
        return;
    }
    const auto it = flights_.find(id);
    if (it == flights_.end()) return;
    const Flight f = it->second;
    flights_.erase(it);
    const Json result = m.contains("result") ? resultOf(m["result"]) : Json{{"isError", true}, {"text", m.value("error", Json())}};
    answered(f, result, nowMs);
}

void ReplayCore::answered(Flight f, const Json& result, int64_t ) {
    const Json& e = calls_[f.entry];
    const int n = e["n"].get<int>();
    const std::string tool = e.value("tool", std::string());
    std::function<void(const Json&)> pids = [&](const Json& v) {
        if (v.is_object()) {
            for (auto it = v.begin(); it != v.end(); ++it) {
                if (it.key() == "pid" && it.value().is_number_integer() &&
                    std::find(pids_.begin(), pids_.end(), it.value().get<long long>()) == pids_.end())
                    pids_.push_back(it.value().get<long long>());
                pids(it.value());
            }
        } else if (v.is_array()) {
            for (const auto& x : v) pids(x);
        }
    };
    pids(result.value("text", Json()));
    if (!f.poll) firstText_[n] = result.value("text", Json());
    const bool hasRecord = e.contains("answer") || e.contains("expect");
    const Json recorded = e.value("answer", Json());
    const auto [recordedJob, recordedState] = jobStateOf(field(recorded, "text"));
    const auto [job, state] = jobStateOf(result.value("text", Json()));
    const bool recordedEnd = hasRecord && recordedState != "running" && recordedState != "waitingForPermission";
    const bool unfinished = state == "running" || (state == "waitingForPermission" && tool == "construe_job" && recordedState != state);
    if (recordedEnd && unfinished && !result.value("isError", false)) {
        if (f.polls >= REPLAY_POLLS) {
            fail(f.entry, "/", "the end of the job " + job, "still " + state);
            return;
        }
        Flight p = f;
        p.poll = true;
        p.polls = f.polls + 1;
        p.job = job;
        polls_.push_back({p});
        return;
    }
    const Json end = f.poll && tool != "construe_job" ? unwrapJob(result) : result;
    actual_[n] = end.value("text", Json());
    ++replayed_;
    if (!hasRecord) return;
    if (recordedState == "running" && state != "running") {
        early_.insert(n);
        return;
    }
    std::optional<Divergence> d;
    if (e.contains("expect")) {
        d = compareExpectation(e["expect"], end);
    } else {
        std::vector<std::string> ignore;
        for (const auto& p : e.value("ignore", Json::array()))
            if (p.is_string()) ignore.push_back(p.get<std::string>());
        std::vector<std::string> loose;
        if (tool == "construe_documents" || tool == "construe_start") loose = {"/result/documents", "/result/instances", "/result/instances/*/documents"};
        d = compareResults(recorded, end, ignore, loose);
    }
    if (d) fail(f.entry, d->path, d->expected, d->actual);
}

void ReplayCore::decided(bool ok, const std::string& detail, int64_t nowMs) {
    deciding_ = false;
    if (!ok) {
        fail(decisionEntry_, "/person", "a window to answer", detail);
        return;
    }
    awaitedDecision_ = "decision";
    decisionSince_ = nowMs;
}

std::string ReplayCore::report() const {
    if (!done_) return "not finished";
    if (!divergence_) return "passed: " + std::to_string(replayed_) + " calls";
    const auto& d = *divergence_;
    return "call " + std::to_string(d.call) + " (" + d.tool + "): " + d.path + ": expected " + d.expected + ", got " + d.actual;
}

}
