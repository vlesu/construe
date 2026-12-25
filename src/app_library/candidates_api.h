// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_library/app_library_export.h"

#include <QPoint>
#include <QStringList>

#include <functional>
#include <optional>
#include <string>
#include <vector>

class QWidget;

namespace construe::app_library {

struct ComponentCandidate {
    std::string id, name, kind;
};

CONSTRUE_APP_LIBRARY_API bool isComponentKind(const std::string& kind);
CONSTRUE_APP_LIBRARY_API std::vector<ComponentCandidate> componentCandidates(
    const std::vector<ComponentCandidate>& all, const std::function<bool(const std::string&)>& excluded = {});

CONSTRUE_APP_LIBRARY_API bool execPickOtherItem(QWidget* parent, const QPoint& global);
CONSTRUE_APP_LIBRARY_API std::optional<int> execCandidateMenu(QWidget* parent, const QStringList& rows,
                                                              const std::function<void(int)>& preview, const QPoint& global);

}
