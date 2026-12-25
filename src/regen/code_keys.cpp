// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/module_key.h"

#include "freeform/module_key.h"
#include "gear/module_key.h"
#include "sheet/module_key.h"
#include "sketch/module_key.h"
#include "solutions/module_key.h"

namespace construe::regen {

std::string codeKeys() {
    return std::string("regen ") + moduleKey() + " sheet " + sheet::moduleKey() + " gear " + gear::moduleKey() + " freeform " +
           freeform::moduleKey() + " solutions " + solutions::moduleKey() + " sketch " + sketch::moduleKey();
}

}
