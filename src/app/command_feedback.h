// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app/toast_host.h"
#include "base_error/error.h"

#include <QString>
#include <QVector3D>

#include <functional>
#include <string>
#include <vector>

namespace construe {
namespace api {
class Session;
}
namespace doc {
struct Document;
}
}

namespace construe::app {

using PlaceLines = std::vector<std::vector<QVector3D>>;

ToastKind commandErrorKind(const Error& e);
QString commandErrorTitle(const api::Session& s, const std::string& openSketch, const Error& e);
std::vector<std::string> errorObjectIds(const Error& e);
PlaceLines featureObjectLines(const api::Session& s, const std::string& featureId);
PlaceLines commandErrorPlace(const api::Session& s, const Error& e, const std::string& openSketch);

struct CommandNotice {
    QString text;
    ToastKind kind = ToastKind::Info;
    QString title;
    std::vector<ToastAction> actions;
    PlaceLines place;
};

struct FailDetails {
    const doc::Document* names = nullptr;
    QString file;
    QString title;
    QString text;
    FailDetails& in(const doc::Document* d) { names = d; return *this; }
    FailDetails& onFile(const QString& f) { file = f; return *this; }
    FailDetails& titled(const QString& t) { title = t; return *this; }
    FailDetails& saying(const QString& t) { text = t; return *this; }
};

class CommandFeedback {
public:
    struct Hooks {
        std::function<const api::Session&()> session;
        std::function<std::string()> openSketch;
        std::function<void(CommandNotice)> post;
        std::function<void()> undo;
    };
    explicit CommandFeedback(Hooks hooks) : h_(std::move(hooks)) {}

    CommandNotice failNotice(const Error& e, const FailDetails& d = {}) const;
    void fail(const Error& e, const FailDetails& d = {}) const { h_.post(failNotice(e, d)); }
    template <class R>
    bool report(const R& r, const FailDetails& d = {}) const {
        if (!r) fail(r.error(), d);
        return bool(r);
    }
    CommandNotice doneNotice(const QString& text) const;
    void done(const QString& text) const { h_.post(doneNotice(text)); }
    CommandNotice doneNotice(const QString& text, std::function<void()> undo) const;
    void done(const QString& text, std::function<void()> undo) const { h_.post(doneNotice(text, std::move(undo))); }

private:
    Hooks h_;
};

}
