// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/session_log.h"

#include "app_widgets/messages.h"
#include "base_error/log.h"

#include <QApplication>
#include <QCoreApplication>
#include <QEvent>
#include <QMessageBox>
#include <QPointer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QSaveFile>
#include <QSysInfo>
#include <QTimer>

#include <cstdio>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace construe::app {

namespace {

QMutex g_logMutex;
QFile* g_logFile = nullptr;
QString g_actionsPath;
bool g_saveScheduled = false;

QString isoNow() { return QDateTime::currentDateTime().toString(Qt::ISODateWithMs); }

void writeLine(const QByteArray& line) {
    QMutexLocker lock(&g_logMutex);
    if (!g_logFile || !g_logFile->isOpen()) return;
    g_logFile->write(line);
    g_logFile->flush();
}

const char* levelName(LogLevel l) {
    switch (l) {
    case LogLevel::Info: return "info";
    case LogLevel::Warning: return "warning";
    case LogLevel::Error: return "error";
    }
    return "info";
}

void rotate(const QString& current, const QString& previous) {
    QFile::remove(previous);
    QFile::rename(current, previous);
}

}

QString sanitizeForLog(const QString& textIn) {
    QString t = textIn;
    const QString home = QDir::homePath();
    if (home.size() > 1) {
#ifdef _WIN32
        const Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
        const Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
        t.replace(QDir::toNativeSeparators(home), "~", cs);
        t.replace(QDir::fromNativeSeparators(home), "~", cs);
    }
    t.replace("\r\n", "\n");
    t.replace('\n', QChar(0x23CE));
    t.replace('\r', ' ');
    if (t.size() > ACTION_TRACE_TEXT_MAX) t = t.left(ACTION_TRACE_TEXT_MAX - 1) + QChar(0x2026);
    return t;
}

QString logPath(const QString& dataDir) { return dataDir + "/logs/construe.log"; }
QString previousLogPath(const QString& dataDir) { return dataDir + "/logs/construe.prev.log"; }
QString actionsLogPath(const QString& dataDir) { return dataDir + "/logs/actions.log"; }
QString previousActionsLogPath(const QString& dataDir) { return dataDir + "/logs/actions.prev.log"; }

bool openSessionLog(const QString& dataDir) {
    closeSessionLog();
    if (dataDir.isEmpty()) return false;
    QDir().mkpath(dataDir + "/logs");
    rotate(logPath(dataDir), previousLogPath(dataDir));
    rotate(actionsLogPath(dataDir), previousActionsLogPath(dataDir));
    auto* f = new QFile(logPath(dataDir));
    if (!f->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        delete f;
        return false;
    }
    {
        QMutexLocker lock(&g_logMutex);
        g_logFile = f;
        g_actionsPath = actionsLogPath(dataDir);
    }
    log::setSink([](log::Level level, std::string_view m) {
        if (level < log::Level::Info) return;
        const QString msg = QString::fromUtf8(m.data(), qsizetype(m.size()));
        logSession(level == log::Level::Info ? LogLevel::Info : level == log::Level::Warn ? LogLevel::Warning : LogLevel::Error, msg);
        if (level >= log::Level::Warn) std::fprintf(stderr, "%s\n", msg.toLocal8Bit().constData());
    });
    return true;
}

void closeSessionLog() {
    if (!sessionLogIsOpen()) return;
    saveActionTrace();
    log::setSink({});
    QMutexLocker lock(&g_logMutex);
    delete g_logFile;
    g_logFile = nullptr;
    g_actionsPath.clear();
}

bool sessionLogIsOpen() {
    QMutexLocker lock(&g_logMutex);
    return g_logFile != nullptr;
}

QString sessionLogPath() {
    QMutexLocker lock(&g_logMutex);
    return g_logFile ? g_logFile->fileName() : QString();
}

void logSessionRaw(const char* level, const QString& text) {
    writeLine(isoNow().toUtf8() + " " + level + " " + sanitizeForLog(text).toUtf8() + "\n");
}

