// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/expr_input.h"

#include <QRegularExpression>

#include <cmath>

namespace construe::app {

std::string normalizeExprInput(const QString& text) {
    QString t = text.trimmed();
    if (t.startsWith('=')) t = t.mid(1).trimmed();
    static const QRegularExpression comma("^([+-]?)(\\d*),(\\d*)([eE][+-]?\\d+)?\\s*(mm|cm|m|in|ft|deg|rad)?$");
    if (auto m = comma.match(t); m.hasMatch() && (!m.captured(2).isEmpty() || !m.captured(3).isEmpty()))
        t = m.captured(1) + m.captured(2) + "." + m.captured(3) + m.captured(4) + (m.captured(5).isEmpty() ? "" : " " + m.captured(5));
    return t.toStdString();
}

bool isPlainNumber(const std::string& normalized) {
    static const QRegularExpression number("^[+-]?(\\d+\\.?\\d*|\\.\\d+)([eE][+-]?\\d+)?\\s*(mm|cm|m|in|ft|deg|rad)?$");
    return number.match(QString::fromStdString(normalized)).hasMatch();
}

std::optional<double> parseDecimal(const QString& text) {
    QString t = text.trimmed();
    t.replace(',', '.');
    t.replace(QChar(0x2212), '-');
    bool ok = false;
    const double v = t.toDouble(&ok);
    if (!ok || !std::isfinite(v)) return std::nullopt;
    return v;
}

}
