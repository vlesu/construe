// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_mcp/bridge.h"

#include "api_mcp/bounded.h"
#include "api_mcp/guide.h"
#include "base_util/files.h"

#include <algorithm>
#include <filesystem>
#include <random>
#include <system_error>

namespace construe::api_mcp {

namespace {

const char* CATALOG_VERSION = "9.0";

Json str(const std::string& d) { return {{"type", "string"}, {"description", d}}; }
Json obj(const std::string& d) { return {{"type", "object"}, {"description", d}}; }
Json integer(const std::string& d) { return {{"type", "integer"}, {"description", d}}; }
Json boolean(const std::string& d) { return {{"type", "boolean"}, {"description", d}}; }

Json tool(const std::string& name, const std::string& description, Json properties, std::vector<std::string> required) {
    return {{"name", name}, {"description", description},
            {"inputSchema", {{"type", "object"}, {"properties", std::move(properties)}, {"required", required}}}};
}

const std::string LANGUAGE =
    "Language of the library texts for this call only: search, texts, names of new objects (ru, en, …); the window keeps its own.";
const std::string DOC = "The document: its ID from construe_documents (d1), its file path, or <pid>:d1 when several programs run.";

Json expectSchema() {
    return {{"type", "object"},
            {"description", "Expected result, checked after the regeneration: {volume (mm3), bodies, bbox [[xmin,ymin,zmin],[xmax,ymax,zmax]], "
                            "tolVolume — relative, tolBbox — mm, noFeatureErrors (true by default: a feature of the change in an error is a mismatch)}."},
            {"properties",
             {{"volume", {{"type", "number"}, {"description", "Total volume of the bodies, mm3."}}},
              {"bodies", {{"type", "integer"}, {"description", "Number of bodies."}}},
              {"bbox", {{"type", "array"}, {"description", "[[xmin, ymin, zmin], [xmax, ymax, zmax]] of all bodies, mm."}}},
              {"tolVolume", {{"type", "number"}, {"description", "Relative tolerance of the volume: 0.001 is 0.1 %."}}},
              {"tolBbox", {{"type", "number"}, {"description", "Tolerance of the bounding box, mm."}}},
              {"tol", {{"type", "number"}, {"description", "Both tolerances at once: relative for the volume, mm for the bounding box."}}},
              {"noFeatureErrors", {{"type", "boolean"}, {"description", "A feature added or changed by the call in an error is a mismatch (default true)."}}}}}};
}

const std::map<std::string, std::string>& agentMethods() {
    static const std::map<std::string, std::string> m = {
        {"construe_batch", "agent.batch"},       {"construe_tree", "agent.tree"},     {"construe_topology", "agent.topology"},
        {"construe_pick", "agent.pick"},         {"construe_image", "agent.render"},  {"construe_journal", "agent.journal"},
        {"construe_script", "agent.script"},     {"construe_task", "agent.task"},     {"construe_changes", "agent.changes"},
        {"construe_window", "agent.window"},     {"construe_dismiss", "agent.dismiss"},
    };
    return m;
}

}

Json tools() {
    Json t = Json::array();
    t.push_back(tool("construe_documents", "List the running construe programs and their open documents (ID, path, revision, unsaved changes).", Json::object(), {}));
    t.push_back(tool("construe_find",
                     "Find commands of the catalog by any of the words (English or Russian): names, parameters, descriptions, kinds "
                     "of definitions (revolve, fillet, hole) and the names of the commands in the program's window. Best matches "
                     "first; too many — the areas with their counts: repeat with area.",
                     {{"query", str("Words to look for, e.g. \"fillet edges\", \"масса\".")}, {"area", str("Only this area of the catalog (features, sketch, …).")},
                      {"offset", integer("Continue a list from this item (next of the answer).")}, {"limit", integer("Most entries, at most 20.")}},
                     {"query"}));
    t.push_back(tool("construe_describe",
                     "The catalog step by step: no arguments — its areas; area — the commands of an area; name — the schema of one "
                     "command (parameters, answer, runnable example); a command with kinds of a definition (features.addFeature) "
                     "lists its kinds, kind — the schema and example of one kind.",
                     {{"name", str("Command name, e.g. features.addFeature.")}, {"area", str("An area of the catalog, e.g. features.")},
                      {"kind", str("A kind of the definition, e.g. frame.")}, {"offset", integer("Continue a list from this item (next of the answer).")}},
                     {}));
    t.push_back(tool("construe_call",
                     "Call one catalog command on a document. A big answer comes by parts: truncated, total, next and answer — "
                     "read the rest with construe_more.",
                     {{"document", str(DOC)}, {"method", str("Command name, e.g. features.addFeature.")}, {"params", obj("Parameters by the command schema.")},
                      {"expectRevision", integer("Refuse if the document revision is not this one.")}, {"expect", expectSchema()},
                      {"binary", boolean("Give binary data (pictures, icons, meshes) instead of leaving it out.")},
                      {"language", str(LANGUAGE)}},
                     {"document", "method"}));
    t.push_back(tool("construe_batch", "Several catalog commands as one transaction and one undo step; on the first error nothing is applied.",
                     {{"document", str(DOC)},
                      {"calls", {{"type", "array"}, {"description", "[{method, params}]"}, {"items", {{"type", "object"}}}}},
                      {"dryRun", boolean("Run and roll back: see the result without changing the document.")},
                      {"expect", expectSchema()}, {"label", str("Title of the undo step.")}, {"language", str(LANGUAGE)}},
                     {"document", "calls"}));
    t.push_back(tool("construe_tree",
                     "The tree of the document step by step: the elements with their features (too many — the elements with their "
                     "numbers of features), element — the features of one element, feature — one feature with its whole "
                     "definition; detail \"full\" adds parameters and references (a sketch — the numbers of its entities).",
                     {{"document", str(DOC)}, {"element", str("ID of an element (el<N>).")}, {"feature", str("ID of a feature (f<N>).")},
                      {"detail", str("brief or full.")}, {"filter", str("Part of an ID, name or type of a feature or an element.")},
                      {"list", str("With element: the list by parts — features (default), instances, mates or sheets.")},
                      {"offset", integer("Continue a list from this item (next of the answer).")}, {"limit", integer("Most characters of the answer.")}},
                     {"document"}));
    t.push_back(tool("construe_topology",
                     "Bodies of the active element with their numbers of faces and edges by type and their holes; body with detail "
                     "\"full\" — the faces and edges of that body (names, surface types, points, normals) by parts.",
                     {{"document", str(DOC)}, {"body", str("One body.")}, {"detail", str("brief or full.")},
                      {"type", str("Only faces or edges of this type: plane, cylinder, cone, sphere, torus, line, circle, other.")},
                      {"offset", integer("Continue the bodies, or the faces and edges of one body, from this item.")},
                      {"limit", integer("Most characters of the answer for one body.")}},
                     {"document"}));
    t.push_back(tool("construe_measure", "Measure one or two entities (faces, edges, vertices, planes, axes) by their names.",
                     {{"document", str(DOC)}, {"refs", {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "1 or 2 names."}}}},
                     {"document", "refs"}));
    t.push_back(tool("construe_pick", "The face or edge nearest to a point [x, y, z] in mm: its stable name for references.",
                     {{"document", str(DOC)}, {"point", {{"type", "array"}, {"items", {{"type", "number"}}}}}, {"kind", str("face or edge.")}},
                     {"document", "point"}));
    t.push_back(tool("construe_image", "A picture of the model from a view (front, top, iso, {direction, up}, {orbit}), a section or a drawing sheet; the person's camera does not move.",
                     {{"document", str(DOC)}, {"view", {{"description", "front|back|top|bottom|left|right|iso or {direction, up?, orbit?: [azimuth, elevation] degrees}."}}},
                      {"size", {{"type", "array"}, {"items", {{"type", "integer"}}}, {"description", "[width, height] pixels."}}},
                      {"section", obj("{point, normal}: the part beyond the plane along the normal is cut away.")}, {"sheet", str("A drawing sheet ID.")},
                      {"style", str("shadedEdges (default), shaded, textured, hiddenRemoved, hiddenDashed or wireframe — as the styles of the window.")},
                      {"highlight", {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "Names of faces, edges, bodies or instance paths to highlight as a selection."}}},
                      {"fit", {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "Frame the view on these faces, edges, bodies or instance paths."}}}},
                     {"document"}));
    t.push_back(tool("construe_journal", "The journal: kind commands — commands of the agents with results and errors; kind human — the person's clicks, selection and view changes.",
                     {{"document", str(DOC)}, {"kind", str("commands or human.")}, {"seconds", {{"type", "number"}, {"description", "Only the last seconds."}}}, {"limit", integer("Last records.")}},
                     {"document"}));
    t.push_back(tool("construe_script", "action export — your commands as a replayable script; action play — run a script as one transaction.",
                     {{"document", str(DOC)}, {"action", str("export or play.")}, {"script", obj("{construeScript: 1, calls: [{method, params}]}")},
                      {"since", integer("Export from this journal record.")}, {"dryRun", boolean("Play and roll back.")}},
                     {"document", "action"}));
    t.push_back(tool("construe_task", "begin / end a task of the person's request (its edits become one undo step); undo — take your last task back.",
                     {{"document", str(DOC)}, {"action", str("begin, end or undo.")}, {"title", str("What the task does.")}}, {"document", "action"}));
    t.push_back(tool("construe_changes",
                     "What the person changed since your last change or task: features added, removed, changed (old → new) and "
                     "variables. Only the person's edits are here: your own edits are in construe_journal.",
                     {{"document", str(DOC)}}, {"document"}));
    t.push_back(tool("construe_window",
                     "What the person sees in the window now: the open notifications and messages with an error or a warning (text, "
                     "code, feature, element, source — your command or the person), the recent closed ones, the error and warning lines "
                     "of the session log, the error marks of the tree. A message your command caused is yours to read and to close "
                     "(construe_dismiss).",
                     {{"document", str(DOC)}}, {"document"}));
    t.push_back(tool("construe_dismiss", "Close a message of the window by its id (from construe_window), as the person closes it by its cross.",
                     {{"document", str(DOC)}, {"id", integer("The id of the message.")}}, {"document", "id"}));
    t.push_back(tool("construe_job",
                     "The result of a call that answered {state: running, job} or {state: waitingForPermission, job} and of an export "
                     "(its job); cancel stops waiting (a change stays applied).",
                     {{"job", str("The job of the answer.")}, {"wait", boolean("Answer when it is done (within the waiting time of a call).")},
                      {"cancel", boolean("Stop waiting.")}},
                     {"job"}));
    t.push_back(tool("construe_help", "The guide for agents: how to work with construe, units, axes, references, pitfalls.", {{"topic", str("A section heading.")}}, {}));
    t.push_back(tool("construe_document",
                     "Documents of your own beside the person's: new — a new document in a new window; open — a file in a new window (an open "
                     "file — its document); save — save it (path — under another file: only your own document); close — close it (discard — "
                     "drop the unsaved changes of your own document). The person's documents are never replaced.",
                     {{"action", str("new, open, save or close.")},
                      {"document", str(DOC + " Needed by save and close; with new and open — the program of this document.")},
                      {"instance", integer("new and open: the pid of the program when several run (construe_documents).")},
                      {"path", str("The full path of the file.")}, {"discard", boolean("close: drop the unsaved changes of your own document.")}},
                     {"action"}));
    t.push_back(tool("construe_start",
                     "Start construe with its window (the same installation as this bridge) with the access for agents on, wait until "
                     "it is ready and list its documents; when construe already runs — the list, no second program. Call it when the "
                     "other tools answer MCP_NO_PROGRAM.",
                     {{"file", str("The full path of a file to open in the started program.")}}, {}));
    t.push_back(tool("construe_finish",
                     "End construe as the person's File > Exit does. Refused with MCP_UNSAVED and the documents while one has unsaved "
                     "changes: nothing is closed — save or close them first (construe_document). Not running — no error.",
                     {{"instance", integer("The pid of the program when several run (construe_documents).")}}, {}));
    t.push_back(tool("construe_more",
                     "The rest of an answer given by parts (truncated, answer): path — a place of the answer ({\"$more\": path} of a "
                     "part), offset — the next item (next of a part).",
                     {{"answer", str("The answer, a<N>.")}, {"path", str("A JSON pointer into the answer; the whole answer by default.")},
                      {"offset", integer("The first item, 0 by default.")}},
                     {"answer"}));
    t.push_back(tool("construe_record",
                     "Record your calls and their results into a file for a test that replays them: start — from now on into file "
                     "(a full path ending with .construe-mcp.json; the paths of its folder are written as ${work}), stop — the end.",
                     {{"action", str("start or stop.")}, {"file", str("start: the full path of the recording, *.construe-mcp.json.")},
                      {"title", str("start: what the recording checks.")}},
                     {"action"}));
    t.push_back(tool("construe_report",
                     "Send the developers of construe a problem report about a fault of the program — an error of construe, a wrong "
                     "result, a crash, a hang — not about a mistake in your own call. It carries your calls with their answers (a "
                     "replayable recording), the command journal, the logs, the files of the document and a picture of the model; "
                     "after a crash, a failed start or a hang — its dump and marker. An answer with reportOffer: send it with its marker "
                     "(decline — do not); a reportOffer with agent came during your own command: send it describing that command, "
                     "decline it only with the reason in description. An answer with id means the report server has accepted the report.",
                     {{"description", str("What you expected, what you got, the steps that lead to it.")},
                      {"kind", {{"type", "string"}, {"enum", {"problem", "crash", "hang"}}, {"description", "problem (default), crash or hang."}}},
                      {"document", str(DOC + " The document of the report; none — the first one.")},
                      {"attachDocument", boolean("Attach the files of the document (default true).")},
                      {"email", str("E-mail for the answer of the developers when the program has none in its settings.")},
                      {"marker", str("The marker of a reportOffer: the report of that failure (its draft when there is no description).")},
                      {"decline", boolean("With marker: do not report that failure; it is not offered again. A failure during your own "
                                          "command needs the reason in description.")}},
                     {}));
    return t;
}

