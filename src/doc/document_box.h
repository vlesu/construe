// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "doc/doc_export.h"
#include "doc/document_fwd.h"

#include <memory>

namespace construe::doc {

class CONSTRUE_DOC_API DocumentBox {
public:
    DocumentBox();
    DocumentBox(const Document& d);
    DocumentBox(Document&& d);
    DocumentBox(const DocumentBox& o);
    DocumentBox(DocumentBox&& o) noexcept;
    DocumentBox& operator=(const DocumentBox& o);
    DocumentBox& operator=(DocumentBox&& o) noexcept;
    ~DocumentBox();

    Document& operator*() { return *p_; }
    const Document& operator*() const { return *p_; }
    Document* operator->() { return p_.get(); }
    const Document* operator->() const { return p_.get(); }
    operator const Document&() const { return *p_; }

private:
    struct Deleter {
        void operator()(Document* p) const noexcept;
    };
    std::unique_ptr<Document, Deleter> p_;
};

}
