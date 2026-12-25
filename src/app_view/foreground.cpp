// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_view/foreground.h"

#include <QApplication>
#include <QDialog>
#include <QList>
#include <QPointer>
#include <QToolTip>
#include <QWidget>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#endif

namespace construe::app {

void cloakWindow(QWidget* w) {
#ifdef _WIN32
    if (!w || !w->isWindow()) return;
    const BOOL cloak = TRUE;
    DwmSetWindowAttribute(reinterpret_cast<HWND>(w->winId()), DWMWA_CLOAK, &cloak, sizeof cloak);
#else
    (void)w;
#endif
}

namespace {

class BackgroundWindows : public QObject {
public:
    explicit BackgroundWindows(bool cloak) : QObject(qApp), cloak_(cloak) {}
    bool eventFilter(QObject* o, QEvent* e) override {
        if (e->type() == QEvent::Show && o->isWidgetType()) {
            auto* w = static_cast<QWidget*>(o);
            if (w->isWindow()) {
                w->setAttribute(Qt::WA_ShowWithoutActivating);
                if (cloak_) cloakWindow(w);
#ifdef _WIN32
                const HWND h = reinterpret_cast<HWND>(w->winId());
                SetWindowLongPtrW(h, GWL_EXSTYLE, GetWindowLongPtrW(h, GWL_EXSTYLE) | WS_EX_NOACTIVATE);
#endif
            }
        }
        return false;
    }

private:
    bool cloak_;
};

}

void installTestWindowCloak() {
    if (!qApp) return;
    qApp->installEventFilter(new BackgroundWindows(!qEnvironmentVariableIntValue("CONSTRUE_E2E_VISIBLE")));
}

void bringToFront(QWidget* w) {
    if (!w) return;
    if (w->isMinimized()) w->showNormal();
    w->show();
    w->raise();
    w->activateWindow();
#ifdef _WIN32
    const HWND h = reinterpret_cast<HWND>(w->winId());
    const HWND fg = GetForegroundWindow();
    if (fg == h) return;
    const DWORD self = GetCurrentThreadId();
    const DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    const bool attached = fgThread != 0 && fgThread != self && AttachThreadInput(fgThread, self, TRUE);
    BringWindowToTop(h);
    SetForegroundWindow(h);
    SetActiveWindow(h);
    if (attached) AttachThreadInput(fgThread, self, FALSE);
#endif
}

QStringList shownTopLevelWindows(const QWidget* keep) {
    QStringList out;
    for (QWidget* t : QApplication::topLevelWidgets())
        if (t != keep && t->isVisible() && t->windowType() != Qt::ToolTip)
            out << QString("%1 %2 \"%3\"").arg(t->metaObject()->className(), t->objectName(), t->windowTitle());
    return out;
}

void closeOtherTopLevelWindows(const QWidget* keep) {
    QToolTip::hideText();
    QList<QPointer<QWidget>> shown;
    for (QWidget* t : QApplication::topLevelWidgets())
        if (t != keep && t->isVisible()) shown.append(t);
    for (const auto& t : shown) {
        if (!t || !t->isVisible()) continue;
        if (auto* d = qobject_cast<QDialog*>(t.data())) d->reject();
        else t->hide();
    }
}

}