BridgeCore::BridgeCore(std::string clientId, std::string version, std::string session)
    : clientId_(std::move(clientId)), version_(std::move(version)), session_(std::move(session)) {
    if (session_.empty()) {
        std::random_device rd;
        static const char* hex = "0123456789abcdef";
        for (int i = 0; i < 32; ++i) session_ += hex[rd() % 16];
    }
    tag_ = session_.substr(0, 6);
    restartReportRecording();
}

void BridgeCore::restartReportRecording() {
    if (reportRecorder_.active()) reportRecorder_.stop();
    reportRecorder_ = Recorder();
    reportRecorder_.start({}, "problem report", version_, {}, clientName_);
}

void BridgeCore::setReportOffers(Json offers) {
    offers_ = Json::array();
    if (!offers.is_array()) return;
    for (auto& o : offers) {
        const Json agent = o.is_object() ? o.value("agent", Json()) : Json();
        if (agent.is_object()) {
            const std::string id = agent.value("clientId", std::string()), bridge = agent.value("bridgeSession", std::string());
            const bool mine = (!bridge.empty() && bridge == session_) || (!id.empty() && id == clientId_) || (id.empty() && bridge.empty());
            if (!mine) continue;
        }
        offers_.push_back(std::move(o));
    }
}

void BridgeCore::setPrograms(std::vector<Program> programs) {
    programs_.clear();
    silent_.clear();
    for (auto& p : programs) (p.answered ? programs_ : silent_).push_back(std::move(p));
    auto byPid = [](const Program& a, const Program& b) { return a.pid < b.pid; };
    std::sort(programs_.begin(), programs_.end(), byPid);
    std::sort(silent_.begin(), silent_.end(), byPid);
}

