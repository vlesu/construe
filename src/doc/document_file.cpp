// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "doc/document_io.h"
#include "doc/document.h"
#include "doc/model.h"

#include "base_util/files.h"
#include "base_util/long_path.h"

#include <fstream>
#include <sstream>

namespace construe::doc {

Result<Document> readDocumentFile(const std::string& path) {
    if (auto tooLong = pathTooLong(path)) return *tooLong;
    std::ifstream f(u8path(path), std::ios::binary);
    if (!f) return Error("IO_READ").with("detail", std::string("cannot open")).with("file", path);
    std::stringstream ss;
    ss << f.rdbuf();
    if (f.bad()) return Error("IO_READ").with("detail", std::string("read failed")).with("file", path);
    return parse(ss.str());
}

bool isCannotOpen(const Error& e) {
    const std::string* d = e.stringParam("detail");
    return e.code == "IO_READ" && d && *d == "cannot open";
}

}
