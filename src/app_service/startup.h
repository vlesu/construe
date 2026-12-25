// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace construe::app_widgets {
class AppSettings;
}

namespace construe::app_service {

struct BuildInfo {
    long long number = 0;
    std::string commit;
    std::string updateOs;
    std::string packageFormat;
};
CONSTRUE_APP_SERVICE_API void setBuildInfo(const BuildInfo& info);
CONSTRUE_APP_SERVICE_API const BuildInfo& buildInfo();

CONSTRUE_APP_SERVICE_API void setPortableMode(bool portable);
CONSTRUE_APP_SERVICE_API void installLogFile(const std::string& dataDir);
CONSTRUE_APP_SERVICE_API void installCrashHandler(const std::string& dataDir);
CONSTRUE_APP_SERVICE_API bool setReportTrustToken(app_widgets::AppSettings& settings, const std::string& token);

class CONSTRUE_APP_SERVICE_API HangWatchdog {
public:
    virtual ~HangWatchdog();
    virtual int hangs() const = 0;
};
CONSTRUE_APP_SERVICE_API int hangLimitMs();
CONSTRUE_APP_SERVICE_API std::unique_ptr<HangWatchdog> startHangWatchdog(const std::string& dataDir, int limitMs,
                                                                          std::function<void()> hangEnded);

struct StartupFailure {
    long long pid = 0;
    std::string started;
    std::string text;
    std::vector<std::string> args;
};
struct StartupMarker {
    bool written = false;
    std::string file;
};
CONSTRUE_APP_SERVICE_API StartupMarker writeStartupFailure(const std::string& dataDir, const StartupFailure& failure);

}
