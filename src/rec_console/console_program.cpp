// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "rec_console/console.h"

#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>

#include <shellapi.h>
#endif

namespace construe::rec_console {

namespace {

std::vector<std::string> arguments(int argc, char** argv) {
#ifdef _WIN32
    (void)argc;
    (void)argv;
    std::vector<std::string> out;
    int n = 0;
    LPWSTR* w = CommandLineToArgvW(GetCommandLineW(), &n);
    for (int i = 1; i < n; ++i) {
        const int len = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, nullptr, 0, nullptr, nullptr);
        std::string s(size_t(len), 0);
        WideCharToMultiByte(CP_UTF8, 0, w[i], -1, s.data(), len, nullptr, nullptr);
        s.pop_back();
        out.push_back(s);
    }
    LocalFree(w);
    return out;
#else
    return std::vector<std::string>(argv + 1, argv + argc);
#endif
}

}

int runProgram(int argc, char** argv) {
    Options o;
    std::string error;
    if (!parseArgs(arguments(argc, argv), o, error)) {
        std::cerr << error << "\n" << usage();
        return 2;
    }
    const auto log = run(o);
    std::cout << summary(log);
    return log.value("status", "") == "ok" ? 0 : 1;
}

}
