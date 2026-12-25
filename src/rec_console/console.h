// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_json/json.h"
#include "rec_console/rec_console_export.h"

#include <string>
#include <vector>

namespace construe::rec_console {

struct Options {
    std::string input;
    std::string out;
    std::string log;
    std::string body;
    double roundTolerance = 0.01;
    double healTolerance = 0.05;
    double timeLimit = 0;
    std::string steps;
};

CONSTRUE_REC_CONSOLE_API bool parseArgs(const std::vector<std::string>& args, Options& o, std::string& error);

CONSTRUE_REC_CONSOLE_API std::string usage();

CONSTRUE_REC_CONSOLE_API double bodySeconds(const Options& o);

CONSTRUE_REC_CONSOLE_API Json run(const Options& o);

CONSTRUE_REC_CONSOLE_API std::string summary(const Json& log);

CONSTRUE_REC_CONSOLE_API int runProgram(int argc, char** argv);

}
