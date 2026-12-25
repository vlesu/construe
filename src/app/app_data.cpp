// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/app_data.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>
#include <utility>

namespace construe::app {

namespace {

bool samePath(const QString& a, const QString& b) {
#if defined(_WIN32) || defined(__APPLE__)
    return QDir::cleanPath(a).compare(QDir::cleanPath(b), Qt::CaseInsensitive) == 0;
#else
    return QDir::cleanPath(a) == QDir::cleanPath(b);
#endif
}

bool writeAtomic(const QString& path, const QByteArray& data) {
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(data);
    return f.commit();
}

QString recoveryBase(qint64 pid, int window) {
    return window > 0 ? QString("recovery-%1-%2").arg(pid).arg(window) : QString("recovery-%1").arg(pid);
}
QString copyName(qint64 pid, int window) { return recoveryBase(pid, window) + ".construe"; }
QString infoName(qint64 pid, int window) { return recoveryBase(pid, window) + ".json"; }

template <class Keep>
std::vector<Recovery> scanRecoveries(const QString& dir, Keep keep) {
    static const QRegularExpression re(R"(^recovery-(\d+)(?:-(\d+))?\.json$)");
    std::vector<Recovery> out;
    const QDir d(dir);
    for (const QString& name : d.entryList({"recovery-*.json"}, QDir::Files)) {
        const auto m = re.match(name);
        if (!m.hasMatch()) continue;
        bool ok = false;
        const qint64 pid = m.captured(1).toLongLong(&ok);
        const int window = m.captured(2).isEmpty() ? 0 : m.captured(2).toInt();
        if (!ok || !keep(pid) || !QFile::exists(d.filePath(copyName(pid, window)))) continue;
        QFile f(d.filePath(name));
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        Recovery r;
        r.pid = pid;
        r.window = window;
        r.copyPath = d.filePath(copyName(pid, window));
        if (o.value("original").isString()) r.original = o.value("original").toString();
        r.savedAt = QDateTime::fromString(o.value("savedAt").toString(), Qt::ISODateWithMs);
        out.push_back(r);
    }
    std::stable_sort(out.begin(), out.end(), [](const Recovery& a, const Recovery& b) {
        if (a.savedAt != b.savedAt) return a.savedAt > b.savedAt;
        return a.pid != b.pid ? a.pid < b.pid : a.window < b.window;
    });
    return out;
}

constexpr const char* STAMP_FORMAT = "yyyy-MM-dd_HH-mm-ss";
constexpr const char* FOLDER_INFO = "document.json";

std::optional<std::pair<QString, int>> versionKey(const QString& fileName) {
    static const QRegularExpression re(R"(^.*_(\d{4}-\d\d-\d\d_\d\d-\d\d-\d\d)(?:_(\d+))?\.construe$)");
    const auto m = re.match(fileName);
    if (!m.hasMatch()) return std::nullopt;
    return std::make_pair(m.captured(1), m.captured(2).isEmpty() ? 1 : m.captured(2).toInt());
}

bool writeFolderInfo(const QString& folderPath, const std::optional<QString>& original, const QDateTime& at) {
    QJsonObject o;
    o["original"] = original ? QJsonValue(*original) : QJsonValue(QJsonValue::Null);
    o["lastOpened"] = at.toString(Qt::ISODateWithMs);
    return writeAtomic(QDir(folderPath).filePath(FOLDER_INFO), QJsonDocument(o).toJson());
}

QDateTime folderLastUse(const QString& folderPath) {
    QFile f(QDir(folderPath).filePath(FOLDER_INFO));
    if (f.open(QIODevice::ReadOnly)) {
        const QDateTime t = QDateTime::fromString(QJsonDocument::fromJson(f.readAll()).object().value("lastOpened").toString(), Qt::ISODateWithMs);
        if (t.isValid()) return t;
    }
    QDateTime newest;
    for (const QFileInfo& fi : QDir(folderPath).entryInfoList(QDir::Files | QDir::Hidden))
        if (!newest.isValid() || fi.lastModified() > newest) newest = fi.lastModified();
    return newest;
}

}

QStringList addRecent(QStringList list, const QString& path) {
    list = removeRecent(list, path);
    list.prepend(path);
    while (list.size() > RECENT_FILES_MAX) list.removeLast();
    return list;
}

QStringList removeRecent(QStringList list, const QString& path) {
    QStringList out;
    for (const QString& p : list)
        if (!samePath(p, path)) out << p;
    return out;
}

QString commandLineDocument(const QStringList& arguments) {
    for (qsizetype i = 1; i < arguments.size(); ++i) {
        if (arguments[i] == "--data-dir" || arguments[i] == "--agent-allow" || arguments[i] == "--agent-grant") ++i;
        else if (!arguments[i].isEmpty() && !arguments[i].startsWith('-')) return arguments[i];
    }
    return {};
}

OpenKind openKindOf(const QString& path) {
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == "construe") return OpenKind::Document;
    if (ext == "fcstd") return OpenKind::Fcstd;
    if (ext == "step" || ext == "stp" || ext == "igs" || ext == "iges") return OpenKind::ImportSolid;
    if (ext == "stl" || ext == "3mf" || ext == "obj") return OpenKind::ImportMesh;
    return OpenKind::Unknown;
}

