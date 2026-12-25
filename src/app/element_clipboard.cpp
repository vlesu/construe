// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/element_clipboard.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>

namespace construe::app {

namespace {
std::optional<Json>& stored() {
    static std::optional<Json> data;
    return data;
}
}

void ElementClipboard::put(const Json& data) {
    stored() = data;
    if (QClipboard* cb = QGuiApplication::clipboard()) {
        auto* mime = new QMimeData;
        mime->setData(ELEMENT_MIME_TYPE, QByteArray::fromStdString(data.dump()));
        mime->setText(QString::fromStdString(data.value("name", std::string())));
        cb->setMimeData(mime);
    }
}

std::optional<Json> ElementClipboard::get() {
    if (QClipboard* cb = QGuiApplication::clipboard())
        if (const QMimeData* m = cb->mimeData(); m && m->hasFormat(ELEMENT_MIME_TYPE)) {
            const QByteArray raw = m->data(ELEMENT_MIME_TYPE);
            auto j = Json::parse(raw.toStdString(), nullptr, false);
            if (j.is_object() && j.value("format", std::string()) == "construe-element") return j;
        }
    return stored();
}

const std::optional<Json>& ElementClipboard::internal() { return stored(); }

void ElementClipboard::clear() { stored().reset(); }

}