void logSession(LogLevel level, const QString& text) {
    logSessionRaw(levelName(level), text);
    if (level == LogLevel::Info) return;
    ShownMessage m;
    m.channel = "log";
    m.level = level == LogLevel::Error ? "error" : "warning";
    m.text = text.toStdString();
    m.open = false;
    postShownMessage(std::move(m));
}

namespace {

struct ShownRegistry {
    std::mutex mu;
    int next = 0;
    std::deque<ShownMessage> messages;
    std::map<int, std::function<void(const ShownMessage&)>> listeners;
    int nextListener = 0;
    std::map<const void*, std::function<bool(int)>> closers;
    std::map<int, std::function<bool()>> ownClosers;
    ShownMessageSource source;
};

ShownRegistry& shown() {
    static ShownRegistry r;
    return r;
}

int64_t nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

void trimShown(ShownRegistry& r) {
    size_t closed = 0;
    for (const auto& m : r.messages) closed += m.open ? 0 : 1;
    for (auto it = r.messages.begin(); closed > size_t(SHOWN_MESSAGES_KEEP) && it != r.messages.end();)
        if (!it->open) it = r.messages.erase(it), --closed;
        else ++it;
}

}

void setShownMessageSource(ShownMessageSource source) {
    std::lock_guard lk(shown().mu);
    shown().source = std::move(source);
}

std::pair<std::string, std::string> shownMessageSourceOf(const void* window) {
    ShownMessageSource source;
    {
        std::lock_guard lk(shown().mu);
        source = shown().source;
    }
    return source && window ? source(window) : std::pair<std::string, std::string>{"person", ""};
}

int postShownMessage(ShownMessage m) {
    ShownRegistry& r = shown();
    const auto [who, command] = shownMessageSourceOf(m.window);
    std::vector<std::function<void(const ShownMessage&)>> listeners;
    {
        std::lock_guard lk(r.mu);
        m.id = ++r.next;
        m.source = who;
        m.command = command;
        m.postedMs = nowMs();
        r.messages.push_back(m);
        trimShown(r);
        for (const auto& [h, l] : r.listeners) listeners.push_back(l);
    }
    for (const auto& l : listeners) l(m);
    return m.id;
}

void setShownMessageSubject(int id, const std::string& feature, const std::string& element, const std::string& code) {
    std::lock_guard lk(shown().mu);
    for (auto& m : shown().messages)
        if (m.id == id) m.feature = feature, m.element = element, m.code = code;
}

void markShownMessageClosed(int id) {
    ShownRegistry& r = shown();
    std::lock_guard lk(r.mu);
    for (auto& m : r.messages)
        if (m.id == id && m.open) m.open = false, m.closedMs = nowMs();
    trimShown(r);
}

std::vector<ShownMessage> shownMessages() {
    std::lock_guard lk(shown().mu);
    return {shown().messages.begin(), shown().messages.end()};
}

int addShownMessageListener(std::function<void(const ShownMessage&)> listener) {
    std::lock_guard lk(shown().mu);
    const int h = ++shown().nextListener;
    shown().listeners[h] = std::move(listener);
    return h;
}

void removeShownMessageListener(int handle) {
    std::lock_guard lk(shown().mu);
    shown().listeners.erase(handle);
}

void setShownMessageCloser(const void* window, std::function<bool(int id)> close) {
    std::lock_guard lk(shown().mu);
    if (close) shown().closers[window] = std::move(close);
    else shown().closers.erase(window);
}

bool closeShownMessage(int id) {
    std::function<bool(int)> close;
    std::function<bool()> own;
    {
        std::lock_guard lk(shown().mu);
        for (const auto& m : shown().messages)
            if (m.id == id && m.open) {
                if (const auto o = shown().ownClosers.find(id); o != shown().ownClosers.end()) own = o->second;
                else if (const auto it = shown().closers.find(m.window); it != shown().closers.end()) close = it->second;
            }
    }
    if (own) return own();
    return close && close(id);
}

void setShownMessageCloserOf(int id, std::function<bool()> close) {
    std::lock_guard lk(shown().mu);
    if (close) shown().ownClosers[id] = std::move(close);
    else shown().ownClosers.erase(id);
}

