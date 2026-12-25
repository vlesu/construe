// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_agent/harness_config.h"

#include "base_json/json.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

#include <optional>

namespace construe::app {

namespace {

using Json = construe::Json;

QString home() {
    const QByteArray o = qgetenv("CONSTRUE_HARNESS_HOME");
    return o.isEmpty() ? QDir::homePath() : QString::fromLocal8Bit(o);
}

QString appData() {
    if (!qgetenv("CONSTRUE_HARNESS_HOME").isEmpty()) return home();
#if defined(Q_OS_WIN)
    const QByteArray a = qgetenv("APPDATA");
    return a.isEmpty() ? home() + "/AppData/Roaming" : QString::fromLocal8Bit(a);
#elif defined(Q_OS_MACOS)
    return home() + "/Library/Application Support";
#else
    return home() + "/.config";
#endif
}

ConfigWrite written(const QString& path) {
    ConfigWrite r;
    r.ok = true;
    r.path = path;
    return r;
}

ConfigWrite notWritten(const QString& path, const QString& detail) {
    ConfigWrite r;
    r.path = path;
    r.detail = detail;
    return r;
}

ConfigWrite save(const QString& path, const QByteArray& text) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(text) != text.size() || !f.commit()) return notWritten(path, f.errorString());
    return written(path);
}

QString tomlString(const QString& s) {
    QString out = s;
    out.replace("\\", "\\\\").replace("\"", "\\\"");
    return "\"" + out + "\"";
}

bool read(const QString& path, QByteArray& text) {
    QFile f(path);
    if (!f.exists()) return true;
    if (!f.open(QIODevice::ReadOnly)) return false;
    text = f.readAll();
    return true;
}

QString readError(const QString& path) {
    QFile f(path);
    if (f.open(QIODevice::ReadOnly)) return {};
    return f.errorString();
}

std::optional<QString> parseObject(const QByteArray& text, Json& j) {
    j = Json::object();
    if (text.trimmed().isEmpty()) return std::nullopt;
    try {
        j = Json::parse(text.toStdString());
    } catch (const std::exception& e) {
        return QString::fromStdString(e.what());
    }
    if (!j.is_object()) return QString("not a JSON object");
    return std::nullopt;
}

Json withJsonServer(Json j, Harness h, const QString& program) {
    Json server = {{"command", program.toStdString()}, {"args", Json::array({"--mcp-bridge"})}};
    if (h == Harness::ClaudeCode) server["type"] = "stdio";
    if (!j.contains("mcpServers") || !j["mcpServers"].is_object()) j["mcpServers"] = Json::object();
    j["mcpServers"]["construe"] = server;
    return j;
}

QByteArray withCodexServer(const QByteArray& old, const QString& program) {
    const QStringList lines = QString::fromUtf8(old).split('\n');
    QStringList kept;
    bool skipping = false;
    for (const QString& l : lines) {
        const QString t = l.trimmed();
        if (t.startsWith('[')) skipping = t == "[mcp_servers.construe]";
        if (!skipping) kept << l;
    }
    while (!kept.isEmpty() && kept.last().trimmed().isEmpty()) kept.removeLast();
    if (!kept.isEmpty()) kept << QString();
    kept << "[mcp_servers.construe]" << "command = " + tomlString(program) << "args = [\"--mcp-bridge\"]" << QString();
    return kept.join('\n').toUtf8();
}

std::optional<QString> codexCommand(const QByteArray& text) {
    bool inTable = false;
    for (const QString& l : QString::fromUtf8(text).split('\n')) {
        const QString t = l.trimmed();
        if (t.startsWith('[')) inTable = t == "[mcp_servers.construe]";
        if (!inTable || !t.startsWith("command")) continue;
        const qsizetype eq = t.indexOf('=');
        if (eq < 0) continue;
        const QString v = t.mid(eq + 1).trimmed();
        if (v.size() < 2 || !v.startsWith('"') || !v.endsWith('"')) return std::nullopt;
        QString out;
        for (qsizetype i = 1; i + 1 < v.size(); ++i) {
            if (v[i] == '\\' && i + 2 < v.size()) ++i;
            out += v[i];
        }
        return out;
    }
    return std::nullopt;
}

bool isConstrueRule(const std::string& rule) {
    const std::string r = CLAUDE_CODE_TOOLS_RULE;
    return rule == r || rule.rfind(r + "__", 0) == 0;
}

}

