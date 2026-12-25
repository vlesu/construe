// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QKeyEvent>
#include <QWidget>

namespace construe::app {

enum class KeyPlatform { Windows, Mac, Other };

#ifdef Q_OS_MACOS
inline constexpr KeyPlatform kKeyPlatform = KeyPlatform::Mac;
#elif defined(Q_OS_WIN)
inline constexpr KeyPlatform kKeyPlatform = KeyPlatform::Windows;
#else
inline constexpr KeyPlatform kKeyPlatform = KeyPlatform::Other;
#endif

CONSTRUE_APP_WIDGETS_API int macAnsiKey(quint32 vk);

CONSTRUE_APP_WIDGETS_API int physicalKeyFor(quint32 vk, int key, KeyPlatform platform);

CONSTRUE_APP_WIDGETS_API int physicalKey(const QKeyEvent* e);

CONSTRUE_APP_WIDGETS_API bool isTextField(const QWidget* w);

CONSTRUE_APP_WIDGETS_API bool isDeleteKey(const QKeyEvent* e);

}