Out BridgeCore::reply(const Json& id, const Json& result) const { return {Out::Kind::Client, Json{{"jsonrpc", "2.0"}, {"id", id}, {"result", result}}.dump()}; }

Out BridgeCore::tooLarge(const Json& id, size_t chars) const {
    const Json e = {{"code", "MCP_TOO_LARGE"}, {"params", {{"chars", chars}, {"limit", MESSAGE_LIMIT}}},
                    {"message", "the answer is larger than a harness takes: ask for less (construe_more with path and offset, a smaller "
                                "image size, a filter or one body)"}};
    return reply(id, {{"content", Json::array({{{"type", "text"}, {"text", e.dump()}}})}, {"isError", true}});
}

Out BridgeCore::error(const Json& id, int code, const std::string& message) const {
    return {Out::Kind::Client, Json{{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", message}}}}.dump()};
}

Out BridgeCore::toolResult(const Json& id, const Json& content, bool isError) const {
    Out o = reply(id, {{"content", content}, {"isError", isError}});
    if (o.line.size() > MESSAGE_LIMIT) return tooLarge(id, o.line.size());
    return o;
}

Out BridgeCore::toolText(const Json& id, const Json& value, bool isError) const {
    return toolResult(id, Json::array({{{"type", "text"}, {"text", value.is_string() ? value.get<std::string>() : value.dump()}}}), isError);
}

std::optional<long long> BridgeCore::programFor(const std::string& document, std::string& local, std::string& failure) const {
    local = document;
    if (programs_.empty()) {
        failure = "MCP_NO_PROGRAM";
        return std::nullopt;
    }
    if (const size_t colon = document.find(':'); colon != std::string::npos && colon > 0 &&
        std::all_of(document.begin(), document.begin() + long(colon), [](char ch) { return ch >= '0' && ch <= '9'; })) {
        const long long pid = std::stoll(document.substr(0, colon));
        for (const auto& p : programs_)
            if (p.pid == pid) {
                local = document.substr(colon + 1);
                return pid;
            }
    }
    if (programs_.size() == 1) return programs_.front().pid;
    if (const auto it = docPid_.find(document); it != docPid_.end()) return it->second;
    failure = "MCP_SEVERAL_PROGRAMS";
    return std::nullopt;
}

std::vector<Out> BridgeCore::seen(std::vector<Out> out) {
    for (auto& o : out) {
        if (o.kind != Out::Kind::Client) continue;
        o.line = withOffer(o.line);
        if (recorder_.active()) recorder_.toClient(o.line);
        reportRecorder_.toClient(o.line);
    }
    return out;
}

std::string BridgeCore::withOffer(const std::string& line) {
    if (offers_.empty() || line.find("content") == std::string::npos) return line;
    try {
        Json m = Json::parse(line);
        if (!m.contains("result")) return line;
        Json& r = m["result"];
        if (!r.is_object() || !r.value("content", Json()).is_array() || r["content"].empty()) return line;
        Json& block = r["content"][0];
        Json e;
        if (block.value("text", Json()).is_string()) {
            try {
                e = Json::parse(block["text"].get<std::string>());
            } catch (...) {
                e = Json();
            }
        }
        if (e.is_object() && e.contains("reportOffer")) return line;
        const std::string code = e.is_object() && r.value("isError", false) == true ? e.value("code", std::string()) : std::string();
        if (code == "MCP_NO_PROGRAM" || code == "MCP_CONNECTION_LOST" || code == "MCP_START_FAILED") {
            e["reportOffer"] = offers_.front();
            block["text"] = e.dump();
            return m.dump();
        }
        const auto hang = std::find_if(offers_.begin(), offers_.end(), [this](const Json& o) {
            return o.value("kind", std::string()) == "hang" &&
                   std::find(hangsOffered_.begin(), hangsOffered_.end(), o.value("marker", std::string())) == hangsOffered_.end();
        });
        if (hang == offers_.end()) return line;
        hangsOffered_.push_back(hang->value("marker", std::string()));
        if (e.is_object()) {
            e["reportOffer"] = *hang;
            block["text"] = e.dump();
        } else {
            r["content"].push_back({{"type", "text"}, {"text", Json{{"reportOffer", *hang}}.dump()}});
        }
        return m.dump();
    } catch (...) {
        return line;
    }
}

std::vector<Out> BridgeCore::fromClient(const std::string& line, int64_t nowMs) {
    try {
        const Json m = Json::parse(line);
        if (recorder_.active()) recorder_.fromClient(m, programs_.size());
        reportRecorder_.fromClient(m, programs_.size());
    } catch (...) {
    }
    return seen(onClient(line, nowMs));
}
std::vector<Out> BridgeCore::reportFinished(const Json& id, const Json& answer, bool sent, int64_t ) { return seen(reportAnswer(id, answer, sent)); }

std::vector<Out> BridgeCore::reportAnswer(const Json& id, const Json& answer, bool sent) {
    if (sent) restartReportRecording();
    const bool isError = answer.contains("error");
    const Json text = isError ? answer["error"] : Json{{"result", answer.value("result", Json::object())}};
    const auto it = reports_.find(id.dump());
    std::string job;
    if (it != reports_.end()) {
        job = it->second.job;
        reports_.erase(it);
    }
    if (job.empty()) return {toolText(id, text, isError)};
    jobs_[job] = isError ? Json{{"error", answer["error"]}} : Json{{"result", answer.value("result", Json::object())}};
    std::vector<Out> out;
    for (const auto& w : jobWaiters_[job]) out.push_back(jobAnswer(w.mcpId, job));
    jobWaiters_.erase(job);
    return out;
}

std::vector<Out> BridgeCore::report(const Json& id, const Json& args, int64_t nowMs) {
    auto invalid = [&](const std::string& detail, const std::string& path, const Json& allowed = Json()) {
        Json p = {{"detail", detail}, {"path", path}};
        if (!allowed.is_null()) p["allowed"] = allowed;
        return std::vector<Out>{toolText(id, Json{{"code", "API_INVALID_PARAMS"}, {"params", p}}, true)};
    };
    for (const char* k : {"description", "kind", "document", "email", "marker"})
        if (args.contains(k) && !args[k].is_string()) return invalid(std::string(k) + " is a text", std::string("/") + k);
    for (const char* k : {"attachDocument", "decline"})
        if (args.contains(k) && !args[k].is_boolean()) return invalid(std::string(k) + " is true or false", std::string("/") + k);
    const Json kinds = Json::array({"problem", "crash", "hang"});
    Json offer;
    if (args.contains("marker")) {
        Json markers = Json::array();
        for (const auto& o : offers_) {
            markers.push_back(o.value("marker", std::string()));
            if (o.value("marker", Json()) == args["marker"]) offer = o;
        }
        if (offer.is_null()) return invalid("no failure with this marker is offered", "/marker", markers);
    }
    const bool decline = args.value("decline", false);
    if (decline && offer.is_null()) return invalid("decline needs the marker of a reportOffer", "/marker");
    if (decline && offer.contains("agent") && args.value("description", std::string()).find_first_not_of(" \t\r\n") == std::string::npos)
        return invalid("the failure came during your own command: decline it only with the reason in description", "/description");
    const std::string kind = args.contains("kind") ? args["kind"].get<std::string>() : offer.is_null() ? std::string("problem") : offer.value("kind", std::string("problem"));
    if (args.contains("kind") && std::find(kinds.begin(), kinds.end(), Json(kind)) == kinds.end())
        return invalid("kind is problem, crash or hang", "/kind", kinds);
    const std::string description = args.value("description", std::string());
    if (!decline && offer.is_null() && description.find_first_not_of(" \t\r\n") == std::string::npos)
        return invalid("description: what you expected, what you got, the steps", "/description");
    const bool attach = args.value("attachDocument", true);
    Json request = {{"id", id}, {"description", description}, {"kind", kind}, {"client", clientName_}, {"attachDocument", attach}};
    for (const char* k : {"email", "marker"})
        if (args.contains(k)) request[k] = args[k];
    if (decline) {
        request["decline"] = true;
        return {{Out::Kind::Report, request.dump()}};
    }
    request["recording"] = recordingText(reportRecorder_.recording());
    reports_[id.dump()] = ReportCall{request, nowMs, {}};
    if (kind == "crash" || kind == "startup" || programs_.empty()) return {{Out::Kind::Report, request.dump()}};
    long long pid = programs_.front().pid;
    if (!offer.is_null() && !args.contains("document")) {
        const long long failed = offer.value("pid", 0LL);
        if (std::none_of(programs_.begin(), programs_.end(), [failed](const Program& p) { return p.pid == failed; }))
            return {{Out::Kind::Report, request.dump()}};
        pid = failed;
    }
    std::optional<std::string> document;
    if (args.contains("document")) {
        std::string local, fail;
        const auto p = programFor(args["document"].get<std::string>(), local, fail);
        if (!p) {
            reports_.erase(id.dump());
            Json e = {{"code", fail}, {"params", Json::object()}};
            return {toolText(id, e, true)};
        }
        pid = *p;
        document = local;
    }
    return send(pid, id, "construe_report", "agent.report", Json{{"attachDocument", attach}}, document, Json::object(), nowMs);
}

Out BridgeCore::reportOut(const Json& id, const Json& files) {
    const auto it = reports_.find(id.dump());
    Json request = it != reports_.end() ? it->second.request : Json{{"id", id}};
    request["files"] = files.is_array() ? files : Json::array();
    return {Out::Kind::Report, request.dump()};
}
std::vector<Out> BridgeCore::fromServer(long long pid, const std::string& line, int64_t nowMs) { return seen(onServer(pid, line, nowMs)); }
std::vector<Out> BridgeCore::connected(long long pid, bool ok, const std::string& error, int64_t nowMs) { return seen(onConnected(pid, ok, error, nowMs)); }
std::vector<Out> BridgeCore::disconnected(long long pid, int64_t nowMs) { return seen(onDisconnected(pid, nowMs)); }
std::vector<Out> BridgeCore::tick(int64_t nowMs) { return seen(onTick(nowMs)); }
std::vector<Out> BridgeCore::startFinished(bool ok, const std::string& error, int64_t nowMs, const Json& reportOffer) {
    return seen(onStartFinished(ok, error, nowMs, reportOffer));
}
std::vector<Out> BridgeCore::exited(long long pid, bool ok, int64_t nowMs) { return seen(onExited(pid, ok, nowMs)); }

void BridgeCore::startRecording(const std::string& file, const std::string& title, const std::string& work) {
    if (recorder_.active()) recorder_.stop();
    std::string w = work;
    if (w.empty() && !file.empty()) {
        std::error_code ec;
        const auto folder = std::filesystem::weakly_canonical(u8path(file).parent_path(), ec);
        w = u8str(ec ? u8path(file).parent_path() : folder);
    }
    std::string t = title;
    if (t.empty() && !file.empty()) {
        t = fileNameU8(file);
        if (t.size() > std::string(RECORD_SUFFIX).size() && t.compare(t.size() - std::string(RECORD_SUFFIX).size(), std::string::npos, RECORD_SUFFIX) == 0)
            t.resize(t.size() - std::string(RECORD_SUFFIX).size());
    }
    if (!file.empty()) recordFile_ = file;
    recorder_.start(file, t, version_, w, clientName_);
}

void BridgeCore::stopRecording() { recorder_.stop(); }

std::vector<Out> BridgeCore::record(const Json& id, const Json& args) {
    auto invalid = [&](const std::string& detail, const std::string& path, const Json& allowed = Json()) {
        Json p = {{"detail", detail}, {"path", path}};
        if (!allowed.is_null()) p["allowed"] = allowed;
        return std::vector<Out>{toolText(id, Json{{"code", "API_INVALID_PARAMS"}, {"params", p}}, true)};
    };
    const std::string action = args.value("action", Json()).is_string() ? args["action"].get<std::string>() : std::string();
    if (action != "start" && action != "stop") return invalid("action is start or stop", "/action", Json::array({"start", "stop"}));
    if (action == "stop") {
        Json r = {{"recording", false}};
        if (recorder_.active()) {
            recorder_.stop();
            r["file"] = recorder_.file();
            r["calls"] = recorder_.calls();
            if (!recorder_.writeError().empty())
                return {toolText(id, Json{{"code", "MCP_RECORD_WRITE"}, {"params", {{"file", recorder_.file()}, {"detail", recorder_.writeError()}}}}, true)};
        }
        return {toolText(id, Json{{"result", r}}, false)};
    }
    std::string file = recordFile_;
    if (args.contains("file")) file = args["file"].is_string() ? args["file"].get<std::string>() : std::string();
    const std::string suffix = RECORD_SUFFIX;
    if (file.empty() || !u8path(file).is_absolute() || file.size() <= suffix.size() || file.compare(file.size() - suffix.size(), std::string::npos, suffix) != 0)
        return invalid("file is the full path of a file " + suffix, "/file");
    if (args.contains("title") && !args["title"].is_string()) return invalid("title is a text", "/title");
    startRecording(file, args.value("title", std::string()), {});
    if (!recorder_.writeError().empty()) {
        recorder_.stop();
        return {toolText(id, Json{{"code", "MCP_RECORD_WRITE"}, {"params", {{"file", file}, {"detail", recorder_.writeError()}}}}, true)};
    }
    return {toolText(id, Json{{"result", {{"recording", true}, {"file", file}, {"title", recorder_.recording()["title"]}}}}, false)};
}

std::vector<Out> BridgeCore::onClient(const std::string& line, int64_t nowMs) {
    Json m;
    try {
        m = Json::parse(line);
    } catch (...) {
        return {error(nullptr, -32700, "parse error")};
    }
    if (!m.is_object() || !m.contains("method") || !m["method"].is_string()) {
        if (m.is_object() && m.contains("id") && !m.contains("method")) return {};
        return {error(m.is_object() ? m.value("id", Json()) : Json(), -32600, "invalid request")};
    }
    const std::string method = m["method"].get<std::string>();
    const bool notification = !m.contains("id");
    const Json id = m.value("id", Json());
    const Json params = m.value("params", Json::object());
    if (notification) return {};
    if (method == "initialize") {
        if (params.contains("clientInfo") && params["clientInfo"].is_object()) clientName_ = params["clientInfo"].value("name", clientName_);
        return {reply(id, {{"protocolVersion", PROTOCOL_VERSION},
                           {"capabilities", {{"tools", {{"listChanged", false}}}, {"logging", Json::object()}}},
                           {"serverInfo", {{"name", "construe"}, {"version", version_}}},
                           {"instructions", guide(guideTopics().empty() ? std::string() : guideTopics().front())}})};
    }
    if (method == "ping") return {reply(id, Json::object())};
    if (method == "tools/list") return {reply(id, {{"tools", tools()}})};
    if (method == "tools/call") {
        if (!params.contains("name") || !params["name"].is_string()) return {error(id, -32602, "tools/call needs name")};
        const Json args = params.value("arguments", Json::object());
        if (!args.is_object()) return {toolText(id, "arguments is an object", true)};
        return call(id, params["name"].get<std::string>(), args, nowMs);
    }
    return {error(id, -32601, "method not found: " + method)};
}

std::vector<Out> BridgeCore::call(const Json& id, const std::string& tool, const Json& args, int64_t nowMs) {
    auto need = [&](const char* key) -> std::optional<Out> {
        if (!args.contains(key)) return toolText(id, Json{{"code", "API_INVALID_PARAMS"}, {"params", {{"detail", std::string("missing ") + key}}}}, true);
        return std::nullopt;
    };
    auto failure = [&](const std::string& code) {
        Json e = {{"code", code}, {"params", Json::object()}};
        if (code == "MCP_NO_PROGRAM")
            e["message"] = "construe is not running or the access for agents is off: call construe_start to start it with its window, or "
                           "start construe and choose File > Agents > Connect to...";
        if (code == "MCP_SEVERAL_PROGRAMS") {
            Json inst = Json::array();
            for (const auto& p : programs_) inst.push_back(p.pid);
            e["params"]["instances"] = inst;
            e["message"] = "several construe programs run: call construe_documents and name the document as <pid>:d<N> or by its path";
        }
        return std::vector<Out>{toolText(id, e, true)};
    };
    if (tool == "construe_help") return {toolText(id, guideAnswer(args.value("topic", std::string())), false)};
    if (tool == "construe_record") return record(id, args);
    if (tool == "construe_report") return report(id, args, nowMs);
    if (tool == "construe_more") {
        if (auto n = need("answer")) return {*n};
        if (programs_.empty()) return failure("MCP_NO_PROGRAM");
        long long pid = programs_.front().pid;
        if (const auto it = answers_.find(args["answer"].is_string() ? args["answer"].get<std::string>() : std::string()); it != answers_.end())
            pid = it->second;
        return send(pid, id, tool, "agent.more", args, std::nullopt, Json::object(), nowMs);
    }
    if (tool == "construe_job") return job(id, args, nowMs);
    if (tool == "construe_documents") {
        if (programs_.empty()) return failure("MCP_NO_PROGRAM");
        return documents(id, Json(), nowMs);
    }
    if (tool == "construe_start") {
        if (args.contains("file") && (!args["file"].is_string() || args["file"].get<std::string>().empty()))
            return {toolText(id, Json{{"code", "API_INVALID_PARAMS"}, {"params", {{"detail", "file is the full path of a file"}, {"path", "/file"}}}}, true)};
        if (!programs_.empty()) return documents(id, false, nowMs);
        starting_.push_back(id);
        if (starting_.size() > 1) return {};
        return {{Out::Kind::Start, args.value("file", std::string())}};
    }
    if (tool == "construe_finish") return finish(id, args, nowMs);
    if (tool == "construe_find" || tool == "construe_describe") {
        if (tool == "construe_find")
            if (auto n = need("query")) return {*n};
        if (programs_.empty()) return failure("MCP_NO_PROGRAM");
        return send(programs_.front().pid, id, tool, tool == "construe_find" ? "agent.find" : "agent.describe", args, std::nullopt, Json::object(), nowMs);
    }
    std::string action;
    if (tool == "construe_document") {
        if (auto n = need("action")) return {*n};
        action = args["action"].is_string() ? args["action"].get<std::string>() : std::string();
        if (action != "new" && action != "open" && action != "save" && action != "close")
            return {toolText(id, Json{{"code", "API_INVALID_PARAMS"}, {"params", {{"detail", "action is new, open, save or close"}}}}, true)};
        if (action == "new" || action == "open") {
            Json params = args;
            params.erase("action");
            params.erase("document");
            params.erase("instance");
            if (programs_.empty()) return failure("MCP_NO_PROGRAM");
            std::string fail;
            const auto pid = programOf(args, fail);
            if (!pid) {
                if (fail != "API_INVALID_PARAMS") return failure(fail);
                Json inst = Json::array();
                for (const auto& p : programs_) inst.push_back(p.pid);
                return {toolText(id, Json{{"code", "API_INVALID_PARAMS"}, {"params", {{"detail", "no running construe has this pid"}, {"path", "/instance"}, {"allowed", inst}}}}, true)};
            }
            return send(*pid, id, tool, "agent." + action, params, std::nullopt, Json::object(), nowMs);
        }
    }
    if (auto n = need("document")) return {*n};
    if (!args["document"].is_string()) return {toolText(id, Json{{"code", "API_INVALID_PARAMS"}, {"params", {{"detail", "document is a string"}}}}, true)};
    std::string local, fail;
    const auto pid = programFor(args["document"].get<std::string>(), local, fail);
    if (!pid) return failure(fail);
    Json params = args;
    params.erase("document");
    Json extra = Json::object();
    std::string method;
    if (tool == "construe_call") {
        if (auto n = need("method")) return {*n};
        method = args["method"].is_string() ? args["method"].get<std::string>() : std::string();
        if (method.rfind("agent.", 0) == 0 || method.empty())
            return {toolText(id, Json{{"code", "API_UNKNOWN_COMMAND"}, {"params", {{"name", method}}}}, true)};
        params = args.value("params", Json::object());
        if (args.contains("expectRevision")) extra["expectRevision"] = args["expectRevision"];
        if (args.contains("expect")) extra["expect"] = args["expect"];
        if (args.contains("binary")) extra["binary"] = args["binary"];
        if (args.contains("language")) extra["language"] = args["language"];
    } else if (tool == "construe_measure") {
        if (auto n = need("refs")) return {*n};
        method = "geometry.measure";
        params = {{"refs", args["refs"]}, {"ref", "final"}};
    } else if (tool == "construe_document") {
        method = "agent." + action;
        params.erase("action");
    } else if (const auto it = agentMethods().find(tool); it != agentMethods().end()) {
        method = it->second;
    } else {
        return {toolText(id, Json{{"code", "API_UNKNOWN_COMMAND"}, {"params", {{"name", tool}}}}, true)};
    }
    return send(*pid, id, tool, method, params, local, extra, nowMs);
}

std::vector<Out> BridgeCore::documents(const Json& mcpId, const Json& started, int64_t nowMs) {
    const std::string g = "g" + std::to_string(++groupCounter_);
    Gather gather;
    gather.mcpId = mcpId;
    gather.left = programs_.size();
    gather.started = started;
    gather.since = nowMs;
    for (const auto& p : programs_) gather.pids.push_back(p.pid);
    gathers_[g] = std::move(gather);
    std::vector<Out> out;
    for (const auto& p : programs_)
        for (auto& o : send(p.pid, mcpId, "construe_documents", "agent.documents", Json::object(), std::nullopt, Json::object(), nowMs, g))
            out.push_back(std::move(o));
    return out;
}

std::vector<Out> BridgeCore::finish(const Json& mcpId, const Json& args, int64_t nowMs) {
    if (programs_.empty()) return {toolText(mcpId, Json{{"result", {{"finished", false}, {"note", "construe is not running"}}}}, false)};
    long long pid = 0;
    if (args.contains("instance")) {
        const Json& i = args["instance"];
        if (i.is_number_integer()) pid = i.get<long long>();
        else if (i.is_string() && !i.get<std::string>().empty() && i.get<std::string>().find_first_not_of("0123456789") == std::string::npos)
            pid = std::stoll(i.get<std::string>());
        if (std::none_of(programs_.begin(), programs_.end(), [pid](const Program& p) { return p.pid == pid; })) {
            Json inst = Json::array();
            for (const auto& p : programs_) inst.push_back(p.pid);
            return {toolText(mcpId, Json{{"code", "API_INVALID_PARAMS"}, {"params", {{"detail", "no running construe has this pid"}, {"path", "/instance"}, {"allowed", inst}}}}, true)};
        }
    } else if (programs_.size() > 1) {
        Json inst = Json::array();
        for (const auto& p : programs_) inst.push_back(p.pid);
        return {toolText(mcpId, Json{{"code", "MCP_SEVERAL_PROGRAMS"}, {"params", {{"instances", inst}}},
                                     {"message", "several construe programs run: name the one to end by its pid (instance)"}}, true)};
    } else {
        pid = programs_.front().pid;
    }
    return send(pid, mcpId, "construe_finish", "agent.quit", Json::object(), std::nullopt, Json::object(), nowMs);
}

std::vector<Out> BridgeCore::onStartFinished(bool ok, const std::string& error, int64_t nowMs, const Json& reportOffer) {
    std::vector<Json> waiting;
    waiting.swap(starting_);
    std::vector<Out> out;
    for (const auto& id : waiting) {
        if (ok && !programs_.empty()) {
            for (auto& o : documents(id, true, nowMs)) out.push_back(std::move(o));
            continue;
        }
        Json e{{"code", "MCP_START_FAILED"}, {"params", {{"detail", error}}}, {"message", "construe did not start: " + error}};
        if (!reportOffer.is_null()) e["reportOffer"] = reportOffer;
        out.push_back(toolText(id, e, true));
    }
    return out;
}

std::vector<Out> BridgeCore::onExited(long long pid, bool ok, int64_t ) {
    const auto it = finishing_.find(pid);
    if (it == finishing_.end()) return {};
    const Json id = it->second;
    finishing_.erase(it);
    conns_.erase(pid);
    if (!ok) return {toolText(id, Json{{"code", "MCP_NOT_FINISHED"}, {"params", {{"pid", pid}}}, {"message", "construe was asked to end but still runs"}}, true)};
    return {toolText(id, Json{{"result", {{"finished", true}, {"pid", pid}}}}, false)};
}

std::vector<Out> BridgeCore::send(long long pid, const Json& mcpId, const std::string& tool, const std::string& method, const Json& params,
                              const std::optional<std::string>& document, const Json& extra, int64_t nowMs, const std::string& group) {
    const int n = ++next_;
    Pending pending;
    pending.mcpId = mcpId;
    pending.tool = tool;
    pending.started = nowMs;
    pending.pid = pid;
    pending.group = group;
    Json request = {{"id", n}, {"method", method}, {"params", params}};
    if (method != "agent.job" && group.empty()) {
        pending.name = "m" + std::to_string(n) + "-" + tag_;
        request["job"] = pending.name;
    }
    if (method == "agent.job" && params.value("job", Json()).is_string()) pending.jobQuery = params["job"].get<std::string>();
    pending_[n] = std::move(pending);
    if (document) request["document"] = *document;
    for (auto it = extra.begin(); it != extra.end(); ++it) request[it.key()] = it.value();
    auto c = conns_.find(pid);
    if (c != conns_.end() && c->second.state == Conn::State::Ready) return {{Out::Kind::Server, request.dump(), pid}};
    if (c == conns_.end()) {
        int port = 0;
        for (const auto& p : programs_)
            if (p.pid == pid) port = p.port;
        conns_[pid] = Conn{Conn::State::Connecting, port, {}};
        conns_[pid].queue.push_back({n, request});
        return {{Out::Kind::Connect, {}, pid, port}};
    }
    c->second.queue.push_back({n, request});
    return {};
}

std::vector<Out> BridgeCore::onConnected(long long pid, bool ok, const std::string& err, int64_t nowMs) {
    auto c = conns_.find(pid);
    if (c == conns_.end()) return {};
    if (!ok) {
        std::vector<Out> out;
        for (const auto& [n, r] : c->second.queue) {
            Json line = {{"id", n}, {"error", {{"code", "MCP_NO_PROGRAM"}, {"params", {{"detail", err}}}}}};
            for (auto& o : answerServer(pid, line, nowMs)) out.push_back(std::move(o));
        }
        conns_.erase(c);
        return out;
    }
    c->second.state = Conn::State::Greeting;
    std::string key;
    for (const auto& p : programs_)
        if (p.pid == pid) key = p.key;
    Json hello = {{"id", 0},
                  {"method", "hello"},
                  {"params", {{"key", key}, {"catalogVersion", CATALOG_VERSION}, {"client", clientName_}, {"clientId", clientId_}, {"bridgeSession", session_},
                              {"bounded", true}}}};
    return {{Out::Kind::Server, hello.dump(), pid}};
}

std::vector<Out> BridgeCore::onDisconnected(long long pid, int64_t nowMs) {
    std::vector<Out> out;
    auto c = conns_.find(pid);
    if (c != conns_.end()) conns_.erase(c);
    std::vector<int> lost;
    for (const auto& [n, p] : pending_)
        if (p.pid == pid) lost.push_back(n);
    for (int n : lost) {
        Json line = {{"id", n}, {"error", {{"code", "MCP_CONNECTION_LOST"}, {"params", {{"detail", "the connection to construe is lost"}}},
                                           {"message", "the connection to construe is lost: the program ended or crashed; call construe_documents "
                                                       "or construe_start"}}}};
        for (auto& o : answerServer(pid, line, nowMs)) out.push_back(std::move(o));
    }
    return out;
}

std::vector<Out> BridgeCore::onServer(long long pid, const std::string& text, int64_t nowMs) {
    Json line;
    try {
        line = Json::parse(text);
    } catch (...) {
        return {};
    }
    if (!line.is_object()) return {};
    if (line.contains("event")) {
        std::string level = "info";
        if (line.value("event", "") == "windowMessage")
            for (const auto& m : line.value("messages", Json::array()))
                if (m.value("level", "") == "error") level = "error";
                else if (m.value("level", "") == "warning" && level != "error") level = "warning";
        std::string text = Json{{"jsonrpc", "2.0"}, {"method", "notifications/message"},
                                {"params", {{"level", level}, {"logger", "construe"}, {"data", line}}}}.dump();
        if (text.size() > MESSAGE_LIMIT)
            text = Json{{"jsonrpc", "2.0"}, {"method", "notifications/message"},
                        {"params", {{"level", level}, {"logger", "construe"}, {"data", clipped(line)}}}}.dump();
        return {{Out::Kind::Client, text}};
    }
    auto c = conns_.find(pid);
    if (c != conns_.end() && c->second.state == Conn::State::Greeting && line.value("id", Json()) == Json(0)) {
        if (line.contains("error")) {
            std::vector<Out> out;
            for (const auto& [n, r] : c->second.queue) {
                Json fail = {{"id", n}, {"error", line["error"]}};
                for (auto& o : answerServer(pid, fail, nowMs)) out.push_back(std::move(o));
            }
            conns_.erase(c);
            return out;
        }
        c->second.state = Conn::State::Ready;
        std::vector<Out> out;
        for (const auto& [n, r] : c->second.queue) out.push_back({Out::Kind::Server, r.dump(), pid});
        c->second.queue.clear();
        return out;
    }
    return answerServer(pid, line, nowMs);
}

std::vector<Out> BridgeCore::answerServer(long long pid, const Json& line, int64_t ) {
    if (!line.contains("id") || !line["id"].is_number_integer()) return {};
    const int n = line["id"].get<int>();
    auto it = pending_.find(n);
    if (it == pending_.end()) return {};
    Pending p = it->second;
    pending_.erase(it);
    const bool isError = line.contains("error");
    if (p.tool == "construe_report") {
        if (isError) return reportAnswer(p.mcpId, Json{{"error", line["error"]}}, false);
        const Json& r = line["result"];
        if (r.is_object() && r.value("state", Json()) == "waitingForPermission") {
            Json waiting = r;
            waiting["note"] = "the person is asked for the files of the document: call construe_report again when it is decided, or with "
                              "attachDocument false";
            return reportAnswer(p.mcpId, Json{{"result", waiting}}, false);
        }
        return {reportOut(p.mcpId, r.value("files", Json::array()))};
    }
    if (!p.job.empty()) {
        jobs_[p.job] = line;
        jobTools_[p.job] = p.tool;
        std::vector<Out> out;
        for (const auto& w : jobWaiters_[p.job]) out.push_back(jobAnswer(w.mcpId, p.job));
        jobWaiters_.erase(p.job);
        return out;
    }
    if (!p.group.empty()) {
        auto g = gathers_.find(p.group);
        if (g == gathers_.end()) return {};
        Json inst = {{"pid", pid}};
        if (isError) inst["error"] = line["error"];
        else {
            inst["documents"] = line["result"].value("documents", Json::array());
            inst["instance"] = line["result"].value("instance", Json());
            for (const auto& d : inst["documents"]) {
                docPid_[std::to_string(pid) + ":" + d.value("id", "")] = pid;
                if (d.contains("path") && d["path"].is_string()) docPid_[d["path"].get<std::string>()] = pid;
            }
        }
        g->second.instances.push_back(inst);
        std::erase(g->second.pids, pid);
        if (--g->second.left > 0) return {};
        return {gathered(p.group)};
    }
    if (!isError && line["result"].is_object() && line["result"].value("job", Json()).is_string()) {
        const std::string j = line["result"]["job"].get<std::string>();
        jobStates_[j] = line["result"].value("state", std::string("running"));
        jobPid_[j] = pid;
    }
    if (line.value("job", Json()).is_string()) jobPid_[line["job"].get<std::string>()] = pid;
    if (isError) {
        Json e = line["error"];
        if (e.is_object() && line.contains("regen")) e["regen"] = line["regen"];
        return {toolText(p.mcpId, e, true)};
    }
    if (p.tool == "construe_finish") {
        finishing_[pid] = p.mcpId;
        return {{Out::Kind::WaitExit, {}, pid}};
    }
    if (p.tool == "construe_image" && line["result"].contains("png")) return {imageResult(p.mcpId, line)};
    Json out = {{"result", line["result"]}, {"revision", line.value("revision", Json())}};
    if (line.contains("selection")) out["selection"] = line["selection"];
    if (line.contains("selectionTotal")) out["selectionTotal"] = line["selectionTotal"];
    for (const char* k : {"regen", "automatic", "job"})
        if (line.contains(k)) out[k] = line[k];
    if (line["result"].is_object() && line["result"].contains("answer") && line["result"]["answer"].is_string())
        answers_[line["result"]["answer"].get<std::string>()] = pid;
    return {toolText(p.mcpId, out, false)};
}

std::vector<Out> BridgeCore::onTick(int64_t nowMs) {
    std::vector<Out> out;
    std::vector<int> dropped;
    for (auto& [n, p] : pending_) {
        if (!p.job.empty() || !p.group.empty() || p.tool == "construe_report" || nowMs - p.started < CALL_WAIT_MS) continue;
        if (!p.jobQuery.empty()) {
            const auto st = jobStates_.find(p.jobQuery);
            out.push_back(toolText(p.mcpId, Json{{"result", {{"job", p.jobQuery}, {"state", st == jobStates_.end() ? std::string("running") : st->second}}}}, false));
            dropped.push_back(n);
            continue;
        }
        p.job = p.name.empty() ? "m" + std::to_string(n) + "-" + tag_ : p.name;
        jobs_[p.job] = Json();
        jobPid_[p.job] = p.pid;
        out.push_back(toolText(p.mcpId, Json{{"state", "running"}, {"job", p.job},
                                             {"note", "still running: get the result with construe_job; do not repeat the call"}}, false));
    }
    for (int n : dropped) pending_.erase(n);
    for (auto& [key, r] : reports_) {
        if (!r.job.empty() || nowMs - r.since < CALL_WAIT_MS) continue;
        r.job = "r" + std::to_string(++jobCounter_) + "-" + tag_;
        jobs_[r.job] = Json();
        jobTools_[r.job] = "construe_report";
        out.push_back(toolText(r.request["id"], Json{{"state", "running"}, {"job", r.job},
                                                     {"note", "the report is being sent: get the result with construe_job; do not repeat the call"}}, false));
    }
    std::vector<std::string> late;
    for (const auto& [g, gather] : gathers_)
        if (nowMs - gather.since >= CALL_WAIT_MS) late.push_back(g);
    for (const auto& g : late) {
        std::erase_if(pending_, [&](const auto& x) { return x.second.group == g; });
        out.push_back(gathered(g));
    }
    for (auto& [name, waiters] : jobWaiters_)
        std::erase_if(waiters, [&](const Waiter& w) {
            if (nowMs - w.since < CALL_WAIT_MS) return false;
            out.push_back(jobAnswer(w.mcpId, name));
            return true;
        });
    return out;
}

Out BridgeCore::imageResult(const Json& id, const Json& line) const {
    const Json& r = line["result"];
    Json meta = r;
    meta.erase("png");
    meta["revision"] = line.value("revision", Json());
    return toolResult(id, Json::array({{{"type", "image"}, {"data", r["png"]}, {"mimeType", "image/png"}}, {{"type", "text"}, {"text", meta.dump()}}}), false);
}

Out BridgeCore::jobAnswer(const Json& mcpId, const std::string& name) const {
    const auto it = jobs_.find(name);
    if (it == jobs_.end() || it->second.is_null()) return toolText(mcpId, Json{{"job", name}, {"state", "running"}}, false);
    const Json& a = it->second;
    if (a.contains("error")) return toolText(mcpId, a["error"], true);
    if (const auto t = jobTools_.find(name); t != jobTools_.end() && t->second == "construe_image" && a.value("result", Json()).is_object() &&
                                              a["result"].contains("png"))
        return imageResult(mcpId, a);
    Json r = {{"job", name}, {"state", "done"}, {"result", a.value("result", Json())}, {"revision", a.value("revision", Json())}};
    for (const char* k : {"regen", "automatic", "selection"})
        if (a.contains(k)) r[k] = a[k];
    return toolText(mcpId, r, false);
}

std::vector<Out> BridgeCore::job(const Json& id, const Json& args, int64_t nowMs) {
    auto invalid = [&](const std::string& detail, const std::string& path) {
        return std::vector<Out>{toolText(id, Json{{"code", "API_INVALID_PARAMS"}, {"params", {{"detail", detail}, {"path", path}}}}, true)};
    };
    if (!args.contains("job") || !args["job"].is_string()) return invalid("job is the job of an answer", "/job");
    for (const char* k : {"wait", "cancel"})
        if (args.contains(k) && !args[k].is_boolean()) return invalid(std::string(k) + " is true or false", std::string("/") + k);
    const std::string name = args["job"].get<std::string>();
    const bool cancel = args.value("cancel", false), wait = args.value("wait", false);
    if (const auto it = jobs_.find(name); it != jobs_.end() && !cancel) {
        if (it->second.is_null() && wait) {
            jobWaiters_[name].push_back({id, nowMs});
            return {};
        }
        return {jobAnswer(id, name)};
    }
    if (programs_.empty()) return {toolText(id, Json{{"code", "MCP_NO_PROGRAM"}, {"params", Json::object()}}, true)};
    long long pid = programs_.front().pid;
    if (const auto p = jobPid_.find(name); p != jobPid_.end() &&
                                           std::any_of(programs_.begin(), programs_.end(), [&](const Program& x) { return x.pid == p->second; }))
        pid = p->second;
    if (cancel) jobs_.erase(name);
    return send(pid, id, "construe_job", "agent.job", args, std::nullopt, Json::object(), nowMs);
}

Out BridgeCore::gathered(const std::string& group) {
    auto g = gathers_.find(group);
    Json instances = g->second.instances;
    for (long long pid : g->second.pids)
        instances.push_back({{"pid", pid}, {"answered", false}, {"note", "the program did not answer in time: it is busy or hung"}});
    for (const auto& p : silent_)
        instances.push_back({{"pid", p.pid}, {"answered", false}, {"note", "the program did not answer the greeting: it is busy or hung"}});
    Json result = {{"instances", instances}};
    if (instances.size() == 1 && instances[0].contains("documents")) result["documents"] = instances[0]["documents"];
    if (!g->second.started.is_null()) result["started"] = g->second.started;
    const Json mcpId = g->second.mcpId;
    gathers_.erase(g);
    return toolText(mcpId, Json{{"result", result}}, false);
}

std::optional<long long> BridgeCore::programOf(const Json& args, std::string& failure) const {
    if (args.contains("instance")) {
        const Json& i = args["instance"];
        long long pid = -1;
        if (i.is_number_integer()) pid = i.get<long long>();
        else if (i.is_string() && !i.get<std::string>().empty() && i.get<std::string>().find_first_not_of("0123456789") == std::string::npos)
            pid = std::stoll(i.get<std::string>());
        for (const auto& p : programs_)
            if (p.pid == pid) return pid;
        failure = "API_INVALID_PARAMS";
        return std::nullopt;
    }
    if (programs_.size() == 1) return programs_.front().pid;
    if (!args.contains("document") || !args["document"].is_string()) {
        failure = "MCP_SEVERAL_PROGRAMS";
        return std::nullopt;
    }
    std::string local;
    return programFor(args["document"].get<std::string>(), local, failure);
}

}
