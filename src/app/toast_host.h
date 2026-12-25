// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <QPointer>
#include <QString>
#include <QStringList>
#include <QWidget>

#include "app/toasts.h"
#include "app_view/view_types.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace construe::app {

inline std::vector<const char*> featureErrorActions(bool ) { return {"action.show", "action.edit"}; }

struct ToastAction {
    QString label;
    std::function<void()> run;
};

struct ToastState {
    bool sketchOpen = false;
    std::string active;
    uint64_t revision = 0;
    int mode = 0;
    bool hasPath = false;
};

enum ToastLapse : unsigned {
    LAPSE_NONE = 0,
    LAPSE_SKETCH_CLOSED = 1,
    LAPSE_ACTIVE_CHANGED = 2,
    LAPSE_DOC_CHANGED = 4,
    LAPSE_MODE_CHANGED = 8,
    LAPSE_SAVED = 16,
};
unsigned toastLapseOf(const QString& text);
bool toastLapsed(unsigned lapse, const ToastState& at, const ToastState& now);

class ToastHost : public QWidget {
    Q_OBJECT
public:
    explicit ToastHost(QWidget* view);
    void post(const QString& text, bool error = false, std::vector<ToastAction> actions = {});
    void post(const QString& text, bool error, std::vector<ToastAction> actions, unsigned lapse, const ToastState& at);
    void post(const QString& text, ToastKind kind, std::vector<ToastAction> actions, const QString& title, unsigned lapse = LAPSE_NONE,
              const ToastState& at = {});
    void recheck(const ToastState& now);
    bool dismissShown(int id);
    void markLast(const std::string& feature, const std::string& element, const std::string& code);
    int dismissFeature(const std::string& feature);
    QWidget* lastPosted() const { return last_; }
    void setPlace(QWidget* frame, std::vector<std::vector<QVector3D>> lines);
    std::vector<DrawErrorPlace> places() const;
    void setAnimationMs(int ms) { animMs_ = ms; }
    int animationMs() const { return animMs_; }
    QStringList texts() const;
    std::vector<ToastView> shown() const;
    const QStringList& history() const { return history_; }
    void clear();
    void relayout();

signals:
    void placesChanged();

private:
    QWidget* add(const QString& text, ToastKind kind, std::vector<ToastAction> actions, const QString& title);
    void dismiss(QWidget* frame);
    QStringList history_;
    int animMs_ = 0;
    struct Conditional {
        QPointer<QWidget> frame;
        unsigned lapse;
        ToastState at;
    };
    std::vector<Conditional> conditional_;
    QPointer<QWidget> last_;
    struct Place {
        QPointer<QWidget> frame;
        std::vector<std::vector<QVector3D>> lines;
    };
    std::vector<Place> places_;
};

}