QString harnessName(Harness h) {
    switch (h) {
        case Harness::ClaudeDesktop: return "Claude Desktop";
        case Harness::ClaudeCode: return "Claude Code";
        case Harness::Codex: return "ChatGPT/Codex";
    }
    return {};
}

QString harnessConfigPath(Harness h) {
    switch (h) {
        case Harness::ClaudeDesktop: return appData() + "/Claude/claude_desktop_config.json";
        case Harness::ClaudeCode: return home() + "/.claude.json";
        case Harness::Codex: return home() + "/.codex/config.toml";
    }
    return {};
}

QString harnessPermissionPath(Harness h) { return h == Harness::ClaudeCode ? home() + "/.claude/settings.json" : QString(); }

ConfigWrite writeHarnessConfig(Harness h, const QString& program) {
    const QString path = harnessConfigPath(h);
    QByteArray old;
    if (!read(path, old)) return notWritten(path, readError(path));
    if (h == Harness::Codex) return save(path, withCodexServer(old, program));
    Json j, settings;
    if (const auto e = parseObject(old, j)) return notWritten(path, *e);
    const QString permissions = harnessPermissionPath(h);
    if (!permissions.isEmpty()) {
        QByteArray text;
        if (!read(permissions, text)) return notWritten(permissions, readError(permissions));
        if (const auto e = parseObject(text, settings)) return notWritten(permissions, *e);
    }
    j = withJsonServer(std::move(j), h, program);
    ConfigWrite w = save(path, QByteArray::fromStdString(j.dump(2) + "\n"));
    if (!w.ok || permissions.isEmpty()) return w;
    w.permissionPath = permissions;
    if (!settings.contains("permissions") || !settings["permissions"].is_object()) settings["permissions"] = Json::object();
    Json& perms = settings["permissions"];
    for (const auto& r : perms.value("deny", Json::array()))
        if (r.is_string() && isConstrueRule(r.get<std::string>())) w.deniedRule = QString::fromStdString(r.get<std::string>());
    if (!perms.contains("allow") || !perms["allow"].is_array()) perms["allow"] = Json::array();
    bool present = false;
    for (const auto& r : perms["allow"]) present = present || (r.is_string() && r.get<std::string>() == CLAUDE_CODE_TOOLS_RULE);
    if (!present) {
        perms["allow"].push_back(CLAUDE_CODE_TOOLS_RULE);
        const ConfigWrite p = save(permissions, QByteArray::fromStdString(settings.dump(2) + "\n"));
        if (!p.ok) return {false, permissions, p.detail, permissions, w.deniedRule};
    }
    return w;
}

ConfigRefresh refreshHarnessConfigs(const QString& program, const QStringList& ownCommands) {
    ConfigRefresh out;
    for (const Harness h : {Harness::ClaudeDesktop, Harness::ClaudeCode, Harness::Codex}) {
        const QString path = harnessConfigPath(h);
        QByteArray old;
        if (!QFileInfo::exists(path) || !read(path, old)) continue;
        QString command;
        Json j;
        if (h == Harness::Codex) {
            const auto c = codexCommand(old);
            if (!c) continue;
            command = *c;
        } else {
            if (parseObject(old, j) || !j.contains("mcpServers") || !j["mcpServers"].is_object()) continue;
            const Json& s = j["mcpServers"].value("construe", Json());
            if (!s.is_object() || !s.contains("command") || !s["command"].is_string()) continue;
            command = QString::fromStdString(s["command"].get<std::string>());
        }
        if (command == program || (!ownCommands.contains(command) && QFileInfo::exists(command))) continue;
        const ConfigWrite w = h == Harness::Codex ? save(path, withCodexServer(old, program))
                                                  : save(path, QByteArray::fromStdString(withJsonServer(std::move(j), h, program).dump(2) + "\n"));
        if (w.ok) out.rewritten << path;
        else out.failed << path + ": " + w.detail;
    }
    return out;
}

QString connectionSettingsText(const QString& program, const QString& commandLabel, const QString& serverLabel) {
    const Json fragment = {{"mcpServers", {{"construe", {{"command", program.toStdString()}, {"args", Json::array({"--mcp-bridge"})}}}}}};
    return commandLabel + " \"" + program + "\" --mcp-bridge\n" + serverLabel + " construe\n\n" + QString::fromStdString(fragment.dump(2)) + "\n";
}

}
