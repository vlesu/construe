// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_freeform/forms.h"

namespace construe::api_freeform {

Forms::Forms(Session& s) : s_(&s) {}

Forms of(Session& s) {
    return Forms(s);
}

const Forms of(const Session& s) {
    return Forms(const_cast<Session&>(s));
}

}
