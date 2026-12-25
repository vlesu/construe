// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/tree_search.h"

#include <QRegularExpression>

#include <algorithm>

namespace construe::app {

namespace {

QString norm(QString s) {
    s = s.toLower();
    s.replace(QChar(0x0451), QChar(0x0435));
    return s;
}

}

QStringList expressionIdentifiers(const std::string& text) {
    static const QRegularExpression id("(?<![\\w.])([A-Za-z_\\x{0400}-\\x{04FF}][\\w]*(?:\\.[A-Za-z_\\x{0400}-\\x{04FF}][\\w]*)*)",
                                       QRegularExpression::UseUnicodePropertiesOption);
    QStringList out;
    auto it = id.globalMatch(QString::fromStdString(text));
    while (it.hasNext()) {
        const QString n = it.next().captured(1);
        if (!out.contains(n)) out << n;
    }
    return out;
}

bool treeSearchMatches(const TreeSearchSubject& s, const QString& query) {
    const QStringList words = norm(query).split(' ', Qt::SkipEmptyParts);
    if (words.isEmpty()) return true;
    const QString name = norm(s.name);
    for (const QString& w : words) {
        bool hit = name.contains(w);
        for (const QString& t : s.types) hit = hit || norm(t).contains(w);
        for (const QString& i : s.identifiers) {
            const QString n = norm(i);
            hit = hit || n == w || n.startsWith(w) || n.section('.', -1) == w;
        }
        if (!hit) return false;
    }
    return true;
}

}
