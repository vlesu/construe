// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/keys.h"

namespace construe::app {

int macAnsiKey(quint32 vk) {
    static constexpr char kAnsi[] = "ASDFHGZXCV\0BQWERYT123465\0" "97\0" "80\0OU\0IP\0LJ\0K\0\0\0\0NM";
    if (vk >= sizeof(kAnsi) - 1) return 0;
    const char c = kAnsi[vk];
    return c ? int(c) : 0;
}

int physicalKeyFor(quint32 vk, int key, KeyPlatform platform) {
    if (platform == KeyPlatform::Mac) {
        if (key == Qt::Key_Backspace) return Qt::Key_Delete;
        if (key < 0x80 || key >= Qt::Key_Escape) return key;
        const int k = macAnsiKey(vk);
        return k ? k : key;
    }
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return int(vk);
    return key;
}

int physicalKey(const QKeyEvent* e) { return physicalKeyFor(e->nativeVirtualKey(), e->key(), kKeyPlatform); }

bool isTextField(const QWidget* w) {
    return w && (w->inherits("QLineEdit") || w->inherits("QAbstractSpinBox") || w->inherits("QTextEdit") ||
                 w->inherits("QPlainTextEdit") || w->inherits("QKeySequenceEdit"));
}

bool isDeleteKey(const QKeyEvent* e) { return physicalKey(e) == Qt::Key_Delete; }

}
