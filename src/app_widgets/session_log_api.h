// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace construe::app {

inline constexpr int64_t ACTION_TRACE_WINDOW_MS = 15 * 60 * 1000;
inline constexpr int ACTION_TRACE_MAX = 3000;
inline constexpr int ACTION_TRACE_TEXT_MAX = 300;
inline constexpr int ACTION_TRACE_SAVE_MS = 2000;

enum class LogLevel { Info, Warning, Error };

CONSTRUE_APP_WIDGETS_API QString sanitizeForLog(const QString& text);

CONSTRUE_APP_WIDGETS_API QString logPath(const QString& dataDir);
CONSTRUE_APP_WIDGETS_API QString previousLogPath(const QString& dataDir);
CONSTRUE_APP_WIDGETS_API QString actionsLogPath(const QString& dataDir);
CONSTRUE_APP_WIDGETS_API QString previousActionsLogPath(const QString& dataDir);

CONSTRUE_APP_WIDGETS_API bool openSessionLog(const QString& dataDir);
CONSTRUE_APP_WIDGETS_API void closeSessionLog();
CONSTRUE_APP_WIDGETS_API bool sessionLogIsOpen();
CONSTRUE_APP_WIDGETS_API QString sessionLogPath();
CONSTRUE_APP_WIDGETS_API void logSession(LogLevel level, const QString& text);

inline constexpr int SHOWN_MESSAGES_KEEP = 50;

struct ShownMessage {
    int id = 0;
    std::string channel;
    std::string level;
    std::string title;
    std::string text;
    std::string code;
    std::string feature;
    std::string element;
    std::string source;
    std::string command;
    const void* window = nullptr;
    bool open = true;
    int64_t postedMs = 0, closedMs = 0;
};
using ShownMessageSource = std::function<std::pair<std::string, std::string>(const void* window)>;
CONSTRUE_APP_WIDGETS_API void setShownMessageSource(ShownMessageSource source);
CONSTRUE_APP_WIDGETS_API std::pair<std::string, std::string> shownMessageSourceOf(const void* window);
CONSTRUE_APP_WIDGETS_API int postShownMessage(ShownMessage m);
CONSTRUE_APP_WIDGETS_API void setShownMessageSubject(int id, const std::string& feature, const std::string& element, const std::string& code);
CONSTRUE_APP_WIDGETS_API void markShownMessageClosed(int id);
CONSTRUE_APP_WIDGETS_API std::vector<ShownMessage> shownMessages();
CONSTRUE_APP_WIDGETS_API int addShownMessageListener(std::function<void(const ShownMessage&)> listener);
CONSTRUE_APP_WIDGETS_API void removeShownMessageListener(int handle);
CONSTRUE_APP_WIDGETS_API void setShownMessageCloser(const void* window, std::function<bool(int id)> close);
CONSTRUE_APP_WIDGETS_API bool closeShownMessage(int id);
CONSTRUE_APP_WIDGETS_API void setShownMessageCloserOf(int id, std::function<bool()> close);
CONSTRUE_APP_WIDGETS_API void watchShownDialogs();
CONSTRUE_APP_WIDGETS_API void logSessionRaw(const char* level, const QString& text);
CONSTRUE_APP_WIDGETS_API QString sessionStartText(const QString& dataDir, const QString& version, const QString& os);
CONSTRUE_APP_WIDGETS_API void logSessionStart(const QString& dataDir, const QString& version, const QString& os);

CONSTRUE_APP_WIDGETS_API void traceAction(const QString& text);
CONSTRUE_APP_WIDGETS_API void saveActionTrace();

using ActionTraceClock = std::function<int64_t()>;

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API ActionTrace {
public:
    using Clock = app::ActionTraceClock;
    virtual ~ActionTrace();
    virtual void setClock(Clock clock) = 0;
    virtual int64_t now() const = 0;
    virtual void add(const QString& text) = 0;
    virtual QStringList lines() const = 0;
    virtual QByteArray text() const = 0;
    virtual int size() const = 0;
    virtual void clear() = 0;
};
CONSTRUE_APP_WIDGETS_API std::unique_ptr<ActionTrace> createActionTrace();
CONSTRUE_APP_WIDGETS_API ActionTrace& actionTrace();

}