namespace {

class DialogWatcher : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject* o, QEvent* e) override {
        auto* box = qobject_cast<QMessageBox*>(o);
        if (!box) return false;
        if (e->type() == QEvent::Show && !box->property("shownId").isValid()) {
            ShownMessage m;
            m.channel = "dialog";
            switch (box->icon()) {
                case QMessageBox::Critical: m.level = "error"; break;
                case QMessageBox::Warning: m.level = "warning"; break;
                case QMessageBox::Question: m.level = "question"; break;
                default: m.level = "info"; break;
            }
            m.title = box->windowTitle().toStdString();
            QString text = box->text();
            if (!box->informativeText().isEmpty()) text += "\n" + box->informativeText();
            m.text = text.toStdString();
            const QWidget* owner = box->parentWidget() ? box->parentWidget()->window() : QApplication::activeWindow();
            m.window = owner;
            const int id = postShownMessage(std::move(m));
            box->setProperty("shownId", id);
            setShownMessageCloserOf(id, [b = QPointer<QMessageBox>(box)] {
                if (!b) return false;
                b->reject();
                return true;
            });
        } else if ((e->type() == QEvent::Hide || e->type() == QEvent::Close) && box->property("shownId").isValid()) {
            const int id = box->property("shownId").toInt();
            box->setProperty("shownId", QVariant());
            setShownMessageCloserOf(id, nullptr);
            markShownMessageClosed(id);
        }
        return false;
    }
};

}

void watchShownDialogs() {
    static DialogWatcher* watcher = nullptr;
    if (watcher || !qApp) return;
    watcher = new DialogWatcher(qApp);
    qApp->installEventFilter(watcher);
}

QString sessionStartText(const QString& dataDir, const QString& version, const QString& os) {
    return QString("session start: construe %1; system %2; Qt %3; language %4; data directory %5")
        .arg(version, os, QString::fromLatin1(qVersion()), language(), QDir::toNativeSeparators(dataDir));
}

void logSessionStart(const QString& dataDir, const QString& version, const QString& os) {
    logSession(LogLevel::Info, sessionStartText(dataDir, version, os));
    traceAction("session start");
}

ActionTrace::ActionTrace() = default;

void ActionTrace::setClock(Clock clock) { clock_ = std::move(clock); }

int64_t ActionTrace::now() const { return clock_ ? clock_() : QDateTime::currentMSecsSinceEpoch(); }

void ActionTrace::prune(int64_t t) const {
    while (!records_.empty() && (records_.front().at < t - ACTION_TRACE_WINDOW_MS || int(records_.size()) > ACTION_TRACE_MAX))
        records_.pop_front();
}

void ActionTrace::add(const QString& text) {
    const int64_t t = now();
    records_.push_back({t, sanitizeForLog(text)});
    prune(t);
}

QStringList ActionTrace::lines() const {
    prune(now());
    QStringList out;
    for (const Record& r : records_) out << QDateTime::fromMSecsSinceEpoch(r.at).toString(Qt::ISODateWithMs) + " " + r.text;
    return out;
}

QByteArray ActionTrace::text() const {
    const QStringList l = lines();
    return l.isEmpty() ? QByteArray() : l.join('\n').toUtf8() + "\n";
}

int ActionTrace::size() const {
    prune(now());
    return int(records_.size());
}

void ActionTrace::clear() { records_.clear(); }

ActionTrace& actionTrace() {
    static ActionTrace t;
    return t;
}

void saveActionTrace() {
    QString path;
    {
        QMutexLocker lock(&g_logMutex);
        path = g_actionsPath;
    }
    g_saveScheduled = false;
    if (path.isEmpty()) return;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(actionTrace().text());
    f.commit();
}

void traceAction(const QString& text) {
    actionTrace().add(text);
    if (g_saveScheduled || !sessionLogIsOpen()) return;
    if (!QCoreApplication::instance()) return saveActionTrace();
    g_saveScheduled = true;
    QTimer::singleShot(ACTION_TRACE_SAVE_MS, QCoreApplication::instance(), [] { saveActionTrace(); });
}

}
