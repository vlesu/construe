// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/app_view_export.h"

#include <QImage>

namespace construe::app {

class View;

CONSTRUE_APP_VIEW_API QImage renderFrame(View& view, int width, int height);

}