bool isAutosaveVersion(const QString& versionsDir, const QString& path) {
    if (versionsDir.isEmpty() || path.isEmpty()) return false;
    QString dir = QDir::cleanPath(QFileInfo(versionsDir).absoluteFilePath()) + "/";
    QString file = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
#if defined(_WIN32) || defined(__APPLE__)
    dir = dir.toLower();
    file = file.toLower();
#endif
    return file.startsWith(dir);
}

QStringList loadRecent(const QString& dir) {
    QFile f(QDir(dir).filePath("recent.json"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QJsonDocument j = QJsonDocument::fromJson(f.readAll());
    QStringList out;
    for (const auto& v : j.object().value("recent").toArray())
        if (v.isString() && !v.toString().isEmpty()) out << v.toString();
    while (out.size() > RECENT_FILES_MAX) out.removeLast();
    return out;
}

bool saveRecent(const QString& dir, const QStringList& list) {
    QDir().mkpath(dir);
    QJsonObject o;
    o["recent"] = QJsonArray::fromStringList(list);
    return writeAtomic(QDir(dir).filePath("recent.json"), QJsonDocument(o).toJson());
}

bool writeRecovery(const QString& dir, qint64 pid, int window, const QByteArray& documentText, const std::optional<QString>& original,
                   const QDateTime& savedAt) {
    QDir().mkpath(dir);
    if (!writeAtomic(QDir(dir).filePath(copyName(pid, window)), documentText)) return false;
    QJsonObject o;
    o["original"] = original ? QJsonValue(*original) : QJsonValue(QJsonValue::Null);
    o["savedAt"] = savedAt.toString(Qt::ISODateWithMs);
    return writeAtomic(QDir(dir).filePath(infoName(pid, window)), QJsonDocument(o).toJson());
}

std::vector<Recovery> findRecoveries(const QString& dir, qint64 ownPid) {
    return scanRecoveries(dir, [ownPid](qint64 pid) { return pid != ownPid; });
}

std::optional<QString> recoveryOriginal(const QString& copyPath) {
    const QFileInfo fi(copyPath);
    QFile f(fi.dir().filePath(fi.completeBaseName() + ".json"));
    if (!f.open(QIODevice::ReadOnly)) return std::nullopt;
    const QJsonValue v = QJsonDocument::fromJson(f.readAll()).object().value("original");
    if (!v.isString()) return std::nullopt;
    return v.toString();
}

QString newestRecoveryCopy(const QString& dir, qint64 pid) {
    const QString base = QString("recovery-%1").arg(pid);
    QString best;
    QDateTime bestAt;
    for (const QFileInfo& fi : QDir(dir).entryInfoList({base + ".construe", base + "-*.construe"}, QDir::Files)) {
        static const QRegularExpression window(R"(^-\d+$)");
        const QString rest = fi.completeBaseName().mid(base.size());
        if (!rest.isEmpty() && !window.match(rest).hasMatch()) continue;
        if (best.isEmpty() || fi.lastModified() > bestAt) best = fi.filePath(), bestAt = fi.lastModified();
    }
    return best;
}

void removeRecovery(const QString& dir, qint64 pid, int window) {
    QFile::remove(QDir(dir).filePath(copyName(pid, window)));
    QFile::remove(QDir(dir).filePath(infoName(pid, window)));
}

QString versionsFolderForPath(const QString& documentPath) {
    QString key = QDir::cleanPath(QFileInfo(documentPath).absoluteFilePath());
#if defined(_WIN32) || defined(__APPLE__)
    key = key.toLower();
#endif
    const QByteArray hash = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex().left(8);
    return QFileInfo(documentPath).completeBaseName() + "_" + QString::fromLatin1(hash);
}

QString versionsFolderForNew(const QString& versionsDir, const QDateTime& at) {
    const QString base = "untitled_" + at.toString(STAMP_FORMAT);
    QString name = base;
    for (int n = 2; QFileInfo::exists(QDir(versionsDir).filePath(name)); ++n) name = base + "_" + QString::number(n);
    return name;
}

QStringList listVersions(const QString& folderPath) {
    std::vector<std::pair<std::pair<QString, int>, QString>> found;
    for (const QString& name : QDir(folderPath).entryList({"*.construe"}, QDir::Files))
        if (auto k = versionKey(name)) found.push_back({*k, name});
    std::sort(found.begin(), found.end());
    QStringList out;
    for (const auto& f : found) out << QDir(folderPath).filePath(f.second);
    return out;
}

QString writeVersion(const QString& versionsDir, const QString& folder, const QString& base, const QByteArray& documentText,
                     const std::optional<QString>& original, const QDateTime& at, int keep) {
    const QString folderPath = QDir(versionsDir).filePath(folder);
    if (!QDir().mkpath(folderPath)) return {};
    const QString stem = base + "_" + at.toString(STAMP_FORMAT);
    QString path = QDir(folderPath).filePath(stem + ".construe");
    for (int n = 2; QFileInfo::exists(path); ++n) path = QDir(folderPath).filePath(stem + "_" + QString::number(n) + ".construe");
    if (!writeAtomic(path, documentText)) return {};
    writeFolderInfo(folderPath, original, at);
    QStringList all = listVersions(folderPath);
    for (qsizetype i = 0; i + std::max(keep, 1) < all.size(); ++i) QFile::remove(all[i]);
    return path;
}

void touchVersions(const QString& versionsDir, const QString& folder, const std::optional<QString>& original, const QDateTime& at) {
    const QString folderPath = QDir(versionsDir).filePath(folder);
    if (!QFileInfo(folderPath).isDir()) return;
    writeFolderInfo(folderPath, original, at);
}

std::optional<QString> versionOriginal(const QString& versionsDir, const QString& path) {
    if (versionsDir.isEmpty()) return std::nullopt;
    const QFileInfo fi(path);
    const QString folderPath = fi.absolutePath();
    if (!samePath(QFileInfo(folderPath).absolutePath(), QFileInfo(versionsDir).absoluteFilePath())) return std::nullopt;
    if (!versionKey(fi.fileName())) return std::nullopt;
    QFile f(QDir(folderPath).filePath(FOLDER_INFO));
    if (!f.open(QIODevice::ReadOnly)) return std::nullopt;
    const QJsonValue original = QJsonDocument::fromJson(f.readAll()).object().value("original");
    if (!original.isString() || original.toString().isEmpty()) return std::nullopt;
    return original.toString();
}

QStringList removeStaleVersions(const QString& versionsDir, const QDateTime& now, int days) {
    QStringList removed;
    const QDir root(versionsDir);
    for (const QString& name : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString folderPath = root.filePath(name);
        const QDateTime last = folderLastUse(folderPath);
        if (last.isValid() && last.addDays(days) > now) continue;
        for (const QString& v : listVersions(folderPath)) QFile::remove(v);
        QFile::remove(QDir(folderPath).filePath(FOLDER_INFO));
        root.rmdir(name);
        removed << name;
    }
    return removed;
}

}
