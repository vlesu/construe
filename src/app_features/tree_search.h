// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"

#include <QString>
#include <QStringList>

#include <string>

namespace construe::app {

struct TreeSearchSubject {
    QString name;
    QStringList types;
    QStringList identifiers;
};

CONSTRUE_APP_FEATURES_API QStringList expressionIdentifiers(const std::string& text);
CONSTRUE_APP_FEATURES_API bool treeSearchMatches(const TreeSearchSubject& s, const QString& query);

}
